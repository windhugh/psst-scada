#include "RealtimeStore.h"
#include <algorithm>
#include "common/PointTable.h"
#include "common/JsonUtils.h"

#include <QDateTime>
#include <QWriteLocker>
#include <QReadLocker>
#include <QtMath>

RealtimeStore::RealtimeStore(PointTable *table, QObject *parent)
    : QObject(parent), m_table(table)
{
}

void RealtimeStore::applyEvent(const UnifiedEvent &e)
{
    PointValue prev;
    PointValue cur;
    bool firstSeen = false;
    bool changed = false;

    {
        QReadLocker lock(&m_lock);
        firstSeen = !m_values.contains(e.pointNo);
        if (!firstSeen)
            prev = m_values.value(e.pointNo);
    }

    const PointDef def = m_table ? m_table->def(e.pointNo) : PointDef{};
    cur = firstSeen ? PointValue{} : prev;
    cur.pointNo = e.pointNo;
    cur.name = def.name.isEmpty() ? prev.name : def.name;
    cur.type = def.type.isEmpty() ? prev.type : def.type;
    cur.protocol = e.protocol.isEmpty() ? def.protocol : e.protocol;
    cur.channelId = e.channelId.isEmpty() ? def.channelId : e.channelId;
    cur.ref = def.ref.isEmpty() ? prev.ref : def.ref;
    cur.unit = def.unit.isEmpty() ? prev.unit : def.unit;
    cur.raw = e.raw;

    const double scale = (e.scale != 0.0 && e.scale != 1.0) ? e.scale : (def.scale != 0.0 ? def.scale : 1.0);
    const double offset = e.offset != 0.0 ? e.offset : def.offset;
    if (cur.type == QLatin1String("YC") || cur.type == QLatin1String("YT")
        || cur.type == QLatin1String("YM")) {
        cur.value = e.raw * scale + offset;
    } else {
        cur.value = e.raw;
    }
    cur.quality = e.quality;
    cur.timestamp = e.timestamp.isEmpty()
                        ? QDateTime::currentDateTime().toString(Qt::ISODateWithMs)
                        : e.timestamp;

    // 首次采集仅建立基准，不作为变位事件
    changed = !firstSeen && (qAbs(cur.value - prev.value) > 1e-9
                             || cur.quality != prev.quality);

    cur.soe = (cur.type == QLatin1String("YX")) && changed;

    {
        QWriteLocker lock(&m_lock);
        m_values.insert(cur.pointNo, cur);
    }

    emit pointChanged(cur, prev, changed);
    emit pointUpdated(cur);
}

void RealtimeStore::resetValue(int pointNo)
{
    QWriteLocker lock(&m_lock);
    m_values.remove(pointNo);
}

PointValue RealtimeStore::value(int pointNo) const
{
    QReadLocker lock(&m_lock);
    return m_values.value(pointNo);
}

QList<PointValue> RealtimeStore::snapshot() const
{
    QReadLocker lock(&m_lock);
    QList<PointValue> out = m_values.values();
    std::sort(out.begin(), out.end(), [](const PointValue &a, const PointValue &b) {
        return a.pointNo < b.pointNo;
    });
    return out;
}

QJsonArray RealtimeStore::snapshotJson() const
{
    QJsonArray arr;
    for (const PointValue &v : snapshot())
        arr.append(pointValueToJson(v));
    return arr;
}
