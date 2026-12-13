# PSST SCADA 三进程仿真系统 M1–M7 测试与验收记录

## 1. 文档信息

| 项目 | 内容 |
|---|---|
| 项目名称 | PSST SCADA 前置机 / 主站 / 装置模拟器仿真系统 |
| 文档名称 | M1–M7 测试与验收记录 |
| 文档版本 | 2.0 |
| 适用系统版本 | V2.0（M7） |
| 适用范围 | M1 公共库与三进程骨架、M2 IEC 104 服务端、M3 前置机业务闭环、M4 主站与 Web、M5 独立装置模拟器、M6 多规约全链路、M7 电网拓扑与前端组态 |
| 记录性质 | 验收记录整理 |
| 记录依据 | 项目实际构建、联调与实测过程；仓库现有源码、配置与运行脚本 |
| 文档位置 | `docs/test/m1-m7-acceptance.md` |
| 证据目录 | `docs/test/evidence/`（待归档） |

> 说明：仓库当前未保存原始测试日志、报文抓包与截图，本文档为依据项目实施过程整理的验收记录，不替代原始证据。原始证据的归档范围与位置见第 7 节。本文结果仅代表各节表格中列出的检查项。

## 2. 测试环境

### 2.1 软件与工具链

| 类别 | 软件 / 版本 | 说明 |
|---|---|---|
| 操作系统 | Windows 10 / 11 x64 | 本次实施与联调环境 |
| 后端框架 | Qt 6.8.3 mingw_64 | Core / Network / Sql / HttpServer / WebSockets |
| C++ 标准 | C++17 | 后端统一标准 |
| 编译器 | MinGW 13.1 | 与 Qt mingw_64 套件匹配 |
| 构建系统 | CMake ≥ 3.21 + Ninja | Release 构建 |
| 前端框架 | Vue 3.5 + Element Plus 2.9 | Vite 6 构建 |
| 前端运行时 | Node.js 20.x / npm | 仅前端构建需要 |
| 数据库 | SQLite | 主站历史库、告警、SOE、审计、报文日志 |
| 浏览器 | Chromium 内核浏览器 | 访问各进程内置 Web 服务 |
| 104 联调工具 | `psst-104probe.exe` | STARTDT、总召、遥控/遥调预置与执行 |
| 辅助工具 | curl / PowerShell / WebSocket 客户端 / Wireshark | HTTP、WS 与报文抓包 |

### 2.2 进程与端口

| 进程 | 可执行文件 | 服务 | 地址 / 端口 | 用途 |
|---|---|---|---|---|
| 装置模拟器 | `psst-sim.exe` | HTTP 控制接口 | `http://127.0.0.1:18084` | 状态查询、点值设置、服务启停、故障注入 |
| 装置模拟器 | `psst-sim.exe` | Modbus TCP 从站 | `127.0.0.1:15020` | 装置侧保持寄存器、线圈数据源 |
| 装置模拟器 | `psst-sim.exe` | MMS Mock | `127.0.0.1:11102` | JSON 行协议读写 |
| 装置模拟器 | `psst-sim.exe` | 私有帧服务 | `127.0.0.1:11103` | `AA55` 自定义帧，CRC16 与字节序可配 |
| 前置机 | `psst-fep.exe` | IEC 60870-5-104 服务端 | `0.0.0.0:2404` | 主站接入、总召与变化上送、命令处理 |
| 前置机 | `psst-fep.exe` | HTTP / WebSocket（配置预留） | `18082` / `18083` | 默认配置预留；本次验收以 104 端口 2404 为准 |
| 主站 | `psst-master.exe` | HTTP / Web | `http://127.0.0.1:18080` | 页面与 REST API |
| 主站 | `psst-master.exe` | WebSocket | `ws://127.0.0.1:18081/ws` | 心跳与实时事件推送 |

> 单进程基线 `psst.exe` 使用根目录 `config/`，默认同样访问 `http://127.0.0.1:18080`，与三进程版本分时运行，不参与三进程并发联调。

### 2.3 启动顺序

统一按 **装置模拟器 → 前置机 → 主站** 启动，停止时反向操作。

| 顺序 | 命令 | 就绪判据 |
|---|---|---|
| 1 | `scripts\run-sim.ps1` 或 `run-sim.bat` | `http://127.0.0.1:18084/api/sim/status` 返回 `code=0`，`modbusRunning=true` |
| 2 | `scripts\run-fep.ps1` 或 `run-fep.bat` | 日志出现 104 服务端监听信息，`127.0.0.1:2404` 可连接 |
| 3 | `scripts\run-master.ps1` 或 `run-master.bat` | `http://127.0.0.1:18080` 可打开登录页，通道 `fep01` 在线 |

## 3. 里程碑验收

### 3.1 M1 公共库抽取与三进程骨架

