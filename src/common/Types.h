#pragma once

#include <QString>
#include <QStringList>
#include <QJsonObject>
#include <QMetaType>

// 六遥点类型
enum class PointType { YC, YX, YK, YT, YM, YV, Unknown };

inline QString pointTypeToString(PointType t)
{
    switch (t) {
    case PointType::YC: return QStringLiteral("YC");
    case PointType::YX: return QStringLiteral("YX");
    case PointType::YK: return QStringLiteral("YK");
    case PointType::YT: return QStringLiteral("YT");
    case PointType::YM: return QStringLiteral("YM");
    case PointType::YV: return QStringLiteral("YV");
    default: return QStringLiteral("UNKNOWN");
    }
}

inline PointType pointTypeFromString(const QString &s)
{
    const QString u = s.trimmed().toUpper();
    if (u == QLatin1String("YC")) return PointType::YC;
    if (u == QLatin1String("YX")) return PointType::YX;
    if (u == QLatin1String("YK")) return PointType::YK;
    if (u == QLatin1String("YT")) return PointType::YT;
    if (u == QLatin1String("YM")) return PointType::YM;
    if (u == QLatin1String("YV")) return PointType::YV;
    return PointType::Unknown;
}

// 通道配置
struct ChannelConfig
{
    QString id;
    QString name;
    QString protocol;   // modbus / iec104 / iec61850
    QString host;
    quint16 port = 0;
    int timeoutMs = 3000;
    int periodMs = 1000;
    int retryMs = 5000;
    bool enabled = true;
    QJsonObject extra;  // 协议私有参数
    QStringList reportRcbs;
};

// 点表定义
struct PointDef
{
    int pointNo = 0;
    QString name;
    QString type = QStringLiteral("YC");
    QString channelId;
    QString protocol;
    QString ref;
    QString unit;
    double scale = 1.0;
    double offset = 0.0;
    double limitHH = 0;
    double limitH = 0;
    double limitL = 0;
    double limitLL = 0;
    bool hasLimits = false;
    QString groupName;
    int rawBase = 0;    // 压板控制字基数（0/1/2/3）
    QJsonObject extra;
};

// 实时值
struct PointValue
{
    int pointNo = 0;
    QString name;
    QString type;
    QString protocol;
    QString channelId;
    QString ref;
    QString unit;
    double raw = 0;
    double value = 0;
    QString quality = QStringLiteral("not_init");
    QString timestamp;
    bool soe = false;
    int level = 0;
};

// 统一采集事件（驱动 -> 核心）
struct UnifiedEvent
{
    int pointNo = 0;
    QString channelId;
    QString protocol;
    double raw = 0;
    double scale = 1.0;
    double offset = 0.0;
    QString quality = QStringLiteral("valid");
    QString timestamp;
    QString rawFrame;
    QString frameDir = QStringLiteral("rx");
    QJsonObject meta;
};

// 原始报文
struct RawFrame
{
    QString channelId;
    QString protocol;
    QString dir;
    QString hex;
    QString summary;
    QString timestamp;
};

// SOE 记录
struct SoeRecord
{
    qint64 id = 0;
    int pointNo = 0;
    double oldValue = 0;
    double newValue = 0;
    double rawValue = 0;
    QString quality;
    QString occurTime;
    QString receiveTime;
    QString channelId;
};

// 告警记录
struct AlarmRecord
{
    qint64 id = 0;
    int pointNo = 0;
    int level = 3;
    QString type;       // limit / change / comm / device / control / decode
    QString text;
    double value = 0;
    QString occurTime;
    QString ackTime;
    QString ackUser;
    QString recoverTime;
    QString state = QStringLiteral("active"); // active / acked / recovered
};

Q_DECLARE_METATYPE(ChannelConfig)
Q_DECLARE_METATYPE(PointDef)
Q_DECLARE_METATYPE(PointValue)
Q_DECLARE_METATYPE(UnifiedEvent)
Q_DECLARE_METATYPE(RawFrame)
Q_DECLARE_METATYPE(SoeRecord)
Q_DECLARE_METATYPE(AlarmRecord)
