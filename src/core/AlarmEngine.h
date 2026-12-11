#pragma once

#include "common/Types.h"
#include <QObject>
#include <QHash>

class PointTable;
class HistoryStore;

// 告警引擎：越限、变位、压板故障、链路中断、控制失败
class AlarmEngine : public QObject
{
    Q_OBJECT
public:
    AlarmEngine(PointTable *table, HistoryStore *store, QObject *parent = nullptr);

    bool acknowledge(qint64 id, const QString &user, QString *error = nullptr);
    int activeCount() const { return m_active.size(); }

public slots:
    void onPointChanged(const PointValue &current, const PointValue &previous, bool changed);
    void onLinkState(const QString &channelId, bool online, const QString &reason);
    void onCommandResult(const QString &channelId, int pointNo, bool ok, const QString &message);
    void onDecodeError(const QString &channelId, const QString &message);

signals:
    void alarmRaised(const AlarmRecord &alarm);
    void alarmChanged(const AlarmRecord &alarm);

private:
    void raise(const QString &key, int pointNo, int level, const QString &type,
               const QString &text, double value);
    void recover(const QString &key);
    QString pointName(int pointNo) const;

    PointTable *m_table = nullptr;
    HistoryStore *m_store = nullptr;
    QHash<QString, AlarmRecord> m_active;
};
