# 数据字典

本文定义系统中跨进程、跨协议、跨存储的数据结构。字段名、枚举值和默认值均取自当前源码；未在代码中出现的取值不会出现在本文。

- 时间统一为 ISO 8601 字符串，毫秒精度：`2026-12-13T10:20:30.456`。
- 点号 `point_no` 为正整数；主站、前置机共享同一套点号语义。
- IEC 104 多字节字段除特别说明外均为小端（低字节在前）。

## 1. 业务点类型

`PointType` 枚举与 `points.csv` 的 `type` 列一一对应，解析时转大写。

| 类型 | 名称 | 含义 | 当前代码用途 |
|---|---|---|---|
| `YC` | 遥测 | 连续量测量 | 按 `raw × scale + offset` 换算；参与限值告警、历史存储 |
| `YX` | 遥信 | 开关量/状态量 | 不换算；变位生成 SOE；可作为一次设备状态点、压板状态 |
| `YK` | 遥控 | 开关控制命令 | 不参与轮询；通过命令接口下发，等待 104 确认 |
| `YT` | 遥调 | 定值/模拟量设定 | 不参与轮询；按模拟量换算并参与限值展示，通过命令接口下发 |
| `YM` | 遥脉 | 脉冲量/电能量 | 当前按模拟量处理（`YC/YT/YM` 同一换算分支），未实现脉冲累计逻辑 |
| `YV` | 遥视 | 视频/图像类点 | 当前仅作为点表元数据与展示占位，无专用采集/控制逻辑 |

补充规则：

- `PointTable` 不校验 `type` 枚举，任意大写字符串都会保留；仅 `YC/YX/YK/YT/YM/YV` 有业务分支。
- 驱动轮询：Modbus 跳过 `YK`；MMS Mock 与私有帧跳过 `YK/YT`。
- 拓扑绑定只接受 `YC/YX/YK/YT` 对应的 `yc/yx/yk/yt/plate`，`YM/YV` 不能直接绑定到二次装置。

## 2. 品质码

### 2.1 实际取值

| quality | 含义 | 产生位置 | 说明 |
|---|---|---|---|
| `valid` | 有效 | 驱动读成功、`UnifiedEvent` 默认值、MMS Mock 读响应 | 正常数据 |
| `invalid` | 无效 | FEP 通道离线（`markChannelInvalid`）、104 QDS IV | 拓扑任一绑定为 `invalid` 即判装置无效 |
| `timeout` | 超时 | Modbus / MMS / 私有帧读失败 | 读失败时仍会上送该点，值为 0 |
| `not_init` | 未初始化 | `PointValue` 默认值、拓扑未采集到值、104 QDS NT | 首次采集前的状态 |
| `substituted` | 取代 | 104 QDS SB | 人工/替代值 |
| `blocked` | 封锁 | 104 QDS BL | 点被封锁 |
| `old` | 旧值 | 104 主站解码 QDS NT | 主站把 NT 位解释为旧值 |
| `overlimit` | 越限 | 104 主站解码 QDS OV（仅测量值） | 测量值溢出/越限标志 |
| `comm_fail` | 通信失败 | 仅 `AlarmEngine` 品质判断识别 | 当前无驱动产生；效果等同采集品质异常 |

> `invalid`、`false`、`timeout`、`error` 在 `qualityByte()` 中都会编码为 IV 位；其中 `error`、`false` 只是编码别名，当前驱动不会以上述名称上送。`not_init` 与 `old` 编码为 NT 位。

### 2.2 IEC 104 QDS 位映射

| 位 | 掩码 | 名称 | 编码（写） | 解码（读） |
|---|---|---|---|---|
| IV | `0x80` | 无效 | `invalid/false/timeout/error` | `invalid` |
| NT | `0x40` | 非当前/未初始化 | `not_init/old` | 前置机 `not_init`；主站 `old` |
| SB | `0x20` | 取代 | `substituted` | `substituted` |
| BL | `0x10` | 封锁 | `blocked` | `blocked` |
| OV | `0x01` | 越限 | 不编码 | 测量值解码为 `overlimit` |

主站解码优先级：`IV > BL > SB > NT > OV > valid`；遥信（SIQ/DIQ）不判断 OV 位。

### 2.3 品质与状态的关系

