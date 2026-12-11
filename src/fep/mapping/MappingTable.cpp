#include "MappingTable.h"

#include <QFile>
#include <QStringList>

bool MappingTable::loadCsv(const QString &path, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (error) *error = QStringLiteral("无法打开映射表: %1").arg(path);
        return false;
    }
    const bool ok = importCsv(file.readAll(), error);
    file.close();
    return ok;
}

bool MappingTable::importCsv(const QByteArray &content, QString *error)
{
    m_entries.clear();
    const QString text = QString::fromUtf8(content);
    const QStringList lines = text.split(QLatin1Char('\n'));
    bool headerSkipped = false;

    for (const QString &raw : lines) {
        const QString line = raw.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        if (!headerSkipped) {
            headerSkipped = true;
            if (line.startsWith(QLatin1String("point_no"), Qt::CaseInsensitive))
                continue;
        }
        const QStringList fields = line.split(QLatin1Char(','));
        if (fields.size() < 3)
            continue;

        MappingEntry entry;
        entry.pointNo = fields.value(0).trimmed().toInt();
        entry.ioa = fields.value(1).trimmed().toInt();
        entry.iecType = fields.value(2).trimmed().toInt();
        entry.deadband = fields.value(3).trimmed().toDouble();
        entry.minValue = fields.value(4).trimmed().toDouble();
        entry.maxValue = fields.value(5).trimmed().toDouble();
        entry.cmdTimeoutMs = fields.value(6).trimmed().toInt();
        if (entry.cmdTimeoutMs <= 0)
            entry.cmdTimeoutMs = 30000;
        entry.enabled = fields.value(7).trimmed() != QLatin1String("0");
        if (entry.pointNo > 0 && entry.ioa > 0)
            m_entries.append(entry);
    }

    if (m_entries.isEmpty()) {
        if (error) *error = QStringLiteral("映射表为空或格式错误");
        return false;
    }
    return true;
}

QList<MappingEntry> MappingTable::enabledEntries() const
{
    QList<MappingEntry> out;
    for (const MappingEntry &e : m_entries) {
        if (e.enabled)
            out.append(e);
    }
    return out;
}

MappingEntry MappingTable::byPoint(int pointNo) const
{
    for (const MappingEntry &e : m_entries) {
        if (e.pointNo == pointNo)
            return e;
    }
    return MappingEntry{};
}

MappingEntry MappingTable::byIoa(int ioa) const
{
    for (const MappingEntry &e : m_entries) {
        if (e.ioa == ioa)
            return e;
    }
    return MappingEntry{};
}
