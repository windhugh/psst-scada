# PSST SCADA HTTP / WebSocket API 参考

> 适用版本：PSST 2.0（主站 `psst-master` 2.0.0-m7、前置机 `psst-fep` 2.0.0-m6.1、模拟器 `psst-sim` 2.0.0-m6.1）
>
> 本文档依据以下源码核对生成，路由与字段以源码为准：
> `src/api/ApiRouter.cpp`、`src/api/ApiRouter.h`、`src/core/AuthService.cpp`、`src/core/HistoryStore.cpp`、
> `src/api/WsHub.cpp`、`src/master/main_master.cpp`、`src/fep/main_fep.cpp`、`src/simulator/main_simulator.cpp`、
> `src/master/topology/TopologyService.cpp`。
>
> 说明：当前源码中 `psst-fep` 的 `main_fep.cpp` 只启动 IEC 60870-5-104 服务端（默认 2404），未注册 HTTP/WebSocket 路由；
> `config/fep/app.json` 中的 18082/18083 为配置预留端口。本文第 2 章的 REST 路由实际注册在 `psst-master`
> 与单进程基线 `psst`（两者均使用 `ApiRouter`）中。`psst` 额外注册内置仿真接口 `GET/POST /api/sim/*`，
> `psst-master` 因未注入 `SimulationService` 而不注册这些仿真路由。独立模拟器 `psst-sim` 在 18084 提供另一套无鉴权控制接口。

---

## 1. 概述

### 1.1 服务与 Base URL

| 进程 | 服务 | 地址 | 说明 |
|---|---|---|---|
| `psst-master` | HTTP / Web | `http://127.0.0.1:18080` | 主站 REST API 与静态页面 |
| `psst-master` | WebSocket | `ws://127.0.0.1:18081` | 实时点值、告警、SOE、报文、拓扑事件 |
| `psst`（单进程基线） | HTTP / Web | `http://127.0.0.1:18080` | 与主站同一套 `ApiRouter`，额外注册 `/api/sim/*` |
| `psst`（单进程基线） | WebSocket | `ws://127.0.0.1:18081` | 与主站相同 |
| `psst-fep` | HTTP | `http://127.0.0.1:18082` | `app.json` 配置预留；当前 `main_fep.cpp` 未启动 HTTP 服务 |
| `psst-fep` | WebSocket | `ws://127.0.0.1:18083` | `app.json` 配置预留；当前 `main_fep.cpp` 未启动 WebSocket |
| `psst-fep` | IEC 104 | `0.0.0.0:2404` | 前置机唯一对外业务接口 |
| `psst-sim` | HTTP 控制 | `http://127.0.0.1:18084` | 独立装置模拟器控制接口，无鉴权 |
| `psst-sim` | Modbus / MMS / 私有帧 | `15020` / `11102` / `11103` | 装置侧服务，不属于本文 HTTP API |

请求路径大小写敏感，路径参数直接取自 URL。所有 JSON 请求应使用 `Content-Type: application/json`；
点表导入接口使用 `Content-Type: text/csv`，请求体为原始 CSV 文本。

### 1.2 鉴权

1. 调用 `POST /api/auth/login`，请求体包含 `username`、`password`。
2. 登录成功后返回 `data.token`。后续请求携带请求头：

```http
Authorization: Bearer <token>
```

3. Token 为服务端生成的 UUID 字符串（无花括号），保存在内存会话表中；服务重启后全部失效。
   源码未设置 Token 过期时间，注销或进程退出前一直有效。
4. 角色等级为 `viewer < operator < admin`。权限判断为“当前角色等级 ≥ 接口要求角色等级”。
5. `POST /api/auth/logout` 源码未做登录校验：无 Token 或无效 Token 也返回成功；有效 Token 会被删除。
6. WebSocket 连接**不做 Token 校验**，任何能访问端口的客户端均可收到全量推送。
7. 登录成功、退出、通道启停、遥控预置/执行、遥调、告警确认、点表导入、仿真操作、报表生成、拓扑变更
   均会写入审计表（部分接口在审计中记录操作细节）。

### 1.3 统一响应

除 CSV 下载接口外，`ApiRouter` 统一返回 JSON：

```json
{
  "code": 0,
  "message": "ok",
  "data": {}
}
```

| 字段 | 类型 | 说明 |
|---|---|---|
| `code` | integer | `0` 表示成功；`1` 表示业务/参数错误；`401` 表示未登录/会话失效；`403` 表示权限不足；登录参数为空时为 `400` |
| `message` | string | 成功固定为 `ok`；失败为中文错误描述 |
| `data` | any | 成功时为对象或数组；失败时固定为 `null` |

特例：

- `GET /api/points/export` 返回 `text/csv`，`Content-Disposition: attachment; filename="points.csv"`。
- `GET /api/history/export` 返回带 UTF-8 BOM 的 `text/csv`，文件名为 `history.csv`。
- 独立模拟器 18084 的错误响应为 `{"code":1,"message":"..."}`，**没有 `data` 字段**，且 HTTP 状态码仍为 200。

### 1.4 错误码与 HTTP 状态

| HTTP 状态 | `code` | 典型 `message` | 触发场景 |
|---|---|---|---|
| 200 | 0 | `ok` | 成功 |
| 400 | 1 | 通道不存在、点不存在、点不是遥控点、通道未在线、预置已超时、导入内容为空、故障类型不支持等 | 业务校验失败 |
| 400 | 400 | `用户名和密码不能为空` | 登录请求缺少用户名或密码 |
| 401 | 401 | `用户名或密码错误` | 用户名/密码校验失败 |
| 401 | 401 | `未登录或会话已失效` | 受保护接口缺少有效 Token |
| 403 | 403 | `权限不足，需要 operator 及以上角色` | 角色等级不足 |
| 404 | 1 | `站点不存在: <id>`、`装置不存在: <id>` | 拓扑资源不存在 |
| 500 | 1 | 点表导出失败等 | 服务端文件/IO 异常 |

注意：`GET /api/alarms` 的 `state` 参数直接拼入 SQL 条件，`GET /api/soe` 的 `from/to` 也直接拼入 SQL；
调用方应避免传入包含引号等特殊字符的值。

### 1.5 角色权限矩阵

| 分组 | 接口 | viewer | operator | admin |
|---|---|:---:|:---:|:---:|
| 鉴权 | `POST /api/auth/login` | 免登录 | 免登录 | 免登录 |
| 鉴权 | `POST /api/auth/logout` | 免校验 | 免校验 | 免校验 |
| 鉴权 | `GET /api/auth/me` | ✔ | ✔ | ✔ |
| 系统 | `GET /api/system/status` | ✔ | ✔ | ✔ |
| 通道 | `GET /api/channels` | ✔ | ✔ | ✔ |
| 通道 | `GET /api/channels/{id}/stat` | ✔ | ✔ | ✔ |
| 通道 | `POST /api/channels/{id}/start` | ✘ | ✔ | ✔ |
| 通道 | `POST /api/channels/{id}/stop` | ✘ | ✔ | ✔ |
| 通道 | `PUT /api/channels/{id}` | ✘ | ✘ | ✔ |
| 点表 | `GET /api/points` | ✔ | ✔ | ✔ |
| 点表 | `POST /api/points/import` | ✘ | ✔ | ✔ |
| 点表 | `GET /api/points/export` | ✔ | ✔ | ✔ |
| 点表 | `GET /api/realtime/snapshot` | ✔ | ✔ | ✔ |
| 控制 | `POST /api/control/yk/preset` | ✘ | ✔ | ✔ |
| 控制 | `POST /api/control/yk/execute` | ✘ | ✔ | ✔ |
| 控制 | `POST /api/control/yt` | ✘ | ✔ | ✔ |
| 事件 | `GET /api/alarms` | ✔ | ✔ | ✔ |
| 事件 | `POST /api/alarms/{id}/ack` | ✘ | ✔ | ✔ |
| 事件 | `GET /api/soe` | ✔ | ✔ | ✔ |
| 事件 | `GET /api/history` | ✔ | ✔ | ✔ |
| 事件 | `GET /api/history/export` | ✔ | ✔ | ✔ |
| 事件 | `GET /api/messages` | ✔ | ✔ | ✔ |
| 事件 | `GET /api/audit` | ✔ | ✔ | ✔ |
| 仿真 | `GET /api/sim/status` | ✔ | ✔ | ✔ |
| 仿真 | `POST /api/sim/modbus/start`、`stop` | ✘ | ✔ | ✔ |
| 仿真 | `POST /api/sim/point` | ✘ | ✔ | ✔ |
| 仿真 | `POST /api/sim/fault` | ✘ | ✔ | ✔ |
| 仿真 | `POST /api/sim/ied`、`/api/sim/ied/point` | ✘ | ✔ | ✔ |
| 报表 | `POST /api/reports/generate` | ✘ | ✔ | ✔ |
| 拓扑 | `GET /api/topology/*`（查询类） | ✔ | ✔ | ✔ |
| 拓扑 | `POST/PUT/DELETE /api/topology/devices...` | ✘ | ✘ | ✔ |
| 拓扑 | `PUT /api/topology/bindings` | ✘ | ✘ | ✔ |
| 拓扑 | `POST /api/topology/reload` | ✘ | ✘ | ✔ |
| 模拟器 | 18084 全部接口 | 无鉴权 | 无鉴权 | 无鉴权 |

