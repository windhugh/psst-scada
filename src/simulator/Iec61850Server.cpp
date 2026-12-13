#include "Iec61850Server.h"

#include "common/Logger.h"
#include "common/iec61850/MmsCodec.h"
#include "sim/SimulationService.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonValue>
#include <QtMath>

Iec61850Server::Iec61850Server(SimulationService *sim, QObject *parent)
    : QObject(parent), m_sim(sim)
{
}

bool Iec61850Server::start(const QString &host, quint16 port, const QJsonObject &options)
{
    if (m_server)
        return true;

    loadModel(options);

    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &Iec61850Server::onNewConnection);

    QHostAddress address(QHostAddress::LocalHost);
    if (!host.isEmpty() && host != QLatin1String("0.0.0.0"))
        address.setAddress(host);
    else if (host == QLatin1String("0.0.0.0"))
        address = QHostAddress::Any;

    if (!m_server->listen(address, port)) {
        PSST_LOG_ERROR(QStringLiteral("IEC 61850 服务端监听失败 %1:%2: %3")
                           .arg(address.toString()).arg(port).arg(m_server->errorString()));
        delete m_server;
        m_server = nullptr;
        return false;
    }
    m_port = port;
    PSST_LOG_INFO(QStringLiteral("IEC 61850 MMS 服务端已启动 %1:%2（域 %3，%4 个数据对象）")
                      .arg(address.toString()).arg(port).arg(m_domain).arg(m_points.size()));
    return true;
}

void Iec61850Server::stop()
{
    if (!m_server)
        return;
    for (QTcpSocket *socket : m_buffers.keys())
        socket->disconnectFromHost();
    m_buffers.clear();
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    m_port = 0;
    PSST_LOG_INFO(QStringLiteral("IEC 61850 MMS 服务端已停止"));
}

bool Iec61850Server::isRunning() const
{
    return m_server && m_server->isListening();
}

void Iec61850Server::loadModel(const QJsonObject &options)
{
    m_domain = options.value(QStringLiteral("domain")).toString(QStringLiteral("TEMPLATE"));
    m_points.clear();

    const QJsonArray array = options.value(QStringLiteral("points")).toArray();
    for (const QJsonValue &value : array) {
        const QJsonObject obj = value.toObject();
        ModelPoint point;
        point.ref = obj.value(QStringLiteral("ref")).toString();
        point.type = obj.value(QStringLiteral("type")).toString(QStringLiteral("float")).toLower();
        point.source = obj.value(QStringLiteral("source")).toString().toUpper();
        point.scale = obj.value(QStringLiteral("scale")).toDouble(1.0);
        point.writable = obj.value(QStringLiteral("writable")).toBool(false);

        const QStringList parts = point.source.split(QLatin1Char(':'));
        bool ok = false;
        if (parts.size() == 2) {
            point.index = parts.at(1).toInt(&ok);
            point.source = parts.at(0);
        }
        if (point.ref.isEmpty() || !ok || point.index < 0)
            continue;
        m_points.append(point);
    }

    // 配置缺失时的最小内置模型，保证服务可独立演示
    if (m_points.isEmpty()) {
        const auto add = [this](const QString &ref, const char *type, const char *source,
                                int index, double scale, bool writable) {
            ModelPoint p;
            p.ref = ref;
            p.type = QString::fromLatin1(type);
            p.source = QString::fromLatin1(source);
            p.index = index;
            p.scale = scale;
            p.writable = writable;
            m_points.append(p);
        };
        add(QStringLiteral("MMXN1$MX$Amp$f"), "float", "HR", 0, 0.1, false);
        add(QStringLiteral("MMXN1$MX$Cur$f"), "float", "HR", 1, 0.1, false);
        add(QStringLiteral("MMXN1$MX$W$f"), "float", "HR", 2, 0.1, false);
        add(QStringLiteral("MMXN1$MX$Tmp$f"), "float", "HR", 3, 0.1, false);
        add(QStringLiteral("GGIO1$ST$Ind1$stVal"), "boolean", "CO", 0, 1.0, false);
        add(QStringLiteral("GGIO1$ST$Ind2$stVal"), "boolean", "HR", 4, 1.0, false);
        add(QStringLiteral("GGIO1$CO$SPC1$Oper"), "boolean", "CO", 1, 1.0, true);
        add(QStringLiteral("MMXN1$CO$APC1$Oper"), "float", "HR", 5, 1.0, true);
    }
}

void Iec61850Server::onNewConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        m_buffers.insert(socket, QByteArray());
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
    }
}

void Iec61850Server::onReadyRead(QTcpSocket *socket)
{
    if (m_sim->fault() == QLatin1String("timeout"))
        return;

    QByteArray &buffer = m_buffers[socket];
    buffer.append(socket->readAll());

    while (true) {
        QByteArray cotp;
        const Mms::TpktResult result = Mms::extractTpkt(buffer, &cotp);
        if (result == Mms::TpktResult::NeedMore)
            break;
        if (result == Mms::TpktResult::Bad) {
            PSST_LOG_WARN(QStringLiteral("IEC 61850 TPKT 解析失败，断开连接"));
            socket->disconnectFromHost();
            return;
        }
        handleCotp(socket, cotp);
    }
}

