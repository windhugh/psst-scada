#include "common/iec104/Iec104Codec.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QTcpSocket>

#include <cstdio>
#include <cstdlib>

// 临时 104 解码探针：连接前置机，执行 STARTDT、总召，可选遥控/遥调预置→执行
// 用法：psst-104probe [host] [port] [commonAddress] [cmdIoa] [cmdValue] [cmdType]
//   cmdType: 45=单点遥控（默认）, 50=短浮点遥调
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("psst-104probe"));

    const QString host = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("127.0.0.1");
    const quint16 port = argc > 2 ? quint16(QString::fromLocal8Bit(argv[2]).toUShort()) : 2404;
    const int commonAddress = argc > 3 ? QString::fromLocal8Bit(argv[3]).toInt() : 1;
    const int cmdIoa = argc > 4 ? QString::fromLocal8Bit(argv[4]).toInt() : 0;
    const double cmdValue = argc > 5 ? QString::fromLocal8Bit(argv[5]).toDouble() : 1.0;
    const int cmdType = argc > 6 ? QString::fromLocal8Bit(argv[6]).toInt() : 45;

    QTcpSocket socket;
    socket.connectToHost(host, port);
    if (!socket.waitForConnected(3000)) {
        std::fprintf(stderr, "连接失败 %s:%u\n", qPrintable(host), unsigned(port));
        return 1;
    }
    std::printf("已连接 %s:%u，公共地址=%d\n", qPrintable(host), unsigned(port), commonAddress);

    auto send = [&socket](const QByteArray &frame) {
        std::printf("TX %s\n", qPrintable(QString::fromLatin1(frame.toHex(' ').toUpper())));
        socket.write(frame);
        socket.waitForBytesWritten(1000);
    };

    send(Iec104::Codec::buildU(0x07)); // STARTDT act

    bool started = false;
    bool giFinished = false;
    bool selectSent = false;
    bool executeSent = false;
    bool controlDone = false;
    bool controlOk = false;
    qint64 controlDoneAt = 0;
    quint16 sendSeq = 0;
    quint16 recvSeq = 0;
    int objects = 0;
    QByteArray buffer;
    QElapsedTimer timer;
    timer.start();

    auto sendCommand = [&](bool select) {
        const QByteArray asdu = Iec104::Codec::buildCommand(cmdType, cmdIoa, cmdValue,
                                                            select, commonAddress);
        send(Iec104::Codec::buildI(sendSeq, recvSeq, asdu));
        sendSeq = quint16((sendSeq + 1) & 0x7FFF);
    };

    while (timer.elapsed() < 15000) {
        if (giFinished && cmdIoa <= 0 && !controlDone)
            break; // 无命令测试，总召结束即退出
        if (controlDone && timer.elapsed() - controlDoneAt > 6000)
            break; // 命令完成后继续观察 6 秒变化量/变位上送

        if (!socket.waitForReadyRead(200))
            continue;
        buffer.append(socket.readAll());

        while (buffer.size() >= 2) {
            if (quint8(buffer.at(0)) != 0x68) {
                buffer.remove(0, 1);
                continue;
            }
            const int len = quint8(buffer.at(1));
            if (buffer.size() < 2 + len)
                break;
            const QByteArray frame = buffer.left(2 + len);
            buffer.remove(0, 2 + len);
            std::printf("RX %s\n", qPrintable(QString::fromLatin1(frame.toHex(' ').toUpper())));

            Iec104::Apdu apdu;
            QString error;
            if (!Iec104::Codec::parseApdu(frame, &apdu, &error)) {
                std::printf("  非法 APDU: %s\n", qPrintable(error));
                continue;
            }

            if (apdu.type == Iec104::FrameType::U) {
                std::printf("  U帧 0x%02X\n", unsigned(apdu.uType));
                if (apdu.uType == 0x0B && !started) {
                    started = true;
                    const QByteArray asdu = Iec104::Codec::buildGeneralInterrogation(commonAddress);
                    send(Iec104::Codec::buildI(sendSeq, recvSeq, asdu));
                    sendSeq = quint16((sendSeq + 1) & 0x7FFF);
                }
                continue;
            }
            if (apdu.type == Iec104::FrameType::S)
                continue;

            recvSeq = quint16((apdu.sendSeq + 1) & 0x7FFF);
            Iec104::Asdu asdu;
            if (Iec104::Codec::parseAsdu(apdu.asdu, &asdu, &error)) {
                std::printf("  %s\n", qPrintable(Iec104::Codec::describe(asdu)));
                if (asdu.cause == Iec104::CauseInterrogated)
                    objects += asdu.objects.size();

                if (asdu.typeId == Iec104::C_IC_NA_1
                    && asdu.cause == Iec104::CauseActivationTerm) {
                    giFinished = true;
                    if (cmdIoa > 0 && !selectSent) {
                        selectSent = true;
                        sendCommand(true);
                    }
                } else if (cmdIoa > 0 && asdu.typeId == cmdType) {
                    const bool selectEcho = !asdu.objects.isEmpty() && asdu.objects.first().select;
                    if (selectEcho && asdu.cause == Iec104::CauseActivationCon && !executeSent) {
                        executeSent = true;
                        sendCommand(false);
                    } else if (!selectEcho && executeSent
                               && (asdu.cause == Iec104::CauseActivationCon
                                   || asdu.cause == Iec104::CauseActivationTerm)) {
                        controlDone = true;
                        controlOk = (asdu.cause == Iec104::CauseActivationCon);
                        controlDoneAt = timer.elapsed();
                    }
                }
            } else {
                std::printf("  ASDU 解码失败: %s\n", qPrintable(error));
            }
            send(Iec104::Codec::buildS(recvSeq));
        }
    }

    socket.disconnectFromHost();
    std::printf("总召结束=%d，解码监视对象 %d 个\n", giFinished ? 1 : 0, objects);
    if (cmdIoa > 0) {
        std::printf("遥控/遥调 IOA=%d 值=%g 类型=%d 执行=%s\n",
                    cmdIoa, cmdValue, cmdType,
                    controlDone ? (controlOk ? "成功" : "失败") : "超时");
        return controlDone && controlOk ? 0 : 4;
    }
    if (giFinished)
        return 0;
    std::fprintf(stderr, "总召超时\n");
    return 3;
}
