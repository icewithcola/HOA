# ArkUI-X Diff 目录

> 源码目录：[`arkui-x/`](../arkui-x/)（Monorepo 内嵌的裁剪版 ArkUI-X，早期基于上游 `weekly_20260518` 移植，现直接在当前仓库演进）。
>
> 本文档只回答两个问题：**我们改了上游 ArkUI-X 的哪些部分，以及每一处修改的目的是什么。** 具体逐行 diff 可通过 `git log -- arkui-x/` 查看。

## 总览

| 子系统（`arkui-x/` 下） | 上游来源 | 主要目的 |
|---|---|---|
| `arkcompiler/ets_runtime` | `openharmony/arkcompiler_ets_runtime` | 区分 OHOS HAP / SDK 5.0 / SDK 6.0 ABC 格式，重定向 HDS HSP 引用，消除启动高频日志 |
| `foundation/appframework` | `arkui-x/app_framework` | 适配 HAP 解压路径与多实例渲染，补齐 `UIAbility.callee` 与扩展 Ability 基类，保留共享 EGL/GPU 上下文并优化 GL 热路径 |
| `foundation/arkui/ace_engine` | `arkui-x/arkui_for_android` | 接入 `OHOS_HAP_MODE`、修复白屏与 WebView 资源加载、导出 ArkUI C API、修复 XComponent 合成与 Canvas `std::regex` 崩溃 |
| `foundation/arkui/napi` | `openharmony/arkui_napi` | 适配 Android 端 NAPI 模块 `.abc` 路径（`/files/sys`），默认关闭高频 debug 日志 |
| `base/hiviewdfx/hilog` | `openharmony/hiviewdfx_hilog` | 增加隐私参数运行时开关（带 200 ms 缓存）并恢复 `LogIsLoggable` 过滤 |
| `plugins` | `arkui-x/plugins` | 提供 HMS/HDS mock 与 `settings` observer，补齐 WebView rawfile/空指针修复、AVPlayer `OH_NativeImage`、`MediaSource`、HTTP 拦截器与相册变更请求 |
| `build` / `build_plugins` | `openharmony/build`、`arkui-x/build_plugins` | 跑通 `is_arkui_x=true` Android 交叉编译，切换工具链镜像源并移除失效 API 8 npm 配置，注册 `libhms_hds.so` |
| `third_party/musl` | `openharmony/third_party_musl` | 将 musl 线程创建/退出委托给 bionic `pthread_create`（配合 `libb.so`） |

---

## 核心跨模块机制

### `OHOS_HAP_MODE` 标志传递链

为了让 ArkUI-X 的 Android 运行时在不破坏原有行为的前提下兼容 OHOS 原生 HAP，由 Java 层注入运行时标志：

```text
HoaApplication.kt（仅 :hap* 进程，super.onCreate() 之后）
  → StageApplication.setOhosHapMode(true)         [ace_engine/adapter/android]
    → JNI nativeSetOhosHapMode                    [ace_engine/adapter/android]
      → setenv("OHOS_HAP_MODE", "1")              [ace_engine/adapter/android]
        → js_runtime.cpp 读取环境变量             [appframework]
          → JSNApi::SetOhosHapMode(vm_, true)     [ets_runtime]
            → 各模块通过 IsOhosHapMode() 切换分支
```

### OHOS SDK 5.0 vs 6.0 ABC Record 名格式

| 维度 | SDK 5.0 | SDK 6.0 |
|---|---|---|
| `bundleName` 前缀 | 无 | 有（如 `liubai.yuedu.hos/entry/ets/...`） |
| `src/main/` 路径段 | 有（`entry/src/main/ets/...`） | 无（`entry/ets/...`） |
| 归一化 URL 分隔符 | `&` 包裹（`&...&`） | 无 |
| 模块引用前缀 | `@normalized:` | `@bundle:` |

首次加载 ABC 时通过实际 record 名（SDK 5.0 以 `&` 开头）设置 `isOhosSdk6Format_`，后续路径据此选择正确格式。

---

## 分模块修改目录

### 1. `arkcompiler/ets_runtime` — ETS 虚拟机与模块解析

