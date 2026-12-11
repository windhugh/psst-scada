#pragma once

#include "common/Types.h"
#include <QObject>
#include <QSqlDatabase>
#include <QJsonArray>

// SQLite 持久化：点表、告警、SOE、历史、审计、报文
class HistoryStore : public QObject
{
    Q_OBJECT
public:
    explicit HistoryStore(QObject *parent = nullptr);
    ~HistoryStore() override;

    bool init(const QString &dbPath, QString *error = nullptr);
    bool isOpen() const;
    QString dbPath() const { return m_path; }

    void syncPoints(const QList<PointDef> &defs);
    QList<PointDef> loadPoints();

    void appendHistory(int pointNo, double value, const QString &quality, const QString &ts);
    QJsonArray queryHistory(const QList<int> &points, const QString &from,
                            const QString &to, int limit);

    qint64 addAlarm(AlarmRecord &alarm);
    bool updateAlarm(const AlarmRecord &alarm);
    QJsonArray queryAlarms(int level, const QString &state, const QString &from,
                           const QString &to, int page, int size, int *total);

    qint64 addSoe(SoeRecord &soe);
    QJsonArray querySoe(const QString &from, const QString &to, int limit);

    void addAudit(const QString &user, const QString &action,
                  const QString &target, const QString &detail);
    QJsonArray queryAudit(int limit);

    void addMessage(const RawFrame &frame);
    QJsonArray queryMessages(const QString &channelId, const QString &protocol, int limit);

    QString historyCsv(const QList<int> &points, const QString &from, const QString &to, int limit);

private:
    bool createSchema(QString *error);
    QSqlDatabase m_db;
    QString m_path;
};
