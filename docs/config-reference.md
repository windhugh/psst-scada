# 配置参考

本文描述仓库中四类运行入口（单进程 `psst`、前置机 `psst-fep`、主站 `psst-master`、装置模拟器 `psst-sim`）的配置来源、字段含义、默认值与生效方式。

- 所有默认值、取值范围均以 `src/common/Config.cpp`、各进程 `main_*.cpp`、`DriverManager.cpp`、`MappingTable.cpp`、`PointTable.cpp`、`TopologyService.cpp`、`AuthService.cpp` 为准。
- 源码中存在但未被读取的字段会明确标注“当前版本未生效”，避免按历史文档误配。
- 相对路径的解析顺序为：当前工作目录 → 可执行文件所在目录（见各入口的 `resolvePath()`）。

## 1. 配置文件总览

| 文件 | 所属进程 | 用途 | 生效方式 |
|---|---|---|---|
| `config/app.json` | 单进程 `psst` | HTTP/WS/Web/数据库/采集/日志/内置 Modbus 从站端口 | 修改后重启进程 |
| `config/channels.json` | 单进程 `psst` | 内置仿真从站、DL/T 860 仿真、IEC 104 测试链路 | 启动时读取；运行期可通过通道 API 启停/修改；手工改文件需重启 |
| `config/points.csv` | 单进程 `psst` | 单进程演示点表 | 启动时读取；`POST /api/points/import` 可在运行期导入并写回文件；手工改文件需重启 |
| `config/users.json` | 单进程 `psst` | 登录账号 | 修改后重启进程 |
| `config/fep/app.json` | 前置机 `psst-fep` | 日志目录、数据库路径、IEC 104 服务端参数 | 修改后重启进程 |
| `config/fep/channels.json` | 前置机 `psst-fep` | 装置侧采集通道（Modbus / MMS Mock / IEC 61850 / 私有帧） | 启动时读取；当前入口未启动 HTTP/API，手工修改需重启 |
| `config/fep/points.csv` | 前置机 `psst-fep` | 前置机采集点表（含 `HR:`、`CO:` 引用） | 修改后重启进程 |
| `config/fep/mapping.csv` | 前置机 `psst-fep` | 点号 → IEC 104 IOA/类型标识映射 | 修改后重启进程 |
| `config/master/app.json` | 主站 `psst-master` | HTTP/WS/Web/数据库/采集/日志 | 修改后重启进程 |
| `config/master/channels.json` | 主站 `psst-master` | IEC 104 客户端通道 | 启动时读取；运行期可通过通道 API 启停/修改并写回文件；手工改文件需重启 |
| `config/master/points.csv` | 主站 `psst-master` | 主站点表（`IOA=` 引用） | 启动时读取；`POST /api/points/import` 可在运行期导入并写回；手工改文件需重启 |
| `config/master/users.json` | 主站 `psst-master` | 登录账号 | 修改后重启进程 |
| `config/master/topology/stations.json` | 主站 `psst-master` | 站、电压等级、间隔层级与画布 | 自动热加载（1 s 轮询 mtime）+ `POST /api/topology/reload` |
| `config/master/topology/equipment.json` | 主站 `psst-master` | 电气节点与一次设备 | 同上 |
| `config/master/topology/devices.json` | 主站 `psst-master` | 二次装置 | 同上 |
| `config/master/topology/bindings.csv` | 主站 `psst-master` | 装置与点的绑定 | 同上 |
| `config/sim/app.json` | 装置模拟器 `psst-sim` | Modbus/MMS/IEC 61850/私有帧监听地址与 HTTP 控制口 | 修改后重启进程 |

> 进程入口差异：`psst-fep` 的 `main_fep.cpp` 只启动 IEC 104 服务端与采集驱动，未创建 `QHttpServer`/`WsHub`；`config/fep/app.json` 中的 `http`、`ws`、`web` 字段可被 `AppConfig` 读出，但当前入口未使用。`psst-master` 与单进程 `psst` 启动 HTTP + WebSocket；`psst-sim` 启动 HTTP 控制接口，不启动 WebSocket。

## 2. app.json

### 2.1 读取规则

`AppConfig::load()` 要求文件内容是一个 JSON 对象，否则加载失败并退出进程。各节按需读取，缺节或缺字段时使用下表的默认值；多余字段被忽略。`AppConfig` 只读，运行期不重新读取。

加载完成后 `configDir()` 记录为该文件所在目录；主站的路由、点表、拓扑目录等仍通过固定的 `config/master/...` 相对路径解析。

### 2.2 公共节

