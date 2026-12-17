# HOA Control Port 8711 — Wire Protocol & Architecture Reference

> Single port, three domains, three separate CLI scripts: `scripts/sensor_ctl.py` (sensors), `scripts/vibrator_ctl.py` (vibrator), `scripts/log_ctl.py` (HiLog private visibility). Skill guide: `.agents/skills/hoa-control/SKILL.md`.

`SensorControlServer` listens on TCP port `8711` by default (configurable via `SensorControlService` intent extra `--ei port <N>` or `MainActivity` toolbar menu, valid range `1024..65535`).

Each accepted TCP connection auto-detects its protocol from the first line:
- Starts with `GET `, `POST `, `PUT `, `DELETE `, or `OPTIONS ` -> handled as a single **HTTP/1.1** request/response with CORS headers (`Connection: close`).
- Anything else -> handled as a **persistent newline-delimited TCP session** supporting both plain-text commands and JSON objects until the client disconnects or sends `quit`.

---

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

## 2. Persistent TCP Plain-Text Commands

Send one command per line (`\n` or `\r\n`). Every command returns one single-line JSON response ending with `\n`.

| Command | Description | Example |
| :--- | :--- | :--- |
| `ping` | Health check | `ping` |
| `list` | List all sensors and snapshots | `list` |
| `get [sensor\|all]` | Query one sensor or all | `get accel` |
| `set <sensor> <x\|alpha> <y\|beta> <z\|gamma> [accuracy]` | Set mock values and enter `mock` mode | `set orientation 90 15 -10 3` |
| `mode <sensor\|all> <mock\|hardware>` | Switch mode without overwriting values | `mode all hardware` |
| `reset [sensor\|all]` | Reset values to defaults and switch to `hardware` | `reset accel` |
| `vibrator status [sinceSeq]` | Get vibrator trigger state & events | `vibrator status 0` |
| `vibrator events [sinceSeq] [limit]` | List vibrator events | `vibrator events 0 20` |
| `vibrator clear` | Clear recorded vibrator events | `vibrator clear` |
| `vibrator setting [on\|off]` | Get or set Settings passthrough switch | `vibrator setting off` |
| `vibrator on` / `vibrator off` | Turn Settings passthrough on/off | `vibrator off` |
| `setting get [key]` | Read `vibrator_passthrough`, `show_private_logs`, or both | `setting get show_private_logs` |
| `setting set <key> <on\|off>` | Update `vibrator_passthrough` or `show_private_logs` | `setting set show_private_logs on` |
| `help` | List supported text commands | `help` |
| `quit` / `exit` | Close persistent TCP connection cleanly | `quit` |

---

## 3. Persistent TCP JSON-Line Commands

Send one compact JSON object per line (`\n`).

- **Ping / List / Get**:
  ```json
  {"cmd":"ping"}
  {"cmd":"list"}
  {"cmd":"get","sensor":"accel"}
  ```
- **Set single sensor** (accepts `x`/`y`/`z`, `alpha`/`beta`/`gamma`, or `values: [...]`; optional `accuracy` and `timestamp` in ns):
  ```json
  {"cmd":"set","sensor":"accel","x":1.5,"y":-2.5,"z":9.8,"accuracy":3,"timestamp":0}
  {"cmd":"set","sensor":"gyro","values":[0.25,-0.5,0.75]}
  {"cmd":"set","sensor":"orientation","alpha":90.0,"beta":15.0,"gamma":-10.0}
  ```
- **Batch update** (top-level keys or nested `"sensors"` object; optional shared `accuracy` / `timestamp`):
  ```json
  {"cmd":"batch","accel":[0.0,0.0,9.81],"gyro":[0.1,0.0,-0.1],"orientation":[90.0,0.0,0.0]}
  {"cmd":"batch","sensors":{"accel":{"x":1,"y":2,"z":3},"gyro":[0,0,0],"orientation":{"alpha":90,"beta":15,"gamma":-10}},"accuracy":3}
  ```
- **Switch mode / Reset / Quit**:
  ```json
  {"cmd":"mode","sensor":"all","mode":"mock"}
  {"cmd":"reset","sensor":"all"}
  {"cmd":"quit"}
  ```
- **Vibrator status / events / clear / setting**:
  ```json
  {"cmd":"vibrator_status","sinceSeq":0,"limit":64}
  {"cmd":"vibrator_events","sinceSeq":5,"limit":20}
  {"cmd":"vibrator_clear"}
  {"cmd":"vibrator_setting"}
  {"cmd":"vibrator_setting","enabled":false}
  ```
- **Settings**:
  ```json
  {"cmd":"setting_get","key":"vibrator_passthrough"}
  {"cmd":"setting_set","key":"vibrator_passthrough","value":true}
  {"cmd":"setting_get","key":"show_private_logs"}
  {"cmd":"setting_set","key":"show_private_logs","value":false}
  ```

---

## 4. HTTP/1.1 REST Endpoints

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

## 5. Response Schema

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

## 6. Cross-Process Delivery Architecture

```text
External Client (sensor_ctl.py / vibrator_ctl.py / log_ctl.py / curl / TCP)
  │  port 8711
  ▼
Main Process: SensorControlService -> SensorControlServer -> SensorStateStore
  │  mmap (4160 bytes, seqlock, little-endian)
  ▼
filesDir/hoa_sensor_state.shm
  │  read every <= 5 ms (and pushed immediately when updateCount changes)
  ▼
HAP Process (:hap0..:hap9): libohsensor.so (sensor_bridge.c)
  ├── C NDK: OH_Sensor_* (oh_sensor.h)
  └── ArkTS NAPI: libsensor_napi.so -> @ohos.sensor / @kit.SensorServiceKit
```
