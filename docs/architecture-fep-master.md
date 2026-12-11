# PSST 双进程架构设计：前置机 + 主站（V2.0）

- 依据：[design.md](design.md)（V1.1 单进程基线）、[psst-prd.md](../psst-prd.md)
- 目标：把现有单进程系统拆分为「前置机」「主站」「装置模拟器」三个可独立运行的进程，前置机与主站之间仅通过 IEC 60870-5-104 通信，角色与分工在界面和配置中显式体现。
- 状态：设计稿（本轮不实施代码改造）

## 1 设计原则

1. **进程独立**：三个进程各自启停、各自配置、各自页面，任一进程重启不影响其余进程的配置与数据文件。
2. **唯一耦合点**：前置机与主站之间只有 IEC 104 报文，不共享内存、不共享数据库、不做进程内函数调用。
3. **职责单一**：前置机只做「多规约接入 + 归一化 + 转 104 上送」；主站只做「显示、处理、分析、决策」。
4. **装置可替换**：装置侧通过标准/模拟软件（Modbus 从站、MMS 模拟器、私有帧工具）接入，内置模拟器只是其中一种装置来源。
5. **复用资产**：数据模型、JSON 序列化、日志、配置、IEC104 编解码抽为公共库，避免两端重复实现。

## 2 进程划分与职责

| 进程 | 可执行文件 | 职责 | 明确不做 |
|---|---|---|---|
| 前置机 | `psst-fep.exe` | 多规约采集（Modbus TCP / MMS Mock / 私有帧）、品质与时标归一化、点表映射、104 服务端（受控站）上送、总召响应、遥控/遥调下装、通道与报文监视 | 不存历史曲线、不做告警决策、不做报表分析、不直接面向最终用户展示业务画面 |
| 主站 | `psst-master.exe` | 104 客户端（控制站）接入、实时库、告警/SOE、历史归档、曲线、报表、操作预置/执行与审计、Web 展示与事件推送 | 不直接接入 Modbus/MMS/私有帧，不感知装置规约细节 |
| 装置模拟器 | `psst-sim.exe` | 提供 Modbus TCP 从站、MMS Mock 服务端、私有帧服务端，支持点值设置与故障注入 | 不做规约转换，不保存业务数据 |

## 3 拓扑与数据流

```
┌───────────────────────┐
│ 装置 / 第三方模拟软件   │
│ Modbus 从站 :15020     │
│ MMS Mock   :11102     │
│ 私有帧      :11103     │
└──────────┬────────────┘
           │ Modbus / MMS Mock / 私有帧
           ▼
┌────────────────────────────────────────────┐
│ 前置机 psst-fep.exe                        │
│  ┌──────────┐  ┌──────────┐  ┌──────────┐  │
│  │ 规约接入  │→│ 归一化+   │→│ 104 服务端│  │
│  │ 驱动插件  │  │ 点表映射  │  │ (受控站)  │  │
│  └──────────┘  └──────────┘  └────┬─────┘  │
│  Web :18082  WS :18083              │        │
└─────────────────────────────────────┼───────┘
                                      │ IEC 104 TCP :2404
                                      ▼
┌────────────────────────────────────────────┐
│ 主站 psst-master.exe                       │
│  ┌──────────┐  ┌──────────┐  ┌──────────┐  │
│  │ 104 客户端│→│ 实时库/  │→│ 展示/分析 │  │
│  │ (控制站)  │  │ 告警/SOE │  │ /决策/报表│  │
│  └──────────┘  └──────────┘  └──────────┘  │
│  Web :18080  WS :18081                     │
└────────────────────────────────────────────┘
```

数据流：

1. 装置数据 → 前置机驱动（轮询/报告）→ `UnifiedEvent`（原始值、品质、时标、通道）
2. 前置机换算工程量，按映射表生成 104 信息体（IOA、类型、品质、CP56Time2a）
3. 前置机 104 服务端：总召全量上送；变化量按死区/变位主动上送；链路层支持 STARTDT/STOPDT/TESTFR、S 帧确认
4. 主站 104 客户端接收 → 主站实时库 → 告警/SOE/历史 → WebSocket 推送页面
5. 主站遥控/遥调 → 104 命令（预置→返校→执行）→ 前置机 → 映射到装置写命令 → 结果原路回传

