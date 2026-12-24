# Building HOA（本机直接构建指南）

HOA 采用 Monorepo 结构，Android 宿主和裁剪版 ArkUI-X 源码都在同一个仓库内（`arkui-x/`）。本指南面向**直接在 Linux 本机（Ubuntu / Fedora）编译**的场景，也可以在无法嵌套 Docker 的容器（DinD）中使用。

> 如果使用 Docker，直接看 [README](../README.md#从头配置编译环境) 和 [Docker 进阶文档](docker-build.md)。

**总体顺序**（从上到下依次执行，不需要来回跳）：

`安装系统依赖` → `克隆仓库` → `安装 JDK / Android SDK / NDK` → `下载 ArkUI-X 工具链` → `首次编译 ArkUI-X` → `同步、编译 libb.so 并打包 APK`

首次完整编译耗时较长，建议预留 **50 GB** 磁盘空间。

---

## Step 1：安装系统依赖

### Ubuntu / Debian

```bash
sudo apt-get update && sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    bash ca-certificates curl file git git-lfs gnupg jq patch rsync wget xz-utils zip unzip \
    openjdk-17-jdk-headless python3 python3-pip python3-venv ruby \
    bison build-essential ccache cmake flex g++-multilib gcc-multilib gperf m4 ninja-build \
    lib32ncurses-dev lib32z1-dev libc6-dev-i386 libgl1-mesa-dev libx11-dev \
    libxml2-utils xsltproc zlib1g-dev
```

### Fedora

```bash
sudo dnf install -y \
    bash ca-certificates curl file git git-lfs gnupg2 jq patch rsync wget xz zip unzip \
    java-17-openjdk-devel python3 python3-pip ruby \
    bison gcc gcc-c++ make ccache cmake flex gperf m4 ninja-build \
    ncurses-devel zlib-devel mesa-libGL-devel libX11-devel \
    libxml2 libxslt glibc-devel libstdc++-devel libstdc++-static
```

---

## Step 2：克隆仓库

```bash
git clone https://github.com/icewithcola/HOA.git HOA
cd HOA
```

> 下面所有命令默认都在仓库根目录 `HOA/` 下执行。

---

## Step 3：配置 Java 与 Android SDK / NDK

`app/build.gradle.kts` 未硬编码 `ndkVersion`，AGP `8.2.2` 默认使用 NDK `25.1.8937393`（早期基线文档曾记录 `21.3.6528147`；`compileSdk = 34`、`minSdk = 30`、`targetSdk = 33`、CMake `3.22.1`）。ArkUI-X 的 AOSP 配置（`arkui-x/build_plugins/config/aosp/config.gni`）默认使用 `platforms/android-26`、`build-tools/28.0.3` 与 `ndk/21.3.6528147`；`libb.so`（musl ABI bridge）需要 NDK 28+（`28.2.13676358`）；`scripts/release.sh` 验签使用 `build-tools/34.0.0/apksigner`。

统一安装到 `hoa-build/android-sdk`（与 `scripts/release.sh` 默认路径一致）：

```bash
mkdir -p hoa-build/{android-sdk,home,gradle-home}
curl -fSL -o /tmp/cmdline-tools.zip https://dl.google.com/android/repository/commandlinetools-linux_latest.zip
rm -rf /tmp/cmdline-tools-unpack hoa-build/android-sdk/cmdline-tools/latest
mkdir -p /tmp/cmdline-tools-unpack hoa-build/android-sdk/cmdline-tools
unzip -q /tmp/cmdline-tools.zip -d /tmp/cmdline-tools-unpack
mv /tmp/cmdline-tools-unpack/cmdline-tools hoa-build/android-sdk/cmdline-tools/latest
rm -rf /tmp/cmdline-tools.zip /tmp/cmdline-tools-unpack

export JAVA_HOME=$(dirname $(dirname $(readlink -f $(command -v javac))))
export ANDROID_HOME="$PWD/hoa-build/android-sdk"
export ANDROID_NDK_HOME="$PWD/hoa-build/android-sdk/ndk/28.2.13676358"
export GRADLE_USER_HOME="$PWD/hoa-build/gradle-home"
export PATH="${JAVA_HOME}/bin:${ANDROID_HOME}/platform-tools:${PATH}"
echo "sdk.dir=$PWD/hoa-build/android-sdk" > local.properties

yes | hoa-build/android-sdk/cmdline-tools/latest/bin/sdkmanager \
    --sdk_root="$ANDROID_HOME" --licenses > /dev/null
hoa-build/android-sdk/cmdline-tools/latest/bin/sdkmanager \
    --sdk_root="$ANDROID_HOME" \
    "platform-tools" \
    "platforms;android-26" \
    "platforms;android-34" \
    "build-tools;28.0.3" \
    "build-tools;34.0.0" \
    "cmake;3.22.1" \
    "ndk;21.3.6528147" \
    "ndk;25.1.8937393" \
    "ndk;28.2.13676358"
```

---

## Step 4：下载 ArkUI-X 预编译工具链

下载 Clang、GN、Ninja 等构建工具到 `arkui-x/prebuilts/`：

```bash
(cd arkui-x && bash build/prebuilts_download.sh --build-arkuix)
```

> 如遇证书校验问题，可追加 `--skip-ssl`。

---

## Step 5：首次编译 ArkUI-X

仅编译 `arm64`（跳过 32 位 arm 和 x86_64 模拟器，大幅节省时间），产物输出到 `arkui-x/out/arkui-x/aosp_clang_arm64_release/`：

```bash
(cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
```

> 若确实需要多架构，去掉 `--gn-args 'build_target_arch="arm64"'`。

---

## Step 6：同步、编译 `libb.so` 并打包 APK

### 方式 A：一键完成（推荐）

执行后会自动完成 `libb.so` 编译、ArkUI-X 产物同步和签名 Debug/Release APK 打包（产物在 `build/release/`）：

```bash
BUILD_MODE=local ./scripts/release.sh --dry-run
```

> `--dry-run` 会实际完成编译与打包，仅跳过上传 GitHub Release。若没有配置 git `origin` 远端，请在命令前加 `GITHUB_REPO=所有者/仓库名`。

### 方式 B：手动分步

如果你想单独控制每一步（例如只调试 Debug APK）：

```bash
# 1. 编译 libb.so（输出到 app/src/main/jniLibs/arm64-v8a/libb.so）
bash app/src/main/cpp/build_musl_bridge.sh

# 2. 同步 ArkUI-X 产物（.so、资源、jar 等）
./scripts/sync_arkui_x.sh

# 3. 打包 Debug APK（输出到 app/build/outputs/apk/debug/app-debug.apk，约 108 MB）
./gradlew assembleDebug
```

> `libb.so` 使用 NDK 28+（`$ANDROID_NDK_HOME`）和 `arkui-x/third_party/musl`（可通过 `MUSL` 覆盖），与 APK CMake 工具链相互独立。`sync_arkui_x.sh` 默认读取 `arkui-x/out/arkui-x/aosp_clang_arm64_release`（可通过 `ARKUI_BUILD` 覆盖）。

---

## 日常增量编译

首次编译完成后，新开终端记得先重新 `export` Step 3 中的 `JAVA_HOME` / `ANDROID_HOME` / `ANDROID_NDK_HOME` / `GRADLE_USER_HOME`。

### 只改了 Java / Kotlin 或 APK CMake 代码

```bash
BUILD_MODE=local ./scripts/release.sh --dry-run --skip-arkui --skip-libb
# 或直接：
./gradlew assembleDebug && adb install -r app/build/outputs/apk/debug/app-debug.apk
```

### 只改了 musl bridge（`libb.so`）

```bash
bash app/src/main/cpp/build_musl_bridge.sh
./gradlew assembleDebug
```

### 只改了 ArkUI-X C++ 代码

```bash
(cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
./scripts/sync_arkui_x.sh --so-only
./gradlew assembleDebug
```

### 修改了 JSVM 或 QuickJS

`libjsvm.so` 由 APK CMake 目标 `jsvm` 构建，QuickJS 源码随仓库提供。可先运行 [JSVM 主机回归与 ARM64 单目标构建](JSVM.md)，再用 `./gradlew assembleDebug` 打包。

---

## 目录结构

| 路径 | 说明 |
|---|---|
| `app/` | Android 宿主应用源码、JNI 桥接（`app/src/main/cpp/`）与同步产物目录 |
| `arkui-x/` | 内嵌裁剪版 ArkUI-X 源码树（含 HOA 定制适配与 `third_party/musl`） |
| `scripts/` | 构建发布（`release.sh`、`release_stats.py`）、产物同步（`sync_arkui_x.sh`）、兼容层生成（`gen_ohos_compat.py`）与 `.so` 热替换（`patch_so.sh`、`quick_libb.sh`）脚本 |
| `.agents/skills/*/scripts/` | 实机操控与调试 CLI 脚本（`hap_ctl.py`、`debug_ctl.py`、`deviceinfo_ctl.py`、`sensor_ctl.py`、`vibrator_ctl.py`、`log_ctl.py`、`hook_ctl.py`） |
| `docs/` | 构建、Diff 目录、JSVM、实机指南、协议参考与诊断文档（总览见 [`docs/README.md`](README.md)） |
