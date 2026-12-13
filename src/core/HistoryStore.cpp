#include "HistoryStore.h"
#include <algorithm>
#include "common/JsonUtils.h"
#include "common/Logger.h"

#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QVariant>
#include <QTextStream>

HistoryStore::HistoryStore(QObject *parent)
    : QObject(parent)
{
}

HistoryStore::~HistoryStore()
{
    if (m_db.isOpen())
        m_db.close();
    m_db = QSqlDatabase();
    QSqlDatabase::removeDatabase(QStringLiteral("psst"));
}

bool HistoryStore::init(const QString &dbPath, QString *error)
{
    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    m_path = dbPath;

    m_db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("psst"));
    m_db.setDatabaseName(dbPath);
    if (!m_db.open()) {
        if (error) *error = QStringLiteral("数据库打开失败: %1").arg(m_db.lastError().text());
        return false;
    }
    return createSchema(error);
}

bool HistoryStore::createSchema(QString *error)
{
    // 数据库结构版本：升级时递增，并按版本执行增量迁移
    static constexpr int kSchemaVersion = 1;

    QSqlQuery ver(m_db);
    if (!ver.exec(QStringLiteral("PRAGMA user_version")) || !ver.next()) {
        if (error) *error = QStringLiteral("读取数据库版本失败: %1").arg(ver.lastError().text());
        return false;
    }
    const int current = ver.value(0).toInt();
    if (current > kSchemaVersion) {
        if (error)
            *error = QStringLiteral("数据库版本 %1 高于程序支持的版本 %2，请升级程序")
                         .arg(current)
                         .arg(kSchemaVersion);
        return false;
    }
    if (current == kSchemaVersion)
        return true;

    const QStringList ddl{
        QStringLiteral("CREATE TABLE IF NOT EXISTS point_def("
                       "point_no INTEGER PRIMARY KEY, name TEXT, type TEXT, channel_id TEXT,"
                       "protocol TEXT, ref TEXT, unit TEXT, scale REAL DEFAULT 1, offset REAL DEFAULT 0,"
                       "limit_hh REAL, limit_h REAL, limit_l REAL, limit_ll REAL,"
                       "group_name TEXT, raw_base INTEGER DEFAULT 0)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS alarm("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER, level INTEGER,"
                       "type TEXT, text TEXT, value REAL, occur_time TEXT, ack_time TEXT,"
                       "ack_user TEXT, recover_time TEXT, state TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS soe("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER, old_value REAL,"
                       "new_value REAL, raw_value INTEGER, quality TEXT, occur_time TEXT,"
                       "receive_time TEXT, channel_id TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS history("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER, value REAL,"
                       "quality TEXT, ts TEXT)"),
        QStringLiteral("CREATE INDEX IF NOT EXISTS idx_history_ts ON history(point_no, ts)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS audit("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, user TEXT, action TEXT,"
                       "target TEXT, detail TEXT, ts TEXT)"),
        QStringLiteral("CREATE TABLE IF NOT EXISTS message_log("
                       "id INTEGER PRIMARY KEY AUTOINCREMENT, channel_id TEXT, protocol TEXT,"
                       "dir TEXT, hex TEXT, summary TEXT, ts TEXT)")
    };

    for (const QString &sql : ddl) {
        QSqlQuery q(m_db);
        if (!q.exec(sql)) {
            if (error) *error = QStringLiteral("建表失败: %1").arg(q.lastError().text());
            return false;
        }
    }

    QSqlQuery setVer(m_db);
    if (!setVer.exec(QStringLiteral("PRAGMA user_version = %1").arg(kSchemaVersion))) {
        if (error) *error = QStringLiteral("写入数据库版本失败: %1").arg(setVer.lastError().text());
        return false;
    }
    PSST_LOG_INFO(QStringLiteral("数据库结构已升级到版本 %1").arg(kSchemaVersion));
    return true;
}

bool HistoryStore::isOpen() const
{
    return m_db.isOpen();
}

