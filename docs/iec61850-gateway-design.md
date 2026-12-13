# DL/T 860（IEC 61850）MMS 接入网关设计

- 依据：[design.md](design.md)（V1.1 单进程基线）、[architecture-fep-master.md](architecture-fep-master.md)（V2.0 双进程）、[psst-prd.md](../psst-prd.md)
- 状态：设计稿（不含代码改造）
- 核心结论：**协议栈只存在于独立网关进程**。主程序/前置机不链接任何 GPL 代码，授权模式（商业授权 / GPL 源码交付）只影响网关产物，不影响主程序。

> 实现说明：本设计描述的是基于 libiec61850 的完整网关方案，尚未实现。当前仓库已提供**不依赖第三方协议栈的最简 MMS 实现**：装置模拟器 `psst-sim` 在 102 端口提供 Initiate/Read/Write/GetNameList/Conclude 服务，前置机 `psst-fep` 以 `iec61850` 通道完成周期读写；不含报告、SCL、文件服务与 GOOSE/SV。详见 [README.md](../README.md) 第 10.5 节。

## 1 目标与约束

### 1.1 目标

1. 用 libiec61850 实现 MMS 客户端：关联、模型浏览、报告订阅（BRCB/URCB）、读写、定值/控制（SBO/直控）、文件服务。
2. 把协议栈隔离在独立进程 `iec61850-gateway.exe`，主程序经本机 TCP + JSON 访问，保持 `IProtocolDriver` 抽象不变。
3. 同一套网关接口同时服务 V1.1 单进程主程序与 V2.0 前置机，避免二次改造。
4. 支持授权切换：购买商业授权后网关可直接闭源交付；GPL 模式下网关独立分发并附源码。

### 1.2 硬约束

- 技术栈固定 Qt6(C++) + MinGW 13.1 + CMake/Ninja；禁止 Python/Go/Electron。
- 不修改公共框架的 HTTP/日志/实时库模块；61850 只新增驱动与网关子工程。
- 主程序侧代码不得包含 libiec61850 头文件、不得链接其库。
- 不含 GOOSE/SV（Windows 需 Npcap 与管理员权限，列为后续独立议题）。

### 1.3 范围

| 本期（V1.1 接入） | 后续 |
|---|---|
| MMS 关联/断开/重连、模型浏览、点绑定 | SCL 离线导入（ICD/CID/SCD） |
| BRCB/URCB 报告（dchg/qchg/gi/intgPd）、报告断号恢复 | 文件服务（读取 CID/COMTRADE） |
| 读写、YK/YT 控制（SBO 与直控） | IED 服务端仿真（替代 MMS Mock） |
| 报文解码摘要、状态统计、故障注入 | GOOSE/SV 订阅（需 Npcap） |

## 2 总体架构

```
┌──────────────────────────────────────────────┐
│ psst.exe（V1.1） / psst-fep.exe（V2.0）        │
│  DriverManager ─ RemoteIec61850Driver         │
│  仅 Qt LGPL 模块，不含任何 GPL 代码             │
└──────────────────┬───────────────────────────┘
                   │ 本机 TCP 127.0.0.1:19002
                   │ NDJSON（请求/响应/事件）
┌──────────────────▼───────────────────────────┐
│ iec61850-gateway.exe（独立进程）              │
│  IPC Server ─ SessionManager ─ 每通道线程      │
│  libiec61850（GPLv3 或商业授权）               │
└──────────────────┬───────────────────────────┘
                   │ MMS / TCP 102（可多条通道）
                   ▼
              现场 IED 装置
```

### 2.1 进程职责

| 进程 | 职责 | 明确不做 |
|---|---|---|
| 主程序/前置机 | 点表映射、工程量换算、告警/SOE、历史、Web、通道启停 | 不解析 MMS、不链接协议栈 |
| 网关 | 关联管理、模型/报告/控制/文件、报文摘要、重连 | 不存历史、不做告警决策、不托管网页面 |
| 仿真器（可选） | `--mode server` 提供内置 IED，支持点值/品质/断链注入 | 不参与真实生产控制 |

