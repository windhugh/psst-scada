#pragma once

#include "IProtocolDriver.h"
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QSharedPointer>
#include <QAtomicInt>

class QTcpSocket;

// IEC 60870-5-104 主站：STARTDT / 总召 / 监视方向 ASDU / 遥控遥调
class Iec104Master : public IProtocolDriver
{
    Q_OBJECT
public:
    Iec104Master(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent = nullptr);
    ~Iec104Master() override;

    void start() override;
    void stop() override;
    bool writePoint(int pointNo, double value, QString *error = nullptr) override;
    QJsonObject statistics() const override;

private:
    struct Command {
        int pointNo = 0;
        double value = 0;
        int ioa = 0;
        bool done = false;
        bool ok = false;
        QString message;
    };

    void run();
    bool pump(int timeoutMs);
    void handleApdu(const QByteArray &apdu);
    void handleAsdu(const QByteArray &asdu);
    void sendIFrame(const QByteArray &asdu);
    void sendSFrame();
    void sendUFrame(quint8 type);
    bool waitConfirm(int ioa, bool expectSelect, int timeoutMs, QString *error);
    QByteArray buildCommandAsdu(int type, int ioa, double value, bool select);
    static QByteArray buildGiAsdu();
    static QByteArray buildClockSyncAsdu();
    QByteArray buildAsduHeader(char typeId, int cause, int commonAddress, int count, bool sq);
    void processCommands();
    void emitPoint(int ioa, double raw, const QString &quality, const QString &timestamp);
    static int parseIoa(const QString &ref);
    static QString parseCp56(const QByteArray &data, int offset);
    PointDef pointByIoa(int ioa) const;

    QTcpSocket *m_socket = nullptr;
    QByteArray m_rxBuffer;   // 跨 pump 调用的接收缓冲，避免半帧被丢弃
    QList<PointDef> m_points;
    QThread *m_thread = nullptr;
    QAtomicInt m_running{0};
    quint16 m_sendSeq = 0;
    quint16 m_recvSeq = 0;
    mutable QMutex m_cmdMutex;
    QWaitCondition m_cmdCond;
    QList<QSharedPointer<Command>> m_commands;
    int m_confirmIoa = -1;
    int m_confirmCause = 0;
    bool m_confirmNegative = false;
    bool m_confirmSelect = false;
    QString m_lastErrorText;
    qint64 m_lastTxMs = 0;
    // 对时状态（C_CS_NA_1）；由驱动线程写入，统计接口加锁读取
    QString m_clockSyncState = QStringLiteral("never");
    QString m_clockSyncSentAt;
    QString m_clockSyncAckedAt;
    QString m_clockSyncPeerTime;
};
