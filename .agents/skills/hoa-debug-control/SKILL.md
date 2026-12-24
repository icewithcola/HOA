---
name: hoa-debug-control
description: >-
  Dumps the live ArkUI component tree and captures PNG screenshots of a running
  OpenHarmony HAP page on HOA over HTTP (default port 8711). Use this skill
  whenever an AI agent needs to inspect the current HOA page hierarchy, find
  components by type/id/text/rect, verify UI layout or rendering, or take a
  screenshot of a running HAP — a HOA-native alternative to `uiautomator dump` /
  `adb exec-out screencap` that works for ArkUI-rendered HAP content.
---

# HOA Debug Control

HOA exposes a shared Ktor HTTP server (`HoaControlService` /
`HoaControlServer`, default port `8711`) that inspects the live HAP page:

- **Component tree dump** — walks the real ArkUI `FrameNode` tree of the active
  page (`HoaDebugBridge` in `:hapN` → `libhoa_debug.so` → ArkUI
  `GetArkUIAnyFullNodeAPI` / `ArkUIFrameNodeModifier`), returning types,
  inspector `id`, `rect`, visibility, text, clickability, enabled/checked state,
  and optional full component attributes.
- **Page screenshot** — captures the HAP `SurfaceView` with Android `PixelCopy`
  and returns a PNG (`image/png`) of exactly what the HAP rendered (not the
  Android system UI).

The main process (`HoaControlService`) forwards each request to the right
`:hap0`–`:hap9` worker process over an abstract Unix socket
(`hoa_debug_slot<N>`) hosted by `HoaDebugAgent` inside `HoaAbilityActivity`.
Tree traversal and pixel copy run on the HAP UI thread.

## 1. Prerequisites & Startup

Port 8711 is shared by HAP, debug, DeviceInfo, sensor, vibrator and HiLog controls.
Stopping or rebinding the service affects every client. Use HTTP REST on a trusted network.

Enable **HOA Control** in HOA (Settings → Developer → **HOA Control**
switch; it is on by default), or start the foreground service manually. Then
forward port `8711` and verify connectivity:

```bash
# (Optional) start HoaControlService on port 8711 (--ei port <1024..65535>)
adb shell am start-foreground-service \
  -n app.hackeris.hoa/.control.HoaControlService \
  --ei port 8711

# Forward device port to host
adb forward tcp:8711 tcp:8711

# Verify connectivity
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py ping
```

> **Note**: If device and host share a network, pass `--host <device-ip>`
> instead of using `adb forward`.

A HAP must be running (`python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots`) for `tree` and
`screenshot`. If no `--slot` is given, the most recently started running slot is
used.

## 2. Inspect Running Slots

```bash
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py slots
```

Lists every HAP slot with `bundleName`, `moduleName`, `pid`, `state`,
`agentAvailable` (whether the per-process debug agent is reachable), and
`foreground`.

## 3. Dump the Component Tree

```bash
# Dump the active slot's current page
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree

# Target a specific slot, deepen the walk, and include full attributes
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --slot 0 --depth 16 --attrs

# Include invisible/detached nodes, or skip per-node attribute inspection
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --all
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --fast

# Print only the raw tree JSON (no envelope), or save to a file
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --raw
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --out /tmp/tree.json
```

Each node has the shape:

```json
{
  "type": "Column",
  "uid": 12,
  "id": "mainColumn",
  "rect": [0, 0, 1080, 2400],
  "visible": true,
  "clickable": true,
  "text": "Hello HOA",
  "enabled": true,
  "children": [ ... ]
}
```

Field meanings:

| Field | Meaning |
| :--- | :--- |
| `type` | ArkUI component tag (`Column`, `Row`, `Text`, `Button`, `List`, `Navigation`, …) |
| `uid` | ArkUI node id (`getIdByNodePtr`) |
| `id` | `inspectorId` / `.id()` when set |
| `rect` | `[x, y, width, height]` in px relative to the window (transform applied) |
| `visible` / `detached` | node visibility / attachment flags |
| `clickable` | any click event registered (base/node/native/built-in) |
| `text` | detected content (`content` / `text` / `label` / `placeholder` / accessibility text) |
| `enabled`, `focusable`, `focused`, `scrollable`, `checked` | state flags when present |
| `attrs` | full ArkUI component attributes (only with `--attrs` / `includeAttrs=true`) |

Useful options: `--depth N` (1–256, default 64), `--all` (include
invisible/detached), `--attrs` (full attributes), `--fast` (skip per-node
attribute inspection — fastest).

## 4. Capture a Page Screenshot

```bash
# Capture the active slot to hoa-screenshot.png
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot

# Specific slot and output path
python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot --slot 1 --out /tmp/page1.png
```

Output is a real PNG of the HAP page surface. The CLI validates the PNG magic
before writing the file.

## 5. HTTP REST (`curl`)

```bash
# Health check & slot list
curl -s http://127.0.0.1:8711/debug/ping
curl -s http://127.0.0.1:8711/debug/slots

# Component tree (enveloped JSON, raw tree JSON, or by slot path)
curl -s "http://127.0.0.1:8711/tree?slot=0&maxDepth=16&includeAttrs=true"
curl -s "http://127.0.0.1:8711/tree/raw?slot=0&depth=8"
curl -s "http://127.0.0.1:8711/slot/0/tree?fast=true"

# Screenshot: raw PNG bytes, metadata JSON, or base64
curl -s -o page.png "http://127.0.0.1:8711/screenshot?slot=0"
curl -s "http://127.0.0.1:8711/screenshot/meta?slot=0"
curl -s "http://127.0.0.1:8711/screenshot/b64?slot=0"
```

## 6. Verification & Troubleshooting

1. **Verify connectivity**: `python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py ping` → `"ok": true`,
   `data.service == "hoa-debug-control"`.
2. **Verify agent**: `python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py slots` → the running slot shows
   `"agentAvailable": true`.
3. **Common issues**:
   - **503 `No running HAP process slots`** — launch a HAP first
     (`python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py deploy <hap>`), then retry.
   - **503 `Slot N debug agent unreachable`** — the HAP process started before
     `Debug Control` was enabled or the agent failed to start; restart the HAP.
   - **500 `ArkUI debug bridge unavailable`** — `libhoa_debug.so` is missing or
     the ArkUI API version mismatches; rebuild the APK (the native bridge is
     built by CMake).
   - **Empty/blank screenshot** — the page has not rendered a frame yet; wait
     for the first frame and retry.
4. **Cleanup**: screenshots/tree dumps are read-only; nothing to reset. To stop
   the service, disable **HOA Control** in Settings or run
   `adb shell am stopservice -n app.hackeris.hoa/.control.HoaControlService`.

## Further Reference

- CLI source: [`debug_ctl.py`](./scripts/debug_ctl.py)
- Shared server in `app/src/main/java/app/hackeris/hoa/control/` (`HoaControlServer.kt`, `HoaControlService.kt`, `DebugCommandHandler.kt`)
- Debug implementation in `app/src/main/java/app/hackeris/hoa/debug/` (`AndroidDebugControlBackend.kt`, `HoaDebugAgent.kt`)
- Native bridge: `app/src/main/cpp/hoa_debug_bridge.cpp`
