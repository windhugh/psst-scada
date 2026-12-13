# 更新日志

本文件记录项目的重要变更，格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循语义化版本。

## [2.0.0-m7] - 2026-12-13

### 新增

- 三进程架构：装置模拟器 `psst-sim`、前置机 `psst-fep`、主站 `psst-master` 独立运行、独立配置、独立日志。
- 装置模拟器：Modbus TCP 从站、MMS Mock（JSON 行协议）、IEC 61850 MMS 服务端（最简 ISO-on-TCP 实现）、私有帧（`AA55` + CRC16）四规约服务，支持点值设置与故障注入。
- 前置机：Modbus / MMS Mock / IEC 61850 / 私有帧四规约并行采集，点表映射与工程量换算，IEC 104 服务端（总召、变化上送、死区抑制、品质与时标）。
- IEC 61850：模拟器在 102 端口提供 TPKT/COTP + MMS Initiate/Read/Write/GetNameList/Conclude，数据模型由 `app.json` 的 `iec61850.points[]` 定义；前置机新增 `iec61850` 通道，YK/YT 经 MMS Write 下发。
- 主站：IEC 104 客户端、实时库、告警与 SOE、SQLite 历史归档、曲线、报表、报文监视、操作审计。
- 电网拓扑：站 → 电压等级 → 间隔 → 一次设备 → 二次装置 → 点绑定五层模型，并查集计算母线带电状态，配置热加载。
- Web 前端：登录、总览、通道配置、点表管理、主接线组态、电网拓扑、六遥操作、实时曲线、告警与SOE、报文监视器、仿真控制、测试报告。
- 口令安全：账号口令改为 PBKDF2-HMAC-SHA256（10 万次迭代、随机盐）哈希存储，新增 `scripts/hash-password.ps1`。
- 数据与运维：SQLite `PRAGMA user_version` 结构版本管理、`scripts/backup.ps1` / `scripts/restore.ps1` 备份恢复、日志 10MB 轮转。
- 工程化：MIT 许可证、第三方许可说明、README、用户/维护/配置/API 文档、测试验收记录、CI 构建、贡献与安全指南。

### 变更

- 构建脚本改为通过 `PSST_QT_DIR`、`PSST_MINGW_DIR`、`PSST_NODE_DIR` 或自动探测定位工具链，不再依赖固定安装路径。
- `users.json` 由 `password` 明文改为 `passwordHash`；仍兼容明文读取但会输出迁移告警。

### 修复

- 修复主站 IEC 104 客户端跨 `pump` 调用丢弃半帧的问题，改为跨调用接收缓冲。
- 修复主站总召 ASDU 缺少 `QOI(20)` 导致前置机不响应总召的问题。

## [1.1.0]

### 新增

- 单进程 SCADA 基线：实时库、历史库、告警引擎、Modbus TCP / IEC 104 / 61850 Mock 驱动、HTTP 服务与 WebSocket 推送。
- Vue3 + Element Plus 前端页面与登录鉴权。
- CMake + Ninja 构建、`windeployqt` 部署与单进程打包脚本。