| 字段 | 类型 | 默认值 | 取值范围/约束 | 说明 |
|---|---|---|---|---|
| `http.host` | string | `0.0.0.0` | 合法 IPv4；`0.0.0.0` 表示全部网卡 | HTTP 监听地址 |
| `http.port` | int | `18080` | 1–65535 | HTTP 监听端口 |
| `ws.port` | int | `18081` | 1–65535 | WebSocket 独立监听端口，无路径；当前 `psst-fep` 未启动 |
| `web.dir` | string | `web/dist` | 存在的静态目录 | Vue 构建产物目录 |
| `db.path` | string | `data/psst.db` | 可创建文件的路径 | SQLite 数据库文件 |
| `db.historyDays` | int | `30` | 建议 ≥1 | 历史数据保留天数配置；当前版本只读取，未实现自动清理（见数据字典） |
| `collect.defaultPeriodMs` | int | `1000` | 建议 ≥100 | 默认采集周期；当前版本未在驱动中读取 |
| `collect.historyPeriodMs` | int | `5000` | 主站启动时按 `qMax(1000, 值)` 处理 | 历史写入最小间隔 |
| `log.dir` | string | `logs` | 可创建目录 | 日志目录，文件固定为 `psst.log` |
| `log.level` | string | `info` | `debug/info/warn/error` | 日志级别配置；当前 `Logger` 未按级别过滤 |
| `sim.modbusSlavePort` | int | `15020` | 1–65535 | 单进程内置 Modbus 从站端口；仅单进程入口读取 |

示例（单进程）：

```json
{
  "http": { "host": "0.0.0.0", "port": 18080 },
  "ws": { "port": 18081 },
  "web": { "dir": "web/dist" },
  "db": { "path": "data/psst.db", "historyDays": 30 },
  "collect": { "defaultPeriodMs": 1000, "historyPeriodMs": 5000 },
  "log": { "dir": "logs", "level": "info" },
  "sim": { "modbusSlavePort": 15020 }
}
```

### 2.3 各进程的实际取值

| 进程 | 配置文件 | `http.port` | `ws.port` | `db.path` | `historyDays` | 额外节 |
|---|---|---|---|---|---|---|
| 单进程 `psst` | `config/app.json` | 18080 | 18081 | `data/psst.db` | 30 | `sim` |
| 前置机 `psst-fep` | `config/fep/app.json` | 18082（当前未启动 HTTP） | 18083（当前未启动 WS） | `data/fep.db` | 7 | `iec104` |
| 主站 `psst-master` | `config/master/app.json` | 18080 | 18081 | `data/master.db` | 30 | 无 |
| 装置模拟器 `psst-sim` | `config/sim/app.json` | 18084 | 无 | 无 | 无 | `modbus`、`mms`、`iec61850`、`privateFrame` |

### 2.4 iec104 节（前置机）

| 字段 | 类型 | 默认值 | 取值范围/约束 | 说明 |
|---|---|---|---|---|
| `host` | string | `0.0.0.0` | 合法 IPv4 | IEC 104 服务端监听地址 |
| `port` | int | `2404` | 1–65535 | IEC 104 服务端监听端口 |
| `commonAddress` | int | `1` | 0–65535 | 公共地址 CA，写入 ASDU |
| `k` | int | `12` | 建议 1–32767 | 发送窗口 `k`，调用 `Iec104Server::setLinkParams()` |
| `w` | int | `8` | 建议 1–32767 | 接收窗口 `w`，调用 `Iec104Server::setLinkParams()` |
| `t1Ms` | int | `15000` | 毫秒 | 当前版本未读取，预留 |
| `t2Ms` | int | `10000` | 毫秒 | 当前版本未读取，预留 |
| `t3Ms` | int | `20000` | 毫秒 | 当前版本未读取，预留 |

示例：

```json
"iec104": {
  "host": "0.0.0.0", "port": 2404, "commonAddress": 1,
  "k": 12, "w": 8, "t1Ms": 15000, "t2Ms": 10000, "t3Ms": 20000
}
```

### 2.5 modbus / mms / iec61850 / privateFrame 节（装置模拟器）

