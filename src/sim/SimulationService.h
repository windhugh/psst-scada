#pragma once

#include <QObject>
#include <QVector>
#include <QHash>
#include <QJsonObject>
#include <QJsonArray>

class QTcpServer;
class QTcpSocket;
class DriverManager;

// 内置仿真：Modbus 从站 + DL/T860 压板 IED 控制
class SimulationService : public QObject
{
    Q_OBJECT
public:
    explicit SimulationService(DriverManager *drivers, QObject *parent = nullptr);

    void start(quint16 modbusPort);
    void stop();
    bool isRunning() const;

    QJsonObject status() const;
    void setModbusPoint(int address, double value);
    void setFault(const QString &fault);            // none / timeout / exception
    QString fault() const { return m_fault; }

    // 供 MMS Mock / 私有帧服务端复用的同一份仿真数据
    quint16 holdingValue(int index) const;
    bool coilValue(int index) const;
    bool setHoldingValue(int index, quint16 value);
    bool setCoilValue(int index, bool value);
    void setIedOptions(const QJsonObject &options); // paused/linkDown/qualityAbnormal/reportLost
    void setIedPointValue(int pointNo, double value);

private:
    void onNewConnection();
    void onReadyRead(QTcpSocket *socket);
    void onTick();
    void writeResponse(QTcpSocket *socket, quint16 tid, const QByteArray &pdu);
    void handlePdu(QTcpSocket *socket, quint16 tid, const QByteArray &pdu);
    void applyIedOption(const QString &key, bool value);

    DriverManager *m_drivers = nullptr;
    QTcpServer *m_server = nullptr;
    QHash<QTcpSocket *, QByteArray> m_buffers;
    QVector<quint16> m_holding;
    QVector<quint16> m_input;
    QVector<bool> m_coils;
    QVector<bool> m_discrete;
    quint16 m_port = 0;
    QString m_fault = QStringLiteral("none");
    int m_tick = 0;
};
