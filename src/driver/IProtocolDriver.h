#pragma once

#include "common/Types.h"
#include <QObject>
#include <QJsonObject>
#include <QAtomicInt>
#include <QByteArray>
#include <QDateTime>

// 前置驱动公共接口：所有协议输出统一事件，上层不感知协议差异
class IProtocolDriver : public QObject
{
    Q_OBJECT
public:
    explicit IProtocolDriver(const ChannelConfig &config, QObject *parent = nullptr)
        : QObject(parent), m_cfg(config) {}
    ~IProtocolDriver() override = default;

    virtual void start() = 0;
    virtual void stop() = 0;
    virtual bool writePoint(int pointNo, double value, QString *error = nullptr) = 0;
    virtual QJsonObject statistics() const = 0;

    const ChannelConfig &channelConfig() const { return m_cfg; }
    bool isOnline() const { return m_online.loadAcquire() != 0; }

signals:
    void pointEvent(const UnifiedEvent &event);
    void frameCaptured(const RawFrame &frame);
    void linkStateChanged(const QString &channelId, bool online, const QString &reason);
    void commandResult(const QString &channelId, int pointNo, bool ok, const QString &message);
    void decodeError(const QString &channelId, const QString &message);

protected:
    void setOnline(bool online, const QString &reason)
    {
        const bool changed = m_online.loadAcquire() != (online ? 1 : 0);
        m_online.storeRelease(online ? 1 : 0);
        if (changed)
            emit linkStateChanged(m_cfg.id, online, reason);
    }

    void emitFrame(const QString &dir, const QByteArray &data, const QString &summary)
    {
        RawFrame f;
        f.channelId = m_cfg.id;
        f.protocol = m_cfg.protocol;
        f.dir = dir;
        f.hex = QString::fromLatin1(data.toHex(' ').toUpper());
        f.summary = summary;
        f.timestamp = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        emit frameCaptured(f);
    }

    static QString nowIso()
    {
        return QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    }

    ChannelConfig m_cfg;
    QAtomicInt m_online{0};
    mutable QAtomicInt m_rxCount{0};
    mutable QAtomicInt m_txCount{0};
    mutable QAtomicInt m_errorCount{0};
    QByteArray m_lastError;
};
