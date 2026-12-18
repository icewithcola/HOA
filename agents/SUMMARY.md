# HOA `agents/` 技术文档全景索引

> **AI 开发主入口请优先阅读** [`README.md`](README.md)（任务场景路由、基线校准与开发约束）及根目录 [`CLAUDE.md`](../CLAUDE.md)。  
> 本索引汇总 `agents/` 下全部 **39 篇** 文档，按专题归类并标注当前参考价值。

---

## 一、核心原则与文档时效说明

1. **实时架构与构建状态以当前源码及 [`../CLAUDE.md`](../CLAUDE.md) 为准**：仓库已演进为 Monorepo（`app/` + `arkui-x/`），包含完整的 `ohos_compat`、`napi_shims`（纯 C 与 Kotlin JSON-RPC bridge）、多种 NDK 桥接库、`libb.so`（musl ABI bridge）、10 进程槽位（`:hap0`–`:hap9`）及 `8710` HDC 与 `8711` Ktor REST 控制接口。
2. **区分原理与历史快照**：
   - `[现行导向]` / `[现行原理]` / `[专题指南]`：对 ArkCompiler、ArkUI-X、Stage 模型、ViewV2/Pure-ABC、musl ABI 的机制解析与实施模式长期有效。
   - `[覆盖率基线]`：基于特定时间点 SDK 盘点，开发前需先核对 [`../app/CMakeLists.txt`](../app/CMakeLists.txt) 与 `arkui-x/plugins/` 最新实现。
   - `[历史方案]`：2026-05 至 2026-06 阶段性调研与排障日志，保留用于追溯设计决策原因。

---

## 二、全量文档索引（共 39 篇）

### 1. 导向、规划与演进记录

- [`README.md`](README.md) `[现行导向]` — **AI 开发导向与知识库指南**（当前基线校准、开发黄金法则、6 大任务场景路由、全量导航）
- [`SUMMARY.md`](SUMMARY.md) `[现行导向]` — 本文件，`agents/` 全量技术文档分类索引
- [`PROGRESS.md`](PROGRESS.md) `[历史方案]` — 2026-05 至 2026-06-13 项目演进里程碑与典型疑难问题排障记录
- [`PLAN.md`](PLAN.md) `[历史方案]` — 早期总体技术方案、双维度 record 阻塞点分析、Plan A/B 对比
- [`technical-plan.md`](technical-plan.md) `[历史方案]` — 早期完整技术方案与 6 阶段落地规划

### 2. 核心不兼容点与模块路由

- [`srcEntry-to-entrypoint-chain.md`](srcEntry-to-entrypoint-chain.md) `[现行原理]` — `srcEntry → entryPoint` 逐行源码追踪、record 名双维度差异（`bundleName` + `src/main/`）
- [`abc-path-routing.md`](abc-path-routing.md) `[现行原理]` — `ParseAbcPathAndOhmUrl` 三路分支路由与 `GetOutEntryPoint` 平台差异
- [`module-record-mismatch.md`](module-record-mismatch.md) `[现行原理]` — OHOS HAP 与 ArkUI-X 的 ABC record 命名差异及 `AdaptOldIsaRecord` 误截断根因
- [`why-patch-needed.md`](why-patch-needed.md) `[现行原理]` — 代码相同但运行时条件不同的根因论证（与不改源码方案权衡）

### 3. 脚本加载、EcmaVM 与 ABC 字节码

- [`arkui-x-script-loading.md`](arkui-x-script-loading.md) `[现行原理]` — ArkUI-X 6 层加载调用链、`RunScriptBuffer` 路径与 Plan A 失败分析
- [`ohos-script-loading.md`](ohos-script-loading.md) `[现行原理]` — OpenHarmony 原生 8 阶段加载流程与双路径分流（OhmUrl vs 文件路径）
- [`ohos-hap-boot-flow.md`](ohos-hap-boot-flow.md) `[现行原理]` — OHOS 原生启动全流程（`AppSpawn` → `MainThread` → `JsRuntime` → `JsUIAbility`）
- [`bundle-vs-esmodule.md`](bundle-vs-esmodule.md) `[现行原理]` — Bundle vs ES Module 双模式决策链与行为差异
- [`ecmavm-creation.md`](ecmavm-creation.md) `[现行原理]` — `EcmaVM` 创建、配置项与预加载机制
- [`abc-bytecode-format.md`](abc-bytecode-format.md) `[现行原理]` — PANDA `.abc` 二进制格式、`es2panda` 编译管线与跨平台执行条件
- [`ohos-build-pipeline.md`](ohos-build-pipeline.md) `[现行原理]` — HAP 编译流水线（源码 → `.abc`、`module.json5`、`record` 命名规则）

### 4. ArkUI-X Android 架构、JNI 与渲染

- [`jni-bridge-analysis.md`](jni-bridge-analysis.md) `[现行原理]` — 两个 JNI 桥接渠道、`LoadModule`/`DispatchOnCreate` 与 `instanceName` 格式
- [`arkui-x-android-init.md`](arkui-x-android-init.md) `[现行原理]` — `Activity.onCreate()` 到首帧渲染的 8 阶段初始化序列
- [`stage-model-architecture.md`](stage-model-architecture.md) `[现行原理]` — Stage 模型架构、单引擎共享设计、Context 与 Android 映射关系
- [`platform-abstraction-layer.md`](platform-abstraction-layer.md) `[现行原理]` — 7 个平台抽象层（Asset/路径/窗口/文件系统/进程/路由/系统模块）差异
- [`arkui-rendering-android.md`](arkui-rendering-android.md) `[现行原理]` — Virtual Rosen Window、`SurfaceView`/Skia 渲染管线与 `UIContent`
- [`hap-resource-integration.md`](hap-resource-integration.md) `[现行原理]` — `HapParser` + minizip 读取、`ReadRawFileFromHap` 与 `resources.index` 流程
- [`arkui-x-build-system.md`](arkui-x-build-system.md) `[现行原理]` — ArkUI-X GN 构建体系、平台动态发现机制与分层原则

