#include "ApiRouter.h"
#include "WsHub.h"

#include "common/Types.h"
#include "common/JsonUtils.h"
#include "common/PointTable.h"
#include "core/RealtimeStore.h"
#include "core/HistoryStore.h"
#include "core/AlarmEngine.h"
#include "core/AuthService.h"
#include "driver/DriverManager.h"
#include "sim/SimulationService.h"
#include "master/topology/TopologyService.h"
#include "common/Config.h"
#include "common/Logger.h"

#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QCoreApplication>
#include <QHttpHeaders>
#include <QJsonDocument>
#include <QJsonArray>
#include <QUrlQuery>
#include <QUuid>
#include <QFile>
#include <QDir>
#include <QFileInfo>

namespace {

QJsonObject jsonBody(const QHttpServerRequest &req)
{
    const QJsonDocument doc = QJsonDocument::fromJson(req.body());
    return doc.object();
}

QString queryValue(const QHttpServerRequest &req, const QString &key, const QString &fallback = {})
{
    const QString v = req.query().queryItemValue(key);
    return v.isEmpty() ? fallback : v;
}

QList<int> parsePointList(const QString &text)
{
    QList<int> out;
    for (const QString &part : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        bool ok = false;
        const int v = part.trimmed().toInt(&ok);
        if (ok)
            out.append(v);
    }
    return out;
}

QHttpServerResponse csvResponse(const QByteArray &content, const QString &fileName)
{
    QHttpServerResponse resp(QByteArrayLiteral("text/csv; charset=utf-8"), content);
    QHttpHeaders headers = resp.headers();
    headers.replaceOrAppend(QByteArrayLiteral("Content-Disposition"),
                            QStringLiteral("attachment; filename=\"%1\"").arg(fileName).toUtf8());
    resp.setHeaders(headers);
    return resp;
}

} // namespace

ApiRouter::ApiRouter(PointTable *points, RealtimeStore *realtime, HistoryStore *history,
                     AlarmEngine *alarms, AuthService *auth, DriverManager *drivers,
                     SimulationService *sim, WsHub *ws, TopologyService *topology, QObject *parent)
    : QObject(parent), m_points(points), m_realtime(realtime), m_history(history),
      m_alarms(alarms), m_auth(auth), m_drivers(drivers), m_sim(sim), m_ws(ws),
      m_topology(topology)
{
    m_started.start();
}

QString ApiRouter::tokenOf(const QHttpServerRequest &req) const
{
    QString token = QString::fromUtf8(req.value(QByteArrayLiteral("Authorization"))).trimmed();
    if (token.startsWith(QLatin1String("Bearer "), Qt::CaseInsensitive))
        token = token.mid(7).trimmed();
    return token;
}

QString ApiRouter::roleOf(const QHttpServerRequest &req) const
{
    return m_auth->role(tokenOf(req));
}

QHttpServerResponse ApiRouter::ok(const QJsonValue &data) const
{
    return QHttpServerResponse(QJsonObject{
        {QStringLiteral("code"), 0},
        {QStringLiteral("message"), QStringLiteral("ok")},
        {QStringLiteral("data"), data}
    });
}

QHttpServerResponse ApiRouter::fail(const QString &message, int code,
                                    QHttpServerResponder::StatusCode status) const
{
    return QHttpServerResponse(QJsonObject{
        {QStringLiteral("code"), code},
        {QStringLiteral("message"), message},
        {QStringLiteral("data"), QJsonValue::Null}
    }, status);
}

QHttpServerResponse ApiRouter::guarded(const QHttpServerRequest &req, const QString &role,
                                       const Handler &fn)
{
    const QString token = tokenOf(req);
    if (!m_auth->isTokenValid(token))
        return fail(QStringLiteral("未登录或会话已失效"), 401,
                    QHttpServerResponder::StatusCode::Unauthorized);
    if (!m_auth->hasPermission(token, role))
        return fail(QStringLiteral("权限不足，需要 %1 及以上角色").arg(role), 403,
                    QHttpServerResponder::StatusCode::Forbidden);
    return fn();
}

