# 维护手册

## 1. 部署架构与端口清单

### 1.1 进程组成

系统由三个独立进程组成，进程之间通过以太网协议通信，不共享内存：

| 进程 | 可执行文件 | 主要职责 | 依赖 |
| --- | --- | --- | --- |
| 装置模拟器 | `psst-sim.exe` | 模拟 Modbus TCP 从站、MMS Mock 服务、IEC 61850 MMS 服务、私有帧服务和装置侧 HTTP 控制接口 | 无 |
| 前置机 | `psst-fep.exe` | 通过 Modbus TCP、MMS Mock、IEC 61850、私有帧采集装置数据，以 IEC 60870-5-104 服务端身份向主站上送 | 装置模拟器 |
| 主站 | `psst-master.exe` | IEC 104 客户端接入、实时库、告警/SOE、历史库、拓扑、Web 页面和 WebSocket 推送 | 前置机 |

数据流：

```text
psst-sim  --Modbus TCP 15020 / MMS 11102 / IEC 61850 102 / 私有帧 11103-->  psst-fep
psst-fep  --IEC 60870-5-104 2404-->  psst-master
浏览器  --HTTP 18080 / WebSocket 18081-->  psst-master
```

启动顺序必须为 **sim → fep → master**。主站启动时会立即尝试连接 104 前置机，通道断开后按 `retryMs` 自动重连。

项目还保留单进程基线程序 `psst.exe`，用于联调参考。该程序内置仿真服务，数据库和日志路径与三进程不同，详见第 4 章。

### 1.2 端口清单

| 进程 | 服务 | 默认监听地址 | 配置位置 | 说明 |
| --- | --- | --- | --- | --- |
| `psst-master` | HTTP | `0.0.0.0:18080` | `config/master/app.json` → `http` | Web 页面和 REST API |
| `psst-master` | WebSocket | `0.0.0.0:18081` | `config/master/app.json` → `ws` | 实时数据推送，路径 `/ws` |
| `psst-fep` | IEC 60870-5-104 服务端 | `0.0.0.0:2404` | `config/fep/app.json` → `iec104` | 主站作为客户端接入 |
| `psst-fep` | HTTP（配置预留） | 不监听 | `config/fep/app.json` → `http` | 配置中为 18082，当前版本前置机未启动 HTTP 服务 |
| `psst-fep` | WebSocket（配置预留） | 不监听 | `config/fep/app.json` → `ws` | 配置中为 18083，当前版本前置机未启动 WebSocket 服务 |
| `psst-sim` | HTTP 控制接口 | `0.0.0.0:18084` | `config/sim/app.json` → `http` | 仿真状态、置值、故障注入 |
| `psst-sim` | Modbus TCP 从站 | `127.0.0.1:15020` | `config/sim/app.json` → `modbus` | 前置机采集入口 |
| `psst-sim` | MMS Mock | `127.0.0.1:11102` | `config/sim/app.json` → `mms` | 模拟 DL/T 860 报告服务 |
| `psst-sim` | IEC 61850 MMS | `127.0.0.1:102` | `config/sim/app.json` → `iec61850` | TPKT/COTP + MMS Initiate/Read/Write/GetNameList |
| `psst-sim` | 私有帧 | `127.0.0.1:11103` | `config/sim/app.json` → `privateFrame` | 支持 CRC 和大小端配置 |
| `psst`（单进程） | HTTP / WebSocket | `0.0.0.0:18080` / `0.0.0.0:18081` | `config/app.json` | 内置仿真和 Modbus 从站 15020 |

前置机的 `http.port`、`ws.port` 和 `db.path` 是配置文件中的预留项。当前 `psst-fep` 只启动 IEC 104 服务端和装置采集通道，不监听 18082/18083，也不创建 `data/fep.db`。排查端口时不要把这些预留端口当作已启动服务。

### 1.3 部署形态

| 形态 | 程序位置 | 运行根目录 | 数据/日志 |
| --- | --- | --- | --- |
| 源码目录直接运行 | `build\psst-*.exe` | `build` | `build\data`、`build\logs` |
| 单进程基线 | `build\psst.exe` | 仓库根目录（`scripts/run.ps1` 会切换） | `data\psst.db`、`logs\psst.log` |
| 打包交付 | `build\package\sim`、`fep`、`master` | 各应用目录 | 各应用目录下 `data`、`logs` |

程序按“当前工作目录优先、程序目录其次”的顺序查找配置和静态资源。运行目录不同，使用的配置、数据库和日志也会不同。

## 2. 软硬件与依赖要求

### 2.1 运行环境

| 项目 | 要求 |
| --- | --- |
| 操作系统 | Windows 10/11 x64 |
| 浏览器 | 较新版本的 Chrome 或 Edge，支持 WebSocket |
| 网络 | 三进程可同机部署，也可分机部署；分机部署需放通对应端口 |
| 时间 | 各主机需保持时区一致，建议启用系统时间同步 |
| 磁盘 | 需为 SQLite 历史和报文日志预留空间，并定期巡检增长情况 |

