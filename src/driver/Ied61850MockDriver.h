#pragma once

#include "IProtocolDriver.h"
#include <QTimer>
#include <QHash>

// DL/T 860 (IEC 61850 MMS) 压板监测驱动
// V1.1：以仿真报告闭环，接口与真实 MMS 驱动保持一致；后续替换为 libiec61850 实现
class Ied61850MockDriver : public IProtocolDriver
{
    Q_OBJECT
public:
    Ied61850MockDriver(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent = nullptr);

    void start() override;
    void stop() override;
    bool writePoint(int pointNo, double value, QString *error = nullptr) override;
    QJsonObject statistics() const override;

    // 仿真控制（主线程调用）
    void setPaused(bool paused);
    void setLinkDown(bool down);
    void setQualityAbnormal(bool abnormal);
    void setReportLost(bool lost);
    void setPointValue(int pointNo, double value);
    bool isPaused() const { return m_paused; }
    bool isLinkDown() const { return m_linkDown; }

private:
    void tick();
    void emitReport(const PointDef &def, double raw, const QString &summary);
    double baseValue(const PointDef &def) const;

    QTimer *m_timer = nullptr;
    QList<PointDef> m_points;
    QHash<int, double> m_forced;
    QHash<int, double> m_current;
    QHash<int, int> m_counters;
    bool m_paused = false;
    bool m_linkDown = false;
    bool m_qualityAbnormal = false;
    bool m_reportLost = false;
    int m_tick = 0;
};