### 2.2 端口规划（在既有规划上新增）

| 用途 | 端口 |
|---|---|
| 网关 IPC | 19002（可配置，仅本机） |
| IED MMS | 102（现场装置） |
| 既有主站/前置机/模拟器 | 18080-18084、2404、15020、11102/11103 不变 |

### 2.3 现有代码接入点

- 新增 `src/driver/RemoteIec61850Driver.{h,cpp}`，实现 [IProtocolDriver.h](../src/driver/IProtocolDriver.h)。
- [DriverManager.cpp](../src/driver/DriverManager.cpp) 的 `createDriver()` 增加分支：`protocol=iec61850` 且 `extra.transport=gateway` 时创建远程驱动，否则沿用 [Ied61850MockDriver.cpp](../src/driver/Ied61850MockDriver.cpp)。
- `UnifiedEvent` / `RawFrame` / `linkStateChanged` / `commandResult` 信号语义不变，实时库、告警、历史、WsHub 零改动。

## 3 授权与交付边界

### 3.1 两种授权模式

| | 模式 A：商业授权 | 模式 B：GPL 隔离 |
|---|---|---|
| 网关源码 | 可闭源 | 必须随二进制提供完整源码 |
| 主程序 | 闭源 | 闭源（凭进程边界隔离） |
| 交付物 | 网关 exe + 商业许可声明 | 网关 exe + GPLv3 文本 + 源码包 |
| 切换成本 | 更换构建产物与许可文件，接口不变 | 同左 |

推荐：**先按模式 B 完成架构与验证，采购商业授权后直接切模式 A**。两种模式的代码完全相同，差异只在打包清单。

### 3.2 隔离成立的必要条件（合规关键）

1. 网关可独立运行、有独立价值，不依赖主程序内部实现。
2. IPC 使用通用、公开、稳定的 JSON 协议，不共享内存、不做进程内回调、不动态加载网关代码。
3. 主程序对网关的实现无假设，可被第三方同类网关替换（这也是后续换国产商业栈的接口）。
4. 网关独立仓库、独立版本、独立产物；主程序仓库不含其源码。
5. 隔离结论需法务书面确认，不能仅凭技术判断对外承诺。

### 3.3 与 QtHttpServer 的关系（独立前置项）

当前主程序使用 `QHttpServer`，其在 Qt 开源授权下为 **GPLv3-only**，与 libiec61850 同类问题。**即使 61850 完成隔离，闭源交付仍会被 QtHttpServer 阻断**。该项属于独立工作流，需在商业交付前完成（替换为 `QTcpServer` 自实现或 MIT 许可的 HTTP 层），不在本文范围内。

### 3.4 仿真器授权策略

若仿真器使用 libiec61850 服务端，则作为**单独分发的 GPL 工具**（附源码），或纳入商业授权覆盖；不得与主程序打包为同一闭源产物。

## 4 主程序侧设计

### 4.1 RemoteIec61850Driver

- 构造：`ChannelConfig` + 点列表；`start()` 建立 IPC 连接并调用 `channel.open`，注册点绑定。
- 事件映射：
  - `point` → 组装 `UnifiedEvent`（`protocol=iec61850`，`raw` 原始值，`scale/offset` 取自点表，`timestamp` 用报告时标），发 `pointEvent`。
  - `frame` → `RawFrame`，发 `frameCaptured`。
  - `channel` → `setOnline()`，发 `linkStateChanged`。
  - 控制结果 → `commandResult`。
- `statistics()`：合并 `channel.status` 的 rtt、报告数、错误数、重连次数。
- 断线期间把点位事件置 `quality=invalid`（由网关补发或驱动本地生成）。

### 4.2 控制流程

`writePoint()` 返回"已受理"，最终结果走 `commandResult`：

```
select（SBO）→ operate → 结果回传
直控模式：直接 operate
失败/超时：取消预置，返回错误码并记告警
```

YK 映射 SPC/DPC（bool，压板按 `rawBase` 处理双点），YT 映射 APC/ASG/INC（float/int）。预置超时默认 30s，可配置。

