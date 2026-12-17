---
name: hoa-control
description: >-
  Controls HOA's port-8711 control server over TCP/HTTP: virtual accelerometer / gyroscope /
  orientation simulation (scripts/sensor_ctl.py), vibrator event inspection and passthrough switch
  (scripts/vibrator_ctl.py), and HiLog private-argument visibility / show_private_logs
  (scripts/log_ctl.py). Use for sensor-driven HAP testing, vibration debugging, or toggling whether
  new HAP logs show original values for private HiLog arguments. One shared port, three separate
  CLI scripts, one protocol reference: docs/control-protocol.md.
---

# HOA Control (port 8711)

HOA exposes one dual-protocol TCP/HTTP server (`SensorControlService` / `SensorControlServer`, default port
`8711`) that backs three independent control domains. **The port and wire protocol are shared, but each domain
has its own CLI script** — never use one script's commands for another domain:

| Domain | CLI script | Sections below |
| :--- | :--- | :--- |
| Virtual sensors (accel / gyro / orientation) | `scripts/sensor_ctl.py` | §2–§3 |
| Vibrator events & passthrough switch | `scripts/vibrator_ctl.py` | §4 |
| HiLog private argument visibility | `scripts/log_ctl.py` | §5 |

Full wire protocol (TCP plain text, JSON-lines, HTTP endpoints, error schema, SHM architecture):
[`docs/control-protocol.md`](../../../docs/control-protocol.md).

All three scripts accept `--host` (default `127.0.0.1`) and `--port` (default `8711`) **before** the subcommand and
share `scripts/control_client.py` for transport only.

## 1. Prerequisites & Startup

Start the foreground control service on the Android device (or via HOA's toolbar menu **Start Sensor Control** /
**启动传感器控制**), forward the port over ADB, and verify connectivity:

```bash
# Start SensorControlService on port 8711 (optional --ei port <1024..65535>)
adb shell am start-foreground-service \
  -n app.hackeris.hoa/.sensor.SensorControlService \
  --ei port 8711

# Forward device port to host
adb forward tcp:8711 tcp:8711

# Verify connectivity (any of the three scripts)
python3 scripts/sensor_ctl.py ping
```

> **Note**: If the device and host are on the same network, target the device IP directly with `--host <device-ip>`
> instead of `adb forward`.

## 2. Sensors — Supported Values & Conventions

`scripts/sensor_ctl.py` writes sensor overrides into a lock-free shared-memory file
(`filesDir/hoa_sensor_state.shm`). Running HAP worker processes (`:hap0`–`:hap9`) read these overrides immediately in
both the C NDK layer (`libohsensor.so` / `OH_Sensor_*`) and the ArkTS NAPI layer (`libsensor_napi.so` / `@ohos.sensor`
/ `@kit.SensorServiceKit`).

| Sensor | OHOS `SensorId` | Aliases | Unit | Hardware Fallback Default |
| :--- | :--- | :--- | :--- | :--- |
| Accelerometer | `1` | `accel`, `acc`, `accelerometer`, `accelerator`, `1` | `m/s^2` | `(0.0, 0.0, 9.80665)` |
| Gyroscope | `2` | `gyro`, `gyr`, `gyroscope`, `2` | `rad/s` | `(0.0, 0.0, 0.0)` |
| Orientation | `256` | `orientation`, `orient`, `ori`, `256` | `deg` | `(0.0, 0.0, 0.0)` |

Standard mobile right-handed screen coordinates (portrait default):
- **+X**: right edge of screen; **-X**: left edge
- **+Y**: top edge of screen; **-Y**: bottom edge
- **+Z**: pointing out of the screen toward the user; **-Z**: behind the screen

Orientation angles (`alpha`, `beta`, `gamma` in degrees):
- **`alpha`** (`[0, 360)`): rotation around **Z** axis (yaw / azimuth)
- **`beta`** (`[-180, 180]`): rotation around **X** axis (pitch; `0` flat screen up, `+90` portrait upright, `±180` flat screen down)
- **`gamma`** (`[-90, 90]`): rotation around **Y** axis (roll; `-90` landscape left edge down, `+90` landscape right edge down)
- In `hardware` mode, `HoaSensorBridge` reuses Android's existing `TYPE_ACCELEROMETER` and `TYPE_GYROSCOPE` sensors via complementary fusion (no separate magnetometer or deprecated `TYPE_ORIENTATION` sensor required).