> `/api/topology/*` 仅在 `ApiRouter` 构造时注入 `TopologyService` 后注册（`psst-master` 已注入；单进程基线未注入）。
> `/api/sim/*`（`ApiRouter` 版本）仅在注入 `SimulationService` 后注册（单进程基线已注入；`psst-master` 未注入）。

---

## 2. 接口分组

以下各接口的“响应 data”均指统一响应中的 `data` 字段；成功响应外层固定为 `{"code":0,"message":"ok","data":...}`。

### 2.1 鉴权

#### `POST /api/auth/login`

- 所需角色：无（免登录）
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `username` | string | 是 | 用户名，去除首尾空白后使用 |
| `password` | string | 是 | 明文口令，服务端以 PBKDF2-SHA256 校验 |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `token` | string | 会话 Token |
| `user.username` | string | 用户名 |
| `user.displayName` | string | 显示名，未配置时回退为用户名 |
| `user.role` | string | `viewer` / `operator` / `admin` |
| `user.loginTime` | string | 登录时间，ISO 8601 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "token": "3f2c9a1e7b4d4f0a9c1e5d6b7a8f9e01",
    "user": {
      "username": "admin",
      "displayName": "系统管理员",
      "role": "admin",
      "loginTime": "2026-12-13T09:30:00"
    }
  }
}
```

- 注意：用户名或密码为空返回 HTTP 400、`code:400`；账号不存在或口令错误返回 HTTP 401、`code:401`。
  登录成功会写入一条“登录”审计记录。

#### `POST /api/auth/logout`

- 所需角色：无（源码不做 Token 校验）
- 请求体：无
- 响应 data：`{}`
- 示例：

```json
{"code":0,"message":"ok","data":{}}
```

- 注意：传入有效 Token 时会删除该会话并写入“退出”审计；无 Token/无效 Token 同样返回成功。

#### `GET /api/auth/me`

- 所需角色：viewer
- 查询参数：无
- 响应 data：同登录响应中的 `user` 对象（`username`、`displayName`、`role`、`loginTime`）
- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "username": "operator",
    "displayName": "操作员",
    "role": "operator",
    "loginTime": "2026-12-13T09:31:12"
  }
}
```

- 注意：接口要求 Bearer Token；无效 Token 返回 HTTP 401。

### 2.2 系统

#### `GET /api/system/status`

- 所需角色：viewer
- 查询参数：无
- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `pointCount` | integer | 点表点数 |
| `channelCount` | integer | 已配置通道总数（含未启动） |
| `activeAlarms` | integer | 当前活动告警数 |
| `uptimeSec` | integer | `ApiRouter` 启动至今秒数 |
| `wsClients` | integer | 当前 WebSocket 客户端数 |
| `channelStats` | object | 键为**运行中**通道 ID，值为通道统计对象；未运行通道不出现 |
| `version` | string | 源码固定返回 `PSST 1.1.0` |
| `sim` | object | 仅注入 `SimulationService` 时存在，内容同仿真状态 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "pointCount": 48,
    "channelCount": 1,
    "activeAlarms": 2,
    "uptimeSec": 3600,
    "wsClients": 2,
    "channelStats": {
      "fep01": {
        "id": "fep01",
        "protocol": "iec104",
        "online": true,
        "rx": 1200,
        "tx": 80,
        "errors": 0,
        "lastError": "",
        "clockSync": {
          "state": "ok",
          "sentAt": "2026-12-13T09:30:00.000",
          "ackedAt": "2026-12-13T09:30:00.120",
          "peerTime": "2026-12-13T09:30:00"
        }
      }
    },
    "version": "PSST 1.1.0"
  }
}
```

- 注意：`version` 是源码硬编码值，与进程版本号 `2.0.0-m7` 不同；`sim` 字段在主站返回中不存在。

### 2.3 通道

#### `GET /api/channels`

- 所需角色：viewer
- 查询参数：无
- 响应 data：通道数组，每项字段如下：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 通道 ID |
| `name` | string | 通道名称 |
| `protocol` | string | `modbus` / `iec104` / `iec61850` / `mms` / `privateframe` 等 |
| `host` | string | 目标地址 |
| `port` | integer | 目标端口 |
| `timeoutMs` | integer | 请求超时（毫秒） |
| `periodMs` | integer | 采集周期（毫秒） |
| `retryMs` | integer | 重连间隔（毫秒） |
| `enabled` | boolean | 是否随进程启动 |
| `extra` | object | 协议扩展参数 |
| `reportRcbs` | array\<string\> | MMS 报告控制块（预留） |
| `online` | boolean | 当前是否在线 |
| `running` | boolean | 驱动是否已启动 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "id": "fep01",
      "name": "前置机 IEC104",
      "protocol": "iec104",
      "host": "127.0.0.1",
      "port": 2404,
      "timeoutMs": 3000,
      "periodMs": 1000,
      "retryMs": 5000,
      "enabled": true,
      "extra": {"commonAddress": 1, "k": 12, "w": 8},
      "reportRcbs": [],
      "online": true,
      "running": true
    }
  ]
}
```

- 注意：`online` 与 `running` 不同；驱动已启动但链路未建链时 `running:true`、`online:false`。

#### `GET /api/channels/{id}/stat`

- 所需角色：viewer
- 路径参数：`id`（string，通道 ID）
- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | string | 通道 ID |
| `protocol` | string | 协议名（通道未运行时可能缺省） |
| `online` | boolean | 在线状态 |
| `rx` | integer | 接收帧计数 |
| `tx` | integer | 发送帧计数 |
| `errors` | integer | 错误计数 |
| `lastError` | string | 最近错误文本 |
| `clockSync` | object | 仅 IEC 104 驱动返回，含 `state`（`never`/`pending`/`ok`/`failed`）、`sentAt`、`ackedAt`、`peerTime` |

- 示例（通道未运行时）：

```json
{"code":0,"message":"ok","data":{"id":"fep01","online":false}}
```

- 注意：通道不存在或未运行时不返回 404，而是返回仅含 `id`、`online:false` 的对象。

#### `POST /api/channels/{id}/start`

- 所需角色：operator
- 路径参数：`id`（string，通道 ID）
- 请求体：无
- 响应 data：`{"started":"<id>"}`
- 示例：

```json
{"code":0,"message":"ok","data":{"started":"fep01"}}
```

- 注意：通道已运行时直接返回成功；通道不存在或不支持协议返回 HTTP 400、`code:1`。成功写入“启动通道”审计。

#### `POST /api/channels/{id}/stop`

- 所需角色：operator
- 路径参数：`id`（string，通道 ID）
- 请求体：无
- 响应 data：`{"stopped":"<id>"}`
- 示例：

```json
{"code":0,"message":"ok","data":{"stopped":"fep01"}}
```

- 注意：通道原本未运行时也返回成功；成功写入“停止通道”审计。

#### `PUT /api/channels/{id}`

- 所需角色：admin
- 路径参数：`id`（string，通道 ID）
- 请求体（均为可选，仅传入的字段生效）：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `name` | string | 否 | 通道名称 |
| `host` | string | 否 | 目标地址 |
| `port` | integer | 否 | 目标端口 |
| `timeoutMs` | integer | 否 | 超时毫秒 |
| `periodMs` | integer | 否 | 采集周期毫秒 |
| `enabled` | boolean | 否 | 是否随进程启动 |