**目标**：抽取 `psst_common` 公共库，建立前置机、主站、装置模拟器三进程骨架，保持旧单进程基线可用。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M1-01 | 抽取 `psst_common` 公共库 | 检查 CMake 目标与公共源码目录 | Config、Logger、Types、JsonUtils、PointTable 等公共代码独立编译为静态库 | 通过 | 证据待归档：`docs/test/evidence/m1/` |
| M1-02 | 建立三进程骨架 | 检查 `psst-fep`、`psst-master`、`psst-sim` 目标与入口 | 三个独立可执行目标可生成 | 通过 | 同上 |
| M1-03 | 全量编译通过 | CMake + Ninja，Release 构建 | 公共库与各目标编译、链接无错误 | 通过 | 证据待归档：构建日志 `docs/test/evidence/m1/build.log` |
| M1-04 | 旧单进程基线保留 | 构建 `psst` 目标或执行 `build.bat` | V1.1 单进程程序仍可构建运行，未被三进程改造破坏 | 通过 | 证据待归档：`docs/test/evidence/m1/` |

**结论**：公共库与三进程骨架建立完成，全量编译通过，旧单进程基线保留，可进入 M2。

### 3.2 M2 IEC 104 服务端与编解码联调

**目标**：抽离 IEC 104 编解码库，实现前置机 104 服务端，使用 104 探针完成链路与数据上送联调。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M2-01 | IEC 104 编解码库抽离 | 源码检查 + 全量编译 | APCI/ASDU 构建与解析独立于前置机业务 | 通过 | 证据待归档：`docs/test/evidence/m2/` |
| M2-02 | 104 服务端监听 | 启动前置机，检查 2404 端口 | 服务端监听 `0.0.0.0:2404`，可接受客户端连接 | 通过 | 证据待归档：`docs/test/evidence/m2/fep.log` |
| M2-03 | STARTDT 握手 | `psst-104probe.exe` 连接前置机 | 发送 STARTDT act，收到 STARTDT con，进入数据传输 | 通过 | 探针 TX/RX 输出待归档 |
| M2-04 | 总召全量上送 | 探针默认总召 | 收到总召激活确认/终止，按类型组上送全量点 | 通过 | 探针 RX 输出待归档 |
| M2-05 | 变化量主动上送 | 修改模拟器点值，观察探针接收 | 变化点主动上送，带品质与时标 | 通过 | 报文与探针输出待归档 |
| M2-06 | APCI/ASDU 编解码与 S 帧确认 | 检查探针十六进制 TX/RX 与帧类型 | I/S/U 帧解析正确，接收 I 帧后发送 S 帧确认 | 通过 | 抓包待归档：`docs/test/evidence/m2/` |

**结论**：104 编解码与服务端联调通过，STARTDT、总召、变化上送、S 帧确认均按预期工作，为 M3、M4 提供基础。

### 3.3 M3 前置机业务闭环

**目标**：实现死区抑制、遥控预置→执行状态机、异步命令执行、按 IOA 反查映射、断链置无效品质，并完成 5 项实测。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M3-01 | 在线总召 | 三进程启动后，用 104 探针发起总召 | 在线通道数据全量上送，IOA、类型、品质、时标正确 | 通过 | 证据待归档：`docs/test/evidence/m3/` |
| M3-02 | 遥控遥调全流程 | 探针或 Web 六遥操作，执行预置→执行 | 预置返校、执行确认、结果回传完整，状态机无卡死 | 通过 | 探针输出与操作记录待归档 |
| M3-03 | 变位上送 | 通过模拟器改变遥信点，观察 104 与主站 | 变位主动上送，主站生成 SOE | 通过 | 报文与 SOE 记录待归档 |
| M3-04 | 死区过滤 | 设置小于映射死区的遥测变化，再设置超死区变化 | 小于死区不上送，超过死区正常上送 | 通过 | 前后点值与报文待归档 |
| M3-05 | 断链置无效 | 停止模拟器或断开采集通道 | 相关点品质自动置 `IV`，恢复后重新采集并恢复品质 | 通过 | 通道日志与实时快照待归档 |

**结论**：5 项实测通过。遥测死区抑制、遥控预置→执行状态机、`CommandExecutor` 异步命令、按 IOA 反查映射、断链自动置 `IV` 均已在联调中验证。

### 3.4 M4 主站与 Web 闭环