| 字段 | 类型 | 默认值 | 取值范围/约束 | 说明 |
|---|---|---|---|---|
| `modbus.host` | string | `127.0.0.1` | 合法 IPv4 | Modbus TCP 从站监听地址；模拟器代码按 `127.0.0.1` 回退 |
| `modbus.port` | int | `15020` | 1–65535 | Modbus TCP 从站端口 |
| `modbus.intervalMs` | int | `1000` | 毫秒 | 当前版本未读取，模拟量刷新固定 1000 ms |
| `mms.host` | string | `127.0.0.1` | 合法 IPv4 | MMS Mock 行协议监听地址 |
| `mms.port` | int | `11102` | 1–65535 | MMS Mock 端口 |
| `iec61850.host` | string | `127.0.0.1` | 合法 IPv4 | 61850 MMS 服务端监听地址 |
| `iec61850.port` | int | `102` | 1–65535 | 61850 MMS 端口（ISO-on-TCP） |
| `iec61850.domain` | string | `TEMPLATE` | 非空 | MMS 逻辑设备域名 |
| `iec61850.points[]` | array | 内置 8 点 | 见下表 | 最小数据模型：61850 对象 → 仿真寄存器/线圈 |
| `iec61850.points[].ref` | string | 无 | 非空 | MMS itemId，如 `GGIO1$ST$Ind1$stVal` |
| `iec61850.points[].type` | string | `float` | `boolean/float/int` | 数据类型 |
| `iec61850.points[].source` | string | 无 | `HR:索引` / `CO:索引` | 映射到仿真保持寄存器或线圈 |
| `iec61850.points[].scale` | number | `1.0` | 任意 | 读值乘以该系数；写值除以该系数 |
| `iec61850.points[].writable` | bool | `false` | `true/false` | 是否允许 MMS Write（控制对象） |
| `privateFrame.host` | string | `127.0.0.1` | 合法 IPv4 | 私有帧监听地址 |
| `privateFrame.port` | int | `11103` | 1–65535 | 私有帧端口 |
| `privateFrame.crc` | bool | `true` | `true/false` | 帧尾是否携带 CRC16 |
| `privateFrame.byteOrder` | string | `little` | `little/big`（大小写不敏感） | 长度、地址、数据、CRC 的字节序 |

示例：

```json
{
  "http": { "host": "0.0.0.0", "port": 18084 },
  "modbus": { "host": "127.0.0.1", "port": 15020, "intervalMs": 1000 },
  "mms": { "host": "127.0.0.1", "port": 11102 },
  "iec61850": {
    "host": "127.0.0.1", "port": 102, "domain": "TEMPLATE",
    "points": [
      { "ref": "MMXN1$MX$Amp$f", "type": "float", "source": "HR:0", "scale": 0.1 },
      { "ref": "GGIO1$CO$SPC1$Oper", "type": "boolean", "source": "CO:1", "writable": true }
    ]
  },
  "privateFrame": { "host": "127.0.0.1", "port": 11103, "crc": true, "byteOrder": "little" },
  "log": { "dir": "logs/sim", "level": "info" }
}
```

> 内置最小 MMS 服务端仅实现 Initiate / Read / Write / GetNameList / Conclude，不支持报告、SCL 导入、文件服务与 GOOSE/SV。

## 3. channels.json

