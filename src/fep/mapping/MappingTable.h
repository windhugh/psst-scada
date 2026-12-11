#pragma once

#include <QList>
#include <QString>

// 104 映射表：前置机内部点号 ↔ 信息体地址 / 类型 / 死区 / 值域
struct MappingEntry
{
    int pointNo = 0;
    int ioa = 0;
    int iecType = 13;
    double deadband = 0;
    double minValue = 0;
    double maxValue = 0;
    int cmdTimeoutMs = 30000;
    bool enabled = true;
};

class MappingTable
{
public:
    bool loadCsv(const QString &path, QString *error = nullptr);
    bool importCsv(const QByteArray &content, QString *error = nullptr);

    QList<MappingEntry> entries() const { return m_entries; }
    QList<MappingEntry> enabledEntries() const;
    MappingEntry byPoint(int pointNo) const;
    MappingEntry byIoa(int ioa) const;
    int count() const { return m_entries.size(); }

private:
    QList<MappingEntry> m_entries;
};
