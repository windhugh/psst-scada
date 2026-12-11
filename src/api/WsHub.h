#pragma once

#include <QObject>
#include <QJsonObject>
#include <QList>

class QWebSocketServer;
class QWebSocket;

// WebSocket 推送：实时值、告警、SOE、报文、通道状态
class WsHub : public QObject
{
    Q_OBJECT
public:
    explicit WsHub(QObject *parent = nullptr);
    ~WsHub() override;

    bool start(quint16 port);
    void broadcast(const QJsonObject &message);
    int clientCount() const { return m_clients.size(); }

private:
    QWebSocketServer *m_server = nullptr;
    QList<QWebSocket *> m_clients;
};
