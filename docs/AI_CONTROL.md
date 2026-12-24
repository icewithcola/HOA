# AI 操控 HOA 实机指南

在仓库根目录运行命令。主机需要 **Python 3.10+**（推荐 3.12）和 adb，设备需要已安装 HOA 并授权 USB 调试。只查看当前页面时，按第 1、3、5 节操作即可，无需重新安装或启动应用。

> **macOS 注意**：系统自带的 `/usr/bin/python3` 是 3.9，运行 `hap_ctl.py` / `deviceinfo_ctl.py` / `hook_ctl.py` 会在导入时直接报 `TypeError: unsupported operand type(s) for |`（脚本用了 PEP 604 的 `X | None` 注解）。不要写死某个绝对解释器路径，而是在运行时挑一个 >= 3.10 的：
>
> ```bash
> PY=$(for c in python3.13 python3.12 python3.11 python3.10 python3; do
>        command -v "$c" >/dev/null 2>&1 || continue
>        "$c" -c 'import sys; sys.exit(0 if sys.version_info >= (3,10) else 1)' >/dev/null 2>&1 || continue
>        command -v "$c"; break
>      done)
> $PY -V   # 需 >= 3.10；为空表示环境里没有，先 uv python install 3.12 或 brew install python@3.12
> ```
>
> 后文所有 `python3 .agents/skills/...` 都可以替换成 `"$PY" .agents/skills/...`。

## 给 AI 的任务示例

> 查看当前前台 HAP，告诉我哪个按钮可以打开设置。保留组件树和截图，不点击、不切换页面。

> 将 ./entry.hap 部署到指定测试机，等待首页出现“开始”按钮，点击一次，验证是否出现“欢迎”。保留操作前后的截图，失败时说明卡在哪一步。

> 在已运行的 com.example.app 中临时模拟手机直立，验证页面方向提示是否更新，结束后恢复原传感器状态。

Agent 按任务先读对应 Skill。跨领域任务可组合使用，例如部署后检查首页需要前两项。

| 任务 | Skill | 主机工具 |
|---|---|---|
| 安装、启动、重启、停止、查询包 | [hoa-hap-control](../.agents/skills/hoa-hap-control/SKILL.md) | [hap_ctl.py](../.agents/skills/hoa-hap-control/scripts/hap_ctl.py) |
| 查前台槽位、组件树、页面截图 | [hoa-debug-control](../.agents/skills/hoa-debug-control/SKILL.md) | [debug_ctl.py](../.agents/skills/hoa-debug-control/scripts/debug_ctl.py) |
| 机型、API 级别与网络字段 | [hoa-deviceinfo-control](../.agents/skills/hoa-deviceinfo-control/SKILL.md) | [deviceinfo_ctl.py](../.agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py) |
| 模拟传感器、查振动、控制 HiLog 隐私显示 | [hoa-control](../.agents/skills/hoa-control/SKILL.md) | [sensor_ctl.py](../.agents/skills/hoa-control/scripts/sensor_ctl.py) · [vibrator_ctl.py](../.agents/skills/hoa-control/scripts/vibrator_ctl.py) · [log_ctl.py](../.agents/skills/hoa-control/scripts/log_ctl.py) |
| 调试自有 HAP 的原生函数参数 | [hoa-native-hook](../.agents/skills/hoa-native-hook/SKILL.md) | [hook_ctl.py](../.agents/skills/hoa-native-hook/scripts/hook_ctl.py) 通过 adb 和 logcat 工作 |

## 1. 连接设备并识别目标

在可信网络中使用。HOA 控制服务默认监听所有接口，无需认证。adb 转发不会关闭设备端的网络监听。默认 HTTP 端口为 `8711`，`8710` 留给 HDC。

先运行 `adb devices -l`，选择状态为 `device` 的目标。多台设备时按任务指定的序列号选择。以下命令在同一个 shell 中执行，将示例序列号替换为实际值。若设备端改过端口，替换右侧的 `tcp:8711`。

```bash
export ANDROID_SERIAL=emulator-5554
PORT=$(adb forward tcp:0 tcp:8711)
echo "$PORT"
```

确认输出为本机分配的端口号。每次单独执行命令的 Agent 需要在后续调用中保留序列号和端口。所有 HTTP 脚本的 `--port` 和 `--host` 都放在子命令之前。

```bash
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" ping
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" slots
```

若服务未启动，在 HOA 设置中开启「HOA 控制」，或执行下列命令再重试。省略 `--ei port` 可沿用已保存的端口。

```bash
adb shell am start-foreground-service -n app.hackeris.hoa/.control.HoaControlService
```

从 `slots` 的 `data` 数组匹配 `bundleName`、`moduleName` 和 `slot`，记录 PID。查看当前页面时选 `foreground=true` 且 `agentAvailable=true` 的目标。没有唯一匹配时先核对目标，不猜槽位。省略 `--slot` 可能选中最近启动的其他 HAP。

## 2. 仅在任务需要时启动或部署

先用以下命令确认包名和入口。示例包名、文件名和后文的槽号均需按实际结果替换。

```bash
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" list
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" info com.example.app
```

按目标选择一项操作。当前页面已就绪时直接进入第 3 节。

| 目标 | 命令 | 检查结果 |
|---|---|---|
| 启动已安装的包 | `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" launch com.example.app` | `data.slot` 和 `data.abilityName` |
| 重启同一包 | `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" launch com.example.app --restart` | 重新查询槽号与 PID |
| 上传主机文件并启动 | `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py --port "$PORT" deploy ./entry.hap` | `data.hap.bundleName`、`data.launched` 和 `data.launch.slot` |