### Common Physical Presets

| Scenario | Command |
| :--- | :--- |
| Flat on table, screen **up** | `python3 scripts/sensor_ctl.py set accel 0 0 9.81` |
| Flat on table, screen **down** | `python3 scripts/sensor_ctl.py set accel 0 0 -9.81` |
| **Portrait upright** (bottom down) | `python3 scripts/sensor_ctl.py set accel 0 9.81 0` |
| **Landscape left** (left edge down) | `python3 scripts/sensor_ctl.py set accel 9.81 0 0` |
| **Landscape right** (right edge down) | `python3 scripts/sensor_ctl.py set accel -9.81 0 0` |
| **Free fall** | `python3 scripts/sensor_ctl.py set accel 0 0 0` |
| **Yaw** (spin counter-clockwise flat) | `python3 scripts/sensor_ctl.py set gyro 0 0 1.5` |
| **Pitch** (tilt top toward user) | `python3 scripts/sensor_ctl.py set gyro 1.5 0 0` |
| **Roll** (tilt left edge down) | `python3 scripts/sensor_ctl.py set gyro 0 1.5 0` |
| **Stationary gyro** | `python3 scripts/sensor_ctl.py set gyro 0 0 0` |
| **Orientation flat screen up** | `python3 scripts/sensor_ctl.py set orientation 0 0 0` |
| **Orientation facing East (flat)** | `python3 scripts/sensor_ctl.py set orientation 90 0 0` |
| **Orientation portrait upright** | `python3 scripts/sensor_ctl.py set orientation 0 90 0` |
| **Orientation landscape left** | `python3 scripts/sensor_ctl.py set orientation 0 0 -90` |
| **Orientation landscape right** | `python3 scripts/sensor_ctl.py set orientation 0 0 90` |

## 3. Controlling Sensors

Subcommands of `scripts/sensor_ctl.py`: `ping`, `list`, `get`, `set`, `mode`, `reset`, `demo`.

### Option A: Python CLI (`scripts/sensor_ctl.py`)

```bash
# Inject values (automatically switches that sensor to "mock" mode)
python3 scripts/sensor_ctl.py set accel 1.5 -2.5 9.8 --accuracy 3
python3 scripts/sensor_ctl.py set gyro 0.25 -0.5 0.75
python3 scripts/sensor_ctl.py set orientation 90.0 30.0 -15.0

# Read current sensor state
python3 scripts/sensor_ctl.py list
python3 scripts/sensor_ctl.py get accel
python3 scripts/sensor_ctl.py get orientation

# Stream continuous synthetic sine/cosine motion for testing
python3 scripts/sensor_ctl.py demo --hz 20 --duration 5

# Switch mode without overwriting stored values, or reset back to hardware
python3 scripts/sensor_ctl.py mode accel hardware
python3 scripts/sensor_ctl.py reset all
```

### Option B: HTTP REST (`curl`)

```bash
# Set a single sensor
curl -s -X POST http://127.0.0.1:8711/sensor/accel \
  -H 'Content-Type: application/json' \
  -d '{"x": 0.0, "y": 9.81, "z": 0.0, "accuracy": 3}'

curl -s -X POST http://127.0.0.1:8711/sensor/orientation \
  -H 'Content-Type: application/json' \
  -d '{"alpha": 90.0, "beta": 30.0, "gamma": -15.0, "accuracy": 3}'

# Batch update multiple sensors atomically per slot
curl -s -X POST http://127.0.0.1:8711/sensors \
  -H 'Content-Type: application/json' \
  -d '{"accel": [0.0, 0.0, 9.81], "gyro": [0.1, -0.2, 0.0], "orientation": [90.0, 0.0, 0.0]}'

# Read all sensors / reset all sensors
curl -s http://127.0.0.1:8711/sensors
curl -s -X POST http://127.0.0.1:8711/reset
```

### Option C: Persistent TCP Line / JSON Stream

For high-frequency injection without per-request HTTP overhead, open one TCP socket to port `8711` and send
newline-delimited commands (plain text or JSON); see [`docs/control-protocol.md`](../../../docs/control-protocol.md)
for the full wire specification.