### 2.2 构建环境

| 组件 | 版本或要求 |
| --- | --- |
| Qt | Qt 6.8.x，`mingw_64` 套件，需包含 Core、Network、Sql、HttpServer、WebSockets |
| 编译器 | MinGW 64 位，构建脚本会查找 `mingw1310_64` 或 `mingw1120_64` |
| CMake | 3.21 及以上 |
| Ninja | 与 CMake 配合使用 |
| Node.js | Node 20.x，含 npm，用于构建 `web/dist` |
| PowerShell | Windows PowerShell 5.1 及以上 |
| 工具 | `windeployqt.exe`，随 Qt 安装 |

构建脚本通过环境变量定位依赖，变量定义见 `scripts/common.ps1`：

| 环境变量 | 示例 |
| --- | --- |
| `PSST_QT_DIR` | `C:\Qt\6.8.3\mingw_64` |
| `PSST_MINGW_DIR` | `C:\Qt\Tools\mingw1310_64` |
| `PSST_NODE_DIR` | `C:\Program Files\nodejs` |

未设置环境变量时，脚本会尝试常见安装目录和 `PATH`。Qt 缺少 HttpServer 或 WebSockets 组件时，CMake 配置会直接失败。

### 2.3 许可证

本项目使用 MIT 许可证。第三方组件和许可证说明见仓库根目录的 `THIRD_PARTY_NOTICES.md`。交付时应保留许可证和第三方声明文件。

## 3. 安装、构建、启动、停止与打包

### 3.1 设置构建环境

在 PowerShell 中执行：

```powershell
$env:PSST_QT_DIR = "C:\Qt\6.8.3\mingw_64"
$env:PSST_MINGW_DIR = "C:\Qt\Tools\mingw1310_64"
$env:PSST_NODE_DIR = "C:\Program Files\nodejs"
```

环境变量只在当前 PowerShell 会话生效。长期使用可写入系统环境变量。

### 3.2 构建三进程

在仓库根目录执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build-all.ps1
```

脚本依次完成：

1. 如果 `web/dist/index.html` 不存在，进入 `web` 执行 `npm install` 和 `npm run build`。
2. 使用 CMake + Ninja 配置并编译 `psst`、`psst-fep`、`psst-master`、`psst-sim` 等目标。
3. 对 `psst-master`、`psst-fep`、`psst-sim` 执行 `windeployqt --no-translations`，把 Qt 运行库部署到 `build`。
4. 通过 CMake 的 POST_BUILD 规则把 `config` 和 `web/dist` 复制到 `build` 对应目录。

产物：

```text
build\psst-sim.exe
build\psst-fep.exe
build\psst-master.exe
build\config\sim
build\config\fep
build\config\master
build\web\dist
```

需要手工配置 CMake 时，可执行：

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release `
  "-DCMAKE_PREFIX_PATH=$env:PSST_QT_DIR" `
  "-DCMAKE_CXX_COMPILER=$env:PSST_MINGW_DIR\bin\g++.exe" `
  "-DCMAKE_C_COMPILER=$env:PSST_MINGW_DIR\bin\gcc.exe"
cmake --build build
```

手工构建后还需要分别执行 `windeployqt`，否则在未安装 Qt 的机器上可能缺少 DLL。

### 3.3 构建单进程基线

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1
```

或直接双击根目录的 `build.bat`。产物为 `build\psst.exe`，同样会部署 Qt 运行库并同步配置和前端资源。

### 3.4 启动

使用脚本启动时，每个进程单独打开一个 PowerShell 窗口：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-sim.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-fep.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\run-master.ps1
```

也可以直接进入 `build` 目录，分别启动三个 exe。使用打包产物时，进入对应目录运行 `run-sim.bat`、`run-fep.bat`、`run-master.bat`。

启动后检查监听状态：

```powershell
Test-NetConnection 127.0.0.1 -Port 15020
Test-NetConnection 127.0.0.1 -Port 2404
Test-NetConnection 127.0.0.1 -Port 18080
Test-NetConnection 127.0.0.1 -Port 18081
Test-NetConnection 127.0.0.1 -Port 18084
```

预期日志：

- 模拟器：`HTTP 控制接口: http://127.0.0.1:18084/api/sim/status`，`装置侧服务: Modbus ... / MMS Mock ... / IEC61850 ... / 私有帧 ...`。
- 前置机：`IEC104 服务端已监听 0.0.0.0:2404 公共地址=1`，各采集通道显示“在线”。
- 主站：`HTTP 服务已启动`、`WebSocket 已监听 0.0.0.0:18081`、`已注册静态资源 N 个`。

### 3.5 停止

