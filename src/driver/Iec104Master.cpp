#include "Iec104Master.h"

#include <QTcpSocket>
#include <QDateTime>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QJsonObject>
#include <QtEndian>
#include <algorithm>

namespace {
constexpr char kTypeSinglePoint = 1;
constexpr char kTypeDoublePoint = 3;
constexpr char kTypeMeasuredNormalized = 9;
constexpr char kTypeMeasuredScaled = 11;
constexpr char kTypeMeasuredFloat = 13;
constexpr char kTypeSinglePointTime = 30;
constexpr char kTypeDoublePointTime = 31;
constexpr char kTypeMeasuredFloatTime = 36;
constexpr char kTypeGeneralInterrogation = 100;
constexpr char kTypeSingleCommand = 45;
constexpr char kTypeDoubleCommand = 46;
constexpr char kTypeSetpointFloat = 50;
constexpr char kTypeClockSync = 103;

void appendCp56(QByteArray &out, const QDateTime &time)
{
    const QDateTime dt = time.isValid() ? time : QDateTime::currentDateTime();
    const int ms = dt.time().msec();
    out.append(char(ms & 0xFF));
    out.append(char((ms >> 8) & 0xFF));
    out.append(char(dt.time().minute() & 0x3F));
    out.append(char(dt.time().hour() & 0x1F));
    out.append(char(dt.date().day() & 0x1F));
    out.append(char(dt.date().month() & 0x0F));
    out.append(char((dt.date().year() - 2000) & 0x7F));
}

// 104 品质位映射：IV > BL > SB > NT > OV；SIQ/DIQ 的 bit0 为值，不参与 OV 判定
QString qualityFromQds(quint8 q, bool measured)
{
    if (q & 0x80) return QStringLiteral("invalid");
    if (q & 0x10) return QStringLiteral("blocked");
    if (q & 0x20) return QStringLiteral("substituted");
    if (q & 0x40) return QStringLiteral("old");
    if (measured && (q & 0x01)) return QStringLiteral("overlimit");
    return QStringLiteral("valid");
}
}

Iec104Master::Iec104Master(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent)
    : IProtocolDriver(config, parent), m_points(points)
{
}

Iec104Master::~Iec104Master()
{
    stop();
}

void Iec104Master::start()
{
    if (m_thread)
        return;
    m_running.storeRelease(1);
    m_thread = QThread::create([this]() { run(); });
    m_thread->setObjectName(QStringLiteral("iec104-%1").arg(m_cfg.id));
    m_thread->start();
}

void Iec104Master::stop()
{
    m_running.storeRelease(0);
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.clear();
        m_cmdCond.wakeAll();
    }
    if (m_thread) {
        m_thread->wait(6000);
        delete m_thread;
        m_thread = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

int Iec104Master::parseIoa(const QString &ref)
{
    QString r = ref.trimmed().toUpper();
    if (r.startsWith(QLatin1String("IOA="))) {
        r = r.mid(4);
        const int semi = r.indexOf(QLatin1Char(';'));
        if (semi >= 0)
            r = r.left(semi);
    }
    bool ok = false;
    const int v = r.toInt(&ok);
    return ok ? v : 0;
}

PointDef Iec104Master::pointByIoa(int ioa) const
{
    for (const PointDef &d : m_points) {
        if (parseIoa(d.ref) == ioa)
            return d;
    }
    return PointDef{};
}

QString Iec104Master::parseCp56(const QByteArray &data, int offset)
{
    if (data.size() < offset + 7)
        return QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
    const int ms = (quint8(data.at(offset)) | (quint8(data.at(offset + 1)) << 8));
    const int minute = quint8(data.at(offset + 2)) & 0x3F;
    const int hour = quint8(data.at(offset + 3)) & 0x1F;
    const int day = quint8(data.at(offset + 4)) & 0x1F;
    const int month = quint8(data.at(offset + 5)) & 0x0F;
    const int year = 2000 + (quint8(data.at(offset + 6)) & 0x7F);
    QDateTime dt(QDate(year, qMax(1, month), qMax(1, day)),
                 QTime(hour, minute, 0, 0));
    dt = dt.addMSecs(ms);
    return dt.toString(Qt::ISODateWithMs);
}

void Iec104Master::sendUFrame(quint8 type)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(4));
    apdu.append(char(type));
    apdu.append(char(0));
    apdu.append(char(0));
    apdu.append(char(0));
    m_socket->write(apdu);
    emitFrame(QStringLiteral("tx"), apdu, QStringLiteral("IEC104 U帧 0x%1").arg(type, 2, 16, QLatin1Char('0')));
    m_txCount.fetchAndAddOrdered(1);
    m_lastTxMs = QDateTime::currentMSecsSinceEpoch();
}

