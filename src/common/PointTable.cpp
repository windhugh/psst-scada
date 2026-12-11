#include "PointTable.h"

#include <QFile>
#include <QTextStream>
#include <algorithm>
#include <QSaveFile>
#include <QWriteLocker>
#include <QReadLocker>
#include <QDir>
#include <QFileInfo>
#include <QDebug>

PointTable::PointTable(QObject *parent)
    : QObject(parent)
{
}

bool PointTable::parseLine(const QString &line, QStringList *fields)
{
    // 支持简单的双引号包裹字段
    QStringList out;
    QString cur;
    bool inQuotes = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar ch = line.at(i);
        if (ch == QLatin1Char('"')) {
            if (inQuotes && i + 1 < line.size() && line.at(i + 1) == QLatin1Char('"')) {
                cur.append(QLatin1Char('"'));
                ++i;
            } else {
                inQuotes = !inQuotes;
            }
        } else if (ch == QLatin1Char(',') && !inQuotes) {
            out.append(cur.trimmed());
            cur.clear();
        } else {
            cur.append(ch);
        }
    }
    out.append(cur.trimmed());
    *fields = out;
    return true;
}

bool PointTable::loadCsv(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("无法打开点表: %1").arg(path);
        return false;
    }
    const QByteArray content = f.readAll();
    f.close();
    return importCsv(content, error);
}

bool PointTable::importCsv(const QByteArray &content, QString *error)
{
    QString text = QString::fromUtf8(content);
    if (text.startsWith(QChar(0xFEFF)))
        text.remove(0, 1);

    const QStringList lines = text.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    if (lines.isEmpty()) {
        if (error) *error = QStringLiteral("点表为空");
        return false;
    }

    QHash<int, PointDef> defs;
    int lineNo = 0;
    for (const QString &rawLine : lines) {
        ++lineNo;
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        QStringList f;
        parseLine(line, &f);
        if (lineNo == 1 && (f.value(0).compare(QStringLiteral("point_no"), Qt::CaseInsensitive) == 0))
            continue;
        if (f.size() < 6) {
            if (error) *error = QStringLiteral("点表第 %1 行列数不足").arg(lineNo);
            return false;
        }
        PointDef d;
        bool ok = false;
        d.pointNo = f.value(0).toInt(&ok);
        if (!ok || d.pointNo <= 0) {
            if (error) *error = QStringLiteral("点表第 %1 行点号非法").arg(lineNo);
            return false;
        }
        d.name = f.value(1);
        d.type = f.value(2).toUpper();
        d.channelId = f.value(3);
        d.protocol = f.value(4).toLower();
        d.ref = f.value(5);
        d.unit = f.value(6);
        d.scale = f.value(7).isEmpty() ? 1.0 : f.value(7).toDouble();
        d.offset = f.value(8).isEmpty() ? 0.0 : f.value(8).toDouble();
        const QString hh = f.value(9), h = f.value(10), l = f.value(11), ll = f.value(12);
        d.hasLimits = !(hh.isEmpty() && h.isEmpty() && l.isEmpty() && ll.isEmpty());
        d.limitHH = hh.toDouble();
        d.limitH = h.toDouble();
        d.limitL = l.toDouble();
        d.limitLL = ll.toDouble();
        d.groupName = f.value(13);
        d.rawBase = f.value(14).toInt();
        defs.insert(d.pointNo, d);
    }

    if (defs.isEmpty()) {
        if (error) *error = QStringLiteral("点表无有效数据");
        return false;
    }

    {
        QWriteLocker lock(&m_lock);
        m_defs = defs;
    }
    emit tableReloaded();
    return true;
}

bool PointTable::saveCsv(const QString &path, QString *error) const
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("无法写入点表: %1").arg(path);
        return false;
    }
    QTextStream ts(&f);
    ts.setEncoding(QStringConverter::Utf8);
    ts << "point_no,name,type,channel_id,protocol,ref,unit,scale,offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base\n";

    QReadLocker lock(&m_lock);
    QList<int> keys = m_defs.keys();
    std::sort(keys.begin(), keys.end());
    for (int key : keys) {
        const PointDef &d = m_defs.value(key);
        ts << d.pointNo << ',' << d.name << ',' << d.type << ',' << d.channelId << ','
           << d.protocol << ',' << d.ref << ',' << d.unit << ',' << d.scale << ',' << d.offset << ',';
        if (d.hasLimits) {
            ts << d.limitHH << ',' << d.limitH << ',' << d.limitL << ',' << d.limitLL;
        } else {
            ts << ",,,";
        }
        ts << ',' << d.groupName << ',' << d.rawBase << '\n';
    }
    if (!f.commit()) {
        if (error) *error = QStringLiteral("点表保存失败: %1").arg(f.errorString());
        return false;
    }
    return true;
}

PointDef PointTable::def(int pointNo) const
{
    QReadLocker lock(&m_lock);
    return m_defs.value(pointNo);
}

bool PointTable::contains(int pointNo) const
{
    QReadLocker lock(&m_lock);
    return m_defs.contains(pointNo);
}

QList<PointDef> PointTable::all() const
{
    QReadLocker lock(&m_lock);
    QList<PointDef> out = m_defs.values();
    std::sort(out.begin(), out.end(), [](const PointDef &a, const PointDef &b) {
        return a.pointNo < b.pointNo;
    });
    return out;
}

QList<PointDef> PointTable::byChannel(const QString &channelId) const
{
    QList<PointDef> out;
    for (const PointDef &d : all()) {
        if (d.channelId == channelId)
            out.append(d);
    }
    return out;
}

QList<PointDef> PointTable::byProtocol(const QString &protocol) const
{
    QList<PointDef> out;
    for (const PointDef &d : all()) {
        if (d.protocol == protocol)
            out.append(d);
    }
    return out;
}

int PointTable::count() const
{
    QReadLocker lock(&m_lock);
    return m_defs.size();
}
