# 微视（wesee）HOA 适配 — 验证汇总

设备：ZY22BZT3JM（XT2125_4，Android SDK 37，arm64-v8a）
HAP：`com.tencent.weishi.hm` 8.210.1.5174（EntryAbility），slot0
分支：本地 commit，未 push

## 修复清单与验证方式

| # | 问题 | 修复 | 设备端验证（可复现） |
|---|------|------|----------------------|
| 1 | 中文字形走日文 face（CJK TTC 选错） | `hoa_text_render.c`：`NotoSansCJK-Regular.ttc` 按 zh-Hans 选 idx=2（Noto Sans CJK SC） | `files/hoa_text_debug` 开启后 logcat `HOA-TEXT`：`cjk probe ... idx=2 family=Noto Sans CJK SC`，截图字形正确 |
| 2 | HAP 注册字体不生效（iconfont 缺字） | `hoa_text_render.c`：`RegisterFontBuffer`/`RegisterFont` 按 family 匹配 | `HOA-TEXT: register_font_buffer family=iconfont len=28948`；UI 上 iconfont 图标正常显示 |
| 3 | 富文本单色/无粗斜体 | `hoa_text_render.c` + `native_drawing_bridge.c`：每 run 的 fontFamily/weight/slant/color；合成粗体/斜体 | 截图：彩色/加粗文本正常；`HOA-TEXT` 逐字形日志 |
| 4 | 排版行高/省略号错（找剧页文字重叠） | 真实 FreeType metrics；`HoATypography` 快照 maxLines/textAlign/fontHeight/ellipsis | `.pi/baseline/after_text_fix.png`、找剧页截图无重叠 |
| 5 | 彩色 emoji 不显示（COLR v1） | `hoa_text_render.c`：新增 `hoa_rasterize_colr_v1_locked()` 软件合成器 | `HOA-TEXT`：`selftest emoji 😀/👍/❤ ok=1 color=1 w/h>0`；PPM dump 转 PNG 目视确认 |
| 6 | 全屏「全屏观看」失败（shown=false） | `window_napi_shim.c`（libb.so）：补齐 JsWindow API、rotationChange 事件、window 枚举、方向枚举翻译 | 点击后 log：`HOA-WIN ... shown=true`、`route succeeded`、`mRotation=ROTATION_2`、横屏截图 2520x1080 |
| 7 | 播放/滑动时 SIGSEGV（TPVideoRendering） | `egl_window_shim.c` + `elf_patch_jni.c` GOT 重定向 | logcat 无该崩溃；`stress_wesee.py --swipes 30` PASS |
| 8 | 8714 Debug Control 不可用 / JSON 非法 | `AndroidDebugControlBackend.kt`、`HoaDebugAgent.kt`、`hoa_debug_bridge.cpp` | `debug_ctl.py slots` → agentAvailable:true；`tree` ok:true；screenshot 输出 PNG |
| 9 | 压测脚本误判崩溃 | `scripts/stress_wesee.py` 区分 CRASH/EXTERNAL | 30 swipes / 30 swipes+4 tabs 均 PASS |

## 复验命令（设备端）

```bash
export ANDROID_SERIAL=ZY22BZT3JM
adb forward tcp:8712 tcp:8712 && adb forward tcp:8714 tcp:8714
adb logcat -G 64M
# 文本诊断
adb shell "run-as app.hackeris.hoa touch files/hoa_text_debug"
python3 scripts/hap_ctl.py launch com.tencent.weishi.hm --restart
adb logcat -d | grep -E "HOA-TEXT: (selftest emoji|cjk SC|colrv1)"
# 全屏：找横屏视频（带「全屏观看」按钮）点击，验证 mRotation
adb shell dumpsys window | grep -o "mRotation=ROTATION_[0-9]"
# 压测
python3 scripts/stress_wesee.py --swipes 30
# Debug control
python3 scripts/debug_ctl.py slots
python3 scripts/debug_ctl.py tree --slot 0 | head -40
```

## 关键日志摘录（2026-12-18）

文本（CJK SC）：
```
HOA-TEXT: cjk SC face selected: NotoSansCJK-Regular.ttc idx=2
```

COLR v1 emoji：
```
HOA-TEXT: colrv1 U+1F600 gi=1849 ok w=37 h=36 left=1 top=29
HOA-TEXT: selftest emoji 😀 U+1F600 ok=1 w=37 h=36 color=1 adv=40.00
HOA-TEXT: selftest emoji 👍 U+1F44D ok=1 w=33 h=36 color=1 adv=40.00
HOA-TEXT: selftest emoji ❤ U+2764 ok=1 w=38 h=36 color=1 adv=40.00
```

全屏进入：
```
HOA-WIN: getPreferredOrientation -> 1
VideoRotation: landscape=true elapsedMs=6 begin source=0 layer=0 waitFrame=true
HOA-WIN: setPreferredOrientation(7) intercepted -> native 2
HOA-WIN: rotationChange dispatched type=0 orientation=7
HOA-WIN: rotationChange dispatched type=1 orientation=7
HOA.Ability: setRequestedOrientation(8) — current=1 target=2, forwarding
HOA.Ability: onConfigurationChanged orientation=2 screen=802x332 density=480
VideoRotation: landscape=true elapsedMs=450 hostShown index=2 entering=true
NavigationBridge: 鸿蒙横屏窗口展示结果 shown=true
LandscapeVideo/Entry: route succeeded feedId=... from=icon_full_screen
mRotation=ROTATION_2  (截图 2520x1080 横屏全屏视频)
```

全屏退出（系统返回）：
```
HOA-WIN: setPreferredOrientation(1) intercepted -> native 1
HOA.Ability: onConfigurationChanged orientation=1 screen=360x802 density=480
VideoRotation: landscape=false elapsedMs=171 hostShown index=1 entering=false
LandscapeVideo/AutoLandscape: page inactive reason=dispose removed=true activeCount=0
mRotation=ROTATION_0  (截图 1080x2520 竖屏)
```

## 说明与限制

- 全屏验证必须使用**横屏视频**（推荐流里的影视解说/短剧合集条目）；竖屏视频没有「全屏观看」按钮。
  早前用 `dumpsys window` 的 `vsysui=LAYOUT_HIDE_NAVIGATION LAYOUT_FULLSCREEN IMMERSIVE_STICKY`
  作为全屏证据是**错误的**（它是启动默认值），已纠正；有效证据是 `mRotation` 变化 +
  `shown=true` + `route succeeded` + 截图尺寸变化。
- 彩色 emoji 目前覆盖 NotoColorEmoji.ttf 的 COLR v1（solid/linear/radial 渐变、layers、
  transform/scale/rotate/skew、composite）。微视 UI 自身主要用 iconfont，系统 emoji 文本
  （如评论）现已可显示彩色字形。
- 无法全量编译 ArkUI-X，故所有修复以 libb.so shim / GOT 重定向 / libnative_drawing 源码补丁完成。
- 未 push（本地 commit）。

## 相关 commit

- `a6027f843` fix(weishi): text rendering, fullscreen, EGL window crash, debug control
- `d62ae925e` fix(window): make weishi fullscreen work (JsWindow NAPI shim + orientation enum translation)
- `61b9a7b37` feat(text): render COLR v1 color emoji (NotoColorEmoji) with a paint-graph compositor
