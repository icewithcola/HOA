---
name: hoa-hap-control
description: >-
  Installs, launches, restarts, inspects, stops, and uninstalls OpenHarmony
  HAP/APP packages on HOA over HTTP (default port 8711).
  Use this skill whenever an AI agent needs to upload a .hap or .app file to
  an Android device running HOA, launch or restart a specific HAP ability,
  list installed HAPs or running process slots (:hap0-:hap9), or clean up
  after automated HAP testing.
---

# HOA HAP Control

HOA exposes a shared Ktor HTTP server (`HoaControlService`, default port `8711`) that allows AI agents and host tooling to stream `.hap`/`.app` packages directly into `HapInstaller`, launch HAP abilities into process slots (`:hap0`–`:hap9`), inspect running slots, stop running HAP processes, and uninstall packages without manual UI interaction.

## 1. Prerequisites & Startup

Port 8711 is shared by HAP, debug, DeviceInfo, sensor, vibrator and HiLog controls.
Stopping or rebinding the service affects every client. Use HTTP REST on a trusted network.

Start `HoaControlService` on the Android device (or via HOA's Settings → **HOA Control**), bring HOA to the foreground once if launching abilities from a background service on Android 10+, forward port `8711` over ADB, and verify connectivity:

```bash
# Start HoaControlService on port 8711 (optional --ei port <1024..65535>)
adb shell am start-foreground-service \
  -n app.hackeris.hoa/.control.HoaControlService \
  --ei port 8711

# Recommended on Android 10+: bring HOA to the foreground or grant BAL exemption
# so HoaControlService can launch HoaAbilityActivity windows reliably
adb shell am start -n app.hackeris.hoa/.MainActivity

# Forward device port to host
adb forward tcp:8711 tcp:8711

# Verify connectivity
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py ping
```

> **Note**: If the device and host are on the same network, target the device IP directly with `--host <device-ip>` instead of `adb forward`.

## 2. Quick Agent Workflows (`.agents/skills/hoa-hap-control/scripts/hap_ctl.py`)

Requires Python >= 3.10 (uses PEP 604 `X | None` annotations; on macOS avoid system `/usr/bin/python3` 3.9).

### One-Shot Deploy (Upload + Install + Launch)

```bash
# Stream a local .hap (or single-HAP .app) to HOA, stop any prior running
# instance of that bundle, install it, and launch its mainAbility immediately:
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py deploy /path/to/entry-default-signed.hap

# Deploy and launch a specific module or ability:
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py deploy /path/to/app.hap --module entry --ability EntryAbility
```

### Install Without Launching / Install From Device Path

```bash
# Upload and install only (without launching)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py install /path/to/app.hap

# Upload, install, and launch (equivalent to `deploy`)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py install /path/to/app.hap --launch

# Install a .hap already pushed to the device (e.g. /data/local/tmp/app.hap)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py install-path /data/local/tmp/app.hap --launch
```

> By default, `install`, `deploy`, and `install-path` automatically stop any running instances of the same `bundleName` before overwriting files on disk. Pass `--no-stop` if you want to skip stopping existing slots.

### Launch, Restart, Inspect, Stop, and Uninstall

```bash
# List all installed HAPs (bundleName, moduleName, mainAbility, abilities, runningSlots)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py list

# Inspect a specific bundle
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py info com.example.app

# Inspect all 10 process slots (:hap0 - :hap9)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots

# Launch an already-installed HAP (optionally specify --module / --ability)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py launch com.example.app
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py launch com.example.app --module entry --ability EntryAbility

# Force-stop existing instances of the bundle and relaunch cleanly
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py launch com.example.app --restart

# Stop running HAPs (by bundleName, by slot index, or all slots)
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop com.example.app
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --slot 0
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --all

# Stop running slots and uninstall the HAP
python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py uninstall com.example.app
```

## 3. HTTP REST (`curl`)

You can also drive port `8711` directly with `curl` (useful for non-Python agents):

```bash
# Upload + install + launch in one HTTP request
curl -s -X POST "http://127.0.0.1:8711/install?launch=true" \
  -H "Expect:" -H "Content-Type: application/octet-stream" \
  --data-binary @/path/to/app.hap

# List installed HAPs / inspect slots
curl -s http://127.0.0.1:8711/haps
curl -s http://127.0.0.1:8711/slots

# Launch or restart a HAP
curl -s -X POST http://127.0.0.1:8711/launch \
  -H "Content-Type: application/json" \
  -d '{"bundleName": "com.example.app", "forceStop": true}'

# Stop a bundle / stop all / uninstall
curl -s -X POST http://127.0.0.1:8711/stop \
  -H "Content-Type: application/json" \
  -d '{"bundleName": "com.example.app"}'
curl -s -X DELETE http://127.0.0.1:8711/hap/com.example.app
```

For full JSON schemas, see [protocol.md](./references/protocol.md).

## 4. Verification, Troubleshooting & Cleanup

1. **Verify install & launch**:
   - Every response returns JSON with `"ok": true`.
   - On `deploy` / `install --launch`, confirm `data.hap.bundleName`, `data.launched == true`, and `data.launch.slot` (`0..9`).
   - Run `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots` to confirm the target slot transitions to `"running"` with a live `pid`.
2. **Inspect device logs**:
   ```bash
   adb logcat -d | grep -iE "HOA\.HapControl|HOA\.Ability|HOA\.HapInstaller|SIGABRT|SIGSEGV"
   ```
3. **Common issues**:
   - **Android Background Activity Launch (BAL) blocks window startup**: If `launch` returns `ok: true` with a slot but the HAP window does not appear on screen, bring HOA to the foreground (`adb shell am start -n app.hackeris.hoa/.MainActivity`) or ensure HOA has background start permission / visible foreground state, then run `launch --restart`.
   - **HTTP `503` — all 10 slots full**: Check `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots` and free slots via `python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --all` or `stop --slot <n>`.
4. **Cleanup after testing**:
   ```bash
   python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --all
   ```

## Further Reference

- Full wire protocol (HTTP REST endpoints, streaming upload, response schemas, architecture): [protocol.md](./references/protocol.md)
- CLI tool source: [hap_ctl.py](./scripts/hap_ctl.py)
