#include "TopologyService.h"

#include "common/Logger.h"
#include "common/PointTable.h"
#include "core/RealtimeStore.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QTimer>
#include <QUuid>
#include <algorithm>
#include <functional>

namespace {

const QSet<QString> &symbolLibrary()
{
    static const QSet<QString> s{
        QStringLiteral("busbar"), QStringLiteral("breaker"), QStringLiteral("disconnector"),
        QStringLiteral("earthSwitch"), QStringLiteral("transformer2w"), QStringLiteral("transformer3w"),
        QStringLiteral("line"), QStringLiteral("load"), QStringLiteral("protection"),
        QStringLiteral("measure"), QStringLiteral("plate"), QStringLiteral("recorder"),
        QStringLiteral("meter"), QStringLiteral("automation"), QStringLiteral("custom")
    };
    return s;
}

const QSet<QString> &deviceTypes()
{
    static const QSet<QString> s{
        QStringLiteral("protection"), QStringLiteral("measure"), QStringLiteral("plate"),
        QStringLiteral("recorder"), QStringLiteral("meter"), QStringLiteral("automation"),
        QStringLiteral("custom")
    };
    return s;
}

QString defaultSymbolForDevice(const QString &type)
{
    if (symbolLibrary().contains(type))
        return type;
    return QStringLiteral("custom");
}

struct Size
{
    int w = 40;
    int h = 32;
};

Size defaultEquipmentSize(const QString &type, const QString &symbol)
{
    if (type == QLatin1String("busbar"))
        return {40, 8};
    if (type == QLatin1String("breaker"))
        return {40, 36};
    if (type == QLatin1String("disconnector"))
        return {36, 26};
    if (type == QLatin1String("earthSwitch"))
        return {34, 28};
    if (type == QLatin1String("transformer")) {
        return symbol == QLatin1String("transformer3w") ? Size{58, 48} : Size{52, 44};
    }
    if (type == QLatin1String("line"))
        return {36, 40};
    if (type == QLatin1String("load"))
        return {40, 32};
    return {40, 32};
}

int equipmentPriority(const QString &type)
{
    if (type == QLatin1String("disconnector"))
        return 0;
    if (type == QLatin1String("transformer"))
        return 1;
    if (type == QLatin1String("breaker"))
        return 2;
    if (type == QLatin1String("earthSwitch"))
        return 3;
    if (type == QLatin1String("line"))
        return 4;
    if (type == QLatin1String("load"))
        return 5;
    return 6;
}

QStringList splitCsvLine(const QString &line)
{
    QStringList out;
    QString cur;
    bool quoted = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line.at(i);
        if (quoted) {
            if (c == QLatin1Char('"')) {
                if (i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                    cur += QLatin1Char('"');
                    ++i;
                } else {
                    quoted = false;
                }
            } else {
                cur += c;
            }
        } else if (c == QLatin1Char('"')) {
            quoted = true;
        } else if (c == QLatin1Char(',')) {
            out.append(cur.trimmed());
            cur.clear();
        } else {
            cur += c;
        }
    }
    out.append(cur.trimmed());
    return out;
}

QString csvEscape(const QString &text)
{
    if (!text.contains(QLatin1Char(',')) && !text.contains(QLatin1Char('"'))
            && !text.contains(QLatin1Char('\n')))
        return text;
    QString escaped = text;
    escaped.replace(QLatin1String("\""), QLatin1String("\"\""));
    return QLatin1Char('"') + escaped + QLatin1Char('"');
}

QString jsonLineOf(const QByteArray &content, int offset)
{
    return QString::number(1 + QString::fromUtf8(content.left(qMax(0, offset))).count(QLatin1Char('\n')));
}

bool writeFileAtomic(const QString &path, const QByteArray &data, QString *error)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = QStringLiteral("无法写入 %1: %2").arg(path, file.errorString());
        return false;
    }
    if (file.write(data) != data.size() || !file.commit()) {
        if (error)
            *error = QStringLiteral("写入 %1 失败: %2").arg(path, file.errorString());
        return false;
    }
    return true;
}

QString bindingKey(int ioa, int iecType)
{
    return QStringLiteral("%1:%2").arg(ioa).arg(iecType);
}

QString expectedPointType(const QString &pointKind)
{
    if (pointKind == QLatin1String("yc"))
        return QStringLiteral("YC");
    if (pointKind == QLatin1String("yx") || pointKind == QLatin1String("plate"))
        return QStringLiteral("YX");
    if (pointKind == QLatin1String("yk"))
        return QStringLiteral("YK");
    if (pointKind == QLatin1String("yt"))
        return QStringLiteral("YT");
    return QString();
}

QString defaultPointKind(const QString &pointType)
{
    if (pointType == QLatin1String("YC"))
        return QStringLiteral("yc");
    if (pointType == QLatin1String("YX"))
        return QStringLiteral("yx");
    if (pointType == QLatin1String("YK"))
        return QStringLiteral("yk");
    if (pointType == QLatin1String("YT"))
        return QStringLiteral("yt");
    return QString();
}

int defaultIecType(const QString &pointKind)
{
    if (pointKind == QLatin1String("yc"))
        return 13;
    if (pointKind == QLatin1String("yx"))
        return 30;
    if (pointKind == QLatin1String("plate"))
        return 31;
    if (pointKind == QLatin1String("yk"))
        return 45;
    if (pointKind == QLatin1String("yt"))
        return 50;
    return 0;
}

// 校验并补全一条绑定；失败时返回 false 并给出原因
bool normalizeBinding(int *pointNo, QString *pointKind, int *ioa, int *iecType,
                      PointTable *points, QString *error)
{
    if (*pointNo <= 0) {
        if (error)
            *error = QStringLiteral("绑定缺少有效点号");
        return false;
    }
    if (!points || !points->contains(*pointNo)) {
        if (error)
            *error = QStringLiteral("绑定点 %1 不存在于主站点表").arg(*pointNo);
        return false;
    }
    const PointDef def = points->def(*pointNo);
    if (pointKind->isEmpty())
        *pointKind = defaultPointKind(def.type);
    const QString kind = pointKind->toLower();
    if (kind != QLatin1String("yc") && kind != QLatin1String("yx")
            && kind != QLatin1String("yk") && kind != QLatin1String("yt")
            && kind != QLatin1String("plate")) {
        if (error)
            *error = QStringLiteral("点 %1 的绑定类型 %2 不受支持").arg(*pointNo).arg(*pointKind);
        return false;
    }
    const QString expect = expectedPointType(kind);
    if (def.type != expect) {
        if (error)
            *error = QStringLiteral("点 %1 类型为 %2，与绑定类型 %3 不匹配")
                         .arg(*pointNo).arg(def.type, kind);
        return false;
    }
    if (*ioa <= 0)
        *ioa = *pointNo;
    if (*iecType <= 0)
        *iecType = defaultIecType(kind);
    return true;
}

} // namespace

TopologyService::TopologyService(PointTable *points, RealtimeStore *realtime, QObject *parent)
    : QObject(parent), m_points(points), m_realtime(realtime)
{
    m_watchTimer = new QTimer(this);
    m_watchTimer->setInterval(1000);
    connect(m_watchTimer, &QTimer::timeout, this, [this]() {
        const QStringList files{QStringLiteral("stations.json"), QStringLiteral("equipment.json"),
                                QStringLiteral("devices.json"), QStringLiteral("bindings.csv")};
        bool changed = false;
        for (const QString &name : files) {
            const QFileInfo fi(QDir(m_dir).filePath(name));
            const qint64 mtime = fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0;
            if (mtime != m_mtimes.value(name, -1))
                changed = true;
        }
        if (!changed)
            return;
        touchMtimes();
        QString error;
        if (!reload(&error))
            PSST_LOG_WARN(QStringLiteral("拓扑组态热加载失败，保留上一版本: %1").arg(error));
    });
}

bool TopologyService::load(const QString &configDir, QString *error)
{
    m_dir = configDir;
    m_lastError.clear();
    if (!QDir(m_dir).exists()) {
        m_lastError = QStringLiteral("拓扑组态目录不存在: %1").arg(m_dir);
        if (error)
            *error = m_lastError;
        return false;
    }
    QString err;
    if (!parseFiles(&err)) {
        m_lastError = err;
        if (error)
            *error = err;
        return false;
    }
    m_loaded = true;
    touchMtimes();
    m_watchTimer->start();
    emit changed();
    return true;
}

