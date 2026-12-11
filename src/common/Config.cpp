#include "Config.h"

#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QJsonDocument>
#include <QDebug>

namespace {
QJsonObject subObject(const QJsonObject &root, const QString &key)
{
    return root.value(key).toObject();
}
}

AppConfig &AppConfig::instance()
{
    static AppConfig cfg;
    return cfg;
}

bool AppConfig::load(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法打开配置文件: %1").arg(path);
        return false;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("配置文件格式错误: %1").arg(pe.errorString());
        return false;
    }
    m_root = doc.object();
    m_configDir = QFileInfo(path).absolutePath();
    return true;
}

QString AppConfig::httpHost() const
{
    return subObject(m_root, QStringLiteral("http")).value(QStringLiteral("host")).toString(QStringLiteral("0.0.0.0"));
}

quint16 AppConfig::httpPort() const
{
    return static_cast<quint16>(subObject(m_root, QStringLiteral("http")).value(QStringLiteral("port")).toInt(18080));
}

quint16 AppConfig::wsPort() const
{
    return static_cast<quint16>(subObject(m_root, QStringLiteral("ws")).value(QStringLiteral("port")).toInt(18081));
}

QString AppConfig::webDir() const
{
    return subObject(m_root, QStringLiteral("web")).value(QStringLiteral("dir")).toString(QStringLiteral("web/dist"));
}

QString AppConfig::dbPath() const
{
    return subObject(m_root, QStringLiteral("db")).value(QStringLiteral("path")).toString(QStringLiteral("data/psst.db"));
}

int AppConfig::historyDays() const
{
    return subObject(m_root, QStringLiteral("db")).value(QStringLiteral("historyDays")).toInt(30);
}

int AppConfig::defaultPeriodMs() const
{
    return subObject(m_root, QStringLiteral("collect")).value(QStringLiteral("defaultPeriodMs")).toInt(1000);
}

int AppConfig::historyPeriodMs() const
{
    return subObject(m_root, QStringLiteral("collect")).value(QStringLiteral("historyPeriodMs")).toInt(5000);
}

QString AppConfig::logDir() const
{
    return subObject(m_root, QStringLiteral("log")).value(QStringLiteral("dir")).toString(QStringLiteral("logs"));
}

QString AppConfig::logLevel() const
{
    return subObject(m_root, QStringLiteral("log")).value(QStringLiteral("level")).toString(QStringLiteral("info"));
}

QString AppConfig::configDir() const
{
    return m_configDir;
}

int AppConfig::modbusSlavePort() const
{
    return subObject(m_root, QStringLiteral("sim")).value(QStringLiteral("modbusSlavePort")).toInt(15020);
}
