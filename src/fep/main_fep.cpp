#include "common/Config.h"
#include "common/Logger.h"
#include "common/PointTable.h"

#include "driver/ModbusTcpMaster.h"
#include "driver/MmsMockMaster.h"
#include "driver/Iec61850Master.h"
#include "driver/PrivateFrameMaster.h"
#include "fep/command/CommandExecutor.h"
#include "fep/iec104/Iec104Server.h"
#include "fep/mapping/MappingTable.h"
#include "fep/store/FepStore.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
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

QList<ChannelConfig> loadChannels(const QString &path, QString *error)
{
    QList<ChannelConfig> channels;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法打开通道配置: %1").arg(path);
        return channels;
    }
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
    if (!doc.isObject()) {
        if (error) *error = QStringLiteral("通道配置格式错误");
        return channels;
    }
    const QJsonArray array = doc.object().value(QStringLiteral("channels")).toArray();
    for (const QJsonValue &item : array) {
        const QJsonObject obj = item.toObject();
        ChannelConfig cfg;
        cfg.id = obj.value(QStringLiteral("id")).toString();
        cfg.name = obj.value(QStringLiteral("name")).toString();
        cfg.protocol = obj.value(QStringLiteral("protocol")).toString();
        cfg.host = obj.value(QStringLiteral("host")).toString();
        cfg.port = static_cast<quint16>(obj.value(QStringLiteral("port")).toInt());
        cfg.timeoutMs = obj.value(QStringLiteral("timeoutMs")).toInt(3000);
        cfg.periodMs = obj.value(QStringLiteral("periodMs")).toInt(1000);
        cfg.retryMs = obj.value(QStringLiteral("retryMs")).toInt(5000);
        cfg.enabled = obj.value(QStringLiteral("enabled")).toBool(true);
        cfg.extra = obj.value(QStringLiteral("extra")).toObject();
        for (const QJsonValue &rcb : obj.value(QStringLiteral("reportRcbs")).toArray())
            cfg.reportRcbs.append(rcb.toString());
        if (!cfg.id.isEmpty())
            channels.append(cfg);
    }
    return channels;
}

} // namespace

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("psst-fep"));
    QCoreApplication::setApplicationVersion(QStringLiteral("2.0.0-m7"));

    QString error;
    const QString configPath = resolvePath(QStringLiteral("config/fep/app.json"));
    if (!AppConfig::instance().load(configPath, &error)) {
        std::fprintf(stderr, "配置加载失败: %s\n", qPrintable(error));
        return 1;
    }
    AppConfig &cfg = AppConfig::instance();
    Logger::instance().open(resolvePath(cfg.logDir()));
    PSST_LOG_INFO(QStringLiteral("psst-fep %1 启动（前置机）")
                      .arg(QCoreApplication::applicationVersion()));
    PSST_LOG_INFO(QStringLiteral("配置文件: %1").arg(configPath));

    PointTable points;
    if (!points.loadCsv(resolvePath(QStringLiteral("config/fep/points.csv")), &error))
        PSST_LOG_WARN(QStringLiteral("点表加载失败: %1").arg(error));
    PSST_LOG_INFO(QStringLiteral("装置侧点表载入 %1 点").arg(points.count()));

    MappingTable mapping;
    if (!mapping.loadCsv(resolvePath(QStringLiteral("config/fep/mapping.csv")), &error))
        PSST_LOG_WARN(QStringLiteral("104 映射表加载失败: %1").arg(error));
    PSST_LOG_INFO(QStringLiteral("104 映射表载入 %1 条").arg(mapping.count()));

    FepStore store;
    store.setPoints(points.all());

    CommandExecutor executor;
    executor.setMapping(&mapping);
    executor.setPoints(points.all());

    Iec104Server server;
    server.setMapping(&mapping);
    server.setStore(&store);
    server.setCommandExecutor(&executor);
    QObject::connect(&executor, &CommandExecutor::finished,
                     &server, &Iec104Server::onCommandFinished);

    const QJsonObject i104 = cfg.raw().value(QStringLiteral("iec104")).toObject();
    server.setCommonAddress(i104.value(QStringLiteral("commonAddress")).toInt(1));
    server.setLinkParams(i104.value(QStringLiteral("k")).toInt(12),
                         i104.value(QStringLiteral("w")).toInt(8));

    const QString listenHost = i104.value(QStringLiteral("host")).toString(QStringLiteral("0.0.0.0"));
    const quint16 listenPort = static_cast<quint16>(i104.value(QStringLiteral("port")).toInt(2404));
    if (!server.listen(listenHost, listenPort, &error)) {
        PSST_LOG_ERROR(QStringLiteral("IEC104 服务端监听失败（端口 %1）: %2")
                           .arg(listenPort)
                           .arg(error));
        return 2;
    }

    QObject::connect(&store, &FepStore::valueChanged, &server, &Iec104Server::onPointChanged);

    error.clear();
    const QList<ChannelConfig> channels =
        loadChannels(resolvePath(QStringLiteral("config/fep/channels.json")), &error);
    if (!error.isEmpty())
        PSST_LOG_WARN(error);

    // 启动时全部监视点按未初始化处理：通道未接入或首轮采集完成前，总召仍以 IV 品质上送
    for (const ChannelConfig &channel : channels)
        store.markChannelInvalid(channel.id);

    int driverCount = 0;
    for (const ChannelConfig &channel : channels) {
        if (!channel.enabled)
            continue;
        const QList<PointDef> channelPoints = points.byChannel(channel.id);
        IProtocolDriver *driver = nullptr;
        if (channel.protocol == QLatin1String("modbus"))
            driver = new ModbusTcpMaster(channel, channelPoints, &app);
        else if (channel.protocol == QLatin1String("mms"))
            driver = new MmsMockMaster(channel, channelPoints, &app);
        else if (channel.protocol == QLatin1String("iec61850"))
            driver = new Iec61850Master(channel, channelPoints, &app);
        else if (channel.protocol == QLatin1String("privateframe"))
            driver = new PrivateFrameMaster(channel, channelPoints, &app);
        if (!driver) {
            PSST_LOG_WARN(QStringLiteral("通道 %1 协议 %2 暂未接入前置机")
                              .arg(channel.id, channel.protocol));
            continue;
        }
        QObject::connect(driver, &IProtocolDriver::pointEvent, &store, &FepStore::applyEvent);
        QObject::connect(driver, &IProtocolDriver::linkStateChanged, &app,
                         [](const QString &id, bool online, const QString &reason) {
            PSST_LOG_INFO(QStringLiteral("通道 %1 %2 %3")
                              .arg(id, online ? QStringLiteral("在线") : QStringLiteral("离线"), reason));
        });
        QObject::connect(driver, &IProtocolDriver::linkStateChanged, &store,
                         [&store](const QString &id, bool online, const QString &) {
            if (!online)
                store.markChannelInvalid(id);
        });
        executor.addDriver(driver);
        driver->start();
        ++driverCount;
        PSST_LOG_INFO(QStringLiteral("通道 %1（%2）已启动 %3:%4，点 %5")
                          .arg(channel.id, channel.protocol, channel.host)
                          .arg(channel.port)
                          .arg(channelPoints.size()));
    }
    if (driverCount == 0)
        PSST_LOG_WARN(QStringLiteral("没有可启动的采集通道"));

    PSST_LOG_INFO(QStringLiteral("按 Ctrl+C 退出"));
    return app.exec();
}
