# PSST 系统设计说明

- 依据：[psst-prd.md](../psst-prd.md)（V1.1）
- 系统全称：电力 SCADA 演示及二次规约测试系统
- 技术基线：Qt6 (C++) + QtHttpServer + QWebSocketServer + SQLite + Vue3 + Element Plus（静态构建产物由后端托管）
- 设计范围：单机部署、插件化前置、统一实时库、六遥业务、告警/SOE、历史归档、报文监视、内置仿真、压板监测（DL/T 860 MMS 接口预留，V1.1 以内置仿真 IED 闭环）
- 架构演进：前置机 + 主站 + 装置模拟器三进程方案见 [architecture-fep-master.md](architecture-fep-master.md)（V2.0）

> 免责：仅用于研发调试、协议学习与演示验证，禁止用于电力生产调度，禁止对真实硬压板远程投切。

## 1 技术栈落地

| PRD 选型 | 本设计落地 | 说明 |
|---|---|---|
| 前置通信 C++/Python | **C++ (Qt6)** | 统一单进程，禁止 Python/Go/Electron |
| IEC61850 MMS / libiec61850 | **IProtocolDriver 接口 + Ied61850MockDriver** | V1.1 接口预留，仿真驱动产生等价事件；真实接入采用独立网关进程（授权隔离），详见 [iec61850-gateway-design.md](iec61850-gateway-design.md) |
| IEC104 / libiec60870 | **Iec104Master（自研 APCI/ASDU 子集）** | 总召、单/双点遥信、归一化/短浮点遥测、单/双点遥控、S 帧确认 |
| Modbus TCP / pymodbus | **ModbusTcpMaster（自研，功能码 1/2/3/4/5/6/16）** | 轮询问答，支持 32 位、浮点、字节序 |
| 实时库 | `RealtimeStore`（QHash + QReadWriteLock） | 全系统唯一数据源，进程内共享 |
| Web 服务 | `QHttpServer` + `QWebSocketServer` | HTTP API 与事件推送分离端口 |
| 前端 | Vue3 + Element Plus + ECharts + Vite | 构建产物 `web/dist`，运行期由后端静态托管 |
| 持久化 | SQLite（QtSql QSQLITE） | 点表、告警、SOE、历史、操作审计、报文摘要 |
| SCL 解析 | QXmlStreamReader | 仅提取 LN/DO/DA 引用，支持 CSV 映射 |

运行形态：单个 `PSST.exe` 进程，内置 HTTP 服务；客户本机浏览器访问 `http://127.0.0.1:18080`，不依赖任何外部运行时。

## 2 总体架构

```
外部设备 RTU/PLC/压板IED          内置仿真服务 SimulationService
        │                                  │
        ├──────────────┬───────────────────┘
        ▼              ▼
┌─────────────────────────────────────────────┐
│ DriverManager（插件化前置）                  │
│  ├ ModbusTcpMaster   ├ Iec104Master          │
│  └ Ied61850MockDriver(MMS 接口预留)          │
└───────────────┬─────────────────────────────┘
                │ UnifiedEvent（统一事件）
┌───────────────▼─────────────────────────────┐
│ SCADA 核心服务                               │
│  ├ RealtimeStore  实时内存点库（唯一数据源）  │
│  ├ AlarmEngine    告警引擎                   │
│  ├ SoeService     变位/事件顺序记录           │
│  ├ HistoryStore   历史归档（SQLite）          │
│  └ AuditService   操作审计                    │
└───────────────┬─────────────────────────────┘
                │
┌───────────────▼─────────────────────────────┐
│ ApiRouter(REST) + WsHub(WebSocket 推送)      │
│         静态资源托管 web/dist                 │
└─────────────────────────────────────────────┘
```

### 2.1 线程模型

| 线程 | 承载对象 | 规则 |
|---|---|---|
| 主线程 | QHttpServer、WsHub、ApiRouter、RealtimeStore 写入口 | 所有 REST/WS 回调在此线程 |
| 通道线程（每通道 1 个 QThread） | 一个 IDriver 实例 | 阻塞式 socket 收发放线程内，结果通过事件回调回到主线程 |
| 归档线程 | HistoryStore 定时批量写 | 队列消费，避免阻塞采集 |

