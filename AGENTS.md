# AGENTS.md — HOA (Harmony on Android) AI 开发入口

在 Android 设备上运行 OpenHarmony/HarmonyOS HAP 应用。通过 ArkUI-X 的 Android 构建体系 + musl ABI bridge（`libb.so`）使 OHOS 闭源 `.so` 能在 Android bionic 上运行。

## 文档导航

- [项目概述与兼容范围](README.md) · [运行时架构](#architecture) · [构建](#build) · [测试](#testing) · [已知问题](#已知问题)
- **操作指南与协议索引**：[`docs/README.md`](docs/README.md)（[构建指南](docs/BUILD.md)、[Docker 构建](docs/docker-build.md)、[ArkUI-X Diff 目录](docs/ARKUI-X_PATCHES.md)、[JSVM 与 QuickJS](docs/JSVM.md)、[诊断工具](docs/DEBUG_TOOLING.md)、[运行时复验清单](docs/RUNTIME_CHECKS.md)）
- **AI 开发任务路由与知识库**：[`agents/README.md`](agents/README.md) · 全量目录 [`agents/SUMMARY.md`](agents/SUMMARY.md) · [原生库兼容](agents/native-so-compat.md)

## 实机操控与验证 Skills（`.agents/skills/`）

实机任务先看 [AI 操控 HOA 实机指南](docs/AI_CONTROL.md)。先确认设备、包名和前台槽位，再执行操作并验证页面结果。

连接 Android 真机/模拟器进行 HAP 安装、调试或验证时，先阅读对应 `SKILL.md`（各 CLI 脚本已随 Skill 收口到对应 `scripts/` 子目录）：

| Skill | 端口 | 用途 | 文档 |
|-------|------|------|------|
| `hoa-hap-control` | `8711` | 上传/安装/启动/重启/停止/卸载 HAP 及查看 `:hap0`–`:hap9` 槽位 | [`.agents/skills/hoa-hap-control/SKILL.md`](.agents/skills/hoa-hap-control/SKILL.md) |
| `hoa-debug-control` | `8711` | Dump ArkUI `FrameNode` 组件树与 `PixelCopy` 截图（替代 `uiautomator dump`） | [`.agents/skills/hoa-debug-control/SKILL.md`](.agents/skills/hoa-debug-control/SKILL.md) |
| `hoa-deviceinfo-control` | `8711` | 通过 SHM 动态覆写/查询/重置 OpenHarmony `DeviceInfo` 字段 | [`.agents/skills/hoa-deviceinfo-control/SKILL.md`](.agents/skills/hoa-deviceinfo-control/SKILL.md) |
| `hoa-control` | `8711` | 虚拟传感器（加速度/陀螺仪/方向）、振动事件与 HiLog 隐私参数开关 | [`.agents/skills/hoa-control/SKILL.md`](.agents/skills/hoa-control/SKILL.md) |
| `hoa-native-hook` | —（adb / logcat） | 运行时 inline hook HAP 原生 `.so` 函数入口，观察 AArch64 参数寄存器；控制文件 `files/hoa_hooks.txt`，日志 tag `HOA-HOOK` | [`.agents/skills/hoa-native-hook/SKILL.md`](.agents/skills/hoa-native-hook/SKILL.md) |

## 核心开发约束

1. **Code-First 校对**：`agents/` 下部分调研文档为早期快照，具体实现细节以当前源码为准（例如 [`app/CMakeLists.txt`](app/CMakeLists.txt) 现有 77 个 `SHARED` `.so` 目标：31 个直连库 + 16 个 `ohos_compat` 空壳 stub + 30 个 NAPI shim，另有 `hilog_securec` 静态库与 IDE 专用 `hoa_bridge_index` OBJECT；[`app/src/main/cpp/napi_shims/`](app/src/main/cpp/napi_shims/)、[`ohos_compat.c`](app/src/main/cpp/ohos_compat.c)、[`ProcessSlotManager.MAX_SLOTS = 10`](app/src/main/java/app/hackeris/hoa/ProcessSlotManager.kt)、`c++_static` STL）。
2. **三套编译链隔离**：详见[工具链](#工具链)，各自独立构建。
3. **验证要求**：修改 Kotlin/Java 或 C/C++ 后运行 `./gradlew testDebugUnitTest`（及相应的 host C 测试 [`app/src/test/cpp/`](app/src/test/cpp/)）；涉及运行时加载顺序或 UI 渲染的改动需在设备端实际验证。

## Architecture

```
HAP / APP (.hap, ZIP format)
  ├── module.json          → 应用元数据
  ├── ets/modules.abc      → OHOS 原生 ArkTS 字节码 (ETS VM 执行)
  ├── libs/arm64-v8a/*.so  → OHOS 闭源 .so (musl ABI, DT_NEEDED libc.so)
  ├── resources.index      → 资源索引 (V1/V2 双版本)
  └── resfile/             → 实际资源文件
         │
         ▼ HapInstaller: ZIP解压 → ELF patch (libc.so→libb.so) → 拓扑依赖加载
         │
┌─────────────────────────────────────────────┐
│ HOA Application (Android)                   │
│  ├── StageApplication       ArkUI-X 适配器  │
│  ├── libarkui_android.so    内嵌 ETS VM     │
│  ├── libb.so               musl ABI bridge  │  ← 关键组件
│  ├── libjsvm.so            QuickJS         │
│  └── libohaudio.so         miniaudio       │
└──────────────┬──────────────────────────────┘
               │ setOhosHapMode(true)
               ▼
┌─────────────────────────────────────────────┐
│ Android SurfaceView                         │
└─────────────────────────────────────────────┘
```

### 核心流程

1. **HAP/APP 安装**: `HapBundleLoader` 解析 `module.json` → `HapInstaller` 流式解压到 `filesDir/hap/<bundleName>.<moduleName>/`（支持单 `.hap` 与含 HSP 的 `.app` 多模块包）
2. **ELF 补丁**: `elf_patch.c` 遍历 `.so` 的 `.dynstr` section，将 `libc.so\0`（8 字节）原地覆写为 `libb.so\0`，并处理 `$ORIGIN` 与 sigaction/sigmask 重定向
3. **进程槽位**: 10 个独立进程（`:hap0`–`:hap9`），通过 [`ProcessSlotManager.kt`](app/src/main/java/app/hackeris/hoa/ProcessSlotManager.kt) 与 [`HoaAbilitySlots.kt`](app/src/main/java/app/hackeris/hoa/HoaAbilitySlots.kt)（`HoaAbilityActivity0`–`HoaAbilityActivity9`）管理
4. **启动**: [`HoaApplication.onCreate()`](app/src/main/java/app/hackeris/hoa/HoaApplication.kt) 仅在 `:hap*` 进程初始化 ArkUI-X（主进程后台预热 `libb.so`）：`libb.so` → `libarkui_android.so` → HMS/ArkUI NAPI stubs → NDK bridges（`hoa_platform_bridge`、`ohsensor`、`ohvibrator.z`、`native_window`、`native_image`、`deviceinfo_ndk.z` 等）→ 系统库与 `RTLD_GLOBAL` 提升 → `redirectStorageToHapModule` → `super.onCreate()` → `StageApplication.setOhosHapMode(true)` → `installAceLogger()`

### 原生库来源与打包

| 来源 | 产物与打包路径 |
|------|----------------|
| ArkUI-X（GN + Ninja） | [`scripts/sync_arkui_x.sh`](scripts/sync_arkui_x.sh) 将引擎、插件及依赖同步到 `app/src/main/jniLibs/arm64-v8a/` |
| musl bridge（独立 Makefile） | [`app/src/main/cpp/build_musl_bridge.sh`](app/src/main/cpp/build_musl_bridge.sh) 将 `libb.so` 写入同一目录 |
| [APK CMake](app/CMakeLists.txt) | Gradle 通过 `externalNativeBuild` 构建并打包 NDK 桥接库、N-API 模块与 SONAME 兼容库（77 个 `SHARED` 目标） |

HAP 原生库通过 `libjsvm.so` 的 `OH_JSVM_*` 接口运行动态 JavaScript（QuickJS 直接编入 APK 的 `jsvm` 目标）；ArkTS 的 `modules.abc` 由 ArkUI-X 的 EcmaVM 执行。详见 [JSVM 与 QuickJS](docs/JSVM.md)。

---

## libb.so — Musl ABI Bridge (核心)

**作用**: 让 OHOS 闭源 `.so`（musl 编译）在 Android bionic 上运行。

**SONAME**: `libb.so`（精确 8 字节，通过 ELF `.dynstr` 原地热补丁替换 `libc.so`）。

**机制**:
1. [`elf_patch.c`](app/src/main/cpp/elf_patch.c): 遍历 ELF `.dynstr` section，将 `"libc.so\0"` 原地覆写为 `"libb.so\0"`，随后 `DT_NEEDED libc.so` 解析到 `libb.so`。
2. [`elf_patch_jni.c`](app/src/main/cpp/elf_patch_jni.c): 对无 `RUNPATH` 的 `.so` 执行拓扑依赖加载，并在加载时触发 `hoa_hook_apply_for()`。
3. `-Wl,-Bsymbolic`: `libb.so` 内部符号引用优先绑定自身定义。
4. [`libb.map`](app/src/main/cpp/libb.map): 版本脚本控制导出符号，`local: *;` 隐藏未列出符号。

**实现构成**:
- **musl 源码编译**: pthread/stdio/dirent/signal/setjmp/network 等从 `arkui-x/third_party/musl` 编译进 `libb.so`。
- **bridge `.c`/`.S` 文件**: `pthread_bridge.c`、`malloc_bridge.c`、`clone_bridge.c`、`signal_bridge.c`、`musl_stubs.c`、`got_patch.c`、`popen_bridge.c`、`netconn_bridge.c`、`abort_bridge.c`、`sysconf_bridge.c`、`dns_bridge.c`、`hoa_hook.c`、`hoa_hook_asm.S`、`egl_window_shim.c`、`window_napi_shim.c` 等（完整列表见 [`Makefile.musl_bridge`](app/src/main/cpp/Makefile.musl_bridge)）。

### malloc_bridge.c — 分配器桥接 (最关键)

**问题**: musl 线程的 `tpidr_el0` 指向 musl TLS，而 Android scudo 将 per-thread cache 存在 `tpidr_el0[6]`（`TLS_SLOT_SANITIZER`），直接调用 bionic malloc 会覆写 musl TLS 导致崩溃。

**方案**: 每次进入 bionic 分配器前切换到 per-thread bionic TLS block，返回前恢复 musl TP：

```
malloc/free 入口
  → enter_bionic_alloc(&saved)
    → main bionic thread → 跳过
    → 保存 musl TP → get_bionic_tp() → msr tpidr_el0, bionic_tp
  → real_malloc/real_free (bionic, dlsym(RTLD_NEXT))
  → leave_bionic_alloc(saved)
    → msr tpidr_el0, saved
```

**关键约束**:
- `real_malloc`/`real_free` 等通过 `dlsym(RTLD_NEXT, ...)` 解析，避免 PLT 递归。
- Per-thread bionic TLS block 用 `real_calloc(1, 64)` 分配，零初始化，TLS table 用 futex spinlock 保护。
- 主线程的 `bionic_tp` 在 constructor 中捕获（`mrs tpidr_el0`），用于 bootstrap 新 TLS block 分配。

---

## Key Files

| File | Purpose |
|------|---------|
| [`app/src/main/cpp/malloc_bridge.c`](app/src/main/cpp/malloc_bridge.c) | 分配器桥接 + TLS 交换（含 `MALLOC_CANARY_DEBUG` 堆破坏检测） |
| [`app/src/main/cpp/pthread_bridge.c`](app/src/main/cpp/pthread_bridge.c) | pthread 创建 / `pthread_self` / errno 桥接 |
| [`app/src/main/cpp/clone_bridge.c`](app/src/main/cpp/clone_bridge.c) | clone syscall 包装 |
| [`app/src/main/cpp/elf_patch.c`](app/src/main/cpp/elf_patch.c) | ELF `.dynstr` 热补丁（`libc.so`→`libb.so`）与 `$ORIGIN` / sigaction 重定向 |
| [`app/src/main/cpp/elf_patch_jni.c`](app/src/main/cpp/elf_patch_jni.c) | JNI 接口、拓扑依赖加载与 `hoa_hook` 触发 |
| [`app/src/main/cpp/signal_bridge.c`](app/src/main/cpp/signal_bridge.c) | `sigaction` ABI 转换（musl 40 字节 → kernel 32 字节）与 `SA_RESTORER` |
| [`app/src/main/cpp/hoa_hook.c`](app/src/main/cpp/hoa_hook.c) | 运行时 inline hook 引擎（控制文件 `files/hoa_hooks.txt`） |
| [`app/src/main/cpp/libb.map`](app/src/main/cpp/libb.map) | 版本脚本，控制 `libb.so` 导出符号 |
| [`app/src/main/cpp/Makefile.musl_bridge`](app/src/main/cpp/Makefile.musl_bridge) | `libb.so` 构建（NDK 28+，独立于 APK CMake 工具链） |
| [`app/src/main/cpp/build_musl_bridge.sh`](app/src/main/cpp/build_musl_bridge.sh) | `libb.so` 构建 wrapper |
| [`app/src/main/cpp/ohaudio_bridge.c`](app/src/main/cpp/ohaudio_bridge.c) | OHAudio 音频桥接（miniaudio） |
| [`app/src/main/cpp/jsvm_quickjs.c`](app/src/main/cpp/jsvm_quickjs.c) | JSVM C API 与 QuickJS 适配 |
| [`app/src/main/cpp/hilog_stub.c`](app/src/main/cpp/hilog_stub.c) | `libhilog_ndk.z.so` stub（含隐私参数开关） |
| [`app/CMakeLists.txt`](app/CMakeLists.txt) | APK 原生库目标（77 个 `SHARED` `.so`）、源文件与链接依赖 |
| [`app/build.gradle.kts`](app/build.gradle.kts) | APK 构建配置（`compileSdk=34`, `minSdk=30`, `targetSdk=33`, 版本号、签名、依赖） |
| [`scripts/release.sh`](scripts/release.sh) | 增量构建与发布脚本（ArkUI-X → sync → `libb.so` → APK） |
| [`scripts/sync_arkui_x.sh`](scripts/sync_arkui_x.sh) | 从 `arkui-x/out/` 同步产物到 HOA |
| [`scripts/quick_libb.sh`](scripts/quick_libb.sh) / [`scripts/patch_so.sh`](scripts/patch_so.sh) | 本地快速热替换 `libb.so` / 单 `.so` 调试脚本 |
| [`scripts/gen_ohos_compat.py`](scripts/gen_ohos_compat.py) | `ohos_compat.c` 符号生成脚本（配套 `scripts/arkui_android_symbols.txt`） |
| `arkui-x/` | 内嵌裁剪版 ArkUI-X 源码树（Monorepo，含全部 HOA 定制适配） |

---

## Build

> **Docker 构建工作流**: 使用 `hoa-builder:ubuntu22` 镜像的增量构建、签名（`app/hoa.jks`）、单测与安装指南见 [`docs/docker-build.md`](docs/docker-build.md)；分步构建见 [`docs/BUILD.md`](docs/BUILD.md)。

### 环境变量

[`scripts/release.sh`](scripts/release.sh) 默认只使用仓库内的 `arkui-x/`，可通过 `ARKUI_OUT_DIR`、`ARKUI_BUILD_DIR` 和 `MUSL_DIR` 覆盖。单独运行同步和桥接库脚本时分别使用 `ARKUI_BUILD` 和 `MUSL`。本地编译 `libb.so` 前需设置 `ANDROID_NDK_HOME`：

```bash
export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358
```

### 工具链

| 组件 | NDK / 工具 | 说明 |
|------|-----------|------|
| [`libb.so`](app/src/main/cpp/Makefile.musl_bridge) | NDK 28+（`$ANDROID_NDK_HOME`，如 `28.2.13676358`） | `aarch64-linux-android26-clang`, `-nostdlib` |
| [APK 原生库](app/CMakeLists.txt) | 未在 `app/build.gradle.kts` 硬编码 `ndkVersion`（AGP `8.2.2` 默认 `25.1.8937393`；早期基线文档曾记录 `21.3.6528147`） | CMake `3.22.1`, `c++_static`, `arm64-v8a` |
| ArkUI-X 本体 | 由 ArkUI-X 构建配置决定 | [GN + Ninja](arkui-x/build.sh)，通过 [`scripts/sync_arkui_x.sh`](scripts/sync_arkui_x.sh) 同步产物 |

> **警告**: `libb.so`（NDK 28+）与 APK CMake 工具链独立，不可混用。修改 `libb.so` 后只需重编译 `libb.so` + APK，不需要重编译 ArkUI-X。

### 常用增量构建工作流

```bash
# 仅 libb.so (修改了 bridge 代码，默认使用 arkui-x/third_party/musl)
bash app/src/main/cpp/build_musl_bridge.sh
./gradlew assembleDebug

# 仅 APK (修改了 Java/Kotlin 或 libb.so)
./gradlew assembleDebug
adb install -r app/build/outputs/apk/debug/app-debug.apk

# 修改了 ArkUI-X C++ 代码
(cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
./scripts/sync_arkui_x.sh --so-only && ./gradlew assembleDebug

# 同步脚本支持按需过滤：--so-only / --abc-only / --res-only / --dry-run

# 已初始化的 Docker 环境：实际编译但不发布
./scripts/release.sh --dry-run
./scripts/release.sh --dry-run --skip-arkui  # 跳过引擎编译和同步
./scripts/release.sh --dry-run --skip-libb   # 跳过 libb.so 编译
```

### 首次搭建

按 [README](README.md#从头配置编译环境) 准备镜像、SDK 和 ArkUI-X Ninja 构建树。

---

## Testing

### 单元测试

```bash
# 全部 JVM 单元测试
./gradlew testDebugUnitTest

# 单个测试类 / 方法
./gradlew testDebugUnitTest --tests "app.hackeris.hoa.hap.HapBundleLoaderTest"
./gradlew testDebugUnitTest --tests "app.hackeris.hoa.hap.HapBundleLoaderTest.parse_moduleConfig"
```

Host C 单元测试位于 [`app/src/test/cpp/`](app/src/test/cpp/)（涵盖 `jsvm`、`ohaudio`、`sensor`、`vibrator`、`compat`、`napi_shims`、`native_drawing`、`gles_bridge`、`text_evict` 等）。

### DevTestActivity — 快速验证 HAP

```bash
adb shell am force-stop app.hackeris.hoa
adb shell am start -n app.hackeris.hoa/.DevTestActivity \
    -e installHapPath /data/local/tmp/zbox.hap \
    --ez autoLaunch true

adb logcat -d | grep -iE "(HOA|DevTest|DOSBox|SIGABRT|SIGSEGV|malloc_bridge)"
```

---

## Version Scheme

版本号在 [`app/build.gradle.kts`](app/build.gradle.kts) 中定义，本地 Gradle 与 [`scripts/release.sh`](scripts/release.sh) 使用同一规则（旧版九位 `versionCode` 可直接升级）：

```
versionName = YY.M.D.SSSSS  (北京时间日期与当天秒数，秒数固定五位)
versionCode = 1000000000 + 自 2020-01-01 00:00:00 UTC 起的秒数
```

---

## HDC (HarmonyOS Device Connector)

HOA 实现了 OHOS HDC daemon（默认 TCP `8710` 端口），使 DevEco Studio 可将 HOA 设备识别为 OHOS 设备并一键部署 HAP。

| 文件 | 职责 |
|------|------|
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcDaemon.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcDaemon.kt) | TCP server（`DEFAULT_PORT = 8710`） |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcService.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcService.kt) | Android foreground service |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcProtocol.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcProtocol.kt) | HDC 协议与默认端口常量 |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcSession.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcSession.kt) | Per-session 状态管理 |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcShellHandler.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcShellHandler.kt) | Shell 命令处理 |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcFileHandler.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcFileHandler.kt) | 文件传输 |
| [`app/src/main/java/app/hackeris/hoa/hdc/HdcInstallHandler.kt`](app/src/main/java/app/hackeris/hoa/hdc/HdcInstallHandler.kt) | HAP 安装/卸载 |