三个进程均为控制台程序，没有安装 Windows 服务：

1. 在对应控制台按 `Ctrl+C`，或直接关闭窗口。
2. 建议按 master → fep → sim 的顺序停止。
3. 打包产物的 `run-*.bat` 使用 `start` 启动程序，bat 窗口会立即退出；应关闭 exe 自己的控制台窗口来停止进程。
4. 停止后确认端口已释放，再进行备份、恢复或升级。

不要使用强制结束进程的方式长期替代正常停止。强制结束可能导致 SQLite 正在写入的数据未完整落盘。

### 3.6 打包

先完成三进程构建，再执行：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\package.ps1
```

脚本会删除并重建 `build\package`，生成：

```text
build\package\sim\psst-sim.exe
build\package\sim\config\sim
build\package\sim\run-sim.bat
build\package\fep\psst-fep.exe
build\package\fep\config\fep
build\package\fep\run-fep.bat
build\package\master\psst-master.exe
build\package\master\config\master
build\package\master\web\dist
build\package\master\run-master.bat
```

每个 exe 都通过 `windeployqt` 部署了 Qt 运行库。打包脚本不包含 `data`、`logs` 和用户手册，运行后会在各应用目录生成 `data` 和 `logs`。

### 3.7 构建会覆盖运行配置

CMake 在每次构建 `psst-master`、`psst-fep`、`psst-sim` 后，会把仓库 `config/<应用>` 目录复制到 `build/config/<应用>`，并覆盖同名文件。由此带来两个必须注意的后果：

- 通过页面修改后写入 `build/config/master/users.json`、`channels.json`、`points.csv` 或 `topology` 的内容，在下一次构建时可能被仓库源码中的配置覆盖。
- `scripts/package.ps1` 复制的是仓库 `config`，不是 `build/config`。只在 `build` 中做过的配置修改不会进入交付包。

长期运行或交付前，应把确认后的配置回写到仓库 `config` 对应目录，或在打包后直接维护交付目录中的配置，并在构建前备份 `build/config`。

## 4. 配置与数据目录、备份与恢复

### 4.1 运行根目录

程序使用相对路径查找配置、数据库、日志和前端资源。必须先确定本次运行的工作目录：

- `scripts/run-sim.ps1`、`run-fep.ps1`、`run-master.ps1` 会把工作目录切换到 `build`。
- 打包产物的 `run-*.bat` 会先执行 `cd /d "%~dp0"`，工作目录为各自应用目录。
- 单进程 `scripts/run.ps1` 会把工作目录切换到仓库根目录。

配置文件路径同样遵循“当前工作目录优先、程序目录其次”的规则。排查“改了配置不生效”时，首先要确认进程实际读取的是哪个目录下的文件。

### 4.2 配置目录

| 路径（相对运行根目录） | 用途 |
| --- | --- |
| `config/master/app.json` | 主站 HTTP、WebSocket、前端目录、数据库、采集周期、日志 |
| `config/master/channels.json` | 主站 IEC 104 客户端通道，默认连接 `127.0.0.1:2404` |
| `config/master/points.csv` | 主站点表，包含点号、类型、通道、`ref`（104 点为 `IOA=...`）、缩放和限值等 |
| `config/master/users.json` | 主站账号和 PBKDF2 口令哈希 |
| `config/master/topology/stations.json` | 站点、电压等级、间隔 |
| `config/master/topology/equipment.json` | 一次设备、电气节点和连接关系 |
| `config/master/topology/devices.json` | 二次装置及测点绑定 |
| `config/master/topology/bindings.csv` | 二次装置与主站点表的绑定 |
| `config/fep/app.json` | 前置机 104 监听参数、预留 HTTP/WS、日志 |
| `config/fep/channels.json` | 装置侧采集通道，默认 3 个 |
| `config/fep/points.csv` | 前置机装置侧点表 |
| `config/fep/mapping.csv` | 点号到 104 IOA、信息类型、死区、量程的映射 |
| `config/sim/app.json` | 模拟器 HTTP、Modbus、MMS、IEC 61850、私有帧参数 |
| `config/app.json` | 单进程基线的 HTTP、WebSocket、数据库、日志、Modbus 从站 |
| `config/users.json` | 单进程基线的账号文件 |

主站 `app.json` 的主要字段：

```json
{
  "http": { "host": "0.0.0.0", "port": 18080 },
  "ws": { "port": 18081 },
  "web": { "dir": "web/dist" },
  "db": { "path": "data/master.db", "historyDays": 30 },
  "collect": { "defaultPeriodMs": 1000, "historyPeriodMs": 5000 },
  "log": { "dir": "logs/master", "level": "info" }
}
```

把 `http.host` 改为 `127.0.0.1` 可限制只允许本机访问。WebSocket 监听地址固定为全部网卡，端口由 `ws.port` 决定。

### 4.3 数据、日志和前端目录

| 路径（相对运行根目录） | 说明 |
| --- | --- |
| `data/master.db` | 主站 SQLite 数据库 |
| `data/psst.db` | 单进程基线数据库 |
| `data/fep.db` | 前置机配置中的预留路径，当前版本不创建、不写入 |
| `logs/master/psst.log` | 主站日志 |
| `logs/fep/psst.log` | 前置机日志 |
| `logs/sim/psst.log` | 模拟器日志 |
| `logs/psst.log` | 单进程基线日志 |
| `web/dist` | 主站前端静态资源，必须在运行根目录存在 |

`data` 和 `logs` 目录会在进程启动时自动创建。`web/dist` 不会自动生成，缺失时主站根页面只显示后端提示页。

### 4.4 账号与口令

账号文件格式：

```json
{
  "users": [
    {
      "username": "admin",
      "passwordHash": "pbkdf2-sha256$100000$...$...",
      "role": "admin",
      "displayName": "系统管理员"
    }
  ]
}
```

口令使用 PBKDF2-HMAC-SHA256，默认 100000 次迭代，哈希格式为：

```text
pbkdf2-sha256$迭代次数$Base64盐$Base64密钥
```

生成新哈希：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\hash-password.ps1
```

