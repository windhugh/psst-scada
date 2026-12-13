#include "AuthService.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDateTime>
#include <QUuid>
#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QDebug>

namespace {
constexpr int kPasswordIterations = 100000;
constexpr int kSaltBytes = 16;
constexpr int kKeyBytes = 32;
const QString kHashPrefix = QStringLiteral("pbkdf2-sha256");
}

AuthService::AuthService(QObject *parent)
    : QObject(parent)
{
}

bool AuthService::loadUsers(const QString &path, QString *error)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error) *error = QStringLiteral("无法打开账号文件: %1").arg(path);
        return false;
    }
    QJsonParseError pe{};
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (error) *error = QStringLiteral("账号文件格式错误: %1").arg(pe.errorString());
        return false;
    }
    const QJsonArray users = doc.object().value(QStringLiteral("users")).toArray();
    m_users.clear();
    for (const QJsonValue &v : users) {
        const QJsonObject o = v.toObject();
        Credential c;
        c.passwordHash = o.value(QStringLiteral("passwordHash")).toString();
        const QString plain = o.value(QStringLiteral("password")).toString();
        if (c.passwordHash.isEmpty() && !plain.isEmpty()) {
            // 兼容旧配置：允许读取明文口令，但只在内存中转换为哈希，并提示迁移
            c.passwordHash = makePasswordHash(plain);
            qWarning().noquote()
                << QStringLiteral("账号 %1 使用明文口令，请改用 passwordHash（可用 scripts/hash-password.ps1 生成）")
                       .arg(o.value(QStringLiteral("username")).toString());
        }
        c.role = o.value(QStringLiteral("role")).toString(QStringLiteral("viewer"));
        c.displayName = o.value(QStringLiteral("displayName")).toString();
        if (!c.passwordHash.isEmpty())
            m_users.insert(o.value(QStringLiteral("username")).toString(), c);
    }
    return !m_users.isEmpty();
}

QString AuthService::login(const QString &user, const QString &password, QString *error)
{
    const auto it = m_users.constFind(user);
    if (it == m_users.constEnd() || !verifyPassword(password, it->passwordHash)) {
        if (error) *error = QStringLiteral("用户名或密码错误");
        return QString();
    }
    const QString token = QUuid::createUuid().toString(QUuid::WithoutBraces);
    Session s;
    s.user = user;
    s.role = it->role;
    s.loginTime = QDateTime::currentDateTime().toString(Qt::ISODate);
    m_sessions.insert(token, s);
    return token;
}

void AuthService::logout(const QString &token)
{
    m_sessions.remove(token);
}

bool AuthService::isTokenValid(const QString &token) const
{
    return m_sessions.contains(token);
}

QString AuthService::userName(const QString &token) const
{
    return m_sessions.value(token).user;
}

QString AuthService::role(const QString &token) const
{
    return m_sessions.value(token).role;
}

QJsonObject AuthService::me(const QString &token) const
{
    const Session s = m_sessions.value(token);
    const Credential c = m_users.value(s.user);
    return QJsonObject{
        {QStringLiteral("username"), s.user},
        {QStringLiteral("displayName"), c.displayName.isEmpty() ? s.user : c.displayName},
        {QStringLiteral("role"), s.role},
        {QStringLiteral("loginTime"), s.loginTime}
    };
}

int AuthService::roleRank(const QString &role)
{
    if (role == QLatin1String("admin"))
        return 3;
    if (role == QLatin1String("operator"))
        return 2;
    if (role == QLatin1String("viewer"))
        return 1;
    return 0;
}

bool AuthService::hasPermission(const QString &token, const QString &requiredRole) const
{
    return roleRank(role(token)) >= roleRank(requiredRole);
}

QString AuthService::makePasswordHash(const QString &password)
{
    QByteArray salt(kSaltBytes, Qt::Uninitialized);
    for (int i = 0; i < salt.size(); ++i)
        salt[i] = char(QRandomGenerator::system()->bounded(256));
    const QByteArray key = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, kPasswordIterations, kKeyBytes);
    return QStringLiteral("%1$%2$%3$%4")
        .arg(kHashPrefix)
        .arg(kPasswordIterations)
        .arg(QString::fromLatin1(salt.toBase64()))
        .arg(QString::fromLatin1(key.toBase64()));
}

bool AuthService::verifyPassword(const QString &password, const QString &stored)
{
    const QStringList parts = stored.split(QLatin1Char('$'));
    if (parts.size() != 4 || parts.at(0) != kHashPrefix)
        return false;
    bool ok = false;
    const int iterations = parts.at(1).toInt(&ok);
    if (!ok || iterations <= 0)
        return false;
    const QByteArray salt = QByteArray::fromBase64(parts.at(2).toLatin1());
    const QByteArray expected = QByteArray::fromBase64(parts.at(3).toLatin1());
    if (salt.isEmpty() || expected.isEmpty())
        return false;
    const QByteArray actual = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, iterations, expected.size());
    if (actual.size() != expected.size())
        return false;
    quint8 diff = 0;
    for (int i = 0; i < actual.size(); ++i)
        diff |= quint8(actual.at(i)) ^ quint8(expected.at(i));
    return diff == 0;
}