**注意**: HDC daemon 无认证机制，仅适合开发调试，不要在生产环境启用。

---

## HOA Control Server (端口 8711)

HOA 提供统一控制通道（Ktor CIO HTTP REST，默认 `8711` 端口，无认证，仅限可信网络），涵盖 HAP 管理、ArkUI 组件树/截图调试、`DeviceInfo` 覆写、虚拟传感器/振动及 HiLog 隐私参数开关。

| 文件 | 职责 |
|------|------|
| [`app/src/main/java/app/hackeris/hoa/control/HoaControlService.kt`](app/src/main/java/app/hackeris/hoa/control/HoaControlService.kt) | Android foreground service（由设置页开关控制） |
| [`app/src/main/java/app/hackeris/hoa/control/HoaControlServer.kt`](app/src/main/java/app/hackeris/hoa/control/HoaControlServer.kt) | Ktor REST server（默认 `8711`） |
| [`app/src/main/java/app/hackeris/hoa/control/HapCommandHandler.kt`](app/src/main/java/app/hackeris/hoa/control/HapCommandHandler.kt) | HAP 安装/启动/停止/卸载与诊断路由 |
| [`app/src/main/java/app/hackeris/hoa/control/DebugCommandHandler.kt`](app/src/main/java/app/hackeris/hoa/control/DebugCommandHandler.kt) | 组件树 dump 与截图路由 |
| [`app/src/main/java/app/hackeris/hoa/control/DeviceInfoCommandHandler.kt`](app/src/main/java/app/hackeris/hoa/control/DeviceInfoCommandHandler.kt) | `DeviceInfo` SHM 动态覆写路由 |
| [`app/src/main/java/app/hackeris/hoa/control/SensorCommandHandler.kt`](app/src/main/java/app/hackeris/hoa/control/SensorCommandHandler.kt) | 传感器、振动与 `showPrivateLogs` 设置路由 |
| [`app/src/main/java/app/hackeris/hoa/debug/AndroidDebugControlBackend.kt`](app/src/main/java/app/hackeris/hoa/debug/AndroidDebugControlBackend.kt) | 主进程 → `:hapN` 抽象 Unix socket 转发 |
| [`app/src/main/java/app/hackeris/hoa/debug/HoaDebugAgent.kt`](app/src/main/java/app/hackeris/hoa/debug/HoaDebugAgent.kt) | HAP 进程内代理（UI 线程树遍历与 `PixelCopy`） |
| [`app/src/main/cpp/hoa_debug_bridge.cpp`](app/src/main/cpp/hoa_debug_bridge.cpp) | `libhoa_debug.so`：ArkUI `GetArkUIAnyFullNodeAPI` 树遍历 JNI |
| [`.agents/skills/hoa-debug-control/scripts/debug_ctl.py`](.agents/skills/hoa-debug-control/scripts/debug_ctl.py) | 调试 CLI（`ping` / `slots` / `tree` / `screenshot`） |