void HistoryStore::syncPoints(const QList<PointDef> &defs)
{
    if (!m_db.isOpen())
        return;
    m_db.transaction();
    QSqlQuery del(m_db);
    del.exec(QStringLiteral("DELETE FROM point_def"));
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO point_def(point_no,name,type,channel_id,protocol,ref,unit,scale,offset,"
        "limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base)"
        " VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?,?)"));
    for (const PointDef &d : defs) {
        q.addBindValue(d.pointNo);
        q.addBindValue(d.name);
        q.addBindValue(d.type);
        q.addBindValue(d.channelId);
        q.addBindValue(d.protocol);
        q.addBindValue(d.ref);
        q.addBindValue(d.unit);
        q.addBindValue(d.scale);
        q.addBindValue(d.offset);
        q.addBindValue(d.hasLimits ? d.limitHH : QVariant());
        q.addBindValue(d.hasLimits ? d.limitH : QVariant());
        q.addBindValue(d.hasLimits ? d.limitL : QVariant());
        q.addBindValue(d.hasLimits ? d.limitLL : QVariant());
        q.addBindValue(d.groupName);
        q.addBindValue(d.rawBase);
        q.exec();
    }
    m_db.commit();
}

QList<PointDef> HistoryStore::loadPoints()
{
    QList<PointDef> out;
    if (!m_db.isOpen())
        return out;
    QSqlQuery q(QStringLiteral("SELECT point_no,name,type,channel_id,protocol,ref,unit,scale,"
                               "offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base FROM point_def"),
                m_db);
    while (q.next()) {
        PointDef d;
        d.pointNo = q.value(0).toInt();
        d.name = q.value(1).toString();
        d.type = q.value(2).toString();
        d.channelId = q.value(3).toString();
        d.protocol = q.value(4).toString();
        d.ref = q.value(5).toString();
        d.unit = q.value(6).toString();
        d.scale = q.value(7).toDouble();
        d.offset = q.value(8).toDouble();
        d.hasLimits = !q.value(9).isNull() || !q.value(10).isNull();
        d.limitHH = q.value(9).toDouble();
        d.limitH = q.value(10).toDouble();
        d.limitL = q.value(11).toDouble();
        d.limitLL = q.value(12).toDouble();
        d.groupName = q.value(13).toString();
        d.rawBase = q.value(14).toInt();
        out.append(d);
    }
    std::sort(out.begin(), out.end(), [](const PointDef &a, const PointDef &b) {
        return a.pointNo < b.pointNo;
    });
    return out;
}

void HistoryStore::appendHistory(int pointNo, double value, const QString &quality, const QString &ts)
{
    if (!m_db.isOpen())
        return;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT INTO history(point_no,value,quality,ts) VALUES(?,?,?,?)"));
    q.addBindValue(pointNo);
    q.addBindValue(value);
    q.addBindValue(quality);
    q.addBindValue(ts);
    q.exec();
}

QJsonArray HistoryStore::queryHistory(const QList<int> &points, const QString &from,
                                      const QString &to, int limit)
{
    QJsonArray arr;
    if (!m_db.isOpen())
        return arr;

    QString sql = QStringLiteral("SELECT point_no,value,quality,ts FROM history WHERE ts>=? AND ts<=?");
    if (!points.isEmpty()) {
        QStringList ph;
        for (int i = 0; i < points.size(); ++i)
            ph << QStringLiteral("?");
        sql += QStringLiteral(" AND point_no IN (%1)").arg(ph.join(QLatin1Char(',')));
    }
    sql += QStringLiteral(" ORDER BY ts ASC LIMIT ?");

    QSqlQuery q(m_db);
    q.prepare(sql);
    q.addBindValue(from);
    q.addBindValue(to);
    for (int p : points)
        q.addBindValue(p);
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            arr.append(QJsonObject{
                {QStringLiteral("pointNo"), q.value(0).toInt()},
                {QStringLiteral("value"), q.value(1).toDouble()},
                {QStringLiteral("quality"), q.value(2).toString()},
                {QStringLiteral("timestamp"), q.value(3).toString()}
            });
        }
    }
    return arr;
}

qint64 HistoryStore::addAlarm(AlarmRecord &alarm)
{
    if (!m_db.isOpen())
        return 0;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO alarm(point_no,level,type,text,value,occur_time,ack_time,ack_user,"
        "recover_time,state) VALUES(?,?,?,?,?,?,?,?,?,?)"));
    q.addBindValue(alarm.pointNo);
    q.addBindValue(alarm.level);
    q.addBindValue(alarm.type);
    q.addBindValue(alarm.text);
    q.addBindValue(alarm.value);
    q.addBindValue(alarm.occurTime);
    q.addBindValue(alarm.ackTime);
    q.addBindValue(alarm.ackUser);
    q.addBindValue(alarm.recoverTime);
    q.addBindValue(alarm.state);
    if (!q.exec()) {
        PSST_LOG_WARN(QStringLiteral("告警写入失败: %1").arg(q.lastError().text()));
        return 0;
    }
    alarm.id = q.lastInsertId().toLongLong();
    return alarm.id;
}

