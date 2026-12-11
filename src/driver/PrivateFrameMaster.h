#pragma once

#include "IProtocolDriver.h"
#include <QThread>
#include <QList>
#include <QMutex>
#include <QSharedPointer>
#include <QAtomicInt>

// 私有帧客户端：AA55 帧头 + 可配置 CRC/端序，承载读线圈/读寄存器/写单点
class PrivateFrameMaster : public IProtocolDriver
{
    Q_OBJECT
public:
    PrivateFrameMaster(const ChannelConfig &config, const QList<PointDef> &points,
                       QObject *parent = nullptr);
    ~PrivateFrameMaster() override;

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
    bool transact(quint8 func, const QByteArray &data, QByteArray *response, QString *error);
    bool readPoint(const PointDef &def, double *raw, QString *quality, QString *error);
    bool writeDirect(const PointDef &def, double value, QString *error);
    bool processCommands();

    QList<PointDef> m_points;
    QThread *m_thread = nullptr;
    QAtomicInt m_running{0};
    mutable QMutex m_cmdMutex;
    QList<QSharedPointer<Command>> m_commands;
    QString m_lastErrorText;
    bool m_crc = true;
    bool m_littleEndian = true;
};
