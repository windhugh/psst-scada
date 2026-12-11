#include "ModbusTcpMaster.h"

#include <QTcpSocket>
#include <QDateTime>
#include <QThread>
#include <QElapsedTimer>
#include <QMutexLocker>
#include <QJsonObject>

namespace {
quint32 readU32(const QByteArray &data, int offset, const QString &order)
{
    const quint32 abcd = (quint32(quint8(data.at(offset))) << 24)
                         | (quint32(quint8(data.at(offset + 1))) << 16)
                         | (quint32(quint8(data.at(offset + 2))) << 8)
                         | quint32(quint8(data.at(offset + 3)));
    if (order == QLatin1String("CDAB"))
        return ((abcd & 0x0000FFFF) << 16) | ((abcd & 0xFFFF0000) >> 16);
    if (order == QLatin1String("BADC"))
        return ((abcd & 0xFF00FF00) >> 8) | ((abcd & 0x00FF00FF) << 8);
    if (order == QLatin1String("DCBA"))
        return ((abcd & 0x000000FF) << 24) | ((abcd & 0x0000FF00) << 8)
               | ((abcd & 0x00FF0000) >> 8) | ((abcd & 0xFF000000) >> 24);
    return abcd;
}
}

ModbusTcpMaster::ModbusTcpMaster(const ChannelConfig &config, const QList<PointDef> &points, QObject *parent)
    : IProtocolDriver(config, parent), m_points(points)
{
}

ModbusTcpMaster::~ModbusTcpMaster()
{
    stop();
}

void ModbusTcpMaster::start()
{
    if (m_thread)
        return;
    m_running.storeRelease(1);
    m_thread = QThread::create([this]() { pollLoop(); });
    m_thread->setObjectName(QStringLiteral("modbus-%1").arg(m_cfg.id));
    m_thread->start();
}

