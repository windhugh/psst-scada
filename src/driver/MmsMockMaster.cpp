#include "MmsMockMaster.h"

#include <QTcpSocket>
#include <QThread>
#include <QMutexLocker>
#include <QJsonDocument>

MmsMockMaster::MmsMockMaster(const ChannelConfig &config, const QList<PointDef> &points,
                             QObject *parent)
    : IProtocolDriver(config, parent), m_points(points)
{
}

MmsMockMaster::~MmsMockMaster()
{
    stop();
}

void MmsMockMaster::start()
{
    if (m_thread)
        return;
    m_running.storeRelease(1);
    m_thread = QThread::create([this]() { pollLoop(); });
    m_thread->setObjectName(QStringLiteral("mms-%1").arg(m_cfg.id));
    m_thread->start();
}

void MmsMockMaster::stop()
{
    m_running.storeRelease(0);
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.clear();
        m_cmdCond.wakeAll();
    }
    if (m_thread) {
        m_thread->wait(5000);
        delete m_thread;
        m_thread = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool MmsMockMaster::parseRef(const QString &ref, QString *area, int *index)
{
    const QStringList parts = ref.trimmed().toUpper().split(QLatin1Char(':'));
    if (parts.size() != 2)
        return false;
    if (parts.at(0) != QLatin1String("HR") && parts.at(0) != QLatin1String("CO"))
        return false;
    bool ok = false;
    *index = parts.at(1).toInt(&ok);
    if (!ok || *index < 0)
        return false;
    *area = parts.at(0);
    return true;
}

bool MmsMockMaster::transact(const QJsonObject &request, QJsonObject *response, QString *error)
{
    QTcpSocket socket;
    socket.connectToHost(m_cfg.host, m_cfg.port);
    if (!socket.waitForConnected(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("连接失败: %1").arg(socket.errorString());
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    QByteArray line = QJsonDocument(request).toJson(QJsonDocument::Compact);
    line.append('\n');
    socket.write(line);
    emitFrame(QStringLiteral("tx"), line, QStringLiteral("MMS Mock 请求"));
    m_txCount.fetchAndAddOrdered(1);

    if (!socket.waitForBytesWritten(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("发送超时");
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    QByteArray buf;
    while (!buf.contains('\n')) {
        if (!socket.waitForReadyRead(m_cfg.timeoutMs)) {
            if (error) *error = QStringLiteral("响应超时");
            m_errorCount.fetchAndAddOrdered(1);
            return false;
        }
        buf.append(socket.readAll());
    }
    const QByteArray respLine = buf.left(buf.indexOf('\n'));
    emitFrame(QStringLiteral("rx"), respLine, QStringLiteral("MMS Mock 响应"));
    m_rxCount.fetchAndAddOrdered(1);

    const QJsonDocument doc = QJsonDocument::fromJson(respLine);
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("响应格式错误");
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }
    const QJsonObject obj = doc.object();
    if (obj.contains(QStringLiteral("error"))) {
        if (error) *error = obj.value(QStringLiteral("error")).toString();
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }
    *response = obj;
    return true;
}

bool MmsMockMaster::readPoint(const PointDef &def, double *raw, QString *quality, QString *error)
{
    QString area;
    int index = 0;
    if (!parseRef(def.ref, &area, &index)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }
    QJsonObject response;
    if (!transact(QJsonObject{{QStringLiteral("id"), def.ref}}, &response, error))
        return false;
    if (!response.contains(QStringLiteral("value"))) {
        if (error) *error = QStringLiteral("响应缺少 value");
        return false;
    }
    *raw = response.value(QStringLiteral("value")).toDouble();
    *quality = response.value(QStringLiteral("quality")).toString(QStringLiteral("valid"));
    return true;
}

bool MmsMockMaster::writeDirect(const PointDef &def, double value, QString *error)
{
    QString area;
    int index = 0;
    if (!parseRef(def.ref, &area, &index)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }
    QJsonObject response;
    if (!transact(QJsonObject{{QStringLiteral("id"), def.ref},
                              {QStringLiteral("value"), value}}, &response, error))
        return false;
    if (!response.value(QStringLiteral("ok")).toBool()) {
        if (error) *error = QStringLiteral("写点被拒绝");
        return false;
    }
    return true;
}

void MmsMockMaster::pollLoop()
{
    while (m_running.loadAcquire()) {
        bool allOk = true;
        for (const PointDef &def : m_points) {
            if (!m_running.loadAcquire())
                break;
            if (def.type == QLatin1String("YK") || def.type == QLatin1String("YT"))
                continue;
            double raw = 0;
            QString quality = QStringLiteral("invalid");
            QString err;
            if (readPoint(def, &raw, &quality, &err)) {
                UnifiedEvent e;
                e.pointNo = def.pointNo;
                e.channelId = m_cfg.id;
                e.protocol = m_cfg.protocol;
                e.raw = raw;
                e.scale = def.scale;
                e.offset = def.offset;
                e.quality = quality;
                e.timestamp = nowIso();
                emit pointEvent(e);
            } else {
                allOk = false;
                {
                    QMutexLocker lock(&m_cmdMutex);
                    m_lastErrorText = err;
                }
                UnifiedEvent e;
                e.pointNo = def.pointNo;
                e.channelId = m_cfg.id;
                e.protocol = m_cfg.protocol;
                e.raw = 0;
                e.quality = QStringLiteral("timeout");
                e.timestamp = nowIso();
                emit pointEvent(e);
            }
        }
        if (allOk)
            setOnline(true, QString());
        else
            setOnline(false, QStringLiteral("采集超时"));

        processCommands();
        if (!m_running.loadAcquire())
            break;
        QThread::msleep(static_cast<unsigned long>(qMax(200, m_cfg.periodMs)));
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool MmsMockMaster::processCommands()
{
    QList<QSharedPointer<Command>> pending;
    {
        QMutexLocker lock(&m_cmdMutex);
        pending = m_commands;
        m_commands.clear();
    }
    for (const QSharedPointer<Command> &cmd : pending) {
        QString err;
        PointDef def;
        for (const PointDef &d : m_points) {
            if (d.pointNo == cmd->pointNo) {
                def = d;
                break;
            }
        }
        const bool ok = !def.ref.isEmpty() && writeDirect(def, cmd->value, &err);
        emit commandResult(m_cfg.id, cmd->pointNo, ok, ok ? QStringLiteral("执行成功") : err);
    }
    return true;
}

bool MmsMockMaster::writePoint(int pointNo, double value, QString *error)
{
    if (!m_running.loadAcquire()) {
        if (error) *error = QStringLiteral("通道未启动");
        return false;
    }
    QSharedPointer<Command> cmd = QSharedPointer<Command>::create();
    cmd->pointNo = pointNo;
    cmd->value = value;
    QMutexLocker lock(&m_cmdMutex);
    m_commands.append(cmd);
    return true;
}

QJsonObject MmsMockMaster::statistics() const
{
    QString lastError;
    {
        QMutexLocker lock(&m_cmdMutex);
        lastError = m_lastErrorText;
    }
    return QJsonObject{
        {QStringLiteral("id"), m_cfg.id},
        {QStringLiteral("protocol"), m_cfg.protocol},
        {QStringLiteral("online"), isOnline()},
        {QStringLiteral("rx"), m_rxCount.loadAcquire()},
        {QStringLiteral("tx"), m_txCount.loadAcquire()},
        {QStringLiteral("errors"), m_errorCount.loadAcquire()},
        {QStringLiteral("lastError"), lastError}
    };
}