bool TopologyService::reload(QString *error)
{
    if (m_dir.isEmpty()) {
        if (error)
            *error = QStringLiteral("尚未指定拓扑组态目录");
        return false;
    }
    // 快照，解析失败时回滚到上一版本
    const QVector<Station> stations = m_stations;
    const QVector<Node> nodes = m_nodes;
    const QVector<Equipment> equipment = m_equipment;
    const QVector<Device> devices = m_devices;
    const QStringList errors = m_errors;
    const int invalid = m_invalidBindings;

    QString err;
    if (!parseFiles(&err)) {
        m_stations = stations;
        m_nodes = nodes;
        m_equipment = equipment;
        m_devices = devices;
        m_errors = errors;
        m_invalidBindings = invalid;
        m_lastError = err;
        if (error)
            *error = err;
        return false;
    }
    m_loaded = true;
    m_lastError.clear();
    touchMtimes();
    emit changed();
    return true;
}

void TopologyService::touchMtimes()
{
    m_mtimes.clear();
    const QStringList files{QStringLiteral("stations.json"), QStringLiteral("equipment.json"),
                            QStringLiteral("devices.json"), QStringLiteral("bindings.csv")};
    for (const QString &name : files) {
        const QFileInfo fi(QDir(m_dir).filePath(name));
        m_mtimes.insert(name, fi.exists() ? fi.lastModified().toMSecsSinceEpoch() : 0);
    }
}

void TopologyService::markChanged()
{
    touchMtimes();
    emit changed();
}

QStringList TopologyService::stationIds() const
{
    QStringList ids;
    for (const Station &s : m_stations)
        ids.append(s.id);
    return ids;
}

const TopologyService::Station *TopologyService::station(const QString &id) const
{
    for (const Station &s : m_stations)
        if (s.id == id)
            return &s;
    return nullptr;
}

const TopologyService::Station *TopologyService::stationOfBay(const QString &bayId) const
{
    for (const Station &s : m_stations)
        for (const Bay &b : s.bays)
            if (b.id == bayId)
                return &s;
    return nullptr;
}

const TopologyService::Bay *TopologyService::bay(const QString &id) const
{
    for (const Station &s : m_stations)
        for (const Bay &b : s.bays)
            if (b.id == id)
                return &b;
    return nullptr;
}

const TopologyService::VoltageLevel *TopologyService::voltageLevel(const QString &id) const
{
    for (const Station &s : m_stations)
        for (const VoltageLevel &lv : s.levels)
            if (lv.id == id)
                return &lv;
    return nullptr;
}

const TopologyService::Device *TopologyService::device(const QString &id) const
{
    for (const Device &d : m_devices)
        if (d.id == id)
            return &d;
    return nullptr;
}

QString TopologyService::voltageLevelOfBay(const QString &bayId) const
{
    const Bay *b = bay(bayId);
    return b ? b->voltageLevelId : QString();
}

bool TopologyService::parseFiles(QString *error)
{
    m_errors.clear();
    m_invalidBindings = 0;

    const auto readFile = [this](const QString &name, QByteArray *out) -> bool {
        QFile file(QDir(m_dir).filePath(name));
        if (!file.open(QIODevice::ReadOnly)) {
            m_lastError = QStringLiteral("无法读取 %1").arg(file.fileName());
            return false;
        }
        *out = file.readAll();
        return true;
    };

    QByteArray stationsData;
    QByteArray equipmentData;
    QByteArray devicesData;
    QByteArray bindingsData;
    if (!readFile(QStringLiteral("stations.json"), &stationsData)
            || !readFile(QStringLiteral("equipment.json"), &equipmentData)
            || !readFile(QStringLiteral("devices.json"), &devicesData)) {
        if (error)
            *error = m_lastError;
        return false;
    }
    const bool hasBindingsCsv = QFileInfo(QDir(m_dir).filePath(QStringLiteral("bindings.csv"))).exists();
    if (hasBindingsCsv && !readFile(QStringLiteral("bindings.csv"), &bindingsData)) {
        if (error)
            *error = m_lastError;
        return false;
    }

    m_stations.clear();
    m_nodes.clear();
    m_equipment.clear();
    m_devices.clear();

    if (!parseStations(stationsData, error) || !parseEquipment(equipmentData, error))
        return false;
    m_inlineBindings = !hasBindingsCsv;
    if (!parseDevices(devicesData, error))
        return false;
    if (hasBindingsCsv && !parseBindings(bindingsData, error))
        return false;
    return true;
}

bool TopologyService::parseStations(const QByteArray &content, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(content, &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("stations.json 第 %1 行: %2")
                         .arg(jsonLineOf(content, pe.offset), pe.errorString());
        return false;
    }
    if (!doc.isArray()) {
        if (error)
            *error = QStringLiteral("stations.json 根节点必须是数组");
        return false;
    }

    QSet<QString> stationIds;
    QSet<QString> bayIds;
    QSet<QString> levelIds;
    int stationIndex = 0;
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject obj = value.toObject();
        Station st;
        st.id = obj.value(QStringLiteral("id")).toString().trimmed();
        st.name = obj.value(QStringLiteral("name")).toString().trimmed();
        if (st.id.isEmpty() || st.name.isEmpty()) {
            if (error)
                *error = QStringLiteral("stations.json 第 %1 个站点缺少 id 或 name").arg(stationIndex + 1);
            return false;
        }
        if (stationIds.contains(st.id)) {
            if (error)
                *error = QStringLiteral("stations.json 站点 ID 重复: %1").arg(st.id);
            return false;
        }
        stationIds.insert(st.id);

        const QJsonObject canvas = obj.value(QStringLiteral("canvas")).toObject();
        st.width = qMax(800, canvas.value(QStringLiteral("width")).toInt(1600));
        st.height = qMax(560, canvas.value(QStringLiteral("height")).toInt(900));
        st.order = obj.value(QStringLiteral("order")).toInt(stationIndex);

        const QJsonArray levels = obj.value(QStringLiteral("voltageLevels")).toArray();
        int levelIndex = 0;
        for (const QJsonValue &levelValue : levels) {
            const QJsonObject levelObj = levelValue.toObject();
            VoltageLevel lv;
            lv.id = levelObj.value(QStringLiteral("id")).toString().trimmed();
            lv.name = levelObj.value(QStringLiteral("name")).toString().trimmed();
            lv.band = levelObj.value(QStringLiteral("band")).toInt(levelIndex);
            if (lv.id.isEmpty()) {
                if (error)
                    *error = QStringLiteral("站点 %1 的第 %2 个电压等级缺少 id").arg(st.id).arg(levelIndex + 1);
                return false;
            }
            if (levelIds.contains(lv.id)) {
                if (error)
                    *error = QStringLiteral("电压等级 ID 重复: %1").arg(lv.id);
                return false;
            }
            levelIds.insert(lv.id);
            if (lv.name.isEmpty())
                lv.name = lv.id;

            const QJsonArray bays = levelObj.value(QStringLiteral("bays")).toArray();
            int bayIndex = 0;
            for (const QJsonValue &bayValue : bays) {
                Bay b;
                if (bayValue.isString()) {
                    b.id = bayValue.toString().trimmed();
                    b.name = b.id;
                    b.order = bayIndex;
                } else {
                    const QJsonObject bayObj = bayValue.toObject();
                    b.id = bayObj.value(QStringLiteral("id")).toString().trimmed();
                    b.name = bayObj.value(QStringLiteral("name")).toString().trimmed();
                    b.type = bayObj.value(QStringLiteral("type")).toString().trimmed();
                    b.order = bayObj.value(QStringLiteral("order")).toInt(bayIndex);
                    b.templateId = bayObj.value(QStringLiteral("templateId")).toString();
                }
                if (b.id.isEmpty()) {
                    if (error)
                        *error = QStringLiteral("站点 %1 电压等级 %2 的第 %3 个间隔缺少 id")
                                     .arg(st.id, lv.id).arg(bayIndex + 1);
                    return false;
                }
                if (bayIds.contains(b.id)) {
                    if (error)
                        *error = QStringLiteral("间隔 ID 重复: %1").arg(b.id);
                    return false;
                }
                bayIds.insert(b.id);
                if (b.name.isEmpty())
                    b.name = b.id;
                if (b.type.isEmpty())
                    b.type = QStringLiteral("line");
                b.voltageLevelId = lv.id;
                st.bays.append(b);
                ++bayIndex;
            }
            st.levels.append(lv);
            ++levelIndex;
        }
        m_stations.append(st);
        ++stationIndex;
    }
    return true;
}