## 4 IEC 104 角色与规约约定

- 角色：前置机 = 服务端（受控站/子站），监听 `2404`；主站 = 客户端（控制站），主动连接。
- 公共地址（ASDU CA）：默认 `1`，按前置机实例可配置。
- 链路参数：`k=12`、`w=8`、`t0=30s`、`t1=15s`、`t2=10s`、`t3=20s`。

### 4.1 类型映射

| 业务类型 | 前置机上送类型 | 说明 |
|---|---|---|
| 遥信（单点） | `M_SP_TB_1(30)` | 带 CP56Time2a，便于主站生成 SOE；可选 `M_SP_NA_1(1)` |
| 遥信（双点/压板） | `M_DP_TB_1(31)` | 压板控制字 0/1/2/3 按双点映射，带时标 |
| 遥测 | `M_ME_NC_1(13)` | 短浮点 + 品质描述词 QDS |
| 总召 | `C_IC_NA_1(100)` | 前置机按类型组 1/9/13（及 30/31）应答 |
| 时钟同步 | `C_CS_NA_1(103)` | 前置机可接受主站对时并回确认 |
| 遥控 | `C_SC_NA_1(45)` | 单点命令，S/E=1 预置、S/E=0 执行 |
| 遥调 | `C_SE_NC_1(50)` | 短浮点设定值，预置/执行流程同上 |
| 链路 | TESTFR/STARTDT/STOPDT | 空闲测试、启停数据传输 |

### 4.2 品质与时标

- 遥测 QDS：`OV` 越限、`IV` 无效（通道断链或解码失败）、`NT` 非当前（数据陈旧）、`SB` 被取代、`BL` 被闭锁。
- 遥信带 CP56Time2a，时标取装置时标；装置无时标时取前置机接收时标。
- 通道断链：前置机把该通道所有点置 `IV`，并按上述类型上送；主站据此产生「数据无效/链路中断」告警。

### 4.3 命令时序

```
主站                          前置机                        装置
 │ C_SC_NA_1 (S/E=1 预置)      │                              │
 │────────────────────────────►│ 校验映射/通道/权限           │
 │◄────────────────────────────│ ACT_CON 或 ACT_TERM          │
 │ C_SC_NA_1 (S/E=0 执行)      │                              │
 │────────────────────────────►│ 下发装置写命令 ─────────────►│
 │                             │◄──────────────── 写结果       │
 │◄────────────────────────────│ ACT_CON / ACT_TERM           │
```

- 预置超时默认 30s，超时或返校失败返回 `ACT_TERM` 并记录前置机操作日志。
- 遥调沿用同一流程，值域由映射表 `min/max` 约束。

## 5 点表与映射模型

### 5.1 前置机内部点（装置侧）

沿用现有 `PointDef` 字段：`point_no / name / type / channel_id / protocol / ref / unit / scale / offset / limits / group_name / raw_base`。

### 5.2 104 映射表（新增）

文件：`config/fep.mapping.csv`

| 列 | 含义 |
|---|---|
| point_no | 前置机内部点号 |
| ioa | 104 信息对象地址 |
| iec_type | 104 类型标识（30/31/13/45/50） |
| deadband | 遥测死区（工程量） |
| min_value / max_value | 遥调值域 |
| cmd_timeout_ms | 遥控/遥调预置超时 |
| enabled | 是否上送 |

示例：

```csv
point_no,ioa,iec_type,deadband,min_value,max_value,cmd_timeout_ms,enabled
1001,1001,13,0.2,,,30000,1
2001,2001,31,0,,,30000,1
1101,1101,45,0,0,1,30000,1
1102,1102,50,0,0,5000,30000,1
```

约束：`ioa` 与 `iec_type` 联合唯一；遥控/遥调点的 `ref` 必须是可写引用；映射缺失的点不上送并在前置机页面提示。

