#include "Iec104Server.h"

#include "common/Logger.h"
#include "common/iec104/Iec104Codec.h"
#include "fep/command/CommandExecutor.h"
#include "fep/mapping/MappingTable.h"

#include <QDateTime>
#include <QHostAddress>
#include <QJsonObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <cmath>

namespace {
constexpr quint8 kStartDtAct = 0x07;
constexpr quint8 kStartDtCon = 0x0B;
constexpr quint8 kStopDtAct = 0x13;
constexpr quint8 kStopDtCon = 0x23;
constexpr quint8 kTestFrAct = 0x43;
constexpr quint8 kTestFrCon = 0x83;
}

Iec104Server::Iec104Server(QObject *parent)
    : QObject(parent)
{
}

Iec104Server::~Iec104Server()
{
    close();
}

bool Iec104Server::listen(const QString &host, quint16 port, QString *error)
{
    if (m_server)
        return true;
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &Iec104Server::onNewConnection);

    QHostAddress address(QHostAddress::Any);
    if (!host.isEmpty() && host != QLatin1String("0.0.0.0"))
        address.setAddress(host);
    if (!m_server->listen(address, port)) {
        if (error) *error = m_server->errorString();
        delete m_server;
        m_server = nullptr;
        return false;
    }
    PSST_LOG_INFO(QStringLiteral("IEC104 服务端已监听 %1:%2 公共地址=%3")
                      .arg(address.toString())
                      .arg(m_server->serverPort())
                      .arg(m_commonAddress));
    return true;
}

void Iec104Server::close()
{
    for (Client *client : m_clients) {
        client->socket->disconnect(this);
        client->socket->abort();
        client->socket->deleteLater();
        delete client;
    }
    m_clients.clear();
    if (m_server) {
        m_server->close();
        m_server->deleteLater();
        m_server = nullptr;
    }
}

bool Iec104Server::isListening() const
{
    return m_server && m_server->isListening();
}

void Iec104Server::onNewConnection()
{
    if (!m_server)
        return;
    while (m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        Client *client = new Client;
        client->socket = socket;
        m_clients.insert(socket, client);
        PSST_LOG_INFO(QStringLiteral("104 客户端接入: %1:%2")
                          .arg(socket->peerAddress().toString())
                          .arg(socket->peerPort()));

        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            Client *c = m_clients.value(socket);
            if (!c)
                return;
            c->buffer.append(socket->readAll());
            while (c->buffer.size() >= 2) {
                if (quint8(c->buffer.at(0)) != 0x68) {
                    c->buffer.remove(0, 1);
                    continue;
                }
                const int len = quint8(c->buffer.at(1));
                if (c->buffer.size() < 2 + len)
                    break;
                const QByteArray frame = c->buffer.left(2 + len);
                c->buffer.remove(0, 2 + len);
                handleFrame(c, frame);
            }
        });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
            dropClient(socket);
        });
    }
}

void Iec104Server::dropClient(QTcpSocket *socket)
{
    Client *client = m_clients.take(socket);
    if (!client)
        return;
    PSST_LOG_INFO(QStringLiteral("104 客户端断开: %1:%2")
                      .arg(socket->peerAddress().toString())
                      .arg(socket->peerPort()));
    socket->deleteLater();
    delete client;
}

void Iec104Server::handleFrame(Client *client, const QByteArray &frame)
{
    ++m_rxFrames;
    Iec104::Apdu apdu;
    QString error;
    if (!Iec104::Codec::parseApdu(frame, &apdu, &error)) {
        capture(QStringLiteral("rx"), frame, QStringLiteral("非法 APDU: %1").arg(error));
        return;
    }

    if (apdu.type == Iec104::FrameType::U) {
        capture(QStringLiteral("rx"), frame,
                QStringLiteral("U 帧 0x%1").arg(apdu.uType, 2, 16, QLatin1Char('0')));
        if (apdu.uType == kStartDtAct) {
            client->started = true;
            sendUFrame(client, kStartDtCon);
            PSST_LOG_INFO(QStringLiteral("104 链路 STARTDT 激活"));
        } else if (apdu.uType == kStopDtAct) {
            client->started = false;
            sendUFrame(client, kStopDtCon);
            PSST_LOG_INFO(QStringLiteral("104 链路 STOPDT"));
        } else if (apdu.uType == kTestFrAct) {
            sendUFrame(client, kTestFrCon);
        }
        return;
    }

    if (apdu.type == Iec104::FrameType::S) {
        client->unacked = (client->sendSeq - apdu.recvSeq) & 0x7FFF;
        capture(QStringLiteral("rx"), frame,
                QStringLiteral("S 帧 确认序号 nr=%1").arg(apdu.recvSeq));
        return;
    }

    client->recvSeq = (apdu.sendSeq + 1) & 0x7FFF;
    client->unacked = (client->sendSeq - apdu.recvSeq) & 0x7FFF;
    capture(QStringLiteral("rx"), frame,
            QStringLiteral("I 帧 ns=%1").arg(apdu.sendSeq));
    handleAsdu(client, apdu.asdu);
    sendSFrame(client);
}

