# HOA control REST API

One Ktor CIO server handles all six control clients. The handlers in `app.hackeris.hoa.control` use kotlinx.serialization and Ktor ContentNegotiation for JSON. Binary uploads, raw trees and PNG responses bypass JSON conversion. Enable **HOA Control** in Settings or run the following commands.

```bash
adb shell am start-foreground-service -n app.hackeris.hoa/.control.HoaControlService --ei port 8711
adb forward tcp:8711 tcp:8711
curl http://127.0.0.1:8711/ping
```

The service uses the saved sensor port (default 8711, range 1024–65535). It listens on all interfaces without authentication. Use a trusted network. The separate HDC device bridge retains its own protocol on 8710. The HTTP server does not accept raw command lines or JSON lines (legacy `handleLine` helpers remain on handler classes for unit tests only).

| Client | Main HTTP routes |
| --- | --- |
| [HAP](../.agents/skills/hoa-hap-control/references/protocol.md) | `GET /haps`, `GET /hap/{bundle}`, `GET /slots`, `POST /install`, `POST /launch`, `POST /stop`, `DELETE /hap/{bundle}`, `POST /uninstall`, `GET /diagnostics`, `GET /boot-timings`, `GET /native-libs`, `GET /logs`, `POST /elf-cache/clear` |
| [Debug](debug-control-protocol.md) | `GET /debug/ping`, `GET /debug/slots`, `GET /tree`, `GET /tree/raw`, `GET /screenshot`, `GET /screenshot/meta`, `GET /screenshot/b64` |
| [DeviceInfo](../.agents/skills/hoa-deviceinfo-control/SKILL.md) | `GET /status` (or `/deviceinfo`), `GET /deviceinfo/ping`, `POST/PUT /override` (or `/set`), `GET/POST/PUT/DELETE /deviceinfo/{field}`, `POST /deviceinfo/reset`, `POST /reset/{field}` |
| Sensors ([hoa-control](../.agents/skills/hoa-control/SKILL.md)) | `GET/POST/PUT /sensors`, `GET/POST/PUT/DELETE /sensor/{idOrName}`, `POST /mode/{idOrName\|all}`, `POST /reset` |
| Vibration ([hoa-control](../.agents/skills/hoa-control/SKILL.md)) | `GET /vibrator`, `GET/DELETE /vibrator/events`, `POST /vibrator/clear`, `GET/POST/PUT /vibrator/setting` |
| HiLog ([hoa-control](../.agents/skills/hoa-control/SKILL.md)) | `GET/POST/PUT /settings` |

Note that `GET /slots` returns the HAP slot table, whereas `GET /debug/slots` adds `agentAvailable` and `foreground` from each process debug agent.

All scripts accept `--host` and `--port` before the subcommand. Use HTTP keep-alive for repeated sensor updates. JSON bodies are limited to 1 MiB. For binary uploads up to 512 MiB, omit `Expect: 100-continue` (curl `-H 'Expect:'`). CIO 2.3 sends only the interim status line, which can stall clients waiting for a blank line.

## 1. Sensor Identifiers & Modes

| Sensor | `sensorId` | Canonical Name | Accepted Aliases |
| :--- | :--- | :--- | :--- |
| Accelerometer | `1` | `accelerometer` | `accel`, `acc`, `accelerometer`, `accelerator`, `1` |
| Gyroscope | `2` | `gyroscope` | `gyro`, `gyr`, `gyroscope`, `2` |
| Orientation | `256` | `orientation` | `orient`, `ori`, `orientation`, `256` |

- **Modes**:
  - `hardware` (`0`): HAP reads live samples from Android `SensorManager` (falling back to resting defaults if the physical sensor is absent). For `orientation`, `HoaSensorBridge` reuses Android's existing `TYPE_ACCELEROMETER` and `TYPE_GYROSCOPE` sensors via complementary fusion.
  - `mock` (`1`): HAP reads the injected values from shared memory. Any `set` or `batch` command automatically switches the target sensor(s) to `mock` mode and triggers immediate delivery to active subscribers.
