#pragma once

#include "common/Types.h"
#include <QObject>
#include <QHash>
#include <QReadWriteLock>

class PointTable;

// 实时内存点库：全系统唯一数据源
class RealtimeStore : public QObject
{
    Q_OBJECT
public:
    explicit RealtimeStore(PointTable *table, QObject *parent = nullptr);

    void applyEvent(const UnifiedEvent &event);
    void resetValue(int pointNo);

    PointValue value(int pointNo) const;
    QList<PointValue> snapshot() const;
    QJsonArray snapshotJson() const;

signals:
    void pointChanged(const PointValue &current, const PointValue &previous, bool changed);
    void pointUpdated(const PointValue &value);

private:
    PointTable *m_table = nullptr;
    mutable QReadWriteLock m_lock;
    QHash<int, PointValue> m_values;
};