- 响应 data：修改后的通道统计对象（同 `GET /api/channels/{id}/stat`）
- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {"id":"fep01","protocol":"iec104","online":true,"rx":88,"tx":12,"errors":0,"lastError":""}
}
```

- 注意：`protocol`、`extra`、`reportRcbs` **不在** `updateChannel` 的补丁字段中，传入会被忽略；
  修改后若通道正在运行会先停止再启动，并写回 `channels.json`。通道不存在返回 HTTP 400。

### 2.4 点表与实时数据

#### `GET /api/points`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `type` | string | 否 | 点类型过滤，源码转大写后与 `YC/YX/YK/YT/YM/YV` 精确比较 |
| `keyword` | string | 否 | 名称/引用模糊匹配（不区分大小写），或与点号字符串精确匹配 |

- 响应 data：点定义数组：

| 字段 | 类型 | 说明 |
|---|---|---|
| `pointNo` | integer | 点号 |
| `name` | string | 点名称 |
| `type` | string | `YC` 遥测 / `YX` 遥信 / `YK` 遥控 / `YT` 遥调 / `YM` 遥脉 / `YV` 遥视 |
| `channelId` | string | 所属通道 |
| `protocol` | string | 规约 |
| `ref` | string | 规约引用 |
| `unit` | string | 工程单位 |
| `scale` | number | 缩放系数 |
| `offset` | number | 偏移量 |
| `groupName` | string | 分组名 |
| `rawBase` | integer | 压板控制字基数 |
| `limitHH` / `limitH` / `limitL` / `limitLL` | number | 仅当点配置了限值时出现 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "pointNo": 1001,
      "name": "母线电压A相",
      "type": "YC",
      "channelId": "fep01",
      "protocol": "iec104",
      "ref": "IOA=1001",
      "unit": "kV",
      "scale": 0.1,
      "offset": 0,
      "groupName": "遥测",
      "rawBase": 0,
      "limitHH": 240,
      "limitH": 235,
      "limitL": 205,
      "limitLL": 200
    }
  ]
}
```

- 注意：无过滤条件时返回全部点，按点号升序。

#### `POST /api/points/import`

- 所需角色：operator
- 请求体：原始 CSV 文本（`Content-Type: text/csv`），不是 JSON
- CSV 列顺序：

```text
point_no,name,type,channel_id,protocol,ref,unit,scale,offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base
```

| 列 | 必填 | 说明 |
|---|---|---|
| `point_no` | 是 | 正整数点号，重复点号后者覆盖前者 |
| `name` | 是 | 点名称 |
| `type` | 是 | `YC/YX/YK/YT/YM/YV` |
| `channel_id` | 是 | 所属通道 |
| `protocol` | 是 | 规约 |
| `ref` | 是 | 规约引用 |
| `unit` | 否 | 单位 |
| `scale` / `offset` | 否 | 缺省分别为 1 / 0 |
| `limit_hh/h/l/ll` | 否 | 任一非空即视为配置了限值 |
| `group_name` | 否 | 分组 |
| `raw_base` | 否 | 缺省 0 |

- 响应 data：`{"count": <导入后点数>}`
- 示例请求：

```http
POST /api/points/import HTTP/1.1
Content-Type: text/csv

point_no,name,type,channel_id,protocol,ref,unit,scale,offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base
1001,母线电压A相,YC,fep01,iec104,IOA=1001,kV,0.1,0,240,235,205,200,遥测,0
```

- 示例响应：

```json
{"code":0,"message":"ok","data":{"count":1}}
```

- 注意：导入会**整体替换**内存点表并写入 `configDir/points.csv`，同步历史库点定义，
  并重启所有运行中的通道。请求体为空、列数不足、点号非法或无有效数据时返回 HTTP 400。
  文件首行若为 `point_no,...` 表头会被跳过；支持 UTF-8 BOM。

#### `GET /api/points/export`

- 所需角色：viewer
- 查询参数：无
- 响应：`text/csv; charset=utf-8`，附件名 `points.csv`，列与导入格式一致，无 BOM
- 示例：

```csv
point_no,name,type,channel_id,protocol,ref,unit,scale,offset,limit_hh,limit_h,limit_l,limit_ll,group_name,raw_base
1001,母线电压A相,YC,fep01,iec104,IOA=1001,kV,0.1,0,240,235,205,200,遥测,0
```

- 注意：该接口不返回统一 JSON；导出失败时返回 HTTP 500 与统一错误 JSON。

#### `GET /api/realtime/snapshot`

- 所需角色：viewer
- 查询参数：无
- 响应 data：实时点值数组：

| 字段 | 类型 | 说明 |
|---|---|---|
| `pointNo` | integer | 点号 |
| `name` | string | 点名称 |
| `type` | string | 点类型 |
| `protocol` | string | 规约 |
| `channelId` | string | 通道 |
| `ref` | string | 引用 |
| `unit` | string | 单位 |
| `raw` | number | 原始值 |
| `value` | number | 工程量值 |
| `quality` | string | `valid` / `invalid` / `timeout` / `comm_fail` / `not_init` 等 |
| `timestamp` | string | 时标 |
| `soe` | boolean | 本次更新是否为遥信变位 |
| `level` | integer | 告警级别（0 表示无） |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "pointNo": 1001,
      "name": "母线电压A相",
      "type": "YC",
      "protocol": "iec104",
      "channelId": "fep01",
      "ref": "IOA=1001",
      "unit": "kV",
      "raw": 2205,
      "value": 220.5,
      "quality": "valid",
      "timestamp": "2026-12-13T09:35:10.120",
      "soe": false,
      "level": 0
    }
  ]
}
```

- 注意：只返回实时库中已有值的点；进程刚启动、尚未收到数据时可能为空数组，不包含点表中的全部点。

### 2.5 控制

#### `POST /api/control/yk/preset`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `pointNo` | integer | 是 | 遥控点号，必须存在且类型为 `YK` |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `presetId` | string | 预置 ID（UUID） |
| `pointNo` | integer | 点号 |
| `deadline` | string | 预置截止时间，ISO 8601 带毫秒，固定为当前时间 + 60 秒 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "presetId": "8d7c0b6e2f4a4a6e9b1c2d3e4f5a6b7c",
    "pointNo": 2001,
    "deadline": "2026-12-13T09:36:30.450"
  }
}
```

- 注意：点不存在、点不是 `YK`、所属通道未在线均返回 HTTP 400。预置值不在此接口设置，
  执行时由请求体传入。成功写入“遥控预置”审计。

#### `POST /api/control/yk/execute`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `pointNo` | integer | 是 | 遥控点号 |
| `value` | number | 是 | 目标值（通常 0/1） |
| `presetId` | string | 是 | 预置接口返回的 ID |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `message` | string | 固定 `执行成功` |
| `pointNo` | integer | 点号 |
| `value` | number | 下发值 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {"message": "执行成功", "pointNo": 2001, "value": 1}
}
```

- 注意：预置不存在、点号不匹配、超过 60 秒均返回 HTTP 400；预置为一次性，校验通过后即删除。
  下发失败时返回 HTTP 400 并写入失败原因审计。

#### `POST /api/control/yt`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `pointNo` | integer | 是 | 遥调点号，必须存在且类型为 `YT` |
| `value` | number | 是 | 遥调目标值 |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `message` | string | 固定 `遥调下发成功` |
| `pointNo` | integer | 点号 |
| `value` | number | 下发值 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {"message": "遥调下发成功", "pointNo": 3001, "value": 12.5}
}
```

- 注意：遥调不经过预置；点不存在或类型不是 `YT` 返回 HTTP 400。

### 2.6 事件：告警 / SOE / 历史 / 报文 / 审计

#### `GET /api/alarms`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `level` | integer | 否 | 告警级别；`0` 或省略表示全部 |
| `state` | string | 否 | `active` / `acked` / `recovered` |
| `from` | string | 否 | 发生时间下限（字符串比较） |
| `to` | string | 否 | 发生时间上限 |
| `page` | integer | 否 | 页码，默认 1，小于 1 按 1 处理 |
| `size` | integer | 否 | 每页条数，默认 20，范围 1–500 |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `total` | integer | 满足条件的总条数 |
| `page` | integer | 当前页 |
| `size` | integer | 每页条数 |
| `items` | array | 告警数组，按 `id` 降序 |