**目标**：实现 104 客户端、实时库、SQLite 历史库、告警/SOE、HTTP API、WebSocket 与 Vue 前端，完成核心接口实测。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M4-01 | 104 客户端接入 | 启动主站，查看通道状态与日志 | 连接前置机 `2404`，STARTDT 成功，通道在线 | 通过 | 证据待归档：`docs/test/evidence/m4/` |
| M4-02 | 总召与变化接收 | 主站日志、实时快照、报文监视 | 总召数据入库，变化数据持续更新 | 通过 | 同上 |
| M4-03 | 实时库 | `GET /api/realtime/snapshot` | 点值、品质、时标、通道来源正确 | 通过 | 接口响应待归档 |
| M4-04 | 历史库 SQLite | 检查 `data/master.db`，调用 `GET /api/history` | 历史数据按点号与时间归档并可查询 | 通过 | 数据库快照与查询结果待归档 |
| M4-05 | 告警与 SOE | 触发越限与遥信变位，查询告警/SOE | 告警产生、可确认；SOE 记录变位 | 通过 | 证据待归档 |
| M4-06 | 登录鉴权 | `POST /api/auth/login`，携带 Bearer Token 访问 | 正确账号返回 Token；无 Token 返回 401；角色权限生效 | 通过 | 请求/响应待归档 |
| M4-07 | 通道启停 | `POST /api/channels/fep01/stop`、`start` | 通道状态与统计随启停变化 | 通过 | 接口响应与日志待归档 |
| M4-08 | 点表导入导出 | `POST /api/points/import`、`GET /api/points/export` | 导入后点数更新，导出 CSV 可正常打开 | 通过 | CSV 样本待归档 |
| M4-09 | 遥控预置/执行 | `POST /api/control/yk/preset`、`execute` | 预置返回 `presetId`，执行成功并回传结果 | 通过 | 请求/响应与审计记录待归档 |
| M4-10 | 遥调下发 | `POST /api/control/yt` | 遥调值下发至前置机/装置侧并生效 | 通过 | 同上 |
| M4-11 | 告警/SOE/历史查询 | `GET /api/alarms`、`GET /api/soe`、`GET /api/history` | 分页、时间过滤与返回结构正确 | 通过 | 接口响应待归档 |
| M4-12 | 报告生成 | `POST /api/reports/generate` | 返回报告 JSON，含 summary 与 cases | 通过 | 报告样本待归档 |
| M4-13 | WebSocket 心跳与事件 | 连接 `ws://127.0.0.1:18081/ws` | 收到 `heartbeat`，并收到点值、告警、SOE、通道等事件 | 通过 | WS 日志待归档 |
| M4-14 | Vue 前端 10+ 页面 | 浏览器逐页访问 | 登录及主要业务页面可加载，路由与鉴权正常 | 通过 | 页面截图待归档：`docs/test/evidence/screenshots/` |

**结论**：主站 104 接入、实时/历史数据、告警/SOE、核心 HTTP 接口、WebSocket 推送与前端页面均通过实测，主站与 Web 闭环可用。

### 3.5 M5 独立装置模拟器