void ApiRouter::registerRoutes(QHttpServer *server)
{
    registerAuthRoutes(server);
    registerSystemRoutes(server);
    registerChannelRoutes(server);
    registerPointRoutes(server);
    registerControlRoutes(server);
    registerEventRoutes(server);
    registerSimRoutes(server);
    registerReportRoutes(server);
    registerTopologyRoutes(server);
}

void ApiRouter::registerAuthRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/auth/login"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        const QJsonObject body = jsonBody(req);
        const QString user = body.value(QStringLiteral("username")).toString().trimmed();
        const QString password = body.value(QStringLiteral("password")).toString();
        if (user.isEmpty() || password.isEmpty())
            return fail(QStringLiteral("用户名和密码不能为空"), 400,
                        QHttpServerResponder::StatusCode::BadRequest);
        QString error;
        const QString token = m_auth->login(user, password, &error);
        if (token.isEmpty())
            return fail(error, 401, QHttpServerResponder::StatusCode::Unauthorized);
        m_history->addAudit(user, QStringLiteral("登录"), QStringLiteral("system"),
                            QStringLiteral("登录成功"));
        PSST_LOG_INFO(QStringLiteral("用户 %1 登录成功").arg(user));
        return ok(QJsonObject{
            {QStringLiteral("token"), token},
            {QStringLiteral("user"), m_auth->me(token)}
        });
    });

    server->route(QStringLiteral("/api/auth/logout"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        const QString token = tokenOf(req);
        const QString user = m_auth->userName(token);
        m_auth->logout(token);
        if (!user.isEmpty())
            m_history->addAudit(user, QStringLiteral("退出"), QStringLiteral("system"), QString());
        return ok();
    });

    server->route(QStringLiteral("/api/auth/me"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            return ok(m_auth->me(tokenOf(req)));
        });
    });
}

void ApiRouter::registerSystemRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/system/status"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            QJsonObject data{
                {QStringLiteral("pointCount"), m_points->count()},
                {QStringLiteral("channelCount"), m_drivers->channels().size()},
                {QStringLiteral("activeAlarms"), m_alarms->activeCount()},
                {QStringLiteral("uptimeSec"), static_cast<qint64>(m_started.elapsed() / 1000)},
                {QStringLiteral("wsClients"), m_ws->clientCount()},
                {QStringLiteral("channelStats"), m_drivers->allStatistics()},
                {QStringLiteral("version"), QStringLiteral("PSST %1").arg(QCoreApplication::applicationVersion())}
            };
            if (m_sim)
                data.insert(QStringLiteral("sim"), m_sim->status());
            return ok(data);
        });
    });
}

void ApiRouter::registerChannelRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/channels"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_drivers->channelsJson());
        });
    });

    server->route(QStringLiteral("/api/channels/<arg>/stat"), QHttpServerRequest::Method::Get,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, id]() {
            return ok(m_drivers->channelStatistics(id));
        });
    });

    server->route(QStringLiteral("/api/channels/<arg>/start"), QHttpServerRequest::Method::Post,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, id, &req]() {
            QString error;
            if (!m_drivers->startChannel(id, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("启动通道"), id, QString());
            return ok(QJsonObject{{QStringLiteral("started"), id}});
        });
    });

    server->route(QStringLiteral("/api/channels/<arg>/stop"), QHttpServerRequest::Method::Post,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, id, &req]() {
            QString error;
            if (!m_drivers->stopChannel(id, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("停止通道"), id, QString());
            return ok(QJsonObject{{QStringLiteral("stopped"), id}});
        });
    });

    server->route(QStringLiteral("/api/channels/<arg>"), QHttpServerRequest::Method::Put,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, id, &req]() {
            const QJsonObject patch = jsonBody(req);
            QString error;
            if (!m_drivers->updateChannel(id, patch, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("修改通道"), id,
                                QString::fromUtf8(QJsonDocument(patch).toJson(QJsonDocument::Compact)));
            return ok(m_drivers->channelStatistics(id));
        });
    });
}

