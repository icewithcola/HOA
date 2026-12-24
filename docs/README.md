# HOA 文档导航

本目录存放操作指南、构建工作流、协议参考与诊断记录。首次构建从[构建指南](BUILD.md)开始；已有 APK、想在设备上运行或检查 HAP 时，从[实机指南](AI_CONTROL.md)开始。

## 构建与运行时

| 文档 | 范围 |
| --- | --- |
| [构建指南](BUILD.md) | 宿主机工具链（Java、Android SDK/NDK）、分步编译与常见增量工作流 |
| [Docker 构建](docker-build.md) | `hoa-builder:ubuntu22` 容器内增量编译、签名校验、单测与安装 |
| [ArkUI-X 补丁记录](ARKUI-X_PATCHES.md) | 历史 `weekly_20260518` 移植补丁说明（现已合入 `arkui-x/`） |
| [JSVM 兼容层](JSVM.md) | QuickJS 适配层调用路径、主机/ARM64 回归测试与缺口清单 |

## 实机操作与接口

| 文档 | 范围 |
| --- | --- |
| [实机指南](AI_CONTROL.md) | 跨 Skill 端到端流程：设备选择、端口转发、部署验证、临时覆盖与排错 |
| [控制协议](control-protocol.md) | 端口 `8711` HTTP/1.1 REST 总览，以及传感器 / 振动 / HiLog 接口与 SHM 架构 |
| [调试协议](debug-control-protocol.md) | 端口 `8711` 组件树与截图接口、响应结构与 `:hapN` 代理架构 |

各 CLI 工具的完整子命令说明位于 [`.agents/skills/`](../.agents/skills/)：
[hoa-hap-control](../.agents/skills/hoa-hap-control/SKILL.md) ·
[hoa-debug-control](../.agents/skills/hoa-debug-control/SKILL.md) ·
[hoa-deviceinfo-control](../.agents/skills/hoa-deviceinfo-control/SKILL.md) ·
[hoa-control](../.agents/skills/hoa-control/SKILL.md) ·
[hoa-native-hook](../.agents/skills/hoa-native-hook/SKILL.md)。

## 诊断与复验

| 文档 | 范围 |
| --- | --- |
| [运行时复验清单](RUNTIME_CHECKS.md) | 文本渲染、窗口切换与进程稳定性的检查项 |
| [诊断工具](DEBUG_TOOLING.md) | `HOA-TEXT` / COLR v1 自测、单 `.so` 热替换、Debug 通道与 `HOA-WIN` 窗口方向排查 |

更多开发资料见[开发任务指南](../agents/README.md)和[技术文档索引](../agents/SUMMARY.md)。
