# HarmonyOS NDK Native API 全景

SDK 版本: HarmonyOS 6.x ($OHOS_SDK_HOME/sdk/default/)

## 概述

HarmonyOS NDK 提供两层 native API：

| 层 | 来源 | 目录 | 描述 |
|----|------|------|------|
| **OpenHarmony NDK** | `openharmony/native/sysroot/usr/include/` | 97 个子目录, ~1997 个 .h | 平台基础 API + 设备能力 |
| **HMS NDK** | `hms/native/sysroot/usr/include/` | 20 个子目录 | 华为移动服务专有 API |

下文第一、二节保留早期 SDK 盘点的目录、数量和覆盖标记，供定位 API 域。当前实现请从第三节的源码入口核对。

## HOA 加载机制与 NDK 的关系

ArkTS 的模块导入由 ArkUI-X 插件和 N-API 模块处理。HAP 原生库通过 ELF 的 `DT_NEEDED` 声明库依赖，Android 动态链接器还需解析实际调用的符号。HOA 对 musl 的 `libc.so` 依赖执行 `libb.so` 替换，其他 NDK 调用按库名和符号查找各自实现。

例如，`OH_JSVM_RunScript` 由 APK 内的 `libjsvm.so` 导出，再由 QuickJS 执行脚本。排查时依次检查依赖库、动态符号、返回码和脚本结果。详见 [JSVM 兼容层](../docs/JSVM.md)。

---

## 一、OpenHarmony NDK — 按类别分组

### 类别 A: 已有 HOA 插件覆盖（ArkTS/JS 层）

这些 API 在 ArkUI-X plugins/ 中有对应的 NAPI 模块，JS 层 import 不会报错。但 C 层的 NDK 符号**不一定**被覆盖。

| 域 | 头文件数 | plugins/ 目录 | JS 层 | C NDK 层 | 说明 |
|----|----------|---------------|-------|----------|------|
| hilog | 1 | `hilog/` | ✅ | ✅ (HOA stub) | `OH_LOG_Print` 等 |
| hitrace | 1 | `hitrace_meter/` | ✅ | ❌ | `HiTraceId`, `HiTraceChain` |
| arkui | 15 | `arkui/` | ✅ | ❌ | 声明式 UI C API |
| web | 6 | `web/` | ✅ | ❌ | ArkWeb, scheme handler |
| net | 标准 POSIX | `net/` | ✅ | ❌ | 网络连接管理 |
| i18n | 2 | `i18n/` | ✅ | ❌ | 时区/国际化 |
| accesstoken | 1 | `ability_access_ctrl/` | ✅ | ❌ | 权限检查 |
| notification | 1 | `notification_manager/` | ✅ | ❌ | 通知发布 |
| multimedia | N/A | `multimedia/` | ✅ | ❌ | 音视频播放/编解码 |
| multimodalinput | 4 | `multimodalinput/` | ✅ | ❌ | 键盘/鼠标/触控 |
| common_event | N/A | `common_event_manager/` | ✅ | ❌ | 公共事件 |
| connectivity (BT/WiFi) | N/A | `bluetooth/`, `wifi_manager/` | ✅ | ❌ | 蓝牙/WiFi |
| crypto/framework | N/A | `security/cryptoframework/` | ✅ | ❌ | 加密框架 |
| pasteboard | N/A | `pasteboard/` | ✅ | ❌ | 剪贴板 |
| geo_location | N/A | `geo_location_manager/` | ✅ | ❌ | 位置服务 |
| display | N/A | `display/` | ✅ | ❌ | 屏幕信息 |
| buffer | N/A | `buffer/` | ✅ | ❌ | JS Buffer |

### 类别 B: HAP 常见原生依赖

这些是 HAP .so 最可能链接的库，缺少时会导致 HAP 启动失败。

