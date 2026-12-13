#include "common/Config.h"
#include "common/Logger.h"
#include "sim/SimulationService.h"
#include "simulator/MmsMockServer.h"
#include "simulator/Iec61850Server.h"
#include "simulator/PrivateFrameServer.h"

#include <QCoreApplication>
#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QHostAddress>
#include <QTcpServer>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <cstdio>

namespace {

QString resolvePath(const QString &relative)
{
    if (QFileInfo(relative).isAbsolute())
        return relative;
    const QStringList bases{QDir::currentPath(), QCoreApplication::applicationDirPath()};
    for (const QString &base : bases) {
        const QString candidate = QDir(base).filePath(relative);
        if (QFile::exists(candidate))
            return candidate;
    }
    return QDir(QCoreApplication::applicationDirPath()).filePath(relative);
}

QHttpServerResponse jsonResponse(const QJsonObject &body)
{
    return QHttpServerResponse(QByteArrayLiteral("application/json; charset=utf-8"),
                               QJsonDocument(body).toJson(QJsonDocument::Compact));
}

QHttpServerResponse okResponse(const QJsonObject &data)
{
    return jsonResponse(QJsonObject{{QStringLiteral("code"), 0},
                                    {QStringLiteral("message"), QStringLiteral("ok")},
                                    {QStringLiteral("data"), data}});
}

QHttpServerResponse errorResponse(const QString &message)
{
    return jsonResponse(QJsonObject{{QStringLiteral("code"), 1},
                                    {QStringLiteral("message"), message}});
}

QJsonObject parseBody(const QHttpServerRequest &request)
{
    const QJsonDocument doc = QJsonDocument::fromJson(request.body());
    return doc.isObject() ? doc.object() : QJsonObject{};
}

QJsonObject readConfig(const QString &configPath)
{
    QFile file(configPath);
    if (!file.open(QIODevice::ReadOnly))
        return QJsonObject{};
    return QJsonDocument::fromJson(file.readAll()).object();
}

quint16 portOf(const QJsonObject &root, const QString &section, quint16 fallback)
{
    return quint16(root.value(section).toObject()
                       .value(QStringLiteral("port")).toInt(fallback));
}

QString hostOf(const QJsonObject &root, const QString &section, const QString &fallback)
{
    return root.value(section).toObject()
        .value(QStringLiteral("host")).toString(fallback);
}

} // namespace

