# 安全说明

## 支持范围

| 版本 | 安全更新 |
|---|---|
| 2.0.x | 支持 |
| 1.1.x | 仅关键修复 |

## 报告安全问题

请通过仓库维护者的私有渠道报告，不要公开提交 Issue。报告中请包含：

- 受影响版本与进程（master / fep / sim）
- 复现步骤与前置条件
- 影响范围（数据泄露、未授权操作、拒绝服务等）
- 可选：修复建议

## 安全模型与已知限制

本项目定位为教学、实训与协议联调用途，默认配置按“可信内网”假设设计，公开部署前必须加固：

1. **默认演示账号**：`admin/admin123`、`operator/op123`、`viewer/view123` 仅用于演示。公开部署前必须修改。
2. **口令存储**：账号口令以 PBKDF2-HMAC-SHA256（10 万次迭代、随机盐）存储在 `passwordHash` 字段；仍兼容明文 `password` 读取但会输出告警，生产配置不得使用明文。
3. **传输安全**：HTTP 与 WebSocket 默认未启用 TLS，Token 在内存中保存且未设置自动过期。跨主机或不可信网络部署时，应置于反向代理并启用 HTTPS/WSS。
4. **监听地址**：默认 `0.0.0.0`，会监听所有网卡。仅本机使用时建议改为 `127.0.0.1`，并通过防火墙限制访问来源。
5. **鉴权粒度**：角色分为 admin / operator / viewer，按接口最低角色校验；未实现细粒度资源级权限。
6. **会话管理**：Token 为进程内 UUID，重启即失效；当前无刷新、吊销列表、登录失败锁定与审计告警。
7. **数据库**：SQLite 文件未加密，依赖操作系统文件权限保护；备份文件包含业务数据，需妥善保管。
8. **依赖**：Qt 采用动态链接，遵循 LGPL-3.0；第三方组件许可见 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)。

## 加固建议

- 修改所有默认口令：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\hash-password.ps1
```

将输出的 `passwordHash` 写入 `config/master/users.json` 与 `config/users.json` 后重启进程。

- 将 `http.host` 改为 `127.0.0.1`，或通过防火墙只放行可信网段。
- 前置机 104 端口 `2404` 与模拟器 `15020/11102/11103` 不应暴露到公网。
- 定期备份 `data/` 与 `config/`，并限制备份文件访问权限。
- 关注 `logs/*/psst.log` 中的异常登录、命令执行与通道断链记录。

## 安全相关变更

安全相关修复会记录在 [CHANGELOG.md](CHANGELOG.md) 中，并在必要时发布安全公告。
