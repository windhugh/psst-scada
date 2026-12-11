#pragma once

#include <QString>
#include <QFile>
#include <QTextStream>
#include <QMutex>
#include <QDateTime>

// 轻量日志：控制台 + logs/psst.log
class Logger
{
public:
    static Logger &instance();

    void open(const QString &dir);
    void write(const char *level, const QString &message);

private:
    Logger() = default;
    QFile m_file;
    QMutex m_mutex;
};

#define PSST_LOG_INFO(msg)  Logger::instance().write("INFO",  msg)
#define PSST_LOG_WARN(msg)  Logger::instance().write("WARN",  msg)
#define PSST_LOG_ERROR(msg) Logger::instance().write("ERROR", msg)
