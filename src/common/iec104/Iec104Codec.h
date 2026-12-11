#pragma once

#include <QByteArray>
#include <QDateTime>
#include <QList>
#include <QString>

// IEC 60870-5-104 报文编解码（APCI + ASDU），前置机与主站共用
namespace Iec104 {

// 类型标识
enum TypeId {
    M_SP_NA_1 = 1,      // 单点遥信
    M_DP_NA_1 = 3,      // 双点遥信
    M_ME_NC_1 = 13,     // 短浮点遥测
    M_SP_TB_1 = 30,     // 带时标单点遥信
    M_DP_TB_1 = 31,     // 带时标双点遥信
    C_SC_NA_1 = 45,     // 单点遥控
    C_SE_NC_1 = 50,     // 短浮点遥调
    C_IC_NA_1 = 100,    // 总召唤
    C_CS_NA_1 = 103     // 时钟同步
};

// 传送原因
enum Cause {
    CausePeriodic = 1,
    CauseBackground = 2,
    CauseSpontaneous = 3,
    CauseInitialized = 4,
    CauseRequest = 5,
    CauseActivation = 6,
    CauseActivationCon = 7,
    CauseActivationTerm = 10,
    CauseInterrogated = 20,
    CauseUnknownType = 44,
    CauseUnknownCause = 45,
    CauseUnknownCommonAddress = 46,
    CauseUnknownIoa = 47
};

enum class FrameType { I, S, U };

struct Apdu
{
    FrameType type = FrameType::I;
    quint16 sendSeq = 0;
    quint16 recvSeq = 0;
    quint8 uType = 0;
    QByteArray asdu;
};

struct InfoObject
{
    int ioa = 0;
    double value = 0;
    bool select = false;        // 遥控/遥调选择位
    QString quality = QStringLiteral("valid");
    bool hasTime = false;
    QDateTime time;
};

struct Asdu
{
    int typeId = 0;
    int cause = 0;
    bool negative = false;
    bool test = false;
    bool sq = false;
    int commonAddress = 0;
    QList<InfoObject> objects;
};

QString typeName(int typeId);
quint8 qualityByte(const QString &quality);
QString qualityName(quint8 qds);

class Codec
{
public:
    // APCI 组帧
    static QByteArray buildU(quint8 uType);
    static QByteArray buildS(quint16 recvSeq);
    static QByteArray buildI(quint16 sendSeq, quint16 recvSeq, const QByteArray &asdu);

    // 解析完整 APDU（含 0x68 与长度域）
    static bool parseApdu(const QByteArray &frame, Apdu *out, QString *error = nullptr);

    // 解析 ASDU 应用数据单元
    static bool parseAsdu(const QByteArray &asdu, Asdu *out, QString *error = nullptr);

    // ASDU 组帧
    static QByteArray buildMonitoring(int typeId, const QList<InfoObject> &objects,
                                      int cause, int commonAddress);
    static QByteArray buildGeneralInterrogation(int commonAddress);
    static QByteArray buildGeneralInterrogationCon(int commonAddress, int cause);
    static QByteArray buildClockSyncCon(int commonAddress, const QDateTime &time);
    static QByteArray buildCommand(int typeId, int ioa, double value, bool select, int commonAddress);
    static QByteArray buildCommandCon(int typeId, int ioa, int cause, int commonAddress,
                                      bool negative = false, bool select = false, double value = 0);

    // CP56Time2a
    static void appendCp56(QByteArray &out, const QDateTime &time);
    static QDateTime parseCp56(const QByteArray &data, int offset, bool *ok = nullptr);

    // 可读描述，用于报文监视与临时解码工具
    static QString describe(const Asdu &asdu);

private:
    static QByteArray buildAsduHeader(int typeId, int cause, bool negative, bool test,
                                      bool sq, int count, int commonAddress);
};

} // namespace Iec104
