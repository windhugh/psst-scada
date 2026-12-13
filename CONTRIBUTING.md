# 贡献指南

感谢参与本项目。提交代码或文档前，请先阅读本指南。

## 开发环境

- Windows 10/11 x64
- Qt 6.8.x（含 HttpServer、WebSockets）
- MinGW 13.1（Qt 自带工具链）
- CMake ≥ 3.21、Ninja
- Node.js 20.x（仅前端）

工具链路径通过环境变量提供，或由 `scripts/common.ps1` 自动探测：

```powershell
$env:PSST_QT_DIR = "C:\Qt\6.8.3\mingw_64"
$env:PSST_MINGW_DIR = "C:\Qt\Tools\mingw1310_64"
$env:PSST_NODE_DIR = "C:\Program Files\nodejs"
```

## 本地构建

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-all.ps1
```

前端单独开发：

```powershell
cd web
npm install
npm run dev
```

## 分支与提交

- `main` 保持可构建、可运行。
- 功能分支建议命名：`feat/xxx`、`fix/xxx`、`docs/xxx`。
- 提交信息使用约定式前缀：`feat:`、`fix:`、`docs:`、`refactor:`、`test:`、`chore:`。
- 一次提交只做一类变更，避免混入格式化改动。

## 代码规范

- C++17，遵循现有目录与命名风格；Qt 对象使用父子关系管理生命周期。
- 公共能力放入 `src/common`，业务差异化代码放入对应进程目录。
- 不修改底层通信、HTTP、日志模块的既有接口，除非有明确设计说明。
- 前端使用 Vue 3 Composition API 与 Element Plus，保持现有页面风格。
- 配置字段、协议常量、数据库结构变更必须同步更新文档。

## 提交前检查

- [ ] `scripts\build-all.ps1` 构建通过
- [ ] 三进程按 sim → fep → master 启动正常
- [ ] 登录、实时数据、告警、历史查询基本功能可用
- [ ] 未提交 `build/`、`data/`、`logs/`、`node_modules/`、`.screenshots/`
- [ ] 变更涉及配置/接口时已更新 `README.md` 或 `docs/`

## 文档

- 用户手册：`docs/manual-user.md`
- 维护手册：`docs/manual-maintenance.md`
- 配置参考：`docs/config-reference.md`
- 数据字典：`docs/data-dictionary.md`
- 接口文档：`docs/api-reference.md`
- 测试记录：`docs/test/m1-m7-acceptance.md`

## 安全问题

请勿在公开 Issue 中披露安全漏洞，处理方式见 [SECURITY.md](SECURITY.md)。