// 装置模拟器进程：Modbus TCP / MMS Mock / IEC 61850 / 私有帧四个装置侧服务 + HTTP 控制接口
int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("psst-sim"));
    QCoreApplication::setApplicationVersion(QStringLiteral("2.0.0-m7"));

    QString error;
    const QString configPath = resolvePath(QStringLiteral("config/sim/app.json"));
    if (!AppConfig::instance().load(configPath, &error)) {
        std::fprintf(stderr, "配置加载失败: %s\n", qPrintable(error));
        return 1;
    }
    AppConfig &cfg = AppConfig::instance();
    Logger::instance().open(resolvePath(cfg.logDir()));
    PSST_LOG_INFO(QStringLiteral("psst-sim %1 启动（独立装置模拟器）")
                      .arg(QCoreApplication::applicationVersion()));
    PSST_LOG_INFO(QStringLiteral("配置文件: %1").arg(configPath));

    const QJsonObject configRoot = readConfig(configPath);
    const quint16 modbusPort = portOf(configRoot, QStringLiteral("modbus"), 15020);
    const quint16 mmsPort = portOf(configRoot, QStringLiteral("mms"), 11102);
    const quint16 pfPort = portOf(configRoot, QStringLiteral("privateFrame"), 11103);
    const QJsonObject pfOptions = configRoot.value(QStringLiteral("privateFrame")).toObject();
    const bool pfCrc = pfOptions.value(QStringLiteral("crc")).toBool(true);
    const bool pfLittle = pfOptions.value(QStringLiteral("byteOrder")).toString(
                              QStringLiteral("little")).compare(QLatin1String("big"),
                                                                Qt::CaseInsensitive) != 0;
    const QJsonObject iecOptions = configRoot.value(QStringLiteral("iec61850")).toObject();
    const quint16 iecPort = quint16(iecOptions.value(QStringLiteral("port")).toInt(102));

    SimulationService sim(nullptr);
    MmsMockServer mms(&sim);
    PrivateFrameServer pf(&sim);
    Iec61850Server iec(&sim);

    const auto statusData = [&sim, &mms, &pf, &iec]() {
        QJsonObject data = sim.status();
        data.insert(QStringLiteral("mmsRunning"), mms.isRunning());
        data.insert(QStringLiteral("mmsPort"), int(mms.port()));
        data.insert(QStringLiteral("privateFrameRunning"), pf.isRunning());
        data.insert(QStringLiteral("privateFramePort"), int(pf.port()));
        data.insert(QStringLiteral("privateFrameCrc"), pf.crcEnabled());
        data.insert(QStringLiteral("privateFrameLittleEndian"), pf.littleEndian());
        data.insert(QStringLiteral("iec61850Running"), iec.isRunning());
        data.insert(QStringLiteral("iec61850Port"), int(iec.port()));
        data.insert(QStringLiteral("iec61850Domain"), iec.domain());
        data.insert(QStringLiteral("iec61850Objects"), iec.pointCount());
        return data;
    };

    QHttpServer server;
    server.route(QStringLiteral("/"), QHttpServerRequest::Method::Get,
                 [modbusPort, mmsPort, pfPort, iecPort](const QHttpServerRequest &) {
        return okResponse(QJsonObject{
            {QStringLiteral("service"), QStringLiteral("psst-sim")},
            {QStringLiteral("modbusPort"), int(modbusPort)},
            {QStringLiteral("mmsPort"), int(mmsPort)},
            {QStringLiteral("iec61850Port"), int(iecPort)},
            {QStringLiteral("privateFramePort"), int(pfPort)}
        });
    });

    server.route(QStringLiteral("/api/sim/status"), QHttpServerRequest::Method::Get,
                 [statusData](const QHttpServerRequest &) { return okResponse(statusData()); });

    server.route(QStringLiteral("/api/sim/modbus/start"), QHttpServerRequest::Method::Post,
                 [&sim, &statusData, modbusPort](const QHttpServerRequest &) {
        sim.start(modbusPort);
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/modbus/stop"), QHttpServerRequest::Method::Post,
                 [&sim, &statusData](const QHttpServerRequest &) {
        sim.stop();
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/mms/start"), QHttpServerRequest::Method::Post,
                 [&mms, &statusData, &configRoot, mmsPort](const QHttpServerRequest &) {
        mms.start(hostOf(configRoot, QStringLiteral("mms"), QStringLiteral("127.0.0.1")), mmsPort);
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/mms/stop"), QHttpServerRequest::Method::Post,
                 [&mms, &statusData](const QHttpServerRequest &) {
        mms.stop();
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/iec61850/start"), QHttpServerRequest::Method::Post,
                 [&iec, &statusData, &configRoot, iecPort, &iecOptions](const QHttpServerRequest &) {
        iec.start(hostOf(configRoot, QStringLiteral("iec61850"), QStringLiteral("127.0.0.1")),
                  iecPort, iecOptions);
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/iec61850/stop"), QHttpServerRequest::Method::Post,
                 [&iec, &statusData](const QHttpServerRequest &) {
        iec.stop();
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/pf/start"), QHttpServerRequest::Method::Post,
                 [&pf, &statusData, &configRoot, pfPort, pfCrc, pfLittle](const QHttpServerRequest &) {
        pf.start(hostOf(configRoot, QStringLiteral("privateFrame"), QStringLiteral("127.0.0.1")),
                 pfPort, pfCrc, pfLittle);
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/pf/stop"), QHttpServerRequest::Method::Post,
                 [&pf, &statusData](const QHttpServerRequest &) {
        pf.stop();
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/point"), QHttpServerRequest::Method::Post,
                 [&sim, &statusData](const QHttpServerRequest &request) {
        const QJsonObject body = parseBody(request);
        const int address = body.value(QStringLiteral("address")).toInt(-1);
        if (address < 0)
            return errorResponse(QStringLiteral("寄存器地址非法"));
        sim.setModbusPoint(address, body.value(QStringLiteral("value")).toDouble());
        return okResponse(statusData());
    });

    server.route(QStringLiteral("/api/sim/fault"), QHttpServerRequest::Method::Post,
                 [&sim, &statusData](const QHttpServerRequest &request) {
        const QString fault = parseBody(request).value(QStringLiteral("fault")).toString();
        sim.setFault(fault.isEmpty() ? QStringLiteral("none") : fault);
        return okResponse(statusData());
    });

    QHostAddress address(QHostAddress::Any);
    if (!cfg.httpHost().isEmpty() && cfg.httpHost() != QLatin1String("0.0.0.0"))
        address.setAddress(cfg.httpHost());

    QTcpServer tcpServer;
    if (!tcpServer.listen(address, cfg.httpPort())) {
        PSST_LOG_ERROR(QStringLiteral("HTTP 服务监听失败（端口 %1）: %2")
                           .arg(cfg.httpPort())
                           .arg(tcpServer.errorString()));
        return 2;
    }
    if (!server.bind(&tcpServer)) {
        PSST_LOG_ERROR(QStringLiteral("HTTP 路由绑定失败"));
        return 2;
    }

    sim.start(modbusPort);
    mms.start(hostOf(configRoot, QStringLiteral("mms"), QStringLiteral("127.0.0.1")), mmsPort);
    pf.start(hostOf(configRoot, QStringLiteral("privateFrame"), QStringLiteral("127.0.0.1")),
             pfPort, pfCrc, pfLittle);
    iec.start(hostOf(configRoot, QStringLiteral("iec61850"), QStringLiteral("127.0.0.1")),
              iecPort, iecOptions);

    PSST_LOG_INFO(QStringLiteral("HTTP 控制接口: http://127.0.0.1:%1/api/sim/status").arg(cfg.httpPort()));
    PSST_LOG_INFO(QStringLiteral("装置侧服务: Modbus %1 / MMS Mock %2 / IEC61850 %3 / 私有帧 %4")
                      .arg(modbusPort).arg(mmsPort).arg(iecPort).arg(pfPort));
    PSST_LOG_INFO(QStringLiteral("按 Ctrl+C 退出"));

    return app.exec();
}
