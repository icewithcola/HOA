# HOA AI 开发导向与技术知识库指南

> **给 AI 开发者的入口文档**：本文件将 `agents/` 目录下的 39 篇技术调研、架构设计与适配记录整理为可执行的开发导向。  
> **实时基线请先读** [`../CLAUDE.md`](../CLAUDE.md) 与 [`../AGENTS.md`](../AGENTS.md)；**实机操控能力见** [`.agents/skills/`](../.agents/skills/)。

---

## 一、先校对真实基线：如何正确使用 `agents/` 知识库

`agents/` 中的大部分深度文档写于项目早期（2026-05 至 2026-06-13），随后代码库经历了持续演进（至当前 Monorepo 结构与大量 NDK/NAPI 桥接实现）。**AI 在开始修改代码前，必须区分「不变的底层原理」与「已演进的代码现状」**：

| 维度 | 早期文档中的描述（`PLAN.md` / `PROGRESS.md` 等） | 当前代码库真实基线（以源码为准） |
|------|-----------------------------------------------|----------------------------------|
| 仓库结构 | 多仓库 + `repo` manifest（`hoa-6.1` / `weekly_20260518`） | **Monorepo**：Android 宿主 `app/` 与裁剪版 ArkUI-X `arkui-x/` 同库管理 |
| APK C++ 层 | 仅 3 个 stub `.so`（`ace_napi.z` / `hilog_ndk.z` / `ohaudio`） | **`app/CMakeLists.txt` 构建 ~50+ 目标**：`ohos_compat`（[`scripts/gen_ohos_compat.py`](../scripts/gen_ohos_compat.py) 生成 trampoline + 本地实现）+ 17 个空 SONAME stub + 12 个纯 C NAPI shim + `hoa_platform_bridge` 与 11 个 Kotlin JSON-RPC NAPI shim + `ohaudio`/`rawfile.z`/`bundle_ndk.z`/`ohsensor`/`ohvibrator.z`/`native_window`/`native_image`/`native_drawing`/`native_display_manager`/`pixelmap_ndk.z`/`ohcrypto`/`ffrt.z`/`jsvm`/`avplayer`/`hoa_debug` 等 |
| STL 配置 | `ANDROID_STL=c++_shared` | [`app/build.gradle.kts`](../app/build.gradle.kts) 使用 `-DANDROID_STL=c++_static` |
| 进程槽位 | 5 个槽位 | [`ProcessSlotManager.kt`](../app/src/main/java/app/hackeris/hoa/ProcessSlotManager.kt) 中 `MAX_SLOTS = 10`（`:hap0`–`:hap9`） |
| 控制与调试通道 | 仅 HDC (`8710`) | `8710` HDC、`8711` 传感器/振动/HiLog 隐私开关、`8712` HAP 生命周期、`8713` DeviceInfo SHM、`8714` ArkUI 树与截图 |
| 单测体系 | 无专门说明 | Kotlin 单测 [`app/src/test/java/`](../app/src/test/java/) + Host C 单测 [`app/src/test/cpp/`](../app/src/test/cpp/) |

**Code-First 原则**：`agents/` 用来解释「**为什么这样设计**」「**OHOS / ArkUI-X 内部调用链是什么**」「**有哪些踩坑经验**」；具体的函数签名、行号、CMake 目标和开关状态，一律用搜索/读源码确认当前仓库实现。

---

## 二、AI 开发黄金法则（不可违背的约束）

1. **三套编译链严格隔离，禁止混用**
   - `libb.so`（musl ABI bridge）：[`app/src/main/cpp/Makefile.musl_bridge`](../app/src/main/cpp/Makefile.musl_bridge)，使用 **NDK 28+**（`$ANDROID_NDK_HOME`），`-nostdlib`，musl 源文件编译时 musl 头文件必须在 NDK sysroot 之前，bridge 源文件禁止引入 musl 内部头文件。
   - APK 原生库（`ohos_compat` / NAPI shims / NDK bridges）：[`app/CMakeLists.txt`](../app/CMakeLists.txt)，由 Gradle 使用 **NDK 21.3.6528147** + `c++_static` 构建。
   - `arkui-x/` 引擎与插件：GN + Ninja（`arkui-x/build.sh`），产物经 [`scripts/sync_arkui_x.sh`](../scripts/sync_arkui_x.sh) 同步到 `app/src/main/jniLibs/arm64-v8a/`、`app/libs/`、`app/src/main/assets/sys/`。
