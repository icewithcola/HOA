# HOA 的 JSVM 兼容层

HAP 原生库依赖 `libjsvm.so` 或调用 `OH_JSVM_*` 时，从这里排查。本文基线为 `63c00279d`，引擎为 QuickJS 2026-06-04。

## 先确认调用路径

| 入口 | 执行路径 | 排查起点 |
|---|---|---|
| HAP 的 `ets/modules.abc` | ArkUI-X → Ark EcmaVM → ArkUI | [ABC 加载流程](../agents/arkui-x-script-loading.md) |
| 原生库的 `napi_*` | ArkUI-X 的 N-API 运行时 | [N-API 实现](../arkui-x/foundation/arkui/napi/native_engine/native_api.cpp) |
| 原生库的 `OH_JSVM_*` | APK 的 `libjsvm.so` → QuickJS | [JSVM 适配层](../app/src/main/cpp/jsvm_quickjs.c) |

Ark 内部的 `panda::JSNApi::CreateJSVM` 创建 EcmaVM。原生调用方通过 `OH_JSVM_CreateVM` 创建独立的 QuickJS 堆。跨引擎传递数据时应在目标环境重新创建值，禁止把 `napi_value` 强转为 `JSVM_Value`。

## 生命周期与执行

1. `CreateVM` 创建 `JSRuntime`。每次 `CreateEnv` 都在该运行时中创建一个 `JSContext`，各自拥有全局对象。适配层检查值所属的环境。
2. `OpenHandleScope` 建立临时句柄作用域。关闭时释放局部值和未保留的脚本。跨作用域返回单个值用 `EscapeHandle`，长期持有对象用引用，脚本用 `RetainScript` 和 `ReleaseScript`。
3. `CompileScript` 通过 `JS_Eval` 的 `JS_EVAL_FLAG_COMPILE_ONLY` 编译源码，`RunScript` 通过 `JS_EvalFunction` 执行。遇到 `JSVM_PENDING_EXCEPTION` 时用 `GetAndClearLastException` 取回异常。
4. 默认自动模式在最外层脚本或函数调用成功返回时处理微任务。显式模式由调用方执行 `PerformMicrotaskCheckpoint`。仅调用 `ResolveDeferred` 或 `RejectDeferred` 后也可主动执行检查点。
5. 先关闭作用域并释放引用，再销毁环境和 VM。`DestroyVM` 会清理仍挂在 VM 上的环境。多线程访问同一运行时需要串行化。

## 构建与验证

[APK CMake 目标](../app/CMakeLists.txt) 将 [QuickJS 源码](../app/src/main/cpp/third_party/quickjs/HOA.md) 直接编入 `jsvm`，隐藏引擎内部符号。公开 ABI 由 [jsvm.h](../app/src/main/cpp/third_party/jsvm/jsvm.h) 和 [jsvm_types.h](../app/src/main/cpp/third_party/jsvm/jsvm_types.h) 定义。[头文件来源与校验值](../app/src/main/cpp/third_party/jsvm/HOA.md)

### Linux 主机回归

在仓库根目录用 Bash 运行。测试使用断言，编译时需启用断言。

```bash
native=app/src/main/cpp
qjs="$native/third_party/quickjs"
build_dir=$(mktemp -d)
cc -std=gnu11 -D_GNU_SOURCE -DCONFIG_VERSION='"2026-06-04"' \
  -I"$native/third_party/jsvm" -I"$qjs" \
  app/src/test/cpp/jsvm_host_test.c "$native/jsvm_quickjs.c" \
  "$qjs"/{quickjs,cutils,dtoa,libregexp,libunicode}.c \
  -lm -pthread -o "$build_dir/jsvm_host_test"
"$build_dir/jsvm_host_test"
```

成功时输出 `JSVM QuickJS host tests passed`。[测试用例](../app/src/test/cpp/jsvm_host_test.c) 覆盖脚本执行、独立环境、回调和类、句柄逃逸、保留脚本、Promise、TypedArray、UTF-16、语法异常、弱引用与终结回调。修改原生代码后还需运行 `./gradlew testDebugUnitTest`。

### 单独构建 Android ARM64 库

需要 CMake、Ninja 和 Android NDK。下面用已实测的 NDK 25.1 路径复现独立构建。APK 工具链基线见 [BUILD.md](BUILD.md)。单独构建时通过 CMake 指定 NDK，保留 `ANDROID_NDK_HOME` 给 musl bridge。

