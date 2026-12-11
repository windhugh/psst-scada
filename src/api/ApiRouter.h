#pragma once

#include <QObject>
#include <QJsonObject>
#include <QJsonValue>
#include <QHttpServerResponder>
#include <QHttpServerResponse>
#include <QHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <functional>

class QHttpServer;
class QHttpServerRequest;
class PointTable;
class RealtimeStore;
class HistoryStore;
class AlarmEngine;
class AuthService;
class DriverManager;
class SimulationService;
class WsHub;
class TopologyService;

// REST API：统一响应 {"code":0,"message":"ok","data":...}
class ApiRouter : public QObject
{
    Q_OBJECT
public:
    ApiRouter(PointTable *points, RealtimeStore *realtime, HistoryStore *history,
              AlarmEngine *alarms, AuthService *auth, DriverManager *drivers,
              SimulationService *sim, WsHub *ws, TopologyService *topology = nullptr,
              QObject *parent = nullptr);

    void registerRoutes(QHttpServer *server);

private:
    struct Preset {
        int pointNo = 0;
        double value = 0;
        QDateTime deadline;
    };

    using Handler = std::function<QHttpServerResponse()>;

    QHttpServerResponse guarded(const QHttpServerRequest &req, const QString &role, const Handler &fn);
    QHttpServerResponse ok(const QJsonValue &data = QJsonObject()) const;
    QHttpServerResponse fail(const QString &message, int code,
                             QHttpServerResponder::StatusCode status) const;

    QString tokenOf(const QHttpServerRequest &req) const;
    QString roleOf(const QHttpServerRequest &req) const;

    void registerAuthRoutes(QHttpServer *server);
    void registerSystemRoutes(QHttpServer *server);
    void registerChannelRoutes(QHttpServer *server);
    void registerPointRoutes(QHttpServer *server);
    void registerControlRoutes(QHttpServer *server);
    void registerEventRoutes(QHttpServer *server);
    void registerSimRoutes(QHttpServer *server);
    void registerReportRoutes(QHttpServer *server);
    void registerTopologyRoutes(QHttpServer *server);

    PointTable *m_points = nullptr;
    RealtimeStore *m_realtime = nullptr;
    HistoryStore *m_history = nullptr;
    AlarmEngine *m_alarms = nullptr;
    AuthService *m_auth = nullptr;
    DriverManager *m_drivers = nullptr;
    SimulationService *m_sim = nullptr;
    WsHub *m_ws = nullptr;
    TopologyService *m_topology = nullptr;
    QElapsedTimer m_started;
    QHash<QString, Preset> m_presets;
};
