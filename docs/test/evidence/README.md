# 测试证据目录

本目录用于归档 M1–M7 的原始测试证据。当前仓库尚未包含历史联调日志、报文抓包与截图，`docs/test/m1-m7-acceptance.md` 为验收记录整理。

建议按里程碑建立子目录，并统一命名：

```text
docs/test/evidence/
├─ m1-build/
│  ├─ build.log
│  └─ cmake-version.txt
├─ m2-iec104/
│  ├─ fep.log
│  └─ 104-total-interrogation.pcap
├─ m3-control/
│  ├─ fep.log
│  └─ control-flow.txt
├─ m4-master/
│  ├─ master.log
│  └─ api-smoke.txt
├─ m5-simulator/
│  ├─ sim.log
│  └─ modbus-mms-private.pcap
├─ m6-integration/
│  └─ integration.log
└─ m7-topology/
   ├─ master.log
   └─ topology-state.txt
```

归档内容建议：

- 构建日志（CMake 配置、编译、windeployqt 输出）
- 进程启动日志（`logs/master`、`logs/fep`、`logs/sim`）
- 104 / Modbus / 私有帧抓包文件
- HTTP 接口调用记录与 WebSocket 事件样例
- 关键页面截图
- 构建产物 SHA-256 校验值

注意：证据中不得包含真实环境凭据、个人信息或未脱敏的业务数据。
