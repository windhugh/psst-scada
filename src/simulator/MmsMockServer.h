#pragma once

#include <QObject>
#include <QHash>
#include <QByteArray>

class QTcpServer;
class QTcpSocket;
class SimulationService;

// 简化 MMS Mock 服务端：JSON 行报文模拟 IED 数据访问（非 ISO 9506 BER）
// 读请求 {"id":"HR:0"} -> {"id":"HR:0","value":221.5,"quality":"valid"}
// 写请求 {"id":"CO:0","value":1} -> {"id":"CO:0","ok":true}
class MmsMockServer : public QObject
{
    Q_OBJECT
public:
    explicit MmsMockServer(SimulationService *sim, QObject *parent = nullptr);

    bool start(const QString &host, quint16 port);
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void handleLine(QTcpSocket *socket, const QByteArray &line);

    SimulationService *m_sim = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    quint16 m_port = 0;
};
