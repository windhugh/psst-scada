#include "AlarmEngine.h"
#include "common/PointTable.h"
#include "HistoryStore.h"
#include "common/Logger.h"

#include <QDateTime>
#include <QTimer>

namespace {
QString nowIso()
{
    return QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
}
}

AlarmEngine::AlarmEngine(PointTable *table, HistoryStore *store, QObject *parent)
    : QObject(parent), m_table(table), m_store(store)
{
}

QString AlarmEngine::pointName(int pointNo) const
{
    if (!m_table)
        return QString::number(pointNo);
    const PointDef d = m_table->def(pointNo);
    return d.name.isEmpty() ? QString::number(pointNo) : d.name;
}

void AlarmEngine::raise(const QString &key, int pointNo, int level,
                        const QString &type, const QString &text, double value)
{
    auto it = m_active.find(key);
    if (it != m_active.end()) {
        // 同源告警去重：更新文本/值，不重复入库
        AlarmRecord &a = it.value();
        if (a.text != text || qAbs(a.value - value) > 1e-9) {
            a.text = text;
            a.value = value;
            if (m_store)
                m_store->updateAlarm(a);
            emit alarmChanged(a);
        }
        return;
    }

    AlarmRecord a;
    a.pointNo = pointNo;
    a.level = level;
    a.type = type;
    a.text = text;
    a.value = value;
    a.occurTime = nowIso();
    a.state = QStringLiteral("active");
    if (m_store)
        m_store->addAlarm(a);
    m_active.insert(key, a);
    PSST_LOG_WARN(QStringLiteral("告警产生: [%1] %2 (点 %3)").arg(level).arg(text).arg(pointNo));
    emit alarmRaised(a);
}

void AlarmEngine::recover(const QString &key)
{
    auto it = m_active.find(key);
    if (it == m_active.end())
        return;
    AlarmRecord a = it.value();
    a.recoverTime = nowIso();
    a.state = QStringLiteral("recovered");
    if (m_store)
        m_store->updateAlarm(a);
    m_active.erase(it);
    emit alarmChanged(a);
}

void AlarmEngine::onPointChanged(const PointValue &cur, const PointValue &prev, bool changed)
{
    const int pointNo = cur.pointNo;

    // 1) 采集品质异常
    const bool badQuality = cur.quality == QLatin1String("invalid")
                            || cur.quality == QLatin1String("timeout")
                            || cur.quality == QLatin1String("comm_fail");
    const QString qualityKey = QStringLiteral("q:%1").arg(pointNo);
    if (badQuality) {
        raise(qualityKey, pointNo, 2, QStringLiteral("comm"),
              QStringLiteral("%1 采集品质异常(%2)").arg(cur.name, cur.quality), cur.value);
        return;
    }
    recover(qualityKey);

    // 2) 遥测越限
    if (cur.type == QLatin1String("YC")) {
        const PointDef d = m_table ? m_table->def(pointNo) : PointDef{};
        const QString limitKey = QStringLiteral("limit:%1").arg(pointNo);
        if (d.hasLimits) {
            int level = 0;
            QString text;
            if (!qFuzzyIsNull(d.limitHH) && cur.value >= d.limitHH) {
                level = 1;
                text = QStringLiteral("%1 越上上限(值 %2 %3)").arg(cur.name).arg(cur.value, 0, 'f', 3).arg(cur.unit);
            } else if (!qFuzzyIsNull(d.limitH) && cur.value >= d.limitH) {
                level = 2;
                text = QStringLiteral("%1 越上限(值 %2 %3)").arg(cur.name).arg(cur.value, 0, 'f', 3).arg(cur.unit);
            } else if (!qFuzzyIsNull(d.limitLL) && cur.value <= d.limitLL) {
                level = 1;
                text = QStringLiteral("%1 越下下限(值 %2 %3)").arg(cur.name).arg(cur.value, 0, 'f', 3).arg(cur.unit);
            } else if (!qFuzzyIsNull(d.limitL) && cur.value <= d.limitL) {
                level = 2;
                text = QStringLiteral("%1 越下限(值 %2 %3)").arg(cur.name).arg(cur.value, 0, 'f', 3).arg(cur.unit);
            }
            if (level > 0)
                raise(limitKey, pointNo, level, QStringLiteral("limit"), text, cur.value);
            else
                recover(limitKey);
        }
    }

    // 3) 遥信变位 / 压板控制字
    if (cur.type == QLatin1String("YX") && changed) {
        const QString deviceKey = QStringLiteral("dev:%1").arg(pointNo);
        const bool abnormal = (static_cast<int>(cur.value) == 2 || static_cast<int>(cur.value) == 3);
        if (abnormal) {
            raise(deviceKey, pointNo, 2, QStringLiteral("device"),
                  QStringLiteral("%1 压板状态异常(控制字 %2)").arg(cur.name).arg(static_cast<int>(cur.value)),
                  cur.value);
        } else {
            recover(deviceKey);
        }

        const QString changeKey = QStringLiteral("chg:%1").arg(pointNo);
        raise(changeKey, pointNo, 3, QStringLiteral("change"),
              QStringLiteral("%1 变位 %2 -> %3").arg(cur.name).arg(prev.value).arg(cur.value),
              cur.value);
        QTimer::singleShot(30000, this, [this, changeKey]() { recover(changeKey); });
    }
}

void AlarmEngine::onLinkState(const QString &channelId, bool online, const QString &reason)
{
    const QString key = QStringLiteral("link:%1").arg(channelId);
    if (!online) {
        raise(key, 0, 1, QStringLiteral("comm"),
              QStringLiteral("通道 %1 通信中断: %2").arg(channelId, reason), 0);
    } else {
        recover(key);
    }
}

void AlarmEngine::onCommandResult(const QString &channelId, int pointNo, bool ok, const QString &message)
{
    const QString key = QStringLiteral("ctrl:%1:%2").arg(channelId).arg(pointNo);
    if (!ok) {
        raise(key, pointNo, 2, QStringLiteral("control"),
              QStringLiteral("%1 控制失败: %2").arg(pointName(pointNo), message), 0);
    } else {
        recover(key);
    }
}

void AlarmEngine::onDecodeError(const QString &channelId, const QString &message)
{
    const QString key = QStringLiteral("decode:%1").arg(channelId);
    raise(key, 0, 2, QStringLiteral("decode"),
          QStringLiteral("通道 %1 报文解码失败: %2").arg(channelId, message), 0);
}

bool AlarmEngine::acknowledge(qint64 id, const QString &user, QString *error)
{
    for (auto it = m_active.begin(); it != m_active.end(); ++it) {
        AlarmRecord &a = it.value();
        if (a.id == id) {
            a.ackTime = nowIso();
            a.ackUser = user;
            a.state = QStringLiteral("acked");
            if (m_store)
                m_store->updateAlarm(a);
            emit alarmChanged(a);
            return true;
        }
    }
    if (error)
        *error = QStringLiteral("告警不存在或已恢复");
    return false;
}