bool TopologyService::parseEquipment(const QByteArray &content, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(content, &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("equipment.json 第 %1 行: %2")
                         .arg(jsonLineOf(content, pe.offset), pe.errorString());
        return false;
    }

    QJsonArray nodeArray;
    QJsonArray equipArray;
    if (doc.isObject()) {
        nodeArray = doc.object().value(QStringLiteral("nodes")).toArray();
        equipArray = doc.object().value(QStringLiteral("equipment")).toArray();
    } else if (doc.isArray()) {
        equipArray = doc.array();
    } else {
        if (error)
            *error = QStringLiteral("equipment.json 根节点必须是对象或数组");
        return false;
    }

    QSet<QString> nodeIds;
    for (const QJsonValue &value : nodeArray) {
        const QJsonObject obj = value.toObject();
        Node node;
        node.id = obj.value(QStringLiteral("id")).toString().trimmed();
        node.stationId = obj.value(QStringLiteral("stationId")).toString().trimmed();
        node.source = obj.value(QStringLiteral("source")).toBool(false);
        if (node.id.isEmpty() || node.stationId.isEmpty()) {
            if (error)
                *error = QStringLiteral("equipment.json 存在缺少 id/stationId 的电气节点");
            return false;
        }
        if (nodeIds.contains(node.id)) {
            if (error)
                *error = QStringLiteral("电气节点 ID 重复: %1").arg(node.id);
            return false;
        }
        if (!station(node.stationId)) {
            if (error)
                *error = QStringLiteral("电气节点 %1 所属站点不存在: %2").arg(node.id, node.stationId);
            return false;
        }
        nodeIds.insert(node.id);
        m_nodes.append(node);
    }

    static const QSet<QString> primaryTypes{
        QStringLiteral("busbar"), QStringLiteral("breaker"), QStringLiteral("disconnector"),
        QStringLiteral("earthSwitch"), QStringLiteral("transformer"), QStringLiteral("line"),
        QStringLiteral("load")
    };
    QSet<QString> equipIds;
    int index = 0;
    for (const QJsonValue &value : equipArray) {
        const QJsonObject obj = value.toObject();
        Equipment eq;
        eq.id = obj.value(QStringLiteral("id")).toString().trimmed();
        eq.name = obj.value(QStringLiteral("name")).toString().trimmed();
        eq.type = obj.value(QStringLiteral("type")).toString().trimmed();
        eq.bayId = obj.value(QStringLiteral("bayId")).toString().trimmed();
        eq.voltageLevelId = obj.value(QStringLiteral("voltageLevelId")).toString().trimmed();
        eq.stationId = obj.value(QStringLiteral("stationId")).toString().trimmed();
        eq.fromNode = obj.value(QStringLiteral("fromNode")).toString().trimmed();
        eq.toNode = obj.value(QStringLiteral("toNode")).toString().trimmed();
        eq.symbol = obj.value(QStringLiteral("symbol")).toString().trimmed();
        eq.statusPointNo = obj.value(QStringLiteral("statusPointNo")).toInt(0);
        eq.decorative = obj.value(QStringLiteral("decorative")).toBool(false);
        const QJsonObject layout = obj.value(QStringLiteral("layout")).toObject();
        eq.x = layout.value(QStringLiteral("x")).toInt(-99999);
        eq.y = layout.value(QStringLiteral("y")).toInt(-99999);
        eq.w = layout.value(QStringLiteral("w")).toInt(0);
        eq.h = layout.value(QStringLiteral("h")).toInt(0);
        eq.rot = layout.value(QStringLiteral("rot")).toInt(0);

        if (eq.id.isEmpty() || eq.name.isEmpty() || eq.type.isEmpty()) {
            if (error)
                *error = QStringLiteral("equipment.json 第 %1 个一次设备缺少 id/name/type").arg(index + 1);
            return false;
        }
        if (equipIds.contains(eq.id)) {
            if (error)
                *error = QStringLiteral("一次设备 ID 重复: %1").arg(eq.id);
            return false;
        }
        equipIds.insert(eq.id);

        if (eq.type == QLatin1String("transformer2w") || eq.type == QLatin1String("transformer3w")) {
            if (eq.symbol.isEmpty())
                eq.symbol = eq.type;
            eq.type = QStringLiteral("transformer");
        }
        if (!primaryTypes.contains(eq.type)) {
            if (error)
                *error = QStringLiteral("一次设备 %1 的类型 %2 不受支持").arg(eq.id, eq.type);
            return false;
        }
        if (!eq.bayId.isEmpty()) {
            const Bay *b = bay(eq.bayId);
            const Station *st = stationOfBay(eq.bayId);
            if (!b || !st) {
                if (error)
                    *error = QStringLiteral("一次设备 %1 的间隔不存在: %2").arg(eq.id, eq.bayId);
                return false;
            }
            if (eq.stationId.isEmpty())
                eq.stationId = st->id;
            if (eq.voltageLevelId.isEmpty())
                eq.voltageLevelId = b->voltageLevelId;
        }
        if (eq.stationId.isEmpty() || !station(eq.stationId)) {
            if (error)
                *error = QStringLiteral("一次设备 %1 所属站点不存在: %2").arg(eq.id, eq.stationId);
            return false;
        }
        if (eq.voltageLevelId.isEmpty()) {
            const Station *st = station(eq.stationId);
            if (st && !st->levels.isEmpty())
                eq.voltageLevelId = st->levels.first().id;
        }
        if (eq.symbol.isEmpty()) {
            static const QHash<QString, QString> defaults{
                {QStringLiteral("busbar"), QStringLiteral("busbar")},
                {QStringLiteral("breaker"), QStringLiteral("breaker")},
                {QStringLiteral("disconnector"), QStringLiteral("disconnector")},
                {QStringLiteral("earthSwitch"), QStringLiteral("earthSwitch")},
                {QStringLiteral("transformer"), QStringLiteral("transformer2w")},
                {QStringLiteral("line"), QStringLiteral("line")},
                {QStringLiteral("load"), QStringLiteral("load")}
            };
            eq.symbol = defaults.value(eq.type, QStringLiteral("custom"));
        }
        if (!symbolLibrary().contains(eq.symbol)) {
            m_errors.append(QStringLiteral("equipment.json: 设备 %1 图元 %2 不存在，已回落")
                                .arg(eq.id, eq.symbol));
            eq.symbol = QStringLiteral("custom");
        }
        if (!eq.fromNode.isEmpty() && !nodeIds.contains(eq.fromNode)) {
            if (error)
                *error = QStringLiteral("一次设备 %1 的 fromNode 未定义: %2").arg(eq.id, eq.fromNode);
            return false;
        }
        if (!eq.toNode.isEmpty() && !nodeIds.contains(eq.toNode)) {
            if (error)
                *error = QStringLiteral("一次设备 %1 的 toNode 未定义: %2").arg(eq.id, eq.toNode);
            return false;
        }
        if (eq.statusPointNo > 0 && m_points && !m_points->contains(eq.statusPointNo)) {
            m_errors.append(QStringLiteral("equipment.json: 设备 %1 的状态点 %2 不存在")
                                .arg(eq.id).arg(eq.statusPointNo));
            eq.statusPointNo = 0;
        }
        m_equipment.append(eq);
        ++index;
    }
    return true;
}

