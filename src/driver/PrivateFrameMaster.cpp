#include "PrivateFrameMaster.h"

#include "common/PrivateFrameCodec.h"

#include <QTcpSocket>
#include <QThread>
#include <QMutexLocker>
#include <QtMath>

PrivateFrameMaster::PrivateFrameMaster(const ChannelConfig &config, const QList<PointDef> &points,
                                       QObject *parent)
    : IProtocolDriver(config, parent), m_points(points)
{
    m_crc = config.extra.value(QStringLiteral("crc")).toBool(true);
    const QString order = config.extra.value(QStringLiteral("byteOrder")).toString(QStringLiteral("little"));
    m_littleEndian = order.compare(QLatin1String("big"), Qt::CaseInsensitive) != 0;
}

PrivateFrameMaster::~PrivateFrameMaster()
{
    stop();
}

void PrivateFrameMaster::start()
{
    if (m_thread)
        return;
    m_running.storeRelease(1);
    m_thread = QThread::create([this]() { pollLoop(); });
    m_thread->setObjectName(QStringLiteral("pf-%1").arg(m_cfg.id));
    m_thread->start();
}

void PrivateFrameMaster::stop()
{
    m_running.storeRelease(0);
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.clear();
    }
    if (m_thread) {
        m_thread->wait(5000);
        delete m_thread;
        m_thread = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool PrivateFrameMaster::parseRef(const QString &ref, QString *area, int *index)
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

bool PrivateFrameMaster::transact(quint8 func, const QByteArray &data,
                                  QByteArray *response, QString *error)
{
    QTcpSocket socket;
    socket.connectToHost(m_cfg.host, m_cfg.port);
    if (!socket.waitForConnected(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("连接失败: %1").arg(socket.errorString());
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    const QByteArray frame = PrivateFrame::encode(1, func, data, m_crc, m_littleEndian);
    socket.write(frame);
    emitFrame(QStringLiteral("tx"), frame, QStringLiteral("私有帧请求 FC%1").arg(func));
    m_txCount.fetchAndAddOrdered(1);

    if (!socket.waitForBytesWritten(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("发送超时");
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    QByteArray buf;
    while (true) {
        quint16 addr = 0;
        quint8 respFunc = 0;
        QByteArray body;
        QString err;
        const auto result = PrivateFrame::decode(&buf, m_crc, m_littleEndian,
                                                 &addr, &respFunc, &body, &err);
        if (result == PrivateFrame::DecodeResult::Bad) {
            if (error) *error = err;
            m_errorCount.fetchAndAddOrdered(1);
            return false;
        }
        if (result == PrivateFrame::DecodeResult::Ok) {
            emitFrame(QStringLiteral("rx"),
                      PrivateFrame::encode(addr, respFunc, body, m_crc, m_littleEndian),
                      QStringLiteral("私有帧响应 FC%1").arg(respFunc));
            m_rxCount.fetchAndAddOrdered(1);
            if (respFunc & 0x80) {
                if (error) *error = QStringLiteral("异常码 0x%1")
                                    .arg(body.isEmpty() ? 0 : quint8(body.at(0)), 2, 16, QLatin1Char('0'));
                m_errorCount.fetchAndAddOrdered(1);
                return false;
            }
            if (respFunc != func) {
                if (error) *error = QStringLiteral("响应功能码不匹配");
                m_errorCount.fetchAndAddOrdered(1);
                return false;
            }
            *response = body;
            return true;
        }
        if (!socket.waitForReadyRead(m_cfg.timeoutMs)) {
            if (error) *error = QStringLiteral("响应超时");
            m_errorCount.fetchAndAddOrdered(1);
            return false;
        }
        buf.append(socket.readAll());
    }
}

bool PrivateFrameMaster::readPoint(const PointDef &def, double *raw, QString *quality, QString *error)
{
    QString area;
    int index = 0;
    if (!parseRef(def.ref, &area, &index)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }
    const bool coil = (area == QLatin1String("CO"));
    QByteArray data;
    PrivateFrame::appendU16(data, quint16(index), m_littleEndian);
    PrivateFrame::appendU16(data, 1, m_littleEndian);

    QByteArray resp;
    if (!transact(quint8(coil ? 0x01 : 0x03), data, &resp, error))
        return false;
    if (resp.isEmpty() || quint8(resp.at(0)) < (coil ? 1 : 2)) {
        if (error) *error = QStringLiteral("响应长度不足");
        return false;
    }
    *raw = coil ? ((quint8(resp.at(1)) & 0x01) ? 1.0 : 0.0)
                : double(PrivateFrame::readU16(resp, 1, m_littleEndian));
    *quality = QStringLiteral("valid");
    return true;
}

bool PrivateFrameMaster::writeDirect(const PointDef &def, double value, QString *error)
{
    QString area;
    int index = 0;
    if (!parseRef(def.ref, &area, &index)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }
    QByteArray data;
    PrivateFrame::appendU16(data, quint16(index), m_littleEndian);
    if (area == QLatin1String("CO")) {
        PrivateFrame::appendU16(data, value > 0 ? 0xFF00 : 0x0000, m_littleEndian);
        QByteArray resp;
        return transact(0x05, data, &resp, error);
    }
    PrivateFrame::appendU16(data, quint16(qRound(value)), m_littleEndian);
    QByteArray resp;
    return transact(0x06, data, &resp, error);
}

void PrivateFrameMaster::pollLoop()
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

bool PrivateFrameMaster::processCommands()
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

bool PrivateFrameMaster::writePoint(int pointNo, double value, QString *error)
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

QJsonObject PrivateFrameMaster::statistics() const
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