### 4.3 配置扩展（向后兼容）

`channels.json` 现有字段保持不变，`host/port` 仍表示 IED 地址；网关端点与报告配置放入 `extra`：

```json
{
  "id": "ch02",
  "name": "压板监测 IED",
  "protocol": "iec61850",
  "host": "192.168.1.10",
  "port": 102,
  "timeoutMs": 4000,
  "retryMs": 5000,
  "enabled": true,
  "extra": {
    "transport": "gateway",
    "defaultLd": "TEMPLATE",
    "gateway": {
      "host": "127.0.0.1",
      "port": 19002,
      "autoStart": true,
      "exe": "gateway/iec61850-gateway.exe",
      "token": ""
    },
    "reports": [
      { "rcb": "TEMPLATE/LLN0$BR$RPT_GGIO1", "trgOps": ["dchg", "gi"], "intgPdMs": 0, "bufTimeMs": 100 }
    ],
    "control": { "mode": "sbo", "selectTimeoutMs": 30000 }
  }
}
```

`extra.transport` 缺省为 `mock`，现有演示行为不变。

### 4.4 网关生命周期

- `autoStart=true`：主程序用 `QProcess` 启动网关，`sys.hello` 握手 3s，5s 心跳，连续 3 次失败重启；60s 内超过 5 次则置通道离线并告警。
- 外部托管：`autoStart=false`，网关按 Windows 服务或手工启动，主程序仅连接。
- 停止：最后一个通道关闭后延迟退出（可配置），避免频繁启停。

## 5 网关内部设计

### 5.1 模块划分

| 模块 | 职责 |
|---|---|
| `IpcServer` | NDJSON 分帧、请求路由、响应与事件发送、限流 |
| `SessionManager` | 通道注册、线程归属、生命周期、统计汇总 |
| `Iec61850Session` | 单通道：IedConnection 生命周期、模型、报告、控制、文件 |
| `PointBinder` | ref 解析、类型/FC 校验、报告值解码 |
| `FrameReporter` | 解码摘要与可选原始报文钩子 |
| `SclImporter` | SCL 解析与候选点生成（后续阶段） |
| `IedServerMode` | 服务端仿真（可选） |

### 5.2 线程模型

- Qt 主线程：IPC 收发与 JSON 序列化。
- 每通道一个工作线程，独占 `IedConnection`；命令经队列投递，禁止跨线程直接调用 libiec61850。
- 报告回调在库内部线程触发，只做值解码与入队，再投递主线程发送，避免阻塞。
- 单网关支持多通道（目标 ≥10，压测 ≥20）。

### 5.3 连接状态机

```
Disconnected → Connecting → Associated → ModelReady → Reporting
      ↑              │            │           │
      └── Reconnect ←┴─ Fault ←───┴───────────┘
```

- 退避：`retryMs` 起，指数增长至上限，±20% 抖动。
- 重连成功：重读 RCB 实际值，恢复 `rptEna` 状态，按需触发 GI，重发通道事件。
- 报告断号（`sqNum` 不连续）触发 GI；`confRev` 变化重建数据集绑定并告警。

### 5.4 模型浏览与点绑定

- `model.browse` 遍历逻辑设备/LN/DO/DA 与 RCB 列表，输出候选点（含 FC、IEC 类型、数据集归属）。
- `points.bind` 接收点号到 `ref` 的绑定，校验对象存在性与类型，失败项逐条返回原因。
- 绑定结果仅在网关内存保存；点表以主程序 CSV 为准，网关不持久化业务点表。

### 5.5 报告订阅

- 支持 BRCB（`$BR$`）与 URCB（`$RP$`）。
- 启用前读取 `DatSet/TrgOps/OptFlds/IntgPd/BufTm`，按配置写回；启用后校验 `RptEna=true`。
- 报告字段：`sqNum`、`confRev`、`timeOfEntry`、`datSet`、各成员值与时标/品质。
- 不支持的报告配置变更（如装置拒绝 `OptFlds`）降级重试一次并记录。