### 3.1 文件结构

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
      "extra": {},
      "reportRcbs": []
    }
  ]
}
```

根节点必须是对象，`channels` 为数组；`id` 为空的条目会被跳过。

### 3.2 通用字段

| 字段 | 类型 | 默认值 | 取值范围/约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 非空，建议全局唯一 | 通道标识；点表 `channel_id`、API 路径均引用该值 |
| `name` | string | 空 | 任意 | 显示名称 |
| `protocol` | string | 空 | 见 3.3 | 协议类型；主站加载时转小写 |
| `host` | string | 主站 `127.0.0.1`；前置机空串 | 合法 IPv4/主机名 | 对端地址 |
| `port` | int | `0` | 1–65535 | 对端端口；为 0 时实际连接会失败 |
| `timeoutMs` | int | `3000` | >0 毫秒 | 连接、读写、轮询超时 |
| `periodMs` | int | `1000` | >0 毫秒 | 轮询周期 |
| `retryMs` | int | `5000` | >0 毫秒 | 断线重试间隔；驱动按 100 ms 分片等待 |
| `enabled` | bool | `true` | `true/false` | 启动时是否自动启动 |
| `extra` | object | `{}` | 见 3.4 | 协议私有参数；原样保存 |
| `reportRcbs` | array\<string\> | `[]` | 字符串数组 | 报告控制块名；当前驱动未使用，预留 |

### 3.3 protocol 取值与进程支持

| 取值 | 含义 | 前置机 `psst-fep` | 主站 `psst-master` | 单进程 `psst` |
|---|---|---|---|---|
| `modbus` | Modbus TCP 主站采集 | 支持 | 支持（工厂保留） | 支持 |
| `mms` | MMS Mock 行协议主站采集 | 支持 | 不支持（工厂无该分支） | 不支持 |
| `privateframe` | 私有帧主站采集 | 支持 | 不支持（工厂无该分支） | 不支持 |
| `iec104` | IEC 104 客户端 | 不支持 | 支持 | 支持 |
| `iec61850` | IEC 61850 MMS 采集/服务 | 支持（最简 MMS 客户端） | 不支持（主站仅 104） | 支持（模拟驱动） |

> 主站配置 `config/master/channels.json` 实际只使用 `iec104`；前置机配置 `config/fep/channels.json` 使用 `modbus`、`mms`、`iec61850`、`privateframe`。

### 3.4 extra 字段

| 键 | 类型 | 默认值 | 适用范围 | 说明 |
|---|---|---|---|---|
| `crc` | bool | `true` | `privateframe` | 是否校验/追加 CRC16；与 `privateFrame.crc` 含义一致 |
| `byteOrder` | string | `little` | `privateframe` | `little`/`big`；决定长度、地址、数据、CRC 的字节序 |
| `commonAddress` | int | `1` | `iec104`（主站通道） | 配置中保留；当前 `Iec104Master` 固定使用 CA=1，该键未生效 |
| `k` | int | `12` | `iec104`（主站通道） | 配置中保留；当前 `Iec104Master` 未读取，未生效 |
| `w` | int | `8` | `iec104`（主站通道） | 配置中保留；当前 `Iec104Master` 未读取，未生效 |
| `mock` | bool | 无 | `iec61850`（单进程演示） | 使用内置 DL/T 860 模拟驱动 |
| `defaultDomain` | string | `TEMPLATE` | `iec61850`（前置机通道） | 点表 ref 未写域名时使用的默认逻辑设备 |

`reportRcbs` 是数组，不是 `extra` 的成员。仓库示例：`["RPT_GGIO1", "RPT_MMXN1", "RPT_LPHD1"]`。

点级 `extra.ykType` 不属于通道配置：值为 `"double"` 时，主站遥控该点使用双点命令类型 46，否则使用 45。当前 `points.csv` 与导入接口都没有 `extra` 字段，因此该开关在实际部署中恒为单点命令 45。

### 3.5 通道 API（具备 HTTP 服务的进程）

| 方法与路径 | 所需角色 | 作用 |
|---|---|---|
| `GET /api/channels` | viewer | 返回通道配置，并附加 `online`、`running` |
| `GET /api/channels/<id>/stat` | viewer | 返回运行统计 |
| `POST /api/channels/<id>/start` | operator | 启动通道（已在运行则直接成功） |
| `POST /api/channels/<id>/stop` | operator | 停止通道 |
| `PUT /api/channels/<id>` | admin | 修改并重启通道，随后写回 `channels.json` |

`PUT` 只接受以下字段：`name`、`host`、`port`、`timeoutMs`、`periodMs`、`enabled`。`protocol`、`extra`、`reportRcbs` 不会被该接口修改。通道运行中修改会先停止再启动。

统计字段：`id`、`protocol`、`online`、`rx`、`tx`、`errors`、`lastError`（具体以 `channelStatistics()` 输出为准）。

## 4. points.csv

### 4.1 解析规则

- UTF-8，首行表头可省略；首行以 `point_no` 开头（不区分大小写）时跳过。
- 支持双引号包裹字段与 `""` 转义；字段两侧空白会被去除。
- 至少 6 列，少于 6 列整表加载失败；点号必须为正整数，否则加载失败。
- `type` 转大写，`protocol` 转小写；重复点号后者覆盖前者。
- 表头固定为 15 列：

```csv
point_no,name,type,channel_id,protocol,ref,unit,scale,offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base
```

### 4.2 列说明

| 列 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `point_no` | int | 无 | >0，唯一 | 点号，主键；主站点号需与共享点表一致 |
| `name` | string | 空 | 任意 | 点名称 |
| `type` | string | 空 | `YC/YX/YK/YT/YM/YV` | 点类型，自动转大写 |
| `channel_id` | string | 空 | 应存在于 `channels.json` | 所属通道 |
| `protocol` | string | 空 | `modbus/mms/privateframe/iec104/iec61850` | 协议，自动转小写 |
| `ref` | string | 空 | 见 4.3 | 协议引用 |
| `unit` | string | 空 | 任意 | 工程单位 |
| `scale` | double | `1.0` | 非 0 有效；0 会被实时层回退为 1 | 缩放系数 |
| `offset` | double | `0.0` | 任意 | 偏移量 |
| `limit_hh` | double | 空 | 空串视为未配置 | 上上限 |
| `limit_h` | double | 空 | 空串视为未配置 | 上限 |
| `limit_l` | double | 空 | 空串视为未配置 | 下限 |
| `limit_ll` | double | 空 | 空串视为未配置 | 下下限 |
| `group_name` | string | 空 | 任意 | 分组名 |
| `raw_base` | int | `0` | `0/1/2/3`（约定） | 压板控制字基数，当前仅解析/入库，不参与换算 |

四个限值全部为空时 `hasLimits=false`，否则 `hasLimits=true`；未填写的单项按 `0` 存储。限值为 `0` 的项在告警判断中视为未启用。

### 4.3 ref 格式

| 协议 | 格式 | 示例 | 说明 |
|---|---|---|---|
| Modbus | `区域:地址[:数据类型[:字节序]]` | `HR:0:U16`、`CO:0`、`IR:2:S32:CDAB` | 区域见下表；数据类型默认 `U16`，字节序默认 `ABCD` |
| Modbus（Modicon 编号） | 5 位编号 | `40001`、`30001`、`10001`、`00001` | 分别映射保持寄存器/输入寄存器/离散输入/线圈，地址从 0 开始 |
| MMS Mock | `HR:索引` 或 `CO:索引` | `HR:0`、`CO:0` | 必须恰好两段；索引 ≥0 |
| IEC 61850 | `[逻辑设备/]对象引用` | `TEMPLATE/MMXN1$MX$Amp$f`、`GGIO1$ST$Ind1$stVal` | 含 `/` 时前半段为域名，否则使用通道 `extra.defaultDomain`；对象引用需与模拟器 `iec61850.points[]` 一致 |
| 私有帧 | `HR:索引` 或 `CO:索引` | `HR:4`、`CO:1` | 必须恰好两段；索引 ≥0 |
| IEC 104（主站点表） | `IOA=地址[;后缀]` 或纯数字 | `IOA=1001`、`IOA=100`、`1001` | 解析时取 `IOA=` 后的数字，遇到 `;` 截断 |

Modbus 区域：

| 区域 | 含义 | 读功能码 | 写功能码 |
|---|---|---|---|
| `HR` | 保持寄存器 | 0x03 | 0x06 |
| `IR` | 输入寄存器 | 0x04 | 不支持 |
| `DI` | 离散输入 | 0x02 | 不支持 |
| `CO` | 线圈 | 0x01 | 0x05 |
| `U16/S16` | 1 个寄存器 | — | — |
| `U32/S32/F32` | 2 个寄存器 | — | — |
| `ABCD/CDAB/DCBA` | 字节序 | — | — |

FEP 示例：

```csv
1001,母线电压A相,YC,ch01,modbus,HR:0:U16,V,0.1,0,240,235,205,200,遥测,0
2005,开关位置(MMS),YX,ch02,mms,CO:0,,1,0,,,,,遥信,0
3001,母线电压A相(私有帧),YC,ch03,privateframe,HR:0,V,0.1,0,240,235,205,200,遥测,0
```

主站示例：

```csv
1001,母线电压A相,YC,fep01,iec104,IOA=1001,V,1,0,240,235,205,200,遥测,0
1101,开关遥控,YK,fep01,iec104,IOA=1101,,1,0,,,,,遥控,0
```

### 4.4 换算公式

实时层（`RealtimeStore::applyEvent`）对 `YC`、`YT`、`YM` 执行：

```text
value = raw × scale + offset
```

`YX`、`YK`、`YV` 不换算，`value = raw`。`scale` 为 0 时回退为 1；事件中 `scale` 为 0 或 1 时优先使用点表定义。

> 前置机已在 `FepStore::applyEvent` 中完成一次换算并把工程值上送 104；主站点表因此应保持 `scale=1、offset=0`，否则会发生二次缩放。

`raw_base` 在 `PointDef` 中注释为“压板控制字基数（0/1/2/3）”，用于描述压板控制字的起始编码；当前代码只做解析、保存与入库，不参与数值换算。

## 5. mapping.csv（前置机）

### 5.1 解析规则

- UTF-8 文本；空行和以 `#` 开头的行跳过。
- 首个非空行以 `point_no` 开头（不区分大小写）时视为表头并跳过。
- 简单按逗号切分，不支持引号转义；少于 3 列的 row 跳过。
- 点号或 IOA ≤0 的 row 跳过；全部无效时加载失败。
- 每次导入会整体替换内存中的映射表。

