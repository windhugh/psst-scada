#pragma once

#include "Types.h"
#include <QObject>
#include <QHash>
#include <QReadWriteLock>

// 点表：CSV 导入导出 + 内存索引（唯一来源）
class PointTable : public QObject
{
    Q_OBJECT
public:
    explicit PointTable(QObject *parent = nullptr);

    bool loadCsv(const QString &path, QString *error = nullptr);
    bool saveCsv(const QString &path, QString *error = nullptr) const;
    bool importCsv(const QByteArray &content, QString *error = nullptr);

    PointDef def(int pointNo) const;
    bool contains(int pointNo) const;
    QList<PointDef> all() const;
    QList<PointDef> byChannel(const QString &channelId) const;
    QList<PointDef> byProtocol(const QString &protocol) const;
    int count() const;

signals:
    void tableReloaded();

private:
    static bool parseLine(const QString &line, QStringList *fields);
    mutable QReadWriteLock m_lock;
    QHash<int, PointDef> m_defs;
};