### 5.6 控制

- 优先 SBO：`select` → 校验 `selectId` 与超时 → `operate` → 等待 `CommandTermination`。
- 支持直控（装置不支持 SBO 时）；`AddCause` 映射为错误码（闭锁、选择超时、对象不支持、值越限等）。
- 操作全程记录日志；控制点必须先在点表标记为 YK/YT 才允许下发。

### 5.7 SCL 导入（后续）

- 支持 ICD/CID/SCD：解析 LD/LN/DO/DA、DataSet、RCB。
- 输出候选点清单（ref、FC、IEC 类型、建议点类型），由用户确认后写入 CSV。
- 文件来源：本机路径或 IPC 上传（Base64，限制 20MB）。

### 5.8 文件服务（后续）

- 列目录、读取文件（CID/CFG/COMTRADE），单文件上限 10MB，落地网关工作目录。
- 路径白名单，禁止 `..` 越界；仅管理员操作可触发。

### 5.9 报文捕获能力边界

- 首期提供**解码摘要**（服务类型、对象引用、结果、序号），保证报文监视页面可用。
- 原始 MMS BER 十六进制依赖库的报文钩子能力（随版本不同），P1 阶段验证；不可用则退化为 pcap 抓包辅助，不在产品内承诺。
- 帧事件限流：上限 200 条/秒，环形缓冲 1000 条，超出丢弃最早并计数。

### 5.10 服务端仿真模式（可选）

- `iec61850-gateway.exe --mode server --scl <cid>` 提供内置 IED，支持 `sim.setValue / sim.setQuality / sim.setLinkDown / sim.reportEnable`。
- 用于替代 V2.0 的 MMS Mock；作为独立 GPL 工具分发或由商业授权覆盖。

## 6 IPC 协议

### 6.1 传输与分帧

- TCP，仅监听 `127.0.0.1`，默认 19002。
- UTF-8 NDJSON：一行一个 JSON 对象；单行上限 8MB；非法 JSON 直接断链并记录。
- 可选 `token`（配置项）：首个请求需携带，校验失败断开。

### 6.2 信封

```json
{"v":1,"type":"req","id":"ch02-0001","method":"channel.open","params":{}}
{"v":1,"type":"res","id":"ch02-0001","ok":true,"result":{}}
{"v":1,"type":"res","id":"ch02-0001","ok":false,"error":{"code":"IED_UNREACHABLE","message":"...","detail":{}}}
{"v":1,"type":"evt","event":"point","data":{}}
```

### 6.3 方法表

| 方法 | 参数 | 返回 |
|---|---|---|
| `sys.hello` | `clientVersion` | `gatewayVersion/libiec61850Version/capabilities` |
| `channel.open` | `channelId/ied{host,port,timeoutMs}/defaultLd/reconnect` | `state` |
| `channel.close` | `channelId` | `ok` |
| `channel.status` | `channelId` | 在线、rtt、报告/错误/重连计数 |
| `model.browse` | `channelId, ld?` | LD/LN/DO/DA 与 RCB 清单 |
| `model.read` | `channelId, refs[{ref,fc}]` | 值、品质、时标 |
| `points.bind` | `channelId, bindings[{pointNo,ref,fc,type}]` | 成功数、失败明细 |
| `report.enable` | `channelId, rcb, trgOps, intgPdMs, bufTimeMs` | `enabled` |
| `report.disable` / `report.gi` | `channelId, rcb` | `ok` |
| `control.select` | `channelId, ref, valueType, value` | `selectId/expiresAt` |
| `control.operate` | `channelId, ref, valueType, value, selectId?` | `terminated/timestamp` |
| `control.cancel` | `channelId, ref` | `ok` |
| `ping` | 无 | `pong` |

### 6.4 事件表