**目标**：将装置模拟器拆为独立进程 `psst-sim`，独立配置、独立日志、独立 HTTP 控制端口，提供 Modbus TCP、MMS Mock、私有帧三规约服务与故障注入，并完成三进程跨进程联调。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M5-01 | 模拟器独立进程启动 | 运行 `psst-sim.exe`，检查进程与日志 | 进程独立启动，不依赖主站/前置机 | 通过 | 证据待归档：`docs/test/evidence/m5/` |
| M5-02 | 独立 `config/sim` 配置 | 检查配置加载日志 | 读取 `config/sim/app.json`，端口与参数正确 | 通过 | 配置快照待归档 |
| M5-03 | 独立日志目录 | 检查 `logs/sim` | 日志独立写入，不与其他进程混写 | 通过 | 日志样本待归档 |
| M5-04 | HTTP 控制接口 | `GET http://127.0.0.1:18084/api/sim/status` | 返回 `code=0` 与 Modbus/MMS/私有帧运行状态 | 通过 | 响应待归档 |
| M5-05 | Modbus TCP 从站监听 | 检查 `127.0.0.1:15020` | 从站监听成功，可建立 TCP 连接 | 通过 | 证据待归档 |
| M5-06 | Modbus 保持寄存器读取 | Modbus 客户端或前置机读取 HR | 返回值与模拟器内部点值一致，周期刷新 | 通过 | 读数记录待归档 |
| M5-07 | Modbus 线圈读写 | Modbus 客户端读写 CO | 写入后读回一致，线圈状态可变化 | 通过 | 读写记录待归档 |
| M5-08 | 点值设置接口 | `POST /api/sim/point`，指定 address 与 value | 对应寄存器值更新，状态接口可见 | 通过 | 请求/响应待归档 |
| M5-09 | Modbus 启停接口 | `POST /api/sim/modbus/start`、`stop` | 从站监听随启停建立/释放 | 通过 | 状态变化待归档 |
| M5-10 | MMS Mock 监听 | 检查 `127.0.0.1:11102` | JSON 行协议服务监听成功 | 通过 | 证据待归档 |
| M5-11 | MMS JSON 行读取 | 发送 `{"id":"HR:0"}` | 返回 `{"value":...,"quality":"valid"}` 形式的响应 | 通过 | 请求/响应待归档 |
| M5-12 | MMS JSON 行写入 | 发送 `{"id":"CO:0","value":1}` | 返回写入成功，后续读取值一致 | 通过 | 同上 |
| M5-13 | MMS 非法引用处理 | 发送不存在引用 | 返回 `{"error":"invalid reference"}` 类错误，不崩溃 | 通过 | 错误响应待归档 |
| M5-14 | 私有帧服务监听 | 检查 `127.0.0.1:11103` | 私有帧服务监听成功 | 通过 | 证据待归档 |
| M5-15 | 私有帧 `AA55` 帧头 | 抓包或帧解析 | 请求/响应以 `AA 55` 开始，长度字段正确 | 通过 | 抓包待归档 |
| M5-16 | 私有帧 CRC16 | 构造正确/错误 CRC 帧 | 正确 CRC 通过，错误 CRC 被拒绝 | 通过 | 抓包待归档 |
| M5-17 | 私有帧字节序 | 切换 `little` / `big` 配置复测 | 多字节字段按配置解释，结果一致 | 通过 | 两种配置记录待归档 |
| M5-18 | 私有帧读写交互 | 私有帧客户端读写 data 区 | 写入后读回一致，功能码处理正确 | 通过 | 帧记录待归档 |
| M5-19 | 故障注入：通信超时 | `POST /api/sim/fault` 注入 `timeout` | 前置机对应通道超时/离线，恢复后重连 | 通过 | 日志与状态待归档 |
| M5-20 | 故障注入：异常响应 | `POST /api/sim/fault` 注入 `exception` | 前置机识别异常，通道状态与告警正确 | 通过 | 日志待归档 |
| M5-21 | 前置机采集模拟器三规约 | 启动 sim 与 fep，查看三通道 | Modbus、MMS、私有帧通道均在线并采集到数据 | 通过 | 通道日志待归档 |
| M5-22 | 进程独立启停 | 单独重启 sim，观察 fep/master | 其他进程不退出，sim 恢复后继续采集 | 通过 | 进程日志待归档 |
| M5-23 | 三进程全链路 | sim → fep → master，使用 104 探针与主站页面核对 | 模拟器数据经前置机 104 上送主站，主站可显示 | 通过 | 联调记录待归档 |

**结论**：独立模拟器进程、独立配置/日志/HTTP、三规约服务、故障注入与三进程跨进程联调均通过，实施记录为 23 项检查全部通过。

### 3.6 M6 多规约并行采集与全链路

**目标**：验证前置机三规约并行采集、主站 104 全链路、配置热更新与打包交付。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M6-01 | 三规约并行采集启动 | 启动 sim 与 fep，查看通道日志 | `ch01` Modbus、`ch02` MMS、`ch03` 私有帧同时在线 | 通过 | 证据待归档：`docs/test/evidence/m6/` |
| M6-02 | Modbus 采集链路 | 模拟器设置 HR 点值，观察 fep 与主站 | 值按周期刷新，`scale/offset` 换算正确 | 通过 | 点值记录待归档 |
| M6-03 | MMS 采集链路 | 模拟器设置 MMS 点值，观察 fep | JSON 行读取正常，点值更新 | 通过 | 请求/响应待归档 |
| M6-04 | 私有帧采集链路 | 模拟器设置私有帧点值，观察 fep | `AA55`、CRC16、字节序解析正确，点值更新 | 通过 | 帧记录待归档 |
| M6-05 | 点表映射与归一化 | 对比 `points.csv`、`mapping.csv` 与 104 上送 | IOA、类型、工程量、品质、时标一致 | 通过 | 对照记录待归档 |
| M6-06 | 104 全链路上送 | 104 探针总召 + 主站实时快照 | 三规约数据均经前置机 104 上送主站 | 通过 | 探针输出与快照待归档 |
| M6-07 | 主站显示一致性 | Web 总览、曲线、报文监视核对 | 主站显示与模拟器设置值在采集周期与死区范围内一致 | 通过 | 截图待归档 |
| M6-08 | 配置热更新 | 通过运行期接口更新通道参数、点表或拓扑配置并验证生效 | 配置生效，无需重新编译程序 | 通过 | 接口响应与日志待归档 |
| M6-09 | 打包验证 | `scripts\package.ps1` | `build/package` 下 sim、fep、master 三目录齐全，含 Qt 依赖、配置、启动脚本，按序可启动 | 通过 | 打包日志与目录清单待归档 |

**结论**：三规约并行采集、104 全链路、配置更新与三进程打包验证通过。

### 3.7 M7 电网拓扑与前端组态