- RealtimeStore 使用 QReadWriteLock；驱动线程只投递 `UnifiedEvent`，由主线程统一入 store。
- 告警、SOE、WS 推送均在主线程串行处理，保证顺序一致。

## 3 目录结构

```
SCADA/
├─ CMakeLists.txt
├─ psst-prd.md
├─ docs/design.md                 ← 本文件
├─ config/
│  ├─ app.json                    服务端口、数据库路径、采集周期
│  ├─ channels.json               通道清单（协议、IP、端口、点表映射）
│  ├─ points.csv                  默认测试点表
│  └─ users.json                  账号/角色/口令（演示用）
├─ src/
│  ├─ main.cpp
│  ├─ framework/                  公共层（配置/日志，业务不修改）
│  │  ├─ Config.{h,cpp}
│  │  └─ Logger.{h,cpp}
│  ├─ core/
│  │  ├─ Types.h                  统一数据结构
│  │  ├─ RealtimeStore.{h,cpp}
│  │  ├─ AlarmEngine.{h,cpp}
│  │  ├─ HistoryStore.{h,cpp}
│  │  └─ AuthService.{h,cpp}
│  ├─ driver/
│  │  ├─ IProtocolDriver.h
│  │  ├─ DriverManager.{h,cpp}
│  │  ├─ ModbusTcpMaster.{h,cpp}
│  │  ├─ Iec104Master.{h,cpp}
│  │  └─ Ied61850MockDriver.{h,cpp}
│  ├─ sim/
│  │  └─ SimulationService.{h,cpp}   Modbus 从站 + 压板 IED 模拟
│  └─ api/
│     ├─ ApiRouter.{h,cpp}
│     ├─ WsHub.{h,cpp}
│     └─ StaticFiles.{h,cpp}
├─ web/                            Vue3 + Element Plus（Vite）
│  ├─ package.json / vite.config.js / index.html
│  └─ src/{main.js,router,api,layout,views,components,assets}
├─ scripts/
│  ├─ build.ps1                   前端兜底构建 + CMake/Ninja 编译 + windeployqt 部署
│  └─ run.ps1                     以工程根目录为工作目录启动程序
├─ build.bat                       一键构建（内部 Bypass 执行策略）
├─ run.bat                         一键启动（不受 PowerShell 执行策略限制）
└─ build/                          编译输出（不入库）
```

## 4 统一数据模型

### 4.1 点类型

`YC` 遥测、`YX` 遥信、`YK` 遥控、`YT` 遥调、`YM` 遥脉、`YV` 遥视。

### 4.2 点表定义 PointDef（config/points.csv）

| 字段 | 说明 |
|---|---|
| point_no | 平台点号（唯一，如 1001） |
| name | 测点名称 |
| type | YC/YX/YK/YT/YM/YV |
| channel_id | 所属通道 |
| protocol | modbus / iec104 / iec61850 |
| ref | 协议引用：`40001` / `IOA=100;TYPE=M_SP_NA_1` / `GGIO1$N.Ind.stVal` |
| unit | 单位 |
| scale / offset | 工程值换算：eng = raw*scale + offset |
| limit_hh / limit_h / limit_l / limit_ll | 越限阈值 |
| group_name | 分组 |
| raw_base | 遥信控制字基数（压板点使用 0/1/2/3） |

### 4.3 运行值 PointValue

```json
{
  "pointNo": 1001, "name": "1号主变A相电压", "type": "YC",
  "protocol": "iec61850", "ref": "MMXN1$MX.Mag.f",
  "raw": 220.15, "value": 220.15, "quality": "valid",
  "timestamp": "2026-12-11T15:00:00.123", "channelId": "ch01",
  "soe": false, "alarmLevel": ""
}
```

品质枚举：`valid / invalid / questionable / timeout / comm_fail / not_init`。

### 4.4 统一事件 UnifiedEvent（驱动 → 核心）

```json
{
  "pointNo": 1001, "channelId": "ch01", "protocol": "iec61850",
  "raw": 1, "quality": "valid",
  "timestamp": "2026-12-11T15:00:00.123",
  "rawFrame": "\\x03\\x00\\x00...", "frameDir": "rx",
  "meta": {"cause": "report", "reportRef": "RPT_GGIO1"}
}
```

