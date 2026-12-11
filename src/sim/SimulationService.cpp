#include "SimulationService.h"
#ifndef PSST_SIM_STANDALONE
#include "driver/DriverManager.h"
#include "driver/Ied61850MockDriver.h"
#endif
#include "common/Logger.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QJsonArray>
#include <QtMath>
#include <QtEndian>

SimulationService::SimulationService(DriverManager *drivers, QObject *parent)
    : QObject(parent), m_drivers(drivers)
{
    m_holding.fill(0, 256);
    m_input.fill(0, 256);
    m_coils.fill(false, 128);
    m_discrete.fill(false, 128);

    auto *timer = new QTimer(this);
    timer->setInterval(1000);
    connect(timer, &QTimer::timeout, this, &SimulationService::onTick);
    timer->start();
}

void SimulationService::start(quint16 modbusPort)
{
    if (m_server)
        return;
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &SimulationService::onNewConnection);
    if (!m_server->listen(QHostAddress::LocalHost, modbusPort)) {
        PSST_LOG_ERROR(QStringLiteral("Modbus 从站监听失败: %1").arg(m_server->errorString()));
        delete m_server;
        m_server = nullptr;
        return;
    }
    m_port = modbusPort;
    PSST_LOG_INFO(QStringLiteral("Modbus 仿真从站已启动 127.0.0.1:%1").arg(modbusPort));
}

void SimulationService::stop()
{
    if (!m_server)
        return;
    for (QTcpSocket *socket : m_buffers.keys())
        socket->disconnectFromHost();
    m_buffers.clear();
    m_server->close();
    m_server->deleteLater();
    m_server = nullptr;
    m_port = 0;
    PSST_LOG_INFO(QStringLiteral("Modbus 仿真从站已停止"));
}

bool SimulationService::isRunning() const
{
    return m_server && m_server->isListening();
}

void SimulationService::onNewConnection()
{
    while (m_server && m_server->hasPendingConnections()) {
        QTcpSocket *socket = m_server->nextPendingConnection();
        m_buffers.insert(socket, QByteArray());
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() { onReadyRead(socket); });
        connect(socket, &QTcpSocket::disconnected, this, [this, socket]() {
            m_buffers.remove(socket);
            socket->deleteLater();
        });
    }
}

void SimulationService::onReadyRead(QTcpSocket *socket)
{
    if (m_fault == QLatin1String("timeout"))
        return;
    QByteArray &buf = m_buffers[socket];
    buf.append(socket->readAll());

    while (buf.size() >= 8) {
        const quint16 tid = (quint8(buf.at(0)) << 8) | quint8(buf.at(1));
        const int len = (quint8(buf.at(4)) << 8) | quint8(buf.at(5));
        if (buf.size() < 6 + len)
            break;
        const QByteArray pdu = buf.mid(7, len - 1);
        buf.remove(0, 6 + len);
        handlePdu(socket, tid, pdu);
    }
}

void SimulationService::writeResponse(QTcpSocket *socket, quint16 tid, const QByteArray &pdu)
{
    QByteArray frame;
    frame.append(char((tid >> 8) & 0xFF));
    frame.append(char(tid & 0xFF));
    frame.append(char(0));
    frame.append(char(0));
    frame.append(char(((pdu.size() + 1) >> 8) & 0xFF));
    frame.append(char((pdu.size() + 1) & 0xFF));
    frame.append(char(1));
    frame.append(pdu);
    socket->write(frame);
}

void SimulationService::handlePdu(QTcpSocket *socket, quint16 tid, const QByteArray &pdu)
{
    if (pdu.isEmpty())
        return;
    const quint8 fc = quint8(pdu.at(0));
    if (m_fault == QLatin1String("exception")) {
        QByteArray ex;
        ex.append(char(fc | 0x80));
        ex.append(char(0x04));
        writeResponse(socket, tid, ex);
        return;
    }

    if (fc == 3 || fc == 4) {
        if (pdu.size() < 5)
            return;
        const int address = (quint8(pdu.at(1)) << 8) | quint8(pdu.at(2));
        const int quantity = (quint8(pdu.at(3)) << 8) | quint8(pdu.at(4));
        const QVector<quint16> &bank = (fc == 3) ? m_holding : m_input;
        if (address < 0 || address + quantity > bank.size() || quantity <= 0)
            return;
        QByteArray resp;
        resp.append(char(fc));
        resp.append(char((quantity * 2) & 0xFF));
        for (int i = 0; i < quantity; ++i) {
            const quint16 v = bank.at(address + i);
            resp.append(char((v >> 8) & 0xFF));
            resp.append(char(v & 0xFF));
        }
        writeResponse(socket, tid, resp);
        return;
    }

    if (fc == 1 || fc == 2) {
        if (pdu.size() < 5)
            return;
        const int address = (quint8(pdu.at(1)) << 8) | quint8(pdu.at(2));
        const int quantity = (quint8(pdu.at(3)) << 8) | quint8(pdu.at(4));
        const QVector<bool> &bank = (fc == 1) ? m_coils : m_discrete;
        if (address < 0 || address + quantity > bank.size() || quantity <= 0)
            return;
        const int bytes = (quantity + 7) / 8;
        QByteArray data(bytes, 0);
        for (int i = 0; i < quantity; ++i) {
            if (bank.at(address + i))
                data[i / 8] = char(quint8(data.at(i / 8)) | (1 << (i % 8)));
        }
        QByteArray resp;
        resp.append(char(fc));
        resp.append(char(bytes));
        resp.append(data);
        writeResponse(socket, tid, resp);
        return;
    }

    if (fc == 5) {
        if (pdu.size() < 5)
            return;
        const int address = (quint8(pdu.at(1)) << 8) | quint8(pdu.at(2));
        if (address >= 0 && address < m_coils.size())
            m_coils[address] = (quint8(pdu.at(3)) == 0xFF);
        writeResponse(socket, tid, pdu);
        return;
    }
    if (fc == 6) {
        if (pdu.size() < 5)
            return;
        const int address = (quint8(pdu.at(1)) << 8) | quint8(pdu.at(2));
        const quint16 value = (quint8(pdu.at(3)) << 8) | quint8(pdu.at(4));
        if (address >= 0 && address < m_holding.size())
            m_holding[address] = value;
        writeResponse(socket, tid, pdu);
        return;
    }
    if (fc == 16) {
        if (pdu.size() < 6)
            return;
        const int address = (quint8(pdu.at(1)) << 8) | quint8(pdu.at(2));
        const int quantity = (quint8(pdu.at(3)) << 8) | quint8(pdu.at(4));
        const int byteCount = quint8(pdu.at(5));
        if (pdu.size() < 6 + byteCount)
            return;
        for (int i = 0; i < quantity; ++i) {
            const int idx = 6 + i * 2;
            if (idx + 1 >= pdu.size() || address + i >= m_holding.size())
                break;
            m_holding[address + i] = quint16((quint8(pdu.at(idx)) << 8) | quint8(pdu.at(idx + 1)));
        }
        QByteArray resp;
        resp.append(char(16));
        resp.append(pdu.mid(1, 4));
        writeResponse(socket, tid, resp);
        return;
    }

    QByteArray ex;
    ex.append(char(fc | 0x80));
    ex.append(char(0x01));
    writeResponse(socket, tid, ex);
}