bool TopologyService::parseDevices(const QByteArray &content, QString *error)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(content, &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (error)
            *error = QStringLiteral("devices.json 第 %1 行: %2")
                         .arg(jsonLineOf(content, pe.offset), pe.errorString());
        return false;
    }
    if (!doc.isArray()) {
        if (error)
            *error = QStringLiteral("devices.json 根节点必须是数组");
        return false;
    }

    QSet<QString> deviceIds;
    int index = 0;
    for (const QJsonValue &value : doc.array()) {
        const QJsonObject obj = value.toObject();
        Device dev;
        dev.id = obj.value(QStringLiteral("id")).toString().trimmed();
        dev.name = obj.value(QStringLiteral("name")).toString().trimmed();
        dev.type = obj.value(QStringLiteral("type")).toString().trimmed();
        dev.stationId = obj.value(QStringLiteral("stationId")).toString().trimmed();
        dev.bayId = obj.value(QStringLiteral("bayId")).toString().trimmed();
        dev.model = obj.value(QStringLiteral("model")).toString();
        dev.vendor = obj.value(QStringLiteral("vendor")).toString();
        dev.symbol = obj.value(QStringLiteral("symbol")).toString().trimmed();
        const QJsonObject layout = obj.value(QStringLiteral("layout")).toObject();
        dev.x = layout.value(QStringLiteral("x")).toInt(-99999);
        dev.y = layout.value(QStringLiteral("y")).toInt(-99999);

        if (dev.id.isEmpty() || dev.name.isEmpty()) {
            if (error)
                *error = QStringLiteral("devices.json 第 %1 个装置缺少 id/name").arg(index + 1);
            return false;
        }
        if (deviceIds.contains(dev.id)) {
            if (error)
                *error = QStringLiteral("装置 ID 重复: %1").arg(dev.id);
            return false;
        }
        deviceIds.insert(dev.id);

        if (dev.type.isEmpty())
            dev.type = QStringLiteral("custom");
        if (!deviceTypes().contains(dev.type)) {
            if (error)
                *error = QStringLiteral("装置 %1 的类型 %2 不受支持").arg(dev.id, dev.type);
            return false;
        }
        if (dev.bayId.isEmpty()) {
            if (dev.stationId.isEmpty()) {
                if (error)
                    *error = QStringLiteral("装置 %1 缺少 stationId 或 bayId").arg(dev.id);
                return false;
            }
        } else {
            const Station *bayStation = stationOfBay(dev.bayId);
            if (!bayStation) {
                if (error)
                    *error = QStringLiteral("装置 %1 的间隔不存在: %2").arg(dev.id, dev.bayId);
                return false;
            }
            if (dev.stationId.isEmpty())
                dev.stationId = bayStation->id;
            else if (dev.stationId != bayStation->id) {
                if (error)
                    *error = QStringLiteral("装置 %1 的间隔 %2 不属于站点 %3")
                                 .arg(dev.id, dev.bayId, dev.stationId);
                return false;
            }
        }
        if (!station(dev.stationId)) {
            if (error)
                *error = QStringLiteral("装置 %1 所属站点不存在: %2").arg(dev.id, dev.stationId);
            return false;
        }
        if (dev.symbol.isEmpty())
            dev.symbol = defaultSymbolForDevice(dev.type);
        if (!symbolLibrary().contains(dev.symbol))
            dev.symbol = QStringLiteral("custom");

        if (m_inlineBindings) {
            QSet<QString> keys;
            for (const QJsonValue &bindingValue : obj.value(QStringLiteral("bindings")).toArray()) {
                const QJsonObject bo = bindingValue.toObject();
                Binding b;
                b.pointNo = bo.value(QStringLiteral("pointNo")).toInt();
                b.pointKind = bo.value(QStringLiteral("pointKind")).toString().toLower();
                b.ioa = bo.value(QStringLiteral("ioa")).toInt();
                b.iecType = bo.value(QStringLiteral("iecType")).toInt();
                b.label = bo.value(QStringLiteral("label")).toString();
                QString why;
                if (!normalizeBinding(&b.pointNo, &b.pointKind, &b.ioa, &b.iecType, m_points, &why)) {
                    m_errors.append(QStringLiteral("devices.json: 装置 %1 的绑定被忽略: %2")
                                        .arg(dev.id, why));
                    ++m_invalidBindings;
                    continue;
                }
                const QString key = bindingKey(b.ioa, b.iecType);
                if (keys.contains(key)) {
                    m_errors.append(QStringLiteral("devices.json: 装置 %1 的 IOA %2 类型 %3 重复绑定")
                                        .arg(dev.id).arg(b.ioa).arg(b.iecType));
                    ++m_invalidBindings;
                    continue;
                }
                // 与其他装置比对同一 IOA+类型
                bool duplicated = false;
                for (const Device &other : m_devices) {
                    if (other.id == dev.id)
                        continue;
                    for (const Binding &ob : other.bindings) {
                        if (bindingKey(ob.ioa, ob.iecType) == key)
                            duplicated = true;
                    }
                }
                if (duplicated) {
                    m_errors.append(QStringLiteral("devices.json: 装置 %1 的 IOA %2 类型 %3 已被其他装置绑定")
                                        .arg(dev.id).arg(b.ioa).arg(b.iecType));
                    ++m_invalidBindings;
                    continue;
                }
                keys.insert(key);
                dev.bindings.append(b);
            }
        }
        m_devices.append(dev);
        ++index;
    }
    return true;
}

bool TopologyService::parseBindings(const QByteArray &content, QString *error)
{
    Q_UNUSED(error);
    for (Device &dev : m_devices)
        dev.bindings.clear();
    m_invalidBindings = 0;

    QSet<QString> keys;
    const QStringList lines = QString::fromUtf8(content).split(QLatin1Char('\n'));
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i).trimmed();
        if (i == 0 && line.startsWith(QChar(0xFEFF)))
            line.remove(0, 1);
        if (line.isEmpty())
            continue;
        const QStringList fields = splitCsvLine(line);
        if (i == 0 && (fields.value(0) == QLatin1String("device_id")
                       || fields.value(0) == QLatin1String("deviceId")))
            continue;
        const QString where = QStringLiteral("bindings.csv 第 %1 行").arg(i + 1);
        if (fields.size() < 2) {
            m_errors.append(where + QStringLiteral(": 列数不足"));
            ++m_invalidBindings;
            continue;
        }
        const QString deviceId = fields.value(0);
        Device *dev = nullptr;
        for (Device &candidate : m_devices)
            if (candidate.id == deviceId)
                dev = &candidate;
        if (!dev) {
            m_errors.append(where + QStringLiteral(": 装置 %1 不存在").arg(deviceId));
            ++m_invalidBindings;
            continue;
        }
        Binding b;
        b.pointNo = fields.value(1).toInt();
        b.pointKind = fields.value(2).toLower();
        b.ioa = fields.value(3).toInt();
        b.iecType = fields.value(4).toInt();
        b.label = fields.value(5);
        QString why;
        if (!normalizeBinding(&b.pointNo, &b.pointKind, &b.ioa, &b.iecType, m_points, &why)) {
            m_errors.append(where + QStringLiteral(": ") + why);
            ++m_invalidBindings;
            continue;
        }
        const QString key = bindingKey(b.ioa, b.iecType);
        if (keys.contains(key)) {
            m_errors.append(where + QStringLiteral(": IOA %1 类型 %2 重复绑定")
                                .arg(b.ioa).arg(b.iecType));
            ++m_invalidBindings;
            continue;
        }
        keys.insert(key);
        dev->bindings.append(b);
    }
    return true;
}

bool TopologyService::writeDevices(QString *error) const
{
    QJsonArray array;
    for (const Device &dev : m_devices) {
        QJsonObject obj{
            {QStringLiteral("id"), dev.id},
            {QStringLiteral("name"), dev.name},
            {QStringLiteral("type"), dev.type},
            {QStringLiteral("stationId"), dev.stationId},
            {QStringLiteral("bayId"), dev.bayId},
            {QStringLiteral("model"), dev.model},
            {QStringLiteral("vendor"), dev.vendor},
            {QStringLiteral("symbol"), dev.symbol}
        };
        if (dev.x > -9999 && dev.y > -9999) {
            obj.insert(QStringLiteral("layout"), QJsonObject{
                {QStringLiteral("x"), dev.x},
                {QStringLiteral("y"), dev.y}
            });
        }
        array.append(obj);
    }
    const QByteArray data = QJsonDocument(array).toJson(QJsonDocument::Indented);
    return writeFileAtomic(QDir(m_dir).filePath(QStringLiteral("devices.json")), data, error);
}

bool TopologyService::writeBindings(QString *error) const
{
    QString csv = QStringLiteral("device_id,point_no,point_kind,ioa,iec_type,label\n");
    for (const Device &dev : m_devices) {
        for (const Binding &b : dev.bindings) {
            csv += QStringLiteral("%1,%2,%3,%4,%5,%6\n")
                       .arg(dev.id)
                       .arg(b.pointNo)
                       .arg(b.pointKind)
                       .arg(b.ioa)
                       .arg(b.iecType)
                       .arg(csvEscape(b.label));
        }
    }
    return writeFileAtomic(QDir(m_dir).filePath(QStringLiteral("bindings.csv")),
                           csv.toUtf8(), error);
}

QJsonObject TopologyService::summary() const
{
    int bayCount = 0;
    for (const Station &st : m_stations)
        bayCount += st.bays.size();
    int bindingCount = 0;
    for (const Device &dev : m_devices)
        bindingCount += dev.bindings.size();

    QJsonArray errorArray;
    for (int i = 0; i < m_errors.size() && i < 100; ++i)
        errorArray.append(m_errors.at(i));

    return QJsonObject{
        {QStringLiteral("stationCount"), m_stations.size()},
        {QStringLiteral("bayCount"), bayCount},
        {QStringLiteral("equipmentCount"), m_equipment.size()},
        {QStringLiteral("deviceCount"), m_devices.size()},
        {QStringLiteral("bindingCount"), bindingCount},
        {QStringLiteral("invalidBindingCount"), m_invalidBindings},
        {QStringLiteral("loaded"), m_loaded},
        {QStringLiteral("configDir"), m_dir},
        {QStringLiteral("lastError"), m_lastError},
        {QStringLiteral("errors"), errorArray}
    };
}

