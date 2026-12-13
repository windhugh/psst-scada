#include "Logger.h"

#include <QDir>
#include <QFileInfo>
#include <QDebug>

namespace {
constexpr qint64 kMaxLogBytes = 10 * 1024 * 1024; // 单文件上限 10MB，保留 1 个历史文件
}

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
            if (m_file.size() >= kMaxLogBytes) {
                const QString path = m_file.fileName();
                const QString backup = path + QStringLiteral(".1");
                m_file.close();
                QFile::remove(backup);
                QFile::rename(path, backup);
                m_file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text);
            }
            QTextStream ts(&m_file);
            ts << line << '\n';
            ts.flush();
        }
    }
    qInfo().noquote() << line;
}