告警项字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | integer | 告警 ID |
| `pointNo` | integer | 点号（链路/解码类告警为 0） |
| `level` | integer | 1 紧急 / 2 重要 / 3 一般 |
| `type` | string | `limit` / `change` / `comm` / `device` / `control` / `decode` |
| `text` | string | 告警文本 |
| `value` | number | 触发值 |
| `occurTime` | string | 发生时间 |
| `ackTime` | string | 确认时间 |
| `ackUser` | string | 确认人 |
| `recoverTime` | string | 恢复时间 |
| `state` | string | `active` / `acked` / `recovered` |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "total": 1,
    "page": 1,
    "size": 20,
    "items": [
      {
        "id": 12,
        "pointNo": 1001,
        "level": 2,
        "type": "limit",
        "text": "母线电压A相 越上限(值 236.000 kV)",
        "value": 236.0,
        "occurTime": "2026-12-13T09:40:00.000",
        "ackTime": "",
        "ackUser": "",
        "recoverTime": "",
        "state": "active"
      }
    ]
  }
}
```

- 注意：`state`、`from`、`to` 直接拼接进 SQL；分页 `size` 超过 500 会被压到 500。

#### `POST /api/alarms/{id}/ack`

- 所需角色：operator
- 路径参数：`id`（string，告警 ID，内部转 `long long`）
- 请求体：无
- 响应 data：`{"id":"<id>"}`（注意返回的是字符串形式）
- 示例：

```json
{"code":0,"message":"ok","data":{"id":"12"}}
```

- 注意：只能确认当前处于活动内存表中的告警；告警不存在或已恢复返回 HTTP 400
  `告警不存在或已恢复`。确认后状态置为 `acked`，写入确认人与确认时间，并写入审计。

#### `GET /api/soe`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `from` | string | 否 | 发生时间下限 |
| `to` | string | 否 | 发生时间上限 |
| `limit` | integer | 否 | 最大条数，默认 200，范围 1–5000 |

- 响应 data：SOE 数组，按 `id` 降序：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | integer | SOE ID |
| `pointNo` | integer | 点号 |
| `oldValue` | number | 变化前值 |
| `newValue` | number | 变化后值 |
| `rawValue` | number | 原始值 |
| `quality` | string | 品质 |
| `occurTime` | string | 发生时间 |
| `receiveTime` | string | 接收时间 |
| `channelId` | string | 通道 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "id": 31,
      "pointNo": 1101,
      "oldValue": 0,
      "newValue": 1,
      "rawValue": 1,
      "quality": "valid",
      "occurTime": "2026-12-13T09:41:02.300",
      "receiveTime": "2026-12-13T09:41:02.315",
      "channelId": "fep01"
    }
  ]
}
```

- 注意：`from/to` 为空时不过滤。

#### `GET /api/history`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `points` | string | 否 | 逗号分隔点号，如 `1001,1002`；省略表示全部点 |
| `from` | string | 是（实际） | 起始时间；源码始终参与 `ts>=?` 绑定 |
| `to` | string | 是（实际） | 结束时间；源码始终参与 `ts<=?` 绑定 |
| `limit` | integer | 否 | 最大条数，默认 5000，范围 1–20000 |

- 响应 data：历史点数组，按 `timestamp` 升序：

| 字段 | 类型 | 说明 |
|---|---|---|
| `pointNo` | integer | 点号 |
| `value` | number | 值 |
| `quality` | string | 品质 |
| `timestamp` | string | 时标 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {"pointNo": 1001, "value": 220.5, "quality": "valid", "timestamp": "2026-12-13T09:00:00.000"},
    {"pointNo": 1001, "value": 220.8, "quality": "valid", "timestamp": "2026-12-13T09:00:05.000"}
  ]
}
```

- 注意：虽然参数未标“必填”，但 `from`/`to` 为空字符串时 SQL 条件 `ts<= ''` 会导致结果为空，
  调用方应始终传入时间范围。点号列表中的非法项会被忽略。

#### `GET /api/history/export`

- 所需角色：viewer
- 查询参数：与 `GET /api/history` 相同（`points`、`from`、`to`、`limit`）
- 响应：`text/csv; charset=utf-8`，带 UTF-8 BOM，附件名 `history.csv`
- CSV 列：

```csv
point_no,value,quality,timestamp
1001,220.500,valid,2026-12-13T09:00:00.000
```

- 注意：值固定保留 3 位小数；该接口不返回统一 JSON。

#### `GET /api/messages`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `channelId` | string | 否 | 通道过滤 |
| `protocol` | string | 否 | 协议过滤 |
| `limit` | integer | 否 | 最大条数，默认 300，范围 1–5000 |

- 响应 data：报文数组，按插入顺序倒序（`id DESC`）：

| 字段 | 类型 | 说明 |
|---|---|---|
| `channelId` | string | 通道 |
| `protocol` | string | 协议 |
| `dir` | string | 方向，`rx` / `tx` |
| `hex` | string | 十六进制报文，空格分隔、大写 |
| `summary` | string | 摘要 |
| `timestamp` | string | 时标 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "channelId": "fep01",
      "protocol": "iec104",
      "dir": "rx",
      "hex": "68 0E 00 00 00 00 64 01 03 00 01 00 00 00 00",
      "summary": "总召激活",
      "timestamp": "2026-12-13T09:42:00.010"
    }
  ]
}
```

- 注意：`channelId`、`protocol` 为空时不过滤；同样以字符串拼接 SQL，应避免特殊字符。

#### `GET /api/audit`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `limit` | integer | 否 | 最大条数，默认 50，范围 1–1000 |

- 响应 data：审计数组，按 `id` 降序：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | integer | 审计 ID |
| `user` | string | 操作人 |
| `action` | string | 动作，如“登录”“遥控执行” |
| `target` | string | 操作对象 |
| `detail` | string | 详情 |
| `timestamp` | string | 时间，ISO 8601 带毫秒 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "id": 108,
      "user": "admin",
      "action": "启动通道",
      "target": "fep01",
      "detail": "",
      "timestamp": "2026-12-13T09:43:10.220"
    }
  ]
}
```

- 注意：审计只增不改，无删除接口。

### 2.7 仿真

#### 2.7.1 单进程基线 `psst` 的受鉴权仿真接口

以下接口由 `ApiRouter` 注册，仅在注入 `SimulationService` 的进程中存在（单进程基线 `psst`）；
`psst-master` 不注册这些路由，访问会得到 404（或静态资源兜底）。

#### `GET /api/sim/status`

- 所需角色：viewer
- 查询参数：无
- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `modbusRunning` | boolean | 内置 Modbus 从站是否监听 |
| `modbusPort` | integer | 从站端口，未运行时为 0 |
| `fault` | string | `none` / `timeout` / `exception` |
| `holding` | array\<integer\> | 前 8 个保持寄存器值 |
| `coils` | array\<boolean\> | 前 8 个线圈值 |
| `ied` | object | IED Mock 统计；无 IED 驱动时为空对象 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "modbusRunning": true,
    "modbusPort": 15020,
    "fault": "none",
    "holding": [2200, 152, 3300, 365, 1, 0, 0, 0],
    "coils": [true, false, false, false, false, false, false, false],
    "ied": {"paused": false, "reportLost": false, "qualityAbnormal": false}
  }
}
```

#### `POST /api/sim/modbus/start`

- 所需角色：operator
- 请求体：无
- 响应 data：同 `GET /api/sim/status`
- 示例：

```json
{"code":0,"message":"ok","data":{"modbusRunning":true,"modbusPort":15020,"fault":"none","holding":[],"coils":[],"ied":{}}}
```

- 注意：端口取 `app.json` 的 `modbusSlavePort`；重复启动时 `SimulationService::start` 直接返回，不报错。

#### `POST /api/sim/modbus/stop`

- 所需角色：operator
- 请求体：无
- 响应 data：同 `GET /api/sim/status`
- 示例：

```json
{"code":0,"message":"ok","data":{"modbusRunning":false,"modbusPort":0,"fault":"none","holding":[],"coils":[],"ied":{}}}
```

#### `POST /api/sim/point`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `address` | integer | 是 | 保持寄存器地址，源码有效范围 0–255 |
| `value` | number | 是 | 写入值，四舍五入后存为 16 位无符号数 |

- 响应 data：同 `GET /api/sim/status`
- 示例请求：

```json
{"address": 0, "value": 2215}
```

- 注意：地址越界时源码静默忽略（不报错），仍返回当前状态。

#### `POST /api/sim/fault`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `fault` | string | 是 | 仅接受 `none` / `timeout` / `exception` |

- 响应 data：`{"fault":"<fault>"}`
- 示例：