QJsonArray TopologyService::stationTree() const
{
    QJsonArray stations;
    for (const Station &st : m_stations) {
        QJsonArray levels;
        for (const VoltageLevel &lv : st.levels) {
            QJsonArray bays;
            for (const Bay &b : st.bays) {
                if (b.voltageLevelId != lv.id)
                    continue;
                int deviceCount = 0;
                for (const Device &dev : m_devices)
                    if (dev.bayId == b.id)
                        ++deviceCount;
                bays.append(QJsonObject{
                    {QStringLiteral("id"), b.id},
                    {QStringLiteral("name"), b.name},
                    {QStringLiteral("type"), b.type},
                    {QStringLiteral("order"), b.order},
                    {QStringLiteral("deviceCount"), deviceCount}
                });
            }
            levels.append(QJsonObject{
                {QStringLiteral("id"), lv.id},
                {QStringLiteral("name"), lv.name},
                {QStringLiteral("band"), lv.band},
                {QStringLiteral("bays"), bays}
            });
        }
        int deviceCount = 0;
        for (const Device &dev : m_devices)
            if (dev.stationId == st.id)
                ++deviceCount;
        stations.append(QJsonObject{
            {QStringLiteral("id"), st.id},
            {QStringLiteral("name"), st.name},
            {QStringLiteral("order"), st.order},
            {QStringLiteral("canvas"), QJsonObject{
                 {QStringLiteral("width"), st.width},
                 {QStringLiteral("height"), st.height}}},
            {QStringLiteral("deviceCount"), deviceCount},
            {QStringLiteral("voltageLevels"), levels}
        });
    }
    return stations;
}

QJsonObject TopologyService::stationDetail(const QString &stationId) const
{
    const Station *st = station(stationId);
    if (!st)
        return {};
    return layoutStation(*st);
}

QJsonObject TopologyService::stationState(const QString &stationId) const
{
    const Station *st = station(stationId);
    if (!st)
        return {};
    const QJsonObject global = computeState();
    const QJsonObject allEquipment = global.value(QStringLiteral("equipment")).toObject();
    const QJsonObject allNodes = global.value(QStringLiteral("nodes")).toObject();

    QJsonObject equipment;
    for (const Equipment &eq : m_equipment) {
        if (eq.stationId == st->id)
            equipment.insert(eq.id, allEquipment.value(eq.id));
    }
    QJsonObject nodes;
    for (const Node &node : m_nodes) {
        if (node.stationId == st->id)
            nodes.insert(node.id, allNodes.value(node.id));
    }
    QJsonObject devices;
    for (const Device &dev : m_devices) {
        if (dev.stationId == st->id)
            devices.insert(dev.id, deviceStateJson(dev));
    }
    return QJsonObject{
        {QStringLiteral("stationId"), st->id},
        {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs)},
        {QStringLiteral("equipment"), equipment},
        {QStringLiteral("nodes"), nodes},
        {QStringLiteral("devices"), devices}
    };
}

QJsonObject TopologyService::allStates() const
{
    QJsonObject stations;
    for (const Station &st : m_stations)
        stations.insert(st.id, stationState(st.id));
    return QJsonObject{
        {QStringLiteral("ts"), QDateTime::currentDateTime().toString(Qt::ISODateWithMs)},
        {QStringLiteral("stations"), stations}
    };
}

QJsonObject TopologyService::deviceStateJson(const Device &dev) const
{
    bool invalid = false;
    bool overLimit = false;
    for (const Binding &b : dev.bindings) {
        const PointValue value = m_realtime ? m_realtime->value(b.pointNo) : PointValue{};
        if (value.quality != QLatin1String("valid"))
            invalid = true;
        const PointDef def = m_points ? m_points->def(b.pointNo) : PointDef{};
        if (def.hasLimits) {
            if ((def.limitHH != 0 && value.value >= def.limitHH)
                    || (def.limitH != 0 && value.value >= def.limitH)
                    || (def.limitLL != 0 && value.value <= def.limitLL)
                    || (def.limitL != 0 && value.value <= def.limitL))
                overLimit = true;
        }
    }
    return QJsonObject{
        {QStringLiteral("invalid"), invalid},
        {QStringLiteral("overLimit"), overLimit}
    };
}

QJsonObject TopologyService::deviceJson(const Device &dev, bool detail) const
{
    QJsonObject obj{
        {QStringLiteral("id"), dev.id},
        {QStringLiteral("name"), dev.name},
        {QStringLiteral("type"), dev.type},
        {QStringLiteral("stationId"), dev.stationId},
        {QStringLiteral("bayId"), dev.bayId},
        {QStringLiteral("model"), dev.model},
        {QStringLiteral("vendor"), dev.vendor},
        {QStringLiteral("symbol"), dev.symbol},
        {QStringLiteral("bindingCount"), dev.bindings.size()}
    };
    if (dev.x > -9999 && dev.y > -9999) {
        obj.insert(QStringLiteral("layout"), QJsonObject{
            {QStringLiteral("x"), dev.x},
            {QStringLiteral("y"), dev.y}
        });
    }
    const QJsonObject state = deviceStateJson(dev);
    obj.insert(QStringLiteral("invalid"), state.value(QStringLiteral("invalid")));
    obj.insert(QStringLiteral("overLimit"), state.value(QStringLiteral("overLimit")));
    if (!detail)
        return obj;

    QJsonArray bindings;
    for (const Binding &b : dev.bindings) {
        const PointDef def = m_points ? m_points->def(b.pointNo) : PointDef{};
        const PointValue value = m_realtime ? m_realtime->value(b.pointNo) : PointValue{};
        const bool invalid = value.quality != QLatin1String("valid");
        bool overLimit = false;
        if (def.hasLimits) {
            if ((def.limitHH != 0 && value.value >= def.limitHH)
                    || (def.limitH != 0 && value.value >= def.limitH)
                    || (def.limitLL != 0 && value.value <= def.limitLL)
                    || (def.limitL != 0 && value.value <= def.limitL))
                overLimit = true;
        }
        QJsonObject bo{
            {QStringLiteral("pointNo"), b.pointNo},
            {QStringLiteral("pointKind"), b.pointKind},
            {QStringLiteral("ioa"), b.ioa},
            {QStringLiteral("iecType"), b.iecType},
            {QStringLiteral("label"), b.label},
            {QStringLiteral("pointName"), def.name},
            {QStringLiteral("pointType"), def.type},
            {QStringLiteral("unit"), def.unit},
            {QStringLiteral("value"), value.value},
            {QStringLiteral("raw"), value.raw},
            {QStringLiteral("quality"), value.quality.isEmpty()
                 ? QStringLiteral("not_init") : value.quality},
            {QStringLiteral("timestamp"), value.timestamp},
            {QStringLiteral("invalid"), invalid},
            {QStringLiteral("overLimit"), overLimit}
        };
        if (def.hasLimits) {
            bo.insert(QStringLiteral("limited"), true);
            bo.insert(QStringLiteral("limitHH"), def.limitHH);
            bo.insert(QStringLiteral("limitH"), def.limitH);
            bo.insert(QStringLiteral("limitL"), def.limitL);
            bo.insert(QStringLiteral("limitLL"), def.limitLL);
        }
        bindings.append(bo);
    }
    obj.insert(QStringLiteral("bindings"), bindings);
    return obj;
}

QJsonArray TopologyService::devicesJson(const QString &stationId, const QString &bayId) const
{
    QJsonArray devices;
    for (const Device &dev : m_devices) {
        if (!stationId.isEmpty() && dev.stationId != stationId)
            continue;
        if (!bayId.isEmpty() && dev.bayId != bayId)
            continue;
        devices.append(deviceJson(dev, false));
    }
    return devices;
}

QJsonObject TopologyService::deviceDetail(const QString &deviceId) const
{
    const Device *dev = device(deviceId);
    if (!dev)
        return {};
    return deviceJson(*dev, true);
}

QJsonArray TopologyService::bindingsJson() const
{
    QJsonArray array;
    for (const Device &dev : m_devices) {
        for (const Binding &b : dev.bindings) {
            array.append(QJsonObject{
                {QStringLiteral("deviceId"), dev.id},
                {QStringLiteral("pointNo"), b.pointNo},
                {QStringLiteral("pointKind"), b.pointKind},
                {QStringLiteral("ioa"), b.ioa},
                {QStringLiteral("iecType"), b.iecType},
                {QStringLiteral("label"), b.label}
            });
        }
    }
    return array;
}