| 判断 | 规则 |
|---|---|
| 装置无效 | 任一绑定点 `quality != "valid"` |
| 设备带电/闭合 | 仅 `breaker`、`disconnector` 读取 `statusPointNo`；`invalid` 时不闭合，`value > 0.5` 判闭合 |
| 点表未采集 | 实时快照中无该点，拓扑接口显示 `not_init` |
| 命令成功 | 与品质码无关，由 `commandCompleted` 的 `ok` 表示 |

## 3. IEC 104 类型标识

### 3.1 类型标识表

| 类型标识 | 名称 | 方向 | 源码处理 | 说明 |
|---|---|---|---|---|
| 1 | `M_SP_NA_1` | 前置机 → 主站 | 主站可解码 | 单点遥信，SIQ 1 字节 |
| 3 | `M_DP_NA_1` | 前置机 → 主站 | 主站可解码 | 双点遥信，DIQ 1 字节 |
| 9 | `M_ME_NA_1` | 前置机 → 主站 | 主站可解码 | 归一化遥测，2 字节有符号 / 32768 |
| 11 | `M_ME_NB_1` | 前置机 → 主站 | 主站可解码 | 标度化遥测，2 字节有符号 |
| 13 | `M_ME_NC_1` | 前置机 → 主站 | 前置机上送、主站解码 | 短浮点遥测，4 字节 IEEE754 |
| 30 | `M_SP_TB_1` | 前置机 → 主站 | 前置机上送、主站解码 | 带 CP56Time2a 的单点遥信 |
| 31 | `M_DP_TB_1` | 前置机 → 主站 | 前置机上送、主站解码 | 带 CP56Time2a 的双点遥信 |
| 36 | `M_ME_TF_1` | 前置机 → 主站 | 主站可解码 | 带 CP56Time2a 的短浮点遥测 |
| 45 | `C_SC_NA_1` | 主站 → 前置机 | 双向 | 单点遥控；`select/execute` |
| 46 | `C_DC_NA_1` | 主站 → 前置机 | 双向 | 双点遥控；点级 `extra.ykType=double` 时使用 |
| 50 | `C_SE_NC_1` | 主站 → 前置机 | 双向 | 短浮点遥调 |
| 100 | `C_IC_NA_1` | 双向 | 双向 | 总召唤及总召确认 |
| 103 | `C_CS_NA_1` | 双向 | 双向 | 时钟同步及对时确认 |

### 3.2 传送原因

| 原因码 | 名称 | 用途 |
|---|---|---|
| 1 | `CausePeriodic` | 周期上送 |
| 2 | `CauseBackground` | 背景扫描 |
| 3 | `CauseSpontaneous` | 突发/变位上送 |
| 4 | `CauseInitialized` | 初始化 |
| 5 | `CauseRequest` | 请求 |
| 6 | `CauseActivation` | 激活 |
| 7 | `CauseActivationCon` | 激活确认 |
| 10 | `CauseActivationTerm` | 激活终止 |
| 20 | `CauseInterrogated` | 总召响应 |
| 44 | `CauseUnknownType` | 未知类型标识 |
| 45 | `CauseUnknownCause` | 未知传送原因 |
| 46 | `CauseUnknownCommonAddress` | 未知公共地址 |
| 47 | `CauseUnknownIoa` | 未知信息体地址 |

### 3.3 监控方向数据布局

| 类型 | 信息体布局 | 时标 |
|---|---|---|
| 1 / 3 | IOA(3) + SIQ/DIQ(1) | 无 |
| 30 / 31 | IOA(3) + SIQ/DIQ(1) + CP56(7) | CP56Time2a |
| 9 / 11 | IOA(3) + 有符号 16 位值(2) + QDS(1) | 无 |
| 13 | IOA(3) + IEEE754 float(4) + QDS(1) | 无 |
| 36 | IOA(3) + IEEE754 float(4) + QDS(1) + CP56(7) | CP56Time2a |

> 上表为单对象布局；`SQ=1` 时后续对象省略 IOA，IOA 依次加 1。

## 4. 私有帧

### 4.1 帧结构

```text
AA55 | len(u16) | addr(u16) | func(u8) | data(len-3 字节) | crc16(u16, 可选)
```