bool HistoryStore::updateAlarm(const AlarmRecord &alarm)
{
    if (!m_db.isOpen())
        return false;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("UPDATE alarm SET ack_time=?, ack_user=?, recover_time=?, state=? WHERE id=?"));
    q.addBindValue(alarm.ackTime);
    q.addBindValue(alarm.ackUser);
    q.addBindValue(alarm.recoverTime);
    q.addBindValue(alarm.state);
    q.addBindValue(alarm.id);
    return q.exec();
}

QJsonArray HistoryStore::queryAlarms(int level, const QString &state, const QString &from,
                                     const QString &to, int page, int size, int *total)
{
    QJsonArray arr;
    if (!m_db.isOpen())
        return arr;

    QString where = QStringLiteral(" WHERE 1=1");
    if (level > 0)
        where += QStringLiteral(" AND level=%1").arg(level);
    if (!state.isEmpty())
        where += QStringLiteral(" AND state='%1'").arg(state);
    if (!from.isEmpty())
        where += QStringLiteral(" AND occur_time>='%1'").arg(from);
    if (!to.isEmpty())
        where += QStringLiteral(" AND occur_time<='%1'").arg(to);

    if (total) {
        QSqlQuery c(m_db);
        c.exec(QStringLiteral("SELECT COUNT(*) FROM alarm") + where);
        if (c.next())
            *total = c.value(0).toInt();
    }

    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id,point_no,level,type,text,value,occur_time,ack_time,"
                             "ack_user,recover_time,state FROM alarm")
              + where + QStringLiteral(" ORDER BY id DESC LIMIT ? OFFSET ?"));
    q.addBindValue(size);
    q.addBindValue((page - 1) * size);
    if (q.exec()) {
        while (q.next()) {
            arr.append(QJsonObject{
                {QStringLiteral("id"), q.value(0).toLongLong()},
                {QStringLiteral("pointNo"), q.value(1).toInt()},
                {QStringLiteral("level"), q.value(2).toInt()},
                {QStringLiteral("type"), q.value(3).toString()},
                {QStringLiteral("text"), q.value(4).toString()},
                {QStringLiteral("value"), q.value(5).toDouble()},
                {QStringLiteral("occurTime"), q.value(6).toString()},
                {QStringLiteral("ackTime"), q.value(7).toString()},
                {QStringLiteral("ackUser"), q.value(8).toString()},
                {QStringLiteral("recoverTime"), q.value(9).toString()},
                {QStringLiteral("state"), q.value(10).toString()}
            });
        }
    }
    return arr;
}

qint64 HistoryStore::addSoe(SoeRecord &soe)
{
    if (!m_db.isOpen())
        return 0;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral(
        "INSERT INTO soe(point_no,old_value,new_value,raw_value,quality,occur_time,"
        "receive_time,channel_id) VALUES(?,?,?,?,?,?,?,?)"));
    q.addBindValue(soe.pointNo);
    q.addBindValue(soe.oldValue);
    q.addBindValue(soe.newValue);
    q.addBindValue(soe.rawValue);
    q.addBindValue(soe.quality);
    q.addBindValue(soe.occurTime);
    q.addBindValue(soe.receiveTime);
    q.addBindValue(soe.channelId);
    if (q.exec())
        soe.id = q.lastInsertId().toLongLong();
    return soe.id;
}