| 区域 / 文件 | 修改内容 | 目的 |
|---|---|---|
| `ecma_vm.h`、`jsnapi_expo.cpp/.h`、`js_pandafile_executor.cpp` | 新增 `isOhosHapMode_` 标志与 `SetOhosHapMode` / `IsOhosHapMode`；跳过 `AdaptOldIsaRecord` | 让 VM 识别 OHOS 原生 HAP，走正确字节码执行分支 |
| `ecma_vm.h`、`js_pandafile.h`、`module.cpp`、`module_path_helper.cpp`、`js_pandafile_executor.cpp` | 新增 `isOhosSdk6Format_` 与 `HasOhmUrlRecordFormat()`；收窄 `IsNormalizedOhmUrlPack()` 分支并加入一次性 bootstrap retry | 解决 `IsNormalizedOhmUrlPack()` 对 SDK 5.0/6.0 都返回 `true` 导致的模块路径错配 |
| `ecmascript/platform/common/module.cpp`、`ecma_module_test.cpp` | SDK 5.0 `GetOutEntryPoint` 保留请求路径中的模块段，修复 `StringStartWith` 参数类型 | 避免多模块 HAP 入口路由丢失模块名 |
| `ecmascript/module/module_resolver.cpp` | `ReplaceModuleThroughFeature()` 匹配 `com.huawei.hmos.hdscomponent` 前缀并重定向到 `@hms:hds.hdsBaseComponent` | Android 端无真实 HDS HSP，将直接 record 引用转交 HDS stub 插件 |
| `ecma_vm.cpp`、`js_pandafile_executor.cpp`、`module_path_helper.cpp`、`module.cpp`、`js_cjs_module.cpp`、`quick_fix_manager.cpp`、`common_components/log/log.h` | 清理 48 条高频 `HOA-DEBUG` 日志并恢复 `ENABLE_ANLOG` 下的 `LogIsLoggable` 过滤 | 消除启动与每帧渲染的日志刷屏及无效字符串拼接开销 |

### 2. `foundation/appframework` — 应用框架与图形后端

| 区域 / 文件 | 修改内容 | 目的 |
|---|---|---|
| `js_runtime.cpp` | 在 `ArkJsRuntime::Initialize` 中读取 `OHOS_HAP_MODE` 并调用 `SetOhosHapMode(vm_, true)` | 衔接 Java JNI 与 ETS VM 的 OHOS 模式开关 |
| `ability_stage.cpp`、`app_main.cpp` | 将 `hapPath` 前缀从 `arkui-x/` 改为 `hap/`，并使用 `GetSplicingModuleName()` 构造动态模块路径（后续补齐带版本号 HAP 库加载） | 匹配 HOA 的解压目录 `filesDir/hap/<bundleName>.<moduleName>/` |
| `bundle_constants.h` | `MAX_MODULE_NAME` 从 `31` 提高到 `255` | 拼接后的 `bundleName.moduleName` 普遍超过 31 字符 |
| `module_profile.cpp` | 补充校验失败日志，并在 `TransformTo()` 中恢复 `SplicingModuleName` 拼接行为 | 保证解析出的模块名与磁盘/运行时 key 一致，方便排查配置失败 |
| `rs_system_properties.cpp` | `GetRSClientMultiInstanceEnabled()` 返回 `true` | 开启 RS 客户端多实例，使每个 HAP 窗口拥有独立渲染上下文 |
| `ability/ability_runtime/cross_platform/...`（`js_callee.cpp`、`js_ability.cpp`、`form_extension_ability/`、`work_scheduler_extension_ability/` 等） | 实现 `UIAbility.callee`（`JsCallee`），补充 `FormExtensionAbility` 和 `WorkSchedulerExtensionAbility` 基类，以及事件/定时器/JS 运行时小修复 | 补齐应用运行时缺失的 Ability 能力（为 NeriPlayer 等 HAP 提供支持） |
| `graphic_2d/android/render_context.cpp`、`gl/rs_surface_android_gl.cpp`、`gl/rs_surface_texture_android_gl.cpp` | 优化 GL 热路径；将共享 EGL/Skia GPU 上下文改为随 `RenderContextGL` 生命周期释放，而非最后一个 surface 销毁时释放 | 提升渲染性能；解决从系统选择器/其他 Activity 返回后 GPU 上下文重建失败导致的隔帧闪烁 |

### 3. `foundation/arkui/ace_engine` — ArkUI 引擎与 Android 适配