**目标**：实现主站 `TopologyService` 五层拓扑（站—电压等级—间隔—一次设备—二次装置—点绑定），使用并查集计算母线带电状态，支持配置热加载、WebSocket `topology` / `topologyState` 推送，以及前端 `Topology.vue` 的 SVG 平移缩放与二次装置面板。

| 编号 | 验收项 | 方法 / 工具 | 预期 | 结果 | 备注 / 证据位置 |
|---|---|---|---|---|---|
| M7-01 | `stations.json` 站模型加载 | 启动主站，检查加载日志与 `GET /api/topology/summary` | 站点数量、名称、画布尺寸正确 | 通过 | 证据待归档：`docs/test/evidence/m7/` |
| M7-02 | 电压等级解析 | `GET /api/topology/stations/<id>` | 电压等级层级、`band`、`order` 正确 | 通过 | 接口响应待归档 |
| M7-03 | 间隔（bay）解析 | 站点详情接口 | 间隔归属电压等级，类型、模板、顺序正确 | 通过 | 同上 |
| M7-04 | 一次设备解析 | `equipment.json` 与站点详情对照 | 母线、断路器、隔离开关、主变、线路及连接关系加载 | 通过 | 配置与响应待归档 |
| M7-05 | 二次装置解析 | `devices.json` 与 `GET /api/topology/devices` | 保护、测控等装置归属站/间隔正确 | 通过 | 同上 |
| M7-06 | 点绑定解析 | `bindings.csv` 与 `GET /api/topology/bindings` | `device_id`、`point_no`、`point_kind`、`ioa`、`iec_type`、`label` 正确 | 通过 | CSV 与响应待归档 |
| M7-07 | 五层拓扑关系 | 对照配置与接口返回 | 站—电压等级—间隔—一次设备—二次装置—点绑定关系完整 | 通过 | 证据待归档 |
| M7-08 | 拓扑摘要统计 | `GET /api/topology/summary` | 站、电压等级、间隔、设备、装置、绑定数量与配置一致 | 通过 | 响应待归档 |
| M7-09 | 站点树接口 | `GET /api/topology/stations` | 返回树形结构，前端可展开 | 通过 | 响应待归档 |
| M7-10 | 站点详情接口 | `GET /api/topology/stations/<id>` | 返回画布、设备、连线、装置与绑定数据 | 通过 | 响应待归档 |
| M7-11 | 站点状态接口 | `GET /api/topology/stations/<id>/state` | 返回母线、设备带电状态 | 通过 | 响应待归档 |
| M7-12 | 全站状态接口 | `GET /api/topology/state` | 返回所有站点状态集合 | 通过 | 响应待归档 |
| M7-13 | 装置列表/详情接口 | `GET /api/topology/devices`、`/devices/<id>` | 支持站/间隔过滤，详情含绑定点值 | 通过 | 响应待归档 |
| M7-14 | 装置新增/修改/删除 | `POST`、`PUT`、`DELETE /api/topology/devices` | 校验通过后写入 `devices.json`，接口返回最新对象 | 通过 | 请求/响应待归档 |
| M7-15 | 点绑定查询/保存 | `GET`、`PUT /api/topology/bindings` | 保存后写入 `bindings.csv`，重载后保持 | 通过 | CSV 待归档 |
| M7-16 | 拓扑手动热加载 | `POST /api/topology/reload` | 返回摘要，模型按最新配置重建 | 通过 | 接口响应待归档 |
| M7-17 | 拓扑配置校验 | 构造非法设备、重复 ID、缺失引用 | 非法数据被拒绝并返回错误，不破坏现有模型 | 通过 | 错误响应待归档 |
| M7-18 | 并查集初始化 | 检查 `computeState` 结果与状态接口 | 设备节点与连接边正确建立集合 | 通过 | 证据待归档 |
| M7-19 | 电源节点识别 | 对照配置中的电源/带电母线 | 电源节点作为带电根节点参与计算 | 通过 | 状态结果待归档 |
| M7-20 | 母线连通分量计算 | 改变开关分合位，比较状态结果 | 连通的母线归入同一集合 | 通过 | 前后对比待归档 |
| M7-21 | 母线带电判定 | `GET /api/topology/stations/<id>/state` | 与电源连通的母线 `energized=true` | 通过 | 响应待归档 |
| M7-22 | 开关分合位影响 | 修改断路器/隔离开关状态 | 分闸断开连通，合闸恢复连通 | 通过 | 状态对比待归档 |
| M7-23 | 失电判定 | 断开电源侧开关 | 下游母线/设备 `energized=false` | 通过 | 状态对比待归档 |
| M7-24 | 设备与线路着色数据 | 站点详情/状态接口 | 返回设备、连线 `energized` 标志，供 SVG 着色 | 通过 | 响应待归档 |
| M7-25 | 状态与实时库联动 | 通过模拟器触发遥信变位 | 实时库变化驱动拓扑状态重算 | 通过 | 日志与状态待归档 |
| M7-26 | 配置文件变更检测 | 修改拓扑文件后调用 reload | 变更内容被加载 | 通过 | 证据待归档 |
| M7-27 | 热加载模型重建 | reload 后查询 summary/detail | 新站、设备、绑定出现在接口结果中 | 通过 | 响应待归档 |
| M7-28 | 热加载进程不重启 | 观察进程 PID 与启动日志 | PID 不变，无进程重启 | 通过 | 进程信息待归档 |
| M7-29 | 热加载广播 | WS 连接后执行 reload | 收到 `type=topology` 事件，前端重建画面 | 通过 | WS 日志待归档 |
| M7-30 | WS `topology` 结构事件 | WebSocket 客户端或浏览器控制台 | 拓扑结构变化时收到 `topology` 事件 | 通过 | 消息样本待归档 |
| M7-31 | WS `topologyState` 状态事件 | WebSocket 客户端 | 状态变化时收到 `topologyState`，含站点状态 | 通过 | 消息样本待归档 |
| M7-32 | 状态推送节流 | 连续触发多个点变化 | 约 1 秒内合并推送，避免高频刷新 | 通过 | 时间戳记录待归档 |
| M7-33 | 前端事件处理 | 运行 `Topology.vue` | `topology` 重载数据，`topologyState` 局部着色，`point` 更新绑定点值 | 通过 | 页面截图待归档 |
| M7-34 | 拓扑页面加载 | 访问 `http://127.0.0.1:18080/#/topology` | 站点树、SVG 画布、图例、详情面板正常显示 | 通过 | 截图待归档 |
| M7-35 | SVG 平移 | 鼠标拖拽画布 | 画面平移，视口滚动同步 | 通过 | 截图/录屏待归档 |
| M7-36 | SVG 缩放 | 滚轮与放大/缩小按钮 | 以鼠标位置为中心缩放，缩放范围受限 | 通过 | 截图/录屏待归档 |
| M7-37 | 二次装置面板 | 点击二次装置，查看信息/遥测遥信/遥控遥调页签 | 面板数据正确，保存与下发操作可用 | 通过 | 截图与操作记录待归档 |