也可以非交互传入口令：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\hash-password.ps1 -Password "新口令"
```

把输出的 `passwordHash` 写入当前运行目录的 `config/master/users.json`，单进程基线还需写入 `config/users.json`，然后重启主站。账号只在启动时加载，修改文件后不重启不会生效。

旧配置如果保留 `password` 明文字段，程序会在内存中转换为哈希，并在控制台输出迁移提示。生产环境不应保留明文字段。

### 4.5 备份

备份脚本：

```text
scripts\backup.ps1 [-Root <运行根目录>] [-OutDir <输出目录>] [-IncludeConfig]
```

默认 `Root` 是仓库根目录，默认输出到 `<Root>\backup`，文件名为 `psst-backup-yyyyMMdd-HHmmss.zip`。

源码构建方式运行时，数据实际在 `build`，必须显式指定：

```powershell
# 先停止 master / fep / sim
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build -IncludeConfig
```

打包方式运行时，分别备份需要的应用目录：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build\package\master -IncludeConfig
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build\package\fep -IncludeConfig
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build\package\sim -IncludeConfig
```

说明：

- 备份内容包括 `data` 目录；加 `-IncludeConfig` 时还包括 `config` 目录。
- 备份不包含 exe、`web/dist`、日志和 Qt 运行库。升级前如需完整回滚，应另外复制程序和前端资源。
- 脚本会提示备份前停止三个进程，避免 SQLite 写入不一致。
- 默认根目录没有 `data` 时脚本只给出警告并生成空备份，必须确认 `-Root` 指向正确的运行目录。
- 备份包可能包含账号哈希、数据库和拓扑配置，应按敏感数据保管。

### 4.6 恢复

恢复脚本：

```text
scripts\restore.ps1 -BackupFile <zip> [-Root <运行根目录>] [-IncludeConfig] [-Force]
```

示例：

```powershell
# 先停止所有进程
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\restore.ps1 `
  -BackupFile build\backup\psst-backup-20261213-120000.zip `
  -Root build -IncludeConfig
```

说明：

- 不使用 `-Force` 时会交互确认；确认后才覆盖。
- 恢复会用备份中的 `data` 替换 `<Root>\data`。
- 只有同时传入 `-IncludeConfig` 且备份包内含 `config` 时，才会替换 `<Root>\config`。
- 恢复不会删除 exe、`web/dist` 和日志。
- 恢复完成后按 sim → fep → master 启动，并验证登录、通道、实时数据和告警。
- `-Force` 会跳过确认，适合脚本化恢复，但误用会直接覆盖现有数据。

### 4.7 备份恢复注意事项

1. 备份和恢复前必须停止进程，尤其是 master。
2. 不使用默认 `-Root` 直接备份源码构建环境，否则会漏掉 `build\data`。
3. 恢复配置前确认备份包中的配置与当前程序版本兼容。
4. 恢复旧数据库前确认数据库结构版本不高于当前程序支持的版本。
5. 备份包不要放在 Web 静态目录或对外共享目录中。

## 5. 日志

### 5.1 日志位置

| 进程 | 默认日志 |
| --- | --- |
| 主站 | `<运行根目录>\logs\master\psst.log` |
| 前置机 | `<运行根目录>\logs\fep\psst.log` |
| 模拟器 | `<运行根目录>\logs\sim\psst.log` |
| 单进程基线 | `<运行根目录>\logs\psst.log` |

日志目录由各 `app.json` 的 `log.dir` 决定。启动时目录不存在会自动创建。日志同时输出到控制台。

### 5.2 格式与级别

每行格式：