| 字段 | 长度 | 类型 | 取值范围 | 说明 |
|---|---|---|---|---|
| 帧头 | 2 | 固定字节 | `0xAA 0x55` | 非法帧头会清空接收缓冲 |
| `len` | 2 | uint16 | 3–1024 | 等于 `addr + func + data` 的字节数 |
| `addr` | 2 | uint16 | 0–65535 | 从站地址；主站固定发送 1 |
| `func` | 1 | uint8 | 0x01/0x03/0x05/0x06；错误响应最高位置 1 | 功能码 |
| `data` | `len-3` | bytes | 0–1021 字节 | 载荷 |
| `crc16` | 2 | uint16 | 可选 | 仅当通道/服务开启 `crc` 时存在 |

整帧长度：`4 + len + (crc ? 2 : 0)`。

### 4.2 功能码与载荷

| `func` | 请求 `data` | 响应 `data` | 说明 |
|---|---|---|---|
| `0x01` | 索引(u16) + 数量(u16) | 字节数(u8) + 线圈字节 | 读线圈；主站数量固定 1 |
| `0x03` | 索引(u16) + 数量(u16) | 字节数(u8) + 寄存器字节 | 读保持寄存器；主站数量固定 1 |
| `0x05` | 索引(u16) + 值(u16，`FF00`/`0000`) | 原样回显 | 写单线圈 |
| `0x06` | 索引(u16) + 值(u16) | 原样回显 | 写单寄存器 |
| 高位 `0x80` | — | 异常码(u8) | 异常响应，主站按失败处理 |

### 4.3 CRC 与字节序

| 项目 | 取值 |
|---|---|
| 算法 | CRC-16/MODBUS |
| 初值 | `0xFFFF` |
| 多项式 | `0xA001`（反射形式，对应正常式 `0x8005`） |
| 输入/输出反射 | 是 |
| 结果异或 | `0x0000` |
| 校验范围 | 从 `len` 字段开始到 `data` 结束，即 `frame[2 .. 2+len)` |
| CRC 存放 | 帧尾 2 字节 |
| 多字节端序 | `len`、`addr`、16 位数据、CRC 均按配置的 `byteOrder`：`little` 或 `big` |
| `func` | 恒为单字节，不参与端序 |

### 4.4 长度限制

| 限制 | 值 | 失败表现 |
|---|---|---|
| 最小 `len` | 3 | `Bad`，缓冲清空 |
| 最大 `len` | 1024 | `Bad`，缓冲清空 |
| `data` 最大 | 1021 字节 | 编码端需自行约束 |
| 帧头不足 4 字节 | — | `NeedMore`，继续收 |
| 整帧未收齐 | — | `NeedMore`，继续收 |
| CRC 不匹配 | — | `Bad`，缓冲已移除该帧 |

## 5. MMS Mock JSON 行协议

### 5.1 传输约定

- TCP 长连接/短连接均可；每行一个 JSON 对象，以 `\n` 结束。
- 主站每次事务新建连接、发送一行、读取到 `\n` 后关闭。
- `id` 格式：`HR:<index>` 或 `CO:<index>`，区域大小写不敏感，`index ≥ 0`。

### 5.2 请求与响应

| 操作 | 请求示例 | 成功响应示例 |
|---|---|---|
| 读保持寄存器 | `{"id":"HR:0"}` | `{"id":"HR:0","value":235,"quality":"valid","ts":"2026-12-13T10:20:30.456"}` |
| 读线圈 | `{"id":"CO:0"}` | `{"id":"CO:0","value":1,"quality":"valid","ts":"2026-12-13T10:20:30.456"}` |
| 写保持寄存器 | `{"id":"HR:5","value":4500}` | `{"id":"HR:5","ok":true,"ts":"2026-12-13T10:20:30.456"}` |
| 写线圈 | `{"id":"CO:0","value":1}` | `{"id":"CO:0","ok":true,"ts":"2026-12-13T10:20:30.456"}` |

### 5.3 字段

| 字段 | 类型 | 出现位置 | 说明 |
|---|---|---|---|
| `id` | string | 请求/响应 | 点标识；响应原样回显 |
| `value` | number | 读写请求、读响应 | 写请求存在 `value` 即判为写操作；HR 按 `qRound` 转 `uint16`，CO 按 `>0` 转布尔 |
| `quality` | string | 读响应 | 模拟器固定返回 `valid` |
| `ok` | bool | 写响应 | 写入是否成功 |
| `error` | string | 错误响应 | 见下表 |
| `ts` | string | 响应 | 服务器时间，ISO 8601 毫秒 |