```json
{"v":1,"type":"evt","event":"point","data":{"channelId":"ch02","pointNo":2001,"raw":1,"quality":"valid","timestamp":"2026-12-11T15:00:00.123","source":"report","meta":{"rcb":"TEMPLATE/LLN0$BR$RPT_GGIO1","reason":"dchg","seq":42,"ref":"TEMPLATE/GGIO1$ST$Ind1$stVal"}}}
{"v":1,"type":"evt","event":"channel","data":{"channelId":"ch02","online":true,"reason":"","since":"..."}}
{"v":1,"type":"evt","event":"frame","data":{"channelId":"ch02","dir":"rx","hex":"","summary":"Report RPT_GGIO1 dchg","timestamp":"..."}}
{"v":1,"type":"evt","event":"log","data":{"level":"warn","message":"...","timestamp":"..."}}
```

### 6.5 错误码

`BAD_REQUEST / UNKNOWN_METHOD / CHANNEL_NOT_FOUND / CHANNEL_BUSY / IED_UNREACHABLE / IED_TIMEOUT / ASSOCIATION_REJECTED / MODEL_UNKNOWN_REF / TYPE_MISMATCH / REPORT_ENABLE_FAILED / CONTROL_REJECTED / CONTROL_SELECT_EXPIRED / CONTROL_TIMEOUT / SCL_PARSE_FAILED / FILE_NOT_FOUND / FILE_TOO_LARGE / INTERNAL`

### 6.6 背压

- 点事件队列上限 10000，满后按点号合并只保留最新值并计数告警。
- 帧事件按 5.9 限流；日志不丢弃。
- IPC 发送线程写阻塞超过 2s 判定客户端异常，断开重连。

## 7 点表映射

### 7.1 ref 语法

```
[<LD>/]<LN>$<FC>$<DO>[$<DA>...]
```

- `LD` 缺省取通道 `extra.defaultLd`。
- `FC` 取值：`ST/MX/CO/SP/DC/CF/SG/SE/EX/OR/SV`。
- 转换为 libiec61850 对象引用：`<LD>/<LN>.<DO>.<DA>`，FC 单独传入。
- 现有 CSV 的 `GGIO1$ST$Ind1$stVal`、`MMXN1$MX$Mag$f` 无需改格式。

### 7.2 类型映射

| 点类型 | FC | IEC 类型/属性 | 原始值 |
|---|---|---|---|
| YX | ST | SPS/INS/ENS/DPS `stVal` | 0/1；DPS 按 `rawBase` 输出 0-3 |
| YC | MX | AnalogueValue `f/i` | double |
| YK | CO | SPC/DPC `Oper.ctlVal` | bool/int |
| YT | CO/SP | APC/ASG/INC `Oper.ctlVal` | float/int |
| YM/YV | — | 本期不支持 | — |

### 7.3 品质与时标

- `q.validity`：good→`valid`；invalid/reserved→`invalid`；questionable→`questionable`。
- 溢出/测试/闭锁/取代写入 `meta`，不改变品质主值。
- 时标优先取报告 `t`（UTC）转 ISO8601 毫秒；缺失时用网关接收时间。
- YX 且带装置时标时标记 `soe=true`，供主站 SOE 使用。

### 7.4 示例

| CSV ref | defaultLd | 对象引用 | FC | 点类型 |
|---|---|---|---|---|
| `GGIO1$ST$Ind1$stVal` | TEMPLATE | `TEMPLATE/GGIO1.Ind1.stVal` | ST | YX |
| `MMXN1$MX$Mag$f` | TEMPLATE | `TEMPLATE/MMXN1.Mag.f` | MX | YC |
| `GGIO1$CO$SPC1$Oper` | TEMPLATE | `TEMPLATE/GGIO1.SPC1.Oper` | CO | YK |

## 8 构建与部署

### 8.1 子工程

```
gateway/
  CMakeLists.txt              # Qt6::Core/Qt6::Network + libiec61850
  src/                        # IPC、会话、映射、导入、服务端模式
third_party/libiec61850/      # git submodule，固定 tag
```

- `add_subdirectory(third_party/libiec61850)`，关闭示例与绑定，静态库链接。
- Windows 需 `ws2_32`；MinGW 编译在 G0 阶段验证。
- 不引入 libxml2 前，SCL 功能关闭；P3 再启用并评估体积。

