#pragma once

#include "Types.h"
#include <QJsonObject>
#include <QJsonArray>

inline QJsonObject pointDefToJson(const PointDef &p)
{
    QJsonObject o{
        {QStringLiteral("pointNo"), p.pointNo},
        {QStringLiteral("name"), p.name},
        {QStringLiteral("type"), p.type},
        {QStringLiteral("channelId"), p.channelId},
        {QStringLiteral("protocol"), p.protocol},
        {QStringLiteral("ref"), p.ref},
        {QStringLiteral("unit"), p.unit},
        {QStringLiteral("scale"), p.scale},
        {QStringLiteral("offset"), p.offset},
        {QStringLiteral("groupName"), p.groupName},
        {QStringLiteral("rawBase"), p.rawBase}
    };
    if (p.hasLimits) {
        o.insert(QStringLiteral("limitHH"), p.limitHH);
        o.insert(QStringLiteral("limitH"), p.limitH);
        o.insert(QStringLiteral("limitL"), p.limitL);
        o.insert(QStringLiteral("limitLL"), p.limitLL);
    }
    return o;
}

inline QJsonObject pointValueToJson(const PointValue &v)
{
    return QJsonObject{
        {QStringLiteral("pointNo"), v.pointNo},
        {QStringLiteral("name"), v.name},
        {QStringLiteral("type"), v.type},
        {QStringLiteral("protocol"), v.protocol},
        {QStringLiteral("channelId"), v.channelId},
        {QStringLiteral("ref"), v.ref},
        {QStringLiteral("unit"), v.unit},
        {QStringLiteral("raw"), v.raw},
        {QStringLiteral("value"), v.value},
        {QStringLiteral("quality"), v.quality},
        {QStringLiteral("timestamp"), v.timestamp},
        {QStringLiteral("soe"), v.soe},
        {QStringLiteral("level"), v.level}
    };
}

inline QJsonObject soeToJson(const SoeRecord &s)
{
    return QJsonObject{
        {QStringLiteral("id"), s.id},
        {QStringLiteral("pointNo"), s.pointNo},
        {QStringLiteral("oldValue"), s.oldValue},
        {QStringLiteral("newValue"), s.newValue},
        {QStringLiteral("rawValue"), s.rawValue},
        {QStringLiteral("quality"), s.quality},
        {QStringLiteral("occurTime"), s.occurTime},
        {QStringLiteral("receiveTime"), s.receiveTime},
        {QStringLiteral("channelId"), s.channelId}
    };
}

inline QJsonObject alarmToJson(const AlarmRecord &a)
{
    return QJsonObject{
        {QStringLiteral("id"), a.id},
        {QStringLiteral("pointNo"), a.pointNo},
        {QStringLiteral("level"), a.level},
        {QStringLiteral("type"), a.type},
        {QStringLiteral("text"), a.text},
        {QStringLiteral("value"), a.value},
        {QStringLiteral("occurTime"), a.occurTime},
        {QStringLiteral("ackTime"), a.ackTime},
        {QStringLiteral("ackUser"), a.ackUser},
        {QStringLiteral("recoverTime"), a.recoverTime},
        {QStringLiteral("state"), a.state}
    };
}

inline QJsonObject rawFrameToJson(const RawFrame &f)
{
    return QJsonObject{
        {QStringLiteral("channelId"), f.channelId},
        {QStringLiteral("protocol"), f.protocol},
        {QStringLiteral("dir"), f.dir},
        {QStringLiteral("hex"), f.hex},
        {QStringLiteral("summary"), f.summary},
        {QStringLiteral("timestamp"), f.timestamp}
    };
}

inline QJsonObject channelToJson(const ChannelConfig &c)
{
    return QJsonObject{
        {QStringLiteral("id"), c.id},
        {QStringLiteral("name"), c.name},
        {QStringLiteral("protocol"), c.protocol},
        {QStringLiteral("host"), c.host},
        {QStringLiteral("port"), static_cast<int>(c.port)},
        {QStringLiteral("timeoutMs"), c.timeoutMs},
        {QStringLiteral("periodMs"), c.periodMs},
        {QStringLiteral("retryMs"), c.retryMs},
        {QStringLiteral("enabled"), c.enabled},
        {QStringLiteral("extra"), c.extra},
        {QStringLiteral("reportRcbs"), QJsonArray::fromStringList(c.reportRcbs)}
    };
}