| 区域 / 文件 | 修改内容 | 目的 |
|---|---|---|
| `adapter/android/.../stage_application_delegate_jni.cpp/.h`、`StageApplication.java`、`StageApplicationDelegate.java` | 新增 `setOhosHapMode(boolean)` 与 `nativeSetOhosHapMode`（设置 `OHOS_HAP_MODE`）；补 `STUB_COPY_BUFFER_SIZE` | 提供 Java → Native 的 OHOS 模式入口 |
| `adapter/android/.../stage_asset_provider.cpp`、系统资源路径 | `GetResIndexPath()` 使用 `GetSplicingModuleName()`；系统资源目录从 `arkui-x/` 改为 `sys/` | 匹配 HOA 的 HAP `resources.index` 和系统 assets 布局 |
| `adapter/android/.../virtual_rs_window.h/.cpp` | 在 `CreateSurfaceNode()` 中创建 `RSUIDirector`（6.1 无参构造）并传入 `GetRSUIContext()`，对外返回真实对象 | **核心白屏修复**：补齐 HOA 宿主流程中缺失的 `RSUIDirector` / `RSUIContext` 注入 |
| `adapter/android/.../osal/system_properties.cpp` | `GetMultiInstanceEnabled()` 返回 `true` | 与 `appframework` 配合开启多实例渲染 |
| `adapter/android/.../StageActivity.java` | `setInstanceName` 将 `moduleName` 拼接为 `bundleName.moduleName` | 与 C++ 侧实例/目录 key 保持一致 |
| `adapter/android/.../AceWeb.java`、`AceWebPluginAosp.java` | 将 `file://` 与裸 `/data/` 改写为 `http://hoa.internal/` 并在 `shouldInterceptRequest` 读取本地文件；解析声明式 `src: "resource://rawfile/..."` | 修复 Chrome WebView 118+ 拦截 `file://` 报 `ERR_ACCESS_DENIED` 及声明式路径报 `ERR_UNKNOWN_URL_SCHEME`（如 Legado） |
| `interfaces/native/BUILD.gn`、`node/node_model.cpp`、`android_ndk_stubs.cpp`、`patch_android_capi_map.py` | 将 ArkUI C API 编入 `libarkui_android.so` 并导出 `OH_ArkUI_*` 与 `OH_NativeXComponent_*` 动态符号 | 供 Kuikly 等原生框架与 `app/` 侧 `libohos_compat.so` trampoline 调用真实实现，避免空指针跳飞 |
| `components_ng/pattern/xcomponent/`、`render/adapter/render_texture_impl.cpp` | 将 Android `XComponent` `SURFACE` 模式经由 `RenderTextureImpl` 合成 | 修复 XComponent 透明通道（alpha）合成问题 |
| `components_ng/pattern/canvas/custom_paint_paint_method.cpp` | 用手写 ASCII 解析替代 `CheckFilterProperty` 中的 `std::regex` | ArkUI-X 开启 `-fno-exceptions`，`std::regex` 异常路径会直接 `abort()` 崩溃（Weishi 登录后复现） |
| `frameworks/bridge/.../jsi_syscap_module.cpp`、`state_mgmt/`、`pattern/menu/`、`subwindow_manager.cpp`、`FetchingDriver.ts` | 启用 TextProcessing syscap，修复 `state_mgmt`（YourPipe 页面渲染等）、菜单/子窗口与预取逻辑 | 改善真实 HAP 页面渲染和交互兼容性 |

### 4. `foundation/arkui/napi` — NAPI 模块加载

| 区域 / 文件 | 修改内容 | 目的 |
|---|---|---|
| NAPI `.abc` 路径与 `module_manager/native_module_manager.cpp` | 修复 Android 端 NAPI 模块 `.abc` 加载路径并将标记从 `/files/arkui-x` 改为 `/files/sys`；适配模块查找 | 配合系统资源目录调整，兼容更多原生模块 |
| `utils/log.h`、`utils/log.cpp` | 默认关闭 debug 级日志输出 | 防止 Logcat 高频刷屏 |

### 5. `base/hiviewdfx/hilog` — 日志系统