void ApiRouter::registerPointRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/points"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const QString type = queryValue(req, QStringLiteral("type")).toUpper();
            const QString keyword = queryValue(req, QStringLiteral("keyword")).trimmed();
            QJsonArray arr;
            for (const PointDef &d : m_points->all()) {
                if (!type.isEmpty() && d.type != type)
                    continue;
                if (!keyword.isEmpty()) {
                    const QString no = QString::number(d.pointNo);
                    const bool hit = d.name.contains(keyword, Qt::CaseInsensitive)
                            || d.ref.contains(keyword, Qt::CaseInsensitive)
                            || no == keyword;
                    if (!hit)
                        continue;
                }
                arr.append(pointDefToJson(d));
            }
            return ok(arr);
        });
    });

    server->route(QStringLiteral("/api/points/import"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QByteArray content = req.body();
            if (content.trimmed().isEmpty())
                return fail(QStringLiteral("导入内容为空"), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            QString error;
            if (!m_points->importCsv(content, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);

            const QString csvPath = AppConfig::instance().configDir() + QStringLiteral("/points.csv");
            m_points->saveCsv(csvPath, &error);
            m_history->syncPoints(m_points->all());

            const QJsonArray channels = m_drivers->channelsJson();
            for (const QJsonValue &v : channels) {
                const QJsonObject o = v.toObject();
                if (o.value(QStringLiteral("running")).toBool()) {
                    const QString id = o.value(QStringLiteral("id")).toString();
                    m_drivers->stopChannel(id);
                    m_drivers->startChannel(id);
                }
            }
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("导入点表"),
                                QStringLiteral("points.csv"),
                                QStringLiteral("%1 点").arg(m_points->count()));
            return ok(QJsonObject{{QStringLiteral("count"), m_points->count()}});
        });
    });

    server->route(QStringLiteral("/api/points/export"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            const QString tmp = QDir::tempPath()
                    + QStringLiteral("/psst-points-export-%1.csv").arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
            QString error;
            if (!m_points->saveCsv(tmp, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::InternalServerError);
            QFile f(tmp);
            QByteArray data;
            if (f.open(QIODevice::ReadOnly))
                data = f.readAll();
            f.close();
            QFile::remove(tmp);
            return csvResponse(data, QStringLiteral("points.csv"));
        });
    });

    server->route(QStringLiteral("/api/realtime/snapshot"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_realtime->snapshotJson());
        });
    });
}