### 4.5 告警与 SOE

- 告警记录：`id, pointNo, level(1-4), type(limit/change/comm/device/control/decode), text, value, occurTime, ackTime, ackUser, recoverTime, state(active/acked/recovered)`
- SOE 记录：`id, pointNo, oldValue, newValue, rawValue, quality, occurTime, receiveTime, channelId`
- 压板控制字 2/3 → 故障告警（level 2）；变位 → 普通遥信告警（level 3）。

## 5 前置插件设计

### 5.1 接口 IProtocolDriver

```cpp
class IProtocolDriver : public QObject {
  Q_OBJECT
public:
  virtual bool start(const ChannelConfig&) = 0;   // 建链/启动采集
  virtual void stop() = 0;
  virtual bool writePoint(const PointDef&, double value) = 0;  // YK/YT 下发
  virtual QJsonObject statistics() const = 0;     // 收发速率/异常计数
signals:
  void eventReceived(const UnifiedEvent&);        // 采集事件
  void rawFrame(const RawFrame&);                 // 报文日志
  void linkStateChanged(const QString& channelId, bool online, const QString& reason);
  void commandResult(const QString& channelId, int pointNo, bool ok, const QString& message);
};
```

公共通道字段：`id, name, protocol, host, port, timeoutMs, retryMs, enabled, points[]`。

### 5.2 Modbus TCP 主站

- 建链：TCP 连接，事务号自增，按点表组批量读取（3/4 区保持/输入寄存器，1/2 区线圈/离散量）；
- 解码：u16/s16/u32/f32 + 字节序 ABCD/CDAB/BADC/DCBA；
- 下发：YC 只读；YK 用 5/6/16（写单线圈/单寄存器），YT 用 6/16；
- 异常：超时、MBAP 异常码、长度不符 → 品质 `timeout/invalid` + 通信告警。

### 5.3 IEC 60870-5-104 主站

- APCI：I/S/U 帧，序列号确认，k=12/w=8 窗口，`STARTDT act` 建链，`TESTFR` 心跳；
- 总召：`C_IC_NA_1(100)` 激活 → 接收 `M_SP_NA_1(1) / M_DP_NA_1(3) / M_ME_NA_1(9) / M_ME_NC_1(13)`；
- 遥控：`C_SC_NA_1(45) / C_DC_NA_1(46)` 预置（SE=1）→ 返校 → 执行（SE=0），失败回滚并告警；
- 遥调：`C_SE_NC_1(50)`；
- 时标解析：CP56Time2a，生成 SOE。

### 5.4 DL/T 860 MMS 驱动（接口预留 + 仿真）

V1.1 由 `Ied61850MockDriver` 承担：

1. 按 CSV 映射把 `ref`（如 `GGIO1$N.Ind.stVal`）绑定到点号；
2. 以 Report 节奏推送 `dchg` 变化事件，携带品质 `q`、时标 `t`；
3. 生成伪 MMS 报文日志（十六进制 + 解码字段），供报文监视器与测试报告使用；
4. 断链/报告超时/解码失败注入能力由仿真控制面板触发。

后续接入真实 IED：采用**独立网关进程**方案，`RemoteIec61850Driver` 实现同一 `IProtocolDriver` 接口，经本机 TCP + JSON 访问 `iec61850-gateway.exe`；libiec61850 仅存在于网关进程，主程序不链接任何 GPL 代码。详细设计见 [iec61850-gateway-design.md](iec61850-gateway-design.md)。

## 6 内置仿真

| 仿真对象 | 实现 | 可控项 |
|---|---|---|
| Modbus 从站 | `QTcpServer` + 寄存器区 | 点位值、斜坡、随机、通信中断 |
| 压板监测 IED | 事件发生器（走 MockDriver 通道） | 控制字 0/1/2/3、电压斜坡、品质异常、停止报告、断链 |
| IEC104 从站 | V1.1 预留（外部 IED 或 Mock 提供） | — |

## 7 REST API 清单（前缀 `/api`）

