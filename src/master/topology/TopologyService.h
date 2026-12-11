#pragma once

#include <QObject>
#include <QJsonObject>
#include <QJsonArray>
#include <QVector>
#include <QHash>
#include <QSet>
#include <QStringList>

class PointTable;
class RealtimeStore;
class QTimer;

// 主站电网拓扑：组态文件加载、自动布局、带电状态计算、装置增删改与热加载
class TopologyService : public QObject
{
    Q_OBJECT
public:
    TopologyService(PointTable *points, RealtimeStore *realtime, QObject *parent = nullptr);

    bool load(const QString &configDir, QString *error = nullptr);
    bool reload(QString *error = nullptr);
    QString configDir() const { return m_dir; }
    QStringList errors() const { return m_errors; }
    QString lastError() const { return m_lastError; }
    int invalidBindingCount() const { return m_invalidBindings; }
    QStringList stationIds() const;

    QJsonObject summary() const;
    QJsonArray stationTree() const;
    QJsonObject stationDetail(const QString &stationId) const;
    QJsonObject stationState(const QString &stationId) const;
    QJsonObject allStates() const;
    QJsonArray devicesJson(const QString &stationId, const QString &bayId) const;
    QJsonObject deviceDetail(const QString &deviceId) const;

    bool upsertDevice(const QJsonObject &body, bool create, QString *error = nullptr);
    bool removeDevice(const QString &deviceId, QString *error = nullptr);
    QJsonArray bindingsJson() const;
    bool saveBindings(const QJsonArray &bindings, QString *error = nullptr);

signals:
    void changed();

private:
    struct VoltageLevel {
        QString id;
        QString name;
        int band = 0;
    };
    struct Bay {
        QString id;
        QString name;
        QString type;
        QString voltageLevelId;
        int order = 0;
        QString templateId;
    };
    struct Station {
        QString id;
        QString name;
        int width = 1600;
        int height = 900;
        int order = 0;
        QVector<VoltageLevel> levels;
        QVector<Bay> bays;
    };
    struct Node {
        QString id;
        QString stationId;
        bool source = false;
    };
    struct Equipment {
        QString id;
        QString name;
        QString type;
        QString stationId;
        QString bayId;
        QString voltageLevelId;
        QString fromNode;
        QString toNode;
        QString symbol;
        int statusPointNo = 0;
        int x = -99999;
        int y = -99999;
        int w = 0;
        int h = 0;
        int rot = 0;
        bool decorative = false;
    };
    struct Binding {
        int pointNo = 0;
        QString pointKind;
        int ioa = 0;
        int iecType = 0;
        QString label;
    };
    struct Device {
        QString id;
        QString name;
        QString type;
        QString stationId;
        QString bayId;
        QString model;
        QString vendor;
        QString symbol;
        int x = -99999;
        int y = -99999;
        QVector<Binding> bindings;
    };

    bool parseFiles(QString *error);
    bool parseStations(const QByteArray &content, QString *error);
    bool parseEquipment(const QByteArray &content, QString *error);
    bool parseDevices(const QByteArray &content, QString *error);
    bool parseBindings(const QByteArray &content, QString *error);
    bool writeDevices(QString *error) const;
    bool writeBindings(QString *error) const;

    const Station *station(const QString &id) const;
    const Station *stationOfBay(const QString &bayId) const;
    const Bay *bay(const QString &id) const;
    const VoltageLevel *voltageLevel(const QString &id) const;
    const Device *device(const QString &id) const;
    QString voltageLevelOfBay(const QString &bayId) const;
    bool validateDevice(const Device &dev, QString *error) const;

    QJsonObject layoutStation(const Station &st) const;
    QJsonObject computeState() const;
    QJsonObject deviceJson(const Device &dev, bool detail) const;
    QJsonObject deviceStateJson(const Device &dev) const;
    void touchMtimes();
    void markChanged();

    QString m_dir;
    QString m_lastError;
    QStringList m_errors;
    int m_invalidBindings = 0;
    QVector<Station> m_stations;
    QVector<Node> m_nodes;
    QVector<Equipment> m_equipment;
    QVector<Device> m_devices;
    QHash<QString, qint64> m_mtimes;
    QTimer *m_watchTimer = nullptr;
    PointTable *m_points = nullptr;
    RealtimeStore *m_realtime = nullptr;
    bool m_loaded = false;
    bool m_inlineBindings = true;
};