2. **动态库加载顺序与 `RTLD_GLOBAL`**
   - [`HoaApplication.kt`](../app/src/main/java/app/hackeris/hoa/HoaApplication.kt) 的 `:hap*` 进程启动时：**必须先加载 `libb.so`**，再加载 `libarkui_android.so`，随后按序加载 HMS/ArkUI stub 与 NDK bridge；需要向后续 `dlopen` 的 HAP 闭源 `.so` 暴露符号的库，必须通过 `loadLibraryGlobalFirst` 或 `globalLibs` 以 `RTLD_GLOBAL` 提升到 linker namespace（bionic 对首次 `RTLD_LOCAL` 打开的库不会二次提升为 `RTLD_GLOBAL`）。
   - 主进程不做 ArkUI-X 初始化（节省 ~79MB `libarkui_android.so` 内存），仅在后台预热 `libb.so` 与 `DeviceInfoControlServer`。
3. **OHOS HAP 路径与 Record 名不变量**
   - HAP 解压目录为 `filesDir/hap/<bundleName>.<moduleName>/`，规范模块键由 `SplicingModuleName` 生成（`MAX_MODULE_NAME` 已从 31 扩至 255）。
   - `setOhosHapMode(true)` 激活 ETS VM 的 OHOS 兼容路由；SDK 5.0（`&.../src/main/ets/...`）与 SDK 6.0（`bundleName/entry/ets/...`）双格式通过 `isOhosSdk6Format_` 自动区分并回退，不要破坏其中任一条路径。
4. **手写 JS Stub / Pure-ABC 规范**
   - Pure-ABC 必须使用**扁平化 `export default { ... }`**，禁止只用 named `export function/class`（`GetExportObjectFromBuffer("default")` 会拿到 `undefined`，表现为静默 `FAIL: {}`）。
   - 组件基类必须严格匹配 SDK 声明：`@Component` → `extends ViewPU`，`@ComponentV2` → `extends ViewV2`（参见 [`hms-hds-stub.md`](hms-hds-stub.md) 与 [`ets-to-js.md`](ets-to-js.md)）。
   - `ViewV2` 的 `observeComponentCreation2` 回调内必须直接读取 `this.xxx`，不可用外部局部变量闭包捕获。
   - 新增 GN `ohos_abc` 目标必须加入 `deps` 链（`declarative_js_engine` / `declarative_js_engine_ng`），否则 Ninja 不会构建。
5. **点号分隔模块名的路径规则**
   - NAPI 模块名 `@ohos.file.fs` 在磁盘路径映射中点号转下划线（`file_fs`），缓存 key 保留点号（`file.fs`）。

---

## 三、按开发任务场景路由（AI Action Playbook）

### 场景 A：缺失 `@ohos.*` / `@kit.*` ArkTS API 适配

**先判断选型路径**（按改动成本从低到高）：