```json
{"code":0,"message":"ok","data":{"fault":"timeout"}}
```

- 注意：其他值返回 HTTP 400 `不支持的故障类型: <fault>`。

#### `POST /api/sim/ied`

- 所需角色：operator
- 请求体：任意布尔键值，支持 `paused`、`linkDown`、`qualityAbnormal`、`reportLost`
- 响应 data：`status.ied` 对象（可能为空对象）
- 示例请求：

```json
{"paused": true, "reportLost": false, "qualityAbnormal": true, "linkDown": false}
```

- 示例响应：

```json
{"code":0,"message":"ok","data":{"paused":true,"reportLost":false,"qualityAbnormal":true}}
```

- 注意：仅对 `Ied61850MockDriver` 通道生效；无 IED 通道时无副作用。

#### `POST /api/sim/ied/point`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `pointNo` | integer | 是 | 已存在的点号 |
| `value` | number | 是 | 设置的实时值 |

- 响应 data：`{"pointNo":<int>,"value":<number>}`
- 示例：

```json
{"code":0,"message":"ok","data":{"pointNo":1001,"value":221.2}}
```

- 注意：点号不存在返回 HTTP 400 `点不存在: <pointNo>`。

#### 2.7.2 独立模拟器 `psst-sim`（18084，无鉴权）

独立模拟器使用 `main_simulator.cpp` 中的独立路由实现，**不经过 `AuthService`**，也不校验 Token。
成功响应为 `{"code":0,"message":"ok","data":...}`；失败响应为 `{"code":1,"message":"..."}`（无 `data`，HTTP 200）。

| 方法 | 路径 | 请求 | 响应 data |
|---|---|---|---|
| GET | `/` | 无 | `service`、`modbusPort`、`mmsPort`、`iec61850Port`、`privateFramePort` |
| GET | `/api/sim/status` | 无 | 仿真状态（见下） |
| POST | `/api/sim/modbus/start` | 无 | 同状态 |
| POST | `/api/sim/modbus/stop` | 无 | 同状态 |
| POST | `/api/sim/mms/start` | 无 | 同状态 |
| POST | `/api/sim/mms/stop` | 无 | 同状态 |
| POST | `/api/sim/iec61850/start` | 无 | 同状态（仅独立模拟器 `psst-sim`） |
| POST | `/api/sim/iec61850/stop` | 无 | 同状态（仅独立模拟器 `psst-sim`） |
| POST | `/api/sim/pf/start` | 无 | 同状态 |
| POST | `/api/sim/pf/stop` | 无 | 同状态 |
| POST | `/api/sim/point` | `{"address":0,"value":2215}` | 同状态；`address<0` 返回错误 |
| POST | `/api/sim/fault` | `{"fault":"timeout"}` | 同状态；空字符串按 `none` 处理 |

独立模拟器状态字段在 `SimulationService::status()` 基础上增加：

| 字段 | 类型 | 说明 |
|---|---|---|
| `modbusRunning` | boolean | Modbus 从站状态 |
| `modbusPort` | integer | Modbus 端口 |
| `fault` | string | 故障注入类型 |
| `holding` | array\<integer\> | 前 8 个保持寄存器 |
| `coils` | array\<boolean\> | 前 8 个线圈 |
| `ied` | object | 独立模拟器无 IED 驱动时为空对象 |
| `mmsRunning` | boolean | MMS Mock 服务状态 |
| `mmsPort` | integer | MMS 端口 |
| `iec61850Running` | boolean | IEC 61850 MMS 服务状态（仅独立模拟器） |
| `iec61850Port` | integer | IEC 61850 MMS 端口（仅独立模拟器） |
| `iec61850Domain` | string | 61850 逻辑设备域名（仅独立模拟器） |
| `iec61850Objects` | integer | 61850 数据对象数量（仅独立模拟器） |
| `privateFrameRunning` | boolean | 私有帧服务状态 |
| `privateFramePort` | integer | 私有帧端口 |
| `privateFrameCrc` | boolean | 私有帧 CRC 开关 |
| `privateFrameLittleEndian` | boolean | 私有帧是否小端 |

示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "modbusRunning": true,
    "modbusPort": 15020,
    "fault": "none",
    "holding": [2200, 152, 3300, 365, 1, 0, 0, 0],
    "coils": [true, false, false, false, false, false, false, false],
    "ied": {},
    "mmsRunning": true,
    "mmsPort": 11102,
    "iec61850Running": true,
    "iec61850Port": 102,
    "iec61850Domain": "TEMPLATE",
    "iec61850Objects": 8,
    "privateFrameRunning": true,
    "privateFramePort": 11103,
    "privateFrameCrc": true,
    "privateFrameLittleEndian": true
  }
}
```

注意：`psst-sim` 的 `/api/sim/fault` 不校验枚举值，任意字符串都会写入 `fault`；
只有 `none`、`timeout`、`exception` 具有实际行为。`psst-sim` 无 WebSocket 服务。

### 2.8 报表

#### `POST /api/reports/generate`

- 所需角色：operator
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `from` | string | 否 | SOE 统计起始时间 |
| `to` | string | 否 | SOE 统计结束时间 |
| `cases` | array\<string\> | 否 | 用例 ID 列表，识别 `TC01`–`TC10`，未知 ID 忽略 |

- 可用用例 ID 与标题：

| ID | 标题 |
|---|---|
| `TC01` | Modbus TCP 轮询采集与越限告警 |
| `TC02` | IEC104 单/双点遥信变位与 SOE |
| `TC03` | IEC104 遥控预置-返校-执行全流程 |
| `TC04` | DL/T860 Report 订阅，压板控制字上送 |
| `TC05` | 压板控制字 2/3 故障告警识别 |
| `TC06` | 压板回路电压上送与越限告警 |
| `TC07` | IED 断链与恢复通信告警 |
| `TC08` | 异常报文注入与容错 |
| `TC09` | 内置仿真 IED 闭环验证 |
| `TC10` | 遥脉、遥调、遥视基础流程 |

- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `generatedAt` | string | 生成时间，ISO 8601（秒级） |
| `system` | string | `电力SCADA演示及二次规约测试系统 PSST` |
| `from` / `to` | string | 请求中的时间范围 |
| `summary.activeAlarms` | integer | 当前活动告警数 |
| `summary.soeCount` | integer | 指定时间范围内 SOE 条数（最多统计 100000 条） |
| `summary.messageCount` | integer | 全量报文条数（源码忽略 from/to） |
| `summary.ycCount` / `summary.yxCount` | integer | 点表中 `YC` / `YX` 点数量 |
| `cases` | array | `id`、`title`、`result`；源码固定 `result:"PASS"` |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "generatedAt": "2026-12-13T09:50:00",
    "system": "电力SCADA演示及二次规约测试系统 PSST",
    "from": "2026-12-13T00:00:00",
    "to": "2026-12-13T09:00:00",
    "summary": {"activeAlarms": 2, "soeCount": 31, "messageCount": 860, "ycCount": 10, "yxCount": 12},
    "cases": [
      {"id": "TC01", "title": "Modbus TCP 轮询采集与越限告警", "result": "PASS"},
      {"id": "TC03", "title": "IEC104 遥控预置-返校-执行全流程", "result": "PASS"}
    ]
  }
}
```

- 注意：该接口是演示报表，不执行真实测试，`result` 固定为 `PASS`；成功写入“生成测试报告”审计。

### 2.9 拓扑

以下接口仅在 `ApiRouter` 注入 `TopologyService` 时注册（`psst-master`）。

#### `GET /api/topology/summary`

- 所需角色：viewer
- 查询参数：无
- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `stationCount` | integer | 站点数 |
| `bayCount` | integer | 间隔总数 |
| `equipmentCount` | integer | 一次设备数 |
| `deviceCount` | integer | 二次装置数 |
| `bindingCount` | integer | 点绑定总数 |
| `invalidBindingCount` | integer | 无效绑定数 |
| `loaded` | boolean | 组态是否已加载 |
| `configDir` | string | 拓扑配置目录 |
| `lastError` | string | 最近一次加载错误 |
| `errors` | array\<string\> | 解析错误列表（最多 100 条） |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "stationCount": 2,
    "bayCount": 8,
    "equipmentCount": 24,
    "deviceCount": 6,
    "bindingCount": 18,
    "invalidBindingCount": 0,
    "loaded": true,
    "configDir": "config/master/topology",
    "lastError": "",
    "errors": []
  }
}
```

#### `GET /api/topology/stations`

- 所需角色：viewer
- 查询参数：无
- 响应 data：站点树数组，每项：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` / `name` | string | 站点 ID / 名称 |
| `order` | integer | 排序值 |
| `canvas.width` / `canvas.height` | integer | 画布尺寸 |
| `deviceCount` | integer | 站点内二次装置数 |
| `voltageLevels` | array | 电压等级数组 |