QJsonArray HistoryStore::querySoe(const QString &from, const QString &to, int limit)
{
    QJsonArray arr;
    if (!m_db.isOpen())
        return arr;
    QString sql = QStringLiteral("SELECT id,point_no,old_value,new_value,raw_value,quality,"
                                 "occur_time,receive_time,channel_id FROM soe WHERE 1=1");
    if (!from.isEmpty())
        sql += QStringLiteral(" AND occur_time>='%1'").arg(from);
    if (!to.isEmpty())
        sql += QStringLiteral(" AND occur_time<='%1'").arg(to);
    sql += QStringLiteral(" ORDER BY id DESC LIMIT ?");
    QSqlQuery q(m_db);
    q.prepare(sql);
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            arr.append(QJsonObject{
                {QStringLiteral("id"), q.value(0).toLongLong()},
                {QStringLiteral("pointNo"), q.value(1).toInt()},
                {QStringLiteral("oldValue"), q.value(2).toDouble()},
                {QStringLiteral("newValue"), q.value(3).toDouble()},
                {QStringLiteral("rawValue"), q.value(4).toDouble()},
                {QStringLiteral("quality"), q.value(5).toString()},
                {QStringLiteral("occurTime"), q.value(6).toString()},
                {QStringLiteral("receiveTime"), q.value(7).toString()},
                {QStringLiteral("channelId"), q.value(8).toString()}
            });
        }
    }
    return arr;
}

void HistoryStore::addAudit(const QString &user, const QString &action,
                            const QString &target, const QString &detail)
{
    if (!m_db.isOpen())
        return;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT INTO audit(user,action,target,detail,ts) VALUES(?,?,?,?,?)"));
    q.addBindValue(user);
    q.addBindValue(action);
    q.addBindValue(target);
    q.addBindValue(detail);
    q.addBindValue(QDateTime::currentDateTime().toString(Qt::ISODateWithMs));
    q.exec();
}

QJsonArray HistoryStore::queryAudit(int limit)
{
    QJsonArray arr;
    if (!m_db.isOpen())
        return arr;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("SELECT id,user,action,target,detail,ts FROM audit ORDER BY id DESC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            arr.append(QJsonObject{
                {QStringLiteral("id"), q.value(0).toLongLong()},
                {QStringLiteral("user"), q.value(1).toString()},
                {QStringLiteral("action"), q.value(2).toString()},
                {QStringLiteral("target"), q.value(3).toString()},
                {QStringLiteral("detail"), q.value(4).toString()},
                {QStringLiteral("timestamp"), q.value(5).toString()}
            });
        }
    }
    return arr;
}

void HistoryStore::addMessage(const RawFrame &frame)
{
    if (!m_db.isOpen())
        return;
    QSqlQuery q(m_db);
    q.prepare(QStringLiteral("INSERT INTO message_log(channel_id,protocol,dir,hex,summary,ts)"
                             " VALUES(?,?,?,?,?,?)"));
    q.addBindValue(frame.channelId);
    q.addBindValue(frame.protocol);
    q.addBindValue(frame.dir);
    q.addBindValue(frame.hex);
    q.addBindValue(frame.summary);
    q.addBindValue(frame.timestamp);
    q.exec();
}

QJsonArray HistoryStore::queryMessages(const QString &channelId, const QString &protocol, int limit)
{
    QJsonArray arr;
    if (!m_db.isOpen())
        return arr;
    QString sql = QStringLiteral("SELECT channel_id,protocol,dir,hex,summary,ts FROM message_log WHERE 1=1");
    if (!channelId.isEmpty())
        sql += QStringLiteral(" AND channel_id='%1'").arg(channelId);
    if (!protocol.isEmpty())
        sql += QStringLiteral(" AND protocol='%1'").arg(protocol);
    sql += QStringLiteral(" ORDER BY id DESC LIMIT ?");
    QSqlQuery q(m_db);
    q.prepare(sql);
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next()) {
            arr.append(QJsonObject{
                {QStringLiteral("channelId"), q.value(0).toString()},
                {QStringLiteral("protocol"), q.value(1).toString()},
                {QStringLiteral("dir"), q.value(2).toString()},
                {QStringLiteral("hex"), q.value(3).toString()},
                {QStringLiteral("summary"), q.value(4).toString()},
                {QStringLiteral("timestamp"), q.value(5).toString()}
            });
        }
    }
    return arr;
}

QString HistoryStore::historyCsv(const QList<int> &points, const QString &from,
                                 const QString &to, int limit)
{
    QString csv = QStringLiteral("point_no,value,quality,timestamp\n");
    const QJsonArray arr = queryHistory(points, from, to, limit);
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        csv += QStringLiteral("%1,%2,%3,%4\n")
                   .arg(o.value(QStringLiteral("pointNo")).toInt())
                   .arg(o.value(QStringLiteral("value")).toDouble(), 0, 'f', 3)
                   .arg(o.value(QStringLiteral("quality")).toString(),
                        o.value(QStringLiteral("timestamp")).toString());
    }
    return csv;
}