void Iec104Server::handleAsdu(Client *client, const QByteArray &asduBytes)
{
    Iec104::Asdu asdu;
    QString error;
    if (!Iec104::Codec::parseAsdu(asduBytes, &asdu, &error)) {
        capture(QStringLiteral("rx"), asduBytes,
                QStringLiteral("ASDU 解析失败: %1").arg(error));
        return;
    }
    capture(QStringLiteral("rx"), asduBytes, Iec104::Codec::describe(asdu));

    if (asdu.typeId == Iec104::C_IC_NA_1 && asdu.cause == Iec104::CauseActivation) {
        ++m_giCount;
        m_lastGiTime = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        PSST_LOG_INFO(QStringLiteral("收到总召唤，开始全量上送"));
        sendASDU(client, Iec104::Codec::buildGeneralInterrogationCon(m_commonAddress,
                                                                     Iec104::CauseActivationCon));
        sendInterrogationData(client);
        sendASDU(client, Iec104::Codec::buildGeneralInterrogationCon(m_commonAddress,
                                                                     Iec104::CauseActivationTerm));
        return;
    }

    if (asdu.typeId == Iec104::C_CS_NA_1 && asdu.cause == Iec104::CauseActivation) {
        const QDateTime time = asdu.objects.isEmpty() ? QDateTime::currentDateTime()
                                                      : asdu.objects.first().time;
        sendASDU(client, Iec104::Codec::buildClockSyncCon(m_commonAddress, time));
        PSST_LOG_INFO(QStringLiteral("收到时钟同步（对时），回送确认 %1")
                          .arg(time.toString(Qt::ISODateWithMs)));
        return;
    }

    if (asdu.typeId == Iec104::C_SC_NA_1 || asdu.typeId == Iec104::C_SE_NC_1)
        handleCommand(client, asdu);
}