## 6 配置与目录

### 6.1 配置

| 文件 | 归属 | 内容 |
|---|---|---|
| `config/fep/app.json` | 前置机 | HTTP 18082、WS 18083、104 监听 2404、公共地址、k/w、数据库、日志、采集周期 |
| `config/fep/channels.json` | 前置机 | 装置接入通道（Modbus/MMS Mock/私有帧） |
| `config/fep/points.csv` | 前置机 | 装置侧点表 |
| `config/fep/mapping.csv` | 前置机 | 104 映射表 |
| `config/master/app.json` | 主站 | HTTP 18080、WS 18081、数据库、历史策略、日志 |
| `config/master/channels.json` | 主站 | 104 链路（前置机地址、端口、CA、k/w、重连） |
| `config/master/points.csv` | 主站 | 展示用点表（IOA ↔ 点号 ↔ 名称/单位/限值） |
| `config/master/topology/stations.json` | 主站 | 变电站、电压等级、间隔（Bay）定义 |
| `config/master/topology/equipment.json` | 主站 | 一次设备（母线/开关/刀闸/主变/线路）连接关系与布局 |
| `config/master/topology/devices.json` | 主站 | 二次装置实例（保护/测控/压板/录波/计量/安稳）与图元 |
| `config/master/topology/bindings.csv` | 主站 | 二次装置 ↔ 点 ↔ 104 IOA 绑定 |
| `config/sim/app.json` | 模拟器 | HTTP 18084、Modbus 15020、MMS Mock 11102、私有帧 11103 |
| `config/sim/points.json` | 模拟器 | 模拟装置的寄存器/线圈/信息体初值与曲线 |

主站 `channels.json` 示例：

```json
[
  {
    "id": "fep01",
    "name": "前置机 01（IEC 104 控制站）",
    "protocol": "iec104",
    "mode": "client",
    "host": "127.0.0.1",
    "port": 2404,
    "commonAddress": 1,
    "k": 12,
    "w": 8,
    "t1Ms": 15000,
    "t2Ms": 10000,
    "t3Ms": 20000,
    "enabled": true
  }
]
```

### 6.2 工程目录

```
src/
├─ common/                 公共静态库 psst_common
│  ├─ Types.h / JsonUtils.h
│  ├─ Config.{h,cpp} / Logger.{h,cpp}
│  ├─ PointTable.{h,cpp} / CsvUtil.{h,cpp}
│  └─ iec104/Iec104Codec.{h,cpp}      APCI/ASDU 编解码（从 Iec104Master 抽取）
├─ fep/                    前置机 psst-fep.exe
│  ├─ main_fep.cpp
│  ├─ driver/               ModbusTcpMaster / MmsMockMaster / PrivateFrameMaster
│  ├─ mapping/MappingTable.{h,cpp}
│  ├─ iec104/Iec104Server.{h,cpp}     104 服务端（受控站）
│  ├─ store/FepStore.{h,cpp}          最新值 + 上送队列 + 死区判定
│  └─ api/                 FepApiRouter / FepWsHub / StaticFiles
├─ master/                 主站 psst-master.exe
│  ├─ main_master.cpp
│  ├─ driver/Iec104Master.{h,cpp}     仅保留 104 客户端
│  ├─ core/                RealtimeStore / AlarmEngine / HistoryStore / AuthService
│  └─ api/                 ApiRouter / WsHub / StaticFiles
└─ simulator/              装置模拟器 psst-sim.exe
   ├─ main_simulator.cpp
   ├─ modbus/ModbusSlave.{h,cpp}
   ├─ mms/MmsMockServer.{h,cpp}
   ├─ privateframe/FrameServer.{h,cpp}
   └─ api/SimApiRouter / StaticFiles

web/
├─ shared/                 共用：styles、http、ws、组件
├─ master/                 主站页面（现有页面 + 电网拓扑 + 组态管理）
└─ fep/                    前置机页面

config/{fep,master,sim}/   三套独立配置（master 含 topology/ 组态目录）
scripts/                   build-all.ps1 / run-fep.ps1 / run-master.ps1 / run-sim.ps1
```