```text
yyyy-MM-dd HH:mm:ss.zzz [LEVEL] message
```

级别包括 `INFO`、`WARN`、`ERROR`。`app.json` 中的 `log.level` 字段当前只作为配置保留，程序仍会写入全部级别，不能通过该字段过滤日志。

日志使用本地时间。主站启动时会记录配置文件路径、点表数量、拓扑摘要、数据库状态、HTTP/WebSocket 监听结果和静态资源数量。

### 5.3 轮转规则

- 单文件达到 10 MB 后，在下一次写入时轮转。
- 当前文件重命名为 `psst.log.1`。
- 只保留 1 个历史文件；旧的 `psst.log.1` 会被删除。
- 不按日期轮转，也没有总大小上限。
- 轮转在写入时触发，不是定时任务。

长期运行时应监控日志目录大小，并把需要留存的历史日志复制到其他目录。

### 5.4 常用排查命令

```powershell
Get-Content build\logs\master\psst.log -Tail 100
Get-Content build\logs\fep\psst.log -Tail 100
Select-String -Path build\logs\master\psst.log -Pattern "ERROR|WARN|失败|离线|重连"
Select-String -Path build\logs\fep\psst.log -Pattern "在线|离线|监听|失败"
```

### 5.5 关键日志关键词

| 关键词 | 含义 |
| --- | --- |
| `HTTP 服务已启动` | 主站 HTTP 监听成功 |
| `HTTP 服务监听失败` | 端口占用或无权限，进程会退出 |
| `WebSocket 已监听` | WebSocket 端口正常 |
| `WebSocket 监听失败` | WebSocket 端口异常，HTTP 仍可能可用 |
| `已注册静态资源` | 前端文件已加载到内存 |
| `Web 静态目录不存在` | `web/dist` 缺失 |
| `IEC104 服务端已监听` | 前置机 104 服务端正常 |
| `IEC104 服务端监听失败` | 2404 端口冲突或无权限 |
| `通道 ... 在线` / `离线` | 采集链路状态变化 |
| `数据库结构已升级到版本 1` | 新建或升级数据库成功 |
| `数据库版本 ... 高于程序支持的版本` | 数据库比程序新，需升级程序或恢复备份 |

## 6. 数据库结构版本与升级

### 6.1 数据库文件

- 主站：`data/master.db`，由 `config/master/app.json` 的 `db.path` 指定。
- 单进程基线：`data/psst.db`，由 `config/app.json` 的 `db.path` 指定。
- 前置机：配置中声明了 `data/fep.db`，但当前版本不创建、不写入 SQLite，数据保存在内存实时表中。

同一个数据库只能由一个主站进程写入。不要同时启动两个主站指向同一个 `master.db`。

### 6.2 表结构

当前结构版本为 **1**，使用 SQLite 的 `PRAGMA user_version` 管理。主要表：

| 表 | 用途 |
| --- | --- |
| `point_def` | 点定义快照，启动和点表变更后同步 |
| `history` | 遥测历史值，含质量码和时间 |
| `alarm` | 告警记录、确认信息、恢复信息 |
| `soe` | 遥信变位记录 |
| `audit` | 操作审计 |
| `message_log` | 报文记录 |

### 6.3 版本行为

- `user_version = 0`：执行建表并把版本设置为 1。
- `user_version = 1`：直接使用，不重复建表。
- `user_version > 1`：历史库初始化失败，日志记录“数据库版本 X 高于程序支持的版本 1，请升级程序”。

主站遇到历史库初始化失败时会记录错误但继续启动。此时页面可以打开，但历史、告警和 SOE 相关功能可能不可用。发现启动后历史功能异常，应先检查主站日志中的数据库错误。

### 6.4 升级注意事项

1. 升级程序前先备份整个 `data` 目录。
2. 新版本如果提高结构版本，必须提供从旧版本到新版本的增量迁移逻辑；当前代码只处理 0 → 1。
3. 不要在旧程序上使用新版本创建的数据库。
4. 需要回滚时，优先恢复升级前的数据备份，而不是直接让旧程序打开新库。
5. 手工修改数据库前先停止主站并复制数据库文件。

### 6.5 数据保留

`db.historyDays` 当前只是配置项，代码没有按该值自动删除历史数据。报文表、告警表和历史表会持续增长。应根据部署容量制定人工归档策略：

1. 停止主站并备份 `master.db`。
2. 使用 SQLite 工具按时间清理不再需要的历史、SOE 和报文记录。
3. 重新启动主站并验证历史查询。
4. 保留清理前的备份，直到确认数据无误。

## 7. 故障排查

### 7.1 端口占用

现象：进程启动后立即退出，日志出现 `HTTP 服务监听失败` 或 `IEC104 服务端监听失败`；或者主站继续运行，但日志出现 `WebSocket 监听失败`。

排查：