| 实现方式 | 适用场景 | 放置位置与构建 | 参考文档 |
|---------|---------|---------------|---------|
| **1. 纯 C NAPI Shim**（最快，无需重编 ArkUI-X） | 返回常量/简单同步或异步值、需拦截但无需 Android 系统交互 | `app/src/main/cpp/napi_shims/`，在 [`app/CMakeLists.txt`](../app/CMakeLists.txt) 用 `add_hoa_napi_shim` 注册（产物 `lib<扁平模块名>.so`） | [`napi-module-registration.md`](napi-module-registration.md)、[`napi-module-resolution.md`](napi-module-resolution.md) |
| **2. Kotlin JSON-RPC NAPI Shim** | 需要调用 Android Java/Kotlin API（权限、多媒体、WorkManager、FileProvider、AssetStore 等） | C 侧放 `app/src/main/cpp/napi_shims/` 用 `add_hoa_bridge_napi_shim`，调用 `hoa_bridge_call()`；Kotlin 侧在 `app/src/main/java/app/hackeris/hoa/platform/` 接入 `HoaPlatformBridge`；并在 `HoaApplication.kt` 注册加载 | [`app/src/main/cpp/napi_shims/hoa_platform_bridge.h`](../app/src/main/cpp/napi_shims/hoa_platform_bridge.h)、[`app/src/test/cpp/napi_shims_host_test.c`](../app/src/test/cpp/napi_shims_host_test.c) |
| **3. Pure-ABC 模块** | 纯 JS 实现的 `@ohos.*` 模块（无 native 依赖），由 `systemres/abc/` 回退链加载 | `arkui-x/plugins/<category>/<name>/`，定义 `ohos_abc` 并加入 `ace_engine` 两处 `deps`，更新 `sync_arkui_x.sh` | [`pure-abc-module-build.md`](pure-abc-module-build.md) |
| **4. 嵌入式 ABC NAPI (`napi_module_with_js`)** | 复杂 ArkTS/ViewPU/ViewV2 UI 组件，或多个模块名共享同一份 ABC | `arkui-x/plugins/...`，`es2abc` + `llvm-objcopy` 嵌入 `.o` | [`hms-hds-stub.md`](hms-hds-stub.md)、[`ets-to-js.md`](ets-to-js.md) |
| **5. ArkUI-X 原生 Plugin C++/Java** | 跨平台完整能力移植 | `arkui-x/plugins/`（需跑 `arkui-x/build.sh` + `sync_arkui_x.sh`） | [`arkui-x-build-system.md`](arkui-x-build-system.md)、[`api-coverage.md`](api-coverage.md) |

> **关键提示**：`NativeModuleManager::FindNativeModuleByDisk` 会按 `lib<模块名点转下划线>.so` → `_secondary.so` → `systemres/abc/<模块>.abc` 顺序查找。因此 `add_hoa_napi_shim` 不需要修改 `arkui-x/` 即可被 ArkTS `import` 自动发现（若需 `System.loadLibrary` 预注册构造函数，记得在 `HoaApplication.kt` 加入）。

---

### 场景 B：缺失 `@hms:*` / HDS 专有组件适配

1. **查覆盖现状**：先看 [`hms-api-coverage.md`](hms-api-coverage.md)（174 个 HMS SDK 声明中哪些已 stub、哪些建议忽略、哪些可做组件 mock）。
2. **查双路径机制**：阅读 [`hms-hds-stub.md`](hms-hds-stub.md)——HDS 在字节码中同时存在 `@hms:*` ES import 与 `com.huawei.hmos.hdscomponent/...` HSP record 引用，后者依赖 `ets_runtime` 中 `ReplaceModuleThroughFeature` 重定向。
3. **写 JS Mock**：
   - 若 SDK 为 `@ComponentV2`，必须参考 [`hms-hds-stub.md`](hms-hds-stub.md) 的 `ViewV2` 骨架（`initParam`/`updateParam`/`resetParam`/`ObserveV2`）。
   - 若 SDK 为 `@Component` (V1)，参考 [`ets-to-js.md`](ets-to-js.md) 的 `ViewPU` 模式。
   - 若涉及 ArkUI 原生组件扩展方法（如 `HdsNavigation().titleBar(...)`），可在 JS mock 中通过 `Proxy` + `prototype` shim 映射到现有 `Navigation` API。
4. **多子模块注册**：在 C++ stub 中用 `HDS_SUB_MODULE` 宏一行新增子模块，共享同一嵌入式 ABC。

---

### 场景 C：HAP 闭源原生 `.so` / NDK API / musl ABI 兼容

当测试 HAP 报 `dlopen failed`、符号找不到、信号崩溃或堆损坏时，按以下层次排查与扩展：