```bash
jsvm_ndk="${ANDROID_HOME:?请设置 Android SDK 路径}/ndk/25.1.8937393"
android_build=$(mktemp -d)
cmake -S app -B "$android_build" -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE="$jsvm_ndk/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-30 \
  -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release
cmake --build "$android_build" --target jsvm
readelf -d "$android_build/libjsvm.so" | grep SONAME
readelf --dyn-syms --wide "$android_build/libjsvm.so" | grep -c ' OH_JSVM_'
```

基线产物的 SONAME 为 `libjsvm.so`。共导出 235 个 JSVM 符号，其中 227 个来自默认公开头文件，8 个为 HOA 历史接口。29 个公开接口和 4 个历史接口直接返回 `JSVM_GENERIC_FAILURE`，其余接口也有参数或行为限制。判断兼容性时需检查调用结果及副作用。

基线已通过主机和 Android ARM64 独立原生回归。仍需验证 NDK 21.3 构建及真实 HAP 在 HOA 进程中的加载、执行和退出。

## 开发清单

下表省略 `OH_JSVM_` 前缀。数字按直接返回失败的入口统计。每一组都应增加成功、失败及资源释放用例。

| 顺序 | 接口与缺口 | 验收条件 |
|---|---|---|
| P0 对象与类 · 3 | `IsProxy`、`ProxyGetTarget`、`DefineClassWithPropertyHandler` | 覆盖脚本创建的代理、撤销代理、命名和索引属性、删除及枚举 |
| P0 内存与回调 · 6 | `AddHandlerForGC`、`RemoveHandlerForGC`、`SetHandlerForOOMError`、`SetHandlerForFatalError`、`SetHeapThresholdCallback`、`ClearHeapThresholdCallback` | 验证阈值、回调时机、注销、内存不足与销毁顺序 |
| P0 历史接口 · 4 | `CreateExternalArraybuffer`、`GetHeapObjectStatistics`、`OpenDataChannel`、`CloseDataChannel` | 先核对调用方 ABI，再验证外部内存所有权、终结回调只执行一次、统计值和通道关闭 |
| P1 代码缓存 · 4 | `CreateCodeCache`、`ReleaseCache`、`BackgroundDeserialize`、`ReleaseDeserializeResult` | 仅加载可信、版本和源码匹配的缓存。损坏或外部缓存应拒绝并回退源码，验证后台任务与 VM 销毁并发 |
| P1 WebAssembly · 3 | `CompileWasmModule`、`CompileWasmFunction`、`CreateWasmCache` | 选定 WASM 运行时后验证模块识别、导入导出、内存、异常及缓存 |
| P2 启动快照 · 2 | `CreateSnapshot`、`CreateEnvFromSnapshot` | 定义可恢复的状态范围，验证多环境恢复、原生绑定重建及不兼容快照拒绝 |
| P2 调试 · 5 | `SetDebugOption`、`OpenInspector`、`OpenInspectorWithName`、`CloseInspector`、`WaitForDebugger` | 验证连接、暂停、恢复、断开、超时及重复开启 |
| P2 性能分析 · 6 | `StartCpuProfiler`、`StopCpuProfiler`、`TakeHeapSnapshot`、`TakeRawHeapSnapshot`、`TraceStart`、`TraceStop` | 验证采样、堆对象关系、输出流格式、中止写入和资源回收 |

### 已有入口的行为缺口

- `Init` 忽略选项，`CreateVM` 只使用老生代上限作为整个运行时的内存限制，拒绝快照模式。补齐前需明确各项配置在 QuickJS 中的语义。
- `CompileScriptWithOrigin` 使用资源名，忽略行列偏移和 eager 参数。传入非空缓存时标记拒绝并编译源码。补齐编译选项、源码映射和错误位置测试。
- `DefineClassWithOptions` 支持父类，拒绝非空选项。`CreateRegExp` 拒绝线性模式。`IsWasmModuleObject` 固定返回 false。
- 验证跨线程锁、异常归属、回调重入及环境销毁时仍排队的微任务。对照 OpenHarmony 测试检查返回码和对象生命周期。
- [实验接口](../app/src/main/cpp/third_party/jsvm/jsvm.h) 另有 9 个受 `JSVM_EXPERIMENTAL` 控制的声明，涉及外部内存、SharedArrayBuffer 和 backing store。单独验证跨 VM 引用计数、共享写入和最后一次释放。