### 5.2 列说明

| 列 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `point_no` | int | 无 | >0；应存在于 `points.csv`（映射表本身不校验） | 前置机点号 |
| `ioa` | int | 无 | >0；应全局唯一（重复时后写入者覆盖） | 信息体地址 |
| `iec_type` | int | 无 | 见 5.3 | IEC 104 类型标识 |
| `deadband` | double | `0` | ≥0 | 死区；`0` 表示值有变化即上送，`>0` 时差值小于死区不触发突发上送 |
| `min_value` | double | `0` | 任意 | 遥控/遥调下限；仅当 `max_value > min_value` 时校验 |
| `max_value` | double | `0` | 任意 | 遥控/遥调上限；仅当 `max_value > min_value` 时校验 |
| `cmd_timeout_ms` | int | `30000` | ≤0 时回退 30000 | 命令等待激活确认的超时 |
| `enabled` | int/bool | `1` | 仅字符串 `0` 表示禁用 | 是否参与总召、突发上送与命令 |

示例：

```csv
point_no,ioa,iec_type,deadband,min_value,max_value,cmd_timeout_ms,enabled
1001,1001,13,0.2,,,30000,1
1101,1101,45,0,0,1,30000,1
1102,1102,50,0,0,5000,30000,1
```

### 5.3 IEC 104 类型码对应