1. **先确认问题属于哪一层**：
   - **`libc.so` musl ABI 差异**（`pthread_*` / `FILE*` / `DIR*` / `sigaction` / `malloc` TLS / `errno` / `clone`）→ 修改 `libb.so`（[`app/src/main/cpp/`](../app/src/main/cpp/) 下 `*_bridge.c`、`libb.map`、`Makefile.musl_bridge`）。必读 [`native-so-compat.md`](native-so-compat.md) 与 [`native-so-compat-analysis.md`](native-so-compat-analysis.md)。
   - **OHOS NDK C/C++ 符号缺失（如 `OH_ArkUI_*` / `libqos.so` / `libnative_window_manager.so` 等）**：
     - 查 [`harmonyos-ndk-api.md`](harmonyos-ndk-api.md) 了解 OHOS NDK 全景。
     - 若只是缺失某个系统库 SONAME 且可由 `libohos_compat.so` 统一提供符号，用 `add_ohos_compat_stub`（[`app/CMakeLists.txt`](../app/CMakeLists.txt)）添加空桩链接 `ohos_compat`，实现在 [`ohos_compat_impl.c`](../app/src/main/cpp/ohos_compat_impl.c) 或 [`scripts/gen_ohos_compat.py`](../scripts/gen_ohos_compat.py) + [`ohos_compat.c`](../app/src/main/cpp/ohos_compat.c)。
     - 若需完整 Android 桥接（如图形/音视频/加密/Sensor/Window），独立建 `.so` 目标并在 [`HoaApplication.kt`](../app/src/main/java/app/hackeris/hoa/HoaApplication.kt) 加入 `sysLibs` 与 `globalLibs`（`RTLD_GLOBAL` 预加载）。
   - **无 RUNPATH 的依赖链加载**：由 [`elf_patch.c`](../app/src/main/cpp/elf_patch.c) 的 `elf_load_with_deps()` 递归拓扑加载，同时将 `.dynstr` 中的 `libc.so` 原地覆写为 `libb.so`。
2. **内存破坏定位**：若怀疑堆破坏（UAF / double-free / overflow），在 `Makefile.musl_bridge` 的 `CFLAGS_BRIDGE` 加入 `-DMALLOC_CANARY_DEBUG` 编译 `libb.so` 验证。
3. **验证**：编译 `libb.so`（`bash app/src/main/cpp/build_musl_bridge.sh`），快速热替换测试可用 [`scripts/quick_libb.sh`](../scripts/quick_libb.sh)，并在 [`app/src/test/cpp/`](../app/src/test/cpp/) 补充 host C 测试。

---

### 场景 D：ArkUI-X 运行时、模块路由、渲染与 WebView/权限适配

1. **先读补丁全记录**：[`../docs/ARKUI-X_PATCHES.md`](../docs/ARKUI-X_PATCHES.md)（了解已经改了哪些仓库和文件）。
2. **按子系统深入原理文档**：
   - 模块入口与 record 路由：[`srcEntry-to-entrypoint-chain.md`](srcEntry-to-entrypoint-chain.md) → [`abc-path-routing.md`](abc-path-routing.md) → [`module-record-mismatch.md`](module-record-mismatch.md) → [`bundle-vs-esmodule.md`](bundle-vs-esmodule.md)
   - VM 创建与加载全链：[`ecmavm-creation.md`](ecmavm-creation.md) → [`arkui-x-script-loading.md`](arkui-x-script-loading.md) → [`ohos-script-loading.md`](ohos-script-loading.md) → [`ohos-hap-boot-flow.md`](ohos-hap-boot-flow.md)
   - Java ↔ Native 初始化与渲染：[`jni-bridge-analysis.md`](jni-bridge-analysis.md) → [`arkui-x-android-init.md`](arkui-x-android-init.md) → [`arkui-rendering-android.md`](arkui-rendering-android.md) → [`stage-model-architecture.md`](stage-model-architecture.md)
   - 资源与 HAP 读取：[`hap-resource-integration.md`](hap-resource-integration.md)
   - 符号可见性与构建系统：[`symbol-visibility-control.md`](symbol-visibility-control.md) → [`arkui-x-build-system.md`](arkui-x-build-system.md)
3. **验证流程**：在 `arkui-x/` 修改后，运行 `./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"'` → `./scripts/sync_arkui_x.sh --so-only`（或 `--abc-only` / 全量）→ `./gradlew assembleDebug`。

---

### 场景 E：Android 宿主、多进程槽位、HDC 与控制服务开发

核心代码均在 [`app/src/main/java/app/hackeris/hoa/`](../app/src/main/java/app/hackeris/hoa/)：