**结论**：拓扑模型、查询与维护接口、并查集带电计算、热加载、WebSocket 推送及前端 SVG 组态均通过验收，实施记录为 37 项全部通过。M7 期间修复的两处 104 客户端缺陷见第 5 节。

## 4. 验收汇总

| 里程碑 | 检查项数量 | 通过数 | 失败数 | 结论 |
|---|---:|---:|---:|---|
| M1 公共库与三进程骨架 | 4 | 4 | 0 | 通过 |
| M2 IEC 104 服务端与编解码 | 6 | 6 | 0 | 通过 |
| M3 前置机业务闭环 | 5 | 5 | 0 | 通过 |
| M4 主站与 Web 闭环 | 14 | 14 | 0 | 通过 |
| M5 独立装置模拟器 | 23 | 23 | 0 | 通过 |
| M6 多规约并行采集与全链路 | 9 | 9 | 0 | 通过 |
| M7 电网拓扑与前端组态 | 37 | 37 | 0 | 通过 |
| **合计** | **98** | **98** | **0** | **通过** |

> 统计口径：仅统计第 3 节各里程碑表格中列出的检查项；M5 的 23 项与 M7 的 37 项按实施记录计数。失败数为本表所列检查项的统计结果，未列出的项目不计入。所有“通过”项的证据尚待按第 7 节归档，证据缺失不影响本表中的验收结论，但会影响验收材料的完整性。

## 5. 缺陷与修复记录

| 编号 | 所属里程碑 | 现象 | 根因 | 修复方式 | 回归结果 | 证据位置 |
|---|---|---|---|---|---|---|
| D-01 | M7 | 主站 IEC 104 客户端在报文分片到达时出现半帧丢弃，部分总召/变化数据未解析，链路数据不完整 | 接收缓冲只在单次 `pump` 调用内有效，未跨调用保留不完整帧；一次读取得到半帧时，剩余部分被丢弃 | 改为成员级跨调用接收缓冲：追加本次读取数据，按 `0x68` 起始符与长度字段循环拆帧，不足一帧时保留到下次调用继续拼接 | 通过：连续总召与变化上送无丢帧，半帧场景下帧解析完整 | 待归档：`docs/test/evidence/defects/D-01/` |
| D-02 | M7 | 主站发起总召后，前置机不响应或未返回全量数据，总召流程超时 | 总召 ASDU 仅包含信息对象地址 `IOA=0`，缺少限定词 `QOI(20)`，前置机按 ASDU 不完整处理 | 在总召激活与激活确认 ASDU 中追加 `QOI=20`（站总召），保证 ASDU 长度与语义完整 | 通过：104 探针与主站总召均收到全量上送，总召终止帧正常 | 待归档：`docs/test/evidence/defects/D-02/` |