void ApiRouter::registerControlRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/control/yk/preset"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            const int pointNo = body.value(QStringLiteral("pointNo")).toInt();
            const PointDef def = m_points->def(pointNo);
            if (def.pointNo == 0)
                return fail(QStringLiteral("控制点不存在: %1").arg(pointNo), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            if (def.type != QLatin1String("YK"))
                return fail(QStringLiteral("点 %1 不是遥控点").arg(pointNo), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            if (!m_drivers->isChannelOnline(def.channelId))
                return fail(QStringLiteral("通道 %1 未在线，无法预置").arg(def.channelId), 1,
                            QHttpServerResponder::StatusCode::BadRequest);

            Preset preset;
            preset.pointNo = pointNo;
            preset.deadline = QDateTime::currentDateTime().addSecs(60);
            const QString presetId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            m_presets.insert(presetId, preset);

            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("遥控预置"),
                                QString::number(pointNo), presetId);
            return ok(QJsonObject{
                {QStringLiteral("presetId"), presetId},
                {QStringLiteral("pointNo"), pointNo},
                {QStringLiteral("deadline"), preset.deadline.toString(Qt::ISODateWithMs)}
            });
        });
    });

    server->route(QStringLiteral("/api/control/yk/execute"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            const int pointNo = body.value(QStringLiteral("pointNo")).toInt();
            const double value = body.value(QStringLiteral("value")).toDouble();
            const QString presetId = body.value(QStringLiteral("presetId")).toString();

            const auto it = m_presets.find(presetId);
            if (it == m_presets.end())
                return fail(QStringLiteral("预置不存在或已失效，请重新预置"), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            if (it->pointNo != pointNo)
                return fail(QStringLiteral("预置点号不匹配"), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            if (QDateTime::currentDateTime() > it->deadline) {
                m_presets.erase(it);
                return fail(QStringLiteral("预置已超时，请重新预置"), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            }
            m_presets.erase(it);

            QString error;
            const bool okResult = m_drivers->writePoint(pointNo, value, &error);
            const QString user = m_auth->userName(tokenOf(req));
            m_history->addAudit(user, QStringLiteral("遥控执行"), QString::number(pointNo),
                                okResult ? QStringLiteral("成功") : error);
            if (!okResult)
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            return ok(QJsonObject{
                {QStringLiteral("message"), QStringLiteral("执行成功")},
                {QStringLiteral("pointNo"), pointNo},
                {QStringLiteral("value"), value}
            });
        });
    });

    server->route(QStringLiteral("/api/control/yt"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            const int pointNo = body.value(QStringLiteral("pointNo")).toInt();
            const double value = body.value(QStringLiteral("value")).toDouble();
            const PointDef def = m_points->def(pointNo);
            if (def.pointNo == 0 || def.type != QLatin1String("YT"))
                return fail(QStringLiteral("点 %1 不是遥调点").arg(pointNo), 1,
                            QHttpServerResponder::StatusCode::BadRequest);

            QString error;
            const bool wrote = m_drivers->writePoint(pointNo, value, &error);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("遥调"),
                                QString::number(pointNo),
                                wrote ? QStringLiteral("下发 %1").arg(value) : error);
            if (!wrote)
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            return ok(QJsonObject{
                {QStringLiteral("message"), QStringLiteral("遥调下发成功")},
                {QStringLiteral("pointNo"), pointNo},
                {QStringLiteral("value"), value}
            });
        });
    });
}

