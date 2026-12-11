#pragma once

#include "IProtocolDriver.h"
#include <QThread>
#include <QList>
#include <QMutex>
#include <QWaitCondition>
#include <QSharedPointer>
#include <QAtomicInt>
#include <QJsonObject>

// MMS Mock 客户端：JSON 行请求/响应（简化接口，非 ISO 9506 BER）
class MmsMockMaster : public IProtocolDriver
{
    Q_OBJECT
public:
    MmsMockMaster(const ChannelConfig &config, const QList<PointDef> &points,
                  QObject *parent = nullptr);
    ~MmsMockMaster() override;

    void start() override;
    void stop() override;
    bool writePoint(int pointNo, double value, QString *error = nullptr) override;
    QJsonObject statistics() const override;

private:
    struct Command {
        int pointNo = 0;
        double value = 0;
    };

    void pollLoop();
    static bool parseRef(const QString &ref, QString *area, int *index);
    bool transact(const QJsonObject &request, QJsonObject *response, QString *error);
    bool readPoint(const PointDef &def, double *raw, QString *quality, QString *error);
    bool writeDirect(const PointDef &def, double value, QString *error);
    bool processCommands();

    QList<PointDef> m_points;
    QThread *m_thread = nullptr;
    QAtomicInt m_running{0};
    mutable QMutex m_cmdMutex;
    QWaitCondition m_cmdCond;
    QList<QSharedPointer<Command>> m_commands;
    QString m_lastErrorText;
};