部署默认会停止同包实例并覆盖安装文件。指定入口时按包信息追加 `--module entry --ability EntryAbility`。若命令超时，先查包和槽位，避免重复部署。

启动返回 `ok=true` 后轮询第 1 节的 `slots`。例如每秒一次，最多 15 次。目标进入前台且代理可用后再查首页元素。若 Android 限制后台启动，可用 `adb shell am start -n app.hackeris.hoa/.MainActivity` 将宿主带到前台，再启动已安装的包。

## 3. 看页面、操作一次、验证结果

以下示例假设目标位于槽 2。用独立的临时目录保存证据，避免覆盖上一次结果。

```bash
SLOT=2
OUT=$(mktemp -d)
echo "$OUT"
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" tree --slot "$SLOT" --raw --out "$OUT/before.json"
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" screenshot --slot "$SLOT" --out "$OUT/before.png"
```

1. 在组件树中按 `id`、`text`、`type` 定位目标。文字可能在按钮的子节点上，向上找可点击的容器。核对可见性、禁用状态和截图。缺少属性时用 `--attrs`，排查隐藏节点时用 `--all`。`--fast` 会跳过属性检查，可能缺少文字。
2. 只读任务到此即可。需要点击时，确认前台包和 PID 未变。ArkUI 在 SurfaceView 内渲染，`uiautomator dump` 看不到内部组件。HOA 截图只包含 HAP 表面，可用 `adb exec-out screencap -p > "$OUT/display.png"` 检查系统弹窗、遮挡和窗口偏移。
3. [原生组件树](../app/src/main/cpp/hoa_debug_bridge.cpp)的 `rect` 是窗口内像素 `[x, y, 宽, 高]`。adb 输入使用屏幕坐标。假设窗口与屏幕原点、缩放一致，`[40, 200, 160, 80]` 的中心为 `(120, 240)`。仅在实测匹配时执行 `adb shell input tap 120 240`。有偏移时按全屏截图校准。页面滚动或旋转后重新定位。
4. 等待预期页面出现，再抓同一目标的证据。若切换了 Ability 或进程，重新查槽位。结果不明时先读状态，避免重复点击提交类按钮。

```bash
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" slots
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" tree --slot "$SLOT" --raw --out "$OUT/after.json"
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py --port "$PORT" screenshot --slot "$SLOT" --out "$OUT/after.png"
```

以任务中的可观察结果判定通过。例如点击“开始”后，树中出现可见的“欢迎”，截图中也能读到该文字。若只有截图可用，说明采用了视觉验证。命令成功但页面未变化时，报告未通过或证据不足。

## 4. 临时改变测试条件

这些设置由多个 HAP 共享。先记录原值，每次只改变一个条件，观察目标 HAP 的实际反应。即使验证失败也要恢复并复查。

| 测试 | 读取基线 | 操作与恢复 |
|---|---|---|
| 手机直立 | `python3 .agents/skills/hoa-control/scripts/sensor_ctl.py --port "$PORT" get orientation` | 用 `python3 .agents/skills/hoa-control/scripts/sensor_ctl.py --port "$PORT" set orientation 0 90 0` 注入。原为硬件模式时用 `python3 .agents/skills/hoa-control/scripts/sensor_ctl.py --port "$PORT" mode orientation hardware` 恢复，原为模拟模式时写回原三轴值与精度 |
| 机型兼容 | `python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py --port "$PORT" get brand` | 用 `python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py --port "$PORT" set brand HUAWEI` 测试。原来没有覆盖时用 `python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py --port "$PORT" reset brand`，否则写回原覆盖值 |
| 振动反馈 | `python3 .agents/skills/hoa-control/scripts/vibrator_ctl.py --port "$PORT" status` | 操作前后比较计数与事件，保留已有历史。记录到事件无法证明硬件实际振动 |
| HiLog | `python3 .agents/skills/hoa-control/scripts/log_ctl.py --port "$PORT" private-logs` | 仅在任务需要时追加 `on` 显示新日志中的隐私参数，之后恢复原开关。报告中脱敏 |

## 5. 排错、清理与交付

| 现象 | 下一步 |
|---|---|
| 连接被拒绝或返回意外内容 | 用 `adb forward --list` 核对序列号、本机端口和设备端口，再检查服务开关 |
| 槽位返回 404，代理返回 503 | 重查 `slots`。若 PID 消失，查看 `adb logcat -b crash -d -t 80` 中对应进程的崩溃记录 |
| 树为空或 PNG 获取失败 | 核对前台状态，等待首帧后重试。用全屏截图确认是否停在宿主或系统弹窗 |
| 控制接口返回成功但应用没变化 | 读回覆盖值，确认 HAP 已重新读取字段或订阅对应传感器，再对比界面或日志 |

恢复临时设置，保留原有应用、服务和其他客户端的转发。仅移除本次创建的映射，执行 `adb forward --remove "tcp:$PORT"`。如仅为本次测试开启了控制服务，结束后恢复原开关。不要用全局重置、停止全部槽位或卸载应用代替清理。

报告写明目标设备、包名、槽号、操作、预期与实际结果、证据路径和恢复情况。对外分享前检查截图、树和日志是否含敏感数据。

> 示例报告（虚构）
> 模拟器 emulator-5554，com.example.app，槽 2。点击“开始”一次后，组件树和截图都出现“欢迎”，验证通过。证据保存在 /tmp/example/after.json 和 /tmp/example/after.png。已移除本次转发，应用保持运行。

协议细节见 [HTTP 控制](control-protocol.md)、[HAP 管理](../.agents/skills/hoa-hap-control/references/protocol.md)和[调试响应结构](debug-control-protocol.md)。
