# HOA 诊断/调试工具（本次微视适配新增）

以下能力在让微视（com.tencent.weishi.hm）近乎完美运行于 HOA 的过程中新增或修复，
均可在真机上复现使用。

## 1. 文本引擎诊断日志（HOA-TEXT）

`libnative_drawing.so`（`app/src/main/cpp/hoa_text_render.c`）新增受控诊断：

```bash
# 打开（文件存在即开启，HAP 重启后生效）
adb shell "run-as app.hackeris.hoa touch files/hoa_text_debug"
adb logcat -s HOA-TEXT:*
# 关闭
adb shell "run-as app.hackeris.hoa rm files/hoa_text_debug"
```

开启后会输出：

- `cjk probe <font>.ttc idx=N family=...`：CJK 字体集合逐 face 探测结果，
  最终 `cjk SC face selected: ... idx=2`（修正前误用 idx=0 = Noto Sans CJK JP）。
- `register_font_buffer family=... len=... index=...` /
  `face: family 'X' -> registered buffer/path ...`：HAP 通过
  `OH_Drawing_RegisterFont*` 注册的字体（如 iconfont）匹配情况。
- `face: U+XXXX -> system CJK Noto Sans CJK SC` / `emoji ... has_color=1`：
  每个字符实际选用的字体 face。
- `selftest ...` / `colrv1 U+XXXX gi=... ok w=.. h=..`：进程内一次性自测（CJK、emoji、iconfont PUA），
  输出 ok / w / h / color / adv，用于无需 UI 即可验证字形光栅化。
- `selftest dumped emoji U+XXXX ... to files/hoa_emoji_UXXXX.ppm`：开启 debug 时
  把 COLR v1 彩色 emoji 位图以 PPM 写到 app files 目录，可 `adb exec-out run-as
  app.hackeris.hoa cat files/hoa_emoji_U1F600.ppm > emoji.ppm` 后转 PNG 做视觉对照。

### 彩色 emoji（COLR v1）

Android 的 `/system/fonts/NotoColorEmoji.ttf` 是 **COLR v1** 字体（不是 CBDT/sbix）：
FreeType 2.13 不负责光栅化 COLR v1 的 paint graph，`FT_Render_Glyph` 只得到 0x0 位图。
`hoa_text_render.c` 新增 `hoa_rasterize_colr_v1_locked()` 软件合成器：

- 用 `FT_Get_Color_Glyph_Paint` / `FT_Get_Paint` / `FT_Get_Paint_Layers` /
  `FT_Get_Colorline_Stops` / `FT_Get_Color_Glyph_ClipBox` 遍历 paint graph；
- 递归处理 `PaintColrLayers`、`PaintGlyph`、`PaintSolid`、`PaintLinearGradient`、
  `PaintRadialGradient`、`PaintTransform` / `Translate` / `Scale` / `Rotate` / `Skew`、
  `PaintComposite`、`PaintColrGlyph`；
- 每个 `PaintGlyph` 轮廓用 `FT_LOAD_NO_SCALE`（字体单位）加载，经累积仿射变换到
  像素空间，用 `FT_Outline_Render` + `FT_RASTER_FLAG_AA` 8-bit coverage 光栅化，
  按 solid / 线性渐变 / 径向渐变（含 COLRv1 orthogonal projection 端点修正）
  逐像素填色后 premultiplied BGRA source-over 合成；
- 优先于旧 COLR v0 路径，失败时回退。

设备端验证（2026-12-18 22:39，weishi 进程启动 selftest）：

```
D/HOA-TEXT: colrv1 U+1F600 gi=1849 ok w=37 h=36 left=1 top=29
D/HOA-TEXT: selftest emoji 😀 U+1F600 ok=1 w=37 h=36 color=1 adv=40.00
D/HOA-TEXT: selftest emoji 👍 U+1F44D ok=1 w=33 h=36 color=1 adv=40.00
D/HOA-TEXT: selftest emoji ❤ U+2764 ok=1 w=38 h=36 color=1 adv=40.00
D/HOA-TEXT: selftest dumped emoji U+1F600 71x69 to .../files/hoa_emoji_U1F600.ppm
```

