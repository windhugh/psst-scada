#include "WsHub.h"
#include "common/Logger.h"

#include <QWebSocketServer>
#include <QWebSocket>
#include <QJsonDocument>

WsHub::WsHub(QObject *parent)
    : QObject(parent)
{
}

WsHub::~WsHub()
{
    for (QWebSocket *client : m_clients)
        client->deleteLater();
    if (m_server)
        m_server->close();
}

bool WsHub::start(quint16 port)
{
    m_server = new QWebSocketServer(QStringLiteral("PSST"), QWebSocketServer::NonSecureMode, this);
    connect(m_server, &QWebSocketServer::newConnection, this, [this]() {
        while (m_server->hasPendingConnections()) {
            QWebSocket *client = m_server->nextPendingConnection();
            m_clients.append(client);
            connect(client, &QWebSocket::textMessageReceived, this, [client](const QString &text) {
                Q_UNUSED(text)
                // 客户端订阅消息（V1.1 默认全量推送）
            });
            connect(client, &QWebSocket::disconnected, this, [this, client]() {
                m_clients.removeAll(client);
                client->deleteLater();
            });
            client->sendTextMessage(QStringLiteral("{\"type\":\"heartbeat\"}"));
        }
    });

    if (!m_server->listen(QHostAddress::Any, port)) {
        PSST_LOG_ERROR(QStringLiteral("WebSocket 监听失败: %1").arg(m_server->errorString()));
        return false;
    }
    PSST_LOG_INFO(QStringLiteral("WebSocket 已监听 0.0.0.0:%1").arg(port));
    return true;
}

void WsHub::broadcast(const QJsonObject &message)
{
    if (m_clients.isEmpty())
        return;
    const QString text = QString::fromUtf8(QJsonDocument(message).toJson(QJsonDocument::Compact));
    for (QWebSocket *client : std::as_const(m_clients)) {
        if (client->isValid())
            client->sendTextMessage(text);
    }
}