bool TopologyService::validateDevice(const Device &dev, QString *error) const
{
    static const QRegularExpression idPattern(QStringLiteral("^[A-Za-z0-9_.-]{1,64}$"));
    if (!idPattern.match(dev.id).hasMatch()) {
        if (error)
            *error = QStringLiteral("装置 ID 不合法: %1").arg(dev.id);
        return false;
    }
    if (dev.name.isEmpty()) {
        if (error)
            *error = QStringLiteral("装置名称不能为空");
        return false;
    }
    if (!deviceTypes().contains(dev.type)) {
        if (error)
            *error = QStringLiteral("装置类型不受支持: %1").arg(dev.type);
        return false;
    }
    const Station *st = station(dev.stationId);
    if (!st) {
        if (error)
            *error = QStringLiteral("装置所属站点不存在: %1").arg(dev.stationId);
        return false;
    }
    if (!dev.bayId.isEmpty()) {
        const Bay *b = bay(dev.bayId);
        if (!b) {
            if (error)
                *error = QStringLiteral("装置所属间隔不存在: %1").arg(dev.bayId);
            return false;
        }
        const Station *bayStation = stationOfBay(dev.bayId);
        if (!bayStation || bayStation->id != st->id) {
            if (error)
                *error = QStringLiteral("间隔 %1 不属于站点 %2").arg(dev.bayId, st->id);
            return false;
        }
    }
    if (!symbolLibrary().contains(dev.symbol)) {
        if (error)
            *error = QStringLiteral("装置图元不存在: %1").arg(dev.symbol);
        return false;
    }
    if (dev.x > -9999 && dev.y > -9999) {
        if (dev.x < 0 || dev.y < 0 || dev.x > st->width - 20 || dev.y > st->height - 20) {
            if (error)
                *error = QStringLiteral("装置坐标越界: (%1,%2)，画布 %3x%4")
                             .arg(dev.x).arg(dev.y).arg(st->width).arg(st->height);
            return false;
        }
    }

    QSet<QString> keys;
    for (const Binding &b : dev.bindings) {
        int pointNo = b.pointNo;
        QString pointKind = b.pointKind;
        int ioa = b.ioa;
        int iecType = b.iecType;
        QString why;
        if (!normalizeBinding(&pointNo, &pointKind, &ioa, &iecType, m_points, &why)) {
            if (error)
                *error = QStringLiteral("装置 %1: %2").arg(dev.id, why);
            return false;
        }
        const QString key = bindingKey(ioa, iecType);
        if (keys.contains(key)) {
            if (error)
                *error = QStringLiteral("装置 %1 内 IOA %2 类型 %3 重复绑定")
                             .arg(dev.id).arg(ioa).arg(iecType);
            return false;
        }
        keys.insert(key);
    }
    for (const Device &other : m_devices) {
        if (other.id == dev.id)
            continue;
        for (const Binding &b : other.bindings) {
            if (keys.contains(bindingKey(b.ioa, b.iecType))) {
                if (error)
                    *error = QStringLiteral("IOA %1 类型 %2 已被装置 %3 绑定")
                                 .arg(b.ioa).arg(b.iecType).arg(other.id);
                return false;
            }
        }
    }
    return true;
}

bool TopologyService::upsertDevice(const QJsonObject &body, bool create, QString *error)
{
    QString id = body.value(QStringLiteral("id")).toString().trimmed();
    if (create && id.isEmpty())
        id = QStringLiteral("dev-") + QUuid::createUuid().toString(QUuid::WithoutBraces).left(8);
    const Device *existing = device(id);
    if (create && existing) {
        if (error)
            *error = QStringLiteral("装置 ID 已存在: %1").arg(id);
        return false;
    }
    if (!create && !existing) {
        if (error)
            *error = QStringLiteral("装置不存在: %1").arg(id);
        return false;
    }

    Device dev = existing ? *existing : Device{};
    dev.id = id;
    if (body.contains(QStringLiteral("name")))
        dev.name = body.value(QStringLiteral("name")).toString().trimmed();
    if (body.contains(QStringLiteral("type")))
        dev.type = body.value(QStringLiteral("type")).toString().trimmed().toLower();
    if (body.contains(QStringLiteral("stationId")))
        dev.stationId = body.value(QStringLiteral("stationId")).toString().trimmed();
    if (body.contains(QStringLiteral("bayId")))
        dev.bayId = body.value(QStringLiteral("bayId")).toString().trimmed();
    if (body.contains(QStringLiteral("model")))
        dev.model = body.value(QStringLiteral("model")).toString();
    if (body.contains(QStringLiteral("vendor")))
        dev.vendor = body.value(QStringLiteral("vendor")).toString();
    if (body.contains(QStringLiteral("symbol")))
        dev.symbol = body.value(QStringLiteral("symbol")).toString().trimmed();
    const QJsonObject layout = body.value(QStringLiteral("layout")).toObject();
    if (layout.contains(QStringLiteral("x")))
        dev.x = layout.value(QStringLiteral("x")).toInt();
    if (layout.contains(QStringLiteral("y")))
        dev.y = layout.value(QStringLiteral("y")).toInt();

    if (dev.type.isEmpty())
        dev.type = QStringLiteral("custom");
    if (dev.stationId.isEmpty() && !dev.bayId.isEmpty()) {
        const Station *bayStation = stationOfBay(dev.bayId);
        if (bayStation)
            dev.stationId = bayStation->id;
    }
    if (dev.symbol.isEmpty())
        dev.symbol = defaultSymbolForDevice(dev.type);

    if (body.contains(QStringLiteral("bindings"))) {
        QVector<Binding> parsed;
        QSet<QString> keys;
        for (const Device &other : m_devices) {
            if (other.id == dev.id)
                continue;
            for (const Binding &b : other.bindings)
                keys.insert(bindingKey(b.ioa, b.iecType));
        }
        for (const QJsonValue &value : body.value(QStringLiteral("bindings")).toArray()) {
            const QJsonObject bo = value.toObject();
            Binding b;
            b.pointNo = bo.value(QStringLiteral("pointNo")).toInt();
            b.pointKind = bo.value(QStringLiteral("pointKind")).toString().toLower();
            b.ioa = bo.value(QStringLiteral("ioa")).toInt();
            b.iecType = bo.value(QStringLiteral("iecType")).toInt();
            b.label = bo.value(QStringLiteral("label")).toString();
            QString why;
            if (!normalizeBinding(&b.pointNo, &b.pointKind, &b.ioa, &b.iecType, m_points, &why)) {
                if (error)
                    *error = why;
                return false;
            }
            const QString key = bindingKey(b.ioa, b.iecType);
            if (keys.contains(key)) {
                if (error)
                    *error = QStringLiteral("IOA %1 类型 %2 重复绑定").arg(b.ioa).arg(b.iecType);
                return false;
            }
            keys.insert(key);
            parsed.append(b);
        }
        dev.bindings = parsed;
    }

    QString verr;
    if (!validateDevice(dev, &verr)) {
        if (error)
            *error = verr;
        return false;
    }

    const QVector<Device> backup = m_devices;
    if (create) {
        m_devices.append(dev);
    } else {
        for (Device &candidate : m_devices) {
            if (candidate.id == dev.id) {
                candidate = dev;
                break;
            }
        }
    }
    QString werr;
    if (!writeDevices(&werr) || !writeBindings(&werr)) {
        m_devices = backup;
        if (error)
            *error = werr;
        return false;
    }
    markChanged();
    return true;
}

bool TopologyService::removeDevice(const QString &deviceId, QString *error)
{
    int index = -1;
    for (int i = 0; i < m_devices.size(); ++i) {
        if (m_devices.at(i).id == deviceId) {
            index = i;
            break;
        }
    }
    if (index < 0) {
        if (error)
            *error = QStringLiteral("装置不存在: %1").arg(deviceId);
        return false;
    }
    const QVector<Device> backup = m_devices;
    m_devices.removeAt(index);
    QString werr;
    if (!writeDevices(&werr) || !writeBindings(&werr)) {
        m_devices = backup;
        if (error)
            *error = werr;
        return false;
    }
    markChanged();
    return true;
}

bool TopologyService::saveBindings(const QJsonArray &bindings, QString *error)
{
    QHash<QString, QVector<Binding>> perDevice;
    QSet<QString> touched;
    QSet<QString> keys;

    for (const Device &dev : m_devices) {
        if (touched.contains(dev.id))
            continue;
        for (const Binding &b : dev.bindings)
            keys.insert(bindingKey(b.ioa, b.iecType));
        // 先占位，稍后如果该装置出现在请求中会整体替换
        touched.insert(dev.id);
    }

    QSet<QString> replaced;
    for (const QJsonValue &value : bindings) {
        const QJsonObject bo = value.toObject();
        const QString deviceId = bo.value(QStringLiteral("deviceId")).toString().trimmed();
        if (deviceId.isEmpty()) {
            if (error)
                *error = QStringLiteral("绑定缺少 deviceId");
            return false;
        }
        if (!device(deviceId)) {
            if (error)
                *error = QStringLiteral("绑定所属装置不存在: %1").arg(deviceId);
            return false;
        }
        Binding b;
        b.pointNo = bo.value(QStringLiteral("pointNo")).toInt();
        b.pointKind = bo.value(QStringLiteral("pointKind")).toString().toLower();
        b.ioa = bo.value(QStringLiteral("ioa")).toInt();
        b.iecType = bo.value(QStringLiteral("iecType")).toInt();
        b.label = bo.value(QStringLiteral("label")).toString();
        QString why;
        if (!normalizeBinding(&b.pointNo, &b.pointKind, &b.ioa, &b.iecType, m_points, &why)) {
            if (error)
                *error = QStringLiteral("装置 %1: %2").arg(deviceId, why);
            return false;
        }
        if (!replaced.contains(deviceId)) {
            // 首次出现该装置时，先释放它原有绑定占用的 IOA
            const Device *dev = device(deviceId);
            if (dev) {
                for (const Binding &old : dev->bindings)
                    keys.remove(bindingKey(old.ioa, old.iecType));
            }
            replaced.insert(deviceId);
        }
        const QString key = bindingKey(b.ioa, b.iecType);
        if (keys.contains(key)) {
            if (error)
                *error = QStringLiteral("IOA %1 类型 %2 重复绑定").arg(b.ioa).arg(b.iecType);
            return false;
        }
        keys.insert(key);
        perDevice[deviceId].append(b);
    }

    const QVector<Device> backup = m_devices;
    for (Device &dev : m_devices) {
        if (replaced.contains(dev.id))
            dev.bindings = perDevice.value(dev.id);
    }
    QString werr;
    if (!writeDevices(&werr) || !writeBindings(&werr)) {
        m_devices = backup;
        if (error)
            *error = werr;
        return false;
    }
    markChanged();
    return true;
}