### 5.4 错误

| `error` 值 | 触发条件 | 是否带 `ts` |
|---|---|---|
| `exception` | 模拟器故障注入为 `exception` | 否 |
| `bad id` | `id` 不是两段，或索引非法 | 否 |
| `unknown area` | 区域不是 `HR/CO` | 是（错误对象生成后统一追加） |

## 6. 拓扑实体

### 6.1 实体与主外键

| 实体 | 主键 | 外键/引用 | 存储文件 |
|---|---|---|---|
| station | `id` | — | `stations.json` |
| voltageLevel | `id` | 所属 station（嵌套） | `stations.json` |
| bay | `id` | `voltageLevelId` → voltageLevel；所属 station（嵌套） | `stations.json` |
| node | `id` | `stationId` → station | `equipment.json` |
| equipment | `id` | `stationId`、`voltageLevelId`、`bayId`、`fromNode`、`toNode`、`statusPointNo` | `equipment.json` |
| device | `id` | `stationId`、`bayId` | `devices.json` |
| binding | (`deviceId`, `ioa`, `iecType`) | `deviceId` → device；`pointNo` → 主站 `point_def` | `bindings.csv` 或 `devices.json.bindings` |

### 6.2 station

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 站 ID，全局唯一 |
| `name` | string | — | 站名称 |
| `order` | int | 数组下标 | 排序 |
| `canvas.width` | int | 1600 | 画布宽，最小 800 |
| `canvas.height` | int | 900 | 画布高，最小 560 |
| `voltageLevels` | array | `[]` | 电压等级 |

### 6.3 voltageLevel

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 全局唯一 |
| `name` | string | 同 `id` | 名称 |
| `band` | int | 数组下标 | 横向条带，越小越靠上 |
| `bays` | array | `[]` | 间隔 |

### 6.4 bay

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 全局唯一 |
| `name` | string | 同 `id` | 名称 |
| `type` | string | `line` | 常用 `line/coupler/pt/transformer/section/feeder` |
| `order` | int | 数组下标 | 排序 |
| `templateId` | string | 空 | 模板标识 |
| `voltageLevelId` | string | 由嵌套关系写入 | 运行时字段，不在 JSON 中填写 |

### 6.5 node

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 节点 ID，全局唯一 |
| `stationId` | string | — | 所属站，必须存在 |
| `source` | bool | false | 电源点，带电传播起点 |

### 6.6 equipment

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 全局唯一 |
| `name` | string | — | 名称 |
| `type` | string | — | `busbar/breaker/disconnector/earthSwitch/transformer/line/load` |
| `stationId` | string | 由 `bayId` 推导 | 所属站 |
| `bayId` | string | 空 | 所属间隔 |
| `voltageLevelId` | string | 由间隔/首个电压等级推导 | 所属电压等级 |
| `fromNode` | string | 空 | 起点节点 |
| `toNode` | string | 空 | 终点节点 |
| `symbol` | string | 按类型默认 | 图元名 |
| `statusPointNo` | int | 0 | 开关状态点号 |
| `decorative` | bool | false | 装饰设备，不参与连通 |
| `layout.x` | int | -99999 | 画布 X |
| `layout.y` | int | -99999 | 画布 Y |
| `layout.w` | int | 0 | 宽，0 用默认 |
| `layout.h` | int | 0 | 高，0 用默认 |
| `layout.rot` | int | 0 | 旋转角度 |

### 6.7 device

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `id` | string | — | 全局唯一；API 写入限 `^[A-Za-z0-9_.-]{1,64}$` |
| `name` | string | — | 名称 |
| `type` | string | `custom` | `protection/measure/plate/recorder/meter/automation/custom` |
| `stationId` | string | 由 `bayId` 推导 | 所属站 |
| `bayId` | string | 空 | 所属间隔 |
| `model` | string | 空 | 型号 |
| `vendor` | string | 空 | 厂商 |
| `symbol` | string | 同 `type` | 图元名 |
| `layout.x` | int | -99999 | 画布 X |
| `layout.y` | int | -99999 | 画布 Y |
| `bindings` | array | `[]` | 内嵌绑定；存在 `bindings.csv` 时忽略 |