电压等级项：`id`、`name`、`band`、`bays`；间隔项：`id`、`name`、`type`、`order`、`deviceCount`。

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "id": "st01",
      "name": "示例变电站",
      "order": 1,
      "canvas": {"width": 1600, "height": 900},
      "deviceCount": 3,
      "voltageLevels": [
        {
          "id": "lv10",
          "name": "10kV",
          "band": 1,
          "bays": [
            {"id": "bay01", "name": "1号进线", "type": "line", "order": 1, "deviceCount": 2}
          ]
        }
      ]
    }
  ]
}
```

#### `GET /api/topology/stations/{id}`

- 所需角色：viewer
- 路径参数：`id`（string，站点 ID）
- 响应 data：站点布局详情：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` / `name` | string | 站点 |
| `canvas.width` / `canvas.height` | integer | 画布 |
| `voltageLevels` | array | `id`、`name`、`band`、`y`、`height` |
| `bays` | array | `id`、`name`、`type`、`voltageLevelId`、`order` |
| `equipment` | array | 一次设备布局与状态 |
| `wires` | array | 连接线：`node`、`x1`、`y1`、`x2`、`y2`、`energized` |
| `devices` | array | 二次装置布局与状态 |

一次设备项字段：`id`、`name`、`type`、`symbol`、`bayId`、`voltageLevelId`、`fromNode`、`toNode`、
`statusPointNo`、`x`、`y`、`w`、`h`、`rot`、`decorative`、`closed`、`energized`、`invalid`、`quality`。

二次装置项字段：`id`、`name`、`type`、`symbol`、`stationId`、`bayId`、`model`、`vendor`、
`x`、`y`、`w`、`h`、`bindingCount`、`invalid`、`overLimit`。

- 示例（节选）：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "id": "st01",
    "name": "示例变电站",
    "canvas": {"width": 1600, "height": 900},
    "voltageLevels": [{"id": "lv10", "name": "10kV", "band": 1, "y": 34, "height": 400}],
    "bays": [{"id": "bay01", "name": "1号进线", "type": "line", "voltageLevelId": "lv10", "order": 1}],
    "equipment": [
      {
        "id": "bus10", "name": "10kV母线", "type": "busbar", "symbol": "busbar",
        "bayId": "", "voltageLevelId": "lv10", "fromNode": "n1", "toNode": "",
        "statusPointNo": 0, "x": 70, "y": 58, "w": 1460, "h": 8, "rot": 0,
        "decorative": false, "closed": true, "energized": true, "invalid": false, "quality": ""
      }
    ],
    "wires": [{"node": "n1", "x1": 300, "y1": 120, "x2": 300, "y2": 66, "energized": true}],
    "devices": [
      {
        "id": "dev01", "name": "1号保护装置", "type": "protection", "symbol": "protection",
        "stationId": "st01", "bayId": "bay01", "model": "PCS-931", "vendor": "示例厂商",
        "x": 1404, "y": 122, "w": 64, "h": 44, "bindingCount": 3, "invalid": false, "overLimit": false
      }
    ]
  }
}
```

- 注意：站点不存在时返回 HTTP 404、`code:1`、`message:"站点不存在: <id>"`。

#### `GET /api/topology/stations/{id}/state`

- 所需角色：viewer
- 路径参数：`id`（string，站点 ID）
- 响应 data：

| 字段 | 类型 | 说明 |
|---|---|---|
| `stationId` | string | 站点 ID |
| `ts` | string | 计算时间 |
| `equipment` | object | 键为设备 ID，值：`closed`、`invalid`、`quality`、`energized` |
| `nodes` | object | 键为电气节点 ID，值为布尔带电状态 |
| `devices` | object | 键为装置 ID，值：`invalid`、`overLimit` |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "stationId": "st01",
    "ts": "2026-12-13T09:55:00.100",
    "equipment": {
      "bus10": {"closed": true, "invalid": false, "quality": "", "energized": true},
      "cb01": {"closed": true, "invalid": false, "quality": "valid", "energized": true}
    },
    "nodes": {"n1": true, "n2": true},
    "devices": {"dev01": {"invalid": false, "overLimit": false}}
  }
}
```

- 注意：展开状态使用并查集按开关/刀闸位置计算母线带电；站不存在返回 HTTP 404。

#### `GET /api/topology/state`

- 所需角色：viewer
- 查询参数：无
- 响应 data：全部站点状态：

| 字段 | 类型 | 说明 |
|---|---|---|
| `ts` | string | 计算时间 |
| `stations` | object | 键为站点 ID，值为 `GET /api/topology/stations/{id}/state` 的 data 结构 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "ts": "2026-12-13T09:55:00.100",
    "stations": {
      "st01": {
        "stationId": "st01",
        "ts": "2026-12-13T09:55:00.100",
        "equipment": {},
        "nodes": {"n1": true},
        "devices": {}
      }
    }
  }
}
```

- 注意：与 WebSocket `topologyState` 事件的 `data` 结构完全一致。

#### `GET /api/topology/devices`

- 所需角色：viewer
- 查询参数：

| 参数 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `stationId` | string | 否 | 站点过滤 |
| `bayId` | string | 否 | 间隔过滤 |

- 响应 data：装置摘要数组：

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` / `name` / `type` | string | 装置标识与类型 |
| `stationId` / `bayId` | string | 所属站点/间隔 |
| `model` / `vendor` / `symbol` | string | 型号、厂商、图元 |
| `bindingCount` | integer | 绑定数 |
| `layout` | object | 仅当有坐标时出现：`x`、`y` |
| `invalid` | boolean | 任一绑定品质非 `valid` |
| `overLimit` | boolean | 任一绑定越限 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {
      "id": "dev01",
      "name": "1号保护装置",
      "type": "protection",
      "stationId": "st01",
      "bayId": "bay01",
      "model": "PCS-931",
      "vendor": "示例厂商",
      "symbol": "protection",
      "bindingCount": 3,
      "layout": {"x": 1404, "y": 122},
      "invalid": false,
      "overLimit": false
    }
  ]
}
```

#### `POST /api/topology/devices`

- 所需角色：admin
- 请求体：

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `id` | string | 否 | 装置 ID；为空时自动生成 `dev-xxxxxxxx`；不允许与已有 ID 重复 |
| `name` | string | 是 | 装置名称 |
| `type` | string | 否 | 装置类型，缺省 `custom`，必须在允许类型库中 |
| `stationId` | string | 是（实际） | 所属站点；若为空且 `bayId` 有效则自动推导 |
| `bayId` | string | 否 | 所属间隔，必须属于该站点 |
| `model` / `vendor` | string | 否 | 型号 / 厂商 |
| `symbol` | string | 否 | 图元名；缺省按类型选择 |
| `layout.x` / `layout.y` | integer | 否 | 画布坐标，需在站点画布范围内 |
| `bindings` | array | 否 | 绑定数组，见下 |

绑定项字段：`pointNo`、`pointKind`、`ioa`、`iecType`、`label`；同一装置及跨装置不得重复绑定相同
`ioa + iecType`。`pointNo` 可省略，源码会根据点表补全 `pointKind/ioa/iecType`。

- 响应 data：新装置的详情对象（结构同 `GET /api/topology/devices/{id}`）
- 示例请求：

```json
{
  "name": "2号保护装置",
  "type": "protection",
  "stationId": "st01",
  "bayId": "bay02",
  "model": "PCS-931",
  "vendor": "示例厂商",
  "layout": {"x": 1200, "y": 200},
  "bindings": [
    {"pointNo": 1101, "pointKind": "yx", "ioa": 1101, "iecType": 30, "label": "断路器位置"}
  ]
}
```

- 注意：校验失败返回 HTTP 400；成功后写回 `devices.json` 与 `bindings.csv`，广播 `topology` 事件，
  并写入“新增装置”审计。

#### `GET /api/topology/devices/{id}`

- 所需角色：viewer
- 路径参数：`id`（string，装置 ID）
- 响应 data：装置详情，包含摘要全部字段，另加 `bindings` 数组：

绑定项：`pointNo`、`pointKind`、`ioa`、`iecType`、`label`、`pointName`、`pointType`、`unit`、
`value`、`raw`、`quality`、`timestamp`、`invalid`、`overLimit`；若点配置限值，另有
`limited`、`limitHH`、`limitH`、`limitL`、`limitLL`。

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "id": "dev01",
    "name": "1号保护装置",
    "type": "protection",
    "stationId": "st01",
    "bayId": "bay01",
    "model": "PCS-931",
    "vendor": "示例厂商",
    "symbol": "protection",
    "bindingCount": 1,
    "invalid": false,
    "overLimit": false,
    "bindings": [
      {
        "pointNo": 1101, "pointKind": "yx", "ioa": 1101, "iecType": 30,
        "label": "断路器位置", "pointName": "1号断路器位置", "pointType": "YX",
        "unit": "", "value": 1, "raw": 1, "quality": "valid",
        "timestamp": "2026-12-13T09:56:00.000", "invalid": false, "overLimit": false
      }
    ]
  }
}
```