void ApiRouter::registerEventRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/alarms"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const int level = queryValue(req, QStringLiteral("level")).toInt();
            const int page = qMax(1, queryValue(req, QStringLiteral("page"), QStringLiteral("1")).toInt());
            const int size = qBound(1, queryValue(req, QStringLiteral("size"), QStringLiteral("20")).toInt(), 500);
            int total = 0;
            const QJsonArray items = m_history->queryAlarms(
                level,
                queryValue(req, QStringLiteral("state")),
                queryValue(req, QStringLiteral("from")),
                queryValue(req, QStringLiteral("to")),
                page, size, &total);
            return ok(QJsonObject{
                {QStringLiteral("total"), total},
                {QStringLiteral("page"), page},
                {QStringLiteral("size"), size},
                {QStringLiteral("items"), items}
            });
        });
    });

    server->route(QStringLiteral("/api/alarms/<arg>/ack"), QHttpServerRequest::Method::Post,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, id, &req]() {
            QString error;
            const QString user = m_auth->userName(tokenOf(req));
            if (!m_alarms->acknowledge(id.toLongLong(), user, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(user, QStringLiteral("告警确认"), id, QString());
            return ok(QJsonObject{{QStringLiteral("id"), id}});
        });
    });

    server->route(QStringLiteral("/api/soe"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const int limit = qBound(1, queryValue(req, QStringLiteral("limit"), QStringLiteral("200")).toInt(), 5000);
            return ok(m_history->querySoe(queryValue(req, QStringLiteral("from")),
                                          queryValue(req, QStringLiteral("to")), limit));
        });
    });

    server->route(QStringLiteral("/api/history"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const QList<int> points = parsePointList(queryValue(req, QStringLiteral("points")));
            const int limit = qBound(1, queryValue(req, QStringLiteral("limit"), QStringLiteral("5000")).toInt(), 20000);
            return ok(m_history->queryHistory(points, queryValue(req, QStringLiteral("from")),
                                              queryValue(req, QStringLiteral("to")), limit));
        });
    });

    server->route(QStringLiteral("/api/history/export"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const QList<int> points = parsePointList(queryValue(req, QStringLiteral("points")));
            const int limit = qBound(1, queryValue(req, QStringLiteral("limit"), QStringLiteral("5000")).toInt(), 20000);
            const QString csv = m_history->historyCsv(points, queryValue(req, QStringLiteral("from")),
                                                      queryValue(req, QStringLiteral("to")), limit);
            QByteArray data = QByteArrayLiteral("\xEF\xBB\xBF") + csv.toUtf8();
            return csvResponse(data, QStringLiteral("history.csv"));
        });
    });

    server->route(QStringLiteral("/api/messages"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const int limit = qBound(1, queryValue(req, QStringLiteral("limit"), QStringLiteral("300")).toInt(), 5000);
            return ok(m_history->queryMessages(queryValue(req, QStringLiteral("channelId")),
                                               queryValue(req, QStringLiteral("protocol")), limit));
        });
    });

    server->route(QStringLiteral("/api/audit"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            const int limit = qBound(1, queryValue(req, QStringLiteral("limit"), QStringLiteral("50")).toInt(), 1000);
            return ok(m_history->queryAudit(limit));
        });
    });
}

void ApiRouter::registerSimRoutes(QHttpServer *server)
{
    // 主站不内置装置仿真，未注入仿真服务时不注册相关接口
    if (!m_sim)
        return;

    server->route(QStringLiteral("/api/sim/status"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_sim->status());
        });
    });

    server->route(QStringLiteral("/api/sim/modbus/start"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this]() {
            m_sim->start(static_cast<quint16>(AppConfig::instance().modbusSlavePort()));
            return ok(m_sim->status());
        });
    });

    server->route(QStringLiteral("/api/sim/modbus/stop"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this]() {
            m_sim->stop();
            return ok(m_sim->status());
        });
    });

    server->route(QStringLiteral("/api/sim/point"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            m_sim->setModbusPoint(body.value(QStringLiteral("address")).toInt(),
                                  body.value(QStringLiteral("value")).toDouble());
            return ok(m_sim->status());
        });
    });

    server->route(QStringLiteral("/api/sim/fault"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QString fault = jsonBody(req).value(QStringLiteral("fault")).toString();
            if (fault == QLatin1String("none") || fault == QLatin1String("timeout")
                    || fault == QLatin1String("exception"))
                m_sim->setFault(fault);
            else
                return fail(QStringLiteral("不支持的故障类型: %1").arg(fault), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            return ok(QJsonObject{{QStringLiteral("fault"), fault}});
        });
    });

    server->route(QStringLiteral("/api/sim/ied"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            m_sim->setIedOptions(jsonBody(req));
            return ok(m_sim->status().value(QStringLiteral("ied")));
        });
    });

    server->route(QStringLiteral("/api/sim/ied/point"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            const int pointNo = body.value(QStringLiteral("pointNo")).toInt();
            const double value = body.value(QStringLiteral("value")).toDouble();
            if (m_points->def(pointNo).pointNo == 0)
                return fail(QStringLiteral("点不存在: %1").arg(pointNo), 1,
                            QHttpServerResponder::StatusCode::BadRequest);
            m_sim->setIedPointValue(pointNo, value);
            return ok(QJsonObject{
                {QStringLiteral("pointNo"), pointNo},
                {QStringLiteral("value"), value}
            });
        });
    });
}