## 4. Vibrator — Passthrough Inspection & Settings Toggle

HOA records every HAP vibration (`@ohos.vibrator` / `@kit.SensorServiceKit` / `libohvibrator.z.so`) in a
cross-process event store (`filesDir/hoa_vibrator_state.json`) regardless of whether Android hardware vibration
passthrough is enabled in Settings.

- **Passthrough ON (default)**: vibration events are recorded AND forwarded to Android's `Vibrator`.
- **Passthrough OFF**: vibration events are still recorded (`"triggered": true`, `"androidVibrated": false`), while the physical Android phone stays silent.

Use `scripts/vibrator_ctl.py` (subcommands: `status`, `events`, `clear`, `setting`):

```bash
# Query vibration trigger status and recorded events (optionally filter after a sequence number)
python3 scripts/vibrator_ctl.py status
python3 scripts/vibrator_ctl.py events --since-seq 5 --limit 20

# Clear recorded vibration events and reset trigger counters
python3 scripts/vibrator_ctl.py clear

# Read or change the "Vibrator Passthrough" switch in HOA Settings
python3 scripts/vibrator_ctl.py setting
python3 scripts/vibrator_ctl.py setting off
python3 scripts/vibrator_ctl.py setting on
```

HTTP equivalents (`curl`):

```bash
# Check if vibration was triggered (check data.triggered / data.triggeredSinceSeq / data.events)
curl -s "http://127.0.0.1:8711/vibrator?sinceSeq=0"
curl -s "http://127.0.0.1:8711/vibrator/events"

# Clear recorded events
curl -s -X POST http://127.0.0.1:8711/vibrator/clear

# Read or toggle Settings vibrator passthrough switch
curl -s http://127.0.0.1:8711/vibrator/setting
curl -s -X POST http://127.0.0.1:8711/vibrator/setting \
  -H 'Content-Type: application/json' \
  -d '{"enabled": false}'

# Unified settings endpoint
curl -s http://127.0.0.1:8711/settings
curl -s -X POST http://127.0.0.1:8711/settings \
  -H 'Content-Type: application/json' \
  -d '{"vibratorPassthrough": true}'
```

## 5. HiLog Private Arguments

The HOA Settings switch **Show private HiLog values** is off by default. Toggling it affects new ArkTS HiLog and
native `OH_LOG_Print` output in Logcat, including in HAPs already running. The setting persists after HOA restarts.

Use `scripts/log_ctl.py` (subcommand: `private-logs [on|off]`, omitted = read current setting):

```bash
python3 scripts/log_ctl.py private-logs
python3 scripts/log_ctl.py private-logs on
python3 scripts/log_ctl.py private-logs off
```

Check `data.showPrivateLogs` in the response. HTTP/TCP commands (`setting get|set show_private_logs`,
`GET`/`POST /settings` with `{"showPrivateLogs": true|false}`) are documented in
[`docs/control-protocol.md`](../../../docs/control-protocol.md).

## 6. Verification & Cleanup

1. **Verify injection**: Every `set` or `batch` response returns JSON with `"ok": true`. Confirm `"mode": "mock"`,
   expected `"values"` (`[x, y, z]` or `[alpha, beta, gamma]`), and an incremented `"updateCount"`.
2. **Verify HAP delivery**: Check logcat if debugging HAP callbacks:
   ```bash
   adb logcat -d | grep -iE "HOA\.Sensor|SensorControl"
   ```
3. **Cleanup after testing**: Reset sensors to hardware mode (or stop `SensorControlService`) when finished so physical Android `SensorManager` events resume:
   ```bash
   python3 scripts/sensor_ctl.py reset all
   # Optional: stop the control service
   adb shell am stopservice -n app.hackeris.hoa/.sensor.SensorControlService
   ```

## Further Reference

- Full wire protocol (plain text TCP, JSON-lines, HTTP endpoints, error schema, SHM architecture):
  [`docs/control-protocol.md`](../../../docs/control-protocol.md)
- CLI sources: [sensor_ctl.py](../../../scripts/sensor_ctl.py), [vibrator_ctl.py](../../../scripts/vibrator_ctl.py),
  [log_ctl.py](../../../scripts/log_ctl.py), shared transport [control_client.py](../../../scripts/control_client.py)
