#include "PrivateFrameServer.h"

#include "common/Logger.h"
#include "common/PrivateFrameCodec.h"
#include "sim/SimulationService.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QHostAddress>

PrivateFrameServer::PrivateFrameServer(SimulationService *sim, QObject *parent)
    : QObject(parent), m_sim(sim)
{
}

bool PrivateFrameServer::start(const QString &host, quint16 port, bool crc, bool littleEndian)
{
    if (m_server)
        return true;
    m_crc = crc;
    m_littleEndian = littleEndian;
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &PrivateFrameServer::onNewConnection);

    QHostAddress address(QHostAddress::LocalHost);
    if (!host.isEmpty() && host != QLatin1String("0.0.0.0"))
        address.setAddress(host);
    else if (host == QLatin1String("0.0.0.0"))
        address = QHostAddress::Any;

    if (!m_server->listen(address, port)) {
        PSST_LOG_ERROR(QStringLiteral("私有帧服务端监听失败 %1:%2: %3")
                           .arg(address.toString()).arg(port).arg(m_server->errorString()));
        delete m_server;
        m_server = nullptr;
        return false;
    }
    m_port = port;
    PSST_LOG_INFO(QStringLiteral("私有帧服务端已启动 %1:%2（CRC=%3 端序=%4）")
                      .arg(address.toString()).arg(port)
                      .arg(m_crc ? QStringLiteral("on") : QStringLiteral("off"),
                           m_littleEndian ? QStringLiteral("little") : QStringLiteral("big")));
    return true;
}

void PrivateFrameServer::stop()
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
    PSST_LOG_INFO(QStringLiteral("私有帧服务端已停止"));
}

bool PrivateFrameServer::isRunning() const
{
    return m_server && m_server->isListening();
}

void PrivateFrameServer::onNewConnection()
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

void PrivateFrameServer::onReadyRead(QTcpSocket *socket)
{
    QByteArray &buf = m_buffers[socket];
    buf.append(socket->readAll());
    while (true) {
        quint16 addr = 0;
        quint8 func = 0;
        QByteArray data;
        QString err;
        const auto result = PrivateFrame::decode(&buf, m_crc, m_littleEndian,
                                                 &addr, &func, &data, &err);
        if (result == PrivateFrame::DecodeResult::NeedMore)
            break;
        if (result == PrivateFrame::DecodeResult::Bad) {
            PSST_LOG_WARN(QStringLiteral("私有帧解析失败: %1").arg(err));
            continue;
        }
        handleFrame(socket, func, data);
    }
}

void PrivateFrameServer::handleFrame(QTcpSocket *socket, quint8 func, const QByteArray &data)
{
    if (m_sim->fault() == QLatin1String("timeout"))
        return;

    const auto send = [this, socket](quint8 f, const QByteArray &body) {
        socket->write(PrivateFrame::encode(1, f, body, m_crc, m_littleEndian));
    };

    if (m_sim->fault() == QLatin1String("exception")) {
        QByteArray body;
        body.append(char(0x04));
        send(quint8(func | 0x80), body);
        return;
    }

    if (func == 0x03 || func == 0x01) {
        if (data.size() < 4)
            return;
        const int start = PrivateFrame::readU16(data, 0, m_littleEndian);
        const int quantity = PrivateFrame::readU16(data, 2, m_littleEndian);
        if (quantity <= 0 || quantity > 125)
            return;

        QByteArray body;
        if (func == 0x03) {
            body.append(char(quantity * 2));
            for (int i = 0; i < quantity; ++i)
                PrivateFrame::appendU16(body, m_sim->holdingValue(start + i), m_littleEndian);
        } else {
            const int bytes = (quantity + 7) / 8;
            QByteArray bits(bytes, 0);
            for (int i = 0; i < quantity; ++i) {
                if (m_sim->coilValue(start + i))
                    bits[i / 8] = char(quint8(bits.at(i / 8)) | (1 << (i % 8)));
            }
            body.append(char(bytes));
            body.append(bits);
        }
        send(func, body);
        return;
    }

    if (func == 0x05) {
        if (data.size() < 4)
            return;
        const int start = PrivateFrame::readU16(data, 0, m_littleEndian);
        const quint16 value = PrivateFrame::readU16(data, 2, m_littleEndian);
        m_sim->setCoilValue(start, value == 0xFF00 || value == 0x0001);
        send(func, data);
        return;
    }

    if (func == 0x06) {
        if (data.size() < 4)
            return;
        const int start = PrivateFrame::readU16(data, 0, m_littleEndian);
        m_sim->setHoldingValue(start, PrivateFrame::readU16(data, 2, m_littleEndian));
        send(func, data);
        return;
    }

    QByteArray body;
    body.append(char(0x01));
    send(quint8(func | 0x80), body);
}