| `iec_type` | 类型标识名 | 点类型 | 方向 | 用途 |
|---|---|---|---|---|
| 1 | `M_SP_NA_1` | YX | 前置机 → 主站 | 单点遥信 |
| 3 | `M_DP_NA_1` | YX | 前置机 → 主站 | 双点遥信 |
| 13 | `M_ME_NC_1` | YC | 前置机 → 主站 | 短浮点遥测 |
| 30 | `M_SP_TB_1` | YX | 前置机 → 主站 | 带 CP56Time2a 的单点遥信 |
| 31 | `M_DP_TB_1` | YX | 前置机 → 主站 | 带 CP56Time2a 的双点遥信 |
| 45 | `C_SC_NA_1` | YK | 主站 → 前置机 | 单点遥控 |
| 46 | `C_DC_NA_1` | YK | 主站 → 前置机 | 双点遥控（点级 `extra.ykType=double`） |
| 50 | `C_SE_NC_1` | YT | 主站 → 前置机 | 短浮点遥调 |
| 100 | `C_IC_NA_1` | — | 双向 | 总召唤/总召唤确认 |
| 103 | `C_CS_NA_1` | — | 双向 | 时钟同步/对时确认 |

仓库 `mapping.csv` 实际使用 13（遥测）、30（遥信）、31（压板）、45（遥控）、50（遥调）。

## 6. 拓扑组态（主站）

### 6.1 层级关系

```text
站(station)
 └─ 电压等级(voltageLevel, band 决定横向条带)
     └─ 间隔(bay, type/order)
         └─ 一次设备(equipment, 通过 bayId 归属)
             └─ 电气节点(node, fromNode/toNode 连接)
                 └─ 二次装置(device, 通过 stationId/bayId 归属)
                     └─ 点绑定(binding: pointNo + ioa + iecType)
```

- 一次设备通过 `fromNode`/`toNode` 建立电气连接；断路器、隔离开关切断连接，接地开关不导通，`decorative=true` 不参与连通。
- 母线按电压等级水平布置；装置通过 `layout.x/y` 或自动算法定位；`bindings.csv` 存在时忽略 `devices.json` 内嵌的 `bindings`。
- 任一文件解析失败时 `POST /api/topology/reload` 返回错误并保留上一版本；热加载失败同样保留上一版本。

### 6.2 stations.json

根节点必须是数组。

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、全局唯一 | 站 ID |
| `name` | string | 无 | 必填 | 站名称 |
| `order` | int | 数组下标 | 任意 | 站排序 |
| `canvas.width` | int | `1600` | 最小 800 | 画布宽 |
| `canvas.height` | int | `900` | 最小 560 | 画布高 |
| `voltageLevels` | array | `[]` | — | 电压等级列表 |

电压等级：

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、全局唯一 | 电压等级 ID |
| `name` | string | 同 `id` | 任意 | 显示名 |
| `band` | int | 数组下标 | 越小越靠上 | 条带序号，`band` 相同按 ID 排序 |
| `bays` | array | `[]` | — | 间隔列表 |

间隔：

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、全局唯一 | 间隔 ID |
| `name` | string | 同 `id` | 任意 | 显示名 |
| `type` | string | `line` | 常用 `line/coupler/pt/transformer/section/feeder` | 间隔类型；不做枚举校验 |
| `order` | int | 数组下标 | 任意 | 间隔排序 |
| `templateId` | string | 空 | 任意 | 模板标识，仅用于展示/扩展 |

间隔也允许直接写成字符串，此时 `name=id`、`type=line`。

示例：

```json
{
  "id": "st220",
  "name": "城东变",
  "order": 0,
  "canvas": { "width": 1600, "height": 900 },
  "voltageLevels": [
    {
      "id": "st220-v220",
      "name": "220kV",
      "band": 0,
      "bays": [
        { "id": "st220-b201", "name": "220kV 东一线", "type": "line", "order": 0, "templateId": "line" }
      ]
    }
  ]
}
```

### 6.3 equipment.json

根节点可以是数组，也可以是对象 `{ "nodes": [...], "equipment": [...] }`。

电气节点：

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、唯一 | 节点 ID |
| `stationId` | string | 无 | 必填、必须已存在 | 所属站 |
| `source` | bool | `false` | — | 电源点；带电传播的起点 |

一次设备：

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、唯一 | 设备 ID |
| `name` | string | 无 | 必填 | 设备名称 |
| `type` | string | 无 | `busbar/breaker/disconnector/earthSwitch/transformer/line/load` | 设备类型；`transformer2w/3w` 会归一为 `transformer` |
| `stationId` | string | 由 `bayId` 推导 | 必须存在 | 所属站 |
| `bayId` | string | 空 | 必须存在 | 所属间隔 |
| `voltageLevelId` | string | 由间隔或站首个电压等级推导 | 任意 | 所属电压等级 |
| `fromNode` | string | 空 | 必须已定义 | 起点节点 |
| `toNode` | string | 空 | 必须已定义 | 终点节点 |
| `symbol` | string | 按类型默认 | 必须在图元库 | `transformer` 默认 `transformer2w`；非法值回落 `custom` |
| `statusPointNo` | int | `0` | 必须存在于主站点表 | 开关状态点；不存在时清 0 并记录告警 |
| `decorative` | bool | `false` | — | 装饰设备，不参与连通 |
| `layout.x` | int | `-99999` | 自动布局时忽略 | 画布 X |
| `layout.y` | int | `-99999` | 自动布局时忽略 | 画布 Y |
| `layout.w` | int | `0` | 0 表示默认尺寸 | 宽 |
| `layout.h` | int | `0` | 0 表示默认尺寸 | 高 |
| `layout.rot` | int | `0` | 角度 | 旋转 |

