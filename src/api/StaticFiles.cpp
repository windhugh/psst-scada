#include "StaticFiles.h"
#include "common/Logger.h"

#include <QHttpServer>
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>

namespace {

QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return f.readAll();
}

} // namespace

QString StaticFiles::mimeTypeFor(const QString &fileName)
{
    const QString suffix = QFileInfo(fileName).suffix().toLower();
    if (suffix == QLatin1String("html") || suffix == QLatin1String("htm")) return QStringLiteral("text/html; charset=utf-8");
    if (suffix == QLatin1String("js") || suffix == QLatin1String("mjs")) return QStringLiteral("application/javascript; charset=utf-8");
    if (suffix == QLatin1String("css")) return QStringLiteral("text/css; charset=utf-8");
    if (suffix == QLatin1String("json")) return QStringLiteral("application/json; charset=utf-8");
    if (suffix == QLatin1String("svg")) return QStringLiteral("image/svg+xml");
    if (suffix == QLatin1String("png")) return QStringLiteral("image/png");
    if (suffix == QLatin1String("jpg") || suffix == QLatin1String("jpeg")) return QStringLiteral("image/jpeg");
    if (suffix == QLatin1String("gif")) return QStringLiteral("image/gif");
    if (suffix == QLatin1String("ico")) return QStringLiteral("image/x-icon");
    if (suffix == QLatin1String("woff")) return QStringLiteral("font/woff");
    if (suffix == QLatin1String("woff2")) return QStringLiteral("font/woff2");
    if (suffix == QLatin1String("ttf")) return QStringLiteral("font/ttf");
    if (suffix == QLatin1String("map")) return QStringLiteral("application/json");
    return QStringLiteral("application/octet-stream");
}

bool StaticFiles::registerRoutes(QHttpServer *server, const QString &rootDir, int *fileCount)
{
    const QDir root(rootDir);
    if (!server)
        return false;
    if (!root.exists()) {
        PSST_LOG_WARN(QStringLiteral("Web 静态目录不存在: %1").arg(rootDir));
        server->route(QStringLiteral("/"), [](const QHttpServerRequest &) {
            return QHttpServerResponse(QByteArrayLiteral("text/html; charset=utf-8"),
                                       QByteArrayLiteral("<html><body style='background:#0b1a2b;color:#d7e3f4;font-family:sans-serif;padding:40px'>"
                                                         "<h2>PSST 后端已运行</h2><p>前端尚未构建：请在 web 目录执行 npm install &amp;&amp; npm run build，"
                                                         "或将 dist 目录放至程序同级 web/dist。</p></body></html>"));
        });
        return false;
    }

    int count = 0;
    QDirIterator it(rootDir, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString path = it.next();
        const QString rel = root.relativeFilePath(path);
        const QByteArray data = readFile(path);
        if (data.isEmpty())
            continue;
        const QByteArray mime = mimeTypeFor(path).toUtf8();

        const QString routePath = QStringLiteral("/") + rel;
        server->route(routePath, [data, mime](const QHttpServerRequest &) {
            return QHttpServerResponse(mime, data);
        });
        ++count;

        if (rel == QLatin1String("index.html")) {
            server->route(QStringLiteral("/"), [data, mime](const QHttpServerRequest &) {
                return QHttpServerResponse(mime, data);
            });
        }
    }
    if (fileCount)
        *fileCount = count;
    PSST_LOG_INFO(QStringLiteral("已注册静态资源 %1 个，目录 %2").arg(count).arg(rootDir));
    return count > 0;
}
