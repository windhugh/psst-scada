#include "FepStore.h"

#include <QDateTime>
#include <cmath>

FepStore::FepStore(QObject *parent)
    : QObject(parent)
{
}

void FepStore::applyEvent(const UnifiedEvent &event)
{
    if (event.pointNo <= 0)
        return;

    FepValue value;
    value.pointNo = event.pointNo;
    value.raw = event.raw;
    value.value = event.raw * event.scale + event.offset;
    value.quality = event.quality;
    value.timestamp = event.timestamp.isEmpty()
                          ? QDateTime::currentDateTime().toString(Qt::ISODateWithMs)
                          : event.timestamp;
    value.channelId = event.channelId;

    const auto it = m_values.constFind(event.pointNo);
    const bool changed = it == m_values.constEnd()
                         || it->quality != value.quality
                         || std::fabs(it->value - value.value) > 1e-9;
    m_values.insert(event.pointNo, value);
    if (changed)
        emit valueChanged(value);
}

void FepStore::setPoints(const QList<PointDef> &points)
{
    m_channelPoints.clear();
    for (const PointDef &def : points) {
        if (def.channelId.isEmpty())
            continue;
        QList<int> &list = m_channelPoints[def.channelId];
        if (!list.contains(def.pointNo))
            list.append(def.pointNo);
    }
}

void FepStore::markChannelInvalid(const QString &channelId)
{
    const QString timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    for (int pointNo : m_channelPoints.value(channelId)) {
        FepValue value = m_values.value(pointNo);
        value.pointNo = pointNo;
        value.channelId = channelId;
        value.quality = QStringLiteral("invalid");
        value.timestamp = timestamp;

        const auto it = m_values.constFind(pointNo);
        const bool changed = it == m_values.constEnd()
                             || it->quality != value.quality;
        m_values.insert(pointNo, value);
        if (changed)
            emit valueChanged(value);
    }
}

bool FepStore::get(int pointNo, FepValue *out) const
{
    const auto it = m_values.constFind(pointNo);
    if (it == m_values.constEnd())
        return false;
    if (out)
        *out = it.value();
    return true;
}

QList<FepValue> FepStore::all() const
{
    return m_values.values();
}