### 6.8 binding

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `deviceId` / `device_id` | string | — | 所属装置 |
| `pointNo` / `point_no` | int | — | 主站点号，必须存在 |
| `pointKind` / `point_kind` | string | 由点类型推导 | `yc/yx/yk/yt/plate` |
| `ioa` | int | 同点号 | 信息体地址 |
| `iecType` / `iec_type` | int | 按类型推导 | 104 类型标识 |
| `label` | string | 空 | 展示标签 |

`(ioa, iecType)` 是全局唯一键；同一对值不能出现在两个装置中。

## 7. SQLite 表结构

数据库通过 `PRAGMA user_version` 管理版本，当前为 `1`。新库执行全部 DDL 并写入版本 1；版本等于 1 时跳过建表；版本高于 1 时拒绝启动。

### 7.1 point_def

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `point_no` | INTEGER | PRIMARY KEY | 点号 |
| `name` | TEXT | — | 点名称 |
| `type` | TEXT | — | `YC/YX/YK/YT/YM/YV` |
| `channel_id` | TEXT | — | 通道 ID |
| `protocol` | TEXT | — | 协议 |
| `ref` | TEXT | — | 协议引用 |
| `unit` | TEXT | — | 单位 |
| `scale` | REAL | DEFAULT 1 | 缩放系数 |
| `offset` | REAL | DEFAULT 0 | 偏移 |
| `limit_hh` | REAL | 可空 | 上上限 |
| `limit_h` | REAL | 可空 | 上限 |
| `limit_l` | REAL | 可空 | 下限 |
| `limit_ll` | REAL | 可空 | 下下限 |
| `group_name` | TEXT | — | 分组 |
| `raw_base` | INTEGER | DEFAULT 0 | 压板控制字基数 |

启动或点表导入时先 `DELETE FROM point_def` 再全量插入。

### 7.2 history

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增 ID |
| `point_no` | INTEGER | — | 点号 |
| `value` | REAL | — | 工程值 |
| `quality` | TEXT | — | 品质码 |
| `ts` | TEXT | — | 采集时间 |

索引：`idx_history_ts(point_no, ts)`。

写入时机：值变化，或距该点上一条历史超过 `historyPeriodMs`（主站按 `qMax(1000, 配置值)`）。

### 7.3 alarm

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增 ID |
| `point_no` | INTEGER | — | 点号；通道级告警为 0 |
| `level` | INTEGER | — | 1/2/3 |
| `type` | TEXT | — | `limit/change/comm/device/control/decode` |
| `text` | TEXT | — | 告警文本 |
| `value` | REAL | — | 触发值 |
| `occur_time` | TEXT | — | 发生时间 |
| `ack_time` | TEXT | — | 确认时间 |
| `ack_user` | TEXT | — | 确认人 |
| `recover_time` | TEXT | — | 恢复时间 |
| `state` | TEXT | — | `active/acked/recovered` |

无额外索引。更新只改 `ack_time/ack_user/recover_time/state`。

### 7.4 soe

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增 ID |
| `point_no` | INTEGER | — | 点号 |
| `old_value` | REAL | — | 变位前值 |
| `new_value` | REAL | — | 变位后值 |
| `raw_value` | INTEGER | — | 原始值（声明为 INTEGER，写入绑定为 double） |
| `quality` | TEXT | — | 品质码 |
| `occur_time` | TEXT | — | 发生时间 |
| `receive_time` | TEXT | — | 接收时间 |
| `channel_id` | TEXT | — | 通道 |

无额外索引。仅 `YX` 变位写入。

### 7.5 audit

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增 ID |
| `user` | TEXT | — | 操作用户 |
| `action` | TEXT | — | 操作名，如“启动通道”“修改通道”“导入点表”“告警确认” |
| `target` | TEXT | — | 操作对象 |
| `detail` | TEXT | — | 详情（如通道修改 JSON） |
| `ts` | TEXT | — | 时间 |

无额外索引。

### 7.6 message_log

| 列 | 声明类型 | 约束 | 含义 |
|---|---|---|---|
| `id` | INTEGER | PRIMARY KEY AUTOINCREMENT | 自增 ID |
| `channel_id` | TEXT | — | 通道 |
| `protocol` | TEXT | — | 协议 |
| `dir` | TEXT | — | `rx`/`tx` |
| `hex` | TEXT | — | 原始报文十六进制 |
| `summary` | TEXT | — | 摘要 |
| `ts` | TEXT | — | 时间 |