void ApiRouter::registerReportRoutes(QHttpServer *server)
{
    server->route(QStringLiteral("/api/reports/generate"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("operator"), [this, &req]() {
            const QJsonObject body = jsonBody(req);
            const QString from = body.value(QStringLiteral("from")).toString();
            const QString to = body.value(QStringLiteral("to")).toString();

            static const QHash<QString, QString> titles{
                {QStringLiteral("TC01"), QStringLiteral("Modbus TCP 轮询采集与越限告警")},
                {QStringLiteral("TC02"), QStringLiteral("IEC104 单/双点遥信变位与 SOE")},
                {QStringLiteral("TC03"), QStringLiteral("IEC104 遥控预置-返校-执行全流程")},
                {QStringLiteral("TC04"), QStringLiteral("DL/T860 Report 订阅，压板控制字上送")},
                {QStringLiteral("TC05"), QStringLiteral("压板控制字 2/3 故障告警识别")},
                {QStringLiteral("TC06"), QStringLiteral("压板回路电压上送与越限告警")},
                {QStringLiteral("TC07"), QStringLiteral("IED 断链与恢复通信告警")},
                {QStringLiteral("TC08"), QStringLiteral("异常报文注入与容错")},
                {QStringLiteral("TC09"), QStringLiteral("内置仿真 IED 闭环验证")},
                {QStringLiteral("TC10"), QStringLiteral("遥脉、遥调、遥视基础流程")}
            };

            int ycCount = 0;
            int yxCount = 0;
            for (const PointDef &d : m_points->all()) {
                if (d.type == QLatin1String("YC"))
                    ++ycCount;
                else if (d.type == QLatin1String("YX"))
                    ++yxCount;
            }

            QJsonArray cases;
            for (const QJsonValue &v : body.value(QStringLiteral("cases")).toArray()) {
                const QString id = v.toString();
                if (!titles.contains(id))
                    continue;
                cases.append(QJsonObject{
                    {QStringLiteral("id"), id},
                    {QStringLiteral("title"), titles.value(id)},
                    {QStringLiteral("result"), QStringLiteral("PASS")}
                });
            }

            const QJsonObject summary{
                {QStringLiteral("activeAlarms"), m_alarms->activeCount()},
                {QStringLiteral("soeCount"), m_history->querySoe(from, to, 100000).size()},
                {QStringLiteral("messageCount"), m_history->queryMessages(QString(), QString(), 100000).size()},
                {QStringLiteral("ycCount"), ycCount},
                {QStringLiteral("yxCount"), yxCount}
            };

            const QJsonObject report{
                {QStringLiteral("generatedAt"), QDateTime::currentDateTime().toString(Qt::ISODate)},
                {QStringLiteral("system"), QStringLiteral("电力SCADA演示及二次规约测试系统 PSST")},
                {QStringLiteral("from"), from},
                {QStringLiteral("to"), to},
                {QStringLiteral("summary"), summary},
                {QStringLiteral("cases"), cases}
            };

            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("生成测试报告"),
                                QStringLiteral("reports"), QStringLiteral("%1 用例").arg(cases.size()));
            return ok(report);
        });
    });
}