## 7 页面分工

| 前置机页面（18082） | 内容 |
|---|---|
| 接入总览 | 通道在线数、装置点数、104 链路状态、今日上送帧数、异常计数 |
| 通道管理 | Modbus/MMS Mock/私有帧通道启停、地址、周期、超时、重连 |
| 点表与映射 | 装置点表、104 映射（IOA/类型/死区/值域）、映射完整性校验 |
| 报文监视 | 装置侧收发帧 + 104 上送帧，按通道/方向/类型过滤、十六进制详情 |
| 104 链路 | 客户端连接数、STARTDT 状态、总召次数、S 帧窗口、对时记录 |
| 运行日志 | 操作审计、通道异常、映射错误 |

| 主站页面（18080） | 内容 |
|---|---|
| 总览 | 点总数、前置机链路在线、活动告警、运行时长 |
| 电网拓扑 | 110kV/220kV 两站单线图、一次设备状态、母线带电着色、二次装置图标与详情 |
| 组态管理 | 新增/编辑二次装置、绑定点、选择图元与位置、热加载（管理员） |
| 实时监视 | 接线图/点表实时值、品质标识 |
| 告警/SOE | 活动告警、历史告警、SOE 变位记录、确认 |
| 曲线 | 遥测历史曲线、导出 |
| 控制 | 遥控预置→返校→执行、遥调下发、操作流水 |
| 报文监视 | 104 收发帧解析 |
| 报表 | 测试用例勾选、汇总与导出 |
| 系统 | 104 链路配置（只读/管理员可改）、用户与审计 |

## 8 失效与独立运行约定

- 前置机未启动：主站 104 链路持续重连并产生「链路中断」告警，其余页面与历史查询正常。
- 主站未启动：前置机继续采集，缓存最新值（不落历史），页面显示「无客户端连接」。
- 装置通道断链：前置机该通道点置 `IV` 上送；恢复后先总召刷新再恢复主动上送。
- 模拟器重启：前置机按重连策略恢复，不重建点表；主站无感知（仅数据短暂无效）。
- 三个进程均不依赖外部数据库服务，SQLite 文件各自独立（`fep.db`、`psst.db`、`sim.db` 可选）。

## 9 端口规划

| 用途 | 端口 |
|---|---|
| 主站 HTTP / WS | 18080 / 18081 |
| 前置机 HTTP / WS | 18082 / 18083 |
| 模拟器 HTTP | 18084 |
| 前置机 IEC 104 服务端 | 2404 |
| 模拟器 Modbus TCP | 15020 |
| 模拟器 MMS Mock | 11102 |
| 模拟器私有帧 | 11103 |

## 10 CMake 目标与打包

- `psst_common`（STATIC）：类型、JSON、日志、配置、CsvUtil、Iec104Codec
- `psst-fep`：链接 common + Qt Core/Network/Sql/HttpServer/WebSockets
- `psst-master`：链接 common + Qt Core/Network/Sql/HttpServer/WebSockets
- `psst-sim`：链接 common + Qt Core/Network/Sql/HttpServer
- 前端：`web/shared` + `web/fep`、`web/master` 两个 Vite 产物，分别托管
- 打包：三个 exe + 各自 `config/`、`web/`、运行库，`windeployqt` 分别部署；提供 `run-fep.bat`、`run-master.bat`、`run-sim.bat`

## 11 实施里程碑