- **HAP 解析、资源索引与安装**：`hap/`（`HapBundleLoader`、`HapInstaller`、ELF patch 调度）
- **多进程槽位调度**：`ProcessSlotManager.kt`（10 槽位 `:hap0`–`:hap9`，`HoaAbilityActivity0`–`9`）
- **HDC Daemon (`8710`)**：`hdc/`（支持 DevEco Studio 直接识别与 `bm install`/`shell`/`file send`）
- **运行时控制与调试服务 (`8711`–`8714`)**：
  - `8711`: `control/` + `sensor/` + `vibrator/` + `logging/` → 协议见 [`docs/control-protocol.md`](../docs/control-protocol.md)
  - `8712`: `control/`（HAP 安装/启停/槽位管理）→ 协议见 [`.agents/skills/hoa-hap-control/references/protocol.md`](../.agents/skills/hoa-hap-control/references/protocol.md)
  - `8713`: `deviceinfo/`（SHM 动态覆写 DeviceInfo）→ 见 [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](../.agents/skills/hoa-deviceinfo-control/SKILL.md)
  - `8714`: `debug/` + `hoa_debug_bridge.cpp`（ArkUI `FrameNode` 树与 `PixelCopy` 截图）→ 协议见 [`docs/debug-control-protocol.md`](../docs/debug-control-protocol.md)

---

### 场景 F：构建、单测与实机验证闭环

1. **JVM / Kotlin 单元测试**：`./gradlew testDebugUnitTest`（或 `--tests "app.hackeris.hoa.xxx"`）。
2. **仅修改 `libb.so`**：`bash app/src/main/cpp/build_musl_bridge.sh && ./gradlew assembleDebug`（或快速注入设备已装 APK：`./scripts/quick_libb.sh`）。
3. **修改 APK Java/Kotlin 或 CMake C/C++**：`./gradlew assembleDebug && adb install -r app/build/outputs/apk/debug/app-debug.apk`。
4. **实机自动化验证优先使用 `.agents/skills/`**：
   - 上传/安装/启动/重启用 **`hoa-hap-control`**（8712，`scripts/hap_ctl.py`），或用 `DevTestActivity`：
     `adb shell am force-stop app.hackeris.hoa && adb shell am start -n app.hackeris.hoa/.DevTestActivity -e installHapPath /data/local/tmp/xxx.hap --ez autoLaunch true`
   - 查 UI 树与截图用 **`hoa-debug-control`**（8714，`scripts/debug_ctl.py`）——**ArkUI 内容在 SurfaceView 内渲染，标准 `uiautomator dump` 看不到内部组件，必须用 8714**。
   - 查隐私 HiLog / 模拟传感器 / 查振动用 **`hoa-control`**（8711，`scripts/log_ctl.py` / `sensor_ctl.py` / `vibrator_ctl.py`）。
  - 观察 HAP 原生 `.so` 函数入口参数 / 排查 native 崩溃与异常值传参用 **`hoa-native-hook`**（adb + `HOA-HOOK`，`scripts/hook_ctl.py`：`set` / `get` / `clear` / `logs` / `resolve`）。
   - 测不同机型/API 兼容用 **`hoa-deviceinfo-control`**（8713，`scripts/deviceinfo_ctl.py`）。

---

## 四、`agents/` 全量文档分类导航（全部 39 篇）

> 状态标签说明：
> - **`[现行导向]`**：当前 AI 开发入口、索引与指南。
> - **`[现行原理]`**：解析 OHOS / ArkCompiler / ArkUI-X 底层机制，源码结构基本稳定，可持续作为原理参考。
> - **`[专题指南]`**：HDS、Pure-ABC、Native `.so` 兼容、ETS→JS 等可复用的实施模式与踩坑经验。
> - **`[覆盖率基线]`**：特定时间点的 SDK API 覆盖率盘点；使用前需与当前 `app/CMakeLists.txt` 及 `arkui-x/plugins/` 核对最新增量。
> - **`[历史方案]`**：早期（2026-05/06）立项调研、阶段日志与 Plan A/B 论证；仅作背景理解，**勿直接当作当前代码现状**。