### 8.2 产物

| 产物 | 内容 |
|---|---|
| `iec61850-gateway.exe` | 网关主程序（模式 A/B 共用） |
| `gateway/qt/` | Qt6Core、Qt6Network 及依赖（windeployqt） |
| `gateway/licenses/` | GPLv3 文本、源码获取说明（模式 B）或商业许可声明（模式 A） |
| `gateway/config.json` | 监听端口、日志、限流、token |

主程序产物不变，仅新增 `RemoteIec61850Driver` 代码与 `channels.json` 配置项。

### 8.3 启动

- 默认由主程序/前置机托管；也可独立启动用于联调。
- 启动参数：`--config <path>`、`--mode client|server`、`--log-level`。
- 日志写入 `logs/gateway-*.log`，按天轮转。

### 8.4 合规闸门

- CI 对主程序产物做符号/依赖扫描，出现 libiec61850 或 GPL 依赖即失败。
- 网关流水线单独产出 SBOM 与许可清单，随交付归档。

## 9 分阶段实施

| 阶段 | 内容 | 通过标准 |
|---|---|---|
| G0 | MinGW 编译 libiec61850；跑通自带 client/server 示例 | 关联、读、报告、控制全部可用 |
| G1 | 网关骨架 + IPC + 单通道只读采集 + 远程驱动接入 | Web 页面实时显示点值，断链降级正确 |
| G2 | 报告订阅 + GI + SBO 控制 + 重连恢复 + 帧摘要 | 变位 ≤1s 上送；控制预置/执行成功 |
| G3 | SCL 导入 + 文件服务 + 服务端仿真模式 | 导入生成点表；仿真器替代 Mock |
| G4 | 多通道压测、故障注入、真实 IED 互操作、合规交付 | 验收用例全过，SBOM/许可齐备 |

## 10 测试与验收

1. 网关未启动：通道离线可重试，主程序不崩溃；自动拉起后恢复。
2. 关联失败/超时：错误码正确，退避重连，产生通信告警。
3. 报告变位：点值 1s 内到达，SOE 时标与装置一致（误差 ≤1s）。
4. 断链：该通道点置 `invalid`；恢复后 GI 全量刷新。
5. 报告断号：自动 GI；`confRev` 变化重建绑定并告警。
6. 控制：选择超时、闭锁、值越限分别返回对应错误码。
7. 品质：装置置 invalid/questionable/test 时正确透传。
8. 多通道：≥20 通道并发，点事件不串通道，内存与句柄稳定。
9. 授权边界：主程序二进制不包含 libiec61850 符号，网关许可文件齐全。

## 11 风险与对策

| 风险 | 影响 | 对策 |
|---|---|---|
| MinGW 编译库不通过 | 阻塞全部工作 | G0 先行验证；必要时改用 MSVC 全工具链（影响 Qt 套件，需整体评估） |
| 原始 MMS 报文不可得 | 报文监视降级 | 首期解码摘要 + 可选抓包，向客户明确边界 |
| 厂商实现差异（RCB/控制/时标） | 互操作失败 | 真机联调清单；兼容开关（直控/跳过 OptFlds 校验） |
| SCL 解析复杂 | 导入延期 | 后置到 G3，先支持手工 ref 映射 |
| 商业授权谈判周期 | 影响闭源交付 | 并行推进，架构保持双模式可切换 |
| QtHttpServer 授权未解决 | 闭源交付仍受阻 | 独立工作流，商业交付前必须完成替换 |

## 12 待确认事项

1. 网关先接 V1.1 单进程验证，还是直接等 V2.0 前置机（建议先 V1.1，代码可复用）。
2. 网关托管方式：主程序/前置机 `QProcess` 托管（建议）还是独立服务。
3. 报文监视是否必须原始 MMS BER（建议首期解码摘要）。
4. 是否本期同时交付 IED 服务端仿真，替代 MMS Mock。
5. 商业授权采购时点与预算归属。
6. QtHttpServer 替换工作是否与 61850 同步立项。