```powershell
netstat -ano | findstr ":18080 :18081 :2404 :15020 :18084"
Get-NetTCPConnection -LocalPort 18080 -ErrorAction SilentlyContinue |
  Select-Object LocalAddress,LocalPort,OwningProcess
Get-Process -Id <PID>
```

处理：

1. 结束占用端口的旧进程，或修改对应 `app.json` 中的端口。
2. 修改主站 WebSocket 端口后，必须同步修改 `web/src/api/ws.js` 中的 `18081` 并重新构建前端。该端口在前端代码中是硬编码的，只改后端配置会导致页面无法建立实时连接。
3. 修改 HTTP 端口不需要改前端，因为接口使用相对路径。
4. 修改端口后同步检查防火墙规则。

### 7.2 IEC 104 断链

现象：主站“通道配置”显示通道离线，日志出现“连接失败”或“链路断开”，页面无实时数据。

排查：

```powershell
Test-NetConnection 127.0.0.1 -Port 2404
Get-Content build\logs\fep\psst.log -Tail 100
Get-Content build\logs\master\psst.log -Tail 100
```

检查项：

1. 启动顺序是否为 sim → fep → master。
2. 前置机是否成功监听 2404，日志是否有“IEC104 服务端已监听”。
3. 主站 `config/master/channels.json` 的 `host`、`port` 是否指向正确的前置机。
4. 分机部署时防火墙是否放通 2404，主机地址是否可达。
5. 主站通道是否处于启动状态，`enabled` 是否为 `true`。
6. 主站日志中的连接失败原因，例如 `Connection refused`、`Connection timed out`。

主站断链后会按 `retryMs` 自动重连，默认 5000 毫秒。链路恢复后主站会重新发送启动帧、时钟同步和总召。

### 7.3 主站无数据

现象：104 通道显示在线，但页面测点长期为 0、旧值或无效。

排查顺序：

1. 前置机日志中四个采集通道是否在线：`ch01` Modbus、`ch02` MMS Mock、`ch03` 私有帧、`ch04` IEC 61850。
2. 模拟器是否启动，15020、11102、11103、102 是否监听。
3. 主站是否启动通道，通道统计中的收报文数是否增长。
4. 主站点表 `points.csv` 中 `ref` 的 IOA 是否与前置机 `mapping.csv` 的 `ioa` 一致。
5. 点类型是否匹配，例如主站把遥信点配成遥测。
6. 前置机启动后，在首轮采集完成前所有点按无效品质上送，这是正常行为。等待采集完成后应恢复。
7. 主站日志是否出现解码错误、通道离线或拓扑绑定错误。

主站与前置机的点号可以不同，但 IOA 必须按映射表正确对应。修改主站点表后，主站运行中的通道会自动重启；前置机没有热加载入口，修改前置机点表或映射后需要重启 `psst-fep`。

### 7.4 页面 404、白屏或只显示后端提示页

现象：访问 18080 返回 404，或只显示“后端已运行，前端尚未构建”。

排查：

```powershell
Test-Path build\web\dist\index.html
Get-Content build\logs\master\psst.log -Tail 50
```

处理：

1. 确认运行根目录下存在 `web/dist/index.html`。
2. 源码构建时进入 `web` 执行：

```powershell
npm install
npm run build
```

3. 重新启动主站。静态文件在启动时逐文件注册，新增或替换文件后必须重启，不能只刷新浏览器。
4. 确认访问地址使用 Hash 路由，例如 `http://127.0.0.1:18080/#/login`。直接访问 `/channels` 这类路径不会回退到 `index.html`，会返回 404。
5. 浏览器强制刷新，排除旧缓存。

日志中 `已注册静态资源 N 个` 表示加载成功；`Web 静态目录不存在` 表示目录或路径错误。

### 7.5 前端 WebSocket 连不上

现象：页面能打开，但实时数据不刷新，顶部显示重连提示，浏览器控制台出现 WebSocket 连接失败。

排查：

```powershell
Test-NetConnection 127.0.0.1 -Port 18081
Get-Content build\logs\master\psst.log -Tail 50
```

检查项：

1. 主站日志是否有 `WebSocket 已监听 0.0.0.0:18081`。
2. 浏览器访问的主机名和端口是否能到达 18081。
3. `web/src/api/ws.js` 中硬编码的端口是否为 `18081`，是否与 `config/master/app.json` 一致。
4. 通过 HTTPS 反向代理访问页面时，浏览器会阻止页面连接 `ws://`，需要配置 `wss://` 或改用 HTTP 访问。
5. 防火墙是否放通 18081。
6. 浏览器控制台和网络面板中的具体错误，如 `ERR_CONNECTION_REFUSED`、混合内容拦截。

前端断线后每 3 秒自动重连。WebSocket 断开不影响 REST 查询，但实时推送和报文流会停止。

### 7.6 时间或时区异常