### 1. 总览、导向与项目演进（5 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`README.md`](README.md) | `[现行导向]` | **本文档**：AI 开发任务路由、基线校准与全量知识库导航 |
| [`SUMMARY.md`](SUMMARY.md) | `[现行导向]` | 39 篇技术文档的精简全景索引（按专题分组） |
| [`PROGRESS.md`](PROGRESS.md) | `[历史方案]` | 2026-05 至 2026-06-13 的详细里程碑排障记录（包含大量真实踩坑复盘：6.1 白屏、WebView、OOM、HDS V2、signal GOT、Pure-ABC、ohtotptoken 等） |
| [`PLAN.md`](PLAN.md) | `[历史方案]` | 早期总体技术方案、双维度 record 阻塞点分析、Plan A/B 对比 |
| [`technical-plan.md`](technical-plan.md) | `[历史方案]` | 与 `PLAN.md` 同期的完整技术落地路线与 6 阶段规划 |

### 2. 核心不兼容点与模块路由（4 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`srcEntry-to-entrypoint-chain.md`](srcEntry-to-entrypoint-chain.md) | `[现行原理]` | **必读**：`module.json` `srcEntry` → `entryPoint` 逐行源码追踪，双维度差异（`bundleName` + `src/main/`）根因 |
| [`abc-path-routing.md`](abc-path-routing.md) | `[现行原理]` | `ParseAbcPathAndOhmUrl` 三路分支与 `GetOutEntryPoint` 平台差异；改 `ets_runtime` 路由前必读 |
| [`module-record-mismatch.md`](module-record-mismatch.md) | `[现行原理]` | OHOS HAP 与 ArkUI-X 的 ABC record 命名冲突，以及 `AdaptOldIsaRecord` 误截断问题 |
| [`why-patch-needed.md`](why-patch-needed.md) | `[现行原理]` | 解释「为何 ArkCompiler 源码相同却必须打 Patch」（运行时条件差异与不改源码方案的局限） |

### 3. 脚本加载、VM 与 ABC 字节码（7 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`arkui-x-script-loading.md`](arkui-x-script-loading.md) | `[现行原理]` | ArkUI-X 6 层加载调用链、`RunScriptBuffer` 路径与 Plan A 失败原因 |
| [`ohos-script-loading.md`](ohos-script-loading.md) | `[现行原理]` | OpenHarmony 原生 8 阶段脚本加载与双路径分流（OhmUrl vs 文件路径） |
| [`ohos-hap-boot-flow.md`](ohos-hap-boot-flow.md) | `[现行原理]` | OHOS 原生启动链（`AppSpawn` → `MainThread` → `JsRuntime` → `JsUIAbility`） |
| [`bundle-vs-esmodule.md`](bundle-vs-esmodule.md) | `[现行原理]` | Bundle 模式 vs ES Module 模式两层决策链与行为差异 |
| [`ecmavm-creation.md`](ecmavm-creation.md) | `[现行原理]` | `EcmaVM` 创建、选项配置与预加载机制 |
| [`abc-bytecode-format.md`](abc-bytecode-format.md) | `[现行原理]` | PANDA `.abc` 二进制格式、`es2panda` 管线与跨平台执行条件 |
| [`ohos-build-pipeline.md`](ohos-build-pipeline.md) | `[现行原理]` | HAP 编译流水线（ETS → ABC、`module.json5`、record 构造规则） |

### 4. ArkUI-X Android 架构、JNI 与渲染（7 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`jni-bridge-analysis.md`](jni-bridge-analysis.md) | `[现行原理]` | Java ↔ C++ 两个 JNI 渠道、`LoadModule`/`DispatchOnCreate` 与 `instanceName` 格式 |
| [`arkui-x-android-init.md`](arkui-x-android-init.md) | `[现行原理]` | `Activity.onCreate()` 到首帧渲染的 8 阶段初始化序列 |
| [`stage-model-architecture.md`](stage-model-architecture.md) | `[现行原理]` | Stage 模型生命周期、单引擎共享设计、Context 与 Android 映射关系 |
| [`platform-abstraction-layer.md`](platform-abstraction-layer.md) | `[现行原理]` | 7 个平台抽象层（Asset/路径/窗口/文件系统/进程/路由/系统模块）差异总表 |
| [`arkui-rendering-android.md`](arkui-rendering-android.md) | `[现行原理]` | Virtual Rosen Window + `SurfaceView`/Skia 渲染管线与 `UIContent` |
| [`hap-resource-integration.md`](hap-resource-integration.md) | `[现行原理]` | `HapParser` + minizip 读取、`resources.index` 解析流程与资源集成 |
| [`arkui-x-build-system.md`](arkui-x-build-system.md) | `[现行原理]` | ArkUI-X GN 构建体系、平台动态发现机制与目录分层 |