把 dump 出的 64px 位图转成 PNG 目视确认：😀 黄色渐变脸、👍 黄色手势、❤
红色渐变心形均为标准 Noto Color Emoji 外观（颜色与渐变正确）。

## 2. 快速单 .so 热替换脚本（`scripts/patch_so.sh`）

无需完整 Gradle 构建即可把新编译的 `.so` 塞入已安装 APK 并重装：

```bash
ninja -C app/.cxx/Debug/<hash>/arm64-v8a libnative_drawing.so
bash scripts/patch_so.sh libnative_drawing.so
# 多个：bash scripts/patch_so.sh libnative_drawing.so libhoa_debug.so
```

注意：必须用 `zip -u` 更新 `lib/arm64-v8a/<so>` 路径（`zip -j` 会把文件写到
zip 根目录而不会替换真正的库，这是本次踩过的坑，脚本已修正）。

## 3. Debug Control（8714）修复

- `AndroidDebugControlBackend.sendAgentCommand`：AOSP `LocalSocket.connect(endpoint, timeout)`
  是未实现的重载（直接抛 `UnsupportedOperationException`），且 `soTimeout`
  必须在连接成功后设置（否则 `IOException("socket not created")`，AF_UNIX 上
  `SO_TIMEOUT` 还可能抛 `UnsupportedOperationException`）。已改为单参 `connect(endpoint)`
  + 连接后 best-effort 设置超时。
- `HoaDebugAgent.isAgentSocketReady` 同步改为单参 `connect`。
- `hoa_debug_bridge.cpp`：空 children 时 `appendChildren` 不写 `[]`，但调用方
  仍插入 `"children":` 导致返回非法 JSON（`"children":}`）。改为先 appendChildren，
  仅当写入了非空数组时才插入 key。

验证：

```bash
python3 scripts/debug_ctl.py slots        # agentAvailable: true
python3 scripts/debug_ctl.py tree --slot 0  # ok:true, ~300 nodes
python3 scripts/debug_ctl.py screenshot --slot 0 --out /tmp/shot.png
```

## 4. 微视压测脚本（`scripts/stress_wesee.py`）

```bash
python3 scripts/stress_wesee.py --swipes 40              # 纯滑动
python3 scripts/stress_wesee.py --swipes 30 --tabs       # 滑动 + 顶部频道切换
```

- 记录整个过程的 logcat 到 `/tmp/stress_wesee.log`，按滑动次数检测 :hap0 pid 变化。
- 自动区分真正崩溃（SIGSEGV/SIGABRT/SIGBUS/Fatal signal/tombstone）与外部被杀
  （HOA 主进程 `Sending signal ... SIG: 9` = 并行 `hap_ctl.py launch --restart`；
  Android `killDueToPackageUpdate` = 并行重装 APK）。
- 基线中已存在的 `HOA-FATAL SEGV sig=7`（进程不退出）被归为噪声，不误判崩溃。

## 5. 全屏功能（已修复，实测进入 + 退出均通过）

### 根因

微视 ArkTS 的全屏路由（`OhosLandscapePageRoute` / `VideoRotation`）走 OHOS 窗口 API，
ArkUI-X 适配层有 4 处缺口，全部在 `libarkui_android.so` / `arkui_android_adapter.jar` 内：

1. `JsWindow` NAPI 属性表缺少 `getPreferredOrientation()` / `getEnabledSystemBars()`
   → ArkTS 端 `shown=false`（`Unable to open Harmony landscape playback window`）。
2. `JsWindowRegisterManager` 白名单缺少 `rotationChange` 事件 → `Type rotationChange
   is not supported`。
3. window 模块未导出 `RotationChangeType` / `RectType` 枚举 → `Cannot read property
   WINDOW_WILL_ROTATE of undefined`。