QJsonObject TopologyService::computeState() const
{
    QHash<QString, int> index;
    QVector<int> parent;
    const auto addNode = [&](const QString &id) {
        if (id.isEmpty() || index.contains(id))
            return;
        index.insert(id, parent.size());
        parent.append(parent.size());
    };
    for (const Node &node : m_nodes)
        addNode(node.id);
    for (const Equipment &eq : m_equipment) {
        addNode(eq.fromNode);
        addNode(eq.toNode);
    }

    std::function<int(int)> find = [&](int x) {
        while (parent.at(x) != x) {
            parent[x] = parent.at(parent.at(x));
            x = parent.at(x);
        }
        return x;
    };
    const auto unite = [&](const QString &a, const QString &b) {
        if (a.isEmpty() || b.isEmpty() || a == b)
            return;
        const int ra = find(index.value(a));
        const int rb = find(index.value(b));
        if (ra != rb)
            parent[ra] = rb;
    };

    QHash<QString, QJsonObject> states;
    for (const Equipment &eq : m_equipment) {
        bool closed = true;
        bool invalid = false;
        QString quality;
        if (eq.type == QLatin1String("breaker") || eq.type == QLatin1String("disconnector")) {
            if (eq.statusPointNo > 0) {
                const PointValue value = m_realtime ? m_realtime->value(eq.statusPointNo) : PointValue{};
                quality = value.quality.isEmpty() ? QStringLiteral("not_init") : value.quality;
                invalid = value.quality != QLatin1String("valid");
                closed = !invalid && value.value > 0.5;
            }
        }
        bool conducts = true;
        if (eq.type == QLatin1String("breaker") || eq.type == QLatin1String("disconnector"))
            conducts = closed;
        else if (eq.type == QLatin1String("earthSwitch"))
            conducts = false;
        if (eq.decorative)
            conducts = false;
        if (conducts && !eq.fromNode.isEmpty() && !eq.toNode.isEmpty())
            unite(eq.fromNode, eq.toNode);

        states.insert(eq.id, QJsonObject{
            {QStringLiteral("closed"), closed},
            {QStringLiteral("invalid"), invalid},
            {QStringLiteral("quality"), quality},
            {QStringLiteral("energized"), false}
        });
    }

    QSet<int> sourceRoots;
    for (const Node &node : m_nodes) {
        if (node.source && index.contains(node.id))
            sourceRoots.insert(find(index.value(node.id)));
    }

    QHash<QString, bool> nodeEnergized;
    QJsonObject nodes;
    for (const Node &node : m_nodes) {
        if (!index.contains(node.id))
            continue;
        const bool energized = sourceRoots.contains(find(index.value(node.id)));
        nodeEnergized.insert(node.id, energized);
        nodes.insert(node.id, energized);
    }
    for (const Equipment &eq : m_equipment) {
        QJsonObject state = states.value(eq.id);
        bool energized = false;
        if (!eq.fromNode.isEmpty())
            energized = nodeEnergized.value(eq.fromNode, false);
        if (!eq.toNode.isEmpty())
            energized = energized || nodeEnergized.value(eq.toNode, false);
        state.insert(QStringLiteral("energized"), energized);
        states.insert(eq.id, state);
    }

    QJsonObject equipment;
    for (auto it = states.constBegin(); it != states.constEnd(); ++it)
        equipment.insert(it.key(), it.value());
    return QJsonObject{
        {QStringLiteral("equipment"), equipment},
        {QStringLiteral("nodes"), nodes}
    };
}