void Iec61850Server::handleCotp(QTcpSocket *socket, const QByteArray &cotp)
{
    if (cotp.size() < 2)
        return;
    const quint8 type = quint8(cotp.at(1)) & 0xF0;
    if (type == 0xE0) { // Connection Request
        quint16 srcRef = 1;
        if (cotp.size() >= 6)
            srcRef = quint16((quint8(cotp.at(4)) << 8) | quint8(cotp.at(5)));
        socket->write(Mms::tpkt(Mms::cotpConnectConfirm(srcRef, 1)));
        return;
    }
    if (type == 0xF0) { // Data Transfer
        if (cotp.size() <= 3)
            return;
        handleMms(socket, cotp.mid(3));
        return;
    }
    if (type == 0x80) // Disconnect Request
        socket->disconnectFromHost();
}

const Iec61850Server::ModelPoint *Iec61850Server::findModel(const QString &domain,
                                                            const QString &item) const
{
    if (domain.compare(m_domain, Qt::CaseSensitive) != 0)
        return nullptr;
    for (const ModelPoint &point : m_points) {
        if (point.ref == item)
            return &point;
    }
    return nullptr;
}

QByteArray Iec61850Server::readValue(const ModelPoint &point) const
{
    if (point.type == QLatin1String("boolean")) {
        const bool value = (point.source == QLatin1String("CO"))
                               ? m_sim->coilValue(point.index)
                               : m_sim->holdingValue(point.index) != 0;
        return Mms::encodeBool(value);
    }
    if (point.type == QLatin1String("int"))
        return Mms::encodeInteger(qint64(m_sim->holdingValue(point.index)));
    return Mms::encodeFloat(double(m_sim->holdingValue(point.index)) * point.scale);
}

bool Iec61850Server::writeValue(const ModelPoint &point, const QByteArray &data)
{
    if (!point.writable)
        return false;
    bool ok = false;
    const double value = Mms::decodeDataAsDouble(data, &ok);
    if (!ok)
        return false;
    if (point.source == QLatin1String("CO"))
        return m_sim->setCoilValue(point.index, value > 0.5);
    const double scaled = (qFuzzyIsNull(point.scale) ? value : value / point.scale);
    return m_sim->setHoldingValue(point.index, quint16(qRound(scaled)));
}

void Iec61850Server::handleMms(QTcpSocket *socket, const QByteArray &mms)
{
    Mms::ConfirmedPdu pdu;
    if (!Mms::parseConfirmed(mms, &pdu)) {
        PSST_LOG_WARN(QStringLiteral("IEC 61850 收到非 Confirmed-Request 报文，已忽略"));
        return;
    }

    switch (pdu.service) {
    case 0xA8: { // Initiate
        socket->write(Mms::tpkt(Mms::cotpData(Mms::buildInitiateResponse(pdu.invokeId))));
        return;
    }
    case 0xA4: { // Read
        QList<QPair<QString, QString>> vars;
        if (!Mms::parseVariableList(pdu.serviceBody, &vars))
            return;
        QList<Mms::AccessResult> results;
        for (const auto &var : vars) {
            Mms::AccessResult result;
            const ModelPoint *point = findModel(var.first, var.second);
            if (point) {
                result.success = true;
                result.data = readValue(*point);
            } else {
                result.success = false;
                result.errorCode = 3; // object-undefined
            }
            results.append(result);
        }
        socket->write(Mms::tpkt(Mms::cotpData(Mms::buildReadResponse(pdu.invokeId, results))));
        return;
    }
    case 0xA5: { // Write
        QList<QPair<QString, QString>> vars;
        QList<QByteArray> values;
        if (!Mms::parseVariableList(pdu.serviceBody, &vars)
            || !Mms::parseWriteDataList(pdu.serviceBody, &values))
            return;
        QList<bool> results;
        for (int i = 0; i < vars.size(); ++i) {
            const ModelPoint *point = findModel(vars.at(i).first, vars.at(i).second);
            const bool ok = point && i < values.size() && writeValue(*point, values.at(i));
            results.append(ok);
        }
        socket->write(Mms::tpkt(Mms::cotpData(Mms::buildWriteResponse(pdu.invokeId, results))));
        return;
    }
    case 0xA1: { // GetNameList
        int pos = 0;
        quint8 tag = 0;
        QByteArray value;
        int objectClass = -1;
        if (Mms::readTlv(pdu.serviceBody, pos, &tag, &value) && tag == 0x80)
            objectClass = Mms::readInteger(value);
        QStringList ids;
        if (objectClass == 3) {
            ids << m_domain;
        } else {
            for (const ModelPoint &point : m_points)
                ids << point.ref;
        }
        socket->write(Mms::tpkt(Mms::cotpData(Mms::buildGetNameListResponse(pdu.invokeId, ids))));
        return;
    }
    case 0xA0: { // Conclude
        socket->write(Mms::tpkt(Mms::cotpData(Mms::buildConcludeResponse(pdu.invokeId))));
        return;
    }
    default:
        PSST_LOG_WARN(QStringLiteral("IEC 61850 暂不支持的 MMS 服务 0x%1")
                          .arg(pdu.service, 2, 16, QLatin1Char('0')));
        return;
    }
}