操作步骤见 [AI 操控 HOA 实机指南](docs/AI_CONTROL.md)，协议细节见[控制协议](docs/control-protocol.md)与[调试协议](docs/debug-control-protocol.md)。

---

## 已知问题

1. **DOSBox-X (zbox) 堆内存破坏 (2026-06-06 诊断)**:
   - **现象**: zbox 在 HOA 上崩溃率 ~85–100%，崩溃位置随机（libbinder、`libc.so strcasecmp`、`libarkui_android.so`、jemalloc extent tree 等）。
   - **根因**: zbox 自身存在 double-free / use-after-free（非 buffer overflow）；`malloc_bridge.c` 启用 `-DMALLOC_CANARY_DEBUG` 后检测到 FRONT canary 被破坏，TAIL canary 未触发。15/15 次崩溃中 `libb.so` 仅在 `#15` 帧作为线程入口出现，故障地址多次解码为 ASCII 配置片段（`[33-32-9`、`A32 colu`、`Files=tk`）。
   - **诊断开关**: 在 [`Makefile.musl_bridge`](app/src/main/cpp/Makefile.musl_bridge) 的 `CFLAGS_BRIDGE` 中添加 `-DMALLOC_CANARY_DEBUG`。
2. **Scudo 兼容性**: 不同 Android 版本/厂商的 scudo 版本差异可能导致 TLS slot 初始化行为不同。
3. **`dlsym(RTLD_NEXT)` 厂商差异**: 部分厂商 dynamic linker 对 `RTLD_NEXT` 实现不同。
4. **内存压力**: 每个 HAP 启动一个独立进程，多 HAP 同时运行内存压力较大。

> **已修复记录**: `native-example` 信号崩溃（2026-06-05）—— 根因为 OHOS clang designated initializer 跳过 `sa_mask` 时忽略 `.sa_flags` 且 `signal_bridge.c` 未设置 `SA_RESTORER`；已通过在 [`signal_bridge.c`](app/src/main/cpp/signal_bridge.c) 中始终设置 `SA_RESTORER`（按 `SA_SIGINFO` 选择 `__restore_rt`/`__restore`）及改用显式成员赋值修复。

---

## Git 仓库

- **HOA (Monorepo)**: 单一仓库管理 Android Host（`app/`）与裁剪后的 ArkUI-X 引擎（`arkui-x/`），脱离上游独立演进。