图元库：`busbar`、`breaker`、`disconnector`、`earthSwitch`、`transformer2w`、`transformer3w`、`line`、`load`、`protection`、`measure`、`plate`、`recorder`、`meter`、`automation`、`custom`。

示例：

```json
{
  "nodes": [
    { "id": "st220-n201a", "stationId": "st220" },
    { "id": "st220-src1", "stationId": "st220", "source": true }
  ],
  "equipment": [
    { "id": "st220-eq-q201", "name": "201 断路器", "type": "breaker",
      "bayId": "st220-b201", "fromNode": "st220-n201a", "toNode": "st220-n201b",
      "statusPointNo": 1005, "symbol": "breaker" }
  ]
}
```

### 6.4 devices.json

根节点必须是数组。

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `id` | string | 无 | 必填、唯一；API 写入时需匹配 `^[A-Za-z0-9_.-]{1,64}$` | 装置 ID |
| `name` | string | 无 | 必填 | 装置名称 |
| `type` | string | `custom` | `protection/measure/plate/recorder/meter/automation/custom` | 装置类型 |
| `stationId` | string | 由 `bayId` 推导 | 必须存在 | 所属站 |
| `bayId` | string | 空 | 存在时必须属于 `stationId` | 所属间隔 |
| `model` | string | 空 | 任意 | 型号 |
| `vendor` | string | 空 | 任意 | 厂商 |
| `symbol` | string | 同 `type`，未知为 `custom` | 图元库 | 图元 |
| `layout.x` | int | `-99999` | 自动布局时忽略 | 画布 X |
| `layout.y` | int | `-99999` | 自动布局时忽略 | 画布 Y |
| `bindings` | array | `[]` | 仅无 `bindings.csv` 时生效 | 内嵌绑定 |

装置必须满足：有 `bayId` 时 `stationId` 可省略；无 `bayId` 时 `stationId` 必填。

示例：

```json
{
  "id": "dev-st220-201-prt",
  "name": "201 线路保护",
  "type": "protection",
  "stationId": "st220",
  "bayId": "st220-b201",
  "model": "线路保护装置",
  "vendor": "示例厂商",
  "symbol": "protection"
}
```

### 6.5 bindings.csv

| 列 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `device_id` | string | 无 | 必须存在于 `devices.json` | 装置 ID；也接受表头 `deviceId` |
| `point_no` | int | 无 | >0，必须存在于主站点表 | 点号 |
| `point_kind` | string | 由点类型推导 | `yc/yx/yk/yt/plate` | 绑定类型；`plate` 要求点类型为 `YX` |
| `ioa` | int | 同 `point_no` | >0 | 信息体地址 |
| `iec_type` | int | 按类型推导 | 1/3/13/30/31/45/46/50 | 类型标识 |
| `label` | string | 空 | 可含逗号（需双引号） | 展示标签 |

类型推导与校验：

| `point_kind` | 要求点类型 | 默认 `iec_type` |
|---|---|---|
| `yc` | `YC` | 13 |
| `yx` | `YX` | 30 |
| `plate` | `YX` | 31 |
| `yk` | `YK` | 45 |
| `yt` | `YT` | 50 |

约束：`(ioa, iec_type)` 在所有装置间必须唯一；点类型不匹配、点不存在、装置不存在、IOA 重复均计入 `invalidBindingCount` 并跳过该行，不阻断整表加载。

示例：

```csv
device_id,point_no,point_kind,ioa,iec_type,label
dev-st220-201-prt,1001,yc,1001,13,母线电压A相
dev-st220-201-prt,1005,yx,1005,30,断路器位置
dev-st220-201-prt,1006,plate,1006,31,保护投退压板
```

## 7. users.json

### 7.1 结构

```json
{
  "users": [
    {
      "username": "admin",
      "passwordHash": "pbkdf2-sha256$100000$AAECAwQFBgcICQoLDA0ODw==$AAECAwQFBgcICQoLDA0ODxAREhMUFRYXGBkaGxwdHh8=",
      "role": "admin",
      "displayName": "系统管理员"
    }
  ]
}
```

上例中的 `passwordHash` 只是格式占位值，不能用于实际登录；请用 7.3 的脚本生成。