- 注意：装置不存在返回 HTTP 404。

#### `PUT /api/topology/devices/{id}`

- 所需角色：admin
- 路径参数：`id`（string，装置 ID；会覆盖请求体中的 `id`）
- 请求体：与 `POST /api/topology/devices` 相同，均为可选字段的增量更新；
  传入 `bindings` 会整体替换该装置绑定
- 响应 data：更新后的装置详情
- 示例：

```json
{"name": "1号保护装置（改）", "model": "PCS-931A"}
```

- 注意：装置不存在返回 HTTP 400；校验/写文件失败同样返回 HTTP 400，内存回滚。写入“修改装置”审计。

#### `DELETE /api/topology/devices/{id}`

- 所需角色：admin
- 路径参数：`id`（string，装置 ID）
- 请求体：无
- 响应 data：`{"id":"<id>"}`
- 示例：

```json
{"code":0,"message":"ok","data":{"id":"dev01"}}
```

- 注意：装置不存在返回 HTTP 400；删除后写回文件并广播 `topology`，写入“删除装置”审计。

#### `GET /api/topology/bindings`

- 所需角色：viewer
- 查询参数：无
- 响应 data：绑定数组：

| 字段 | 类型 | 说明 |
|---|---|---|
| `deviceId` | string | 装置 ID |
| `pointNo` | integer | 点号 |
| `pointKind` | string | 点种类 |
| `ioa` | integer | 104 信息对象地址 |
| `iecType` | integer | 104 类型标识 |
| `label` | string | 标签 |

- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": [
    {"deviceId": "dev01", "pointNo": 1101, "pointKind": "yx", "ioa": 1101, "iecType": 30, "label": "断路器位置"}
  ]
}
```

#### `PUT /api/topology/bindings`

- 所需角色：admin
- 请求体：两种形式均可：
  1. 直接传绑定数组；
  2. 传 `{"bindings":[...]}`。

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `deviceId` | string | 是 | 必须指向已存在装置 |
| `pointNo` | integer | 否 | 点号，可由点表推导 |
| `pointKind` | string | 否 | 点种类 |
| `ioa` | integer | 否 | 104 IOA，可由点表推导 |
| `iecType` | integer | 否 | 104 类型 |
| `label` | string | 否 | 标签 |

- 响应 data：`{"count": <保存后绑定总数>}`
- 示例：

```json
{
  "bindings": [
    {"deviceId": "dev01", "pointNo": 1101, "pointKind": "yx", "ioa": 1101, "iecType": 30, "label": "断路器位置"}
  ]
}
```

```json
{"code":0,"message":"ok","data":{"count":18}}
```

- 注意：只替换请求中出现的装置绑定；未出现的装置保持原绑定。缺少 `deviceId`、装置不存在、
  IOA 冲突均返回 HTTP 400。写回 `bindings.csv`/`devices.json`，写入“保存点绑定”审计。

#### `POST /api/topology/reload`

- 所需角色：admin
- 请求体：无
- 响应 data：重载成功后的拓扑摘要（结构同 `GET /api/topology/summary`）
- 示例：

```json
{
  "code": 0,
  "message": "ok",
  "data": {
    "stationCount": 2,
    "bayCount": 8,
    "equipmentCount": 24,
    "deviceCount": 6,
    "bindingCount": 18,
    "invalidBindingCount": 0,
    "loaded": true,
    "configDir": "config/master/topology",
    "lastError": "",
    "errors": []
  }
}
```

- 注意：重载读取 `stations.json`、`equipment.json`、`devices.json`、`bindings.csv`；
  解析失败会回滚到上一版本并返回 HTTP 400。成功后广播 WebSocket `topology` 事件，写入“热加载拓扑组态”审计。

---

## 3. WebSocket

### 3.1 连接

| 进程 | 地址 | 说明 |
|---|---|---|
| `psst-master` | `ws://127.0.0.1:18081` | 推荐连接路径 `/ws`，源码不校验路径，任意路径均可 |
| `psst`（单进程基线） | `ws://127.0.0.1:18081` | 同上 |
| `psst-fep` | `ws://127.0.0.1:18083` | 配置预留；当前 `main_fep.cpp` 未启动 WebSocket |

- 协议：标准 WebSocket，非加密 `ws://`。
- 鉴权：**无**。服务端不在握手阶段校验 Token，也不校验来源。
- 订阅：无订阅协议。连接后默认接收全部事件；客户端发送的文本消息会被忽略。
- 心跳：连接建立后服务端立即发送一条 `{"type":"heartbeat"}`；源码没有周期性心跳定时器。
  客户端如需保活，可使用 WebSocket Ping 帧（Qt `QWebSocket` 自动回 Pong）。
- `WsHub` 只向 `isValid()` 的客户端发送；断线客户端自动移除。

### 3.2 事件包络

除 `heartbeat` 外，事件统一为：

```json
{"type": "<事件类型>", "data": <对象或数组>}
```

| `type` | 触发时机 | `data` 结构 |
|---|---|---|
| `heartbeat` | 客户端连接建立 | 无 `data` 字段 |
| `point` | 实时点值每次更新 | `pointValueToJson`：点号、值、品质、时标等 |
| `soe` | 遥信变位并入库 | `soeToJson`：变化前后值、原始值、时标 |
| `alarm` | 告警产生、更新、恢复、确认 | `alarmToJson`：告警完整字段 |
| `message` | 通道收发原始帧 | `rawFrameToJson`：通道、协议、方向、十六进制 |
| `channel` | 通道在线状态变化 | `{id, online}` |
| `command` | 遥控/遥调命令完成 | `{channelId, pointNo, ok, message}` |
| `topology` | 拓扑结构变更（新增/修改/删除/重载） | 空对象 `{}`，前端据此重新拉取拓扑 |
| `topologyState` | 点值变化后节流（≤1 秒） | `allStates()`：`{ts, stations}` |

### 3.3 事件字段与示例

#### `heartbeat`

```json
{"type":"heartbeat"}
```

#### `point`

| 字段 | 类型 | 说明 |
|---|---|---|
| `pointNo` | integer | 点号 |
| `name` | string | 名称 |
| `type` | string | 点类型 |
| `protocol` | string | 协议 |
| `channelId` | string | 通道 |
| `ref` | string | 引用 |
| `unit` | string | 单位 |
| `raw` | number | 原始值 |
| `value` | number | 工程量值 |
| `quality` | string | 品质 |
| `timestamp` | string | 时标 |
| `soe` | boolean | 是否变位 |
| `level` | integer | 告警级别 |

```json
{
  "type": "point",
  "data": {
    "pointNo": 1001,
    "name": "母线电压A相",
    "type": "YC",
    "protocol": "iec104",
    "channelId": "fep01",
    "ref": "IOA=1001",
    "unit": "kV",
    "raw": 2205,
    "value": 220.5,
    "quality": "valid",
    "timestamp": "2026-12-13T10:00:00.050",
    "soe": false,
    "level": 0
  }
}
```

#### `soe`

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | integer | SOE 记录 ID |
| `pointNo` | integer | 点号 |
| `oldValue` | number | 变化前值 |
| `newValue` | number | 变化后值 |
| `rawValue` | number | 原始值 |
| `quality` | string | 品质 |
| `occurTime` | string | 发生时间 |
| `receiveTime` | string | 接收时间 |
| `channelId` | string | 通道 |

