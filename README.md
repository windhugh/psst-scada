# PSST SCADA 前置机 / 主站 / 装置模拟器

[![build](https://github.com/windhugh/psst-scada/actions/workflows/build.yml/badge.svg)](https://github.com/windhugh/psst-scada/actions/workflows/build.yml)
[![license: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

一套面向电力监控系统教学、实训与规约联调的轻量级 SCADA 仿真系统。系统按「装置模拟器 → 前置机 → 主站」三段式拆分，三个进程独立启停、独立配置，仅通过 IEC 60870-5-104 报文耦合，可用于演示多规约接入、104 上送、遥控遥调、告警/SOE、历史曲线、电网拓扑组态等完整业务链路。

- 仓库地址：<https://github.com/windhugh/psst-scada>
- 当前版本：V2.0（里程碑 M7）
- 技术栈：Qt 6（C++17）+ Qt HttpServer + Vue 3 + Element Plus
- 运行形态：本地启动进程后，用浏览器访问内置 Web 服务，无需额外部署中间件

> 本项目为通用电力监控技术演示/实训用途，配置与画面均为示例数据。

---

## 1. 项目简介

系统包含三个可独立运行的核心进程，另保留一个 V1.1 单进程基线程序和若干调试工具：

| 进程 | 可执行文件 | 角色 | 主要职责 |
|---|---|---|---|
| 装置模拟器 | `psst-sim.exe` | 装置侧 | Modbus TCP 从站、MMS Mock 服务端、IEC 61850 MMS 服务端、私有帧服务端，支持点值设置与故障注入 |
| 前置机 | `psst-fep.exe` | 采集/规约转换 | 多规约并行采集（Modbus / MMS Mock / IEC 61850 / 私有帧），归一化后通过 IEC 104 服务端上送 |
| 主站 | `psst-master.exe` | 监控中心 | IEC 104 客户端接入，实时库、告警/SOE、历史归档、曲线、报表、电网拓扑与 Web 展示 |
| 单进程基线 | `psst.exe` | 参考实现 | V1.1 单进程版本，保留用于对照与回归 |
| 104 探针 | `psst-104probe.exe` | 调试工具 | IEC 104 客户端探针，用于总召、遥控、链路层验收 |

设计原则：

1. **进程独立**：三个进程各自启停、各自配置、各自日志与数据文件，任一进程重启不影响其他进程。
2. **唯一耦合点**：前置机与主站之间只有 IEC 104 报文，不共享内存、不共享数据库。
3. **职责单一**：前置机只做「接入 + 归一化 + 转 104」；主站只做「显示、处理、分析、决策」。
4. **装置可替换**：内置模拟器只是装置来源之一，可替换为真实装置或第三方模拟软件。
5. **公共复用**：数据模型、JSON、日志、配置、点表、104 编解码抽为 `psst_common` 静态库。

---

## 2. 系统架构

```text
┌──────────────────────────────────────────┐
│ 装置 / 第三方模拟软件                      │
│ Modbus TCP 从站 :15020                    │
│ MMS Mock       :11102                    │
│ IEC 61850 MMS  :102                      │
│ 私有帧          :11103                    │
└───────────────────┬──────────────────────┘
                    │ Modbus / MMS Mock / IEC 61850 / 私有帧
                    ▼
┌──────────────────────────────────────────┐
│ 前置机 psst-fep.exe                       │
│  ┌─────────┐   ┌──────────┐   ┌────────┐ │
│  │ 规约接入 │ → │ 归一化 + │ → │ 104    │ │
│  │ 驱动插件 │   │ 点表映射 │   │ 服务端 │ │
│  └─────────┘   └──────────┘   └───┬────┘ │
│ Web/WS 预留 :18082/18083          │      │
└───────────────────────────────────┼──────┘
                                    │ IEC 104 TCP :2404
                                    ▼
┌──────────────────────────────────────────┐
│ 主站 psst-master.exe                      │
│  ┌─────────┐   ┌──────────┐   ┌────────┐ │
│  │ 104     │ → │ 实时库 / │ → │ 展示 / │ │
│  │ 客户端  │   │ 告警/SOE │   │ 分析   │ │
│  └─────────┘   └──────────┘   └────────┘ │
│ Web :18080   WS :18081                    │
└──────────────────────────────────────────┘
```

### 2.1 数据流

1. 装置数据经前置机驱动采集，生成统一事件（原始值、品质、时标、通道）。
2. 前置机按点表换算工程量，并按映射表生成 104 信息体（IOA、类型、品质、CP56Time2a）。
3. 前置机 104 服务端响应总召全量上送；变化量按死区/变位主动上送；支持 STARTDT/STOPDT/TESTFR 与 S 帧确认。
4. 主站 104 客户端接收数据，写入实时库，触发告警/SOE/历史归档，并通过 WebSocket 推送前端。
5. 主站遥控/遥调经 104 预置 → 返校 → 执行下发，前置机映射为装置写命令，结果原路回传并记入审计。

### 2.2 进程间接口

| 接口 | 方向 | 说明 |
|---|---|---|
| IEC 60870-5-104 TCP :2404 | 主站 → 前置机 | 唯一业务耦合通道，主站为客户端（控制站），前置机为服务端（受控站） |
| HTTP / WebSocket | 浏览器 → 主站 / 模拟器 | 主站与模拟器自带 Web 服务；前置机当前仅提供 104 服务（18082/18083 为配置预留） |

---

## 3. 功能特性

### 3.1 装置模拟器 `psst-sim`

- Modbus TCP 从站：保持寄存器 HR、线圈 CO，周期刷新。
- MMS Mock 服务端：JSON 行协议，模拟 IED 读写访问。
- IEC 61850 MMS 服务端（最简实现）：标准 ISO-on-TCP（TPKT/COTP + BER TLV），监听 `102`，支持 Initiate / Read / Write / GetNameList / Conclude，数据模型由 `app.json` 的 `iec61850` 段定义；不支持报告订阅、SCL 导入、文件服务、GOOSE/SV。
- 私有帧服务端：`AA 55` 帧头，支持 CRC16 与大小端配置。
- HTTP 控制接口：启停 Modbus、设置点值、注入通信超时/异常故障。

### 3.2 前置机 `psst-fep`

- 四规约并行采集：Modbus TCP、MMS Mock、IEC 61850（最简 MMS 客户端）、私有帧。
- 通道级配置：周期、超时、重试、启停、字节序、CRC。
- 点表映射：原始引用 → 工程量 → 104 IOA / 类型 / 死区。
- IEC 104 服务端：总召、变化上送、死区抑制、品质描述、CP56Time2a 时标。
- 遥控/遥调：预置 → 执行状态机、命令超时、结果回传。
- 断链自动置品质 `IV`，恢复后重新采集。
- 通道与报文状态通过日志与主站展示间接观测；`app.json` 中的 HTTP 18082 / WS 18083 当前为扩展预留，未实际监听。

### 3.3 主站 `psst-master`

- IEC 104 客户端：自动重连、总召、变化接收、链路状态监视。
- 实时库：点值、品质、时标、通道来源。
- 告警引擎：越限（HH/H/L/LL）、变位 SOE、告警确认。
- 历史库：SQLite 归档，支持历史查询与 CSV 导出。
- 六遥操作：遥测、遥信、遥控、遥调、遥脉、电度展示与操作入口。
- 电网拓扑：站 → 电压等级 → 间隔 → 一次设备 → 二次装置 → 点绑定五层模型，并查集计算母线带电状态。
- Web 组态：SVG 主接线画面平移/缩放、设备详情、二次装置面板操作。
- 报表：按时间范围生成测试报告。
- 审计与报文日志：操作审计、通道报文留痕。

### 3.4 Web 前端

Vue 3 + Element Plus + ECharts + Vue Router（Hash 路由），共 12 个页面（含登录页）：

| 路由 | 页面 | 说明 |
|---|---|---|
| `/login` | 登录 | 账号登录，获取 Bearer Token |
| `/` | 总览 | 系统状态、关键指标、实时数据 |
| `/channels` | 通道配置 | 通道列表、启停、参数修改 |
| `/points` | 点表管理 | 点表查询、导入、导出 |
| `/diagram` | 主接线组态 | 一次接线画面展示 |
| `/topology` | 电网拓扑 | 站/电压等级/间隔/设备/二次装置组态与带电着色 |
| `/control` | 六遥操作 | 遥控预置/执行、遥调下发 |
| `/curves` | 实时曲线 | 历史与实时趋势 |
| `/alarms` | 告警与 SOE | 告警确认、SOE 查询 |
| `/messages` | 报文监视器 | 通道收发报文十六进制查看 |
| `/simulation` | 仿真控制 | 模拟器点值设置、故障注入（单进程基线内置；三进程模式通过模拟器 18084 接口操作） |
| `/reports` | 测试报告 | 报告生成与查看 |

### 3.5 界面预览

| 总览 | 电网拓扑 |
|---|---|
| ![总览](docs/screenshots/dashboard.png) | ![电网拓扑](docs/screenshots/topology.png) |

| 通道配置 | 点表管理 |
|---|---|
| ![通道配置](docs/screenshots/channels.png) | ![点表管理](docs/screenshots/points.png) |

| 六遥操作 | 告警与 SOE |
|---|---|
| ![六遥操作](docs/screenshots/control.png) | ![告警与SOE](docs/screenshots/alarms.png) |

| 仿真控制 | 测试报告 |
|---|---|
| ![仿真控制](docs/screenshots/simulation.png) | ![测试报告](docs/screenshots/reports.png) |

> 截图由 `scripts/capture-screenshots.js` 通过 Edge 无头模式自动抓取，需先启动三进程。

---

## 4. 目录结构

```text
SCADA/
├─ CMakeLists.txt              # 顶层构建：psst / psst-fep / psst-master / psst-sim / psst-104probe
├─ build.bat                   # 单进程基线一键构建
├─ run*.bat                    # Windows 启动脚本
├─ config/
│  ├─ app.json                 # 单进程基线配置
│  ├─ channels.json            # 单进程基线通道
│  ├─ points.csv               # 单进程基线点表
│  ├─ users.json               # 单进程基线用户
│  ├─ fep/                     # 前置机配置（app/channels/points/mapping）
│  ├─ master/                  # 主站配置（app/channels/points/users/topology）
│  └─ sim/                     # 模拟器配置（app.json）
├─ docs/
│  ├─ design.md                # V1.1 单进程设计
│  ├─ architecture-fep-master.md   # 双进程/三进程架构设计
│  └─ iec61850-gateway-design.md   # 61850 网关设计
├─ scripts/                    # 构建、打包、运行脚本
├─ src/
│  ├─ common/                  # 公共库：类型/JSON/日志/配置/点表/104 编解码/61850 MMS 编解码/私有帧
│  ├─ core/                    # 实时库、历史库、告警、鉴权
│  ├─ driver/                  # Modbus、104、MMS Mock、IEC 61850、私有帧驱动
│  ├─ fep/                     # 前置机：104 服务端、映射、存储、命令执行
│  ├─ master/                  # 主站入口与拓扑服务
│  ├─ simulator/               # 模拟器入口、MMS/61850/私有帧服务端
│  ├─ sim/                     # 仿真服务（Modbus 从站）
│  ├─ api/                     # HTTP 路由、静态资源、WebSocket
│  └─ tools/                   # 104 探针
├─ web/                        # Vue 3 前端工程与构建产物 dist
└─ psst-prd.md                 # 产品需求文档
```

---

## 5. 技术栈

| 层次 | 技术 |
|---|---|
| 后端 | C++17、Qt 6.8（Core / Network / Sql / HttpServer / WebSockets） |
| 构建 | CMake ≥ 3.21、Ninja、MinGW 13.1（Qt 自带工具链） |
| 前端 | Vue 3.5、Vue Router 4、Element Plus 2.9、ECharts 5、Vite 6 |
| 存储 | SQLite（Qt SQL 驱动） |
| 通信 | TCP/UDP、Modbus TCP、IEC 60870-5-104、IEC 61850 MMS（最简）、自定义私有帧、HTTP、WebSocket |

---

## 6. 环境要求

| 依赖 | 建议版本 | 说明 |
|---|---|---|
| Windows | 10 / 11 x64 | 当前脚本以 Windows 为主 |
| Qt | 6.8.3 mingw_64 | 需包含 HttpServer、WebSockets 组件 |
| MinGW | 13.1（`C:\Qt\Tools\mingw1310_64`） | 与 Qt 套件匹配 |
| CMake | ≥ 3.21 | 需在 PATH 中 |
| Ninja | 任意可用版本 | CMake 生成器 |
| Node.js | 20.x | 仅前端构建需要 |
| npm | 随 Node | 安装前端依赖 |

> 注意：构建与打包脚本通过 `scripts/common.ps1` 解析工具链，优先读取环境变量 `PSST_QT_DIR`、`PSST_MINGW_DIR`、`PSST_NODE_DIR`，未设置时自动探测 `C:\Qt`、`%USERPROFILE%\tools\node` 等常见目录。

```powershell
$env:PSST_QT_DIR    = "C:\Qt\6.8.3\mingw_64"
$env:PSST_MINGW_DIR = "C:\Qt\Tools\mingw1310_64"
$env:PSST_NODE_DIR  = "C:\Program Files\nodejs"
```

---

## 7. 构建

### 7.1 一键构建（三进程）

```powershell
scripts\build-all.ps1
```

脚本会按需构建前端 `web/dist`，随后用 CMake + Ninja 编译全部目标，并对 `psst-master`、`psst-fep`、`psst-sim` 执行 `windeployqt`。

### 7.2 单进程基线构建

```bat
build.bat
```

等价于执行 `scripts\build.ps1`，仅构建并部署 `psst.exe`。

### 7.3 手动构建

```powershell
# 1. 前端（仅在修改前端或缺少 web/dist 时需要）
cd web
npm install
npm run build
cd ..

# 2. 配置与编译
cmake -S . -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\mingw_64 `
  -DCMAKE_CXX_COMPILER=C:\Qt\Tools\mingw1310_64\bin\g++.exe `
  -DCMAKE_C_COMPILER=C:\Qt\Tools\mingw1310_64\bin\gcc.exe
cmake --build build
```

### 7.4 构建产物

| 产物 | 说明 |
|---|---|
| `build\psst.exe` | V1.1 单进程基线 |
| `build\psst-fep.exe` | 前置机 |
| `build\psst-master.exe` | 主站 |
| `build\psst-sim.exe` | 装置模拟器 |
| `build\psst-104probe.exe` | 104 调试探针 |

构建后 CMake 会自动把 `config/`、`config/fep`、`config/master`、`config/sim` 与 `web/dist` 同步到对应输出目录。

---

## 8. 运行

### 8.1 启动顺序

推荐按 **模拟器 → 前置机 → 主站** 的顺序启动：

```powershell
scripts\run-sim.ps1      # 1. 装置模拟器
scripts\run-fep.ps1      # 2. 前置机
scripts\run-master.ps1   # 3. 主站
```

也可以直接运行 `build\` 目录下对应的 exe，或使用各进程目录中的 `run-*.bat`。

### 8.2 端口一览

| 进程 | 服务 | 地址 | 说明 |
|---|---|---|---|
| `psst-master` | HTTP / Web | `http://127.0.0.1:18080` | 主站页面与 REST API |
| `psst-master` | WebSocket | `ws://127.0.0.1:18081/ws` | 实时事件推送 |
| `psst-fep` | HTTP / Web | `http://127.0.0.1:18082` | 预留，当前未监听 |
| `psst-fep` | WebSocket | `ws://127.0.0.1:18083/ws` | 预留，当前未监听 |
| `psst-fep` | IEC 104 服务端 | `0.0.0.0:2404` | 主站接入 |
| `psst-sim` | HTTP 控制 | `http://127.0.0.1:18084` | 模拟器控制接口 |
| `psst-sim` | Modbus TCP 从站 | `127.0.0.1:15020` | 装置数据源 |
| `psst-sim` | MMS Mock | `127.0.0.1:11102` | JSON 行协议 |
| `psst-sim` | IEC 61850 MMS | `127.0.0.1:102` | ISO-on-TCP（TPKT/COTP），最简读/写 |
| `psst-sim` | 私有帧 | `127.0.0.1:11103` | `AA55` 自定义帧 |

### 8.3 默认账号

配置文件 `config/master/users.json`（以及单进程基线的 `config/users.json`）内置三个示例账号，口令以 PBKDF2-HMAC-SHA256（10 万次迭代、随机盐）哈希存储在 `passwordHash` 字段：

| 用户名 | 演示口令 | 角色 | 权限概述 |
|---|---|---|---|
| `admin` | `admin123` | admin | 全部操作，含通道修改、拓扑组态 |
| `operator` | `op123` | operator | 遥控/遥调、告警确认等操作 |
| `viewer` | `view123` | viewer | 只读浏览 |

> 安全提示：以上口令仅用于演示，部署或对外暴露前必须修改。使用 `scripts/hash-password.ps1` 生成新的 `passwordHash`，替换 `users.json` 后重启进程。详见 [SECURITY.md](SECURITY.md)。

### 8.4 单进程基线

```bat
run.bat
```

启动 `build\psst.exe` 后访问 `http://127.0.0.1:18080`。该程序使用根目录 `config/app.json`、`config/channels.json`、`config/points.csv`，与三进程版本互不影响。

---

## 9. 配置说明

### 9.1 `app.json`

前置机 `config/fep/app.json`：

| 字段 | 示例 | 说明 |
|---|---|---|
| `http.host` / `http.port` | `0.0.0.0` / `18082` | 前端 Web 服务（预留，当前未监听） |
| `ws.port` | `18083` | WebSocket 端口（预留，当前未监听） |
| `web.dir` | `web/dist` | 静态资源目录（保留配置） |
| `db.path` / `db.historyDays` | `data/fep.db` / `7` | 前置机本地库与保留天数（保留天数暂未实现自动清理） |
| `collect.defaultPeriodMs` | `1000` | 默认采集周期 |
| `collect.historyPeriodMs` | `5000` | 历史采样周期 |
| `log.dir` / `log.level` | `logs/fep` / `info` | 日志目录与级别 |
| `iec104.host` / `iec104.port` | `0.0.0.0` / `2404` | 104 服务端监听 |
| `iec104.commonAddress` | `1` | 公共地址（ASDU CA） |
| `iec104.k` / `iec104.w` | `12` / `8` | 发送/接收窗口 |
| `iec104.t1Ms` / `t2Ms` / `t3Ms` | `15000` / `10000` / `20000` | 104 定时器 |

主站 `config/master/app.json`：包含 `http`（18080）、`ws`（18081）、`db`（`data/master.db`）、`collect`、`log` 等项，结构同上（无 `iec104` 服务端配置）。

模拟器 `config/sim/app.json`：

| 字段 | 示例 | 说明 |
|---|---|---|
| `http.port` | `18084` | HTTP 控制端口 |
| `modbus.host` / `modbus.port` | `127.0.0.1` / `15020` | Modbus 从站监听 |
| `modbus.intervalMs` | `1000` | 数据刷新周期 |
| `mms.host` / `mms.port` | `127.0.0.1` / `11102` | MMS Mock 监听 |
| `iec61850.host` / `port` | `127.0.0.1` / `102` | IEC 61850 MMS 服务端监听 |
| `iec61850.domain` | `TEMPLATE` | 61850 逻辑设备域名 |
| `iec61850.points[]` | `ref/type/source/scale/writable` | 最小数据模型：对象引用映射到 HR/CO 索引 |
| `privateFrame.host` / `port` | `127.0.0.1` / `11103` | 私有帧监听 |
| `privateFrame.crc` / `byteOrder` | `true` / `little` | CRC 开关与字节序 |
| `log.dir` / `log.level` | `logs/sim` / `info` | 日志 |

### 9.2 `channels.json`

前置机通道（`config/fep/channels.json`）示例：

```json
{
  "channels": [
    {
      "id": "ch01",
      "name": "装置模拟器 Modbus TCP",
      "protocol": "modbus",
      "host": "127.0.0.1",
      "port": 15020,
      "timeoutMs": 1500,
      "periodMs": 1000,
      "retryMs": 5000,
      "enabled": true,
      "extra": {}
    }
  ]
}
```

| 字段 | 说明 |
|---|---|
| `id` | 通道唯一标识，点表通过 `channel_id` 关联 |
| `protocol` | 前置机：`modbus` / `mms` / `iec61850` / `privateframe`；主站：`iec104` |
| `host` / `port` | 装置或前置机地址 |
| `timeoutMs` | 单次请求超时 |
| `periodMs` | 采集周期 |
| `retryMs` | 断链重连间隔 |
| `enabled` | 是否随进程启动 |
| `extra` | 规约扩展参数，如 `crc`、`byteOrder`、`commonAddress`、`k`、`w` |
| `reportRcbs` | MMS 报告控制块（预留） |

主站通道（`config/master/channels.json`）指向前置机 104 服务端：

```json
{ "id": "fep01", "protocol": "iec104", "host": "127.0.0.1", "port": 2404,
  "extra": { "commonAddress": 1, "k": 12, "w": 8 } }
```

> 当前版本主站 104 客户端的公共地址固定为 `1`，`extra.commonAddress/k/w` 尚未生效，详见 [配置参考](docs/config-reference.md)。

Web 端可通过 `PUT /api/channels/<id>` 修改通道参数，通过 `POST /api/channels/<id>/start|stop` 启停通道。

### 9.3 `points.csv`

点表字段：

| 列 | 说明 | 示例 |
|---|---|---|
| `point_no` | 点号（业务主键） | `1001` |
| `name` | 点名称 | `母线电压A相` |
| `type` | `YC` 遥测 / `YX` 遥信 / `YK` 遥控 / `YT` 遥调 | `YC` |
| `channel_id` | 所属通道 | `ch01` |
| `protocol` | 规约 | `modbus` |
| `ref` | 规约引用：Modbus `HR:0:U16`、`CO:0`；104 `IOA=1001` | `HR:0:U16` |
| `unit` | 工程单位 | `V` |
| `scale` / `offset` | 工程量换算：`value * scale + offset` | `0.1` / `0` |
| `limit_hh/h/l/ll` | 越限阈值 | `240/235/205/200` |
| `group_name` | 分组名 | `遥测` |
| `raw_base` | 原始值基准 | `0` |

前置机点表描述「装置引用 → 业务点」，主站点表描述「104 IOA → 业务点」，两边通过 IOA 对齐。

### 9.4 `mapping.csv`

前置机点表映射 `config/fep/mapping.csv`：

| 列 | 说明 |
|---|---|
| `point_no` | 业务点号 |
| `ioa` | IEC 104 信息对象地址 |
| `iec_type` | 104 类型标识，如 `13`（短浮点遥测）、`30/31`（带时标遥信）、`45`（单点遥控）、`50`（遥调） |
| `deadband` | 死区，变化小于该值不上送 |
| `min_value` / `max_value` | 允许范围 |
| `cmd_timeout_ms` | 命令超时 |
| `enabled` | 是否启用 |

### 9.5 拓扑配置

`config/master/topology/` 下四个文件构成五层拓扑模型：

| 文件 | 内容 |
|---|---|
| `stations.json` | 变电站、电压等级、间隔（bay）与画布尺寸 |
| `equipment.json` | 一次设备（母线、断路器、隔离开关、主变、线路等）及连接关系 |
| `devices.json` | 二次装置（保护、测控等）及其所属站/间隔 |
| `bindings.csv` | 二次装置测点与拓扑点/IOA 的绑定（`device_id,point_no,point_kind,ioa,iec_type,label`） |

拓扑数据支持运行期重载：`POST /api/topology/reload`，结构变化通过 WebSocket `topology` 事件通知前端重建画面。

### 9.6 `users.json`

```json
{
  "users": [
    {
      "username": "admin",
      "passwordHash": "pbkdf2-sha256$100000$<盐>$<派生密钥>",
      "role": "admin",
      "displayName": "系统管理员"
    }
  ]
}
```

`passwordHash` 格式为 `pbkdf2-sha256$迭代次数$盐(Base64)$派生密钥(Base64)`，可用 `scripts/hash-password.ps1` 生成。为兼容旧配置，读取到明文 `password` 时会在内存中转换为哈希并输出迁移告警，生产配置不应再使用明文。

角色：`admin` / `operator` / `viewer`。登录成功后返回 Token，后续请求携带 `Authorization: Bearer <token>`。

---

## 10. 协议说明

### 10.1 IEC 60870-5-104

| 项目 | 约定 |
|---|---|
| 角色 | 前置机 = 服务端（受控站），主站 = 客户端（控制站） |
| 端口 | 默认 `2404` |
| 公共地址 | 默认 `1` |
| 链路参数 | `k=12`、`w=8`、`t1=15s`、`t2=10s`、`t3=20s` |
| 遥信 | `M_SP_TB_1(30)` / `M_DP_TB_1(31)`，带 CP56Time2a，用于 SOE |
| 遥测 | `M_ME_NC_1(13)`，短浮点 + 品质 |
| 总召 | `C_IC_NA_1(100)`，按类型组应答 |
| 对时 | `C_CS_NA_1(103)` |
| 遥控 | `C_SC_NA_1(45)`，S/E 预置与执行 |
| 遥调 | `C_SE_NC_1(50)`，预置与执行 |
| 链路控制 | STARTDT / STOPDT / TESTFR |

### 10.2 Modbus TCP

- 前置机作为 Modbus 主站，按周期读取从站。
- 点表引用格式：`HR:<index>:<type>`（保持寄存器）、`CO:<index>`（线圈）。
- 支持 U16 等原始类型，经 `scale/offset` 换算为工程量。

### 10.3 MMS Mock（JSON 行协议）

模拟器在 `11102` 端口按行处理 JSON，一行一个请求/响应：

```json
// 读
{"id":"HR:0"}
{"value":220.5,"quality":"valid"}

// 写
{"id":"CO:0","value":1}
{"ok":true}

// 错误
{"error":"invalid reference"}
```

### 10.4 私有帧

帧格式：

```text
AA 55 | len(u16) | addr(u16) | func(u8) | data | crc16(u16)
```

| 字段 | 说明 |
|---|---|
| `AA 55` | 固定帧头 |
| `len` | `addr + func + data` 的字节数 |
| `addr` | 设备地址 |
| `func` | 功能码 |
| `data` | 数据区 |
| `crc16` | CRC16/MODBUS（初值 `0xFFFF`，多项式 `0xA001`），覆盖 `len` 到 `data` |

多字节字段按通道 `byteOrder` 配置解释（`little` / `big`），CRC 可通过 `crc` 开关关闭。

### 10.5 IEC 61850（最简 MMS 实现）

模拟器在 `102` 端口提供标准 ISO-on-TCP 的 MMS 服务端，前置机以 `iec61850` 协议通道接入，点表引用格式为 `[<LD>/]<LN>$<FC>$...`。

| 能力 | 说明 |
|---|---|
| 传输层 | TPKT + COTP（CR/CC/DT/DR） |
| MMS 服务 | Initiate、Read、Write、GetNameList、Conclude |
| 数据模型 | `iec61850.domain` + `points[]`，示例对象 `MMXN1$MX$Amp$f`、`GGIO1$ST$Ind1$stVal`、`GGIO1$CO$SPC1$Oper` |
| 数据类型 | boolean、float、int（float 按单精度编码） |
| 控制 | `writable: true` 的对象支持 Write；YK/YT 从主站经 104 → 前置机 → MMS Write 下发 |

最小数据模型示例（`config/sim/app.json`）：

```json
"iec61850": {
  "host": "127.0.0.1", "port": 102, "domain": "TEMPLATE",
  "points": [
    { "ref": "MMXN1$MX$Amp$f", "type": "float", "source": "HR:0", "scale": 0.1 },
    { "ref": "GGIO1$ST$Ind1$stVal", "type": "boolean", "source": "CO:0" },
    { "ref": "GGIO1$CO$SPC1$Oper", "type": "boolean", "source": "CO:1", "writable": true }
  ]
}
```

前置机通道与点表引用：

```json
{ "id": "ch04", "protocol": "iec61850", "host": "127.0.0.1", "port": 102,
  "extra": { "defaultDomain": "TEMPLATE" } }
```

```csv
4001,母线电压A相(61850),YC,ch04,iec61850,TEMPLATE/MMXN1$MX$Amp$f,V,1,0,240,235,205,200,遥测,0
```

局限：不含 BRCB/URCB 报告、SCL/CID 模型导入、文件服务、GOOSE/SV，也不实现完整的 MMS 类型自描述（`GetVariableAccessAttributes`）；适用于教学演示与最小联调，不作为站控层一致性认证实现。

---

## 11. HTTP API

所有业务接口以 `/api` 开头。主站、前置机（预留）与单进程基线除登录外均需携带 Token；独立模拟器 18084 的控制接口当前不做鉴权。统一响应结构：

```json
{ "code": 0, "message": "ok", "data": { } }
```

登录示例：

```bash
curl -X POST http://127.0.0.1:18080/api/auth/login \
  -H "Content-Type: application/json" \
  -d "{\"username\":\"admin\",\"password\":\"admin123\"}"
```

主要接口分组：

| 分组 | 方法与路径 | 说明 |
|---|---|---|
| 鉴权 | `POST /api/auth/login`、`POST /api/auth/logout`、`GET /api/auth/me` | 登录、登出、当前用户 |
| 系统 | `GET /api/system/status` | 运行状态、版本、通道汇总 |
| 通道 | `GET /api/channels`、`GET /api/channels/<id>/stat`、`POST /api/channels/<id>/start`、`POST /api/channels/<id>/stop`、`PUT /api/channels/<id>` | 通道查询、状态、启停、修改 |
| 点表 | `GET /api/points`、`POST /api/points/import`、`GET /api/points/export`、`GET /api/realtime/snapshot` | 点表导入导出、实时快照 |
| 控制 | `POST /api/control/yk/preset`、`POST /api/control/yk/execute`、`POST /api/control/yt` | 遥控预置/执行、遥调 |
| 事件 | `GET /api/alarms`、`POST /api/alarms/<id>/ack`、`GET /api/soe`、`GET /api/history`、`GET /api/history/export`、`GET /api/messages`、`GET /api/audit` | 告警、SOE、历史、报文、审计 |
| 仿真 | `GET /api/sim/status`、`POST /api/sim/modbus/start`、`POST /api/sim/modbus/stop`、`POST /api/sim/iec61850/start`、`POST /api/sim/iec61850/stop`、`POST /api/sim/point`、`POST /api/sim/fault`、`POST /api/sim/ied`、`POST /api/sim/ied/point` | 模拟器状态、启停、置值、故障注入（独立模拟器 18084 提供；主站不注册该组接口） |
| 报表 | `POST /api/reports/generate` | 生成测试报告 |
| 拓扑 | `GET /api/topology/summary`、`GET /api/topology/stations`、`GET /api/topology/stations/<id>`、`GET /api/topology/stations/<id>/state`、`GET/POST /api/topology/devices`、`GET/PUT/DELETE /api/topology/devices/<id>`、`GET/PUT /api/topology/bindings`、`POST /api/topology/reload` | 拓扑查询、设备与绑定维护、热加载 |

完整路由以 [`src/api/ApiRouter.cpp`](src/api/ApiRouter.cpp) 为准。

---

## 12. WebSocket 事件

主站 `ws://127.0.0.1:18081/ws` 推送实时事件；前置机 `18083` 为配置预留，当前未监听。消息为 JSON：

| `type` | 说明 |
|---|---|
| `heartbeat` | 连接建立后的心跳 |
| `point` | 点值变化 |
| `soe` | 遥信变位事件 |
| `alarm` | 告警产生/变化/确认 |
| `message` | 通道收发报文 |
| `channel` | 通道在线状态变化 |
| `command` | 命令执行结果 |
| `topology` | 拓扑结构变化，前端重建画面 |
| `topologyState` | 母线/设备带电状态，节流推送（≤1s） |

---

## 13. 数据存储

主站使用 SQLite（默认 `data/master.db`），主要表：

| 表 | 用途 |
|---|---|
| `point_def` | 点表定义 |
| `history` | 历史数据（点号、值、品质、时间戳） |
| `alarm` | 告警记录与确认信息 |
| `soe` | 遥信变位事件 |
| `audit` | 操作审计 |
| `message_log` | 通道报文日志 |

历史数据默认保存在 `data/master.db`。`db.historyDays` 为保留天数配置项（主站 30、前置机 7），当前版本尚未实现按天自动清理，需人工归档或自行扩展。数据库结构版本通过 SQLite `PRAGMA user_version` 管理（当前版本 `1`），程序启动时自动检查；数据库版本高于程序支持版本时会拒绝初始化历史库并记录错误。

---

## 14. 打包与交付

```powershell
scripts\package.ps1
```

输出目录 `build\package\`，按进程分为三个独立目录：

```text
build/package/
├─ sim/    psst-sim.exe + config/sim + Qt 运行库 + run-sim.bat
├─ fep/    psst-fep.exe + config/fep + Qt 运行库 + run-fep.bat
└─ master/ psst-master.exe + config/master + web/dist + Qt 运行库 + run-master.bat
```

交付启动顺序：`sim` → `fep` → `master`。打包脚本复制仓库内 `config/`，不会带上 `build/config/` 中运行期修改过的配置；如需保留现场配置，请先同步回仓库或使用备份脚本。

### 14.1 备份与恢复

```powershell
# 源码方式运行时，数据在 build/data，需显式指定 -Root build
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build -IncludeConfig

# 恢复（会覆盖现有 data/config，需确认）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\restore.ps1 -Root build -BackupFile backup\psst-backup-20261213-210000.zip -IncludeConfig
```

备份文件默认输出到仓库下 `backup/psst-backup-<时间戳>.zip`（可通过 `-OutDir` 修改）。备份前应停止三个进程，避免 SQLite 写入不一致；恢复后重新按顺序启动并验证。若直接备份打包后的运行目录，把 `-Root` 指向该目录即可。

### 14.2 日志与轮转

- 日志目录：`logs/master`、`logs/fep`、`logs/sim`，文件为 `psst.log`。
- 单文件达到 10MB 时自动轮转为 `psst.log.1`，仅保留 1 个历史文件；重启进程会继续追加当前日志。
- 日志级别由各进程 `app.json` 的 `log.level` 控制（`debug` / `info` / `warn` / `error`）。

---

## 15. 常见问题

**Q1：运行 `.ps1` 报“禁止运行脚本”**
PowerShell 默认执行策略为 Restricted。使用仓库内的 `.bat`（内部已带 `-ExecutionPolicy Bypass`），或执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-all.ps1
```

**Q2：构建时找不到 Qt / 编译器**
设置环境变量 `PSST_QT_DIR`、`PSST_MINGW_DIR`、`PSST_NODE_DIR`，或在 `scripts/common.ps1` 中确认自动探测路径。安装 Qt 时需勾选 HttpServer 与 WebSockets 组件。

**Q3：主站页面 404 或空白**
确认 `web/dist/index.html` 存在；缺失时先执行前端构建，或重新运行 `build-all.ps1`。

**Q4：主站连不上前置机**
按顺序检查：前置机是否已启动并监听 `2404`；`config/master/channels.json` 中 `host/port/commonAddress` 是否一致；防火墙是否放行；主站日志 `logs/master` 是否有重连记录。

**Q5：前端没有实时数据**
确认 WebSocket 端口 `18081/18083` 未被占用，浏览器控制台是否连接成功；跨机访问时需把前端配置中的 `127.0.0.1` 改为服务端地址。

**Q6：端口冲突**
所有端口均可在各进程 `config/*/app.json` 与 `channels.json` 中修改，修改后重启对应进程。

**Q7：修改配置后是否需要重编译**
不需要。通道、点表、拓扑、用户均为外部配置文件；拓扑支持 `POST /api/topology/reload` 热加载，通道支持运行期启停与参数下发。

---

## 16. 版本与里程碑

| 里程碑 | 内容 | 状态 |
|---|---|---|
| M1 | 抽取 `psst_common` 公共库，建立三进程骨架 | 完成 |
| M2 | 抽离 IEC104 编解码库，实现前置机 104 服务端 | 完成 |
| M3 | 死区上送、遥控预置/执行、命令执行器、断链置 IV | 完成 |
| M4 | 主站 104 客户端、实时库、告警/SOE、历史、Web | 完成 |
| M5 | 独立装置模拟器进程（Modbus / MMS Mock / IEC 61850 / 私有帧） | 完成 |
| M6 | 多规约并行采集与三进程跨进程联调 | 完成 |
| M7 | 主站电网拓扑、SVG 组态、二次装置接入 | 完成 |

---

## 17. 文档索引

| 文档 | 说明 |
|---|---|
| [`CHANGELOG.md`](CHANGELOG.md) | 版本更新记录 |
| [`psst-prd.md`](psst-prd.md) | 产品需求文档 |
| [`docs/design.md`](docs/design.md) | V1.1 单进程设计说明 |
| [`docs/architecture-fep-master.md`](docs/architecture-fep-master.md) | 前置机 + 主站 + 模拟器架构设计 |
| [`docs/iec61850-gateway-design.md`](docs/iec61850-gateway-design.md) | 61850 网关设计 |
| [`docs/manual-user.md`](docs/manual-user.md) | 用户操作手册 |
| [`docs/manual-maintenance.md`](docs/manual-maintenance.md) | 维护手册（部署、备份、故障排查） |
| [`docs/config-reference.md`](docs/config-reference.md) | 配置参考手册（字段级） |
| [`docs/data-dictionary.md`](docs/data-dictionary.md) | 点表、拓扑与数据库数据字典 |
| [`docs/api-reference.md`](docs/api-reference.md) | HTTP API 与 WebSocket 接口文档 |
| [`docs/api/openapi.yaml`](docs/api/openapi.yaml) | OpenAPI 3.0 规范 |
| [`docs/test/m1-m7-acceptance.md`](docs/test/m1-m7-acceptance.md) | M1–M7 测试与验收记录 |
| [`CONTRIBUTING.md`](CONTRIBUTING.md) | 贡献指南 |
| [`SECURITY.md`](SECURITY.md) | 安全说明与加固建议 |
| [`THIRD_PARTY_NOTICES.md`](THIRD_PARTY_NOTICES.md) | 第三方组件许可说明 |

---

## 18. 交付材料状态

已具备：

- [x] 源码工程与 CMake 构建脚本（工具链路径可配置）
- [x] 三进程架构设计与模块说明
- [x] 默认配置与示例点表/拓扑数据
- [x] 打包脚本、运行脚本、备份恢复脚本、口令哈希工具
- [x] 本 README（架构、构建、运行、配置、协议、API）
- [x] `LICENSE`（MIT）与 [第三方许可说明](THIRD_PARTY_NOTICES.md)
- [x] 界面截图（`docs/screenshots/`，含自动抓取脚本）
- [x] 用户操作手册、维护手册
- [x] 配置参考手册、点表/拓扑/数据库数据字典
- [x] HTTP API 与 WebSocket 接口文档、OpenAPI 规范
- [x] M1–M7 测试与验收记录
- [x] `CHANGELOG.md` 与版本标签
- [x] 安全说明 `SECURITY.md`、贡献指南 `CONTRIBUTING.md`
- [x] CI 构建工作流、`.gitattributes`、Issue/PR 模板

仍建议补充：

- [ ] 原始测试证据（日志、抓包、截图）归档到 `docs/test/evidence/`
- [ ] 演示视频/动图
- [ ] 安装包（MSI/Inno Setup）与发布包校验值
- [ ] 代码静态扫描与单元测试
- [ ] 真实环境（非演示）部署验收记录

---

## 19. 许可证

本项目以 [MIT License](LICENSE) 发布。第三方组件（Qt、Vue、Element Plus、ECharts 等）遵循其各自许可证，分发前请阅读 [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md)，特别是 Qt 的 LGPL-3.0/商业许可义务。
