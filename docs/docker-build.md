# Docker Build Workflow

本文档记录在宿主机上使用 `hoa-builder:ubuntu22` Docker 镜像进行 HOA 增量编译、签名打包、单元测试与设备安装的完整工作流，可直接复用。

---

## 1. 环境与目录布局

### 镜像与 Dockerfile

- **Docker 镜像**: `hoa-builder:ubuntu22`（基于 `ubuntu:22.04`，Dockerfile 位于[仓库根目录](../Dockerfile)）
- **内置工具**: `openjdk-17-jdk`、`ninja-build`、`python3`、`build-essential`、`ccache`、`git`、`git-lfs`、`rsync` 等

### 宿主机目录挂载

在仓库根目录执行 Docker 命令，将当前目录挂载到容器内相同路径（`"$PWD:$PWD"`），以兼容 `out/arkui-x/` 中 GN/Ninja 生成的绝对路径：

| 宿主机路径 | 容器内路径 | 用途 |
|---|---|---|
| `"$PWD"`（仓库根目录） | `"$PWD"` | HOA 仓库根目录（含 `hoa-build/`） |

`hoa-build/` 子目录说明：

| 目录 | 说明 |
|---|---|
| `android-sdk/` | Android SDK（含 `build-tools/28.0.3`、`34.0.0`，`platforms/android-34`，`platform-tools/adb`，以及 NDK `21.3.6528147`、`25.1.8937393`、`28.2.13676358`） |
| `gradle-home/` | Gradle 缓存与 wrapper 分发目录（`GRADLE_USER_HOME`） |
| `arkui-x-hoa/` | 已配置并编译完成的 ArkUI-X 构建树（产物在 `out/arkui-x/aosp_clang_arm64_release/`） |
| `home/` | 容器内 `HOME`（含 `.ccache`、`.npm`、`.gitconfig` 等） |

如使用仓库根目录的 `local.properties`，请配置：

```properties
sdk.dir=hoa-build/android-sdk
```

### 通用 Docker 运行模板

在仓库根目录运行：

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD" \
  -e HOME="$PWD/hoa-build/home" \
  -e GRADLE_USER_HOME="$PWD/hoa-build/gradle-home" \
  -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  -e ANDROID_NDK_HOME="$PWD/hoa-build/android-sdk/ndk/28.2.13676358" \
  hoa-builder:ubuntu22 \
  bash -c '<command>'
```

> **注意**: 不要额外传 `-u $(id -u):$(id -g)`，否则会因 `gradle-home/` 与 `app/build/` 的容器 UID 权限映射导致 `Permission denied`。如需在 Docker 内同时运行较长任务，建议加上 `--no-daemon` 运行 `./gradlew`。

如需重建镜像：

```bash
docker build -t hoa-builder:ubuntu22 - < Dockerfile
```

---

## 2. ArkUI-X C++ 增量编译与同步

修改 `hoa-build/arkui-x-hoa` 中的 ArkUI-X C++ 代码后，直接用 `ninja` 增量编译并同步 `.so` 到 HOA：

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD" \
  -e HOME="$PWD/hoa-build/home" \
  hoa-builder:ubuntu22 \
  bash -c '
    ninja -C hoa-build/arkui-x-hoa/out/arkui-x && \
    ARKUI_BUILD=hoa-build/arkui-x-hoa/out/arkui-x/aosp_clang_arm64_release \
      ./scripts/sync_arkui_x.sh --so-only
  '
```

- 如果还修改了 ArkUI-X 的 JAR / 资源 / fonts / ICU / `.abc`，去掉 `--so-only`，直接运行 `./scripts/sync_arkui_x.sh`（可用 `--dry-run` 预览）。

---

## 3. 编译 `libb.so`（如有修改）

修改 `app/src/main/cpp/` 下的 musl ABI bridge 代码后，使用 NDK 28+ (`28.2.13676358`) 编译 `libb.so`：

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD/app/src/main/cpp" \
  -e ANDROID_NDK_HOME="$PWD/hoa-build/android-sdk/ndk/28.2.13676358" \
  -e MUSL="$PWD/hoa-build/arkui-x-hoa/third_party/musl" \
  hoa-builder:ubuntu22 \
  bash build_musl_bridge.sh