void Iec104Master::sendSFrame()
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    const quint16 ns = m_recvSeq << 1;
    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(4));
    apdu.append(char(0x01));
    apdu.append(char(0));
    apdu.append(char((ns >> 8) & 0xFF));
    apdu.append(char(ns & 0xFF));
    m_socket->write(apdu);
    m_txCount.fetchAndAddOrdered(1);
}

void Iec104Master::sendIFrame(const QByteArray &asdu)
{
    if (!m_socket || m_socket->state() != QAbstractSocket::ConnectedState)
        return;
    const quint16 ns = (m_sendSeq << 1) & 0xFFFE;
    const quint16 nr = (m_recvSeq << 1) & 0xFFFE;
    QByteArray apdu;
    apdu.append(char(0x68));
    apdu.append(char(4 + asdu.size()));
    apdu.append(char(ns & 0xFF));
    apdu.append(char((ns >> 8) & 0xFF));
    apdu.append(char(nr & 0xFF));
    apdu.append(char((nr >> 8) & 0xFF));
    apdu.append(asdu);
    m_socket->write(apdu);
    emitFrame(QStringLiteral("tx"), apdu, QStringLiteral("IEC104 I帧 ASDU 类型 %1").arg(int(quint8(asdu.at(0)))));
    m_txCount.fetchAndAddOrdered(1);
    m_sendSeq = (m_sendSeq + 1) & 0x7FFF;
    m_lastTxMs = QDateTime::currentMSecsSinceEpoch();
}

QByteArray Iec104Master::buildAsduHeader(char typeId, int cause, int commonAddress, int count, bool sq)
{
    QByteArray a;
    a.append(char(typeId));
    a.append(char((sq ? 0x80 : 0x00) | (count & 0x7F)));
    a.append(char(cause & 0x3F));
    a.append(char(0));   // originator
    a.append(char(commonAddress & 0xFF));
    a.append(char((commonAddress >> 8) & 0xFF));
    return a;
}

QByteArray Iec104Master::buildGiAsdu()
{
    QByteArray a;
    a.append(char(kTypeGeneralInterrogation));
    a.append(char(0x01));
    a.append(char(0x06)); // activation
    a.append(char(0));
    a.append(char(0x01));
    a.append(char(0x00));
    a.append(char(0));
    a.append(char(0));
    a.append(char(0));
    a.append(char(20)); // QOI 站总召
    return a;
}

// 时钟同步：C_CS_NA_1 激活，信息对象地址 0，携带当前本地时间
QByteArray Iec104Master::buildClockSyncAsdu()
{
    QByteArray a;
    a.append(char(kTypeClockSync));
    a.append(char(0x01));
    a.append(char(0x06)); // activation
    a.append(char(0));
    a.append(char(0x01));
    a.append(char(0x00));
    a.append(char(0));
    a.append(char(0));
    a.append(char(0));
    appendCp56(a, QDateTime::currentDateTime());
    return a;
}

