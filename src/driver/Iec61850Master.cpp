#include "Iec61850Master.h"

#include "common/iec61850/MmsCodec.h"

#include <QTcpSocket>
#include <QThread>
#include <QMutexLocker>
#include <QtGlobal>

Iec61850Master::Iec61850Master(const ChannelConfig &config, const QList<PointDef> &points,
                               QObject *parent)
    : IProtocolDriver(config, parent)
{
    const QString defaultDomain =
        config.extra.value(QStringLiteral("defaultDomain")).toString(QStringLiteral("TEMPLATE"));
    for (const PointDef &def : points) {
        Ref ref;
        ref.pointNo = def.pointNo;
        ref.type = def.type.toUpper();
        ref.scale = def.scale;
        ref.offset = def.offset;

        const QString text = def.ref.trimmed();
        const int slash = text.indexOf(QLatin1Char('/'));
        if (slash > 0) {
            ref.domain = text.left(slash);
            ref.item = text.mid(slash + 1);
        } else {
            ref.domain = defaultDomain;
            ref.item = text;
        }
        if (!ref.item.isEmpty())
            m_refs.append(ref);
    }
}

Iec61850Master::~Iec61850Master()
{
    stop();
}

void Iec61850Master::start()
{
    if (m_thread)
        return;
    m_running.storeRelease(1);
    m_thread = QThread::create([this]() { pollLoop(); });
    m_thread->setObjectName(QStringLiteral("iec61850-%1").arg(m_cfg.id));
    m_thread->start();
}

