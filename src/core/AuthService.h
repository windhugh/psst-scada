#pragma once

#include <QObject>
#include <QString>
#include <QHash>
#include <QJsonObject>

// 演示用账号与令牌会话（单机内存态）
class AuthService : public QObject
{
    Q_OBJECT
public:
    explicit AuthService(QObject *parent = nullptr);

    bool loadUsers(const QString &path, QString *error = nullptr);

    QString login(const QString &user, const QString &password, QString *error = nullptr);
    void logout(const QString &token);

    bool isTokenValid(const QString &token) const;
    QString userName(const QString &token) const;
    QString role(const QString &token) const;
    QJsonObject me(const QString &token) const;

    // 角色：viewer < operator < admin
    static int roleRank(const QString &role);
    bool hasPermission(const QString &token, const QString &requiredRole) const;

private:
    struct Session {
        QString user;
        QString role;
        QString loginTime;
    };
    struct Credential {
        QString passwordHash;   // 格式：pbkdf2-sha256$迭代次数$盐$派生密钥
        QString role;
        QString displayName;
    };

    // 生成 PBKDF2-HMAC-SHA256 口令哈希（仅用于配置初始化与调试工具）
    static QString makePasswordHash(const QString &password);
    static bool verifyPassword(const QString &password, const QString &stored);
    QHash<QString, Credential> m_users;
    QHash<QString, Session> m_sessions;
};
