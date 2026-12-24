# HOA 诊断工具与运行时调试

设备连接和控制服务配置见[实机指南](AI_CONTROL.md)，检查步骤见[运行时复验清单](RUNTIME_CHECKS.md)。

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

设备端验证（进程启动自测）：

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
zip 根目录而不会替换真正的库；脚本已使用 `zip -u`）。

## 3. Debug Control 常见坑（Ktor 默认端口 8711）

- `AndroidDebugControlBackend.sendAgentCommand`：AOSP `LocalSocket.connect(endpoint, timeout)`
  是未实现的重载（直接抛 `UnsupportedOperationException`），且 `soTimeout`
  必须在连接成功后设置（否则 `IOException("socket not created")`，AF_UNIX 上
  `SO_TIMEOUT` 还可能抛 `UnsupportedOperationException`）。实现使用单参 `connect(endpoint)`
  并在连接后 best-effort 设置超时。
- `HoaDebugAgent.isAgentSocketReady` 同样使用单参 `connect`。
- `hoa_debug_bridge.cpp`：当 `count == 0` 时 `appendChildren` 直接返回、不写入 `[]`，
  因此仅在写入非空数组时才插入 `"children":` key，避免产出非法 JSON（`"children":}`）。

验证：

```bash
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py slots        # agentAvailable: true
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --slot 0
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot --slot 0 --out /tmp/shot.png
```

## 4. 稳定性诊断

连续滑动或切换页面时，记录目标进程的 PID 和同一时段的 logcat。若 PID 发生变化，先核对重启、重装等操作记录，再结合 Fatal signal 和 tombstone 判断是否崩溃。

## 5. 窗口方向切换

ArkTS 通过 OHOS 窗口 API 请求旋转时，需检查以下兼容性问题。

1. `JsWindow` NAPI 属性表缺少 `getPreferredOrientation()` / `getEnabledSystemBars()`
  可能导致窗口打开失败。
2. `JsWindowRegisterManager` 白名单缺少 `rotationChange` 事件 → `Type rotationChange
   is not supported`。
3. window 模块未导出 `RotationChangeType` / `RectType` 枚举 → `Cannot read property
   WINDOW_WILL_ROTATE of undefined`。
4. `SubWindowManager.requestOrientation(int)`（Java adapter）只认 0..4（0/1→PORTRAIT、
   2→REVERSE_LANDSCAPE、3→REVERSE_PORTRAIT、4→LANDSCAPE）；调用方传入其他值会落入 default
   分支 → `setRequestedOrientation(-1)`（= `SCREEN_ORIENTATION_UNSPECIFIED`，跟随系统自动旋转）。
   注意 0..4 不是 SDK `Orientation` 枚举，2 在 adapter 里是横屏（REVERSE_LANDSCAPE）。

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
  枚举翻译（SDK 6→1 / 7→2 / 9→1 / 10→2 / 11→1；5 与 8 不翻译，直接落入 adapter default
  → `SCREEN_ORIENTATION_UNSPECIFIED` 跟随自动旋转），再调原实现，随后派发合成
  的 `WINDOW_WILL_ROTATE(0)` / `WINDOW_DID_ROTATE(1)` 事件（携带 orientation + displayRect）。
- 早期版本把 `AUTO_ROTATION = 5` 翻译成 2，导致 `"orientation": "auto_rotation"` 的
  HAP（如 Mosaic-Demo）一打开就被锁定为 `SCREEN_ORIENTATION_REVERSE_LANDSCAPE` 横屏；
  已修正为不翻译 5/8。
- 日志 tag `HOA-WIN`。
