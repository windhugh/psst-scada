#pragma once

#include "common/Types.h"
#include <QObject>
#include <QHash>
#include <QJsonArray>
#include <QJsonObject>

class PointTable;
class RealtimeStore;
class HistoryStore;
class AlarmEngine;
class IProtocolDriver;
class Ied61850MockDriver;

// 前置采集插件管理：通道装载、启停、控制下发、统计
class DriverManager : public QObject
{
    Q_OBJECT
public:
    DriverManager(PointTable *table, RealtimeStore *store, HistoryStore *history,
                  AlarmEngine *alarms, QObject *parent = nullptr);

    bool loadChannels(const QString &path, QString *error = nullptr);
    void startEnabled();

    bool startChannel(const QString &id, QString *error = nullptr);
    bool stopChannel(const QString &id, QString *error = nullptr);
    bool writePoint(int pointNo, double value, QString *error = nullptr);

    QList<ChannelConfig> channels() const { return m_channels; }
    ChannelConfig channel(const QString &id) const;
    QJsonArray channelsJson() const;
    bool updateChannel(const QString &id, const QJsonObject &patch, QString *error = nullptr);
    bool saveChannels(const QString &path, QString *error = nullptr) const;
    QJsonObject channelStatistics(const QString &id) const;
    QJsonObject allStatistics() const;
    bool isChannelOnline(const QString &id) const;
    QString channelOfPoint(int pointNo) const;

    Ied61850MockDriver *mockDriver(const QString &channelId) const;

signals:
    void channelStateChanged(const QString &channelId, bool online);
    void messageCaptured(const RawFrame &frame);
    void commandCompleted(const QString &channelId, int pointNo, bool ok, const QString &message);

private:
    IProtocolDriver *createDriver(const ChannelConfig &cfg);
    void attachDriver(IProtocolDriver *driver);

    PointTable *m_table = nullptr;
    RealtimeStore *m_store = nullptr;
    HistoryStore *m_history = nullptr;
    AlarmEngine *m_alarms = nullptr;
    QList<ChannelConfig> m_channels;
    QHash<QString, IProtocolDriver *> m_drivers;
    QString m_channelsFile;
};