```

产物输出到 `app/src/main/jniLibs/arm64-v8a/libb.so`。

> 如需使用仓库内置的 `arkui-x/third_party/musl`，将 `MUSL` 改为 `"$PWD/arkui-x/third_party/musl"` 即可。

---

## 4. APK 构建与签名

### 仓库签名配置

`app/build.gradle.kts` 中已定义 `shared` 签名配置，并同时绑定到 `debug` 和 `release` 两个 `buildTypes`：

| 字段 | 值 |
|---|---|
| `storeFile` | `app/hoa.jks`（`PKCS12`） |
| `storePassword` | `hoa123456` |
| `keyAlias` | `hoa` |
| `keyPassword` | `hoa123456` |
| SHA-256 指纹 | `E9:D1:1D:87:2F:DC:8F:63:EF:DB:92:B7:E7:BB:54:7E:27:87:FC:BB:9A:A8:A0:BA:1C:99:8E:EB:8F:DD:03:59` |

因此 `./gradlew assembleDebug` 和 `./gradlew assembleRelease` 都会自动使用 `app/hoa.jks` 完成签名，无需额外手动签名。

### 日常编译

首次初始化见 [README](../README.md#docker-编译)。已有 Ninja 构建树时，以下命令会增量编译并同步 ArkUI-X、构建 libb.so、打包 Debug 和 Release APK，不发布到 GitHub。

```bash
./scripts/release.sh --dry-run
```

### 仅构建 Debug APK

以下 Gradle 命令复用已有的引擎和 libb.so 产物。

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD" \
  -e HOME="$PWD/hoa-build/home" \
  -e GRADLE_USER_HOME="$PWD/hoa-build/gradle-home" \
  -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  hoa-builder:ubuntu22 \
  ./gradlew assembleDebug --no-daemon
```

产物：`app/build/outputs/apk/debug/app-debug.apk`

### 构建 Release APK（已签名）

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD" \
  -e HOME="$PWD/hoa-build/home" \
  -e GRADLE_USER_HOME="$PWD/hoa-build/gradle-home" \
  -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  hoa-builder:ubuntu22 \
  ./gradlew assembleRelease --no-daemon
```

产物：`app/build/outputs/apk/release/app-release.apk`

### 使用 `apksigner` 验证或手动重签名（可选）

```bash
# 验证 APK 签名与证书指纹
hoa-build/android-sdk/build-tools/34.0.0/apksigner verify \
  --print-certs \
  app/build/outputs/apk/release/app-release.apk

# 如需手动对未签名/修改后的 APK 签名
hoa-build/android-sdk/build-tools/34.0.0/apksigner sign \
  --ks app/hoa.jks \
  --ks-key-alias hoa \
  --ks-pass pass:hoa123456 \
  --key-pass pass:hoa123456 \
  /path/to/app.apk
```

---

## 5. 在 Docker 内运行单元测试

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD" \
  -e HOME="$PWD/hoa-build/home" \
  -e GRADLE_USER_HOME="$PWD/hoa-build/gradle-home" \
  -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  hoa-builder:ubuntu22 \
  ./gradlew testDebugUnitTest --no-daemon
```

运行单个测试类或方法：

```bash
./gradlew testDebugUnitTest --tests "app.hackeris.hoa.hap.HapBundleLoaderTest" --no-daemon
```

---

## 6. 安装到设备

在宿主机直接使用 `adb`（或使用 `hoa-build/android-sdk/platform-tools/adb`）覆盖安装：

```bash
# 安装 Debug APK
hoa-build/android-sdk/platform-tools/adb install -r \
  app/build/outputs/apk/debug/app-debug.apk

# 安装 Release APK
hoa-build/android-sdk/platform-tools/adb install -r \
  app/build/outputs/apk/release/app-release.apk
```
