#include "CommandExecutor.h"

#include "common/Logger.h"
#include "driver/IProtocolDriver.h"
#include "fep/mapping/MappingTable.h"

#include <QTimer>

CommandExecutor::CommandExecutor(QObject *parent)
    : QObject(parent)
{
}

void CommandExecutor::setPoints(const QList<PointDef> &points)
{
    m_points.clear();
    for (const PointDef &def : points)
        m_points.insert(def.pointNo, def);
}

void CommandExecutor::addDriver(IProtocolDriver *driver)
{
    if (!driver)
        return;
    m_drivers.insert(driver->channelConfig().id, driver);
    connect(driver, &IProtocolDriver::commandResult, this, &CommandExecutor::onCommandResult);
}

bool CommandExecutor::prepare(int ioa, double value, bool setpoint, QString *error) const
{
    if (!m_mapping) {
        if (error) *error = QStringLiteral("映射表未加载");
        return false;
    }
    const MappingEntry entry = m_mapping->byIoa(ioa);
    if (entry.pointNo <= 0 || !entry.enabled) {
        if (error) *error = QStringLiteral("IOA %1 未映射").arg(ioa);
        return false;
    }
    const int expected = setpoint ? 50 : 45;
    if (entry.iecType != expected) {
        if (error) *error = QStringLiteral("IOA %1 类型 %2 与命令类型 %3 不匹配")
                                .arg(ioa).arg(entry.iecType).arg(expected);
        return false;
    }
    const auto pointIt = m_points.constFind(entry.pointNo);
    if (pointIt == m_points.constEnd()) {
        if (error) *error = QStringLiteral("点 %1 未在点表定义").arg(entry.pointNo);
        return false;
    }
    const auto driverIt = m_drivers.constFind(pointIt->channelId);
    if (driverIt == m_drivers.constEnd()) {
        if (error) *error = QStringLiteral("通道 %1 未接入").arg(pointIt->channelId);
        return false;
    }
    if (!driverIt.value()->isOnline()) {
        if (error) *error = QStringLiteral("通道 %1 离线").arg(pointIt->channelId);
        return false;
    }
    if (setpoint) {
        if (entry.maxValue > entry.minValue
            && (value < entry.minValue || value > entry.maxValue)) {
            if (error) *error = QStringLiteral("遥调值 %1 超出 [%2, %3]")
                                    .arg(value).arg(entry.minValue).arg(entry.maxValue);
            return false;
        }
    } else if (value != 0.0 && value != 1.0) {
        if (error) *error = QStringLiteral("遥控值 %1 非法").arg(value);
        return false;
    }
    return true;
}

void CommandExecutor::execute(int ioa, double value, bool setpoint)
{
    QString error;
    if (!prepare(ioa, value, setpoint, &error)) {
        emit finished(ioa, false, error);
        return;
    }
    const MappingEntry entry = m_mapping->byIoa(ioa);
    const PointDef def = m_points.value(entry.pointNo);
    IProtocolDriver *driver = m_drivers.value(def.channelId);
    if (!driver) {
        emit finished(ioa, false, QStringLiteral("通道不可用"));
        return;
    }
    if (!driver->writePoint(entry.pointNo, value, &error)) {
        emit finished(ioa, false, error.isEmpty() ? QStringLiteral("下发失败") : error);
        return;
    }

    const quint64 token = m_nextToken++;
    m_pending.insert(entry.pointNo, Pending{ioa, token});
    const int pointNo = entry.pointNo;
    QTimer::singleShot(8000, this, [this, pointNo, token]() {
        const auto it = m_pending.constFind(pointNo);
        if (it == m_pending.constEnd() || it->token != token)
            return;
        const int pendingIoa = m_pending.take(pointNo).ioa;
        PSST_LOG_WARN(QStringLiteral("遥控/遥调执行超时 IOA=%1").arg(pendingIoa));
        emit finished(pendingIoa, false, QStringLiteral("装置执行超时"));
    });
}

void CommandExecutor::onCommandResult(const QString &channelId, int pointNo, bool ok,
                                      const QString &message)
{
    Q_UNUSED(channelId)
    if (!m_pending.contains(pointNo))
        return;
    const int ioa = m_pending.take(pointNo).ioa;
    PSST_LOG_INFO(QStringLiteral("命令执行结果 IOA=%1 点=%2 %3 %4")
                      .arg(ioa).arg(pointNo)
                      .arg(ok ? QStringLiteral("成功") : QStringLiteral("失败"), message));
    emit finished(ioa, ok, message);
}
