# HOA — Harmony on Android

在 Android 设备上运行 OpenHarmony / HarmonyOS HAP 应用。

**HOA 是一个正在开发中的实验性项目**，目标是让 HarmonyOS 的 HAP 应用包无需修改即可在 Android 设备上运行。目前已完成核心运行时搭建，ArkTS 页面渲染和原生 `.so` 加载均已验证通过，但大量系统 API 尚未实现，兼容性有限。

## 支持到什么程度

| 能力 | 状态 | 说明 |
|------|------|------|
| ArkTS 页面渲染 | 支持 | SurfaceView + Skia，SDK 5.0/6.0 ABC 格式兼容 |
| HAP / APP 安装与启动 | 支持 | ZIP 解析、流式解压、多进程槽位管理（10 槽，支持含 HSP 的 `.app` 包） |
| `resources.index` 解析 | 支持 | V1（OHOS 5.0）和 V2（SDK 6.0）双版本 |
| 原生 `.so` 加载 | 支持 | 无 RUNPATH 的闭源 `.so` 拓扑依赖加载 + musl ABI bridge（`libb.so`） |
| 原生 JSVM | 部分 | [QuickJS 兼容层](docs/JSVM.md) 支持动态脚本、回调和 Promise，WebAssembly、快照和调试器待实现 |
| C++ STL（`libc++_shared`） | 支持 | `std::string`/`vector`/`map`/`thread`/exception/RTTI 等全部通过 |
| HDC 协议 | 支持 | TCP `8710`，支持 install/uninstall/shell/file send，DevEco Studio 可识别为设备 |
| 权限映射 | 部分 | 普通权限自动映射（`INTERNET` 等），危险权限需手动处理 |
| 生命周期 | 部分 | `onCreate`/`onResume`/`onPause`/`onDestroy` 已对接，部分中间状态未实现 |
| HDS 组件 | 部分 | 70+ 导出 mock，功能正确但视觉与原版差异较大 |
| Bundle Manager | 部分 | 已通过 `libbundle_bundlemanager.so` shim 基于 `module.json` 与 SHM 签名覆写提供部分查询；完整系统 Bundle Manager 服务未实现（部分路径仍会有 `bundleInfo_ is nullptr` 警告） |
| 后台能力 / Service | 不支持 | 未实现 |
| 分布式 / 多设备 | 不支持 | 未实现 |

## 已知限制

HOA 仍在早期开发阶段，以下为已知限制：

- **HAP 兼容性**：目前只有部分 HAP 能正常运行。依赖未实现系统 API 的 HAP 会白屏或崩溃。
- **性能**：ArkUI-X 渲染管线未经优化，复杂页面可能卡顿。
- **内存**：每个 HAP 启动一个独立进程，多 HAP 同时运行内存压力较大。
- **稳定性**：长时间运行可能出现资源泄漏，建议测试后重启 app。
- **安全性**：HDC daemon（默认 `8710` 端口）与 HOA 控制服务（默认 `8711` 端口）均无认证机制，仅适合开发调试和可信网络使用，不要在生产环境启用。

## 原理

HOA 基于 ArkUI-X 的 Android 构建体系，将裁剪后的 ArkUI-X 源码直接集成在 `arkui-x/` 目录中（Monorepo，无需 `repo` 工具），通过定向适配使运行时能够加载并执行 OHOS 原生格式的 HAP：

- **ArkTS 渲染**：ETS VM 执行 `modules.abc` 字节码，ACE 引擎将 UI 树渲染到 Android `SurfaceView`
- **原生 `.so` 支持**：通过 `libb.so`（musl ABI bridge）在 Android bionic 上运行 OHOS 闭源 `.so`；ELF patch 将 `DT_NEEDED libc.so` 替换为 `libb.so`；`elf_load_with_deps` 对无 `RUNPATH` 的 `.so` 做拓扑依赖加载
- **HDC 协议**：实现 OHOS HDC daemon，支持 DevEco Studio 设备识别与一键部署

