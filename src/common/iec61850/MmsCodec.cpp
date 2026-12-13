#include "MmsCodec.h"

#include <QtGlobal>
#include <cstring>
#include <algorithm>

namespace Mms {

namespace {

QByteArray berLength(int length)
{
    QByteArray out;
    if (length < 0)
        length = 0;
    if (length < 0x80) {
        out.append(char(quint8(length)));
        return out;
    }
    QByteArray raw;
    int v = length;
    while (v > 0) {
        raw.prepend(char(quint8(v & 0xFF)));
        v >>= 8;
    }
    out.append(char(quint8(0x80 | raw.size())));
    out.append(raw);
    return out;
}

QByteArray intBytes(qint64 value)
{
    QByteArray raw;
    qint64 v = value;
    do {
        raw.prepend(char(quint8(v & 0xFF)));
        v >>= 8;
    } while (v != 0 && v != -1);
    // 最高位与符号位一致时再补一字节，避免被解释成相反符号
    const bool negative = (value < 0);
    const bool signBit = (quint8(raw.at(0)) & 0x80) != 0;
    if (negative != signBit)
        raw.prepend(char(negative ? 0xFF : 0x00));
    return raw;
}

quint64 bytesToUnsigned(const QByteArray &raw)
{
    quint64 v = 0;
    for (char c : raw)
        v = (v << 8) | quint64(quint8(c));
    return v;
}

} // namespace

QByteArray tlv(quint8 tag, const QByteArray &value)
{
    QByteArray out;
    out.append(char(tag));
    out.append(berLength(value.size()));
    out.append(value);
    return out;
}

void appendTlv(QByteArray &out, quint8 tag, const QByteArray &value)
{
    out.append(tlv(tag, value));
}

bool readTlv(const QByteArray &buf, int &pos, quint8 *tag, QByteArray *value, int end)
{
    if (end < 0 || end > buf.size())
        end = buf.size();
    if (pos < 0 || pos + 2 > end)
        return false;
    const quint8 t = quint8(buf.at(pos));
    const int first = quint8(buf.at(pos + 1));
    int header = 2;
    int length = first;
    if (first & 0x80) {
        const int n = first & 0x7F;
        if (n <= 0 || n > 4 || pos + 2 + n > end)
            return false;
        length = 0;
        for (int i = 0; i < n; ++i)
            length = (length << 8) | quint8(buf.at(pos + 2 + i));
        header = 2 + n;
    }
    if (length < 0 || pos + header + length > end)
        return false;
    if (tag)
        *tag = t;
    if (value)
        *value = buf.mid(pos + header, length);
    pos += header + length;
    return true;
}

int readInteger(const QByteArray &value)
{
    if (value.isEmpty())
        return 0;
    qint64 v = (quint8(value.at(0)) & 0x80) ? -1 : 0;
    for (char c : value)
        v = (v << 8) | quint8(c);
    return int(v);
}

QByteArray encodeInteger(qint64 value)
{
    return tlv(0x85, intBytes(value));
}

QByteArray encodeBool(bool value)
{
    QByteArray raw(1, char(value ? 0xFF : 0x00));
    return tlv(0x83, raw);
}

QByteArray encodeFloat(double value)
{
    const float f = static_cast<float>(value);
    QByteArray raw(4, 0);
    std::memcpy(raw.data(), &f, 4);
    std::reverse(raw.begin(), raw.end()); // 小端主机转大端网络序
    return tlv(0x87, raw);
}

QByteArray encodeVisibleString(const QString &text)
{
    return tlv(0x1A, text.toUtf8());
}

QByteArray encodeDomainObjectName(const QString &domain, const QString &item)
{
    QByteArray inner;
    inner.append(encodeVisibleString(domain));
    inner.append(encodeVisibleString(item));
    return tlv(0xA1, inner); // ObjectName domain-specific [1]
}

double decodeDataAsDouble(const QByteArray &data, bool *ok)
{
    if (ok)
        *ok = false;
    int pos = 0;
    quint8 tag = 0;
    QByteArray value;
    if (!readTlv(data, pos, &tag, &value))
        return 0.0;
    switch (tag) {
    case 0x83: // boolean
        if (ok)
            *ok = true;
        return (value.isEmpty() || quint8(value.at(0)) == 0) ? 0.0 : 1.0;
    case 0x85: // integer
        if (ok)
            *ok = true;
        return double(readInteger(value));
    case 0x86: // unsigned
        if (ok)
            *ok = true;
        return double(bytesToUnsigned(value));
    case 0x87: { // floating-point
        if (value.size() == 4) {
            QByteArray raw = value;
            std::reverse(raw.begin(), raw.end());
            quint32 bits = 0;
            std::memcpy(&bits, raw.constData(), 4);
            float f = 0;
            std::memcpy(&f, &bits, 4);
            if (ok)
                *ok = true;
            return double(f);
        }
        if (value.size() == 8) {
            QByteArray raw = value;
            std::reverse(raw.begin(), raw.end());
            quint64 bits = 0;
            std::memcpy(&bits, raw.constData(), 8);
            double d = 0;
            std::memcpy(&d, &bits, 8);
            if (ok)
                *ok = true;
            return d;
        }
        return 0.0;
    }
    case 0x8A: // visible-string
        if (ok)
            *ok = true;
        return value.toDouble();
    default:
        return 0.0;
    }
}

QByteArray tpkt(const QByteArray &payload)
{
    const int total = payload.size() + 4;
    QByteArray out;
    out.append(char(0x03));
    out.append(char(0x00));
    out.append(char((total >> 8) & 0xFF));
    out.append(char(total & 0xFF));
    out.append(payload);
    return out;
}

QByteArray cotpData(const QByteArray &payload)
{
    QByteArray out;
    out.append(char(0x02));
    out.append(char(0xF0));
    out.append(char(0x80));
    out.append(payload);
    return out;
}

QByteArray cotpConnectRequest(quint16 srcRef)
{
    QByteArray out;
    out.append(char(0x11)); // 后续 17 字节
    out.append(char(0xE0)); // CR
    out.append(char(0x00));
    out.append(char(0x00)); // dst-ref
    out.append(char((srcRef >> 8) & 0xFF));
    out.append(char(srcRef & 0xFF)); // src-ref
    out.append(char(0x00));          // class 0
    out.append(char(0xC0));          // TPDU size
    out.append(char(0x01));
    out.append(char(0x0A)); // 1024
    out.append(char(0xC1)); // src TSAP
    out.append(char(0x02));
    out.append(char(0x01));
    out.append(char(0x00));
    out.append(char(0xC2)); // dst TSAP
    out.append(char(0x02));
    out.append(char(0x01));
    out.append(char(0x02));
    return out;
}

QByteArray cotpConnectConfirm(quint16 dstRef, quint16 srcRef)
{
    QByteArray out;
    out.append(char(0x0D)); // 后续 13 字节
    out.append(char(0xD0)); // CC
    out.append(char((dstRef >> 8) & 0xFF));
    out.append(char(dstRef & 0xFF));
    out.append(char((srcRef >> 8) & 0xFF));
    out.append(char(srcRef & 0xFF));
    out.append(char(0x00)); // class 0
    out.append(char(0xC0));
    out.append(char(0x01));
    out.append(char(0x0A));
    return out;
}

TpktResult extractTpkt(QByteArray &buffer, QByteArray *cotp)
{
    if (buffer.size() < 4)
        return TpktResult::NeedMore;
    if (quint8(buffer.at(0)) != 0x03)
        return TpktResult::Bad;
    const int length = (quint8(buffer.at(2)) << 8) | quint8(buffer.at(3));
    if (length < 4)
        return TpktResult::Bad;
    if (buffer.size() < length)
        return TpktResult::NeedMore;
    *cotp = buffer.mid(4, length - 4);
    buffer.remove(0, length);
    return TpktResult::Ok;
}

QByteArray buildConfirmed(int pduTag, int invokeId, quint8 service, const QByteArray &body)
{
    QByteArray inner;
    inner.append(tlv(0x02, intBytes(invokeId)));
    inner.append(tlv(service, body));
    return tlv(quint8(pduTag), inner);
}

QByteArray buildInitiateRequest(int invokeId)
{
    QByteArray init;
    appendTlv(init, 0x80, intBytes(65000)); // localDetailCalling
    appendTlv(init, 0x81, intBytes(5));     // maxServOutstandingCalling
    appendTlv(init, 0x82, intBytes(5));     // maxServOutstandingCalled
    appendTlv(init, 0x83, intBytes(5));     // dataStructureNestingLevel
    QByteArray mmsInit;
    appendTlv(mmsInit, 0x80, intBytes(1));  // version
    appendTlv(mmsInit, 0x81, QByteArray::fromHex("0300"));
    appendTlv(mmsInit, 0x82, QByteArray(1, 0x00) + QByteArray(11, 0x00)); // servicesSupported
    appendTlv(init, 0xA4, mmsInit);
    return buildConfirmed(0xA0, invokeId, 0xA8, init);
}

QByteArray buildInitiateResponse(int invokeId)
{
    QByteArray init;
    appendTlv(init, 0x80, intBytes(65000));
    appendTlv(init, 0x81, intBytes(5));
    appendTlv(init, 0x82, intBytes(5));
    appendTlv(init, 0x83, intBytes(5));
    QByteArray mmsInit;
    appendTlv(mmsInit, 0x80, intBytes(1));
    appendTlv(mmsInit, 0x81, QByteArray::fromHex("0300"));
    appendTlv(mmsInit, 0x82, QByteArray(1, 0x00) + QByteArray(11, 0x00));
    appendTlv(init, 0xA4, mmsInit);
    return buildConfirmed(0xA1, invokeId, 0xA9, init);
}

QByteArray buildReadRequest(int invokeId, const QList<QPair<QString, QString>> &vars)
{
    QByteArray list;
    for (const auto &var : vars) {
        QByteArray seq;
        appendTlv(seq, 0xA0, encodeDomainObjectName(var.first, var.second));
        appendTlv(list, 0x30, seq);
    }
    QByteArray body;
    appendTlv(body, 0xA0, list); // listOfVariable [0]
    return buildConfirmed(0xA0, invokeId, 0xA4, body);
}

QByteArray buildWriteRequest(int invokeId, const QList<QPair<QString, QString>> &vars,
                             const QList<QByteArray> &values)
{
    QByteArray list;
    for (const auto &var : vars) {
        QByteArray seq;
        appendTlv(seq, 0xA0, encodeDomainObjectName(var.first, var.second));
        appendTlv(list, 0x30, seq);
    }
    QByteArray body;
    appendTlv(body, 0xA0, list); // variableAccessSpecification
    QByteArray dataList;
    for (const QByteArray &value : values)
        dataList.append(value); // Data 自身已带标签
    appendTlv(body, 0xA0, dataList); // listOfData [0]
    return buildConfirmed(0xA0, invokeId, 0xA5, body);
}

QByteArray buildReadResponse(int invokeId, const QList<AccessResult> &results)
{
    QByteArray list;
    for (const AccessResult &r : results) {
        if (r.success)
            appendTlv(list, 0xA1, r.data); // success [1] Data
        else
            appendTlv(list, 0x80, intBytes(r.errorCode)); // failure [0] DataAccessError
    }
    QByteArray body;
    appendTlv(body, 0xA1, list); // listOfAccessResult [1]
    return buildConfirmed(0xA1, invokeId, 0xA4, body);
}

QByteArray buildWriteResponse(int invokeId, const QList<bool> &results)
{
    QByteArray list;
    for (bool ok : results) {
        QByteArray one;
        appendTlv(one, 0x80, QByteArray(1, char(ok ? 0xFF : 0x00))); // success [0]
        appendTlv(list, 0x30, one);
    }
    QByteArray body;
    appendTlv(body, 0xA0, list); // listOfWriteAccessResult [0]
    return buildConfirmed(0xA1, invokeId, 0xA5, body);
}

QByteArray buildGetNameListResponse(int invokeId, const QStringList &ids)
{
    QByteArray list;
    for (const QString &id : ids)
        list.append(encodeVisibleString(id));
    QByteArray body;
    appendTlv(body, 0xA0, list);       // listOfIdentifier [0]
    appendTlv(body, 0x81, QByteArray(1, 0x00)); // moreFollows = false
    return buildConfirmed(0xA1, invokeId, 0xA1, body);
}

QByteArray buildConcludeResponse(int invokeId)
{
    return buildConfirmed(0xA1, invokeId, 0xA0, QByteArray());
}

bool parseConfirmed(const QByteArray &pdu, ConfirmedPdu *out)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray body;
    if (!readTlv(pdu, pos, &tag, &body))
        return false;
    if (tag != 0xA0 && tag != 0xA1)
        return false;
    int p = 0;
    quint8 invokeTag = 0;
    QByteArray invokeValue;
    if (!readTlv(body, p, &invokeTag, &invokeValue) || invokeTag != 0x02)
        return false;
    quint8 service = 0;
    QByteArray serviceBody;
    if (!readTlv(body, p, &service, &serviceBody))
        return false;
    out->invokeId = readInteger(invokeValue);
    out->service = service;
    out->serviceBody = serviceBody;
    out->valid = true;
    return true;
}