```json
{
  "type": "soe",
  "data": {
    "id": 32,
    "pointNo": 1101,
    "oldValue": 0,
    "newValue": 1,
    "rawValue": 1,
    "quality": "valid",
    "occurTime": "2026-12-13T10:01:02.300",
    "receiveTime": "2026-12-13T10:01:02.315",
    "channelId": "fep01"
  }
}
```

#### `alarm`

| 字段 | 类型 | 说明 |
|---|---|---|
| `id` | integer | 告警 ID |
| `pointNo` | integer | 点号 |
| `level` | integer | 级别 |
| `type` | string | 类型 |
| `text` | string | 文本 |
| `value` | number | 触发值 |
| `occurTime` | string | 发生时间 |
| `ackTime` | string | 确认时间 |
| `ackUser` | string | 确认人 |
| `recoverTime` | string | 恢复时间 |
| `state` | string | `active` / `acked` / `recovered` |

```json
{
  "type": "alarm",
  "data": {
    "id": 13,
    "pointNo": 1001,
    "level": 2,
    "type": "limit",
    "text": "母线电压A相 越上限(值 236.000 kV)",
    "value": 236.0,
    "occurTime": "2026-12-13T10:02:00.000",
    "ackTime": "",
    "ackUser": "",
    "recoverTime": "",
    "state": "active"
  }
}
```

#### `message`

| 字段 | 类型 | 说明 |
|---|---|---|
| `channelId` | string | 通道 |
| `protocol` | string | 协议 |
| `dir` | string | `rx` / `tx` |
| `hex` | string | 十六进制报文 |
| `summary` | string | 摘要 |
| `timestamp` | string | 时标 |

```json
{
  "type": "message",
  "data": {
    "channelId": "fep01",
    "protocol": "iec104",
    "dir": "tx",
    "hex": "68 04 07 00 00 00",
    "summary": "TESTFR 激活",
    "timestamp": "2026-12-13T10:03:00.000"
  }
}
```

#### `channel`

```json
{"type":"channel","data":{"id":"fep01","online":true}}
```

#### `command`

```json
{
  "type": "command",
  "data": {
    "channelId": "fep01",
    "pointNo": 2001,
    "ok": true,
    "message": "遥控执行成功"
  }
}
```

#### `topology`

```json
{"type":"topology","data":{}}
```

#### `topologyState`

```json
{
  "type": "topologyState",
  "data": {
    "ts": "2026-12-13T10:04:00.120",
    "stations": {
      "st01": {
        "stationId": "st01",
        "ts": "2026-12-13T10:04:00.120",
        "equipment": {
          "bus10": {"closed": true, "invalid": false, "quality": "", "energized": true}
        },
        "nodes": {"n1": true},
        "devices": {"dev01": {"invalid": false, "overLimit": false}}
      }
    }
  }
}
```

- 注意：`topologyState` 由点值变化触发，`topologyTimer` 单次 900ms 节流；没有点值变化时不会周期推送。

---

## 4. curl 调用示例

以下示例假定主站运行在 `127.0.0.1:18080`。Windows PowerShell 中请使用 `curl.exe` 避免与 `Invoke-WebRequest` 别名冲突。

### 4.1 登录并保存 Token

```bash
curl -s -X POST http://127.0.0.1:18080/api/auth/login \
  -H "Content-Type: application/json" \
  -d "{\"username\":\"admin\",\"password\":\"admin123\"}"
```

响应：

```json
{"code":0,"message":"ok","data":{"token":"<TOKEN>","user":{"username":"admin","displayName":"系统管理员","role":"admin","loginTime":"2026-12-13T10:10:00"}}}
```

后续示例用 `<TOKEN>` 代替实际 Token。

### 4.2 查询通道并启停

```bash
curl -s http://127.0.0.1:18080/api/channels \
  -H "Authorization: Bearer <TOKEN>"

curl -s -X POST http://127.0.0.1:18080/api/channels/fep01/start \
  -H "Authorization: Bearer <TOKEN>"

curl -s -X POST http://127.0.0.1:18080/api/channels/fep01/stop \
  -H "Authorization: Bearer <TOKEN>"
```

### 4.3 遥控预置与执行

```bash
# 1) 预置，返回 presetId
curl -s -X POST http://127.0.0.1:18080/api/control/yk/preset \
  -H "Authorization: Bearer <TOKEN>" \
  -H "Content-Type: application/json" \
  -d "{\"pointNo\":2001}"

# 2) 执行，需在 60 秒内并携带预置返回的 presetId
curl -s -X POST http://127.0.0.1:18080/api/control/yk/execute \
  -H "Authorization: Bearer <TOKEN>" \
  -H "Content-Type: application/json" \
  -d "{\"pointNo\":2001,\"value\":1,\"presetId\":\"<PRESET_ID>\"}"
```

### 4.4 历史查询与导出

```bash
curl -s --get http://127.0.0.1:18080/api/history \
  -H "Authorization: Bearer <TOKEN>" \
  --data-urlencode "points=1001,1002" \
  --data-urlencode "from=2026-12-13T00:00:00+08:00" \
  --data-urlencode "to=2026-12-13T23:59:59+08:00" \
  --data-urlencode "limit=1000"

curl -s --get http://127.0.0.1:18080/api/history/export \
  -H "Authorization: Bearer <TOKEN>" \
  --data-urlencode "from=2026-12-13T00:00:00+08:00" \
  --data-urlencode "to=2026-12-13T23:59:59+08:00" \
  -o history.csv
```

### 4.5 拓扑热加载

```bash
curl -s -X POST http://127.0.0.1:18080/api/topology/reload \
  -H "Authorization: Bearer <TOKEN>"
```

### 4.6 点表导入

```bash
curl -s -X POST http://127.0.0.1:18080/api/points/import \
  -H "Authorization: Bearer <TOKEN>" \
  -H "Content-Type: text/csv" \
  --data-binary @config/master/points.csv
```

### 4.7 模拟器（18084，无鉴权）

```bash
curl -s http://127.0.0.1:18084/api/sim/status

curl -s -X POST http://127.0.0.1:18084/api/sim/point \
  -H "Content-Type: application/json" \
  -d "{\"address\":0,\"value\":2215}"

curl -s -X POST http://127.0.0.1:18084/api/sim/fault \
  -H "Content-Type: application/json" \
  -d "{\"fault\":\"timeout\"}"
```

---

## 5. 版本与兼容性

1. **文档版本**：本文对应 PSST 2.0.0 系列；OpenAPI 规范版本为 `2.0.0`。
2. **进程版本**：`psst-master` 为 `2.0.0-m7`，`psst-fep`/`psst-sim` 为 `2.0.0-m6.1`，
   单进程基线 `psst` 为 `1.1.0`。`GET /api/system/status` 中的 `version` 字段由源码硬编码为
   `PSST 1.1.0`，不随进程版本变化。
3. **兼容策略**：
   - 新增字段、新增事件类型视为向后兼容，客户端应忽略未知字段/未知 `type`。
   - 现有路径、字段名、CSV 列顺序保持稳定；删除或重命名视为不兼容变更，需要提升主版本号。
   - 错误响应结构可能随场景增加 `code` 值，调用方应以 HTTP 状态与 `code != 0` 判断失败。
4. **Token 兼容性**：Token 为不透明字符串，客户端不得解析其内部格式；服务重启后需重新登录。
5. **条件注册**：`/api/sim/*`（受鉴权版本）仅在单进程基线中注册；`/api/topology/*` 仅在主站中注册。
   调用方应先通过 `GET /api/system/status` 或实际请求确认接口可用性。
6. **前置机端口**：`config/fep/app.json` 中 `http.port=18082`、`ws.port=18083` 为配置预留；
   当前 `main_fep.cpp` 未启动 HTTP/WebSocket 服务，不提供本文第 2 章 REST 接口或第 3 章 WebSocket。
   前置机对外业务接口仍是 IEC 60870-5-104 `0.0.0.0:2404`。
7. **WebSocket 兼容性**：事件无版本号；新增事件类型不应破坏旧客户端。`heartbeat` 仅在连接建立时发送一次，
   客户端不应依赖周期心跳判断链路存活，应使用 WebSocket Ping/Pong 或业务数据超时。
8. **安全说明**：WebSocket 与独立模拟器 18084 均无鉴权；默认演示账号密码仅用于本地演示，
   对外部署前必须修改 `users.json`、限制监听地址并增加网络访问控制。
