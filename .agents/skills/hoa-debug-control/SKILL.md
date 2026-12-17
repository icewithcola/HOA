---
name: hoa-debug-control
description: >-
  Dumps the live ArkUI component tree and captures PNG screenshots of a running
  OpenHarmony HAP page on HOA over TCP/HTTP (default port 8714). Use this skill
  whenever an AI agent needs to inspect the current HOA page hierarchy, find
  components by type/id/text/rect, verify UI layout or rendering, or take a
  screenshot of a running HAP — a HOA-native alternative to `uiautomator dump` /
  `adb exec-out screencap` that works for ArkUI-rendered HAP content.
---

# HOA Debug Control

HOA exposes a dual-protocol TCP/HTTP server (`DebugControlService` /
`DebugControlServer`, default port `8714`) that inspects the live HAP page:

- **Component tree dump** — walks the real ArkUI `FrameNode` tree of the active
  page (`HoaDebugBridge` in `:hapN` → `libhoa_debug.so` → ArkUI
  `GetArkUIAnyFullNodeAPI` / `ArkUIFrameNodeModifier`), returning types,
  inspector `id`, `rect`, visibility, text, clickability, enabled/checked state,
  and optional full component attributes.
- **Page screenshot** — captures the HAP `SurfaceView` with Android `PixelCopy`
  and returns a PNG (`image/png`) of exactly what the HAP rendered (not the
  Android system UI).

The main process (`DebugControlService`) forwards each request to the right
`:hap0`–`:hap9` worker process over an abstract Unix socket
(`hoa_debug_slot<N>`) hosted by `HoaDebugAgent` inside `HoaAbilityActivity`.
Tree traversal and pixel copy run on the HAP UI thread.

## 1. Prerequisites & Startup

Enable **Debug Control** in HOA (Settings → Developer → **Debug Control**
switch; it is on by default), or start the foreground service manually. Then
forward port `8714` and verify connectivity:

```bash
# (Optional) start DebugControlService on port 8714 (--ei port <1024..65535>)
adb shell am start-foreground-service \
  -n app.hackeris.hoa/.debug.DebugControlService \
  --ei port 8714

# Forward device port to host
adb forward tcp:8714 tcp:8714

# Verify connectivity
python3 scripts/debug_ctl.py ping
```

> **Note**: If device and host share a network, pass `--host <device-ip>`
> instead of using `adb forward`.

A HAP must be running (`python3 scripts/hap_ctl.py slots`) for `tree` and
`screenshot`. If no `--slot` is given, the most recently started running slot is
used.

## 2. Inspect Running Slots

```bash
python3 scripts/debug_ctl.py slots
```

Lists every HAP slot with `bundleName`, `moduleName`, `pid`, `state`,
`agentAvailable` (whether the per-process debug agent is reachable), and
`foreground`.

## 3. Dump the Component Tree

```bash
# Dump the active slot's current page
python3 scripts/debug_ctl.py tree

# Target a specific slot, deepen the walk, and include full attributes
python3 scripts/debug_ctl.py tree --slot 0 --depth 16 --attrs

# Include invisible/detached nodes, or skip per-node attribute inspection
python3 scripts/debug_ctl.py tree --all
python3 scripts/debug_ctl.py tree --fast

# Print only the raw tree JSON (no envelope), or save to a file
python3 scripts/debug_ctl.py tree --raw
python3 scripts/debug_ctl.py tree --out /tmp/tree.json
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
python3 scripts/debug_ctl.py screenshot

# Specific slot and output path
python3 scripts/debug_ctl.py screenshot --slot 1 --out /tmp/page1.png
```

Output is a real PNG of the HAP page surface. The CLI validates the PNG magic
before writing the file.

## 5. HTTP REST (`curl`) & Persistent TCP

```bash
# Health check & slot list
curl -s http://127.0.0.1:8714/ping
curl -s http://127.0.0.1:8714/slots

# Component tree (enveloped JSON, raw tree JSON, or by slot path)
curl -s "http://127.0.0.1:8714/tree?slot=0&maxDepth=16&includeAttrs=true"
curl -s "http://127.0.0.1:8714/tree/raw?slot=0&depth=8"
curl -s "http://127.0.0.1:8714/slot/0/tree?fast=true"

# Screenshot: raw PNG bytes, metadata JSON, or base64
curl -s -o page.png "http://127.0.0.1:8714/screenshot?slot=0"
curl -s "http://127.0.0.1:8714/screenshot/meta?slot=0"
curl -s "http://127.0.0.1:8714/screenshot/b64?slot=0"
```

Persistent TCP (newline-delimited) port `8714` also accepts plain text and
JSON-lines commands:

```text
ping
slots
tree [slot] [--depth <n>] [--all] [--attrs] [--fast]
screenshot [slot]
quit
```

```json
{"cmd":"ping"}
{"cmd":"slots"}
{"cmd":"tree","slot":0,"maxDepth":16,"includeAttrs":true}
{"cmd":"screenshot","slot":0}
{"cmd":"screenshot-b64","slot":0}
{"cmd":"quit"}
```

## 6. Verification & Troubleshooting

1. **Verify connectivity**: `python3 scripts/debug_ctl.py ping` → `"ok": true`,
   `data.service == "hoa-debug-control"`.
2. **Verify agent**: `python3 scripts/debug_ctl.py slots` → the running slot shows
   `"agentAvailable": true`.
3. **Common issues**:
   - **503 `No running HAP process slots`** — launch a HAP first
     (`python3 scripts/hap_ctl.py deploy <hap>`), then retry.
   - **503 `Slot N debug agent unreachable`** — the HAP process started before
     `Debug Control` was enabled or the agent failed to start; restart the HAP.
   - **500 `ArkUI debug bridge unavailable`** — `libhoa_debug.so` is missing or
     the ArkUI API version mismatches; rebuild the APK (the native bridge is
     built by CMake).
   - **Empty/blank screenshot** — the page has not rendered a frame yet; wait
     for the first frame and retry.
4. **Cleanup**: screenshots/tree dumps are read-only; nothing to reset. To stop
   the service, disable **Debug Control** in Settings or run
   `adb shell am stopservice -n app.hackeris.hoa/.debug.DebugControlService`.

## Further Reference

- CLI source: [`scripts/debug_ctl.py`](../../../scripts/debug_ctl.py)
- Server: `app/src/main/java/app/hackeris/hoa/debug/` (`DebugControlServer.kt`,
  `DebugCommandHandler.kt`, `AndroidDebugControlBackend.kt`, `HoaDebugAgent.kt`,
  `DebugControlService.kt`)
- Native bridge: `app/src/main/cpp/hoa_debug_bridge.cpp`
