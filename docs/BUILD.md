# Building HOA

HOA 采用 Monorepo 结构，将定制裁剪后的 ArkUI-X 源码直接集成在 `arkui-x/` 目录中，无需 `repo` 工具即可通过 `git clone` 一次性获取全部源码。

构建流程：

- **Docker 增量构建：** 首次初始化后执行 `./scripts/release.sh --dry-run`，详见 [README](../README.md#从头配置编译环境)。
- **分步构建：** `prebuilts_download.sh` → `arkui-x/build.sh` → `build_musl_bridge.sh` → `sync_arkui_x.sh` → `gradlew assembleDebug`

耗时数小时不等，磁盘需求约 30–50GB（源码 + 预编译工具链 + 产物）。

---

> **前置参考**: 构建前建议阅读 [ArkUI-X 开发准备](https://gitcode.com/arkui-x/docs/blob/master/zh-cn/framework-dev/quick-start/start-overview.md)，了解基本概念和环境要求。

## 前提条件

### 系统依赖

**Ubuntu / Debian**：

```bash
sudo apt-get update && sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    bash ca-certificates curl file git git-lfs gnupg jq patch rsync wget xz-utils zip unzip \
    openjdk-17-jdk-headless python3 python3-pip python3-venv \
    bison build-essential ccache cmake flex g++-multilib gcc-multilib gperf m4 ninja-build \
    lib32ncurses-dev lib32z1-dev libc6-dev-i386 libgl1-mesa-dev libx11-dev \
    libxml2-utils xsltproc zlib1g-dev
```

**Fedora**：

```bash
sudo dnf install -y \
    bash ca-certificates curl file git git-lfs gnupg2 jq patch rsync wget xz zip unzip \
    java-17-openjdk-devel python3 python3-pip \
    bison gcc gcc-c++ make ccache cmake flex gperf m4 ninja-build \
    ncurses-devel zlib-devel mesa-libGL-devel libX11-devel \
    libxml2 libxslt glibc-devel libstdc++-devel
```

### Java

上面的系统依赖已安装 JDK 17，在仓库根目录配置 `JAVA_HOME`：

```bash
export JAVA_HOME=$(dirname $(dirname $(readlink -f $(command -v javac))))
export PATH="${JAVA_HOME}/bin:${PATH}"
```

### Android SDK 与 NDK

APK 构建配置（`app/build.gradle.kts`）未硬编码 `ndkVersion`，AGP `8.2.2` 默认使用 NDK `25.1.8937393`（早期基线文档曾记录 `21.3.6528147`；`compileSdk = 34`、`minSdk = 30`、`targetSdk = 33`、CMake `3.22.1`）。同时 `libb.so`（musl ABI bridge）需要 NDK 28+（`28.2.13676358`），`scripts/release.sh` 验签使用 `build-tools/34.0.0/apksigner`。

建议统一安装到 `hoa-build/android-sdk`（与 `scripts/release.sh` 默认路径一致），在仓库根目录执行：

```bash
mkdir -p hoa-build/{android-sdk,home,gradle-home}
curl -fSL -o /tmp/cmdline-tools.zip https://dl.google.com/android/repository/commandlinetools-linux_latest.zip
rm -rf /tmp/cmdline-tools-unpack hoa-build/android-sdk/cmdline-tools/latest
mkdir -p /tmp/cmdline-tools-unpack hoa-build/android-sdk/cmdline-tools
unzip -q /tmp/cmdline-tools.zip -d /tmp/cmdline-tools-unpack
mv /tmp/cmdline-tools-unpack/cmdline-tools hoa-build/android-sdk/cmdline-tools/latest
rm -rf /tmp/cmdline-tools.zip /tmp/cmdline-tools-unpack

export ANDROID_HOME="$PWD/hoa-build/android-sdk"
export ANDROID_NDK_HOME="$PWD/hoa-build/android-sdk/ndk/28.2.13676358"
export GRADLE_USER_HOME="$PWD/hoa-build/gradle-home"
echo "sdk.dir=$PWD/hoa-build/android-sdk" > local.properties

yes | hoa-build/android-sdk/cmdline-tools/latest/bin/sdkmanager \
    --sdk_root="$ANDROID_HOME" --licenses > /dev/null
hoa-build/android-sdk/cmdline-tools/latest/bin/sdkmanager \
    --sdk_root="$ANDROID_HOME" \
    "platform-tools" \
    "platforms;android-34" \
    "build-tools;28.0.3" \
    "build-tools;34.0.0" \
    "cmake;3.22.1" \
    "ndk;25.1.8937393" \
    "ndk;28.2.13676358"
```

### 一键脚本（`BUILD_MODE=local`）

完成下面的 Step 2–3（生成 `arkui-x/out/arkui-x/build.ninja`）后，可直接用 `release.sh` 的本地模式同步、编 `libb.so` 并打包签名 APK：

```bash
# 完整增量编译并打包（产物在 build/release/）
BUILD_MODE=local ./scripts/release.sh --dry-run

# 仅改了 Android 宿主代码（跳过引擎和桥接库）
BUILD_MODE=local ./scripts/release.sh --dry-run --skip-arkui --skip-libb
```

缺少 `build.ninja` 时脚本默认报错退出，首次构建请按下面分步执行。

---

## 分步构建

## Step 1: 克隆源码

```bash
git clone <HOA_REPO_URL>
cd HOA
```

---

## Step 2: 下载预编译工具链

下载 Clang、GN、Ninja 等构建工具到 `arkui-x/prebuilts/`。

```bash
cd arkui-x
bash build/prebuilts_download.sh --build-arkuix --skip-ssl
cd ..
```

---

## Step 3: 编译 ArkUI-X

编译 Android arm64 产物，输出到 `arkui-x/out/arkui-x/aosp_clang_arm64_release/`。

```bash
cd arkui-x
./build.sh --product-name arkui-x --target-os android
cd ..
```

> 仅编译 arm64（跳过 arm 32-bit 和 x86_64 模拟器），节省约 60% 时间：
> ```bash
> (cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
> ```

---

## Step 4: 编译 libb.so（musl ABI bridge）

编译 musl 子集为 `libb.so`，使 OHOS HAP 的闭源 .so 能够通过 musl ABI 在 Android bionic 上运行。

```bash
export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358
bash app/src/main/cpp/build_musl_bridge.sh
```

产物：`app/src/main/jniLibs/arm64-v8a/libb.so`

> `libb.so` 需要 NDK 28+ 的 aarch64 clang，与 APK CMake 工具链（AGP `8.2.2` 默认 NDK `25.1.8937393`；早期基线文档曾记录 `21.3.6528147`）相互独立。
> `build_musl_bridge.sh` 会检查 `ANDROID_NDK_HOME` 和 `MUSL`（默认 `<repo>/arkui-x/third_party/musl`，可通过环境变量覆盖）。

---

## Step 5: 同步产物到 HOA

将 ArkUI-X 构建的 .so、资源文件、jar 等复制到 HOA 项目对应目录。

```bash
./scripts/sync_arkui_x.sh
```

> 默认从 `arkui-x/out/arkui-x/aosp_clang_arm64_release` 读取产物；如需使用外部目录，可设置 `ARKUI_BUILD=/path/to/out/arkui-x/aosp_clang_arm64_release` 覆盖。

增量构建（仅更新 .so）：

```bash
./scripts/sync_arkui_x.sh --so-only
```

---

## Step 6: 构建 APK

```bash
./gradlew assembleDebug
```

产物: `app/build/outputs/apk/debug/app-debug.apk`（约 108MB，随同步库变化）

---

## 常见工作流

### 修改了 JSVM 或 QuickJS

`libjsvm.so` 由 APK CMake 目标 `jsvm` 构建，QuickJS 源码随仓库提供。可先运行 [JSVM 主机回归与 ARM64 单目标构建](JSVM.md)，再用 `./gradlew assembleDebug` 打包。首次构建完整 APK 需先完成上面的引擎和桥接库同步。

### 完整重建

```bash
# 在仓库根目录执行
export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358
(cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
bash app/src/main/cpp/build_musl_bridge.sh
./scripts/sync_arkui_x.sh
./gradlew assembleDebug
```

### 修改了 ArkUI-X C++ 代码

```bash
(cd arkui-x && ./build.sh --product-name arkui-x --target-os android --gn-args 'build_target_arch="arm64"')
./scripts/sync_arkui_x.sh --so-only
./gradlew assembleDebug
```

### 修改了 musl bridge 源码

```bash
export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358
bash app/src/main/cpp/build_musl_bridge.sh
./gradlew assembleDebug
```

### 修改了 Java/Kotlin 代码

```bash
./gradlew assembleDebug && adb install -r app/build/outputs/apk/debug/app-debug.apk
```

---

## 目录结构

| 路径 | 说明 |
|---|---|
| `app/` | Android 宿主应用源码、JNI 桥接（`app/src/main/cpp/`）与同步产物目录 |
| `arkui-x/` | 内嵌裁剪版 ArkUI-X 源码树（含 HOA 定制适配与 `third_party/musl`） |
| `scripts/` | 构建发布（`release.sh`、`release_stats.py`）、产物同步（`sync_arkui_x.sh`）、兼容层生成（`gen_ohos_compat.py`）与 `.so` 热替换（`patch_so.sh`、`quick_libb.sh`）脚本 |
| `.agents/skills/*/scripts/` | 实机操控与调试 CLI 脚本（`hap_ctl.py`、`debug_ctl.py`、`deviceinfo_ctl.py`、`sensor_ctl.py`、`vibrator_ctl.py`、`log_ctl.py`、`hook_ctl.py`） |
| `docs/` | 构建、补丁、JSVM、实机指南、协议参考与诊断文档（总览见 [`docs/README.md`](README.md)） |
