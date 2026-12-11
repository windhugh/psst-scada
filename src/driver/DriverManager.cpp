#include "DriverManager.h"
#include "IProtocolDriver.h"
#include "ModbusTcpMaster.h"
#include "Iec104Master.h"
#include "Ied61850MockDriver.h"
#include "common/PointTable.h"
#include "core/RealtimeStore.h"
#include "core/HistoryStore.h"
#include "core/AlarmEngine.h"
#include "common/JsonUtils.h"
#include "common/Logger.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>

DriverManager::DriverManager(PointTable *table, RealtimeStore *store, HistoryStore *history,
                             AlarmEngine *alarms, QObject *parent)
    : QObject(parent), m_table(table), m_store(store), m_history(history), m_alarms(alarms)
{
}

bool DriverManager::loadChannels(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法打开通道配置: %1").arg(path);
        return false;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("通道配置格式错误: %1").arg(pe.errorString());
        return false;
    }
    m_channelsFile = path;
    m_channels.clear();
    const QJsonArray arr = doc.object().value(QStringLiteral("channels")).toArray();
    for (const QJsonValue &v : arr) {
        const QJsonObject o = v.toObject();
        ChannelConfig c;
        c.id = o.value(QStringLiteral("id")).toString();
        c.name = o.value(QStringLiteral("name")).toString();
        c.protocol = o.value(QStringLiteral("protocol")).toString().toLower();
        c.host = o.value(QStringLiteral("host")).toString(QStringLiteral("127.0.0.1"));
        c.port = static_cast<quint16>(o.value(QStringLiteral("port")).toInt());
        c.timeoutMs = o.value(QStringLiteral("timeoutMs")).toInt(3000);
        c.periodMs = o.value(QStringLiteral("periodMs")).toInt(1000);
        c.retryMs = o.value(QStringLiteral("retryMs")).toInt(5000);
        c.enabled = o.value(QStringLiteral("enabled")).toBool(true);
        c.extra = o.value(QStringLiteral("extra")).toObject();
        for (const QJsonValue &r : o.value(QStringLiteral("reportRcbs")).toArray())
            c.reportRcbs << r.toString();
        if (!c.id.isEmpty())
            m_channels.append(c);
    }
    return true;
}

void DriverManager::startEnabled()
{
    for (const ChannelConfig &c : m_channels) {
        if (c.enabled)
            startChannel(c.id);
    }
}

ChannelConfig DriverManager::channel(const QString &id) const
{
    for (const ChannelConfig &c : m_channels) {
        if (c.id == id)
            return c;
    }
    return ChannelConfig{};
}

IProtocolDriver *DriverManager::createDriver(const ChannelConfig &cfg)
{
    const QList<PointDef> points = m_table->byChannel(cfg.id);
    if (cfg.protocol == QLatin1String("modbus"))
        return new ModbusTcpMaster(cfg, points);
    if (cfg.protocol == QLatin1String("iec104"))
        return new Iec104Master(cfg, points);
    if (cfg.protocol == QLatin1String("iec61850"))
        return new Ied61850MockDriver(cfg, points);
    return nullptr;
}

void DriverManager::attachDriver(IProtocolDriver *driver)
{
    connect(driver, &IProtocolDriver::pointEvent, m_store, &RealtimeStore::applyEvent);
    connect(driver, &IProtocolDriver::frameCaptured, this, [this](const RawFrame &frame) {
        if (m_history)
            m_history->addMessage(frame);
        emit messageCaptured(frame);
    });
    connect(driver, &IProtocolDriver::linkStateChanged, this,
            [this](const QString &id, bool online, const QString &reason) {
                if (m_alarms)
                    m_alarms->onLinkState(id, online, reason);
                PSST_LOG_INFO(QStringLiteral("通道 %1 %2 %3")
                                  .arg(id, online ? QStringLiteral("在线") : QStringLiteral("离线"), reason));
                emit channelStateChanged(id, online);
            });
    connect(driver, &IProtocolDriver::commandResult, this,
            [this](const QString &id, int pointNo, bool ok, const QString &message) {
                if (m_alarms)
                    m_alarms->onCommandResult(id, pointNo, ok, message);
                emit commandCompleted(id, pointNo, ok, message);
            });
    connect(driver, &IProtocolDriver::decodeError, this,
            [this](const QString &id, const QString &message) {
                if (m_alarms)
                    m_alarms->onDecodeError(id, message);
            });
}