4. `SubWindowManager.requestOrientation(int)`（Java adapter）只认 0..4；微视传 SDK 枚举
   `AUTO_ROTATION_LANDSCAPE = 7` → 落入 default 分支 → `setRequestedOrientation(-1)`，
   设备永不旋转。

### 修复（`app/src/main/cpp/window_napi_shim.c`，编译进 libb.so）

通过 `elf_patch_jni.c` 的 `patchGot` 把 `libarkui_android.so` 的
`napi_wrap` / `napi_set_named_property` GOT 重定向到 shim：

- 拦截 `napi_wrap`：识别 JsWindow 对象（含 `setPreferredOrientation`），补上
  `getPreferredOrientation` / `getEnabledSystemBars`，并用 `napi_ref` 保存原
  `on` / `off` / `setPreferredOrientation`，包装后挂回。
- 拦截 `napi_set_named_property`：window 模块导出对象写入 `AvoidAreaType` 时（最后一次
  导出），追加 `RotationChangeType{WINDOW_WILL_ROTATE:0, WINDOW_DID_ROTATE:1}` 和
  `RectType{RELATIVE_TO_SCREEN:0, RELATIVE_TO_PARENT_WINDOW:1}`。
- 包装 `on('rotationChange', cb)` 记录回调（napi_ref）；`setPreferredOrientation` 先做
  枚举翻译（SDK 5→2 / 6→1 / 7→2 / 8→2 / 9→1 / 10→2 / 11→1），再调原实现，随后派发合成
  的 `WINDOW_WILL_ROTATE(0)` / `WINDOW_DID_ROTATE(1)` 事件（携带 orientation + displayRect）。
- 日志 tag `HOA-WIN`。

### 设备端验证（2026-12-18 22:00，`mRotation` 从 ROTATION_0 变为 ROTATION_2 再恢复）

进入全屏（点击「全屏观看」按钮 `input tap 540 1540`）：

```
I/NavigationBridge: 请求在鸿蒙主窗口切换横屏
I/HOA-WIN: getPreferredOrientation -> 1
I/VideoRotation: landscape=true elapsedMs=6 begin source=0 layer=0 waitFrame=true
I/HOA-WIN: rotationChange listener stored (count=1)
I/HOA-WIN: setPreferredOrientation(7) intercepted -> native 2
I/HOA-WIN: rotationChange dispatched type=0 orientation=7
I/HOA-WIN: rotationChange dispatched type=1 orientation=7
I/HOA.Ability: setRequestedOrientation(8) — current=1 target=2, forwarding
I/HOA.Ability: onConfigurationChanged orientation=2 screen=802x332 density=480
I/VideoRotation: landscape=true elapsedMs=450 hostShown index=2 entering=true sample=0
I/NavigationBridge: 鸿蒙横屏窗口展示结果 shown=true
I/LandscapeVideo/Entry: route succeeded feedId=... from=icon_full_screen
I/ComposeView/PageTrace: record: landscape_full_screen, onPageCreate
```

- `dumpsys window` 的 `mRotation=ROTATION_2`；截图为 2520x1080 横屏全屏视频（无状态栏/导航栏）。

退出全屏（系统返回键）：

```
I/VideoRotation: landscape=false elapsedMs=3 begin source=0 layer=0 waitFrame=true
I/HOA-WIN: setPreferredOrientation(1) intercepted -> native 1
I/HOA.Ability: onConfigurationChanged orientation=1 screen=360x802 density=480
I/VideoRotation: landscape=false elapsedMs=171 hostShown index=1 entering=false sample=0
I/VideoRotation: landscape=false elapsedMs=174 landscapePageRemoved
I/LandscapeVideo/AutoLandscape: page inactive reason=dispose removed=true activeCount=0
```

- `mRotation` 回到 `ROTATION_0`；截图恢复 1080x2520 竖屏。

`HoaAbilityActivity.setRequestedOrientation` 现已被真实触发（日志 `setRequestedOrientation(8)
— current=1 target=2, forwarding`），不再阻塞，`configChanges=orientation|screenSize`
使 Activity 不重建、ArkUI 导航状态保留。