| 阶段 | 内容 | 验收 |
|---|---|---|
| M1 | 抽 `psst_common`，建 fep/master/sim 三个空壳目标，CMake 编译通过 | 三个 exe 可启动并输出版本 |
| M2 | 抽取 `Iec104Codec`，实现 `Iec104Server`，前置机直连模拟器 Modbus | 104 总召可全量上送，主站临时工具可解码 |
| M3 | 前置机映射表 + 死区上送 + 品质/时标 + 遥控/遥调 | 变位 SOE、死区抑制、预置/执行成功 |
| M4 | 主站切换到 104 客户端，页面改为 104 链路；历史/告警/报表沿用 | 主站仅凭 104 完成全部展示与控制 |
| M5 | 独立模拟器进程（Modbus/MMS Mock/私有帧）+ 前置机 MmsMockMaster | 模拟器独立启停，前置机跨进程接入正常 |
| M6 | 三进程联调、断链/对时/品质异常场景、打包与启动脚本 | 验收用例全部通过，交付三套启动脚本 |
| M7 | 主站电网拓扑与组态：默认两站、自动布局、装置组态接入与热加载 | 拓扑着色正确，新增装置免重启可见 |

## 12 验收用例

1. 前置机与主站分别启停，任意一方重启不影响另一方配置文件。
2. 主站发起总召，前置机按点表映射全量上送，点值与装置侧一致。
3. 装置侧遥信变位，主站收到带时标的 SOE，时标与装置一致（误差 ≤1s）。
4. 遥测越过死区上送，未越死区不产生额外报文。
5. 主站遥控预置→返校→执行成功；预置超时返回终止并记录审计。
6. 装置通道断链，前置机以 `IV` 品质上送，主站产生数据无效告警；恢复后总召刷新。
7. 模拟器独立重启，前置机自动重连，主站仅出现短暂数据无效。
8. 主站仅配置 104 通道即可完整运行，无任何装置规约依赖。

## 13 与 V1.1 的关系

- V1.1 单进程程序保留为基线实现与联调参考，不删除。
- 双进程改造按 M1–M6 推进，公共层与编解码从 V1.1 抽取，业务规则（告警、SOE、历史、权限）在主站侧复用。
- 本文档评审通过后，再更新 [design.md](design.md) 并进入代码实施。

## 14 主站电网拓扑与组态接入（M7）

### 14.1 范围与默认场景

电网拓扑属于**主站显示与分析层**，前置机不感知拓扑结构，只按 104 上送点值。

默认内置两个变电站（可在组态中增删改）：

| 变电站 | 电压等级 | 接线形式 | 主要构成 |
|---|---|---|---|
| 220kV 变电站（示例名：城东变） | 220/110/10kV | 220kV 双母线 + 母联 | 2 台主变（#1/#2）、220kV 进线 2 回、出线 2 回、110kV 出线 2 回、母联开关 1 台、母线 PT |
| 110kV 变电站（示例名：城西变） | 110/10kV | 110kV 单母线分段 + 分段开关 | 2 台主变（#1/#2）、110kV 进线 1 回、10kV 馈线 4 回、分段开关 1 台 |

两站之间以 1 回 110kV 联络线关联，用于展示跨站供电与失电传播。

二次装置类型（全部支持组态接入与图元显示）：

- 保护装置：线路保护、主变保护、母差保护
- 测控装置：间隔测控、公用测控
- 压板：保护压板、出口压板、遥控压板
- 故障录波：站级录波器、间隔录波
- 电能计量：关口表、考核表
- 安全自动装置：备自投、安稳装置
- 自定义类型：组态时可扩展图元与面板字段

新增二次装置**不需要改代码、不需要重启**：增加组态配置与点绑定后热加载，拓扑图与装置面板即时出现。

### 14.2 拓扑数据模型

层次关系：

```
Station（变电站）
└─ VoltageLevel（电压等级：220kV / 110kV / 10kV）
   └─ Bay（间隔：进线/出线/主变/母联/分段/馈线）
      ├─ PrimaryEquipment（一次设备：母线、断路器、隔离开关、接地刀闸、主变、线路、负荷）
      └─ SecondaryDevice（二次装置：保护/测控/压板/录波/计量/安稳）
           └─ PointBinding（点绑定：遥测/遥信/遥控/遥调/压板 → 104 IOA → 主站点号）
```

关键字段：