QByteArray Iec104Master::buildCommandAsdu(int type, int ioa, double value, bool select)
{
    QByteArray a;
    a.append(char(type));
    a.append(char(0x01));
    a.append(char(0x06)); // activation
    a.append(char(0));
    a.append(char(0x01));
    a.append(char(0x00));
    a.append(char(ioa & 0xFF));
    a.append(char((ioa >> 8) & 0xFF));
    a.append(char((ioa >> 16) & 0xFF));

    if (type == kTypeSingleCommand) {
        a.append(char((value > 0 ? 0x01 : 0x00) | (select ? 0x80 : 0x00)));
    } else if (type == kTypeDoubleCommand) {
        a.append(char((static_cast<int>(value) & 0x03) | (select ? 0x80 : 0x00)));
    } else {
        float f = static_cast<float>(value);
        QByteArray bytes(reinterpret_cast<const char *>(&f), 4);
        std::reverse(bytes.begin(), bytes.end());
        a.append(bytes);
        a.append(char(select ? 0x80 : 0x00));
    }
    return a;
}

bool Iec104Master::pump(int timeoutMs)
{
    if (!m_socket)
        return false;
    if (!m_socket->waitForReadyRead(timeoutMs))
        return false;
    m_rxBuffer.append(m_socket->readAll());
    if (m_rxBuffer.isEmpty())
        return false;

    static const int maxBuf = 64 * 1024;
    if (m_rxBuffer.size() > maxBuf)
        m_rxBuffer = m_rxBuffer.right(maxBuf);

    while (m_rxBuffer.size() >= 2) {
        if (quint8(m_rxBuffer.at(0)) != 0x68) {
            m_rxBuffer.remove(0, 1);
            continue;
        }
        const int len = quint8(m_rxBuffer.at(1));
        if (m_rxBuffer.size() < 2 + len)
            break;
        const QByteArray apdu = m_rxBuffer.mid(2, len);
        m_rxBuffer.remove(0, 2 + len);
        m_rxCount.fetchAndAddOrdered(1);
        handleApdu(apdu);
    }
    return true;
}

void Iec104Master::handleApdu(const QByteArray &apdu)
{
    if (apdu.size() < 4)
        return;
    const quint8 c0 = quint8(apdu.at(0));
    if ((c0 & 0x01) == 0) {
        const quint16 ns = quint16((quint8(apdu.at(0)) | (quint8(apdu.at(1)) << 8))) >> 1;
        m_recvSeq = (ns + 1) & 0x7FFF;
        emitFrame(QStringLiteral("rx"), apdu, QStringLiteral("IEC104 I帧 ns=%1").arg(ns));
        if (apdu.size() > 4)
            handleAsdu(apdu.mid(4));
        sendSFrame();
        return;
    }
    if ((c0 & 0x03) == 1) {
        emitFrame(QStringLiteral("rx"), apdu, QStringLiteral("IEC104 S帧"));
        return;
    }
    emitFrame(QStringLiteral("rx"), apdu, QStringLiteral("IEC104 U帧 0x%1").arg(c0, 2, 16, QLatin1Char('0')));
    if (c0 == 0x07) {          // STARTDT act
        sendUFrame(static_cast<quint8>(0x0B));
        setOnline(true, QString());
    } else if (c0 == 0x0B) {   // STARTDT con
        setOnline(true, QString());
    } else if (c0 == 0x43) {   // TESTFR act
        sendUFrame(static_cast<quint8>(0x83));
    } else if (c0 == 0x13) {   // STOPDT act
        sendUFrame(static_cast<quint8>(0x23));
    }
}

void Iec104Master::emitPoint(int ioa, double raw, const QString &quality, const QString &timestamp)
{
    const PointDef def = pointByIoa(ioa);
    if (def.pointNo <= 0) {
        emit decodeError(m_cfg.id, QStringLiteral("未映射的信息体地址 IOA=%1").arg(ioa));
        return;
    }
    UnifiedEvent e;
    e.pointNo = def.pointNo;
    e.channelId = m_cfg.id;
    e.protocol = m_cfg.protocol;
    e.raw = raw;
    e.scale = def.scale;
    e.offset = def.offset;
    e.quality = quality;
    e.timestamp = timestamp;
    e.meta.insert(QStringLiteral("ioa"), ioa);
    emit pointEvent(e);
}

