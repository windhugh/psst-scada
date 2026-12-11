#pragma once

#include "IProtocolDriver.h"
#include <QThread>
#include <QList>
#include <QMutex>
#include <QWaitCondition>
#include <QSharedPointer>
#include <QAtomicInt>

// Modbus TCP 主站：轮询 + 写点（FC1/2/3/4/5/6/16）
class ModbusTcpMaster : public IProtocolDriver
{
    Q_OBJECT
public:
    ModbusTcpMaster(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent = nullptr);
    ~ModbusTcpMaster() override;

    void start() override;
    void stop() override;
    bool writePoint(int pointNo, double value, QString *error = nullptr) override;
    QJsonObject statistics() const override;

private:
    struct Command {
        int pointNo = 0;
        double value = 0;
        bool done = false;
        bool ok = false;
        QString message;
    };

    enum class Area { Coil, DiscreteInput, Holding, Input };

    void pollLoop();
    static bool parseRef(const QString &ref, Area *area, int *address, QString *dataType, QString *byteOrder);
    bool readPoint(const PointDef &def, double *raw, QString *quality, QString *error);
    bool writeDirect(const PointDef &def, double value, QString *error);
    bool processCommands();
    quint16 nextTransaction() { return m_transaction = (m_transaction + 1) & 0xFFFF; }
    bool transact(const QByteArray &pdu, QByteArray *response, QString *error);

    QList<PointDef> m_points;
    QThread *m_thread = nullptr;
    QAtomicInt m_running{0};
    mutable QMutex m_cmdMutex;
    QWaitCondition m_cmdCond;
    QList<QSharedPointer<Command>> m_commands;
    quint16 m_transaction = 0;
    QString m_lastErrorText;
};
