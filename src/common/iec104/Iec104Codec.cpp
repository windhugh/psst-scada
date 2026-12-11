#include "Iec104Codec.h"

#include <QtEndian>
#include <cstring>

namespace Iec104 {

namespace {

constexpr quint8 kStartByte = 0x68;

void appendIoa(QByteArray &out, int ioa)
{
    out.append(char(ioa & 0xFF));
    out.append(char((ioa >> 8) & 0xFF));
    out.append(char((ioa >> 16) & 0xFF));
}

int readIoa(const QByteArray &data, int offset, bool *ok)
{
    if (offset + 3 > data.size()) {
        if (ok) *ok = false;
        return 0;
    }
    if (ok) *ok = true;
    return quint8(data.at(offset)) | (quint8(data.at(offset + 1)) << 8)
           | (quint8(data.at(offset + 2)) << 16);
}

void appendFloatBe(QByteArray &out, double value)
{
    const float f = static_cast<float>(value);
    quint32 bits = 0;
    std::memcpy(&bits, &f, sizeof(bits));
    out.append(char((bits >> 24) & 0xFF));
    out.append(char((bits >> 16) & 0xFF));
    out.append(char((bits >> 8) & 0xFF));
    out.append(char(bits & 0xFF));
}

float readFloatBe(const QByteArray &data, int offset)
{
    const quint32 bits = (quint32(quint8(data.at(offset))) << 24)
                         | (quint32(quint8(data.at(offset + 1))) << 16)
                         | (quint32(quint8(data.at(offset + 2))) << 8)
                         | quint32(quint8(data.at(offset + 3)));
    float f = 0;
    std::memcpy(&f, &bits, sizeof(f));
    return f;
}

bool isMonitoringType(int typeId)
{
    return typeId == M_SP_NA_1 || typeId == M_DP_NA_1 || typeId == M_ME_NC_1
           || typeId == M_SP_TB_1 || typeId == M_DP_TB_1;
}

} // namespace

QString typeName(int typeId)
{
    switch (typeId) {
    case M_SP_NA_1: return QStringLiteral("M_SP_NA_1");
    case M_DP_NA_1: return QStringLiteral("M_DP_NA_1");
    case M_ME_NC_1: return QStringLiteral("M_ME_NC_1");
    case M_SP_TB_1: return QStringLiteral("M_SP_TB_1");
    case M_DP_TB_1: return QStringLiteral("M_DP_TB_1");
    case 46: return QStringLiteral("C_DC_NA_1");
    case C_SC_NA_1: return QStringLiteral("C_SC_NA_1");
    case C_SE_NC_1: return QStringLiteral("C_SE_NC_1");
    case C_IC_NA_1: return QStringLiteral("C_IC_NA_1");
    case C_CS_NA_1: return QStringLiteral("C_CS_NA_1");
    default: return QStringLiteral("TYPE_%1").arg(typeId);
    }
}

quint8 qualityByte(const QString &quality)
{
    const QString q = quality.trimmed().toLower();
    if (q == QLatin1String("invalid") || q == QLatin1String("false")
        || q == QLatin1String("timeout") || q == QLatin1String("error"))
        return 0x80; // IV
    if (q == QLatin1String("not_init") || q == QLatin1String("old"))
        return 0x40; // NT
    if (q == QLatin1String("substituted"))
        return 0x20; // SB
    if (q == QLatin1String("blocked"))
        return 0x10; // BL
    return 0x00;
}

QString qualityName(quint8 qds)
{
    if (qds & 0x80)
        return QStringLiteral("invalid");
    if (qds & 0x40)
        return QStringLiteral("not_init");
    if (qds & 0x20)
        return QStringLiteral("substituted");
    if (qds & 0x10)
        return QStringLiteral("blocked");
    if (qds & 0x01)
        return QStringLiteral("overlimit");
    return QStringLiteral("valid");
}

QByteArray Codec::buildU(quint8 uType)
{
    QByteArray a;
    a.append(char(kStartByte));
    a.append(char(4));
    a.append(char(uType));
    a.append(char(0));
    a.append(char(0));
    a.append(char(0));
    return a;
}

QByteArray Codec::buildS(quint16 recvSeq)
{
    const quint16 nr = quint16((recvSeq << 1) & 0xFFFE);
    QByteArray a;
    a.append(char(kStartByte));
    a.append(char(4));
    a.append(char(0x01));
    a.append(char(0));
    a.append(char(nr & 0xFF));
    a.append(char((nr >> 8) & 0xFF));
    return a;
}

QByteArray Codec::buildI(quint16 sendSeq, quint16 recvSeq, const QByteArray &asdu)
{
    const quint16 ns = quint16((sendSeq << 1) & 0xFFFE);
    const quint16 nr = quint16((recvSeq << 1) & 0xFFFE);
    QByteArray a;
    a.append(char(kStartByte));
    a.append(char(4 + asdu.size()));
    a.append(char(ns & 0xFF));
    a.append(char((ns >> 8) & 0xFF));
    a.append(char(nr & 0xFF));
    a.append(char((nr >> 8) & 0xFF));
    a.append(asdu);
    return a;
}

bool Codec::parseApdu(const QByteArray &frame, Apdu *out, QString *error)
{
    if (!out)
        return false;
    if (frame.size() < 6 || quint8(frame.at(0)) != kStartByte) {
        if (error) *error = QStringLiteral("APDU 起始字节非法");
        return false;
    }
    const int len = quint8(frame.at(1));
    if (frame.size() < 2 + len || len < 4) {
        if (error) *error = QStringLiteral("APDU 长度非法");
        return false;
    }
    const quint8 c0 = quint8(frame.at(2));
    const quint8 c1 = quint8(frame.at(3));
    if ((c0 & 0x01) == 0) {
        out->type = FrameType::I;
        out->sendSeq = quint16((c0 | (c1 << 8)) >> 1) & 0x7FFF;
        out->recvSeq = quint16((quint8(frame.at(4)) | (quint8(frame.at(5)) << 8))) >> 1 & 0x7FFF;
        out->asdu = frame.mid(6, len - 4);
    } else if ((c0 & 0x03) == 1) {
        out->type = FrameType::S;
        out->recvSeq = quint16((quint8(frame.at(4)) | (quint8(frame.at(5)) << 8))) >> 1 & 0x7FFF;
        out->asdu.clear();
    } else {
        out->type = FrameType::U;
        out->uType = c0;
        out->asdu.clear();
    }
    return true;
}

bool Codec::parseAsdu(const QByteArray &asdu, Asdu *out, QString *error)
{
    if (!out || asdu.size() < 6) {
        if (error) *error = QStringLiteral("ASDU 长度不足");
        return false;
    }
    out->typeId = quint8(asdu.at(0));
    const quint8 vsq = quint8(asdu.at(1));
    const quint8 causeByte = quint8(asdu.at(2));
    out->cause = causeByte & 0x3F;
    out->negative = (causeByte & 0x40) != 0;
    out->test = (causeByte & 0x80) != 0;
    out->sq = (vsq & 0x80) != 0;
    out->commonAddress = quint8(asdu.at(4)) | (quint8(asdu.at(5)) << 8);
    out->objects.clear();

    const int count = vsq & 0x7F;
    int offset = 6;
    int nextIoa = 0;
    for (int i = 0; i < count; ++i) {
        int ioa = 0;
        if (out->sq && i > 0) {
            ioa = nextIoa;
        } else {
            bool ok = false;
            ioa = readIoa(asdu, offset, &ok);
            if (!ok) {
                if (error) *error = QStringLiteral("ASDU 信息体地址越界");
                return false;
            }
            offset += 3;
        }
        nextIoa = ioa + 1;

        InfoObject obj;
        obj.ioa = ioa;
        switch (out->typeId) {
        case C_IC_NA_1:
            if (offset + 1 > asdu.size()) return false;
            obj.value = quint8(asdu.at(offset));
            offset += 1;
            break;
        case C_CS_NA_1: {
            bool ok = false;
            obj.time = parseCp56(asdu, offset, &ok);
            if (!ok) return false;
            obj.hasTime = true;
            offset += 7;
            break;
        }
        case C_SC_NA_1:
        case 46: {
            if (offset + 1 > asdu.size()) return false;
            const quint8 sco = quint8(asdu.at(offset));
            obj.select = (sco & 0x80) != 0;
            obj.value = (out->typeId == 46) ? (sco & 0x03) : (sco & 0x01);
            offset += 1;
            break;
        }
        case C_SE_NC_1: {
            if (offset + 5 > asdu.size()) return false;
            obj.value = readFloatBe(asdu, offset);
            obj.select = (quint8(asdu.at(offset + 4)) & 0x80) != 0;
            offset += 5;
            break;
        }
        case M_SP_NA_1:
        case M_SP_TB_1: {
            if (offset + 1 > asdu.size()) return false;
            const quint8 siq = quint8(asdu.at(offset));
            obj.value = siq & 0x01;
            obj.quality = qualityName(siq & 0xF0);
            offset += 1;
            if (out->typeId == M_SP_TB_1) {
                bool ok = false;
                obj.time = parseCp56(asdu, offset, &ok);
                obj.hasTime = ok;
                if (ok) offset += 7;
            }
            break;
        }
        case M_DP_NA_1:
        case M_DP_TB_1: {
            if (offset + 1 > asdu.size()) return false;
            const quint8 diq = quint8(asdu.at(offset));
            obj.value = diq & 0x03;
            obj.quality = qualityName(diq & 0xF0);
            offset += 1;
            if (out->typeId == M_DP_TB_1) {
                bool ok = false;
                obj.time = parseCp56(asdu, offset, &ok);
                obj.hasTime = ok;
                if (ok) offset += 7;
            }
            break;
        }
        case M_ME_NC_1: {
            if (offset + 5 > asdu.size()) return false;
            obj.value = readFloatBe(asdu, offset);
            obj.quality = qualityName(quint8(asdu.at(offset + 4)));
            offset += 5;
            break;
        }
        default:
            if (error) *error = QStringLiteral("暂不支持的 ASDU 类型 %1").arg(out->typeId);
            return false;
        }
        out->objects.append(obj);
    }
    return true;
}

QByteArray Codec::buildAsduHeader(int typeId, int cause, bool negative, bool test,
                                  bool sq, int count, int commonAddress)
{
    QByteArray a;
    a.append(char(typeId & 0xFF));
    a.append(char((sq ? 0x80 : 0x00) | (count & 0x7F)));
    quint8 c = quint8(cause & 0x3F);
    if (negative) c |= 0x40;
    if (test) c |= 0x80;
    a.append(char(c));
    a.append(char(0)); // 源发地址
    a.append(char(commonAddress & 0xFF));
    a.append(char((commonAddress >> 8) & 0xFF));
    return a;
}

void Codec::appendCp56(QByteArray &out, const QDateTime &time)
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

QDateTime Codec::parseCp56(const QByteArray &data, int offset, bool *ok)
{
    if (offset + 7 > data.size()) {
        if (ok) *ok = false;
        return QDateTime();
    }
    if (ok) *ok = true;
    const int ms = quint8(data.at(offset)) | (quint8(data.at(offset + 1)) << 8);
    const int minute = quint8(data.at(offset + 2)) & 0x3F;
    const int hour = quint8(data.at(offset + 3)) & 0x1F;
    const int day = quint8(data.at(offset + 4)) & 0x1F;
    const int month = quint8(data.at(offset + 5)) & 0x0F;
    const int year = 2000 + (quint8(data.at(offset + 6)) & 0x7F);
    QDateTime dt(QDate(year, qMax(1, month), qMax(1, day)),
                 QTime(hour, minute, 0, 0));
    return dt.addMSecs(ms);
}

QByteArray Codec::buildMonitoring(int typeId, const QList<InfoObject> &objects,
                                  int cause, int commonAddress)
{
    if (!isMonitoringType(typeId) || objects.isEmpty())
        return QByteArray();

    QByteArray asdu = buildAsduHeader(typeId, cause, false, false, false,
                                      objects.size(), commonAddress);
    for (const InfoObject &obj : objects) {
        appendIoa(asdu, obj.ioa);
        const quint8 qds = qualityByte(obj.quality);
        switch (typeId) {
        case M_SP_NA_1:
            asdu.append(char((obj.value > 0 ? 0x01 : 0x00) | qds));
            break;
        case M_DP_NA_1:
            asdu.append(char((static_cast<int>(obj.value) & 0x03) | qds));
            break;
        case M_ME_NC_1:
            appendFloatBe(asdu, obj.value);
            asdu.append(char(qds));
            break;
        case M_SP_TB_1:
            asdu.append(char((obj.value > 0 ? 0x01 : 0x00) | qds));
            appendCp56(asdu, obj.time);
            break;
        case M_DP_TB_1:
            asdu.append(char((static_cast<int>(obj.value) & 0x03) | qds));
            appendCp56(asdu, obj.time);
            break;
        default:
            break;
        }
    }
    return asdu;
}

QByteArray Codec::buildGeneralInterrogation(int commonAddress)
{
    QByteArray asdu = buildAsduHeader(C_IC_NA_1, CauseActivation, false, false, false,
                                      1, commonAddress);
    appendIoa(asdu, 0);
    asdu.append(char(20)); // QOI: 站总召
    return asdu;
}

QByteArray Codec::buildGeneralInterrogationCon(int commonAddress, int cause)
{
    QByteArray asdu = buildAsduHeader(C_IC_NA_1, cause, false, false, false, 1, commonAddress);
    appendIoa(asdu, 0);
    asdu.append(char(20)); // QOI: 站总召
    return asdu;
}

QByteArray Codec::buildClockSyncCon(int commonAddress, const QDateTime &time)
{
    QByteArray asdu = buildAsduHeader(C_CS_NA_1, CauseActivationCon, false, false, false, 1, commonAddress);
    appendIoa(asdu, 0);
    appendCp56(asdu, time);
    return asdu;
}

QByteArray Codec::buildCommand(int typeId, int ioa, double value, bool select, int commonAddress)
{
    if (!(typeId == C_SC_NA_1 || typeId == C_SE_NC_1 || typeId == 46))
        return QByteArray();
    QByteArray asdu = buildAsduHeader(typeId, CauseActivation, false, false, false, 1, commonAddress);
    appendIoa(asdu, ioa);
    if (typeId == C_SE_NC_1) {
        appendFloatBe(asdu, value);
        asdu.append(char(select ? 0x80 : 0x00));
    } else if (typeId == 46) {
        asdu.append(char((select ? 0x80 : 0x00) | (static_cast<int>(value) & 0x03)));
    } else {
        asdu.append(char((select ? 0x80 : 0x00) | (value > 0 ? 0x01 : 0x00)));
    }
    return asdu;
}

QByteArray Codec::buildCommandCon(int typeId, int ioa, int cause, int commonAddress,
                                  bool negative, bool select, double value)
{
    QByteArray asdu = buildAsduHeader(typeId, cause, negative, false, false, 1, commonAddress);
    appendIoa(asdu, ioa);
    if (typeId == C_SE_NC_1) {
        appendFloatBe(asdu, value);
        asdu.append(char(select ? 0x80 : 0x00));
    } else if (typeId == 46) {
        asdu.append(char((select ? 0x80 : 0x00) | (static_cast<int>(value) & 0x03)));
    } else {
        asdu.append(char((select ? 0x80 : 0x00) | (value > 0 ? 0x01 : 0x00)));
    }
    return asdu;
}

QString Codec::describe(const Asdu &asdu)
{
    QString text = QStringLiteral("%1(%2) cause=%3%4 ca=%5 count=%6")
                       .arg(typeName(asdu.typeId))
                       .arg(asdu.typeId)
                       .arg(asdu.cause)
                       .arg(asdu.negative ? QStringLiteral(" 否定") : QString())
                       .arg(asdu.commonAddress)
                       .arg(asdu.objects.size());
    for (const InfoObject &obj : asdu.objects) {
        text += QStringLiteral(" | IOA=%1 值=%2 品质=%3")
                    .arg(obj.ioa)
                    .arg(obj.value)
                    .arg(obj.quality);
        if (obj.hasTime)
            text += QStringLiteral(" 时标=%1").arg(obj.time.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")));
        if (obj.select)
            text += QStringLiteral(" 选择");
    }
    return text;
}

} // namespace Iec104
