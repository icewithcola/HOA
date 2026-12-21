# HOA 文档导航

首次构建从[构建指南](BUILD.md)开始。已有可用的 APK，想在设备上运行 HAP，可直接看[实机指南](AI_CONTROL.md)。

## 构建与运行时

| 任务 | 文档 |
| --- | --- |
| 准备 Java、Android SDK 和 NDK，编译 APK，排查构建错误 | [构建指南](BUILD.md) |
| 在容器中增量编译 ArkUI-X 并同步产物 | [Docker 构建](docker-build.md) |
| 核对 ArkUI-X 各仓库的移植改动 | [ArkUI-X 补丁记录](ARKUI-X_PATCHES.md) |
| 追踪 JSVM 调用路径，验证 QuickJS 兼容范围 | [JSVM 兼容层](JSVM.md) |

## 实机操作与接口

- [实机指南](AI_CONTROL.md)介绍设备选择、端口转发、HAP 部署和页面验证。
- [控制协议](control-protocol.md)列出传感器标识、HTTP 接口和响应格式。
- [调试协议](debug-control-protocol.md)详解如何定位 HAP 进程、读取组件树和获取截图。

## 诊断与复验

- [运行时复验清单](RUNTIME_CHECKS.md)列出文本渲染、窗口切换和进程稳定性的检查方法。
- [诊断工具](DEBUG_TOOLING.md)介绍文本日志、原生库替换和窗口事件排查。

更多开发资料见[开发任务指南](../agents/README.md)和[技术文档索引](../agents/SUMMARY.md)。
