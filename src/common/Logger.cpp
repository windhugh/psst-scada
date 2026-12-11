#include "Logger.h"

#include <QDir>
#include <QDebug>

Logger &Logger::instance()
{
    static Logger logger;
    return logger;
}

void Logger::open(const QString &dir)
{
    QMutexLocker lock(&m_mutex);
    QDir().mkpath(dir);
    m_file.setFileName(QDir(dir).filePath(QStringLiteral("psst.log")));
    m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
}

void Logger::write(const char *level, const QString &message)
{
    const QString line = QStringLiteral("%1 [%2] %3")
                             .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
                                  QString::fromLatin1(level), message);
    {
        QMutexLocker lock(&m_mutex);
        if (m_file.isOpen()) {
            QTextStream ts(&m_file);
            ts << line << '\n';
            ts.flush();
        }
    }
    qInfo().noquote() << line;
}