| 实体 | 字段 |
|---|---|
| Station | `id`、`name`、`voltageLevels[]`、`canvas{width,height}`、`order` |
| VoltageLevel | `id`、`name`（220kV/110kV/10kV）、`band`（纵向分层序号）、`bays[]` |
| Bay | `id`、`name`、`type`（line/transformer/coupler/section/feeder）、`order`、`templateId` |
| PrimaryEquipment | `id`、`name`、`type`（busbar/breaker/disconnector/earthSwitch/transformer/line/load）、`bayId`、`fromNode`、`toNode`、`statusPointNo`、`symbol`、`layout{x,y,rot}` |
| SecondaryDevice | `id`、`name`、`type`（protection/measure/plate/recorder/meter/automation/custom）、`stationId`、`bayId`、`model`、`vendor`、`symbol`、`layout{x,y}`、`bindings[]` |
| PointBinding | `deviceId`、`pointNo`、`pointKind`（yc/yx/yk/yt/plate）、`ioa`、`iecType`、`label` |

连接关系用**电气节点**表达：`fromNode`/`toNode` 指向节点 ID，母线按段拆节点；断路器/隔离开关合位时合并两侧节点，用于计算带电区域与失电传播。

### 14.3 组态文件

文件均位于 `config/master/topology/`：

| 文件 | 内容 |
|---|---|
| `stations.json` | 站点、电压等级、间隔及画布尺寸 |
| `equipment.json` | 一次设备、电气节点、连接关系、布局 |
| `devices.json` | 二次装置实例与图元、所属间隔 |
| `bindings.csv` | 装置点绑定（点号、点类型、IOA、104 类型、显示名） |
| `templates/*.json` | 间隔模板：线路间隔、主变间隔、母联间隔、分段间隔、馈线间隔 |

`stations.json` 示例：

```json
[
  {
    "id": "st220",
    "name": "城东变",
    "canvas": { "width": 1600, "height": 900 },
    "voltageLevels": [
      { "id": "v220", "name": "220kV", "band": 0, "bays": ["b201", "b202", "b203"] },
      { "id": "v110", "name": "110kV", "band": 1, "bays": ["b211", "b212"] }
    ]
  },
  {
    "id": "st110",
    "name": "城西变",
    "canvas": { "width": 1400, "height": 900 },
    "voltageLevels": [
      { "id": "v111", "name": "110kV", "band": 0, "bays": ["b301", "b302", "b303"] }
    ]
  }
]
```

`devices.json` 示例（新增一台线路保护，只加配置）：

```json
[
  {
    "id": "dev-201-prt",
    "name": "201 线路保护",
    "type": "protection",
    "stationId": "st220",
    "bayId": "b201",
    "model": "线路保护装置",
    "vendor": "示例厂商",
    "symbol": "protection",
    "layout": { "x": 1180, "y": 180 },
    "bindings": [
      { "pointNo": 2001, "pointKind": "plate", "ioa": 2001, "iecType": 31, "label": "保护投退压板" },
      { "pointNo": 1005, "pointKind": "yx", "ioa": 1005, "iecType": 30, "label": "断路器位置" }
    ]
  }
]
```

组态校验规则（保存时强制）：

1. 装置必须属于已存在的站与间隔，ID 全局唯一；
2. 一次设备 `fromNode`/`toNode` 必须已定义，且不得形成孤立设备；
3. 绑定点必须存在于主站点表，点类型与 `pointKind` 一致；
4. 同一 IOA + 类型不得重复绑定；
5. 图元 `symbol` 必须在图元库中，布局坐标不得越出画布。

热加载：文件 mtime 轮询（1s）+ `POST /api/topology/reload` 手动触发；加载失败保留上一版本并在组态页给出错误行号。

### 14.4 自动布局与图元

自动布局规则（配置驱动，无需手工画图）：