| 字段 | 类型 | 默认值 | 约束 | 说明 |
|---|---|---|---|---|
| `username` | string | 无 | 必填、非空 | 登录名 |
| `passwordHash` | string | 空 | 见 7.2 | 口令哈希；为空时允许回退明文 `password` |
| `role` | string | `viewer` | `admin/operator/viewer` | 角色；未知值按权限比较结果处理 |
| `displayName` | string | 空 | 任意 | 显示名 |
| `password` | string | 空 | 仅兼容旧配置 | 明文口令，不推荐 |

没有任何可用账号时加载失败。

### 7.2 passwordHash 格式

```text
pbkdf2-sha256$<迭代次数>$<盐 Base64>$<派生密钥 Base64>
```

| 段 | 说明 |
|---|---|
| 算法标识 | 固定 `pbkdf2-sha256` |
| 迭代次数 | 正整数；仓库默认 100000 |
| 盐 | 16 字节随机数的 Base64 |
| 哈希 | PBKDF2-HMAC-SHA256 派生 32 字节结果的 Base64 |

校验时按存储中的迭代次数重新派生并做定长比较。

### 7.3 生成脚本

`scripts/hash-password.ps1`：

```powershell
# 交互输入（推荐，不回显）
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\hash-password.ps1

# 直接指定口令与迭代次数
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\hash-password.ps1 -Password "NewPassw0rd" -Iterations 100000
```

脚本输出一行哈希，并提示写入 `config/master/users.json`（及 `config/users.json`）。参数：

| 参数 | 默认值 | 说明 |
|---|---|---|
| `-Password` | 空 | 为空时安全提示输入 |
| `-Iterations` | `100000` | PBKDF2 迭代次数 |

### 7.4 明文兼容

当 `passwordHash` 为空且存在 `password` 时，`AuthService` 会用随机盐在内存中生成哈希，并向标准错误输出告警：

```text
账号 <username> 使用明文口令，请改用 passwordHash（可用 scripts/hash-password.ps1 生成）
```

明文不会写回文件，因此每次启动都会告警；登录仍可用。该方式仅用于旧配置迁移，不建议在生产环境使用。仓库当前的 `config/users.json` 与 `config/master/users.json` 均为 PBKDF2 哈希。

## 8. 修改与生效方式

| 变更对象 | 生效方式 | 说明 |
|---|---|---|
| `app.json` 的 HTTP/WS/Web/DB/日志 | 重启对应进程 | `AppConfig` 只读 |
| `app.json` 的 `iec104` | 重启前置机 | `commonAddress/k/w/host/port` 启动时应用；`t1/t2/t3` 当前未生效 |
| `app.json` 的 `modbus/mms/iec61850/privateFrame` | 重启装置模拟器 | 端口、CRC、字节序、61850 数据模型均启动时应用；`modbus.intervalMs` 未生效 |
| `channels.json` | 启动读取；或使用通道 API | 具备 HTTP 的进程支持 `start/stop/PUT`；`PUT` 会写回文件；手工改文件需重启 |
| `points.csv` | 启动读取；或 `POST /api/points/import` | 导入接口会同步数据库并重启运行中的通道；手工改文件需重启 |
| `mapping.csv` | 重启前置机 | 无热加载 |
| 拓扑四个文件 | 自动热加载或 `POST /api/topology/reload` | 1 s 轮询文件 mtime；解析失败保留上一版本；装置/绑定 API 写入后也会刷新 |
| `users.json` | 重启对应进程 | 账号只在启动时载入 |
| `reportRcbs` | 重启通道/进程 | 当前驱动未消费，预留 |

拓扑重载接口需要 admin 角色；通道启停需要 operator，修改通道需要 admin；点表导入需要 operator 及以上。

## 9. 常见配置校验

| 现象 | 常见原因 | 处理 |
|---|---|---|
| 进程启动即退出，提示“配置文件格式错误” | 根节点不是 JSON 对象 | 补全最外层 `{}` |
| 点表加载失败“列数不足” | 少于 6 列或逗号缺失 | 按 15 列补齐，空值保留逗号 |
| 点表加载失败“点号非法” | 点号为空/0/负数 | 使用正整数点号 |
| 通道启动失败“不支持的协议” | 主站配置了 `mms/privateframe`，或前置机配置了 `iec104` | 按 3.3 的进程支持矩阵调整 |
| 104 主站收不到点 | `points.csv` 的 `IOA` 与前置机 `mapping.csv` 不一致 | 保证同一 IOA、同一类型标识 |
| 拓扑设备状态不刷新 | `statusPointNo` 不在主站点表 | 修正点号，重启或重载拓扑 |
| 拓扑热加载无效 | 修改的不是四个受监视文件，或解析失败 | 查看日志中的“拓扑组态热加载失败”，修正 JSON/CSV |
| 登录失败但账号存在 | `passwordHash` 段数/Base64 非法 | 用 `hash-password.ps1` 重新生成 |