现象：曲线时间轴偏移、SOE 时间与告警时间不一致、报告统计区间不正确。

原因与处理：

1. 历史、告警和 SOE 时间以本地时间字符串保存，日志也使用本地时间。主站、前置机、模拟器和浏览器所在主机应使用同一时区。
2. 主站连接 104 后会发送时钟同步命令。装置侧时间偏差过大时，SOE 的发生时间会与接收时间明显不同。
3. 测试报告页面把浏览器选择的开始/结束时间转换为 ISO 字符串提交，而历史库按本地时间字符串保存和比较。时间表示形式不一致时，统计区间可能偏移；生成报告前应核对预览中的起止时间，必要时调整选择范围。
4. 建议所有主机启用 Windows 时间同步，统一时区设置。
5. 调整系统时间后重启相关进程，避免进程内缓存时间与系统时间不一致。

### 7.7 口令无法登录

现象：登录提示“用户名或密码错误”，或修改账号后仍无法登录。

排查：

1. 确认修改的是当前运行目录下的账号文件：
   - 源码构建：`build\config\master\users.json`。
   - 打包主站：`<应用目录>\config\master\users.json`。
   - 单进程基线：运行根目录的 `config\users.json`。
2. 确认 `passwordHash` 格式为 `pbkdf2-sha256$100000$...$...`，四段完整。
3. 使用 `scripts\hash-password.ps1` 重新生成，避免手工拼写错误。
4. 修改后重启主站。账号只在启动时加载。
5. 用户名区分大小写，确认没有多余空格。
6. 如果配置中仍是 `password` 明文，查看控制台迁移提示，建议改为 `passwordHash`。
7. 主站重启后旧会话全部失效，需要重新登录，这是正常行为。

### 7.8 数据库版本或打开失败

现象：主站能启动，但历史曲线、告警查询或报文历史不可用；日志出现 `历史库初始化失败`。

排查：

```powershell
Get-Content build\logs\master\psst.log -Tail 100 | Select-String "数据库|历史库"
Test-Path build\data\master.db
```

处理：

1. `数据库版本 X 高于程序支持的版本 1`：当前程序比数据库旧。升级程序，或恢复旧版本对应的数据备份。
2. `数据库打开失败`：检查文件是否被其他进程占用、目录是否可写、磁盘是否已满。
3. 数据库文件损坏：停止主站，保留损坏文件，从最近备份恢复。
4. 不要同时启动两个主站写同一个数据库。
5. 恢复数据库后启动主站，日志应出现 `数据库结构已升级到版本 1` 或正常打开记录。

### 7.9 缺少 DLL 或程序无法启动

现象：双击 exe 提示缺少 Qt6Core.dll、Qt6HttpServer.dll，或出现 0xc000007b。

处理：

1. 在 `build` 目录重新执行 `windeployqt --no-translations psst-master.exe`，fep 和 sim 同理。
2. 确认使用的是 MinGW 构建，不要与 MSVC 构建的 DLL 混用。
3. 打包目录应包含 Qt 运行库；如果杀毒软件隔离了 DLL，恢复后重新打包。
4. 通过 `run-*.ps1` 启动时脚本会把 `C:\Qt\6.8.3\mingw_64\bin` 加入 `PATH`。Qt 安装在其他路径时，确认本机 DLL 已部署到 exe 同目录。

## 8. 安全加固与巡检清单

### 8.1 安全加固

1. 修改全部默认账号口令，至少覆盖 `admin`、`operator`、`viewer`。
2. 同时维护 `config/master/users.json` 和 `config/users.json`，只改一份会导致不同运行方式仍使用旧口令。
3. 删除配置中的明文 `password` 字段，只保留 `passwordHash`。
4. 主站只在本机使用时，把 `http.host` 改为 `127.0.0.1`。
5. 需要对局域网开放时，用防火墙限制来源网段，不要直接暴露到公网。
6. 远程访问应通过 VPN、专线或带身份认证的反向代理。使用 HTTPS 时同步配置 WebSocket 代理，否则实时推送会被浏览器拦截。
7. 只对外开放主站页面端口。2404、15020、11102、11103、102、18084 应限制在可信网络内。
8. 数据库、备份包、日志和账号文件应设置访问权限，避免普通用户读取。
9. 主站启动日志会打印演示账号提示，生产环境应控制日志访问权限，并按敏感信息处理。
10. 定期检查 `audit` 表中的登录、遥控、遥调和配置修改记录。
11. 定期检查 `THIRD_PARTY_NOTICES.md` 和依赖版本，及时处理第三方组件安全问题。
12. 会话凭据只保存在主站内存中，没有过期时间。人员离岗或怀疑泄露时，重启主站可使全部会话失效。

### 8.2 巡检清单