QJsonObject TopologyService::layoutStation(const Station &st) const
{
    const QJsonObject globalState = computeState();
    const QJsonObject equipmentStates = globalState.value(QStringLiteral("equipment")).toObject();
    const QJsonObject nodeStates = globalState.value(QStringLiteral("nodes")).toObject();

    QVector<const VoltageLevel *> levels;
    for (const VoltageLevel &lv : st.levels)
        levels.append(&lv);
    std::sort(levels.begin(), levels.end(), [](const VoltageLevel *a, const VoltageLevel *b) {
        if (a->band != b->band)
            return a->band < b->band;
        return a->id < b->id;
    });
    QHash<QString, int> levelIndex;
    for (int i = 0; i < levels.size(); ++i)
        levelIndex.insert(levels.at(i)->id, i);

    const int topMargin = 34;
    const int bottomMargin = 100;
    const int usableHeight = qMax(240, st.height - topMargin - bottomMargin);
    const int bandHeight = qMax(170, usableHeight / qMax(1, levels.size()));

    struct Placed
    {
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };
    QHash<QString, Placed> positions;
    QHash<QString, int> busCountOfLevel;

    // 1) 母线：按电压等级条带水平贯穿
    for (const Equipment &eq : m_equipment) {
        if (eq.stationId != st.id || eq.type != QLatin1String("busbar"))
            continue;
        const int idx = levelIndex.value(eq.voltageLevelId, 0);
        const int ordinal = busCountOfLevel.value(eq.voltageLevelId, 0);
        busCountOfLevel.insert(eq.voltageLevelId, ordinal + 1);
        Placed p;
        p.x = 70;
        p.y = topMargin + idx * bandHeight + 24 + ordinal * 18;
        p.w = eq.w > 0 ? eq.w : st.width - 140;
        p.h = eq.h > 0 ? eq.h : 8;
        if (eq.x > -9999 && eq.y > -9999) {
            p.x = eq.x;
            p.y = eq.y;
        }
        positions.insert(eq.id, p);
    }

    // 2) 间隔内一次设备：按 Bay.order 从左到右，纵向链自上而下
    for (int li = 0; li < levels.size(); ++li) {
        const VoltageLevel *lv = levels.at(li);
        const int levelTop = topMargin + li * bandHeight;
        QVector<const Bay *> bays;
        for (const Bay &b : st.bays) {
            if (b.voltageLevelId == lv->id)
                bays.append(&b);
        }
        std::sort(bays.begin(), bays.end(), [](const Bay *a, const Bay *b) {
            if (a->order != b->order)
                return a->order < b->order;
            return a->id < b->id;
        });
        const int left = 90;
        const int rightRail = 220;
        const int usableWidth = qMax(240, st.width - left - rightRail);
        const int columnWidth = usableWidth / qMax(1, bays.size());
        const int chainTop = levelTop + 26 + busCountOfLevel.value(lv->id, 0) * 18 + 40;

        for (int bi = 0; bi < bays.size(); ++bi) {
            const Bay *b = bays.at(bi);
            const double centerX = left + (bi + 0.5) * columnWidth;
            QVector<const Equipment *> items;
            for (const Equipment &eq : m_equipment) {
                if (eq.stationId != st.id || eq.bayId != b->id || eq.type == QLatin1String("busbar"))
                    continue;
                items.append(&eq);
            }
            std::sort(items.begin(), items.end(), [](const Equipment *a, const Equipment *b) {
                const int pa = equipmentPriority(a->type);
                const int pb = equipmentPriority(b->type);
                if (pa != pb)
                    return pa < pb;
                return a->id < b->id;
            });
            int row = 0;
            for (const Equipment *eq : items) {
                const Size size = defaultEquipmentSize(eq->type, eq->symbol);
                Placed p;
                p.w = eq->w > 0 ? eq->w : size.w;
                p.h = eq->h > 0 ? eq->h : size.h;
                p.x = static_cast<int>(centerX - p.w / 2.0);
                p.y = chainTop + row * 58;
                if (eq->x > -9999 && eq->y > -9999) {
                    p.x = eq->x;
                    p.y = eq->y;
                }
                positions.insert(eq->id, p);
                ++row;
            }
        }
    }

    // 3) 二次装置：间隔右侧装置栏，站级装置在画布底部
    QHash<QString, int> bayDeviceIndex;
    int stationDeviceIndex = 0;
    for (const Device &dev : m_devices) {
        if (dev.stationId != st.id)
            continue;
        Placed p{0, 0, 64, 44};
        if (dev.x > -9999 && dev.y > -9999) {
            p.x = dev.x;
            p.y = dev.y;
        } else if (!dev.bayId.isEmpty()) {
            const Bay *b = bay(dev.bayId);
            const int idx = b ? levelIndex.value(b->voltageLevelId, 0) : 0;
            const int row = bayDeviceIndex.value(dev.bayId, 0);
            bayDeviceIndex.insert(dev.bayId, row + 1);
            p.x = st.width - 196;
            p.y = topMargin + idx * bandHeight + 88 + row * 62;
        } else {
            p.x = 100 + (stationDeviceIndex % 10) * 96;
            p.y = st.height - 64;
            ++stationDeviceIndex;
        }
        p.x = qBound(4, p.x, qMax(4, st.width - p.w - 4));
        p.y = qBound(4, p.y, qMax(4, st.height - p.h - 4));
        positions.insert(dev.id, p);
    }

    // 4) 一次设备输出
    QJsonArray equipmentArray;
    for (const Equipment &eq : m_equipment) {
        if (eq.stationId != st.id)
            continue;
        const Placed p = positions.value(eq.id);
        if (p.w <= 0)
            continue;
        const QJsonObject state = equipmentStates.value(eq.id).toObject();
        equipmentArray.append(QJsonObject{
            {QStringLiteral("id"), eq.id},
            {QStringLiteral("name"), eq.name},
            {QStringLiteral("type"), eq.type},
            {QStringLiteral("symbol"), eq.symbol},
            {QStringLiteral("bayId"), eq.bayId},
            {QStringLiteral("voltageLevelId"), eq.voltageLevelId},
            {QStringLiteral("fromNode"), eq.fromNode},
            {QStringLiteral("toNode"), eq.toNode},
            {QStringLiteral("statusPointNo"), eq.statusPointNo},
            {QStringLiteral("x"), p.x},
            {QStringLiteral("y"), p.y},
            {QStringLiteral("w"), p.w},
            {QStringLiteral("h"), p.h},
            {QStringLiteral("rot"), eq.rot},
            {QStringLiteral("decorative"), eq.decorative},
            {QStringLiteral("closed"), state.value(QStringLiteral("closed")).toBool(true)},
            {QStringLiteral("energized"), state.value(QStringLiteral("energized")).toBool(false)},
            {QStringLiteral("invalid"), state.value(QStringLiteral("invalid")).toBool(false)},
            {QStringLiteral("quality"), state.value(QStringLiteral("quality")).toString()}
        });
    }

    // 5) 连接线：按电气节点把设备与母线/相邻设备连起来
    QHash<QString, bool> nodeInStation;
    for (const Node &node : m_nodes)
        nodeInStation.insert(node.id, node.stationId == st.id);

    struct Attachment
    {
        QString equipmentId;
        bool from = true;
    };
    QHash<QString, QVector<Attachment>> attachments;
    QHash<QString, QString> equipmentType;
    for (const Equipment &eq : m_equipment) {
        if (eq.stationId != st.id)
            continue;
        equipmentType.insert(eq.id, eq.type);
        if (!eq.fromNode.isEmpty() && nodeInStation.value(eq.fromNode, false))
            attachments[eq.fromNode].append({eq.id, true});
        if (!eq.toNode.isEmpty() && eq.toNode != eq.fromNode && nodeInStation.value(eq.toNode, false))
            attachments[eq.toNode].append({eq.id, false});
    }

    QJsonArray wireArray;
    const auto appendWire = [&](const QString &node, double x1, double y1,
                                double x2, double y2, bool energized) {
        wireArray.append(QJsonObject{
            {QStringLiteral("node"), node},
            {QStringLiteral("x1"), x1},
            {QStringLiteral("y1"), y1},
            {QStringLiteral("x2"), x2},
            {QStringLiteral("y2"), y2},
            {QStringLiteral("energized"), energized}
        });
    };

    for (auto it = attachments.constBegin(); it != attachments.constEnd(); ++it) {
        const QString node = it.key();
        const QVector<Attachment> list = it.value();
        const bool energized = nodeStates.value(node).toBool(false);

        QString busId;
        for (const Attachment &att : list) {
            if (equipmentType.value(att.equipmentId) == QLatin1String("busbar")) {
                busId = att.equipmentId;
                break;
            }
        }
        if (!busId.isEmpty()) {
            const Placed bus = positions.value(busId);
            for (const Attachment &att : list) {
                if (att.equipmentId == busId)
                    continue;
                const Placed p = positions.value(att.equipmentId);
                if (p.w <= 0)
                    continue;
                const double cx = p.x + p.w / 2.0;
                double x1 = cx;
                double y1 = p.y;
                double y2 = bus.y + bus.h;
                if (p.y > bus.y) {
                    y1 = p.y;
                    y2 = bus.y + bus.h;
                } else {
                    y1 = p.y + p.h;
                    y2 = bus.y;
                }
                x1 = qBound(bus.x + 4.0, cx, bus.x + bus.w - 4.0);
                appendWire(node, x1, y1, x1, y2, energized);
            }
        } else if (list.size() >= 2) {
            QVector<QPair<double, const Attachment *>> sorted;
            for (const Attachment &att : list) {
                const Placed p = positions.value(att.equipmentId);
                sorted.append({p.y + p.h / 2.0, &att});
            }
            std::sort(sorted.begin(), sorted.end(), [](const auto &a, const auto &b) {
                return a.first < b.first;
            });
            for (int i = 0; i + 1 < sorted.size(); ++i) {
                const Placed upper = positions.value(sorted.at(i).second->equipmentId);
                const Placed lower = positions.value(sorted.at(i + 1).second->equipmentId);
                if (upper.w <= 0 || lower.w <= 0)
                    continue;
                appendWire(node,
                           upper.x + upper.w / 2.0, upper.y + upper.h,
                           lower.x + lower.w / 2.0, lower.y, energized);
            }
        } else if (list.size() == 1) {
            const Placed p = positions.value(list.first().equipmentId);
            if (p.w > 0) {
                bool source = false;
                for (const Node &node2 : m_nodes) {
                    if (node2.id == node)
                        source = node2.source;
                }
                const double cx = p.x + p.w / 2.0;
                if (source)
                    appendWire(node, cx, p.y, cx, qMax(6.0, p.y - 26.0), energized);
                else
                    appendWire(node, cx, p.y + p.h, cx, p.y + p.h + 18.0, energized);
            }
        }
    }

    // 6) 二次装置输出
    QJsonArray deviceArray;
    for (const Device &dev : m_devices) {
        if (dev.stationId != st.id)
            continue;
        const Placed p = positions.value(dev.id);
        const QJsonObject state = deviceStateJson(dev);
        deviceArray.append(QJsonObject{
            {QStringLiteral("id"), dev.id},
            {QStringLiteral("name"), dev.name},
            {QStringLiteral("type"), dev.type},
            {QStringLiteral("symbol"), dev.symbol},
            {QStringLiteral("stationId"), dev.stationId},
            {QStringLiteral("bayId"), dev.bayId},
            {QStringLiteral("model"), dev.model},
            {QStringLiteral("vendor"), dev.vendor},
            {QStringLiteral("x"), p.x},
            {QStringLiteral("y"), p.y},
            {QStringLiteral("w"), p.w},
            {QStringLiteral("h"), p.h},
            {QStringLiteral("bindingCount"), dev.bindings.size()},
            {QStringLiteral("invalid"), state.value(QStringLiteral("invalid")).toBool(false)},
            {QStringLiteral("overLimit"), state.value(QStringLiteral("overLimit")).toBool(false)}
        });
    }

    QJsonArray levelArray;
    for (int i = 0; i < levels.size(); ++i) {
        levelArray.append(QJsonObject{
            {QStringLiteral("id"), levels.at(i)->id},
            {QStringLiteral("name"), levels.at(i)->name},
            {QStringLiteral("band"), levels.at(i)->band},
            {QStringLiteral("y"), topMargin + i * bandHeight},
            {QStringLiteral("height"), bandHeight}
        });
    }
    QJsonArray bayArray;
    for (const Bay &b : st.bays) {
        bayArray.append(QJsonObject{
            {QStringLiteral("id"), b.id},
            {QStringLiteral("name"), b.name},
            {QStringLiteral("type"), b.type},
            {QStringLiteral("voltageLevelId"), b.voltageLevelId},
            {QStringLiteral("order"), b.order}
        });
    }

    return QJsonObject{
        {QStringLiteral("id"), st.id},
        {QStringLiteral("name"), st.name},
        {QStringLiteral("canvas"), QJsonObject{
             {QStringLiteral("width"), st.width},
             {QStringLiteral("height"), st.height}}},
        {QStringLiteral("voltageLevels"), levelArray},
        {QStringLiteral("bays"), bayArray},
        {QStringLiteral("equipment"), equipmentArray},
        {QStringLiteral("wires"), wireArray},
        {QStringLiteral("devices"), deviceArray}
    };
}