void Iec104Master::handleAsdu(const QByteArray &asdu)
{
    if (asdu.size() < 6)
        return;
    const int typeId = quint8(asdu.at(0));
    const quint8 vsq = quint8(asdu.at(1));
    const int cause = quint8(asdu.at(2)) & 0x3F;
    const int count = vsq & 0x7F;
    const bool sq = (vsq & 0x80) != 0;
    QByteArray body = asdu.mid(6);

    // 命令确认
    if (typeId == kTypeSingleCommand || typeId == kTypeDoubleCommand
        || typeId == kTypeSetpointFloat) {
        if (body.size() >= 3) {
            const int ioa = quint8(body.at(0)) | (quint8(body.at(1)) << 8) | (quint8(body.at(2)) << 16);
            if (cause == 7 || cause == 10) {
                const int selectOffset = (typeId == kTypeSetpointFloat) ? 7 : 3;
                m_confirmIoa = ioa;
                m_confirmCause = cause;
                m_confirmNegative = (quint8(asdu.at(2)) & 0x40) != 0;
                m_confirmSelect = body.size() > selectOffset
                                  && (quint8(body.at(selectOffset)) & 0x80) != 0;
            }
        }
        return;
    }
    if (typeId == kTypeGeneralInterrogation) {
        emitFrame(QStringLiteral("rx"), asdu, QStringLiteral("IEC104 总召确认 cause=%1").arg(cause));
        return;
    }
    if (typeId == kTypeClockSync) {
        if (cause == 7) {
            const bool negative = (quint8(asdu.at(2)) & 0x40) != 0;
            QString peerTime;
            if (body.size() >= 10)
                peerTime = parseCp56(body, 3);
            {
                QMutexLocker lock(&m_cmdMutex);
                m_clockSyncState = negative ? QStringLiteral("failed") : QStringLiteral("ok");
                m_clockSyncAckedAt = nowIso();
                m_clockSyncPeerTime = peerTime;
            }
            emitFrame(QStringLiteral("rx"), asdu,
                      negative ? QStringLiteral("IEC104 对时失败")
                               : QStringLiteral("IEC104 对时确认 %1").arg(peerTime));
        }
        return;
    }

    const bool knownType = (typeId == kTypeSinglePoint || typeId == kTypeDoublePoint
                            || typeId == kTypeMeasuredNormalized || typeId == kTypeMeasuredScaled
                            || typeId == kTypeMeasuredFloat || typeId == kTypeSinglePointTime
                            || typeId == kTypeDoublePointTime || typeId == kTypeMeasuredFloatTime);
    if (!knownType)
        return;

    int offset = 0;
    int nextIoa = 0;
    for (int i = 0; i < count && offset + 3 <= body.size(); ++i) {
        int ioa = 0;
        if (sq && i > 0) {
            ioa = nextIoa++;
        } else {
            ioa = quint8(body.at(offset)) | (quint8(body.at(offset + 1)) << 8)
                  | (quint8(body.at(offset + 2)) << 16);
            offset += 3;
            nextIoa = ioa + 1;
        }

        double raw = 0;
        QString quality = QStringLiteral("valid");
        QString ts = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
        int consumed = 0;

        switch (typeId) {
        case kTypeSinglePoint:
        case kTypeSinglePointTime:
            if (offset + 1 > body.size()) return;
            raw = quint8(body.at(offset)) & 0x01;
            quality = qualityFromQds(quint8(body.at(offset)), false);
            consumed = 1;
            if (typeId == kTypeSinglePointTime && offset + 8 <= body.size()) {
                ts = parseCp56(body, offset + 1);
                consumed = 8;
            }
            break;
        case kTypeDoublePoint:
        case kTypeDoublePointTime:
            if (offset + 1 > body.size()) return;
            raw = quint8(body.at(offset)) & 0x03;
            quality = qualityFromQds(quint8(body.at(offset)), false);
            consumed = 1;
            if (typeId == kTypeDoublePointTime && offset + 8 <= body.size()) {
                ts = parseCp56(body, offset + 1);
                consumed = 8;
            }
            break;
        case kTypeMeasuredNormalized:
        case kTypeMeasuredScaled:
            if (offset + 3 > body.size()) return;
            raw = static_cast<qint16>((quint8(body.at(offset)) << 8) | quint8(body.at(offset + 1)));
            if (typeId == kTypeMeasuredNormalized)
                raw /= 32768.0;
            quality = qualityFromQds(quint8(body.at(offset + 2)), true);
            consumed = 3;
            break;
        case kTypeMeasuredFloat:
        case kTypeMeasuredFloatTime: {
            if (offset + 5 > body.size()) return;
            const quint32 bits = (quint32(quint8(body.at(offset))) << 24)
                                 | (quint32(quint8(body.at(offset + 1))) << 16)
                                 | (quint32(quint8(body.at(offset + 2))) << 8)
                                 | quint32(quint8(body.at(offset + 3)));
            float f = 0;
            memcpy(&f, &bits, sizeof(f));
            raw = f;
            quality = qualityFromQds(quint8(body.at(offset + 4)), true);
            consumed = 5;
            if (typeId == kTypeMeasuredFloatTime && offset + 12 <= body.size()) {
                ts = parseCp56(body, offset + 5);
                consumed = 12;
            }
            break;
        }
        default:
            return;
        }

        emitPoint(ioa, raw, quality, ts);
        offset += consumed;
    }
}