| 阶段 | 巡检项 | 方法 | 期望结果 |
| --- | --- | --- | --- |
| 启动前 | 端口是否空闲 | `netstat -ano` 或 `Get-NetTCPConnection` | 18080/18081/2404/15020/18084 无异常占用 |
| 启动前 | 运行目录是否正确 | 检查当前工作目录 | 配置、`web/dist`、`data` 指向预期目录 |
| 启动前 | 默认口令是否已修改 | 检查两份 `users.json` | 不存在演示口令，`passwordHash` 完整 |
| 启动前 | 时间与时区 | 对比各主机系统时间 | 时区一致，时间偏差在可接受范围 |
| 启动前 | 磁盘空间 | 查看数据盘剩余空间 | 满足数据库和日志增长需要 |
| 运行中 | 三进程是否存活 | 查看控制台和端口 | sim、fep、master 均正常监听 |
| 运行中 | 104 通道 | 主站“通道配置” | 通道在线，收报文数增长 |
| 运行中 | 采集通道 | 前置机日志 | `ch01`、`ch02`、`ch03` 在线 |
| 运行中 | Web 与推送 | 浏览器和 18081 | 页面可登录，WebSocket 已连接 |
| 运行中 | 告警 | 告警页面和日志 | 无未处理的异常告警堆积 |
| 运行中 | 日志错误 | `Select-String ERROR` | 无持续重复错误 |
| 变更后 | 配置是否持久化 | 检查运行目录 `config` | 修改已落盘且未被构建覆盖 |
| 变更后 | 备份是否可用 | 解压检查备份包 | 包含预期 `data`，可选 `config` |
| 变更后 | 安全边界 | 检查防火墙和监听地址 | 仅开放必要端口和来源 |
| 变更后 | 审计记录 | 检查 `audit` 表 | 关键操作有记录且账号可追溯 |

## 9. 升级与回滚流程

### 9.1 升级前准备

1. 记录当前各进程版本。主站启动日志会打印版本，当前主站为 `2.0.0-m7`，前置机和模拟器为 `2.0.0-m6.1`。
2. 停止 master、fep、sim。
3. 备份运行目录：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\backup.ps1 -Root build -IncludeConfig
```

4. 另外复制 `psst-*.exe`、`web\dist` 和当前配置，确保可以完整回滚。
5. 确认新版本的配置项、端口和数据库结构要求。

### 9.2 升级步骤

1. 保留原运行目录的 `data` 和确认过的 `config`。
2. 替换 `psst-master.exe`、`psst-fep.exe`、`psst-sim.exe`。
3. 替换主站 `web/dist`。前端与后端接口可能同时变化，不建议只升级其中一侧。
4. 合并配置。不要直接用源码模板覆盖生产配置，尤其是：
   - `config/master/users.json`
   - `config/master/channels.json`
   - `config/master/points.csv`
   - `config/master/topology/`
   - `config/fep/channels.json`、`points.csv`、`mapping.csv`
5. 如果通过 `scripts/build-all.ps1` 重新构建，先用备份恢复 `build/config`，因为构建会用仓库 `config` 覆盖它。
6. 按 sim → fep → master 启动。
7. 查看主站日志中的数据库结构版本和静态资源数量。

### 9.3 升级后验证

1. 使用管理员账号登录，确认账号和角色正确。
2. 查看“通道配置”，确认 104 通道在线且收报文增长。
3. 查看总览和主接线，确认实时值刷新。
4. 查看告警和 SOE，确认历史查询可用。
5. 打开实时曲线，查询升级前后的时间段。
6. 打开报文监视器，确认实时报文和历史报文可加载。
7. 打开电网拓扑，确认站点、设备和绑定加载正常。
8. 以操作员账号执行一次预置/取消，避免直接执行真实控制。
9. 检查日志中是否有数据库版本、配置解析或拓扑绑定错误。

### 9.4 回滚步骤

1. 停止 master、fep、sim。
2. 恢复旧版本 exe 和 `web/dist`。
3. 恢复旧版本 `config`，或按旧版本要求合并配置。
4. 如果升级过程中数据库结构已变化，恢复升级前的 `data` 备份：

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\restore.ps1 `
  -BackupFile build\backup\psst-backup-20261213-120000.zip `
  -Root build -IncludeConfig
```

5. 按 sim → fep → master 启动。
6. 验证登录、通道、实时数据、历史查询和拓扑。
7. 回滚后保留故障版本的日志和数据库副本，便于后续分析。

### 9.5 升级回滚注意事项

- 不允许旧程序直接打开新版本数据库。结构版本高于程序支持版本时，主站会记录错误并跳过历史库初始化。
- 只回滚 exe 而不回滚 `web/dist`，可能出现接口不匹配。
- 只回滚程序而不回滚配置，可能因新增或删除配置项导致启动失败。
- 备份包不包含 exe 和 `web/dist`，完整回滚必须单独保留程序产物。
- 升级和回滚后都应重新执行第 8 章的巡检清单。