void ModbusTcpMaster::stop()
{
    m_running.storeRelease(0);
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.clear();
        m_cmdCond.wakeAll();
    }
    if (m_thread) {
        m_thread->wait(5000);
        delete m_thread;
        m_thread = nullptr;
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool ModbusTcpMaster::parseRef(const QString &ref, Area *area, int *address,
                               QString *dataType, QString *byteOrder)
{
    const QString r = ref.trimmed().toUpper();
    *dataType = QStringLiteral("U16");
    *byteOrder = QStringLiteral("ABCD");
    *address = 0;

    if (r.contains(QLatin1Char(':'))) {
        const QStringList parts = r.split(QLatin1Char(':'));
        const QString a = parts.value(0);
        if (a == QLatin1String("CO")) *area = Area::Coil;
        else if (a == QLatin1String("DI")) *area = Area::DiscreteInput;
        else if (a == QLatin1String("HR")) *area = Area::Holding;
        else if (a == QLatin1String("IR")) *area = Area::Input;
        else return false;
        bool ok = false;
        *address = parts.value(1).toInt(&ok);
        if (!ok || *address < 0)
            return false;
        if (parts.size() > 2 && !parts.at(2).isEmpty())
            *dataType = parts.at(2);
        if (parts.size() > 3 && !parts.at(3).isEmpty())
            *byteOrder = parts.at(3);
        return true;
    }

    // Modicon 编号：0xxxx 线圈 / 1xxxx 离散量 / 3xxxx 输入寄存器 / 4xxxx 保持寄存器
    bool ok = false;
    const int no = r.toInt(&ok);
    if (!ok || no < 0)
        return false;
    if (no >= 40001) { *area = Area::Holding; *address = no - 40001; }
    else if (no >= 30001) { *area = Area::Input; *address = no - 30001; }
    else if (no >= 10001) { *area = Area::DiscreteInput; *address = no - 10001; }
    else if (no >= 1) { *area = Area::Coil; *address = no - 1; }
    else return false;
    return true;
}

bool ModbusTcpMaster::transact(const QByteArray &pdu, QByteArray *response, QString *error)
{
    QTcpSocket socket;
    socket.connectToHost(m_cfg.host, m_cfg.port);
    if (!socket.waitForConnected(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("连接失败: %1").arg(socket.errorString());
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    QByteArray frame;
    const quint16 tid = nextTransaction();
    frame.append(char((tid >> 8) & 0xFF));
    frame.append(char(tid & 0xFF));
    frame.append(char(0));
    frame.append(char(0));
    // MBAP 长度包含 1 字节单元标识
    frame.append(char(((pdu.size() + 1) >> 8) & 0xFF));
    frame.append(char((pdu.size() + 1) & 0xFF));
    frame.append(char(1)); // 单元标识
    frame.append(pdu);

    socket.write(frame);
    emitFrame(QStringLiteral("tx"), frame, QStringLiteral("Modbus 请求 FC%1").arg(int(quint8(pdu.at(0)))));
    m_txCount.fetchAndAddOrdered(1);

    if (!socket.waitForBytesWritten(m_cfg.timeoutMs)) {
        if (error) *error = QStringLiteral("发送超时");
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }

    QByteArray buf;
    while (buf.size() < 6) {
        if (!socket.waitForReadyRead(m_cfg.timeoutMs)) {
            if (error) *error = QStringLiteral("响应超时");
            m_errorCount.fetchAndAddOrdered(1);
            return false;
        }
        buf.append(socket.readAll());
    }
    const int len = (quint8(buf.at(4)) << 8) | quint8(buf.at(5));
    while (buf.size() < 6 + len) {
        if (!socket.waitForReadyRead(m_cfg.timeoutMs)) {
            if (error) *error = QStringLiteral("响应不完整");
            m_errorCount.fetchAndAddOrdered(1);
            return false;
        }
        buf.append(socket.readAll());
    }

    emitFrame(QStringLiteral("rx"), buf, QStringLiteral("Modbus 响应"));
    m_rxCount.fetchAndAddOrdered(1);

    const QByteArray respPdu = buf.mid(7, qMax(0, len - 1));
    if (respPdu.size() >= 2 && (quint8(respPdu.at(0)) & 0x80)) {
        if (error)
            *error = QStringLiteral("异常码 0x%1").arg(quint8(respPdu.at(1)), 2, 16, QLatin1Char('0'));
        m_errorCount.fetchAndAddOrdered(1);
        return false;
    }
    *response = respPdu;
    return true;
}

bool ModbusTcpMaster::readPoint(const PointDef &def, double *raw, QString *quality, QString *error)
{
    Area area{};
    int address = 0;
    QString dataType;
    QString order;
    if (!parseRef(def.ref, &area, &address, &dataType, &order)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }

    const bool coil = (area == Area::Coil || area == Area::DiscreteInput);
    const bool is32 = (dataType == QLatin1String("U32") || dataType == QLatin1String("S32")
                       || dataType == QLatin1String("F32"));
    const int quantity = coil ? 1 : (is32 ? 2 : 1);

    QByteArray pdu;
    pdu.append(char(coil ? (area == Area::Coil ? 1 : 2) : (area == Area::Holding ? 3 : 4)));
    pdu.append(char((address >> 8) & 0xFF));
    pdu.append(char(address & 0xFF));
    pdu.append(char((quantity >> 8) & 0xFF));
    pdu.append(char(quantity & 0xFF));

    QByteArray resp;
    if (!transact(pdu, &resp, error))
        return false;
    if (resp.size() < 3) {
        if (error) *error = QStringLiteral("响应长度不足");
        return false;
    }
    const int byteCount = quint8(resp.at(1));
    const int expectedBytes = coil ? (quantity + 7) / 8 : 2 * quantity;
    if (resp.size() < 2 + byteCount || byteCount < expectedBytes) {
        if (error) *error = QStringLiteral("字节数不匹配");
        return false;
    }
    const QByteArray data = resp.mid(2, byteCount);

    if (coil) {
        *raw = (quint8(data.at(0)) & 0x01) ? 1.0 : 0.0;
    } else if (dataType == QLatin1String("F32")) {
        const quint32 bits = readU32(data, 0, order);
        float f = 0;
        memcpy(&f, &bits, sizeof(f));
        *raw = f;
    } else if (dataType == QLatin1String("S32")) {
        *raw = static_cast<qint32>(readU32(data, 0, order));
    } else if (dataType == QLatin1String("U32")) {
        *raw = static_cast<double>(readU32(data, 0, order));
    } else if (dataType == QLatin1String("S16")) {
        *raw = static_cast<qint16>((quint8(data.at(0)) << 8) | quint8(data.at(1)));
    } else {
        *raw = double((quint8(data.at(0)) << 8) | quint8(data.at(1)));
    }
    *quality = QStringLiteral("valid");
    return true;
}

bool ModbusTcpMaster::writeDirect(const PointDef &def, double value, QString *error)
{
    Area area{};
    int address = 0;
    QString dataType;
    QString order;
    if (!parseRef(def.ref, &area, &address, &dataType, &order)) {
        if (error) *error = QStringLiteral("协议引用非法: %1").arg(def.ref);
        return false;
    }

    QByteArray pdu;
    if (area == Area::Coil) {
        pdu.append(char(5));
        pdu.append(char((address >> 8) & 0xFF));
        pdu.append(char(address & 0xFF));
        pdu.append(char(value > 0 ? 0xFF : 0x00));
        pdu.append(char(0));
    } else if (area == Area::Holding) {
        const bool is32 = (dataType == QLatin1String("U32") || dataType == QLatin1String("S32")
                           || dataType == QLatin1String("F32"));
        if (is32) {
            quint32 bits = 0;
            if (dataType == QLatin1String("F32")) {
                const float f = static_cast<float>(value);
                memcpy(&bits, &f, sizeof(bits));
            } else {
                bits = static_cast<quint32>(static_cast<qint32>(value));
            }
            QByteArray bytes;
            bytes.append(char((bits >> 24) & 0xFF));
            bytes.append(char((bits >> 16) & 0xFF));
            bytes.append(char((bits >> 8) & 0xFF));
            bytes.append(char(bits & 0xFF));
            if (order == QLatin1String("CDAB")) {
                const QByteArray src = bytes;
                bytes = QByteArray(4, '\0');
                bytes[0] = src.at(2);
                bytes[1] = src.at(3);
                bytes[2] = src.at(0);
                bytes[3] = src.at(1);
            } else if (order == QLatin1String("DCBA")) {
                const QByteArray src = bytes;
                bytes = QByteArray(4, '\0');
                bytes[0] = src.at(3);
                bytes[1] = src.at(2);
                bytes[2] = src.at(1);
                bytes[3] = src.at(0);
            }
            pdu.append(char(16));
            pdu.append(char((address >> 8) & 0xFF));
            pdu.append(char(address & 0xFF));
            pdu.append(char(0));
            pdu.append(char(2));
            pdu.append(char(4));
            pdu.append(bytes);
        } else {
            const quint16 v = static_cast<quint16>(qRound(value));
            pdu.append(char(6));
            pdu.append(char((address >> 8) & 0xFF));
            pdu.append(char(address & 0xFF));
            pdu.append(char((v >> 8) & 0xFF));
            pdu.append(char(v & 0xFF));
        }
    } else {
        if (error) *error = QStringLiteral("该点不支持写操作");
        return false;
    }

    QByteArray resp;
    return transact(pdu, &resp, error);
}

void ModbusTcpMaster::pollLoop()
{
    while (m_running.loadAcquire()) {
        bool allOk = true;
        for (const PointDef &def : m_points) {
            if (!m_running.loadAcquire())
                break;
            if (def.type == QLatin1String("YK"))
                continue;
            double raw = 0;
            QString quality = QStringLiteral("invalid");
            QString err;
            if (readPoint(def, &raw, &quality, &err)) {
                UnifiedEvent e;
                e.pointNo = def.pointNo;
                e.channelId = m_cfg.id;
                e.protocol = m_cfg.protocol;
                e.raw = raw;
                e.scale = def.scale;
                e.offset = def.offset;
                e.quality = quality;
                e.timestamp = nowIso();
                emit pointEvent(e);
            } else {
                allOk = false;
                {
                    QMutexLocker lock(&m_cmdMutex);
                    m_lastErrorText = err;
                }
                UnifiedEvent e;
                e.pointNo = def.pointNo;
                e.channelId = m_cfg.id;
                e.protocol = m_cfg.protocol;
                e.raw = 0;
                e.quality = QStringLiteral("timeout");
                e.timestamp = nowIso();
                emit pointEvent(e);
            }
        }
        if (allOk)
            setOnline(true, QString());
        else
            setOnline(false, QStringLiteral("采集超时"));

        processCommands();
        if (!m_running.loadAcquire())
            break;
        QThread::msleep(static_cast<unsigned long>(qMax(200, m_cfg.periodMs)));
    }
    setOnline(false, QStringLiteral("通道停止"));
}

bool ModbusTcpMaster::processCommands()
{
    QList<QSharedPointer<Command>> pending;
    {
        QMutexLocker lock(&m_cmdMutex);
        pending = m_commands;
        m_commands.clear();
    }
    for (const QSharedPointer<Command> &cmd : pending) {
        QString err;
        PointDef def;
        for (const PointDef &d : m_points) {
            if (d.pointNo == cmd->pointNo) {
                def = d;
                break;
            }
        }
        const bool ok = !def.ref.isEmpty() && writeDirect(def, cmd->value, &err);
        {
            QMutexLocker lock(&m_cmdMutex);
            cmd->ok = ok;
            cmd->message = ok ? QStringLiteral("执行成功") : err;
            cmd->done = true;
            m_cmdCond.wakeAll();
        }
        emit commandResult(m_cfg.id, cmd->pointNo, ok, ok ? QStringLiteral("执行成功") : err);
    }
    return true;
}

bool ModbusTcpMaster::writePoint(int pointNo, double value, QString *error)
{
    if (!m_running.loadAcquire()) {
        if (error) *error = QStringLiteral("通道未启动");
        return false;
    }
    QSharedPointer<Command> cmd = QSharedPointer<Command>::create();
    cmd->pointNo = pointNo;
    cmd->value = value;

    // 异步下发：采集线程在下一轮轮询后执行，结果通过 commandResult 上报，
    // 避免阻塞 HTTP 主线程（内置仿真从站也运行在主线程）。
    {
        QMutexLocker lock(&m_cmdMutex);
        m_commands.append(cmd);
    }
    return true;
}

QJsonObject ModbusTcpMaster::statistics() const
{
    QString lastError;
    {
        QMutexLocker lock(&m_cmdMutex);
        lastError = m_lastErrorText;
    }
    return QJsonObject{
        {QStringLiteral("id"), m_cfg.id},
        {QStringLiteral("protocol"), m_cfg.protocol},
        {QStringLiteral("online"), isOnline()},
        {QStringLiteral("rx"), m_rxCount.loadAcquire()},
        {QStringLiteral("tx"), m_txCount.loadAcquire()},
        {QStringLiteral("errors"), m_errorCount.loadAcquire()},
        {QStringLiteral("lastError"), lastError}
    };
}