void SimulationService::onTick()
{
    ++m_tick;
    m_holding[0] = static_cast<quint16>(2200 + 60 * qSin(m_tick / 10.0));
    m_holding[1] = static_cast<quint16>(152 + 20 * qSin(m_tick / 7.0));
    m_holding[2] = static_cast<quint16>(3300 + 120 * qSin(m_tick / 9.0));
    m_holding[3] = static_cast<quint16>(365 + 10 * qSin(m_tick / 15.0));
    // 压板控制字：0 退出 / 1 投入 / 2 不确定 / 3 采集故障，循环演示
    static const quint16 words[] = {1, 1, 1, 2, 1, 0, 1, 3, 1, 1};
    m_holding[4] = words[(m_tick / 10) % 10];
    m_coils[0] = ((m_tick / 5) % 2) == 0;
    m_input[0] = m_holding[0];
}

void SimulationService::setModbusPoint(int address, double value)
{
    if (address >= 0 && address < m_holding.size())
        m_holding[address] = static_cast<quint16>(qRound(value));
}

void SimulationService::setFault(const QString &fault)
{
    m_fault = fault;
}

quint16 SimulationService::holdingValue(int index) const
{
    return m_holding.value(index, 0);
}

bool SimulationService::coilValue(int index) const
{
    return m_coils.value(index, false);
}

bool SimulationService::setHoldingValue(int index, quint16 value)
{
    if (index < 0 || index >= m_holding.size())
        return false;
    m_holding[index] = value;
    return true;
}

bool SimulationService::setCoilValue(int index, bool value)
{
    if (index < 0 || index >= m_coils.size())
        return false;
    m_coils[index] = value;
    return true;
}

void SimulationService::applyIedOption(const QString &key, bool value)
{
#ifdef PSST_SIM_STANDALONE
    Q_UNUSED(key);
    Q_UNUSED(value);
#else
    if (!m_drivers)
        return;
    for (const ChannelConfig &c : m_drivers->channels()) {
        Ied61850MockDriver *mock = m_drivers->mockDriver(c.id);
        if (!mock)
            continue;
        if (key == QLatin1String("paused"))
            mock->setPaused(value);
        else if (key == QLatin1String("linkDown"))
            mock->setLinkDown(value);
        else if (key == QLatin1String("qualityAbnormal"))
            mock->setQualityAbnormal(value);
        else if (key == QLatin1String("reportLost"))
            mock->setReportLost(value);
    }
#endif
}

void SimulationService::setIedOptions(const QJsonObject &options)
{
    for (auto it = options.constBegin(); it != options.constEnd(); ++it)
        applyIedOption(it.key(), it.value().toBool());
}

void SimulationService::setIedPointValue(int pointNo, double value)
{
#ifdef PSST_SIM_STANDALONE
    Q_UNUSED(pointNo);
    Q_UNUSED(value);
#else
    if (!m_drivers)
        return;
    for (const ChannelConfig &c : m_drivers->channels()) {
        Ied61850MockDriver *mock = m_drivers->mockDriver(c.id);
        if (mock)
            mock->setPointValue(pointNo, value);
    }
#endif
}

QJsonObject SimulationService::status() const
{
    QJsonArray regs;
    for (int i = 0; i < 8; ++i)
        regs.append(m_holding.value(i));

    QJsonArray coils;
    for (int i = 0; i < 8; ++i)
        coils.append(m_coils.value(i));

    QJsonObject ied;
#ifndef PSST_SIM_STANDALONE
    if (m_drivers) {
        for (const ChannelConfig &c : m_drivers->channels()) {
            Ied61850MockDriver *mock = m_drivers->mockDriver(c.id);
            if (mock) {
                ied = mock->statistics();
                break;
            }
        }
    }
#endif

    return QJsonObject{
        {QStringLiteral("modbusRunning"), isRunning()},
        {QStringLiteral("modbusPort"), int(m_port)},
        {QStringLiteral("fault"), m_fault},
        {QStringLiteral("holding"), regs},
        {QStringLiteral("coils"), coils},
        {QStringLiteral("ied"), ied}
    };
}