- **Accuracy** (`0..3`, clamped): `0` (`UNRELIABLE`), `1` (`LOW`), `2` (`MEDIUM`), `3` (`HIGH`, default).
- **Timestamp**: `timestampNs` (`int64`). `0` (default) lets the native sensor engine stamp each delivered event using `CLOCK_BOOTTIME` (fallback `CLOCK_MONOTONIC`).
- **Validation**: `NaN` and `Infinity` floats are rejected (`ok: false`).

---

## 2. HTTP/1.1 REST Endpoints

All endpoints return `Content-Type: application/json; charset=utf-8` with `Access-Control-Allow-Origin: *`.

| Method & Path | Purpose | Body / Query Parameters |
| :--- | :--- | :--- |
| `GET /ping` | Health check | — |
| `GET /` or `GET /sensors` | Get all sensor snapshots | — |
| `GET /sensor/{idOrName}` | Get single sensor snapshot | — |
| `POST` or `PUT /sensor/{idOrName}` | Set mock values | JSON `{"x":..,"y":..,"z":..}`, `{"alpha":..,"beta":..,"gamma":..}`, `{"values":[..]}` or query `?x=..&y=..&z=..` / `?alpha=..&beta=..&gamma=..&accuracy=3&timestamp=0` |
| `POST` or `PUT /sensors` | Batch update sensors | JSON `{"accel":[x,y,z],"gyro":[x,y,z],"orientation":[alpha,beta,gamma]}` |
| `POST /mode/{idOrName\|all}` | Switch mode | JSON `{"mode":"mock"\|"hardware"}` or query `?mode=...` |
| `DELETE /sensor/{idOrName}` | Reset one sensor to `hardware` | — |
| `POST /reset` | Reset one or all sensors | Optional JSON `{"sensor":"accel"\|"all"}` or query `?sensor=...` |
| `GET /vibrator` | Get vibrator trigger state & events | Optional query `?sinceSeq=0&limit=64` |
| `GET /vibrator/events` | Get recorded vibrator events | Optional query `?sinceSeq=0&limit=64` |
| `POST /vibrator/clear` (or `/vibrator/reset`, `DELETE /vibrator/events`) | Clear recorded vibrator events | — |
| `GET /vibrator/setting` (or `GET /settings/vibrator`) | Get vibrator passthrough switch | — |
| `POST` or `PUT /vibrator/setting` (or `/settings/vibrator`) | Set vibrator passthrough switch | JSON `{"enabled":true\|false}` or `{"passthroughEnabled":...}` or query `?enabled=...` |
| `GET /settings` | Read `data.vibratorPassthrough` and `data.showPrivateLogs` | — |
| `POST` or `PUT /settings` | Update one HOA setting | JSON `{"showPrivateLogs":true\|false}` or `{"vibratorPassthrough":true\|false}` (aliases: `vibratorEnabled`, `passthroughEnabled`) |

---

## 3. Response Schema

Success:
```json
{
  "ok": true,
  "cmd": "set",
  "data": {
    "sensorId": 1,
    "name": "accelerometer",
    "mode": "mock",
    "unit": "m/s^2",
    "accuracy": 3,
    "timestampNs": 0,
    "updateCount": 1,
    "values": [1.5, -2.5, 9.8],
    "x": 1.5,
    "y": -2.5,
    "z": 9.8
  }
}
```
(`list`, `get` for `all`, `batch`, `mode`, `reset`, and `GET /sensors` return an array of snapshot objects in `"data"`. Orientation snapshots expose `"alpha"`, `"beta"`, `"gamma"` instead of `"x"`, `"y"`, `"z"` alongside `"values"`.)

Error:
```json
{
  "ok": false,
  "error": "unknown sensor: magnetometer"
}
```

---

## 4. Cross-Process Delivery Architecture

```text
External Client (sensor_ctl.py / vibrator_ctl.py / log_ctl.py / curl)
  │  port 8711
  ▼
Main Process: HoaControlService -> HoaControlServer -> SensorStateStore
  │  mmap (4160 bytes, seqlock, little-endian)
  ▼
filesDir/hoa_sensor_state.shm
  │  read every <= 5 ms (and pushed immediately when updateCount changes)
  ▼
HAP Process (:hap0..:hap9): libohsensor.so (sensor_bridge.c)
  ├── C NDK: OH_Sensor_* (oh_sensor.h)
  └── ArkTS NAPI: libsensor_napi.so -> @ohos.sensor / @kit.SensorServiceKit
```