bool Iec104Master::waitConfirm(int ioa, bool expectSelect, int timeoutMs, QString *error)
{
    QElapsedTimer timer;
    timer.start();
    m_confirmIoa = -1;
    while (timer.elapsed() < timeoutMs) {
        if (!m_running.loadAcquire())
            break;
        pump(100);
        if (m_confirmIoa != ioa || m_confirmSelect != expectSelect)
            continue;
        if (m_confirmCause == 7 && !m_confirmNegative)
            return true;
        if (m_confirmCause == 10 || m_confirmNegative) {
            if (error)
                *error = expectSelect ? QStringLiteral("预置返校被拒绝 (IOA=%1)").arg(ioa)
                                      : QStringLiteral("执行被拒绝 (IOA=%1)").arg(ioa);
            return false;
        }
    }
    if (error)
        *error = QStringLiteral("等待命令确认超时 (IOA=%1)").arg(ioa);
    return false;
}

void Iec104Master::processCommands()
{
    QList<QSharedPointer<Command>> pending;
    {
        QMutexLocker lock(&m_cmdMutex);
        pending = m_commands;
        m_commands.clear();
    }
    for (const QSharedPointer<Command> &cmd : pending) {
        QString err;
        bool ok = false;
        const PointDef def = pointByIoa(cmd->ioa);
        const bool doubleCommand = def.extra.value(QStringLiteral("ykType")).toString()
                                   == QLatin1String("double");
        const int type = (def.type == QLatin1String("YT"))
                             ? kTypeSetpointFloat
                             : (doubleCommand ? kTypeDoubleCommand : kTypeSingleCommand);

        sendIFrame(buildCommandAsdu(type, cmd->ioa, cmd->value, true));
        if (waitConfirm(cmd->ioa, true, m_cfg.timeoutMs, &err)) {
            sendIFrame(buildCommandAsdu(type, cmd->ioa, cmd->value, false));
            ok = waitConfirm(cmd->ioa, false, m_cfg.timeoutMs, &err);
        }
        if (!ok && err.isEmpty())
            err = QStringLiteral("命令返校失败");

        {
            QMutexLocker lock(&m_cmdMutex);
            cmd->ok = ok;
            cmd->message = ok ? QStringLiteral("预置-返校-执行成功") : err;
            cmd->done = true;
            m_cmdCond.wakeAll();
        }
        emit commandResult(m_cfg.id, cmd->pointNo, ok, ok ? QStringLiteral("预置-返校-执行成功") : err);
    }
}

