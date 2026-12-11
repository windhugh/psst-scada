#include "AuthService.h"

#include <QFile>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDateTime>
#include <QUuid>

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
        c.password = o.value(QStringLiteral("password")).toString();
        c.role = o.value(QStringLiteral("role")).toString(QStringLiteral("viewer"));
        c.displayName = o.value(QStringLiteral("displayName")).toString();
        m_users.insert(o.value(QStringLiteral("username")).toString(), c);
    }
    return !m_users.isEmpty();
}

QString AuthService::login(const QString &user, const QString &password, QString *error)
{
    const auto it = m_users.constFind(user);
    if (it == m_users.constEnd() || it->password != password) {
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