无额外索引、无自动清理。

### 7.7 告警等级与类型

| 值 | 含义 |
|---|---|
| `level=1` | 紧急：越过上上限/下下限、通道通信中断 |
| `level=2` | 重要：越过上限/下限、点采集品质异常（`invalid/timeout/comm_fail`）、压板状态异常、命令失败、解码失败 |
| `level=3` | 一般：遥信变位（30 秒后自动恢复） |

| `type` | 触发条件 |
|---|---|
| `limit` | 遥测越限，恢复后自动 `recovered` |
| `change` | 遥信变位 |
| `comm` | 通道离线/链路中断 |
| `device` | 压板控制字为 2/3 等异常状态 |
| `control` | 遥控/遥调失败 |
| `decode` | 报文解码失败 |

## 8. 实时快照、API 与 WebSocket

### 8.1 实时点结构（PointValue）

| 字段 | 类型 | 默认值 | 说明 |
|---|---|---|---|
| `pointNo` | int | 0 | 点号 |
| `name` | string | 空 | 点名 |
| `type` | string | 空 | 点类型 |
| `protocol` | string | 空 | 协议 |
| `channelId` | string | 空 | 通道 |
| `ref` | string | 空 | 协议引用 |
| `unit` | string | 空 | 单位 |
| `raw` | double | 0 | 原始值 |
| `value` | double | 0 | 工程值 |
| `quality` | string | `not_init` | 品质码 |
| `timestamp` | string | 空 | 采集时间 |
| `soe` | bool | false | 本次是否为 `YX` 变位 |
| `level` | int | 0 | 当前未赋值，恒为 0；告警等级见 `AlarmRecord.level` |

首次采集只建立基准，不产生变位、不写 SOE。

### 8.2 API 响应包裹

```json
{ "code": 0, "message": "ok", "data": ... }
```

失败时 `code != 0`，`data` 为 `null`；未登录返回 HTTP 401，权限不足返回 403。

### 8.3 主要查询接口

| 方法与路径 | 角色 | 参数 | 返回 |
|---|---|---|---|
| `GET /api/realtime/snapshot` | viewer | — | `PointValue` 数组，按点号升序 |
| `GET /api/points` | viewer | `type`、`keyword` | 点定义数组 |
| `GET /api/history` | viewer | `points`（逗号分隔）、`from`、`to`、`limit`（1–20000，默认 5000） | 历史数组 |
| `GET /api/soe` | viewer | `from`、`to`、`limit`（1–5000，默认 200） | SOE 数组 |
| `GET /api/alarms` | viewer | `level`、`state`、`from`、`to`、`page`、`size`（1–500，默认 20） | `{total,page,size,items}` |
| `GET /api/messages` | viewer | `channelId`、`protocol`、`limit`（1–5000，默认 300） | 报文数组 |
| `GET /api/topology/state` | viewer | — | 全部站点状态 |
| `GET /api/topology/stations/<id>/state` | viewer | — | 单站状态 |
| `POST /api/alarms/<id>/ack` | operator | — | 确认告警 |
| `POST /api/topology/reload` | admin | — | 重新加载拓扑 |

### 8.4 记录型 JSON

SOE（`soeToJson`）：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | int64 | 记录 ID |
| `pointNo` | int | 点号 |
| `oldValue` | double | 旧值 |
| `newValue` | double | 新值 |
| `rawValue` | double | 原始值 |
| `quality` | string | 品质 |
| `occurTime` | string | 发生时间 |
| `receiveTime` | string | 接收时间 |
| `channelId` | string | 通道 |

告警（`alarmToJson`）：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | int64 | 记录 ID |
| `pointNo` | int | 点号；通道告警为 0 |
| `level` | int | 1/2/3 |
| `type` | string | `limit/change/comm/device/control/decode` |
| `text` | string | 文本 |
| `value` | double | 触发值 |
| `occurTime` | string | 发生时间 |
| `ackTime` | string | 确认时间 |
| `ackUser` | string | 确认人 |
| `recoverTime` | string | 恢复时间 |
| `state` | string | `active/acked/recovered` |

报文（`rawFrameToJson`）：

