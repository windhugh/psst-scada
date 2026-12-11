#include "MmsMockServer.h"

#include "common/Logger.h"
#include "sim/SimulationService.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDateTime>
#include <QtMath>

MmsMockServer::MmsMockServer(SimulationService *sim, QObject *parent)
    : QObject(parent), m_sim(sim)
{
}

bool MmsMockServer::start(const QString &host, quint16 port)
{
    if (m_server)
        return true;
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &MmsMockServer::onNewConnection);

    QHostAddress address(QHostAddress::LocalHost);
    if (!host.isEmpty() && host != QLatin1String("0.0.0.0"))
        address.setAddress(host);
    else if (host == QLatin1String("0.0.0.0"))
        address = QHostAddress::Any;

    if (!m_server->listen(address, port)) {
        PSST_LOG_ERROR(QStringLiteral("MMS Mock 监听失败 %1:%2: %3")
                           .arg(address.toString()).arg(port).arg(m_server->errorString()));
        delete m_server;
        m_server = nullptr;
        return false;
    }
    m_port = port;
    PSST_LOG_INFO(QStringLiteral("MMS Mock 服务端已启动 %1:%2（JSON 行）")
                      .arg(address.toString()).arg(port));
    return true;
}

void MmsMockServer::stop()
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
    PSST_LOG_INFO(QStringLiteral("MMS Mock 服务端已停止"));
}

bool MmsMockServer::isRunning() const
{
    return m_server && m_server->isListening();
}

void MmsMockServer::onNewConnection()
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

void MmsMockServer::onReadyRead(QTcpSocket *socket)
{
    if (m_sim->fault() == QLatin1String("timeout"))
        return;
    QByteArray &buf = m_buffers[socket];
    buf.append(socket->readAll());
    while (true) {
        const int idx = buf.indexOf('\n');
        if (idx < 0)
            break;
        const QByteArray line = buf.left(idx);
        buf.remove(0, idx + 1);
        handleLine(socket, line);
    }
}

void MmsMockServer::handleLine(QTcpSocket *socket, const QByteArray &line)
{
    const QJsonDocument doc = QJsonDocument::fromJson(line);
    if (!doc.isObject())
        return;

    if (m_sim->fault() == QLatin1String("exception")) {
        socket->write(QByteArrayLiteral("{\"error\":\"exception\"}\n"));
        return;
    }

    const QJsonObject req = doc.object();
    const QString id = req.value(QStringLiteral("id")).toString();
    const QStringList parts = id.split(QLatin1Char(':'));
    if (parts.size() != 2) {
        socket->write(QByteArrayLiteral("{\"error\":\"bad id\"}\n"));
        return;
    }
    const QString area = parts.at(0).toUpper();
    bool ok = false;
    const int index = parts.at(1).toInt(&ok);
    if (!ok || index < 0) {
        socket->write(QByteArrayLiteral("{\"error\":\"bad id\"}\n"));
        return;
    }

    const bool isWrite = req.contains(QStringLiteral("value"));
    QJsonObject resp;
    resp.insert(QStringLiteral("id"), id);

    if (area == QLatin1String("HR")) {
        if (isWrite) {
            const bool stored = m_sim->setHoldingValue(
                index, quint16(qRound(req.value(QStringLiteral("value")).toDouble())));
            resp.insert(QStringLiteral("ok"), stored);
        } else {
            resp.insert(QStringLiteral("value"), int(m_sim->holdingValue(index)));
            resp.insert(QStringLiteral("quality"), QStringLiteral("valid"));
        }
    } else if (area == QLatin1String("CO")) {
        if (isWrite) {
            const bool stored = m_sim->setCoilValue(
                index, req.value(QStringLiteral("value")).toDouble() > 0);
            resp.insert(QStringLiteral("ok"), stored);
        } else {
            resp.insert(QStringLiteral("value"), m_sim->coilValue(index) ? 1 : 0);
            resp.insert(QStringLiteral("quality"), QStringLiteral("valid"));
        }
    } else {
        resp = QJsonObject{{QStringLiteral("error"), QStringLiteral("unknown area")}};
    }

    resp.insert(QStringLiteral("ts"),
                QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    socket->write(QJsonDocument(resp).toJson(QJsonDocument::Compact));
    socket->write("\n");
}