void Iec61850Master::stop()
{
    m_running.storeRelease(0);
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.clear();
    }
    if (m_thread) {
        m_thread->wait(8000);
        delete m_thread;
        m_thread = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

int Iec61850Master::nextInvoke()
{
    int id = m_invoke.fetchAndAddOrdered(1);
    if (id > 32000) {
        m_invoke.storeRelease(1);
        id = 1;
    }
    return id;
}

bool Iec61850Master::readTpkt(QTcpSocket *socket, int timeoutMs, QByteArray *cotp, QString *error)
{
    QByteArray buffer;
    while (true) {
        buffer.append(socket->readAll());
        if (buffer.size() >= 4) {
            const int total = (quint8(buffer.at(2)) << 8) | quint8(buffer.at(3));
            if (total >= 4 && buffer.size() >= total) {
                *cotp = buffer.mid(4, total - 4);
                return true;
            }
        }
        if (!socket->waitForReadyRead(timeoutMs)) {
            if (error)
                *error = QStringLiteral("等待响应超时");
            return false;
        }
    }
}

bool Iec61850Master::exchange(QTcpSocket *socket, const QByteArray &mms, QByteArray *response,
                              const QString &summary, QString *error)
{
    emitFrame(QStringLiteral("tx"), mms, summary);
    m_txCount.fetchAndAddOrdered(1);

    socket->write(Mms::tpkt(Mms::cotpData(mms)));
    if (!socket->waitForBytesWritten(m_cfg.timeoutMs)) {
        if (error)
            *error = QStringLiteral("发送超时: %1").arg(socket->errorString());
        return false;
    }

    QByteArray cotp;
    if (!readTpkt(socket, m_cfg.timeoutMs, &cotp, error))
        return false;
    if (cotp.size() < 2 || (quint8(cotp.at(1)) & 0xF0) != 0xF0) {
        if (error)
            *error = QStringLiteral("接收到非 DT 的 COTP 报文");
        return false;
    }
    *response = cotp.mid(3);
    emitFrame(QStringLiteral("rx"), *response, QStringLiteral("MMS 响应"));
    m_rxCount.fetchAndAddOrdered(1);
    return true;
}

bool Iec61850Master::ensureSession(QTcpSocket *socket, QString *error)
{
    socket->abort();
    socket->connectToHost(m_cfg.host, m_cfg.port);
    if (!socket->waitForConnected(m_cfg.timeoutMs)) {
        if (error)
            *error = QStringLiteral("连接失败: %1").arg(socket->errorString());
        return false;
    }

    socket->write(Mms::tpkt(Mms::cotpConnectRequest(1)));
    if (!socket->waitForBytesWritten(m_cfg.timeoutMs)) {
        if (error)
            *error = QStringLiteral("COTP 连接请求发送失败");
        return false;
    }
    QByteArray cotp;
    if (!readTpkt(socket, m_cfg.timeoutMs, &cotp, error))
        return false;
    if (cotp.size() < 2 || (quint8(cotp.at(1)) & 0xF0) != 0xD0) {
        if (error)
            *error = QStringLiteral("COTP 连接确认无效");
        return false;
    }

    QByteArray response;
    if (!exchange(socket, Mms::buildInitiateRequest(nextInvoke()), &response,
                  QStringLiteral("MMS Initiate-Request"), error))
        return false;
    Mms::ConfirmedPdu pdu;
    if (!Mms::parseConfirmed(response, &pdu) || pdu.service != 0xA9) {
        if (error)
            *error = QStringLiteral("MMS 初始化响应无效");
        return false;
    }
    return true;
}

bool Iec61850Master::readAll(QTcpSocket *socket, QString *error)
{
    QList<QPair<QString, QString>> vars;
    QList<Ref> monitors;
    for (const Ref &ref : m_refs) {
        // 控制对象（Oper）同样读取，便于主站回显最近一次操作值
        vars.append(qMakePair(ref.domain, ref.item));
        monitors.append(ref);
    }
    if (vars.isEmpty())
        return true;

    QByteArray response;
    if (!exchange(socket, Mms::buildReadRequest(nextInvoke(), vars), &response,
                  QStringLiteral("MMS Read-Request（%1 点）").arg(vars.size()), error))
        return false;

    Mms::ConfirmedPdu pdu;
    if (!Mms::parseConfirmed(response, &pdu) || pdu.service != 0xA4) {
        if (error)
            *error = QStringLiteral("读响应服务类型错误");
        return false;
    }
    QList<Mms::AccessResult> results;
    if (!Mms::parseReadResponse(pdu.serviceBody, &results)) {
        if (error)
            *error = QStringLiteral("读响应解码失败");
        return false;
    }
    if (results.size() != monitors.size()) {
        if (error)
            *error = QStringLiteral("读响应数量不匹配（期望 %1，实际 %2）")
                         .arg(monitors.size()).arg(results.size());
        return false;
    }

    for (int i = 0; i < monitors.size(); ++i) {
        const Ref &ref = monitors.at(i);
        const Mms::AccessResult &result = results.at(i);
        UnifiedEvent event;
        event.pointNo = ref.pointNo;
        event.channelId = m_cfg.id;
        event.protocol = m_cfg.protocol;
        event.raw = result.success ? Mms::decodeDataAsDouble(result.data) : 0.0;
        event.scale = ref.scale;
        event.offset = ref.offset;
        event.quality = result.success ? QStringLiteral("valid") : QStringLiteral("invalid");
        event.timestamp = nowIso();
        event.meta.insert(QStringLiteral("ref"), ref.item);
        if (!result.success)
            event.meta.insert(QStringLiteral("error"), result.errorCode);
        emit pointEvent(event);
    }
    return true;
}

bool Iec61850Master::writeOne(QTcpSocket *socket, const Ref &ref, double value, QString *error)
{
    QList<QPair<QString, QString>> vars;
    vars.append(qMakePair(ref.domain, ref.item));
    QList<QByteArray> values;
    values.append(ref.type == QLatin1String("YK") ? Mms::encodeBool(value > 0.5)
                                                  : Mms::encodeFloat(value));

    QByteArray response;
    if (!exchange(socket, Mms::buildWriteRequest(nextInvoke(), vars, values), &response,
                  QStringLiteral("MMS Write-Request %1").arg(ref.item), error))
        return false;

    Mms::ConfirmedPdu pdu;
    if (!Mms::parseConfirmed(response, &pdu) || pdu.service != 0xA5) {
        if (error)
            *error = QStringLiteral("写响应服务类型错误");
        return false;
    }
    QList<bool> results;
    if (!Mms::parseWriteResponse(pdu.serviceBody, &results) || results.isEmpty()) {
        if (error)
            *error = QStringLiteral("写响应解码失败");
        return false;
    }
    if (!results.first()) {
        if (error)
            *error = QStringLiteral("装置拒绝写入");
        return false;
    }
    return true;
}

bool Iec61850Master::processCommands(QTcpSocket *socket)
{
    QList<QSharedPointer<Command>> pending;
    {
        QMutexLocker lock(&m_cmdMutex);
        pending = m_commands;
        m_commands.clear();
    }
    for (const QSharedPointer<Command> &cmd : pending) {
        const Ref *target = nullptr;
        for (const Ref &ref : m_refs) {
            if (ref.pointNo == cmd->pointNo) {
                target = &ref;
                break;
            }
        }
        if (!target) {
            emit commandResult(m_cfg.id, cmd->pointNo, false, QStringLiteral("点不存在"));
            continue;
        }
        QString error;
        const bool ok = writeOne(socket, *target, cmd->value, &error);
        emit commandResult(m_cfg.id, cmd->pointNo, ok,
                           ok ? QStringLiteral("执行成功") : error);
    }
    return true;
}

void Iec61850Master::pollLoop()
{
    QTcpSocket *socket = new QTcpSocket();
    while (m_running.loadAcquire()) {
        QString error;
        if (socket->state() != QAbstractSocket::ConnectedState) {
            if (!ensureSession(socket, &error)) {
                setOnline(false, error);
                m_errorCount.fetchAndAddOrdered(1);
                {
                    QMutexLocker lock(&m_cmdMutex);
                    m_lastErrorText = error;
                }
                socket->abort();
                QThread::msleep(static_cast<unsigned long>(qMax(1000, m_cfg.retryMs)));
                continue;
            }
        }

        if (!readAll(socket, &error)) {
            setOnline(false, error);
            m_errorCount.fetchAndAddOrdered(1);
            {
                QMutexLocker lock(&m_cmdMutex);
                m_lastErrorText = error;
            }
            socket->abort();
            QThread::msleep(static_cast<unsigned long>(qMax(1000, m_cfg.retryMs)));
            continue;
        }

        setOnline(true, QString());
        {
            QMutexLocker lock(&m_cmdMutex);
            m_lastErrorText.clear();
        }

        processCommands(socket);

        if (!m_running.loadAcquire())
            break;
        QThread::msleep(static_cast<unsigned long>(qMax(200, m_cfg.periodMs)));
    }

    socket->abort();
    delete socket;
    setOnline(false, QStringLiteral("通道停止"));
}

bool Iec61850Master::writePoint(int pointNo, double value, QString *error)
{
    if (!m_running.loadAcquire()) {
        if (error)
            *error = QStringLiteral("通道未启动");
        return false;
    }
    QSharedPointer<Command> cmd = QSharedPointer<Command>::create();
    cmd->pointNo = pointNo;
    cmd->value = value;
    QMutexLocker lock(&m_cmdMutex);
    m_commands.append(cmd);
    return true;
}

QJsonObject Iec61850Master::statistics() const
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
        {QStringLiteral("objects"), m_refs.size()},
        {QStringLiteral("lastError"), lastError}
    };
}
