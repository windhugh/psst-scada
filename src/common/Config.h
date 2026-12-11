#pragma once

#include <QObject>
#include <QJsonObject>
#include <QString>

// 全局配置（config/app.json），只读
class AppConfig : public QObject
{
    Q_OBJECT
public:
    static AppConfig &instance();

    bool load(const QString &path, QString *error = nullptr);

    QString httpHost() const;
    quint16 httpPort() const;
    quint16 wsPort() const;
    QString webDir() const;
    QString dbPath() const;
    int historyDays() const;
    int defaultPeriodMs() const;
    int historyPeriodMs() const;
    QString logDir() const;
    QString logLevel() const;
    QString configDir() const;
    int modbusSlavePort() const;

    QJsonObject raw() const { return m_root; }

private:
    AppConfig() = default;
    QJsonObject m_root;
    QString m_configDir;
};