```
┌─────────────────────────────────┐
│  HAP (entry.hap)                │
│  ├── module.json                │
│  ├── ets/modules.abc            │  ← OHOS 原生字节码
│  ├── libs/arm64-v8a/*.so        │  ← OHOS 闭源 .so（musl ABI）
│  ├── resources.index            │
│  └── resfile/                   │
└──────────┬──────────────────────┘
           │ HapInstaller 解压 + ELF patch (libc.so → libb.so)
           ▼
┌─────────────────────────────────┐
│  HOA Application                │
│  ├── StageApplication           │  ← ArkUI-X Android 适配器
│  ├── libarkui_android.so        │  ← 内嵌 ETS VM + ACE 渲染引擎
│  ├── libjsvm.so                 │  ← 原生 OH_JSVM_* 调用 → QuickJS
│  ├── libb.so (musl bridge)      │  ← musl ABI 桥接（pthread/stdio/dirent/signal）
│  └── OHOS HAP Mode Patches      │  ← 内置 arkui-x/ 定向适配
└──────────┬──────────────────────┘
           │
           ▼
┌─────────────────────────────────┐
│  Android SurfaceView            │
│  └── Hello World (ArkUI)        │
└─────────────────────────────────┘
```

关键机制：Java 层在 `StageApplication.onCreate()` 之后调用 `setOhosHapMode(true)` 设置环境变量，经 JNI 传入 ETS VM，在模块路由时激活 OHOS 兼容路径（自动适配 SDK 5.0/6.0 ABC record 名格式差异），使 ArkUI-X 能正确加载 OHOS 编译的 ABC 文件。

## Docker 编译

在 Linux x86_64 上，从仓库根目录执行。宿主机需要 Docker、Bash、Git、curl、jq 和 Python 3。首次构建建议预留至少 50 GB 空间。

### 已有构建环境

如果旧镜像报缺少 `rsync`，先用仓库根目录的 [Dockerfile](Dockerfile) 重建同名镜像。已有 SDK、Ninja 产物和 Gradle 缓存保留在宿主机上。

```bash
docker build -t hoa-builder:ubuntu22 - < Dockerfile
```

日常增量编译只需运行以下命令。**保留 `--dry-run`，它会实际编译并跳过 GitHub 发布。**

```bash
./scripts/release.sh --dry-run
```

脚本默认只使用仓库内的 `arkui-x/`。它在 `arkui-x/out/arkui-x` 执行 Ninja 并同步引擎产物，再使用 `arkui-x/third_party/musl` 编译 `libb.so`，最后打包 APK。签名后的 Debug、Release APK 位于 `build/release/`。

