# AGENTS.md — HOA (Harmony on Android) AI 开发入口

本文件为在本仓库工作的 AI Agent 提供导航入口与核心开发约束。

## 文档导航

- **实时架构、构建命令与已知问题**：[`CLAUDE.md`](CLAUDE.md)
- **AI 开发任务路由与知识库总指南**：[`agents/README.md`](agents/README.md)（强烈建议先读，包含真实基线校准、6 类开发场景与验证步骤）
- **全量技术文档目录**：[`agents/SUMMARY.md`](agents/SUMMARY.md)
- **ArkUI-X 补丁与构建文档**：[`docs/ARKUI-X_PATCHES.md`](docs/ARKUI-X_PATCHES.md)、[`docs/BUILD.md`](docs/BUILD.md)、[`docs/docker-build.md`](docs/docker-build.md)

## 实机操控与验证 Skills（`.agents/skills/`）

实机任务先看 [AI 操控 HOA 实机指南](docs/AI_CONTROL.md)。先确认设备、包名和前台槽位，再执行操作并验证页面结果。

当需要连接 Android 真机/模拟器进行 HAP 安装、调试或验证时，先阅读对应 `SKILL.md`：

| Skill | 端口 | 用途 | 文档 |
|-------|------|------|------|
| `hoa-hap-control` | `8711` | 上传/安装/启动/重启/停止/卸载 HAP 及查看 `:hap0`–`:hap9` 槽位 | [`.agents/skills/hoa-hap-control/SKILL.md`](.agents/skills/hoa-hap-control/SKILL.md) |
| `hoa-debug-control` | `8711` | Dump ArkUI `FrameNode` 组件树与 `PixelCopy` 截图（替代 `uiautomator dump`） | [`.agents/skills/hoa-debug-control/SKILL.md`](.agents/skills/hoa-debug-control/SKILL.md) |
| `hoa-deviceinfo-control` | `8711` | 通过 SHM 动态覆写/查询/重置 OpenHarmony `DeviceInfo` 字段 | [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](.agents/skills/hoa-deviceinfo-control/SKILL.md) |
| `hoa-control` | `8711` | 虚拟传感器（加速度/陀螺仪/方向）、振动事件与 HiLog 隐私参数开关 | [`.agents/skills/hoa-control/SKILL.md`](.agents/skills/hoa-control/SKILL.md) |
| `hoa-native-hook` | —（adb / logcat） | 运行时 inline hook HAP 原生 `.so` 函数入口，观察 AArch64 参数寄存器；控制文件 `files/hoa_hooks.txt`，日志 tag `HOA-HOOK` | [`.agents/skills/hoa-native-hook/SKILL.md`](.agents/skills/hoa-native-hook/SKILL.md) |

## 核心开发约束

1. **Code-First 校对**：`agents/` 下多数调研文档写于早期（2026-05/06），实现细节（如 `app/CMakeLists.txt` 的 50+ 原生库、`app/src/main/cpp/napi_shims/`、`ohos_compat.c`、`ProcessSlotManager.MAX_SLOTS = 10`、`c++_static` STL）以当前源码和 `CLAUDE.md` 为准。
2. **三套编译链隔离**：
   - `libb.so`（[`app/src/main/cpp/Makefile.musl_bridge`](app/src/main/cpp/Makefile.musl_bridge)）：NDK 28+ (`$ANDROID_NDK_HOME`)，`-nostdlib`。
   - APK 原生层（[`app/CMakeLists.txt`](app/CMakeLists.txt)）：Gradle + NDK 21.3.6528147 + `-DANDROID_STL=c++_static`。
   - `arkui-x/`：GN + Ninja（`arkui-x/build.sh`），经 [`scripts/sync_arkui_x.sh`](scripts/sync_arkui_x.sh) 同步产物。
3. **验证要求**：修改 Kotlin/Java 或 C/C++ 后运行 `./gradlew testDebugUnitTest`（及相应的 host C 测试 [`app/src/test/cpp/`](app/src/test/cpp/)），涉及运行时加载顺序或 UI 渲染的改动需在设备端实际验证。
