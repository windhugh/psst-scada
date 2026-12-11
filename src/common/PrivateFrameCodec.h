#pragma once

#include <QByteArray>
#include <QString>

// 私有帧编解码：AA55 | len(u16) | addr(u16) | func(u8) | data | crc16(u16)
// len 为 addr+func+data 的字节数；crc 覆盖 len 起始到 data 结束；多字节字段按配置端序。
namespace PrivateFrame {

enum class DecodeResult { NeedMore, Ok, Bad };

inline quint16 crc16(const QByteArray &data)
{
    quint16 crc = 0xFFFF;
    for (char ch : data) {
        crc ^= quint8(ch);
        for (int i = 0; i < 8; ++i)
            crc = (crc & 0x01) ? quint16((crc >> 1) ^ 0xA001) : quint16(crc >> 1);
    }
    return crc;
}

inline quint16 readU16(const QByteArray &data, int offset, bool littleEndian)
{
    const quint8 a = quint8(data.at(offset));
    const quint8 b = quint8(data.at(offset + 1));
    return littleEndian ? quint16(a | (b << 8)) : quint16((a << 8) | b);
}

inline void appendU16(QByteArray &out, quint16 value, bool littleEndian)
{
    if (littleEndian) {
        out.append(char(value & 0xFF));
        out.append(char((value >> 8) & 0xFF));
    } else {
        out.append(char((value >> 8) & 0xFF));
        out.append(char(value & 0xFF));
    }
}

inline QByteArray encode(quint16 addr, quint8 func, const QByteArray &data,
                         bool crc, bool littleEndian)
{
    QByteArray out;
    out.append(char(0xAA));
    out.append(char(0x55));
    appendU16(out, quint16(3 + data.size()), littleEndian);
    appendU16(out, addr, littleEndian);
    out.append(char(func));
    out.append(data);
    if (crc)
        appendU16(out, crc16(out.mid(2)), littleEndian);
    return out;
}

// 从接收缓冲中解析一帧；Bad 时缓冲已被清理，可继续读取后续数据
inline DecodeResult decode(QByteArray *buffer, bool crc, bool littleEndian,
                           quint16 *addr, quint8 *func, QByteArray *data,
                           QString *error)
{
    if (buffer->size() < 4)
        return DecodeResult::NeedMore;
    if (quint8(buffer->at(0)) != 0xAA || quint8(buffer->at(1)) != 0x55) {
        if (error) *error = QStringLiteral("私有帧头非法");
        buffer->clear();
        return DecodeResult::Bad;
    }
    const int len = readU16(*buffer, 2, littleEndian);
    if (len < 3 || len > 1024) {
        if (error) *error = QStringLiteral("私有帧长度非法");
        buffer->clear();
        return DecodeResult::Bad;
    }
    const int total = 4 + len + (crc ? 2 : 0);
    if (buffer->size() < total)
        return DecodeResult::NeedMore;

    const QByteArray frame = buffer->left(total);
    buffer->remove(0, total);
    if (crc) {
        const quint16 expect = readU16(frame, 4 + len, littleEndian);
        const quint16 actual = crc16(frame.mid(2, 2 + len));
        if (expect != actual) {
            if (error) *error = QStringLiteral("私有帧 CRC 校验失败");
            return DecodeResult::Bad;
        }
    }
    *addr = readU16(frame, 4, littleEndian);
    *func = quint8(frame.at(6));
    *data = frame.mid(7, len - 3);
    return DecodeResult::Ok;
}

} // namespace PrivateFrame