void Iec104Server::handleCommand(Client *client, const Iec104::Asdu &asdu)
{
    const bool setpoint = asdu.typeId == Iec104::C_SE_NC_1;
    const Iec104::InfoObject obj = asdu.objects.value(0);

    if (!m_command) {
        sendCommandTerm(client, asdu.typeId, obj.ioa, false, obj.select, obj.value);
        return;
    }

    if (obj.select) {
        QString error;
        if (!m_command->prepare(obj.ioa, obj.value, setpoint, &error)) {
            PSST_LOG_WARN(QStringLiteral("遥控/遥调预置失败 IOA=%1: %2").arg(obj.ioa).arg(error));
            sendCommandTerm(client, asdu.typeId, obj.ioa, false, true, obj.value);
            return;
        }
        const MappingEntry entry = m_mapping ? m_mapping->byIoa(obj.ioa) : MappingEntry{};
        const int timeoutMs = entry.cmdTimeoutMs > 0 ? entry.cmdTimeoutMs : 30000;
        client->pendingIoa = obj.ioa;
        client->pendingValue = obj.value;
        client->pendingSetpoint = setpoint;
        client->pendingDeadline = QDateTime::currentMSecsSinceEpoch() + timeoutMs;
        sendCommandTerm(client, asdu.typeId, obj.ioa, true, true, obj.value);
        PSST_LOG_INFO(QStringLiteral("遥控/遥调预置成功 IOA=%1 值=%2").arg(obj.ioa).arg(obj.value));
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (client->pendingIoa != obj.ioa || client->pendingSetpoint != setpoint
        || client->pendingDeadline < now) {
        PSST_LOG_WARN(QStringLiteral("遥控/遥调执行被拒绝 IOA=%1: 未预置或预置超时").arg(obj.ioa));
        sendCommandTerm(client, asdu.typeId, obj.ioa, false, false, obj.value);
        return;
    }
    if (std::fabs(client->pendingValue - obj.value) > 1e-9) {
        PSST_LOG_WARN(QStringLiteral("遥控/遥调执行值 %1 与预置值 %2 不一致")
                          .arg(obj.value).arg(client->pendingValue));
        client->pendingIoa = -1;
        sendCommandTerm(client, asdu.typeId, obj.ioa, false, false, obj.value);
        return;
    }

    client->pendingIoa = -1;
    Execution execution;
    execution.socket = client->socket;
    execution.typeId = asdu.typeId;
    execution.value = obj.value;
    m_executions.insert(obj.ioa, execution);
    ++m_commandCount;
    m_command->execute(obj.ioa, obj.value, setpoint);
}

void Iec104Server::sendCommandTerm(Client *client, int typeId, int ioa, bool ok,
                                   bool select, double value)
{
    const int cause = ok ? Iec104::CauseActivationCon : Iec104::CauseActivationTerm;
    sendASDU(client, Iec104::Codec::buildCommandCon(typeId, ioa, cause, m_commonAddress,
                                                    !ok, select, value));
}

void Iec104Server::onCommandFinished(int ioa, bool ok, const QString &message)
{
    const auto it = m_executions.find(ioa);
    if (it == m_executions.end())
        return;
    const Execution execution = it.value();
    m_executions.erase(it);

    Client *client = m_clients.value(execution.socket);
    if (!client)
        return;
    sendCommandTerm(client, execution.typeId, ioa, ok, false, execution.value);
    PSST_LOG_INFO(QStringLiteral("遥控/遥调执行完成 IOA=%1 %2 %3")
                      .arg(ioa).arg(ok ? QStringLiteral("成功") : QStringLiteral("失败"), message));
}

void Iec104Server::sendInterrogationData(Client *client)
{
    if (!m_mapping || !m_store)
        return;

    QList<Iec104::InfoObject> single;
    QList<Iec104::InfoObject> doubles;
    QList<Iec104::InfoObject> measured;

    for (const MappingEntry &entry : m_mapping->enabledEntries()) {
        FepValue value;
        if (!m_store->get(entry.pointNo, &value))
            continue;

        Iec104::InfoObject obj;
        obj.ioa = entry.ioa;
        obj.value = value.value;
        obj.quality = value.quality;
        obj.time = QDateTime::fromString(value.timestamp, Qt::ISODateWithMs);
        if (!obj.time.isValid())
            obj.time = QDateTime::currentDateTime();
        obj.hasTime = true;
        m_lastSent.insert(entry.pointNo, LastSent{value.value, value.quality});

        switch (entry.iecType) {
        case Iec104::M_SP_TB_1:
            single.append(obj);
            break;
        case Iec104::M_DP_TB_1:
            doubles.append(obj);
            break;
        case Iec104::M_ME_NC_1:
            measured.append(obj);
            break;
        default:
            break;
        }
    }

    if (!single.isEmpty())
        sendASDU(client, Iec104::Codec::buildMonitoring(Iec104::M_SP_TB_1, single,
                                                         Iec104::CauseInterrogated, m_commonAddress));
    if (!doubles.isEmpty())
        sendASDU(client, Iec104::Codec::buildMonitoring(Iec104::M_DP_TB_1, doubles,
                                                         Iec104::CauseInterrogated, m_commonAddress));
    if (!measured.isEmpty())
        sendASDU(client, Iec104::Codec::buildMonitoring(Iec104::M_ME_NC_1, measured,
                                                         Iec104::CauseInterrogated, m_commonAddress));
}

void Iec104Server::onPointChanged(const FepValue &value)
{
    if (!m_mapping || m_clients.isEmpty())
        return;
    const MappingEntry entry = m_mapping->byPoint(value.pointNo);
    if (!entry.enabled || entry.ioa <= 0)
        return;

    // 遥测死区抑制：品质变化必须上送，值变化小于死区时抑制
    if (entry.iecType == Iec104::M_ME_NC_1) {
        const auto last = m_lastSent.constFind(value.pointNo);
        if (last != m_lastSent.constEnd() && last->quality == value.quality) {
            const double diff = std::fabs(value.value - last->value);
            if (entry.deadband > 0 && diff < entry.deadband) {
                ++m_suppressed;
                return;
            }
            if (entry.deadband <= 0 && diff == 0)
                return;
        }
    }

    Iec104::InfoObject obj;
    obj.ioa = entry.ioa;
    obj.value = value.value;
    obj.quality = value.quality;
    obj.time = QDateTime::fromString(value.timestamp, Qt::ISODateWithMs);
    if (!obj.time.isValid())
        obj.time = QDateTime::currentDateTime();
    obj.hasTime = true;

    QByteArray asdu;
    switch (entry.iecType) {
    case Iec104::M_SP_TB_1:
        asdu = Iec104::Codec::buildMonitoring(Iec104::M_SP_TB_1, {obj},
                                              Iec104::CauseSpontaneous, m_commonAddress);
        break;
    case Iec104::M_DP_TB_1:
        asdu = Iec104::Codec::buildMonitoring(Iec104::M_DP_TB_1, {obj},
                                              Iec104::CauseSpontaneous, m_commonAddress);
        break;
    case Iec104::M_ME_NC_1:
        asdu = Iec104::Codec::buildMonitoring(Iec104::M_ME_NC_1, {obj},
                                              Iec104::CauseSpontaneous, m_commonAddress);
        break;
    default:
        return;
    }
    if (asdu.isEmpty())
        return;
    for (Client *client : m_clients) {
        if (client->started)
            sendASDU(client, asdu);
    }
    m_lastSent.insert(value.pointNo, LastSent{value.value, value.quality});
}

void Iec104Server::sendASDU(Client *client, const QByteArray &asdu)
{
    if (!client || !client->started || asdu.isEmpty())
        return;
    const QByteArray frame = Iec104::Codec::buildI(client->sendSeq, client->recvSeq, asdu);
    client->socket->write(frame);
    client->sendSeq = (client->sendSeq + 1) & 0x7FFF;
    ++client->unacked;
    ++m_txFrames;

    Iec104::Asdu parsed;
    QString desc;
    if (Iec104::Codec::parseAsdu(asdu, &parsed))
        desc = Iec104::Codec::describe(parsed);
    capture(QStringLiteral("tx"), frame,
            QStringLiteral("I 帧 ns=%1 %2").arg(quint16(client->sendSeq - 1) & 0x7FFF).arg(desc));
}

void Iec104Server::sendSFrame(Client *client)
{
    if (!client)
        return;
    const QByteArray frame = Iec104::Codec::buildS(client->recvSeq);
    client->socket->write(frame);
    ++m_txFrames;
    capture(QStringLiteral("tx"), frame,
            QStringLiteral("S 帧 接收序号 nr=%1").arg(client->recvSeq));
}

void Iec104Server::sendUFrame(Client *client, quint8 type)
{
    if (!client)
        return;
    const QByteArray frame = Iec104::Codec::buildU(type);
    client->socket->write(frame);
    ++m_txFrames;
    capture(QStringLiteral("tx"), frame,
            QStringLiteral("U 帧 0x%1").arg(type, 2, 16, QLatin1Char('0')));
}

void Iec104Server::capture(const QString &dir, const QByteArray &data, const QString &summary)
{
    RawFrame frame;
    frame.channelId = QStringLiteral("iec104");
    frame.protocol = QStringLiteral("iec104");
    frame.dir = dir;
    frame.hex = QString::fromLatin1(data.toHex(' ').toUpper());
    frame.summary = summary;
    frame.timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    emit frameCaptured(frame);
}

QJsonObject Iec104Server::statistics() const
{
    int started = 0;
    for (const Client *client : m_clients) {
        if (client->started)
            ++started;
    }
    return QJsonObject{
        {QStringLiteral("listening"), isListening()},
        {QStringLiteral("port"), m_server ? int(m_server->serverPort()) : 0},
        {QStringLiteral("commonAddress"), m_commonAddress},
        {QStringLiteral("clients"), m_clients.size()},
        {QStringLiteral("startedClients"), started},
        {QStringLiteral("rx"), double(m_rxFrames)},
        {QStringLiteral("tx"), double(m_txFrames)},
        {QStringLiteral("giCount"), double(m_giCount)},
        {QStringLiteral("lastGiTime"), m_lastGiTime},
        {QStringLiteral("suppressed"), double(m_suppressed)},
        {QStringLiteral("commands"), double(m_commandCount)},
        {QStringLiteral("k"), m_k},
        {QStringLiteral("w"), m_w}
    };
}
