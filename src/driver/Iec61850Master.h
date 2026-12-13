#pragma once

#include "IProtocolDriver.h"

#include <QThread>
#include <QMutex>
#include <QAtomicInt>
#include <QSharedPointer>
#include <QList>

class QTcpSocket;

// 极简 IEC 61850 MMS 客户端：COTP 建链 + MMS Initiate，周期 Read 采集，YK/YT 走 MMS Write
// 仅支持本系统模拟器提供的最小数据模型，不含报告订阅、SCL、文件服务
class Iec61850Master : public IProtocolDriver
{
    Q_OBJECT
public:
    Iec61850Master(const ChannelConfig &config, const QList<PointDef> &points,
                   QObject *parent = nullptr);
    ~Iec61850Master() override;

    void start() override;
    void stop() override;
    bool writePoint(int pointNo, double value, QString *error = nullptr) override;
    QJsonObject statistics() const override;

private:
    struct Command
    {
        int pointNo = 0;
        double value = 0;
    };

    struct Ref
    {
        int pointNo = 0;
        QString domain;
        QString item;
        QString type;
        double scale = 1.0;
        double offset = 0.0;
    };

    void pollLoop();
    bool ensureSession(QTcpSocket *socket, QString *error);
    bool readAll(QTcpSocket *socket, QString *error);
    bool writeOne(QTcpSocket *socket, const Ref &ref, double value, QString *error);
    bool processCommands(QTcpSocket *socket);
    bool exchange(QTcpSocket *socket, const QByteArray &mms, QByteArray *response,
                  const QString &summary, QString *error);
    static bool readTpkt(QTcpSocket *socket, int timeoutMs, QByteArray *cotp, QString *error);
    int nextInvoke();

    QList<Ref> m_refs;
    QThread *m_thread = nullptr;
    QAtomicInt m_running{0};
    QAtomicInt m_invoke{1};
    mutable QMutex m_cmdMutex;
    QList<QSharedPointer<Command>> m_commands;
    QString m_lastErrorText;
};