| 区域 / 文件 | 修改内容 | 目的 |
|---|---|---|
| `platform/hoa_log_privacy.h`、`platform/hilog_utils.cpp` | 增加运行时隐私参数开关（控制是否明文显示 `{private}` 参数），并对 `getenv`/`access` 结果缓存 200 ms | 支持 UI 与 AI Skill 动态切换 HiLog 隐私参数，同时避免每条日志产生 syscall 开销 |
| `platform/hilog_printf.cpp` | 将平台 HiLog 默认最低级别设为 `INFO` | 在格式化前过滤高频 `ROSEN_LOGD` |

### 6. `plugins` — ArkUI-X 跨平台插件

| 插件 | 修改内容 | 目的 |
|---|---|---|
| `hms/hds/`（`BUILD.gn`、`hds_base_component_stub.cpp`、`src/hds_component_mock.js`） | 用 ABC-only 模式（含 `export default` + 双模块名 `hds.hdsBaseComponent` / `UIDesignKit`）提供 `HdsActionBar`、`HdsNavigation`、`HdsTabs`、`HdsVisualComponent` 等委托/组合实现 | 解决导入 `@hms:hds.hdsBaseComponent` / `@kit.UIDesignKit` 的 HAP 直接白屏（如 `hw_base_calendar`、NeriPlayer） |
| `hms/security/hms_security_stub.cpp` | 移除与宿主 NAPI shim 冲突的空壳（`security.asset`/`fileuri`/`form`） | 交由 `app/src/main/cpp/napi_shims/` 提供真实实现 |
| `settings/settings.js` | 在 pure-ABC stub 中补齐 `registerKeyObserver` / `unregisterKeyObserver` | 修复订阅系统设置的 ArkTS 代码报 `TypeError: undefined is not callable` |
| `web/webview/js_web_webview.cpp`、`android/java/jni/*.cpp` | 新增 `InitAppModule` 保存 HAP 路径并支持 `LoadUrl("resource://rawfile/...")`；给 `GetStringUTFChars`/`ReleaseStringUTFChars` 和 `web_storage_jni.cpp` 中 `IsInstanceOf` 前置空指针保护 | 修复程序化 `loadUrl` 资源路径；消除页面未就绪或对象释放时因 `NULL jstring` 触发的 `SIGABRT`/UB |
| `multimedia/media/`（`PlayerPlugin.java`、`player_jni.cpp`、`native_module_ohos_media.cpp` 等） | 向 AVPlayer 暴露 `OH_NativeImage` 的 `Surface`；补齐带 HTTP header 的 `MediaSource` 与 `setMediaSource` | 支持原生渲染表面播放与带鉴权/请求头的流媒体播放 |
| `net/http/`（`http_exec.cpp`、`http_module.cpp`） | 增加 `HttpInterceptorChain` 与重定向（`REDIRECTION`）处理 | 兼容依赖拦截器和重定向回调的 HAP 网络请求 |
| `file/photo_access_helper/` | 新增 `MediaAssetChangeRequest` 及 Android 端 `PhotoPlugin` 对应桥接 | 支持媒体库资源修改请求接口 |

### 7. `build` & `build_plugins` — 构建与工具链

| 文件 | 修改内容 | 目的 |
|---|---|---|
| `build/templates/cxx/cxx.gni` | `is_arkui_x=true` 时清空 `external_deps`，移除 `arm64e`/PAC 与 test/notice 流程 | 跑通 Android NDK clang 交叉编译 |
| `build/prebuilts_download.sh` | `BUILD_ARKUIX=YES` 且未指定 `TOOL_REPO` 时默认使用 `https://mirrors.huaweicloud.com` | 改善工具链默认拉取可用性与速度 |
| `build_plugins/prebuilts_download_config.json` | 移除已失效的 `arkcompiler/ets_frontend/legacy_bin/api8` npm 配置 | 防止 `prebuilts_download.sh` 因失效配置失败 |
| `build_plugins/sdk/arkui_cross_sdk_description_std.json` | 注册 `libhms_hds.so` | 将 HDS stub 插件纳入 SDK 打包产物 |

### 8. `third_party/musl` — 运行时桥接配合

| 文件 | 修改内容 | 目的 |
|---|---|---|
| `src/thread/pthread_create.c` | 将 musl 线程创建与退出委托给 bionic `pthread_create` | 与 `app/src/main/cpp/pthread_bridge.c`、`libb.so` 协作，避免混合线程模型导致 TLS / 分配器崩溃 |
