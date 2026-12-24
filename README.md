# HOA — Harmony on Android

HOA 是一个实验性项目，目标是在 Android 手机上直接安装并运行 OpenHarmony / HarmonyOS 的 `.hap` / `.app` 应用包，无需修改原包。

项目采用单仓库结构，Android 宿主和适配后的 ArkUI-X 引擎源码都在同一个仓库里，克隆一次即可开始编译。

## 目前可以做什么

**已支持**
- 安装并启动 `.hap` 和含 HSP 的 `.app` 应用包（多进程槽位运行，最多 10 个）
- 渲染 ArkTS 页面，支持 SDK 5.0 / 6.0 资源与字节码格式
- 加载应用自带的 ARM64 原生 `.so` 库（含常见 C++ 标准库与部分 JS 脚本运行能力）
- 通过 HDC 协议（默认端口 `8710`）连接 DevEco Studio，安装、卸载、传文件和执行 shell
- 内置开发调试与控制服务（默认端口 `8711`），可查看组件树、截图、管理 HAP 和模拟传感器

**部分支持**
- 应用生命周期、权限映射、HDS 组件和基础 Bundle 信息查询（视觉与部分接口仍和原生系统有差距）

**暂不支持 / 限制**
- 后台 Service、分布式与多设备能力
- 依赖未实现系统 API 的应用可能白屏或崩溃
- 性能与长时间运行稳定性仍在优化中
- 调试端口（`8710` / `8711`）没有认证，仅用于开发测试和可信网络

运行要求：**Android 11+**（`minSdk = 30`）、`arm64-v8a` 设备。

## 从头配置编译环境

推荐使用 **Linux x86_64** 编译机，预留至少 **50 GB** 磁盘空间。

### 1. 安装宿主机基础工具

宿主机需要安装：`docker`、`bash`、`git`、`curl`、`jq`、`python3`。

### 2. 克隆仓库并构建编译镜像

仓库根目录自带 `Dockerfile`（注意大小写，文件名是 `Dockerfile`）：

```bash
git clone <仓库地址> HOA
cd HOA
docker build -t hoa-builder:ubuntu22 - < Dockerfile
```

镜像包含编译所需的 JDK 17、CMake、Ninja、Python、ccache、rsync 等工具，不包含 Android SDK。

### 3. 准备 Android SDK 和 NDK

创建目录：

```bash
mkdir -p hoa-build/{android-sdk,home,gradle-home}
```

将 Android Command-line Tools 解压到 `hoa-build/android-sdk/cmdline-tools/latest/`，然后用其中的 `sdkmanager` 安装所需组件（按提示接受许可）：

```bash
hoa-build/android-sdk/cmdline-tools/latest/bin/sdkmanager \
  --sdk_root="$PWD/hoa-build/android-sdk" \
  "platform-tools" \
  "platforms;android-34" \
  "build-tools;28.0.3" \
  "build-tools;34.0.0" \
  "cmake;3.22.1" \
  "ndk;25.1.8937393" \
  "ndk;28.2.13676358"
```

如需在宿主机直接运行 Gradle，可新建 `local.properties`：

```properties
sdk.dir=hoa-build/android-sdk
```

项目已内置固定签名证书 `app/hoa.jks`，Debug 和 Release 构建都会自动签名，不需要自己配密钥。

## 开始编译

### 首次编译

先在 Docker 中下载 ArkUI-X 工具链并完成首次引擎编译（保持 `-v "$PWD:$PWD"`，让容器内外路径一致）：

```bash
docker run --rm \
  -v "$PWD:$PWD" \
  -w "$PWD/arkui-x" \
  -e HOME="$PWD/hoa-build/home" \
  -e ANDROID_HOME="$PWD/hoa-build/android-sdk" \
  hoa-builder:ubuntu22 bash -ec '
    bash build/prebuilts_download.sh --build-arkuix
    ./build.sh --product-name arkui-x --target-os android --gn-args "build_target_arch=\"arm64\""
  '
```

首次编译耗时较长。完成后回到宿主机仓库根目录，执行打包：

```bash
./scripts/release.sh --dry-run
```

`--dry-run` 会实际完成同步、原生桥接库编译以及签名 APK 打包，只跳过上传 GitHub Release（本地编译不需要 GitHub Token）。产物输出在 `build/release/`。

> 如果仓库没有配置 git `origin` 远端，请在命令前加 `GITHUB_REPO=所有者/仓库名`。

### 日常增量编译

```bash
# 完整增量编译并打包
./scripts/release.sh --dry-run

# 只改了 Android 宿主代码（跳过引擎和桥接库）
./scripts/release.sh --dry-run --skip-arkui --skip-libb
```

### 安装到手机

```bash
hoa-build/android-sdk/platform-tools/adb install -r build/release/*-debug.apk
```

安装后打开 HOA，点击安装 HAP 并选择 `.hap` 文件即可启动。

## 致谢

感谢 QuickJS、ArkUI-X 与 OpenHarmony 社区，以及 HOA 早期作者 hackeris 打下的基础。

## 更多文档

- [文档索引](docs/README.md) · [Docker 分步构建](docs/docker-build.md) · [本地非 Docker 构建](docs/BUILD.md)
- [AI 实机操控指南](docs/AI_CONTROL.md) · [Skill 脚本目录](.agents/skills/)
- [AI 开发入口](AGENTS.md) · [技术知识库索引](agents/SUMMARY.md)
