#pragma once

#include "common/Types.h"

#include <QObject>
#include <QHash>
#include <QList>
#include <QString>

// 前置机最新值缓存：装置侧采集结果，供 104 服务端按映射上送
struct FepValue
{
    int pointNo = 0;
    double raw = 0;
    double value = 0;
    QString quality = QStringLiteral("valid");
    QString timestamp;
    QString channelId;
};

class FepStore : public QObject
{
    Q_OBJECT
public:
    explicit FepStore(QObject *parent = nullptr);

    void applyEvent(const UnifiedEvent &event);
    // 登记点表，用于通道断链时按通道把全部点置为无效
    void setPoints(const QList<PointDef> &points);
    void markChannelInvalid(const QString &channelId);
    bool get(int pointNo, FepValue *out) const;
    QList<FepValue> all() const;
    int count() const { return m_values.size(); }

signals:
    void valueChanged(const FepValue &value);

private:
    QHash<int, FepValue> m_values;
    QHash<QString, QList<int>> m_channelPoints;
};
