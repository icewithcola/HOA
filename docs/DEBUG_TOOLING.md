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
- `selftest ...`：进程内一次性自测（CJK、emoji、iconfont PUA），
  输出 ok / w / h / color / adv，用于无需 UI 即可验证字形光栅化。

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

## 5. 全屏修复（`app/src/main/java/app/hackeris/hoa/HoaAbilityActivity.kt`）

`setRequestedOrientation` 不再拦截与当前方向不同的请求（原先会 BLOCKED，
导致微视"全屏观看"无法进入沉浸式全屏）；manifest 已有
`configChanges=orientation|screenSize|smallestScreenSize|density`，方向变化走
`onConfigurationChanged` 不重建 Activity。新增 `onConfigurationChanged` 日志。
验证：点击"全屏观看"后 `dumpsys window` 中
`vsysui=LAYOUT_HIDE_NAVIGATION LAYOUT_FULLSCREEN IMMERSIVE_STICKY`。
