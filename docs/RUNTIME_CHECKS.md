# HOA 运行时复验清单

先按[实机指南](AI_CONTROL.md)启用 HOA Control 并选择目标设备。以下示例使用 Ktor 默认端口 `8711`，适用于设备和主机均使用默认端口的情况。

```bash
adb forward tcp:8711 tcp:8711
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py slots
```

确认目标槽位的 `agentAvailable` 为 `true`。将下方的 `0` 换成实际槽位号，检查组件树能否解析、截图能否打开。

```bash
SLOT=0
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --slot "$SLOT"
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot --slot "$SLOT" --out /tmp/shot.png
```

## 文本渲染

按[诊断工具](DEBUG_TOOLING.md)开启文本日志并重启目标 HAP，复验后恢复原设置。

| 检查项 | 通过条件 |
| --- | --- |
| 简体中文字形 | 中文环境下选用简体字形，可在 `HOA-TEXT` 中核对字体名称 |
| 自定义字体 | 注册的字体与指定的 family 匹配，图标无缺字 |
| 富文本与换行 | 颜色、字重和斜体符合预期，多行文本无重叠，截断位置正确 |
| 彩色 emoji | COLR v1 自测输出 `ok=1`、`color=1` 且宽高大于零，截图中颜色正常 |

## 窗口切换

在支持横竖屏切换的页面，分别在切换前、切换后和返回时保存截图并记录窗口方向。

```bash
adb shell dumpsys window | grep -o 'mRotation=ROTATION_[0-9]'
adb logcat -d -s 'HOA-WIN:*'
```

对照旋转事件、窗口方向和截图，确认页面布局随方向变化，返回后恢复原状。系统栏隐藏标志可能在启动时就已设置，不能单独证明切换成功。

## 进程稳定性

连续滑动 30 次，再穿插页面切换重复测试。记录目标进程是否退出、界面是否继续响应。若进程退出，结合系统日志区分原生崩溃、主动重启和安装更新。
