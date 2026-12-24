# HOA 技术文档索引

> **目录分工**：`agents/` 存放深入原理分析、适配专题与历史快照（共 34 篇 Markdown）；[`docs/`](../docs/README.md) 存放构建流程、补丁记录与控制协议等操作指南；[`.agents/skills/`](../.agents/skills/) 存放可独立运行的实机操控 Skill 及其 `*_ctl.py` 脚本。

| 任务 | 入口 |
|---|---|
| 开始开发 | [项目概述](../README.md) · [开发约束](../AGENTS.md) · [任务指南](README.md) · [运行时架构](../AGENTS.md#architecture) |
| 构建与同步 | [本地构建](../docs/BUILD.md) · [Docker](../docs/docker-build.md) · [ArkUI-X Diff 目录](../docs/ARKUI-X_PATCHES.md) |
| 原生 JavaScript | [JSVM 与 QuickJS](../docs/JSVM.md) — 接口覆盖、回归测试、开发清单 |
| 设备控制 | [AI 操控 HOA 实机指南](../docs/AI_CONTROL.md) · [控制协议](../docs/control-protocol.md) · [组件树与截图](../docs/debug-control-protocol.md) |

下列专题解释实现原理和排障方法。**覆盖率分析与早期调研文档保留其采样时间**，具体接口、源码位置、工具链及构建参数以当前仓库为准。

## 当前开发与适配专题

- [`README.md`](README.md) — AI 开发任务指南（6 类场景路由与核心不变量）
- [`SUMMARY.md`](SUMMARY.md) — 本索引（覆盖 `agents/` 全部 34 篇文档）
- [`pure-abc-module-build.md`](pure-abc-module-build.md) — Pure-ABC 模块构建与 `common_abc_plugins` 登记流程及扁平 `export default` 规范
- [`hms-hds-stub.md`](hms-hds-stub.md) — HDS Stub 方案：嵌入式 ABC（10 模块）、`ReplaceModuleThroughFeature` 重定向与 `ViewV2` 实现规范
- [`ets-to-js.md`](ets-to-js.md) — ETS → JS 转译模式对照（`ViewPU`、`SynchedProperty*`、`observeComponentCreation2` 等）
- [`native-so-compat.md`](native-so-compat.md) — `libb.so`（musl ABI bridge）架构、`gettid()` 映射、`malloc_bridge` TLS-swap、`signal_bridge` 与构建策略
- [`native-so-compat-analysis.md`](native-so-compat-analysis.md) — bionic 与 musl 源码交叉验证（`tpidr_el0`、`struct pthread` 偏移、scudo TLS slot 等）
- [`harmonyos-ndk-api.md`](harmonyos-ndk-api.md) — HarmonyOS 6.x NDK native C/C++ API 全景（OHOS 97 域 + HMS 20 域）与当前实现入口

## ArkUI-X / OHOS 运行时原理（深度参考）

### 核心不兼容点与模块路由

- [`srcEntry-to-entrypoint-chain.md`](srcEntry-to-entrypoint-chain.md) — `srcEntry → entryPoint` 逐行源码追踪、record 名双维度差异（`bundleName` + `src/main/`）
- [`abc-path-routing.md`](abc-path-routing.md) — `ParseAbcPathAndOhmUrl` 三路分支路由与 `GetOutEntryPoint` 平台差异
- [`module-record-mismatch.md`](module-record-mismatch.md) — OHOS HAP 与 ArkUI-X 的 ABC record 命名差异及 `AdaptOldIsaRecord` 误截断根因（含早期 `Plan A` 否决分析）
- [`why-patch-needed.md`](why-patch-needed.md) — 代码相同但运行时条件不同的根因论证（与不改源码方案权衡）

### 脚本加载、EcmaVM 与 ABC 字节码

- [`arkui-x-script-loading.md`](arkui-x-script-loading.md) — ArkUI-X 6 层加载调用链、`RunScriptBuffer` 路径与早期 `Plan A` 失败分析
- [`ohos-script-loading.md`](ohos-script-loading.md) — OpenHarmony 原生 8 阶段加载流程与双路径分流（OhmUrl vs 文件路径）
- [`ohos-hap-boot-flow.md`](ohos-hap-boot-flow.md) — OHOS 原生启动全流程（`AppSpawn` → `MainThread` → `JsRuntime` → `JsUIAbility`）
- [`bundle-vs-esmodule.md`](bundle-vs-esmodule.md) — Bundle vs ES Module 双模式决策链与行为差异
- [`ecmavm-creation.md`](ecmavm-creation.md) — `EcmaVM` 创建、配置项与预加载机制
- [`abc-bytecode-format.md`](abc-bytecode-format.md) — PANDA `.abc` 二进制格式、`es2panda` 编译管线与跨平台执行条件
- [`ohos-build-pipeline.md`](ohos-build-pipeline.md) — HAP 编译流水线（源码 → `.abc`、`module.json5`、`record` 命名规则）

### ArkUI-X Android 架构、JNI 与渲染

- [`jni-bridge-analysis.md`](jni-bridge-analysis.md) — 两个 JNI 桥接渠道、`LoadModule`/`DispatchOnCreate` 与 `instanceName` 格式
- [`arkui-x-android-init.md`](arkui-x-android-init.md) — `Activity.onCreate()` 到首帧渲染的 8 阶段初始化序列
- [`stage-model-architecture.md`](stage-model-architecture.md) — Stage 模型架构、单引擎共享设计、Context 与 Android 映射关系
- [`platform-abstraction-layer.md`](platform-abstraction-layer.md) — 7 个平台抽象层（Asset/路径/窗口/文件系统/进程/路由/系统模块）差异
- [`arkui-rendering-android.md`](arkui-rendering-android.md) — Virtual Rosen Window、`SurfaceView`/Skia 渲染管线与 `UIContent`
- [`hap-resource-integration.md`](hap-resource-integration.md) — `HapParser` + minizip 读取、`ReadRawFileFromHap` 与 `resources.index` 流程
- [`arkui-x-build-system.md`](arkui-x-build-system.md) — ArkUI-X GN 构建体系、平台动态发现机制与分层原则

### NAPI 模块与符号可见性

- [`napi-module-resolution.md`](napi-module-resolution.md) — `@ohos:`/`@bundle:`/`@native:`/`@app:` 模块前缀解析与 `NativeModuleManager`
- [`napi-module-registration.md`](napi-module-registration.md) — 早期调研：静态注册/动态加载、Android 路径规则与三种 stub 注入方式
- [`symbol-visibility-control.md`](symbol-visibility-control.md) — linker version script（`.map`）符号可见性控制与 `dlsym` 不可见根因（含早期 `Plan A` 分析）

## 历史覆盖率快照（采样日期较早，以当前源码为准）

- [`api-coverage.md`](api-coverage.md) — 2026-05-23/06-07 快照：对照 OHOS SDK API 22（619 个声明）的早期支持与缺失分析
- [`hms-api-coverage.md`](hms-api-coverage.md) — 2026-06-10 快照：对照 HMS SDK（174 个声明）的早期覆盖分析与 stub 优先级
- [`sample-in-harmonyos-analysis.md`](sample-in-harmonyos-analysis.md) — 2026-06-11 快照：官方「HarmonyOS 代码工坊」App 的 30+ `@kit.*` API 支持分析

## 历史归档与构建快照

- [`PROGRESS.md`](PROGRESS.md) — 2026 年 5–6 月早期里程碑与排障记录（白屏、WebView、原生库加载与 HDS 适配案例）
- [`libarkui-android-contents.md`](libarkui-android-contents.md) — 早期 `libarkui_android.so` GN 依赖树快照

## 实机操作 Skills（`.agents/skills/`）

- [`.agents/skills/hoa-hap-control/SKILL.md`](../.agents/skills/hoa-hap-control/SKILL.md)（8711：HAP 上传/安装/启动/槽位/卸载，[`hap_ctl.py`](../.agents/skills/hoa-hap-control/scripts/hap_ctl.py)）
- [`.agents/skills/hoa-debug-control/SKILL.md`](../.agents/skills/hoa-debug-control/SKILL.md)（8711：ArkUI FrameNode 组件树与截图，[`debug_ctl.py`](../.agents/skills/hoa-debug-control/scripts/debug_ctl.py)）
- [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](../.agents/skills/hoa-deviceinfo-control/SKILL.md)（8711：DeviceInfo SHM 动态覆写，[`deviceinfo_ctl.py`](../.agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py)）
- [`.agents/skills/hoa-control/SKILL.md`](../.agents/skills/hoa-control/SKILL.md)（8711：虚拟传感器/振动/HiLog 隐私开关，[`sensor_ctl.py`](../.agents/skills/hoa-control/scripts/sensor_ctl.py) · [`vibrator_ctl.py`](../.agents/skills/hoa-control/scripts/vibrator_ctl.py) · [`log_ctl.py`](../.agents/skills/hoa-control/scripts/log_ctl.py)）
- [`.agents/skills/hoa-native-hook/SKILL.md`](../.agents/skills/hoa-native-hook/SKILL.md)（运行时 inline hook HAP 原生 .so 函数入口，[`hook_ctl.py`](../.agents/skills/hoa-native-hook/scripts/hook_ctl.py)）