| 域 | 头文件数 | 关键头文件 | 核心函数前缀 | 对应 .so | 说明 |
|----|---------|-----------|-------------|---------|------|
| **ohaudio/** | 12 | `native_audiorenderer.h`, `native_audiocapturer.h`, `native_audio_manager.h`, `native_audio_stream_manager.h` | `OH_Audio*` | `libohaudio.so` | 音频播放/录制/流管理 |
| **native_drawing/** | 40+ | `drawing_canvas.h`, `drawing_bitmap.h`, `drawing_text_typography.h`, `drawing_path.h`, `drawing_brush.h` | `OH_Drawing_*` | `libnative_drawing.so` | 2D 矢量图形/画布/文本排版 |
| **CryptoArchitectureKit/** | 12 | `crypto_architecture_kit.h`, `crypto_sym_cipher.h`, `crypto_digest.h`, `crypto_signature.h` | `OH_Crypto*` | `libcrypto_architecture_kit.so` | 对称/非对称加密、摘要、签名 |
| **huks/** | 5 | `native_huks_api.h`, `native_huks_param.h`, `native_huks_type.h` | `OH_Huks_*` | `libhuks.so` | 硬件密钥管理 |
| **filemanagement/** | ~10 | `oh_fileio.h`, `oh_file_uri.h`, `oh_environment.h`, `oh_file_share.h` | `OH_File*` | `libohfileio.so` 等 | 文件 I/O, URI, 分享, 云盘 |
| **network/** | 8 | `net_http.h`, `net_websocket.h`, `net_connection.h`, `net_ssl_c.h` | `OH_Net*` | `libnet_http.so` 等 | HTTP/WS/SSL 客户端 |
| **sensors/** | 4 | `oh_sensor.h`, `vibrator.h` | `OH_Sensor*`, `OH_Vibrator*` | `libohsensor.so` | 传感器/振动 |
| **window_manager/** | 7 | `oh_window.h`, `oh_display_manager.h`, `oh_display_capture.h` | `OH_Window*` | `libohwindow_manager.so` | 窗口/PiP/截屏/Display |
| **resourcemanager/** | 2 | `ohresmgr.h` | `OH_ResourceManager_*` | `libohresmgr.so` | 资源/字符串/媒体访问 |
| **rawfile/** | 3 | `raw_file_manager.h`, `raw_dir.h` | `OH_ResourceManager_*` | `librawfile.z.so` | HAP 内 assets 文件访问 |
| **ohcamera/** | 11 | `camera.h`, `camera_manager.h`, `capture_session.h`, `photo_output.h` | `OH_Camera*` | `libohcamera.so` | 相机管线 |

### 类别 C: 中优先级 — 特定类型 HAP 使用

| 域 | 头文件数 | 关键函数 | 对应 .so | 场景 |
|----|---------|---------|---------|------|
| **ffrt/** | 10 | `ffrt_*` 任务/协程/定时器 | `libffrt.z.so` | 并发/异步任务框架 |
| **ark_runtime/** | 2 | `OH_JSVM_*` | `libjsvm.so` | [QuickJS 适配与限制](../docs/JSVM.md) |
| **mindspore/** | 7 | `OH_AI_*` | `libmindspore-lite.so` | AI 推理 (ONNX/MindIR) |
| **neural_network_runtime/** | 3 | `OH_NN_*` | `libneural_network_runtime.so` | 硬件加速 NN 推理 |
| **telephony/** | 3 | `OH_Telephony_*` | `libtelephony.so` | 蜂窝网络状态 |
| **inputmethod/** | 9 | `OH_InputMethod_*` | `libinputmethod.so` | 输入法框架 |
| **GameControllerKit/** | 5 | `OH_GameController_*` | `libgamecontroller.so` | 游戏手柄 |
| **database/rdb/** | ~8 | `OH_Rdb_*` | `libnative_rdb.so` | 关系型数据库 (SQLite) |
| **database/preferences/** | ~2 | `OH_Preferences*` | `libnative_preferences.so` | KV 偏好设置 |
| **database/pasteboard/** | ~2 | `OH_Pasteboard*` | `libnative_pasteboard.so` | 剪贴板 |
| **bundle/** | 3 | `OH_NativeBundle_*` | `libnative_bundle.so` | 应用包查询 |
| **AbilityKit/** | 7 | `OH_Ability_*` | `libabilitykit.so` | Ability 生命周期/Context |
| **BasicServicesKit/** | ~15 | `OH_CommonEvent*`, `OH_Battery*`, `OH_Print*`, `OH_Scan*` | 多个 .so | 电池/打印/扫描/账户 |
| **IPCKit/** | 5 | `OH_IPC_*` | `libipc_capi.so` | 跨进程通信 |

### 类别 D: 低优先级 — 特殊场景/硬件驱动

| 域 | 头文件数 | 说明 |
|----|---------|------|
| **distributedhardware/** | 2 | 分布式设备发现 |
| **DataProtectionKit/** | 1 | DLP 数据防泄漏 |
| **asset/** | 2 | 安全存储 (密码/令牌) |
| **device_certificate/** | 2 | 证书管理 |
| **TEEKit/** | 30+ | 可信执行环境 (iTrustee) |
| **hidebug/** | 2 | 调试/性能数据 |
| **hiappevent/** | 4 | App 事件打点 |
| **hicollie/** | 1 | 看门狗/ANR 检测 |
| **transient_task/** | 2 | 后台任务豁免 |
| **background_process_manager/** | 1 | 后台进程模式 |
| **qos/** | 1 | 线程 QoS |
| **purgeable_memory/** | 1 | 可回收内存 |
| **hid/** | 2 | HID 设备驱动 |
| **usb/** | 2 | USB 设备驱动 |
| **usb_serial/** | 2 | USB 串口 |
| **scsi_peripheral/** | 2 | SCSI 外设 |
| **ddk/** | 2 | 通用驱动框架 |

### 类别 E: 标准/POSIX/GPU — 无需 HOA 处理

这些由系统内核/GPU 驱动/musl libc 提供，HOA 只需确保符号可见：

| 域 | 说明 |
|----|------|
| GL/, GLES2/, GLES3/, EGL/ | OpenGL ES (GPU 驱动提供) |
| vulkan/ | Vulkan (GPU 驱动提供) |
| SLES/ | OpenSL ES (系统音频) |
| sys/ | POSIX 系统调用 (musl/bionic) |
| net/, netinet/ | BSD socket (musl/bionic) |
| arpa/ | DNS (musl) |
| aarch64-linux-ohos/ | AArch64 ABI 定义 |
| asm-generic/, asm-mips/, asm-riscv/ | 架构定义 |
| fortify/ | musl buffer overflow 保护 |
| sound/, video/ | ALSA/V4L2 内核头 |
| drm/, rdma/ | GPU/RDMA 内核头 |
| scsi/, xen/ | 内核驱动头 |
| unicode/ | ICU4C (musl 可选) |

---

## 二、HMS NDK

HMS NDK 全部位于 `hms/native/sysroot/usr/include/`，共 20 个域。表中记录的是早期 HMS 插件盘点结果。

| HMS 域 | 头文件数 | 关键 C 函数前缀 | 对应 .so | HOA JS 插件 | 说明 |
|---------|----------|----------------|---------|-------------|------|
| **AppGalleryKit** | 1 | `HMS_ModuleInstall_*` | `libhmsmoduleinstall.so` | ❌ | 按需模块安装 |
| **GameServiceKit** | 1 | `HMS_GamePerformance_*` | `libgame_performance.z.so` | ❌ | 游戏性能遥测 |
| **StoreKit** | 1 | `HMS_ModuleInstall_*` (已废弃) | `libhmsmoduleinstall.so` | ✅ (`iap/`) | IAP 已迁移到 AppGalleryKit |
| **NetworkBoostKit** | 3 | `HMS_NetworkBoost_*` | `libnetwork_boost.so` | ❌ | 网络加速/多路径 |
| **RemoteCommunicationKit** | 1 | `HMS_Rcp_*` (大型 HTTP 库) | `librcp_c.so` | ❌ | curl-based HTTP 客户端 |
| **OnlineAuthenticationKit** | 1 | `HMS_FIDO2_*` | `libfido2_ndk.z.so` | ❌ | FIDO2/WebAuthn |
| **DeviceSecurityKit** | 3 | `HMS_DSM_*`, `HMS_Security*` | 3 个 .so | ✅ (`security/`) | 安全模式/防病毒/审计 |
| **CANNKit** | 5 | `HIAI_*` | `libhiai*.so` | ❌ | AI 硬件加速 |
| **PreviewKit** | 3 | `HMS_OpenFileBoost_*`, `HMS_FileCacheBoost_*` | 2 个 .so | ❌ | 文件预读/缓存 |
| **AR Engine (ar/)** | 1 | `AREngine_*` | `libarengine_ndk.z.so` | ❌ | AR 会话/锚点/跟踪 |
| **FASTKit** | 3 | `FAST_*` | (集成库) | ❌ | 应用加速 |
| **graphics_game_sdk** | 6 | ABR/帧生成/上采样 | 多个 | ❌ | 游戏图形增强 |
| **dataaugmentation** | 6 | `OH_Aip_*` | `libnative_aip_retrieval_ndk.so` | ❌ | 向量检索/知识库 |
| **hiai_foundation** | 5 | `HIAI_*` (HiAI 推理) | `libhiai_*.so` | ❌ | HiAI 推理引擎 |
| **xengine** | 15 | `XEG_*` (Vulkan/GLES 扩展) | `libxengine.so` | ❌ | 可变速率着色/光追/上采样 |
| **color_picker** | 1 | `HMS_GCP_*` | `libcolorpicker_ndk.z.so` | ❌ | 系统取色器 |
| **handwrite** | 1 | `HMS_HandWrite_*` | `libhandwrite_ndk.z.so` | ❌ | 手写预测 |
| **service_collaboration** | 1 | `HMS_ServiceCollaboration_*` | `libservice_collaboration_ndk.z.so` | ❌ | 跨设备服务协同 |
| **spatial** | 1 | `HMS_SpatialRecon_*` | `libspatial_recon_ndk.z.so` | ❌ | 3D 空间重建 |
| **tss2** | 6 | `Tss2_Sys_*` | `libtss2-sys.so` | ❌ | TPM 2.0 可信计算 |

---

## 三、HOA 原生库实现入口

| 依赖库 | 源码 | 检查内容 |
|---|---|---|
| `libb.so` | [Makefile.musl_bridge](../app/src/main/cpp/Makefile.musl_bridge) | musl ABI、pthread、stdio 和信号 |
| `libace_napi.z.so` | [ace_napi_z_stub.c](../app/src/main/cpp/ace_napi_z_stub.c) | ArkUI-X 的 N-API 符号依赖 |
| `libhilog_ndk.z.so` | [hilog_stub.c](../app/src/main/cpp/hilog_stub.c) | HiLog 格式化与日志输出 |
| `libohaudio.so` | [ohaudio_bridge.c](../app/src/main/cpp/ohaudio_bridge.c) | miniaudio 音频桥接 |
| `libnative_drawing.so` | [native_drawing_bridge.c](../app/src/main/cpp/native_drawing_bridge.c) | OH_Drawing 接口 |
| `libjsvm.so` | [jsvm_quickjs.c](../app/src/main/cpp/jsvm_quickjs.c) | JavaScript 编译、执行与原生回调 |

更多目标见 [APK CMake 配置](../app/CMakeLists.txt)。同一库中可能同时存在完整实现、部分实现和仅导出符号的占位函数。

## 四、按 HAP 实际依赖定位缺口

1. 用 `readelf -d <HAP原生库路径>` 查看 `NEEDED`，再用 `readelf --dyn-syms --wide <HAP原生库路径>` 检查未定义符号。
2. 对照 APK 内同架构的库及其传递依赖，确认 SONAME、导出符号和函数签名。
3. 若加载成功但运行异常，检查对应函数的参数、状态码和资源生命周期。为实际触发的调用补充主机回归，并在设备上复现原 HAP 路径。

ArkTS 层的历史盘点见 [HMS API 覆盖分析](hms-api-coverage.md)。
