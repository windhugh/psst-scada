#pragma once

#include "common/Types.h"

#include <QHash>
#include <QObject>
#include <QString>

class IProtocolDriver;
class MappingTable;

// 前置机遥控/遥调执行器：按 IOA 找到装置点，校验后异步写点并回报结果
class CommandExecutor : public QObject
{
    Q_OBJECT
public:
    explicit CommandExecutor(QObject *parent = nullptr);

    void setMapping(const MappingTable *mapping) { m_mapping = mapping; }
    void setPoints(const QList<PointDef> &points);
    void addDriver(IProtocolDriver *driver);

    // 预置校验：映射存在、类型匹配、通道在线、值域合法
    bool prepare(int ioa, double value, bool setpoint, QString *error = nullptr) const;
    // 执行：异步写点，结果通过 finished 回报
    void execute(int ioa, double value, bool setpoint);

signals:
    void finished(int ioa, bool ok, const QString &message);

private slots:
    void onCommandResult(const QString &channelId, int pointNo, bool ok, const QString &message);

private:
    struct Pending
    {
        int ioa = 0;
        quint64 token = 0;
    };

    const MappingTable *m_mapping = nullptr;
    QHash<int, PointDef> m_points;
    QHash<QString, IProtocolDriver *> m_drivers;
    QHash<int, Pending> m_pending; // 装置点号 -> 待回报命令
    quint64 m_nextToken = 1;
};