1. 每站独立画布，按电压等级分横向条带（220kV 在上、110kV 居中、10kV 在下）；
2. 同一电压等级内按 `Bay.order` 从左到右排列间隔列；
3. 间隔内纵向链：线路/主变 → 隔离开关 → 断路器 → 隔离开关 → 母线；
4. 母线水平贯穿对应条带，母联/分段开关置于条带中部；
5. 二次装置挂在间隔右侧「装置栏」，站级装置（录波、安稳）挂在画布底部装置栏；
6. 支持 `layout{x,y}` 手动微调，未填时由模板生成默认坐标；
7. SVG `viewBox` 自适应，支持缩放、平移、全屏。

图元库（`symbol`）：`busbar`、`breaker`、`disconnector`、`earthSwitch`、`transformer2w`、`transformer3w`、`line`、`load`、`protection`、`measure`、`plate`、`recorder`、`meter`、`automation`、`custom`。

### 14.5 实时显示与交互

着色规则：

| 状态 | 显示 |
|---|---|
| 断路器/隔离开关合位 | 红色实心 |
| 分位 | 绿色空心 |
| 母线/线路带电 | 红色加粗 |
| 失电 | 灰色 |
| 告警关联设备 | 黄色闪烁 |
| 数据无效（IV） | 灰色 + `IV` 角标 |
| 检修/闭锁 | 蓝色边框 |

- 连通性：每次开关类遥信变化，用并查集合并合位开关两侧节点，从电源点（进线、主变低压侧）出发标记带电区域，增量刷新着色。
- 交互：点击一次设备 → 间隔详情（接线、点值、告警）；点击二次装置 → 装置面板（遥测、遥信、压板状态、关联告警、按权限显示操作按钮）。
- 导航：站 → 电压等级 → 间隔 → 装置；支持按站筛选、告警定位（自动展开并闪烁目标设备）。
- 性能目标：两站约 60 个间隔、300 个点，状态刷新 ≤1s，采用 SVG 增量更新而非整图重绘。

### 14.6 新增二次装置流程（组态接入）

1. 组态管理页新增装置：选择站、电压等级、间隔、类型、型号、厂商、图元；
2. 绑定点：从主站点表勾选，或导入 `bindings.csv`（点号、点类型、IOA、104 类型、显示名）；
3. 位置：使用模板默认位置，或填写 `layout{x,y}` 微调；
4. 保存：写入 `devices.json` 与 `bindings.csv`，触发热加载；
5. 拓扑与导航即时出现该装置，面板数据来自 104 实时值。

若绑定的点尚不存在：页面提示缺失点号，需先在前置机映射与主站点表补齐，再完成绑定。主站始终只消费 104 数据，不直接访问装置规约。

### 14.7 接口

| 方法 | 路径 | 说明 |
|---|---|---|
| GET | `/api/topology/summary` | 站点数、间隔数、装置数、异常绑定数 |
| GET | `/api/topology/stations` | 站点与电压等级、间隔树 |
| GET | `/api/topology/stations/<id>` | 单站拓扑（设备、节点、布局） |
| GET | `/api/topology/devices?stationId=&bayId=` | 二次装置列表 |
| GET | `/api/topology/devices/<id>` | 装置详情与绑定点实时值 |
| POST/PUT/DELETE | `/api/topology/devices[/<id>]` | 装置组态增删改（admin） |
| GET/PUT | `/api/topology/bindings` | 绑定查询与批量保存（admin） |
| POST | `/api/topology/reload` | 手动热加载（admin） |

WebSocket 事件：`topology`（组态结构变更，前端重建图）、`topologyState`（开关/带电/告警增量，前端局部着色）。

### 14.8 验收用例

1. 首次启动即显示 220kV 双母线站与 110kV 单母分段站，接线与间隔数量符合默认配置。
2. 断路器/隔离开关变位后，母线带电颜色与失电范围在 1s 内正确变化。
3. 通过组态新增一台保护装置并绑定 3 个点，不重启、不改代码，5s 内出现在拓扑与导航。
4. 点击二次装置，面板显示的遥测/遥信/压板值与 104 上送一致，越限/告警标记正确。
5. 绑定不存在的点或重复 IOA 时，保存被拒绝并提示具体错误。
6. 修改 `devices.json` 后热加载生效；配置损坏时保留上一版本并提示错误。