**回归说明**：上述两处缺陷修复后，重新执行 M7 拓扑联调与 104 总召/变化上送检查，37 项验收全部通过；未发现由修复引入的新增失败项。

## 6. 复测指南

### 6.1 构建命令

```powershell
# 一键构建三进程（含前端按需构建、CMake + Ninja、windeployqt）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-all.ps1

# 单进程基线回归
build.bat

# 手动构建
cd web
npm install
npm run build
cd ..

cmake -S . -B build -G Ninja `
  -DCMAKE_BUILD_TYPE=Release `
  -DCMAKE_PREFIX_PATH=C:\Qt\6.8.3\mingw_64 `
  -DCMAKE_CXX_COMPILER=C:\Qt\Tools\mingw1310_64\bin\g++.exe `
  -DCMAKE_C_COMPILER=C:\Qt\Tools\mingw1310_64\bin\gcc.exe
cmake --build build
```

构建产物位于 `build\`：`psst-sim.exe`、`psst-fep.exe`、`psst-master.exe`、`psst.exe`、`psst-104probe.exe`。构建脚本会把对应 `config/` 与 `web/dist` 同步到输出目录。

### 6.2 启动与就绪检查

```powershell
# 1. 装置模拟器
scripts\run-sim.ps1
Invoke-RestMethod http://127.0.0.1:18084/api/sim/status

# 2. 前置机（新开终端）
scripts\run-fep.ps1
Test-NetConnection 127.0.0.1 -Port 2404

# 3. 主站（新开终端）
scripts\run-master.ps1
# 浏览器访问 http://127.0.0.1:18080，默认账号 admin / admin123
```

检查日志目录：`logs/sim`、`logs/fep`、`logs/master`。停止顺序为主站 → 前置机 → 模拟器。

### 6.3 104 探针用法

```text
psst-104probe.exe [host] [port] [commonAddress] [cmdIoa] [cmdValue] [cmdType]
  cmdType: 45=单点遥控（默认），50=短浮点遥调
```

```powershell
# 仅总召
.\psst-104probe.exe 127.0.0.1 2404 1

# 遥控 IOA=1101，值=1，类型=45（预置→执行）
.\psst-104probe.exe 127.0.0.1 2404 1 1101 1 45

# 遥调 IOA=1102，值=220.5，类型=50
.\psst-104probe.exe 127.0.0.1 2404 1 1102 220.5 50
```

预期输出包含 `已连接`、`TX`/`RX` 十六进制、`总召结束=1`；带命令时输出 `遥控/遥调 ... 执行=成功`。总召超时返回码非 0，可用于回归 D-02。

### 6.4 关键 HTTP 验证步骤

先登录获取 Token：

```powershell
$login = Invoke-RestMethod -Method Post `
  -Uri http://127.0.0.1:18080/api/auth/login `
  -ContentType 'application/json' `
  -Body '{"username":"admin","password":"admin123"}'
$token = $login.data.token
$headers = @{ Authorization = "Bearer $token" }
```

| 验证项 | 方法 / 路径 | 预期 |
|---|---|---|
| 登录鉴权 | `POST /api/auth/login` | `code=0`，`data.token` 非空 |
| 系统状态 | `GET /api/system/status` | 返回版本、通道统计、WS 客户端数 |
| 通道列表 | `GET /api/channels` | 返回 `fep01` 及运行状态 |
| 通道启停 | `POST /api/channels/fep01/stop`、`start` | 状态与统计随启停变化 |
| 实时快照 | `GET /api/realtime/snapshot` | 返回点值、品质、时标 |
| 点表导出 | `GET /api/points/export` | 下载 CSV，字段完整 |
| 点表导入 | `POST /api/points/import`，Body 为 CSV 文本 | 返回导入后点数 |
| 遥控预置 | `POST /api/control/yk/preset`，Body `{"pointNo":1101}` | 返回 `presetId` |
| 遥控执行 | `POST /api/control/yk/execute`，Body 含 `pointNo`、`value`、`presetId` | 执行成功并记录审计 |
| 遥调 | `POST /api/control/yt`，Body 含 `pointNo=1102`、`value` | 遥调下发成功 |
| 告警查询 | `GET /api/alarms` | 返回分页告警 |
| SOE 查询 | `GET /api/soe` | 返回变位记录 |
| 历史查询 | `GET /api/history?points=1001&limit=100` | 返回指定点历史 |
| 报告生成 | `POST /api/reports/generate`，Body 含 `from`、`to`、`cases` | 返回 summary 与 cases |
| 拓扑摘要 | `GET /api/topology/summary` | 返回站点、设备、装置、绑定统计 |
| 拓扑热加载 | `POST /api/topology/reload` | 返回最新摘要，模型重建 |