| 字段 | 类型 | 说明 |
|---|---|---|
| `channelId` | string | 通道 |
| `protocol` | string | 协议 |
| `dir` | string | `rx`/`tx` |
| `hex` | string | 十六进制报文 |
| `summary` | string | 摘要 |
| `timestamp` | string | 时间 |

### 8.5 WebSocket

主站/单进程的 WebSocket 为独立端口（默认 18081），无路径；连接建立后立即收到心跳。消息统一为：

```json
{ "type": "<类型>", "data": <负载> }
```

| `type` | `data` 结构 | 触发 |
|---|---|---|
| `heartbeat` | 无（只有 `type`） | 新连接建立 |
| `point` | `PointValue` | 每次实时点更新 |
| `soe` | SOE JSON | `YX` 变位 |
| `alarm` | 告警 JSON | 告警产生或状态变化 |
| `message` | 报文 JSON | 收到/发出原始帧 |
| `channel` | `{id, online}` | 通道上下线 |
| `command` | `{channelId, pointNo, ok, message}` | 遥控/遥调完成 |
| `topology` | `{}` | 拓扑组态重载成功 |
| `topologyState` | 见 8.6 | 开关/带电状态变化，约 900 ms 节流 |

### 8.6 拓扑状态结构（topologyState）

```json
{
  "ts": "2026-12-13T10:20:30.456",
  "stations": {
    "st220": {
      "stationId": "st220",
      "ts": "2026-12-13T10:20:30.456",
      "equipment": {
        "st220-eq-q201": { "closed": true, "invalid": false, "quality": "valid", "energized": true }
      },
      "nodes": { "st220-n201a": true },
      "devices": {
        "dev-st220-201-prt": { "invalid": false, "overLimit": false }
      }
    }
  }
}
```

| 字段 | 类型 | 说明 |
|---|---|---|
| `ts` | string | 生成时间 |
| `stations` | object | 以站 ID 为键 |
| `stations.<id>.stationId` | string | 站 ID |
| `stations.<id>.equipment.<eqId>.closed` | bool | 仅 `breaker/disconnector` 读取状态点，其余类型恒为 true |
| `stations.<id>.equipment.<eqId>.invalid` | bool | 状态点品质非 valid |
| `stations.<id>.equipment.<eqId>.quality` | string | 状态点品质；无状态点或非开关/隔离开关时为空字符串 |
| `stations.<id>.equipment.<eqId>.energized` | bool | 任一端节点带电 |
| `stations.<id>.nodes.<nodeId>` | bool | 节点是否带电 |
| `stations.<id>.devices.<devId>.invalid` | bool | 任一绑定品质非 valid |
| `stations.<id>.devices.<devId>.overLimit` | bool | 任一绑定越限 |

装置详情的 `bindings[]` 另含：`pointNo`、`pointKind`、`ioa`、`iecType`、`label`、`pointName`、`pointType`、`unit`、`value`、`raw`、`quality`、`timestamp`、`invalid`、`overLimit`；配置限值时追加 `limited`、`limitHH`、`limitH`、`limitL`、`limitLL`。

## 9. 数据保留与生命周期

| 项目 | 策略 | 实现状态 |
|---|---|---|
| 历史数据保留天数 | `db.historyDays`，主站默认 30，前置机配置为 7，单进程默认 30 | 仅读取配置；当前源码没有 `DELETE FROM history` 或定时清理，实际不会自动删除 |
| 历史写入频率 | 变化立即写；无变化时按 `historyPeriodMs`（默认 5000 ms，最小 1000 ms）写 | 已实现 |
| 告警/ SOE / 审计 / 报文 | 持续追加 | 无自动清理 |
| 日志轮转 | 单文件 10 MB；超过后删除旧的 `psst.log.1`，将当前文件重命名为 `psst.log.1`，只保留 1 个历史文件 | 已实现 |
| 日志文件 | `<log.dir>/psst.log` | 已实现 |
| 数据库结构版本 | `PRAGMA user_version = 1` | 已实现；高于 1 拒绝启动 |
| 数据库建表 | 新库一次性创建 6 张表与 1 个索引 | 已实现 |
| 点表同步 | 启动/导入时全量重建 `point_def` | 已实现 |

> 由于历史清理未实现，长期运行需要外部运维手段控制 `history`、`alarm`、`soe`、`message_log` 的体积；`historyDays` 目前只是配置项，不是生效的保留策略。
