#pragma once

#include <QByteArray>
#include <QList>
#include <QPair>
#include <QString>
#include <QStringList>

// IEC 61850 MMS（ISO 9506）最小 BER 编解码
// 仅覆盖模拟器/前置机联调所需的服务：Initiate / Read / Write / GetNameList / Conclude
namespace Mms {

struct ConfirmedPdu
{
    int invokeId = 0;
    quint8 service = 0;      // 0xA8 初始化、0xA4 读、0xA5 写、0xA1 名称列表、0xA0 释放
    QByteArray serviceBody;
    bool valid = false;
};

struct AccessResult
{
    bool success = false;
    int errorCode = 0;       // success=false 时有效（MMS DataAccessError）
    QByteArray data;         // success=true 时为编码后的 Data TLV
};

// BER 基础
QByteArray tlv(quint8 tag, const QByteArray &value);
void appendTlv(QByteArray &out, quint8 tag, const QByteArray &value);
bool readTlv(const QByteArray &buf, int &pos, quint8 *tag, QByteArray *value, int end = -1);
int readInteger(const QByteArray &value);

// Data 编码（对应 61850 常用类型）
QByteArray encodeInteger(qint64 value);
QByteArray encodeBool(bool value);
QByteArray encodeFloat(double value);
QByteArray encodeVisibleString(const QString &text);
QByteArray encodeDomainObjectName(const QString &domain, const QString &item);
double decodeDataAsDouble(const QByteArray &data, bool *ok = nullptr);

// TPKT / COTP（ISO-on-TCP）
QByteArray tpkt(const QByteArray &payload);
QByteArray cotpData(const QByteArray &payload);
QByteArray cotpConnectRequest(quint16 srcRef = 1);
QByteArray cotpConnectConfirm(quint16 dstRef, quint16 srcRef = 1);
enum class TpktResult { NeedMore, Ok, Bad };
TpktResult extractTpkt(QByteArray &buffer, QByteArray *cotp);

// MMS PDU 构造
QByteArray buildConfirmed(int pduTag, int invokeId, quint8 service, const QByteArray &body);
QByteArray buildInitiateRequest(int invokeId);
QByteArray buildInitiateResponse(int invokeId);
QByteArray buildReadRequest(int invokeId, const QList<QPair<QString, QString>> &vars);
QByteArray buildWriteRequest(int invokeId, const QList<QPair<QString, QString>> &vars,
                             const QList<QByteArray> &values);
QByteArray buildReadResponse(int invokeId, const QList<AccessResult> &results);
QByteArray buildWriteResponse(int invokeId, const QList<bool> &results);
QByteArray buildGetNameListResponse(int invokeId, const QStringList &ids);
QByteArray buildConcludeResponse(int invokeId);

// MMS PDU 解析
bool parseConfirmed(const QByteArray &pdu, ConfirmedPdu *out);
bool parseVariableList(const QByteArray &body, QList<QPair<QString, QString>> *vars);
bool parseWriteDataList(const QByteArray &body, QList<QByteArray> *values);
bool parseReadResponse(const QByteArray &body, QList<AccessResult> *results);
bool parseWriteResponse(const QByteArray &body, QList<bool> *results);

} // namespace Mms