缺少 `build.ninja` 时脚本会报错退出，请先完成[首次初始化](#首次初始化)。旧构建机无需移动或删除 `hoa-build/arkui-x-hoa`，但请清除环境变量或 `.env` 中指向旧树的 `ARKUI_OUT_DIR`、`ARKUI_BUILD_DIR` 和 `MUSL_DIR`。如需显式使用外部构建树，参见 [.env.example](.env.example)。

仅修改 APK 层且已有引擎和桥接库产物时，可运行 `./scripts/release.sh --dry-run --skip-arkui --skip-libb`。

### 首次初始化

1. 执行上面的 `docker build`。将 Linux 版 Android SDK 安装到 `hoa-build/android-sdk`。镜像不包含 SDK。使用 Android 命令行工具的 `sdkmanager` 安装组件，按提示接受许可。

```bash
mkdir -p hoa-build/{android-sdk,home,gradle-home}
sdkmanager --sdk_root="$PWD/hoa-build/android-sdk" \
  "platform-tools" "platforms;android-34" "build-tools;28.0.3" "build-tools;34.0.0" \
  "cmake;3.22.1" "ndk;21.3.6528147" "ndk;25.1.8937393" "ndk;28.2.13676358"
```

其中 `ndk;28.2.13676358` 用于编译 `libb.so`，`ndk;25.1.8937393` 为 AGP `8.2.2` 默认 NDK（及 [JSVM 独立构建](docs/JSVM.md) 实测版本），`ndk;21.3.6528147` 仅用于兼容早期构建基线（`app/build.gradle.kts` 未硬编码 `ndkVersion`）。

2. 若已有 `local.properties`，确保 `sdk.dir` 指向 `hoa-build/android-sdk`。在容器中下载工具链并首次编译仓库内的 ArkUI-X，保持宿主机和容器的源码绝对路径一致。

```bash
docker run --rm -v "$PWD:$PWD" -w "$PWD/arkui-x" \
  -e HOME="$PWD/hoa-build/home" -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  hoa-builder:ubuntu22 bash -ec '
    bash build/prebuilts_download.sh --build-arkuix
    ./build.sh --product-name arkui-x --target-os android --gn-args "build_target_arch=\"arm64\""
  '
```

3. 回到宿主机执行 `./scripts/release.sh --dry-run` 完成同步和打包。脚本默认从 Git 的 `origin` 识别仓库，没有配置远端时需设置 `GITHUB_REPO=所有者/仓库名`。本地编译无需 GitHub 令牌。

更多说明见 [Docker 分步操作](docs/docker-build.md) 和 [本地构建指南](docs/BUILD.md)。

### 签名说明

项目使用仓库内置的固定共享签名证书（[`app/hoa.jks`](app/hoa.jks)），`debug` 与 `release` 构建类型共用同一套 `signingConfig`（alias：`hoa`，store/key password：`hoa123456`），以确保不同构建环境及 Debug/Release 安装包之间可直接覆盖安装、保持签名一致。由于本项目完全开源，证书及配置直接随仓库提供，无需额外配置本地密钥。

## 运行

- **生产模式**：MainActivity → Install HAP（选择文件）→ 点击启动
- **开发测试**：`adb shell am start -n app.hackeris.hoa/.DevTestActivity --ez autoLaunch true`

要求：Android 11+（`minSdk = 30`），`arm64-v8a` 设备。

### 用 AI 操控 HOA

在仓库中打开 AI 编程助手，连接已授权 adb 的测试机，开启 HOA 设置中的「HOA 控制」。可直接交给助手这样的任务：

> 按 [AI 操控 HOA 实机指南](docs/AI_CONTROL.md) 检查当前前台 HAP，保存组件树和截图，指出“设置”按钮的位置。保持页面不变。

指南还涵盖部署 HAP、点击验证、模拟传感器与恢复测试环境。各 Skill 的完整 CLI 文档与脚本位于 [`.agents/skills/`](.agents/skills/)。控制服务无需认证，请在可信网络使用。

### HiLog 隐私内容

在 HOA 设置中切换「显示 HiLog 隐私内容」。默认关闭，设置会保存，切换后立即应用到运行中的 HAP 新日志。开启后，ArkTS HiLog 和原生 `OH_LOG_Print` 输出到 Logcat 的隐私参数会以原值显示。

按[实机指南](docs/AI_CONTROL.md)建立转发后，可查询开关。临时修改时记录并恢复原值。

```bash
python3 .agents/skills/hoa-control/scripts/log_ctl.py --port "$PORT" private-logs
python3 .agents/skills/hoa-control/scripts/log_ctl.py --port "$PORT" private-logs on
python3 .agents/skills/hoa-control/scripts/log_ctl.py --port "$PORT" private-logs off
```

HTTP 客户端可用 `GET /settings` 读取 `data.showPrivateLogs`，并用 `POST /settings` 提交 `{"showPrivateLogs":true}` 或 `{"showPrivateLogs":false}`。

## 致谢

感谢 QuickJS 为原生 JSVM 接口提供 JavaScript 引擎。HOA 的早期版本来自上游 HOA 项目（作者 hackeris），感谢其为项目打下的基础；也感谢 ArkUI-X 与 OpenHarmony 社区的开源贡献。

## [相关文档](docs/README.md)

- [构建指南](docs/BUILD.md) · [Docker 构建](docs/docker-build.md) · [AI 实机操控](docs/AI_CONTROL.md)
- [JSVM 与 QuickJS](docs/JSVM.md) — 调用路径、测试命令、兼容范围与开发清单
- [ArkUI-X 补丁](docs/ARKUI-X_PATCHES.md) — ArkTS 加载与平台适配
- [技术文档索引](agents/SUMMARY.md) · [开发任务指南](agents/README.md) · [AI 开发入口](AGENTS.md)
