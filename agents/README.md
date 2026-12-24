# HOA 开发任务指南

从下面的场景定位实现和验证步骤。按技术主题查阅[文档索引](SUMMARY.md)，开发约束见 [AGENTS.md](../AGENTS.md)，架构见 [运行时架构](../AGENTS.md#architecture)。

> **目录分工**：`agents/` 存放深入原理分析、适配专题与历史快照；[`docs/`](../docs/README.md) 存放构建流程、补丁记录与控制协议等操作文档；[`.agents/skills/`](../.agents/skills/) 存放可独立运行的实机操控 Skill 与 `*_ctl.py` 脚本。

## 一、源码入口

| 方向 | 先看这里 |
|---|---|
| Android 宿主与进程管理 | [HoaApplication.kt](../app/src/main/java/app/hackeris/hoa/HoaApplication.kt) · [ProcessSlotManager.kt](../app/src/main/java/app/hackeris/hoa/ProcessSlotManager.kt) |
| APK 原生库与 N-API | [CMake 目标](../app/CMakeLists.txt) · [N-API 适配](../app/src/main/cpp/napi_shims/) · [JSVM](../docs/JSVM.md) |
| ArkUI-X 引擎与插件 | [补丁说明](../docs/ARKUI-X_PATCHES.md) · [插件目录](../arkui-x/plugins/) |
| 验证 | [JVM 单测](../app/src/test/java/) · [主机 C 测试](../app/src/test/cpp/) · [AI 操控 HOA 实机指南](../docs/AI_CONTROL.md) |

## 二、AI 开发黄金法则（不可违背的约束）

1. **三套编译链严格隔离，禁止混用**
   - `libb.so`（musl ABI bridge）：[`app/src/main/cpp/Makefile.musl_bridge`](../app/src/main/cpp/Makefile.musl_bridge)，使用 **NDK 28+**（`$ANDROID_NDK_HOME`），`-nostdlib`，musl 源文件编译时 musl 头文件必须在 NDK sysroot 之前，bridge 源文件禁止引入 musl 内部头文件。
   - APK 原生库（`ohos_compat` / NAPI shims / NDK bridges）：[`app/CMakeLists.txt`](../app/CMakeLists.txt)，`app/build.gradle.kts` 未硬编码 `ndkVersion`（AGP `8.2.2` 默认使用 **NDK `25.1.8937393`** + `c++_static`，已由 `app/.cxx` 验证；`21.3.6528147` 仅见于早期基线文档），详见 [`docs/BUILD.md`](../docs/BUILD.md)。
   - `arkui-x/` 引擎与插件：GN + Ninja（`arkui-x/build.sh`），产物经 [`scripts/sync_arkui_x.sh`](../scripts/sync_arkui_x.sh) 同步到 `app/src/main/jniLibs/arm64-v8a/`、`app/libs/`、`app/src/main/assets/sys/`。
2. **动态库加载顺序与 `RTLD_GLOBAL`**
   - [`HoaApplication.kt`](../app/src/main/java/app/hackeris/hoa/HoaApplication.kt) 的 `:hap*` 进程启动时：**必须先加载 `libb.so`**，再加载 `libarkui_android.so`，随后按序加载 HMS/ArkUI stub 与 NDK bridge；需要向后续 `dlopen` 的 HAP 闭源 `.so` 暴露符号的库，必须通过 `loadLibraryGlobalFirst` 或 `globalLibs` 以 `RTLD_GLOBAL` 提升到 linker namespace（bionic 对首次 `RTLD_LOCAL` 打开的库不会二次提升为 `RTLD_GLOBAL`）。
   - 主进程不做 ArkUI-X 初始化（节省 ~80MB `libarkui_android.so` 内存），仅在后台预热 `libb.so` 与 `DeviceInfoControlServer`。
3. **OHOS HAP 路径与 Record 名不变量**
   - HAP 解压目录为 `filesDir/hap/<bundleName>.<moduleName>/`，规范模块键由 `SplicingModuleName` 生成（`MAX_MODULE_NAME` 已从 31 扩至 255）。
   - `setOhosHapMode(true)` 激活 ETS VM 的 OHOS 兼容路由；SDK 5.0（`&.../src/main/ets/...`）与 SDK 6.0（`bundleName/entry/ets/...`）双格式通过 `isOhosSdk6Format_` 自动区分并回退，不要破坏其中任一条路径。
4. **手写 JS Stub / Pure-ABC 规范**
   - Pure-ABC 必须使用**扁平化 `export default { ... }`**，禁止只用 named `export function/class`（`GetExportObjectFromBuffer("default")` 会拿到 `undefined`，表现为静默 `FAIL: {}`）。
   - 组件基类必须严格匹配 SDK 声明：`@Component` → `extends ViewPU`，`@ComponentV2` → `extends ViewV2`（参见 [`hms-hds-stub.md`](hms-hds-stub.md) 与 [`ets-to-js.md`](ets-to-js.md)）。
   - `ViewV2` 的 `observeComponentCreation2` 回调内必须直接读取 `this.xxx`，不可用外部局部变量闭包捕获。
   - 新增 GN `ohos_abc` 目标需登记到 `arkui-x/plugins/plugin_lib.gni` 的 `common_abc_plugins`（必要时同步加入 `arkui-x/plugins/BUILD.gn` 的 `all_plugins`），否则 Ninja 不会构建。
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
| **3. Pure-ABC 模块** | 纯 JS 实现的 `@ohos.*` 模块（无 native 依赖），由 `systemres/abc/` 回退链加载 | `arkui-x/plugins/<category>/<name>/`，定义 `ohos_abc` 并登记到 `plugin_lib.gni` 的 `common_abc_plugins`，更新 `scripts/sync_arkui_x.sh` | [`pure-abc-module-build.md`](pure-abc-module-build.md) |
| **4. 嵌入式 ABC NAPI (`napi_module_with_js`)** | 复杂 ArkTS/ViewPU/ViewV2 UI 组件，或多个模块名共享同一份 ABC | `arkui-x/plugins/...`，`es2abc` + `llvm-objcopy` 嵌入 `.o` | [`hms-hds-stub.md`](hms-hds-stub.md)、[`ets-to-js.md`](ets-to-js.md) |
| **5. ArkUI-X 原生 Plugin C++/Java** | 跨平台完整能力移植 | `arkui-x/plugins/`（需跑 `arkui-x/build.sh` + `sync_arkui_x.sh`） | [`arkui-x-build-system.md`](arkui-x-build-system.md)、[`api-coverage.md`](api-coverage.md) |

> **关键提示**：`NativeModuleManager::FindNativeModuleByDisk` 会按 `lib<模块名点转下划线>.so` → `_secondary.so` → `systemres/abc/<模块>.abc` 顺序查找。因此 `add_hoa_napi_shim` 不需要修改 `arkui-x/` 即可被 ArkTS `import` 自动发现（若需 `System.loadLibrary` 预注册构造函数，记得在 `HoaApplication.kt` 加入）。

---

### 场景 B：缺失 `@hms:*` / HDS 专有组件适配

1. **查覆盖现状**：先看 [`hms-api-coverage.md`](hms-api-coverage.md)（2026-06-10 快照；当前 `arkui-x/plugins/hms/` 已有 6 个目录，其中 `hds` 注册 10 个模块含 `hds.HdsVisualComponent`、`ai.aiCaption`）。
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
     - 遇到 `libjsvm.so` 或 `OH_JSVM_*` 时，先查 [QuickJS 适配层与回归测试](../docs/JSVM.md)。ArkTS 字节码加载问题见场景 D。
     - 查 [`harmonyos-ndk-api.md`](harmonyos-ndk-api.md) 了解 OHOS NDK 全景。
     - 若只是缺失某个系统库 SONAME 且可由 `libohos_compat.so` 统一提供符号，用 `add_ohos_compat_stub`（[`app/CMakeLists.txt`](../app/CMakeLists.txt)）添加空桩链接 `ohos_compat`，实现在 [`ohos_compat_impl.c`](../app/src/main/cpp/ohos_compat_impl.c) 或 [`scripts/gen_ohos_compat.py`](../scripts/gen_ohos_compat.py) + [`ohos_compat.c`](../app/src/main/cpp/ohos_compat.c)。
     - 若需完整 Android 桥接（如图形/音视频/加密/Sensor/Window），独立建 `.so` 目标并在 [`HoaApplication.kt`](../app/src/main/java/app/hackeris/hoa/HoaApplication.kt) 加入 `sysLibs` 与 `globalLibs`（`RTLD_GLOBAL` 预加载）。
   - **无 RUNPATH 的依赖链加载**：由 [`elf_patch.c`](../app/src/main/cpp/elf_patch.c) 的 `elf_load_with_deps()` 递归拓扑加载，同时将 `.dynstr` 中的 `libc.so` 原地覆写为 `libb.so`。
2. **内存破坏定位**：若怀疑堆破坏（UAF / double-free / overflow），在 `Makefile.musl_bridge` 的 `CFLAGS_BRIDGE` 加入 `-DMALLOC_CANARY_DEBUG` 编译 `libb.so` 验证。
3. **验证**：按场景 F 选择对应的构建目标，运行相关[主机 C 测试](../app/src/test/cpp/)。JSVM 可[单独编译并验证](../docs/JSVM.md)。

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
- **运行时控制与调试服务 (Ktor REST，默认 `8711`)**：
  - `8711`: `control/` + `sensor/` + `vibrator/` + `logging/` → 协议见 [`docs/control-protocol.md`](../docs/control-protocol.md)，Skill 见 [`.agents/skills/hoa-control/SKILL.md`](../.agents/skills/hoa-control/SKILL.md)
  - `8711`: `control/`（HAP 安装/启停/槽位管理）→ 协议见 [`.agents/skills/hoa-hap-control/references/protocol.md`](../.agents/skills/hoa-hap-control/references/protocol.md)
  - `8711`: `deviceinfo/`（SHM 动态覆写 DeviceInfo）→ 见 [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](../.agents/skills/hoa-deviceinfo-control/SKILL.md)
  - `8711`: `debug/` + `hoa_debug_bridge.cpp`（ArkUI `FrameNode` 树与 `PixelCopy` 截图）→ 协议见 [`docs/debug-control-protocol.md`](../docs/debug-control-protocol.md)

---

### 场景 F：构建、单测与实机验证闭环

1. **JVM / Kotlin 单元测试**：`./gradlew testDebugUnitTest`（或 `--tests "app.hackeris.hoa.xxx"`）。
2. **仅修改 `libb.so`**：`bash app/src/main/cpp/build_musl_bridge.sh && ./gradlew assembleDebug`（或快速注入设备已装 APK：`./scripts/quick_libb.sh`）。
3. **修改 APK Java/Kotlin 或 CMake C/C++**：`./gradlew assembleDebug && adb install -r app/build/outputs/apk/debug/app-debug.apk`。
4. **实机验证**：按 [AI 操控 HOA 实机指南](../docs/AI_CONTROL.md)选择 Skill、连接设备并确认前台槽位。加载问题记录包名、PID 和崩溃日志，渲染问题保留操作前后的 ArkUI 组件树与截图。
