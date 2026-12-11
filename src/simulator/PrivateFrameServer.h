#pragma once

#include <QObject>
#include <QHash>
#include <QByteArray>

class QTcpServer;
class QTcpSocket;
class SimulationService;

// 私有帧服务端：自定义帧格式承载读线圈/读寄存器/写单点
// 帧：AA55 | len(u16) | addr(u16) | func(u8) | data | crc16(u16)
class PrivateFrameServer : public QObject
{
    Q_OBJECT
public:
    explicit PrivateFrameServer(SimulationService *sim, QObject *parent = nullptr);

    bool start(const QString &host, quint16 port, bool crc, bool littleEndian);
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }
    bool crcEnabled() const { return m_crc; }
    bool littleEndian() const { return m_littleEndian; }

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void handleFrame(QTcpSocket *socket, quint8 func, const QByteArray &data);

    SimulationService *m_sim = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    quint16 m_port = 0;
    bool m_crc = true;
    bool m_littleEndian = true;
};