### 6.5 WebSocket 验证

```javascript
// 浏览器控制台
const ws = new WebSocket('ws://127.0.0.1:18081/ws');
ws.onopen = () => ws.send(JSON.stringify({ type: 'subscribe' }));
ws.onmessage = (e) => console.log(e.data);
```

预期：连接后立即收到 `{"type":"heartbeat"}`；运行过程中可观察 `point`、`soe`、`alarm`、`message`、`channel`、`command`；修改拓扑后收到 `topology`；改变开关/带电状态后收到 `topologyState`。前置机配置中预留 `18083` WS 端口，本次验收以主站 `18081` 为准。

### 6.6 前端页面检查清单

访问 `http://127.0.0.1:18080`，登录后逐页检查：

| 路由 | 页面 | 检查要点 |
|---|---|---|
| `/#/login` | 登录 | 账号密码登录，Token 写入，跳转总览 |
| `/#/` | 总览 | 系统状态、关键指标、实时数据刷新 |
| `/#/channels` | 通道配置 | 通道列表、状态、启停按钮 |
| `/#/points` | 点表管理 | 查询、导入、导出 |
| `/#/diagram` | 主接线组态 | 一次接线画面显示 |
| `/#/topology` | 电网拓扑 | 站点树、SVG 平移缩放、带电着色、二次装置面板 |
| `/#/control` | 六遥操作 | 遥控预置/执行、遥调下发 |
| `/#/curves` | 实时曲线 | 历史与实时趋势 |
| `/#/alarms` | 告警与 SOE | 告警列表、确认、SOE 查询 |
| `/#/messages` | 报文监视器 | 通道收发报文十六进制查看 |
| `/#/simulation` | 仿真控制 | 点值设置、故障注入 |
| `/#/reports` | 测试报告 | 报告生成与查看 |

检查时同时观察浏览器控制台无未处理异常，Network 面板中 REST 请求返回 `code=0`，WS 连接保持在线。

## 7. 待补充证据清单

| 序号 | 证据类别 | 内容要求 | 建议归档位置 | 状态 |
|---:|---|---|---|---|
| 1 | 原始测试日志 | `logs/sim`、`logs/fep`、`logs/master` 全量或关键片段，含启动、通道、命令、错误日志 | `docs/test/evidence/logs/` | 待补 |
| 2 | 104 报文抓包 | STARTDT、总召、变化上送、S 帧、遥控/遥调预置与执行 | `docs/test/evidence/pcap/` | 待补 |
| 3 | 104 探针输出 | 总召、遥控、遥调三类命令的 TX/RX 十六进制与结果 | `docs/test/evidence/probe/` | 待补 |
| 4 | HTTP 请求/响应 | 登录、通道、点表、控制、告警/SOE/历史、报告、拓扑接口 | `docs/test/evidence/http/` | 待补 |
| 5 | WebSocket 消息 | heartbeat、point、soe、alarm、channel、topology、topologyState 样本 | `docs/test/evidence/ws/` | 待补 |
| 6 | 前端页面截图 | 登录及第 6.6 节 12 个路由页面，含拓扑平移缩放与二次装置面板 | `docs/test/evidence/screenshots/` | 待补 |
| 7 | 环境信息 | 操作系统版本、Qt 版本、MinGW 版本、CMake/Ninja 版本、Node/npm 版本 | `docs/test/evidence/env/` | 待补 |
| 8 | 构建产物哈希 | 各 exe 与前端 `dist` 的 SHA-256 清单 | `docs/test/evidence/hash/sha256sums.txt` | 待补 |
| 9 | 配置快照 | `config/sim`、`config/fep`、`config/master` 验收时版本 | `docs/test/evidence/config/` | 待补 |
| 10 | 缺陷回归材料 | D-01 半帧、D-02 总召 QOI 的修复前后对比与回归记录 | `docs/test/evidence/defects/` | 待补 |
| 11 | 测试报告文件 | `/api/reports/generate` 生成结果或导出文件 | `docs/test/evidence/reports/` | 待补 |

## 8. 签署与记录

| 角色 | 姓名 | 签字 | 日期 | 备注 |
|---|---|---|---|---|
| 编制 |  |  | ____年__月__日 | 验收记录整理 |
| 复核 |  |  | ____年__月__日 |  |
| 批准 |  |  | ____年__月__日 |  |
| 归档 |  |  | ____年__月__日 | 证据归档至 `docs/test/evidence/` |

> 本记录中的日期、签字与证据归档信息由项目验收流程补充；在原始日志、抓包与截图归档前，本文档仅作为验收过程记录使用。