void Iec104Master::run()
{
    while (m_running.loadAcquire()) {
        m_socket = new QTcpSocket();
        m_socket->connectToHost(m_cfg.host, m_cfg.port);
        if (!m_socket->waitForConnected(m_cfg.timeoutMs)) {
            setOnline(false, QStringLiteral("连接失败: %1").arg(m_socket->errorString()));
            m_socket->deleteLater();
            m_socket = nullptr;
            for (int i = 0; i < m_cfg.retryMs / 100 && m_running.loadAcquire(); ++i)
                QThread::msleep(100);
            continue;
        }

        m_sendSeq = 0;
        m_recvSeq = 0;
        m_rxBuffer.clear();
        sendUFrame(static_cast<quint8>(0x07)); // STARTDT act
        QElapsedTimer started;
        started.start();
        while (started.elapsed() < 1500 && m_running.loadAcquire())
            pump(100);

        if (isOnline()) {
            {
                QMutexLocker lock(&m_cmdMutex);
                m_clockSyncState = QStringLiteral("pending");
                m_clockSyncSentAt = nowIso();
                m_clockSyncAckedAt.clear();
                m_clockSyncPeerTime.clear();
            }
            sendIFrame(buildClockSyncAsdu());
            sendIFrame(buildGiAsdu());
        }

        while (m_running.loadAcquire() && m_socket
               && m_socket->state() == QAbstractSocket::ConnectedState) {
            pump(200);
            processCommands();

            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - m_lastTxMs > 20000)
                sendUFrame(static_cast<quint8>(0x43)); // TESTFR act

            if (m_socket->state() != QAbstractSocket::ConnectedState)
                break;
        }

        if (m_socket) {
            m_socket->abort();
            delete m_socket;
            m_socket = nullptr;
        }
        setOnline(false, QStringLiteral("链路断开"));
        for (int i = 0; i < m_cfg.retryMs / 100 && m_running.loadAcquire(); ++i)
            QThread::msleep(100);
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool Iec104Master::writePoint(int pointNo, double value, QString *error)
{
    if (!m_running.loadAcquire()) {
        if (error) *error = QStringLiteral("通道未启动");
        return false;
    }
    const PointDef def = [this, pointNo]() {
        for (const PointDef &d : m_points) {
            if (d.pointNo == pointNo)
                return d;
        }
        return PointDef{};
    }();
    const int ioa = parseIoa(def.ref);
    if (ioa <= 0) {
        if (error) *error = QStringLiteral("点 %1 未配置 IOA").arg(pointNo);
        return false;
    }

    QSharedPointer<Command> cmd = QSharedPointer<Command>::create();
    cmd->pointNo = pointNo;
    cmd->value = value;
    cmd->ioa = ioa;

    QMutexLocker lock(&m_cmdMutex);
    m_commands.append(cmd);
    const int waitMs = m_cfg.timeoutMs * 2 + 3000;
    QElapsedTimer timer;
    timer.start();
    while (!cmd->done) {
        const int remain = waitMs - static_cast<int>(timer.elapsed());
        if (remain <= 0)
            break;
        m_cmdCond.wait(&m_cmdMutex, static_cast<unsigned long>(remain));
    }
    if (!cmd->done) {
        m_commands.removeAll(cmd);
        if (error) *error = QStringLiteral("遥控执行超时");
        return false;
    }
    if (!cmd->ok && error)
        *error = cmd->message;
    return cmd->ok;
}

QJsonObject Iec104Master::statistics() const
{
    QString lastError;
    QJsonObject clockSync;
    {
        QMutexLocker lock(&m_cmdMutex);
        lastError = m_lastErrorText;
        clockSync = QJsonObject{
            {QStringLiteral("state"), m_clockSyncState},
            {QStringLiteral("sentAt"), m_clockSyncSentAt},
            {QStringLiteral("ackedAt"), m_clockSyncAckedAt},
            {QStringLiteral("peerTime"), m_clockSyncPeerTime}
        };
    }
    return QJsonObject{
        {QStringLiteral("id"), m_cfg.id},
        {QStringLiteral("protocol"), m_cfg.protocol},
        {QStringLiteral("online"), isOnline()},
        {QStringLiteral("rx"), m_rxCount.loadAcquire()},
        {QStringLiteral("tx"), m_txCount.loadAcquire()},
        {QStringLiteral("errors"), m_errorCount.loadAcquire()},
        {QStringLiteral("lastError"), lastError},
        {QStringLiteral("clockSync"), clockSync}
    };
}