| 方法 | 路径 | 说明 | 权限 |
|---|---|---|---|
| POST | /auth/login | 登录，返回 token 与角色 | 匿名 |
| POST | /auth/logout | 退出 | 登录 |
| GET | /auth/me | 当前用户 | 登录 |
| GET | /system/status | 版本、端口、通道统计、库状态 | 登录 |
| GET | /channels | 通道列表 | 登录 |
| POST/PUT/DELETE | /channels[/{id}] | 通道增改删 | 管理员 |
| POST | /channels/{id}/start\|stop | 启停通道 | 测试操作员 |
| GET | /points | 点表查询（type/keyword 过滤） | 登录 |
| POST | /points/import | CSV 导入 | 测试操作员 |
| GET | /points/export | CSV 导出 | 测试操作员 |
| GET | /realtime/snapshot | 全量实时值 | 登录 |
| GET | /realtime/{pointNo} | 单点实时值 | 登录 |
| POST | /control/yk/preset | 遥控预置 | 测试操作员 |
| POST | /control/yk/execute | 遥控执行/取消 | 测试操作员 |
| POST | /control/yt | 遥调下发 | 测试操作员 |
| GET | /alarms | 告警分页（level/state/时间） | 登录 |
| POST | /alarms/{id}/ack | 告警确认 | 测试操作员 |
| GET | /soe | SOE 列表 | 登录 |
| GET | /history | 历史曲线数据 | 登录 |
| GET | /history/export | 历史 CSV 导出 | 测试操作员 |
| GET | /messages | 报文日志（channel/protocol/limit） | 登录 |
| POST | /sim/{target}/start\|stop | 启用/停止仿真 | 测试操作员 |
| POST | /sim/point | 设置仿真点值 | 测试操作员 |
| POST | /sim/fault | 注入故障（断链/品质异常/报告丢失） | 测试操作员 |
| POST | /reports/generate | 生成测试报告（JSON/CSV） | 测试操作员 |

统一响应：`{"code":0,"message":"ok","data":...}`；鉴权头 `Authorization: Bearer <token>`。

## 8 WebSocket 推送

- 地址：`ws://127.0.0.1:18081/ws`
- 服务端 → 客户端：

```json
{"type":"point","data":{"pointNo":1001,"value":220.1,"quality":"valid","timestamp":"..."}}
{"type":"alarm","data":{...}}
{"type":"soe","data":{...}}
{"type":"message","data":{"channelId":"ch01","protocol":"iec61850","dir":"rx","hex":"...","summary":"..."}}
{"type":"channel","data":{"id":"ch01","online":true}}
```

- 客户端 → 服务端：`{"type":"subscribe","points":[1001,1002]}`（缺省全量）。

## 9 SQLite 表结构

```sql
CREATE TABLE point_def(point_no INTEGER PRIMARY KEY, name TEXT, type TEXT,
  channel_id TEXT, protocol TEXT, ref TEXT, unit TEXT, scale REAL DEFAULT 1,
  offset REAL DEFAULT 0, limit_hh REAL, limit_h REAL, limit_l REAL, limit_ll REAL,
  group_name TEXT, raw_base INTEGER DEFAULT 0);
CREATE TABLE alarm(id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER,
  level INTEGER, type TEXT, text TEXT, value REAL, occur_time TEXT,
  ack_time TEXT, ack_user TEXT, recover_time TEXT, state TEXT);
CREATE TABLE soe(id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER,
  old_value REAL, new_value REAL, raw_value INTEGER, quality TEXT,
  occur_time TEXT, receive_time TEXT, channel_id TEXT);
CREATE TABLE history(id INTEGER PRIMARY KEY AUTOINCREMENT, point_no INTEGER,
  value REAL, quality TEXT, ts TEXT);
CREATE INDEX idx_history_ts ON history(point_no, ts);
CREATE TABLE audit(id INTEGER PRIMARY KEY AUTOINCREMENT, user TEXT, action TEXT,
  target TEXT, detail TEXT, ts TEXT);
CREATE TABLE message_log(id INTEGER PRIMARY KEY AUTOINCREMENT, channel_id TEXT,
  protocol TEXT, dir TEXT, hex TEXT, summary TEXT, ts TEXT);
```

归档策略：YC 周期归档（默认 5 s，变化率超阈值立即归档）；YX/SOE 变位即归档；历史默认保留 30 天（可配置）。

