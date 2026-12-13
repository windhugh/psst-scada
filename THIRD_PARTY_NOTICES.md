# 第三方组件许可说明

本项目自身代码以 [MIT License](LICENSE) 发布。以下第三方组件仍受其各自许可证约束，分发时请一并保留对应许可声明。

## 运行时依赖

| 组件 | 版本 | 许可证 | 说明 |
|---|---|---|---|
| Qt（Core / Network / Sql / HttpServer / WebSockets） | 6.8.x | LGPL-3.0 或商业许可 | 动态链接使用；如静态链接或修改 Qt 源码，需遵循 LGPL-3.0 或购买商业许可 |
| Vue | 3.5.x | MIT | 前端框架 |
| Vue Router | 4.5.x | MIT | 前端路由 |
| Element Plus | 2.9.x | MIT | UI 组件库 |
| @element-plus/icons-vue | 2.3.x | MIT | 图标库 |
| ECharts | 5.6.x | Apache-2.0 | 图表库 |

## 构建与开发依赖

| 组件 | 许可证 | 说明 |
|---|---|---|
| CMake | BSD-3-Clause | 构建系统 |
| Ninja | Apache-2.0 | 构建工具 |
| MinGW-w64 | 多种开源许可（GCC Runtime Library Exception 等） | Windows 编译器与运行库 |
| Node.js / npm | MIT 等 | 前端工具链 |
| Vite | MIT | 前端构建工具 |

## Qt 合规提示

- 发布包通过 `windeployqt` 动态部署 Qt 运行库，属于动态链接方式。
- 分发时请保留 Qt 的 LGPL 声明与许可证文本，并允许最终用户替换 Qt 库。
- 若需静态链接 Qt 或修改 Qt 源码，请评估 LGPL-3.0 义务或改用 Qt 商业许可。
- 本项目未修改 Qt 源码。

## 许可文本获取

- Qt：<https://www.qt.io/licensing/open-source-lgpl-obligations>
- Vue：<https://github.com/vuejs/core/blob/main/LICENSE>
- Element Plus：<https://github.com/element-plus/element-plus/blob/dev/LICENSE>
- ECharts：<https://github.com/apache/echarts/blob/master/LICENSE>
- Vite：<https://github.com/vitejs/vite/blob/main/LICENSE>

> 本文件不构成法律意见，正式对外分发前请由合规人员复核。
