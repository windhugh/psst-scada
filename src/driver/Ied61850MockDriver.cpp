#include "Ied61850MockDriver.h"
#include "common/Logger.h"

#include <QDateTime>
#include <QJsonObject>
#include <QtMath>

Ied61850MockDriver::Ied61850MockDriver(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent)
    : IProtocolDriver(config, parent), m_points(points)
{
    for (const PointDef &d : m_points)
        m_current.insert(d.pointNo, baseValue(d));
}

void Ied61850MockDriver::start()
{
    if (m_timer)
        return;
    m_timer = new QTimer(this);
    m_timer->setInterval(1000);
    connect(m_timer, &QTimer::timeout, this, &Ied61850MockDriver::tick);
    m_timer->start();
    if (!m_linkDown)
        setOnline(true, QString());
}

void Ied61850MockDriver::stop()
{
    if (m_timer) {
        m_timer->stop();
        delete m_timer;
        m_timer = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

double Ied61850MockDriver::baseValue(const PointDef &def) const
{
    const QString r = def.ref.toLower();
    if (r.contains(QLatin1String("volt")) || r.contains(QLatin1String("mag")))
        return 220.0;
    if (r.contains(QLatin1String("temp")))
        return 36.5;
    return 0.0;
}

void Ied61850MockDriver::setPaused(bool paused)
{
    m_paused = paused;
}

void Ied61850MockDriver::setLinkDown(bool down)
{
    if (m_linkDown == down)
        return;
    m_linkDown = down;
    if (down) {
        setOnline(false, QStringLiteral("MMS 关联断开（仿真注入）"));
        emit frameCaptured(RawFrame{
            m_cfg.id, m_cfg.protocol, QStringLiteral("rx"),
            QStringLiteral("03 00 00 15 0B 01 00 00 00 00 00 00"),
            QStringLiteral("MMS Abort / 关联释放"), nowIso()
        });
    } else {
        setOnline(true, QString());
        emit frameCaptured(RawFrame{
            m_cfg.id, m_cfg.protocol, QStringLiteral("tx"),
            QStringLiteral("03 00 00 2E 0B 01 03 00 00 00 00 00"),
            QStringLiteral("MMS Initiate-Request 重新建链"), nowIso()
        });
    }
}

void Ied61850MockDriver::setQualityAbnormal(bool abnormal)
{
    m_qualityAbnormal = abnormal;
}

void Ied61850MockDriver::setReportLost(bool lost)
{
    m_reportLost = lost;
}

void Ied61850MockDriver::setPointValue(int pointNo, double value)
{
    m_forced.insert(pointNo, value);
}

void Ied61850MockDriver::emitReport(const PointDef &def, double raw, const QString &summary)
{
    UnifiedEvent e;
    e.pointNo = def.pointNo;
    e.channelId = m_cfg.id;
    e.protocol = m_cfg.protocol;
    e.raw = raw;
    e.scale = def.scale;
    e.offset = def.offset;
    e.quality = m_qualityAbnormal ? QStringLiteral("invalid") : QStringLiteral("valid");
    e.timestamp = nowIso();
    e.meta.insert(QStringLiteral("report"), QStringLiteral("RPT_%1").arg(def.ref.section(QLatin1Char('.'), 0, 0)));
    emit pointEvent(e);

    // 伪 MMS Report 报文：真实接入后由 libiec61850 的 MMS 报文替换
    const QByteArray tag = def.ref.toUtf8();
    QByteArray pseudo = QByteArray::fromHex("0300002E02F0800C") + tag + QByteArray::fromHex("83") ;
    emitFrame(QStringLiteral("rx"), pseudo,
              QStringLiteral("MMS Report %1 = %2").arg(def.ref).arg(raw, 0, 'f', 3));
    Q_UNUSED(summary)
}

void Ied61850MockDriver::tick()
{
    if (m_linkDown || m_reportLost || m_paused)
        return;
    ++m_tick;

    for (const PointDef &def : m_points) {
        const double prev = m_current.value(def.pointNo, 0);
        double value = prev;

        if (m_forced.contains(def.pointNo)) {
            value = m_forced.value(def.pointNo);
        } else if (def.type == QLatin1String("YX")) {
            const int period = qMax(2, def.extra.value(QStringLiteral("toggleSeconds")).toInt(8));
            const int counter = m_counters.value(def.pointNo, 0) + 1;
            m_counters.insert(def.pointNo, counter);
            if (counter % period == 0)
                value = (value > 0.5) ? 0.0 : 1.0;
        } else if (def.type == QLatin1String("YC")) {
            const double base = baseValue(def);
            const double wave = qSin(m_tick / 12.0 + def.pointNo * 0.37);
            value = base + wave * (base > 1 ? 2.5 : 0.3);
            if (base < 1)
                value = qAbs(qSin(m_tick / 20.0 + def.pointNo)) * 100.0;
        }

        m_current.insert(def.pointNo, value);

        // 仅变化时上送（dchg 触发）
        if (def.type == QLatin1String("YX")) {
            if (qAbs(prev - value) > 1e-9 || m_tick == 1)
                emitReport(def, value, QStringLiteral("GGIO Ind.stVal 变化"));
        } else if (def.type == QLatin1String("YC")
                   && (m_tick % 2 == 0 || qAbs(prev - value) > 0.5)) {
            emitReport(def, value, QStringLiteral("MMXN Mag.f 周期/变化上送"));
        }
    }
}

bool Ied61850MockDriver::writePoint(int pointNo, double value, QString *error)
{
    // 演示版仅做报文写接口验证，不操作真实压板
    const PointDef def = [this, pointNo]() {
        for (const PointDef &d : m_points) {
            if (d.pointNo == pointNo)
                return d;
        }
        return PointDef{};
    }();
    if (def.pointNo == 0) {
        if (error) *error = QStringLiteral("点不存在");
        return false;
    }
    QByteArray pseudo = QByteArray::fromHex("0300002E02F0800C") + def.ref.toUtf8()
                        + QByteArray::fromHex("A2") + QByteArray::number(value).toHex();
    emitFrame(QStringLiteral("tx"), pseudo,
              QStringLiteral("MMS Write 演示报文(不执行真实压板) %1=%2").arg(def.ref).arg(value));
    if (error) *error = QStringLiteral("演示版禁止真实压板写操作");
    return false;
}

QJsonObject Ied61850MockDriver::statistics() const
{
    return QJsonObject{
        {QStringLiteral("id"), m_cfg.id},
        {QStringLiteral("protocol"), m_cfg.protocol},
        {QStringLiteral("online"), isOnline()},
        {QStringLiteral("rx"), m_rxCount.loadAcquire()},
        {QStringLiteral("tx"), m_txCount.loadAcquire()},
        {QStringLiteral("errors"), m_errorCount.loadAcquire()},
        {QStringLiteral("paused"), m_paused},
        {QStringLiteral("reportLost"), m_reportLost},
        {QStringLiteral("qualityAbnormal"), m_qualityAbnormal}
    };
}