## 10 前端设计

### 10.1 路由与页面（对应 PRD 4.6）

| 路由 | 页面 | 要点 |
|---|---|---|
| /login | 登录 | 表单校验、角色存储 |
| / | 总览 | 通道在线率、告警统计、最新 SOE |
| /channels | 通道配置 | 表格 + 抽屉编辑；DL/T860 支持 SCL 上传、报告订阅配置 |
| /points | 点表管理 | 搜索/分组/导入导出；压板点显示控制字映射 |
| /diagram | 主接线组态 | SVG 一次接线；压板四色（投入绿/退出灰/不确定黄/故障红）+ 回路电压 |
| /control | 六遥操作 | 遥控预置→返校→执行三步、遥调下发、操作流水 |
| /curves | 实时曲线 | 多选遥测、时间窗、ECharts 缩放 |
| /alarms | 告警与 SOE | 实时告警、历史查询、确认、SOE 列表 |
| /messages | 报文监视器 | 原始十六进制 + 解码摘要，按协议着色，暂停/过滤/导出 |
| /simulation | 仿真控制 | 启停、点值设置、故障注入 |
| /reports | 测试报告 | 用例勾选、生成并下载 |

### 10.2 结构约定

```
web/src/
├─ main.js / App.vue
├─ router/index.js        路由 + 登录守卫
├─ api/http.js            fetch 封装（token、统一错误）
├─ api/modules.js         各业务接口
├─ api/ws.js              WebSocket 客户端（自动重连、订阅分发）
├─ layout/MainLayout.vue  侧边栏 + 顶栏 + 告警角标
├─ components/            PointTable、AlarmTable、StatusTag、DiagramSvg
└─ views/                 上述页面
```

配色：深蓝工业风（#0f2740 底、#1f6feb 主色、状态色 绿#2ea043 灰#8b949e 黄#d29922 红#da3633），不含任何电网企业标识与专有名词。

## 11 配置与运行

`config/app.json`：

```json
{
  "http": {"host": "0.0.0.0", "port": 18080},
  "ws": {"port": 18081},
  "web": {"dir": "web/dist"},
  "db": {"path": "data/psst.db", "historyDays": 30},
  "collect": {"defaultPeriodMs": 1000, "historyPeriodMs": 5000},
  "log": {"dir": "logs", "level": "info"}
}
```

启动流程：读配置 → 初始化 SQLite 与点表（首次导入 CSV）→ 启动驱动/仿真 → 启动 HTTP/WS → 输出访问地址。

## 12 构建与打包流水线

1. 前端：`npm ci && npm run build` → `web/dist`（`build.ps1` 在 dist 缺失时自动执行）
2. 后端：`cmake -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH=<Qt>/lib/cmake` → `cmake --build`
3. 产物布局：`build/psst.exe + build/web/dist + build/config + build/data + build/logs`（config 与 web/dist 由 POST_BUILD 自动同步）
4. 依赖：`windeployqt --no-translations` 拷贝 Qt 运行库到 `build/`
5. 启动脚本：`run.bat` 或 `scripts/run.ps1` 启动 exe，浏览器访问 `http://127.0.0.1:18080`
   - 若 PowerShell 提示“禁止运行脚本”，使用 `run.bat` / `build.bat`，或执行
     `powershell -ExecutionPolicy Bypass -File .\scripts\run.ps1`
6. Qt 版本注意事项：Qt 6.8 的 `QHttpServer` 通过 `bind(QTcpServer*)` 绑定监听，不再使用 `listen()`；Modbus 遥控采用异步下发，执行结果经 WebSocket 与告警模块回传

## 13 版本与风险

- V1.1 交付：Modbus/IEC104/MMS(仿真) 采集、六遥、告警 SOE、历史、报文日志、Web 画面、内置仿真、CSV 导出；
- V1.2：报文回放、自动测试脚本、PDF 报告；
- V1.3：DNP3/DL/T645、协议一致性比对；
- 风险：真实 61850 互操作需 libiec61850 与真机联调；IEC104 时序需现场抓包校准；闭源交付需先解决 QtHttpServer（GPLv3-only）与 61850 协议栈授权（商业授权或独立网关隔离）；本平台无等保与调度资质。