bool parseVariableList(const QByteArray &body, QList<QPair<QString, QString>> *vars)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray list;
    if (!readTlv(body, pos, &tag, &list) || tag != 0xA0)
        return false;
    int p = 0;
    while (p < list.size()) {
        quint8 seqTag = 0;
        QByteArray seq;
        if (!readTlv(list, p, &seqTag, &seq))
            return false;
        if (seqTag != 0x30)
            return false;
        int sp = 0;
        quint8 nameTag = 0;
        QByteArray nameValue;
        if (!readTlv(seq, sp, &nameTag, &nameValue) || nameTag != 0xA0)
            return false;
        int np = 0;
        quint8 objTag = 0;
        QByteArray objValue;
        if (!readTlv(nameValue, np, &objTag, &objValue) || objTag != 0xA1)
            return false;
        int op = 0;
        quint8 t1 = 0, t2 = 0;
        QByteArray domain, item;
        if (!readTlv(objValue, op, &t1, &domain) || t1 != 0x1A)
            return false;
        if (!readTlv(objValue, op, &t2, &item) || t2 != 0x1A)
            return false;
        vars->append(qMakePair(QString::fromUtf8(domain), QString::fromUtf8(item)));
    }
    return true;
}

bool parseWriteDataList(const QByteArray &body, QList<QByteArray> *values)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray vars;
    if (!readTlv(body, pos, &tag, &vars) || tag != 0xA0)
        return false;
    quint8 dataTag = 0;
    QByteArray dataList;
    if (!readTlv(body, pos, &dataTag, &dataList) || dataTag != 0xA0)
        return false;
    int p = 0;
    while (p < dataList.size()) {
        const int start = p;
        quint8 dt = 0;
        QByteArray dv;
        if (!readTlv(dataList, p, &dt, &dv))
            return false;
        values->append(dataList.mid(start, p - start));
    }
    return true;
}