### 5. ArkTS / NAPI / HMS Stub 开发专题（6 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`napi-module-resolution.md`](napi-module-resolution.md) | `[现行原理]` | `@ohos:`/`@bundle:`/`@native:`/`@app:` 模块前缀解析与 `NativeModuleManager` |
| [`napi-module-registration.md`](napi-module-registration.md) | `[专题指南]` | NAPI 静态/动态注册、Android 磁盘查找规则与三种 stub 注入方式 |
| [`symbol-visibility-control.md`](symbol-visibility-control.md) | `[现行原理]` | linker version script (`.map`) 如何控制符号导出；排查 `dlsym` 不可见时必读 |
| [`pure-abc-module-build.md`](pure-abc-module-build.md) | `[专题指南]` | Pure-ABC stub 模块接入 `plugins/` + GN `ohos_abc` 全流程，及扁平 `export default` 规范 |
| [`hms-hds-stub.md`](hms-hds-stub.md) | `[专题指南]` | **HDS Stub 实战指南**：嵌入式 ABC、`ReplaceModuleThroughFeature` 重定向、`ViewPU` vs `ViewV2` 对照与最小骨架 |
| [`ets-to-js.md`](ets-to-js.md) | `[专题指南]` | **ETS → JS 手写参照**：`ViewPU`、`SynchedProperty*`、`observeComponentCreation2` 等转译模式 |

### 6. Native `.so` 与 NDK 兼容性（3 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`native-so-compat.md`](native-so-compat.md) | `[专题指南]` | `libb.so`（musl ABI bridge）架构、`gettid()` 查表、`malloc_bridge` TLS-swap、`signal_bridge` 与构建策略 |
| [`native-so-compat-analysis.md`](native-so-compat-analysis.md) | `[专题指南]` | **bionic vs musl 源码交叉验证**：`tpidr_el0`、`struct pthread` 字段偏移、scudo TLS slot、mutex/cond 内存布局 |
| [`harmonyos-ndk-api.md`](harmonyos-ndk-api.md) | `[覆盖率基线]` | HarmonyOS 6.x NDK C/C++ 全景（OHOS 97 域 + HMS 20 域）；补充 NDK bridge 前先对照 `app/CMakeLists.txt` |

### 7. API 覆盖率盘点（3 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`api-coverage.md`](api-coverage.md) | `[覆盖率基线]` | 对照 OHOS API 22 (619 个声明) 与 `weekly_20260518` 支持情况，含 P0/P1/P2 优先级；需结合 `app/src/main/cpp/napi_shims/` 最新增量判断 |
| [`hms-api-coverage.md`](hms-api-coverage.md) | `[覆盖率基线]` | 对照 174 个 HMS SDK 声明的覆盖分类（A 硬件强依赖忽略 / B 需桥接 / C 可 stub） |
| [`sample-in-harmonyos-analysis.md`](sample-in-harmonyos-analysis.md) | `[覆盖率基线]` | 华为官方代码工坊 App 的 30+ `@kit.*` API 支持现状与演进建议 |

### 8. 早期样本与可行性评估（4 篇）

| 文档 | 状态 | 核心内容与 AI 何时阅读 |
|------|:----:|----------------------|
| [`arkui-x-android-build.md`](arkui-x-android-build.md) | `[历史方案]` | 早期对标准 ArkUI-X APK 产物结构与 `libarkui_android.so` 导出符号的摸底 |
| [`libarkui-android-contents.md`](libarkui-android-contents.md) | `[历史方案]` | `libarkui_android.so` 内部模块拆解与依赖树分析 |
| [`information-gap-analysis.md`](information-gap-analysis.md) | `[历史方案]` | 调研阶段的 8 项源码交叉验证结论与 6 项信息缺口追踪（均已闭环） |
| [`test-hap-analysis.md`](test-hap-analysis.md) | `[历史方案]` | 最初样本 `entry-default-unsigned.hap`（123KB）的内部文件、record 与 10 个外部依赖分析 |
