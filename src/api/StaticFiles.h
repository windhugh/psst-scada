#pragma once

#include <QString>

class QHttpServer;

// 静态资源托管（Vue 构建产物），采用逐文件注册路由，兼容 Qt6.5+
namespace StaticFiles {
bool registerRoutes(QHttpServer *server, const QString &rootDir, int *fileCount = nullptr);
QString mimeTypeFor(const QString &fileName);
}