### 5. ArkTS / NAPI / HMS Stub 开发专题

- [`napi-module-resolution.md`](napi-module-resolution.md) `[现行原理]` — `@ohos:`/`@bundle:`/`@native:`/`@app:` 模块前缀解析与 `NativeModuleManager`
- [`napi-module-registration.md`](napi-module-registration.md) `[专题指南]` — 静态注册/动态加载、Android 路径规则与三种 stub 注入方式
- [`symbol-visibility-control.md`](symbol-visibility-control.md) `[现行原理]` — linker version script（`.map`）符号可见性控制与 `dlsym` 不可见根因
- [`pure-abc-module-build.md`](pure-abc-module-build.md) `[专题指南]` — Pure-ABC 模块融入 `plugins/` + GN `ohos_abc` 全流程及扁平 `export default` 规范
- [`hms-hds-stub.md`](hms-hds-stub.md) `[专题指南]` — HDS Stub 方案：嵌入式 ABC、`ReplaceModuleThroughFeature` 重定向与 `ViewV2` 实现规范
- [`ets-to-js.md`](ets-to-js.md) `[专题指南]` — ETS → JS 转译模式对照（`ViewPU`、`SynchedProperty*`、`observeComponentCreation2` 等）

### 6. Native `.so` 与 NDK 兼容性

- [`native-so-compat.md`](native-so-compat.md) `[专题指南]` — `libb.so`（musl ABI bridge）架构、`gettid()` 映射、`malloc_bridge` TLS-swap、`signal_bridge` 与构建策略
- [`native-so-compat-analysis.md`](native-so-compat-analysis.md) `[专题指南]` — bionic 与 musl 源码交叉验证（`tpidr_el0`、`struct pthread` 偏移、scudo TLS slot 等）
- [`harmonyos-ndk-api.md`](harmonyos-ndk-api.md) `[覆盖率基线]` — HarmonyOS 6.x NDK native C/C++ API 全景（OHOS 97 域 + HMS 20 域）

### 7. API 覆盖率盘点

- [`api-coverage.md`](api-coverage.md) `[覆盖率基线]` — 对照 OHOS SDK API 22（619 个声明）的 ArkUI-X 支持与缺失分析（P0/P1/P2）
- [`hms-api-coverage.md`](hms-api-coverage.md) `[覆盖率基线]` — 对照 HMS SDK（174 个声明）的覆盖分析与 stub 优先级分类
- [`sample-in-harmonyos-analysis.md`](sample-in-harmonyos-analysis.md) `[覆盖率基线]` — 官方「HarmonyOS 代码工坊」App 的 30+ `@kit.*` API 支持分析

### 8. 早期样本与可行性调研

- [`arkui-x-android-build.md`](arkui-x-android-build.md) `[历史方案]` — 标准 ArkUI-X APK 结构、`libarkui_android.so` 构建与导出符号分析
- [`libarkui-android-contents.md`](libarkui-android-contents.md) `[历史方案]` — `libarkui_android.so` 依赖树、模块拆解与符号可见性分析
- [`information-gap-analysis.md`](information-gap-analysis.md) `[历史方案]` — 早期 8 项源码交叉验证结论与 6 项信息缺口追踪
- [`test-hap-analysis.md`](test-hap-analysis.md) `[历史方案]` — 初始测试 HAP 样本（`entry-default-unsigned.hap`）结构与依赖分析

---

## 三、关联文档与实机 Skills

- **仓库根级指引**：[`../AGENTS.md`](../AGENTS.md)、[`../CLAUDE.md`](../CLAUDE.md)、[`../README.md`](../README.md)
- **构建与补丁文档**：[`../docs/BUILD.md`](../docs/BUILD.md)、[`../docs/docker-build.md`](../docs/docker-build.md)、[`../docs/ARKUI-X_PATCHES.md`](../docs/ARKUI-X_PATCHES.md)
- **调试与控制协议**：[`../docs/control-protocol.md`](../docs/control-protocol.md)、[`../docs/debug-control-protocol.md`](../docs/debug-control-protocol.md)
- **AI 实机操作 Skills**：
  - [`.agents/skills/hoa-hap-control/SKILL.md`](../.agents/skills/hoa-hap-control/SKILL.md)（8711：HAP 上传/安装/启动/槽位/卸载）
  - [`.agents/skills/hoa-debug-control/SKILL.md`](../.agents/skills/hoa-debug-control/SKILL.md)（8711：ArkUI FrameNode 组件树与截图）
  - [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](../.agents/skills/hoa-deviceinfo-control/SKILL.md)（8711：DeviceInfo SHM 动态覆写）
  - [`.agents/skills/hoa-control/SKILL.md`](../.agents/skills/hoa-control/SKILL.md)（8711：虚拟传感器/振动/HiLog 隐私开关）
  - [`.agents/skills/hoa-native-hook/SKILL.md`](../.agents/skills/hoa-native-hook/SKILL.md)（运行时 inline hook HAP 原生 .so 函数入口，`scripts/hook_ctl.py`）