bool DriverManager::startChannel(const QString &id, QString *error)
{
    if (m_drivers.contains(id))
        return true;
    const ChannelConfig cfg = channel(id);
    if (cfg.id.isEmpty()) {
        if (error) *error = QStringLiteral("通道不存在: %1").arg(id);
        return false;
    }
    IProtocolDriver *driver = createDriver(cfg);
    if (!driver) {
        if (error) *error = QStringLiteral("不支持的协议: %1").arg(cfg.protocol);
        return false;
    }
    driver->setParent(this);
    attachDriver(driver);
    m_drivers.insert(id, driver);
    driver->start();
    return true;
}

bool DriverManager::stopChannel(const QString &id, QString *error)
{
    Q_UNUSED(error)
    IProtocolDriver *driver = m_drivers.take(id);
    if (!driver)
        return true;
    driver->stop();
    driver->deleteLater();
    emit channelStateChanged(id, false);
    return true;
}

bool DriverManager::writePoint(int pointNo, double value, QString *error)
{
    const PointDef def = m_table->def(pointNo);
    if (def.pointNo == 0) {
        if (error) *error = QStringLiteral("点不存在: %1").arg(pointNo);
        return false;
    }
    if (def.type != QLatin1String("YK") && def.type != QLatin1String("YT")) {
        if (error) *error = QStringLiteral("点 %1 不是可控点").arg(pointNo);
        return false;
    }
    IProtocolDriver *driver = m_drivers.value(def.channelId, nullptr);
    if (!driver) {
        if (error) *error = QStringLiteral("通道 %1 未启动").arg(def.channelId);
        return false;
    }
    return driver->writePoint(pointNo, value, error);
}

QJsonArray DriverManager::channelsJson() const
{
    QJsonArray arr;
    for (const ChannelConfig &c : m_channels) {
        QJsonObject o = channelToJson(c);
        o.insert(QStringLiteral("online"), isChannelOnline(c.id));
        o.insert(QStringLiteral("running"), m_drivers.contains(c.id));
        arr.append(o);
    }
    return arr;
}

bool DriverManager::updateChannel(const QString &id, const QJsonObject &patch, QString *error)
{
    for (ChannelConfig &c : m_channels) {
        if (c.id != id)
            continue;
        if (patch.contains(QStringLiteral("name")))
            c.name = patch.value(QStringLiteral("name")).toString();
        if (patch.contains(QStringLiteral("host")))
            c.host = patch.value(QStringLiteral("host")).toString();
        if (patch.contains(QStringLiteral("port")))
            c.port = static_cast<quint16>(patch.value(QStringLiteral("port")).toInt());
        if (patch.contains(QStringLiteral("timeoutMs")))
            c.timeoutMs = patch.value(QStringLiteral("timeoutMs")).toInt();
        if (patch.contains(QStringLiteral("periodMs")))
            c.periodMs = patch.value(QStringLiteral("periodMs")).toInt();
        if (patch.contains(QStringLiteral("enabled")))
            c.enabled = patch.value(QStringLiteral("enabled")).toBool();

        const bool running = m_drivers.contains(id);
        if (running) {
            stopChannel(id);
            startChannel(id);
        }
        if (!m_channelsFile.isEmpty())
            saveChannels(m_channelsFile);
        return true;
    }
    if (error)
        *error = QStringLiteral("通道不存在: %1").arg(id);
    return false;
}

bool DriverManager::saveChannels(const QString &path, QString *error) const
{
    QJsonArray arr;
    for (const ChannelConfig &c : m_channels)
        arr.append(channelToJson(c));
    QJsonObject root;
    root.insert(QStringLiteral("channels"), arr);

    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (error) *error = QStringLiteral("无法写入通道配置: %1").arg(path);
        return false;
    }
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    return true;
}

QJsonObject DriverManager::channelStatistics(const QString &id) const
{
    IProtocolDriver *driver = m_drivers.value(id, nullptr);
    if (!driver)
        return QJsonObject{{QStringLiteral("id"), id}, {QStringLiteral("online"), false}};
    return driver->statistics();
}

QJsonObject DriverManager::allStatistics() const
{
    QJsonObject out;
    for (auto it = m_drivers.constBegin(); it != m_drivers.constEnd(); ++it)
        out.insert(it.key(), it.value()->statistics());
    return out;
}

bool DriverManager::isChannelOnline(const QString &id) const
{
    IProtocolDriver *driver = m_drivers.value(id, nullptr);
    return driver && driver->isOnline();
}

QString DriverManager::channelOfPoint(int pointNo) const
{
    return m_table->def(pointNo).channelId;
}

Ied61850MockDriver *DriverManager::mockDriver(const QString &channelId) const
{
    IProtocolDriver *driver = m_drivers.value(channelId, nullptr);
    return qobject_cast<Ied61850MockDriver *>(driver);
}