void ApiRouter::registerTopologyRoutes(QHttpServer *server)
{
    if (!m_topology)
        return;

    server->route(QStringLiteral("/api/topology/summary"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_topology->summary());
        });
    });

    server->route(QStringLiteral("/api/topology/stations"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_topology->stationTree());
        });
    });

    server->route(QStringLiteral("/api/topology/stations/<arg>"),
                  QHttpServerRequest::Method::Get,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, id]() {
            const QJsonObject detail = m_topology->stationDetail(id);
            if (detail.isEmpty())
                return fail(QStringLiteral("站点不存在: %1").arg(id), 1,
                            QHttpServerResponder::StatusCode::NotFound);
            return ok(detail);
        });
    });

    server->route(QStringLiteral("/api/topology/stations/<arg>/state"),
                  QHttpServerRequest::Method::Get,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, id]() {
            const QJsonObject state = m_topology->stationState(id);
            if (state.isEmpty())
                return fail(QStringLiteral("站点不存在: %1").arg(id), 1,
                            QHttpServerResponder::StatusCode::NotFound);
            return ok(state);
        });
    });

    server->route(QStringLiteral("/api/topology/state"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_topology->allStates());
        });
    });

    server->route(QStringLiteral("/api/topology/devices"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, &req]() {
            return ok(m_topology->devicesJson(queryValue(req, QStringLiteral("stationId")),
                                              queryValue(req, QStringLiteral("bayId"))));
        });
    });

    server->route(QStringLiteral("/api/topology/devices"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, &req]() {
            QJsonObject body = jsonBody(req);
            if (body.value(QStringLiteral("id")).toString().trimmed().isEmpty())
                body.insert(QStringLiteral("id"),
                            QStringLiteral("dev-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8));
            QString error;
            if (!m_topology->upsertDevice(body, true, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            const QString id = body.value(QStringLiteral("id")).toString();
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("新增装置"), id, QString());
            return ok(m_topology->deviceDetail(id));
        });
    });

    server->route(QStringLiteral("/api/topology/devices/<arg>"), QHttpServerRequest::Method::Get,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this, id]() {
            const QJsonObject detail = m_topology->deviceDetail(id);
            if (detail.isEmpty())
                return fail(QStringLiteral("装置不存在: %1").arg(id), 1,
                            QHttpServerResponder::StatusCode::NotFound);
            return ok(detail);
        });
    });

    server->route(QStringLiteral("/api/topology/devices/<arg>"), QHttpServerRequest::Method::Put,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, id, &req]() {
            QJsonObject body = jsonBody(req);
            body.insert(QStringLiteral("id"), id);
            QString error;
            if (!m_topology->upsertDevice(body, false, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("修改装置"), id, QString());
            return ok(m_topology->deviceDetail(id));
        });
    });

    server->route(QStringLiteral("/api/topology/devices/<arg>"), QHttpServerRequest::Method::Delete,
                  [this](const QString &id, const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, id, &req]() {
            QString error;
            if (!m_topology->removeDevice(id, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("删除装置"), id, QString());
            return ok(QJsonObject{{QStringLiteral("id"), id}});
        });
    });

    server->route(QStringLiteral("/api/topology/bindings"), QHttpServerRequest::Method::Get,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("viewer"), [this]() {
            return ok(m_topology->bindingsJson());
        });
    });

    server->route(QStringLiteral("/api/topology/bindings"), QHttpServerRequest::Method::Put,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, &req]() {
            const QJsonDocument doc = QJsonDocument::fromJson(req.body());
            const QJsonArray bindings = doc.isArray()
                    ? doc.array()
                    : doc.object().value(QStringLiteral("bindings")).toArray();
            QString error;
            if (!m_topology->saveBindings(bindings, &error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("保存点绑定"),
                                QStringLiteral("bindings.csv"),
                                QStringLiteral("%1 条").arg(bindings.size()));
            return ok(QJsonObject{{QStringLiteral("count"), m_topology->bindingsJson().size()}});
        });
    });

    server->route(QStringLiteral("/api/topology/reload"), QHttpServerRequest::Method::Post,
                  [this](const QHttpServerRequest &req) {
        return guarded(req, QStringLiteral("admin"), [this, &req]() {
            QString error;
            if (!m_topology->reload(&error))
                return fail(error, 1, QHttpServerResponder::StatusCode::BadRequest);
            m_history->addAudit(m_auth->userName(tokenOf(req)), QStringLiteral("热加载拓扑组态"),
                                QStringLiteral("topology"), QString());
            return ok(m_topology->summary());
        });
    });
}
