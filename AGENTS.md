# AGENTS.md — HOA (Harmony on Android) AI 开发入口

在 Android 设备上运行 OpenHarmony/HarmonyOS HAP 应用。通过 ArkUI-X 的 Android 构建体系 + musl ABI bridge (libb.so) 使 OHOS 闭源 .so 能在 Android bionic 上运行。

## 文档导航

- [项目概述与兼容范围](README.md) · [运行时架构](#architecture) · [构建](#build) · [测试](#testing) · [已知问题](#已知问题)
- **AI 开发任务路由与知识库总指南**：[`agents/README.md`](agents/README.md)（强烈建议先读，包含真实基线校准、6 类开发场景与验证步骤）
- **全量技术文档目录**：[`agents/SUMMARY.md`](agents/SUMMARY.md)
- **ArkUI-X 补丁与构建文档**：[`docs/ARKUI-X_PATCHES.md`](docs/ARKUI-X_PATCHES.md)、[`docs/BUILD.md`](docs/BUILD.md)、[`docs/docker-build.md`](docs/docker-build.md)
- [JSVM 与 QuickJS](docs/JSVM.md) · [原生库兼容](agents/native-so-compat.md) · [原生函数调试](.agents/skills/hoa-native-hook/SKILL.md)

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

1. **Code-First 校对**：`agents/` 下多数调研文档写于早期（2026-05/06），实现细节（如 `app/CMakeLists.txt` 的 50+ 原生库、`app/src/main/cpp/napi_shims/`、`ohos_compat.c`、`ProcessSlotManager.MAX_SLOTS = 10`、`c++_static` STL）以当前源码为准。
2. **三套编译链隔离**：详见[工具链](#工具链)，各自独立构建。
3. **验证要求**：修改 Kotlin/Java 或 C/C++ 后运行 `./gradlew testDebugUnitTest`（及相应的 host C 测试 [`app/src/test/cpp/`](app/src/test/cpp/)），涉及运行时加载顺序或 UI 渲染的改动需在设备端实际验证。

## Architecture

```
HAP (.hap, ZIP format)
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

1. **HAP 安装**: `HapBundleLoader` 解析 module.json → `HapInstaller` 流式解压到 `filesDir/hap/<bundleName>.<moduleName>/`
2. **ELF 补丁**: 遍历 .so 的 `.dynstr` section，将 `libc.so` (8字节) 覆写为 `libb.so`
3. **进程槽位**: 10 个独立进程 (`:hap0`–`:hap9`)，通过 `HoaAbilityActivity0`–`HoaAbilityActivity9` 管理
4. **启动**: `HoaApplication.onCreate()` → 加载 `libb.so` → 加载 `libarkui_android.so` → HMS stub libs → `setOhosHapMode(true)`

### 原生库来源与打包

| 来源 | 产物与打包路径 |
|------|----------------|
| ArkUI-X（GN + Ninja） | `scripts/sync_arkui_x.sh` 将引擎、插件及依赖同步到 `app/src/main/jniLibs/arm64-v8a/` |
| musl bridge（独立 Makefile） | `build_musl_bridge.sh` 将 `libb.so` 写入同一目录 |
| [APK CMake](app/CMakeLists.txt) | Gradle 通过 externalNativeBuild 构建并打包 NDK 桥接库、N-API 模块和 SONAME 兼容库 |

HAP 原生库通过 `libjsvm.so` 的 `OH_JSVM_*` 接口运行动态 JavaScript。QuickJS 直接编入 APK 的 `jsvm` 目标。ArkTS 的 `modules.abc` 由 ArkUI-X 的 EcmaVM 执行。详见 [JSVM 兼容范围与回归测试](docs/JSVM.md)。

---

## libb.so — Musl ABI Bridge (核心)

**作用**: 让 OHOS 闭源 .so (musl 编译) 在 Android bionic 上运行。

**SONAME**: `libb.so` (精确 8 字节，通过 ELF .dynstr hot-patch 替换 `libc.so`)

**机制**:
1. `elf_patch.c`: 遍历已加载 ELF 的 .dynstr section，将 "libc.so\0" (正好 8 字节) 覆写为 "libb.so\0"。随后所有 `DT_NEEDED libc.so` 的符号解析都指向 libb.so。
2. `elf_patch_jni.c`: 拓扑依赖加载 — 对无 RUNPATH 的 .so 按依赖顺序加载。
3. `-Wl,-Bsymbolic`: libb.so 内部符号引用优先绑定自身定义。
4. `libb.map`: 版本脚本控制导出符号，`local: *;` 隐藏未列出的符号。

**桥接的实现方式**:
- **musl 源码编译**: pthread/stdio/dirent/signal/setjmp 等从 musl 源码直接编译进 libb.so，提供完整 musl ABI 实现。
- **bridge .c 文件**: `pthread_bridge.c` (线程创建/pthread_self), `malloc_bridge.c` (分配器 TLS 交换), `clone_bridge.c` (clone 包装), `signal_bridge.c`, `musl_stubs.c`。

### malloc_bridge.c — 分配器桥接 (最关键)

**问题**: musl 线程的 `tpidr_el0` 指向 musl TLS，Android scudo 分配器把 per-thread cache 存在 `tpidr_el0[6]` (TLS_SLOT_SANITIZER)。直接调用 bionic malloc 会覆写 musl TLS 导致崩溃。

**解决方案**: 每次进入 bionic 分配器前切换到 per-thread bionic TLS block。

```
malloc/free 入口
  → enter_bionic_alloc(&saved)
    → 检查 tpidr_el0: 如果是 main bionic thread → 跳过
    → 保存当前 musl TP → get_bionic_tp() → msr tpidr_el0, bionic_tp
  → real_malloc/real_free (bionic, resolved via dlsym(RTLD_NEXT))
  → leave_bionic_alloc(saved)
    → msr tpidr_el0, saved (恢复 musl TP)
```

**关键约束**:
- `real_malloc`/`real_free` 等通过 `dlsym(RTLD_NEXT, ...)` 解析，避免 PLT 递归（libb.so 自身导出 malloc/free）。
- Per-thread bionic TLS block 用 `real_calloc(1, 64)` 分配，零初始化。
- TLS table 用 futex-based spinlock 保护。
- 主线程的 bionic_tp 在 constructor 中捕获 (`mrs tpidr_el0`)，用于 bootstrap 新 TLS block 分配。

---

## Key Files

| File | Purpose |
|------|---------|
| `app/src/main/cpp/malloc_bridge.c` | 分配器桥接 + TLS 交换 |
| `app/src/main/cpp/pthread_bridge.c` | pthread 创建/self/errno 桥接 |
| `app/src/main/cpp/clone_bridge.c` | clone syscall 包装 |
| `app/src/main/cpp/elf_patch.c` | ELF .dynstr hot-patch (libc.so→libb.so) |
| `app/src/main/cpp/elf_patch_jni.c` | JNI 接口 + 拓扑依赖加载 |
| `app/src/main/cpp/signal_bridge.c` | sigaction ABI 转换 (musl 40-byte → kernel 32-byte) |
| `app/src/main/cpp/libb.map` | 版本脚本，控制导出符号 |
| `app/src/main/cpp/Makefile.musl_bridge` | libb.so 构建 (NDK 28+, 独立于 APK 的 NDK 21) |
| `app/src/main/cpp/build_musl_bridge.sh` | libb.so 构建 wrapper |
| `app/src/main/cpp/ohaudio_bridge.c` | OHAudio 音频桥接 |
| `app/src/main/cpp/jsvm_quickjs.c` | JSVM C API 与 QuickJS 适配 |
| `app/src/main/cpp/hilog_stub.c` | libhilog_ndk.z.so stub |
| `app/CMakeLists.txt` | APK 原生库目标、源文件与链接依赖 |
| `app/build.gradle.kts` | APK 构建配置 (版本号、依赖、NDK 配置) |
| `scripts/release.sh --dry-run` | 增量构建 (ArkUI-X→sync→libb.so→APK) |
| `scripts/sync_arkui_x.sh` | 从 ArkUI-X 产物同步到 HOA |
| `arkui-x/` | 内嵌裁剪版 ArkUI-X 源码树 (Monorepo，含全部 HOA 定制适配) |

---

## Build

> **Docker 构建工作流**: 使用 `hoa-builder:ubuntu22` 镜像的完整增量构建、签名 (`app/hoa.jks`)、单测与安装指南见 [`docs/docker-build.md`](docs/docker-build.md)。

### 环境变量

`scripts/release.sh` 默认使用仓库内的 `arkui-x/`，可通过 `ARKUI_OUT_DIR`、`ARKUI_BUILD_DIR` 和 `MUSL_DIR` 覆盖。单独运行同步和桥接库脚本时分别使用 `ARKUI_BUILD` 和 `MUSL`。本地编译 `libb.so` 前需设置 `ANDROID_NDK_HOME`。

```bash
export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358
```

### 工具链

| 组件 | NDK | 说明 |
|------|-----|------|
| [libb.so](app/src/main/cpp/Makefile.musl_bridge) | NDK 28+ (`$ANDROID_NDK_HOME`) | aarch64-linux-android26-clang, `-nostdlib` |
| [APK 原生库](app/CMakeLists.txt)（项目基线） | NDK 21.3.6528147 (`$ANDROID_HOME/ndk/21.3.6528147`) | CMake, `c++_static` |
| ArkUI-X 本体 | 由 ArkUI-X 构建配置决定 | [GN + Ninja](arkui-x/build.sh)，通过 [sync_arkui_x.sh](scripts/sync_arkui_x.sh) 同步产物 |

> **警告**: 两套 NDK 工具链独立，不可混用。修改 libb.so 后只需重编译 libb.so + APK，不需要重编译 ArkUI-X。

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

# 同步时可选择性复制
./scripts/sync_arkui_x.sh --so-only     # 仅 .so 文件
./scripts/sync_arkui_x.sh --abc-only    # 仅 systemres .abc
./scripts/sync_arkui_x.sh --res-only    # 仅 JAR/fonts/ICU
./scripts/sync_arkui_x.sh --dry-run     # 预览不复制

# 已初始化的 Docker 环境，实际编译但不发布
./scripts/release.sh --dry-run
./scripts/release.sh --dry-run --skip-arkui  # 跳过引擎编译和同步
./scripts/release.sh --dry-run --skip-libb   # 跳过 libb.so 编译
```

### 首次搭建

按 [README](README.md#首次初始化) 准备镜像、SDK 和 ArkUI-X Ninja 构建树。

---

## Testing

### 运行单元测试

```bash
# 全部单元测试
./gradlew testDebugUnitTest

# 单个测试类
./gradlew testDebugUnitTest --tests "app.hackeris.hoa.hap.HapBundleLoaderTest"

# 单个测试方法
./gradlew testDebugUnitTest --tests "app.hackeris.hoa.hap.HapBundleLoaderTest.parse_moduleConfig"
```

### DevTestActivity — 快速验证 HAP

```bash
# 安装并启动 HAP
adb shell am force-stop app.hackeris.hoa
adb shell am start -n app.hackeris.hoa/.DevTestActivity \
    -e installHapPath /data/local/tmp/zbox.hap \
    --ez autoLaunch true

# 查看日志
adb logcat -d | grep -iE "(HOA|DevTest|DOSBox|SIGABRT|SIGSEGV|malloc_bridge)"
```

---

## Version Scheme

版本号在 `app/build.gradle.kts` 中定义：

```
versionName = YY.M.D.SSSSS  (北京时间日期与当天秒数，秒数固定五位)
versionCode = 1000000000 + 自 2020-01-01 00:00:00 UTC 起的秒数

本地 Gradle 与 release.sh 使用同一规则，旧版九位 versionCode 可直接升级。
```

---

## HDC (HarmonyOS Device Connector)

HOA 实现了 OHOS HDC daemon（TCP 8710 端口），使 DevEco Studio 可将 HOA 设备识别为 OHOS 设备并一键部署 HAP。

| 文件 | 职责 |
|------|------|
| `HdcDaemon.kt` | TCP server，默认端口 8710 |
| `HdcService.kt` | Android foreground service |
| `HdcProtocol.kt` | HDC 协议实现 |
| `HdcSession.kt` | Per-session 状态管理 |
| `HdcShellHandler.kt` | Shell 命令处理 |
| `HdcFileHandler.kt` | 文件传输 |
| `HdcInstallHandler.kt` | HAP 安装/卸载 |

**注意**: HDC daemon 无认证机制，仅适合开发调试，不要在生产环境启用。

---

## Debug Control (端口 8711)

HOA 提供原生 HAP 页面调试通道（HTTP 8711）：dump 当前页面的 ArkUI 组件树、截取 HAP SurfaceView 截图。

| 文件 | 职责 |
|------|------|
| `app/src/main/java/app/hackeris/hoa/control/HoaControlService.kt` | Android foreground service（设置开发者开关控制） |
| `app/src/main/java/app/hackeris/hoa/control/HoaControlServer.kt` | Ktor REST server（默认 8711） |
| `app/src/main/java/app/hackeris/hoa/control/DebugCommandHandler.kt` | 命令/HTTP 路由 |
| `app/src/main/java/app/hackeris/hoa/debug/AndroidDebugControlBackend.kt` | 主进程 → `:hapN` 代理转发（抽象 Unix socket） |
| `app/src/main/java/app/hackeris/hoa/debug/HoaDebugAgent.kt` | HAP 进程内代理（UI 线程执行树遍历与 PixelCopy） |
| `app/src/main/cpp/hoa_debug_bridge.cpp` | `libhoa_debug.so`：ArkUI `GetArkUIAnyFullNodeAPI` 树遍历 JNI |
| `scripts/debug_ctl.py` | CLI（`ping` / `slots` / `tree` / `screenshot`） |

操作步骤见 [AI 操控 HOA 实机指南](docs/AI_CONTROL.md)，接口和返回字段见[调试协议](docs/debug-control-protocol.md)和[调试 Skill](.agents/skills/hoa-debug-control/SKILL.md)。

---

## 已知问题

1. **DOSBox-X (zbox) 堆内存破坏 (2026-06-06 深度诊断)**:
   - **现象**: zbox 在 HOA 上崩溃率 ~85-100%，崩溃位置随机（libbinder、libc.so strcasecmp、libarkui_android.so、jemalloc extent tree 等）
   - **根因**: zbox 自身存在 double-free 和 use-after-free 问题（非 buffer overflow），通过 `malloc_bridge.c` 中 `-DMALLOC_CANARY_DEBUG` 的 heap canary 检测到 FRONT canary 被破坏（值出现 0xffffffffffffffff、0x0000000000000001 等），但 TAIL canary 从未被触发
   - **排除 libb.so**: 15/15 次崩溃中 libb.so 仅在 #15 帧作为线程入口出现，不在任何活跃崩溃栈中。jemalloc extent tree 崩溃表明堆元数据被 zbox 代码破坏
   - **诊断工具**: `malloc_bridge.c` 内置 `MALLOC_CANARY_DEBUG` 宏，启用后每个 malloc/free 加 header+footer canary，在 free 时检测 double-free、underflow、overflow。启用方式：`Makefile.musl_bridge` 的 `CFLAGS_BRIDGE` 添加 `-DMALLOC_CANARY_DEBUG`
   - **故障地址特征**: 多次崩溃的 fault addr 解码为 ASCII 字符串片段（`[33-32-9`、`A32 colu`、`Files=tk`），指向 zbox 配置解析代码
5. **native-example 信号崩溃 (已修复, 2026-06-05)**:
   - **现象1 (sigqueue_action)**: SIGUSR2 handler 收到 siginfo_t 指针 0x80 (=128=sizeof(siginfo_t))，ldr w8,[x8,#0x18] 崩溃在 `info->si_value.sival_int`
   - **根因1**: OHOS clang (C++ mode) 的 designated initializer bug — 当 struct sigaction 用 `.sa_sigaction=..., .sa_flags=SA_SIGINFO` 初始化但跳过 sa_mask 成员时，compiler 忽略 `.sa_flags` 赋值，导致 SA_SIGINFO 未设置。kernel 按单参数 handler 调用，x1 寄存器不是 siginfo_t* 而是 ucontext 偏移。
   - **根因2**: signal_bridge.c 未设置 SA_RESTORER flag。没有 SA_RESTORER 时，某些 Android vendor kernel 的 VDSO 默认 restorer 会损坏 siginfo_t 指针。
   - **修复**: (1) native-example 所有 sigaction 改用显式成员赋值替代 designated initializer；(2) signal_bridge.c 始终设置 SA_RESTORER，restorer 根据 SA_SIGINFO 选择 __restore_rt/__restore（对齐 musl sigaction.c）。
   - **现象2 (sigsuspend)**: intermittent sp≈0x88 栈指针损坏 — 后确认是测试脚本误报（等待时间不足 4s）。

2. **Scudo 兼容性**: 不同 Android 版本/厂商的 scudo 版本差异可能导致 TLS slot 初始化行为不同。
3. **dlsym(RTLD_NEXT) 厂商差异**: 部分厂商 dynamic linker 对 RTLD_NEXT 实现不同。
4. **内存压力**: 每个 HAP 启动一个独立进程，多 HAP 同时运行内存压力较大。

---

## Git 仓库

- **HOA (Monorepo)**: 单一仓库管理 Android Host (`app/`) 与裁剪后的 ArkUI-X 引擎 (`arkui-x/`)，脱离上游独立演进。
