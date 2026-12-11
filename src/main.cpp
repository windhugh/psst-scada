#include "common/Config.h"
#include "common/Logger.h"

#include "common/Types.h"
#include "common/JsonUtils.h"
#include "common/PointTable.h"
#include "core/RealtimeStore.h"
#include "core/HistoryStore.h"
#include "core/AlarmEngine.h"
#include "core/AuthService.h"

#include "driver/DriverManager.h"
#include "sim/SimulationService.h"
#include "api/WsHub.h"
#include "api/StaticFiles.h"
#include "api/ApiRouter.h"

#include <QCoreApplication>
#include <QHttpServer>
#include <QHostAddress>
#include <QTcpServer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QDateTime>
#include <QHash>
#include <cstdio>

namespace {

// 优先当前工作目录，其次程序目录；便于源码运行与发布包运行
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

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("PSST"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.1.0"));

    const QString configPath = resolvePath(QStringLiteral("config/app.json"));
    QString error;
    if (!AppConfig::instance().load(configPath, &error)) {
        std::fprintf(stderr, "配置加载失败: %s\n", qPrintable(error));
        return 1;
    }
    AppConfig &cfg = AppConfig::instance();
    Logger::instance().open(resolvePath(cfg.logDir()));
    PSST_LOG_INFO(QStringLiteral("PSST 电力SCADA演示及二次规约测试系统 启动"));
    PSST_LOG_INFO(QStringLiteral("配置文件: %1").arg(configPath));

    // 点表
    PointTable points;
    if (!points.loadCsv(resolvePath(QStringLiteral("config/points.csv")), &error))
        PSST_LOG_WARN(QStringLiteral("点表加载失败: %1").arg(error));
    PSST_LOG_INFO(QStringLiteral("点表载入 %1 点").arg(points.count()));

    // 历史库
    HistoryStore history;
    const QString dbPath = resolvePath(cfg.dbPath());
    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    if (!history.init(dbPath, &error))
        PSST_LOG_ERROR(QStringLiteral("历史库初始化失败: %1").arg(error));
    history.syncPoints(points.all());

    // 实时库与告警
    RealtimeStore realtime(&points);
    AlarmEngine alarms(&points, &history);

    // 账号
    AuthService auth;
    if (!auth.loadUsers(resolvePath(QStringLiteral("config/users.json")), &error))
        PSST_LOG_WARN(QStringLiteral("账号加载失败: %1").arg(error));

    // 采集插件
    DriverManager drivers(&points, &realtime, &history, &alarms);
    if (!drivers.loadChannels(resolvePath(QStringLiteral("config/channels.json")), &error))
        PSST_LOG_ERROR(QStringLiteral("通道配置加载失败: %1").arg(error));

    // WebSocket
    WsHub ws;
    if (!ws.start(cfg.wsPort()))
        PSST_LOG_WARN(QStringLiteral("WebSocket 监听失败，端口 %1").arg(cfg.wsPort()));

    // 内置仿真
    SimulationService sim(&drivers);
    sim.start(static_cast<quint16>(cfg.modbusSlavePort()));

    // 实时值 -> 告警 / 历史 / SOE / WS
    QHash<int, qint64> lastHistoryAt;
    const int historyPeriodMs = qMax(1000, cfg.historyPeriodMs());
    QObject::connect(&realtime, &RealtimeStore::pointChanged, &alarms, &AlarmEngine::onPointChanged);
    QObject::connect(&realtime, &RealtimeStore::pointChanged, &realtime,
                     [&](const PointValue &cur, const PointValue &prev, bool changed) {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();

        if (cur.type == QLatin1String("YX") && changed) {
            SoeRecord soe;
            soe.pointNo = cur.pointNo;
            soe.oldValue = prev.value;
            soe.newValue = cur.value;
            soe.rawValue = cur.raw;
            soe.quality = cur.quality;
            soe.occurTime = cur.timestamp;
            soe.receiveTime = QDateTime::currentDateTime().toString(Qt::ISODateWithMs);
            soe.channelId = cur.channelId;
            history.addSoe(soe);
            ws.broadcast(QJsonObject{{QStringLiteral("type"), QStringLiteral("soe")},
                                     {QStringLiteral("data"), soeToJson(soe)}});
        }

        if (changed || now - lastHistoryAt.value(cur.pointNo, 0) >= historyPeriodMs) {
            history.appendHistory(cur.pointNo, cur.value, cur.quality, cur.timestamp);
            lastHistoryAt.insert(cur.pointNo, now);
        }

        ws.broadcast(QJsonObject{{QStringLiteral("type"), QStringLiteral("point")},
                                 {QStringLiteral("data"), pointValueToJson(cur)}});
    });

    QObject::connect(&alarms, &AlarmEngine::alarmRaised, &ws, [&ws](const AlarmRecord &a) {
        ws.broadcast(QJsonObject{{QStringLiteral("type"), QStringLiteral("alarm")},
                                 {QStringLiteral("data"), alarmToJson(a)}});
    });
    QObject::connect(&alarms, &AlarmEngine::alarmChanged, &ws, [&ws](const AlarmRecord &a) {
        ws.broadcast(QJsonObject{{QStringLiteral("type"), QStringLiteral("alarm")},
                                 {QStringLiteral("data"), alarmToJson(a)}});
    });

    QObject::connect(&drivers, &DriverManager::messageCaptured, &ws, [&ws](const RawFrame &f) {
        ws.broadcast(QJsonObject{{QStringLiteral("type"), QStringLiteral("message")},
                                 {QStringLiteral("data"), rawFrameToJson(f)}});
    });
    QObject::connect(&drivers, &DriverManager::channelStateChanged, &ws,
                     [&ws](const QString &id, bool online) {
        ws.broadcast(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("channel")},
            {QStringLiteral("data"), QJsonObject{{QStringLiteral("id"), id},
                                                 {QStringLiteral("online"), online}}}
        });
    });
    QObject::connect(&drivers, &DriverManager::commandCompleted, &ws,
                     [&ws](const QString &channelId, int pointNo, bool success, const QString &message) {
        ws.broadcast(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("command")},
            {QStringLiteral("data"), QJsonObject{{QStringLiteral("channelId"), channelId},
                                                 {QStringLiteral("pointNo"), pointNo},
                                                 {QStringLiteral("ok"), success},
                                                 {QStringLiteral("message"), message}}}
        });
    });

    // 启动采集通道
    drivers.startEnabled();

    // HTTP 服务
    QHttpServer server;
    ApiRouter router(&points, &realtime, &history, &alarms, &auth, &drivers, &sim, &ws);
    router.registerRoutes(&server);

    int staticFiles = 0;
    const QString webDir = resolvePath(cfg.webDir());
    StaticFiles::registerRoutes(&server, webDir, &staticFiles);

    QHostAddress address(QHostAddress::Any);
    if (!cfg.httpHost().isEmpty() && cfg.httpHost() != QLatin1String("0.0.0.0"))
        address.setAddress(cfg.httpHost());

    // Qt 6.8 起 QHttpServer 通过 bind(QTcpServer*) 绑定监听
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
    const quint16 boundPort = tcpServer.serverPort();

    PSST_LOG_INFO(QStringLiteral("HTTP 服务已启动: http://127.0.0.1:%1").arg(boundPort));
    PSST_LOG_INFO(QStringLiteral("WebSocket: ws://127.0.0.1:%1/ws").arg(cfg.wsPort()));
    PSST_LOG_INFO(QStringLiteral("静态资源: %1 (%2 个文件)").arg(webDir).arg(staticFiles));
    PSST_LOG_INFO(QStringLiteral("演示账号: admin/admin123, operator/op123, viewer/view123"));
    PSST_LOG_INFO(QStringLiteral("按 Ctrl+C 退出"));

    return app.exec();
}