bool parseReadResponse(const QByteArray &body, QList<AccessResult> *results)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray value;
    if (!readTlv(body, pos, &tag, &value))
        return false;
    if (tag == 0xA0) { // 可选的 variableAccessSpecification
        if (!readTlv(body, pos, &tag, &value))
            return false;
    }
    if (tag != 0xA1)
        return false;
    int p = 0;
    while (p < value.size()) {
        quint8 arTag = 0;
        QByteArray arValue;
        if (!readTlv(value, p, &arTag, &arValue))
            return false;
        AccessResult r;
        if (arTag == 0xA1) {
            r.success = true;
            r.data = arValue;
        } else if (arTag == 0x80) {
            r.success = false;
            r.errorCode = readInteger(arValue);
        } else {
            return false;
        }
        results->append(r);
    }
    return true;
}

bool parseWriteResponse(const QByteArray &body, QList<bool> *results)
{
    int pos = 0;
    quint8 tag = 0;
    QByteArray list;
    if (!readTlv(body, pos, &tag, &list) || tag != 0xA0)
        return false;
    int p = 0;
    while (p < list.size()) {
        quint8 seqTag = 0;
        QByteArray seq;
        if (!readTlv(list, p, &seqTag, &seq))
            return false;
        int sp = 0;
        quint8 okTag = 0;
        QByteArray okValue;
        if (!readTlv(seq, sp, &okTag, &okValue) || okTag != 0x80)
            return false;
        results->append(!okValue.isEmpty() && quint8(okValue.at(0)) != 0);
    }
    return true;
}

} // namespace Mms
