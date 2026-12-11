#pragma once

#include "common/Types.h"
#include "fep/store/FepStore.h"

#include <QObject>
#include <QHash>
#include <QJsonObject>
#include <QString>

class QTcpServer;
class QTcpSocket;
class MappingTable;
class CommandExecutor;

namespace Iec104 {
struct Asdu;
}

// IEC 60870-5-104 服务端（受控站）：STARTDT/STOPDT/TESTFR、总召全量上送、变化量上送
class Iec104Server : public QObject
{
    Q_OBJECT
public:
    explicit Iec104Server(QObject *parent = nullptr);
    ~Iec104Server() override;

    bool listen(const QString &host, quint16 port, QString *error = nullptr);
    void close();
    bool isListening() const;

    void setCommonAddress(int commonAddress) { m_commonAddress = commonAddress; }
    void setLinkParams(int k, int w) { m_k = k; m_w = w; }
    void setMapping(const MappingTable *mapping) { m_mapping = mapping; }
    void setStore(const FepStore *store) { m_store = store; }
    void setCommandExecutor(CommandExecutor *executor) { m_command = executor; }

    QJsonObject statistics() const;

public slots:
    // 装置侧值变化时按映射主动上送（遥测按死区抑制）
    void onPointChanged(const FepValue &value);
    // 遥控/遥调执行结果回报
    void onCommandFinished(int ioa, bool ok, const QString &message);

signals:
    void frameCaptured(const RawFrame &frame);

private slots:
    void onNewConnection();

private:
    struct Client
    {
        QTcpSocket *socket = nullptr;
        QByteArray buffer;
        quint16 sendSeq = 0;
        quint16 recvSeq = 0;
        bool started = false;
        int unacked = 0;
        // 预置状态（每连接单命令）
        int pendingIoa = -1;
        double pendingValue = 0;
        bool pendingSetpoint = false;
        qint64 pendingDeadline = 0;
    };

    struct LastSent
    {
        double value = 0;
        QString quality;
    };

    struct Execution
    {
        QTcpSocket *socket = nullptr;
        int typeId = 0;
        double value = 0;
    };

    void handleFrame(Client *client, const QByteArray &frame);
    void handleAsdu(Client *client, const QByteArray &asdu);
    void handleCommand(Client *client, const Iec104::Asdu &asdu);
    void sendCommandTerm(Client *client, int typeId, int ioa, bool ok, bool select, double value);
    void sendInterrogationData(Client *client);
    void sendASDU(Client *client, const QByteArray &asdu);
    void sendSFrame(Client *client);
    void sendUFrame(Client *client, quint8 type);
    void capture(const QString &dir, const QByteArray &data, const QString &summary);
    void dropClient(QTcpSocket *socket);

    QTcpServer *m_server = nullptr;
    const MappingTable *m_mapping = nullptr;
    const FepStore *m_store = nullptr;
    CommandExecutor *m_command = nullptr;
    QHash<QTcpSocket *, Client *> m_clients;
    QHash<int, LastSent> m_lastSent;
    QHash<int, Execution> m_executions;
    int m_commonAddress = 1;
    int m_k = 12;
    int m_w = 8;
    quint64 m_rxFrames = 0;
    quint64 m_txFrames = 0;
    quint64 m_giCount = 0;
    quint64 m_suppressed = 0;
    quint64 m_commandCount = 0;
    QString m_lastGiTime;
};
