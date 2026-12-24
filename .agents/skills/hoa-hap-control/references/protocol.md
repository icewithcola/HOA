# HOA HAP Control Wire Protocol & Architecture Reference

This API shares the Ktor HTTP listener on port 8711. Configure **HOA Control** in Settings.

## 1. HTTP/1.1 REST Endpoints

All JSON endpoints return `Content-Type: application/json; charset=utf-8` with `Access-Control-Allow-Origin: *`.

| Method & Path | Purpose | Body / Query Parameters |
| :--- | :--- | :--- |
| `GET /hap/ping` | Health check | — |
| `GET /haps` | List all installed HAPs | — |
| `GET /hap/{bundleName}` | Get info for one bundle (all modules or filtered) | Optional query `?moduleName=...` (alias `module`) |
| `GET /slots` | Inspect all 10 process slots (`:hap0`–`:hap9`) | — |
| `GET /diagnostics` | Host/runtime diagnostics snapshot | — |
| `GET /boot-timings` | HAP boot timing breakdown | Optional query `?bundleName=...` (alias `bundle`) |
| `GET /native-libs` | Native library inventory / status | — |
| `GET /logs` | Read recent logcat lines | Optional query `?level=V\|D\|I\|W\|E&tag=...&lines=200` (`lines` clamped `1..2000`) |
| `POST /elf-cache/clear` | Clear cached ELF-patched `.so` artifacts | Optional JSON/query `bundleName`, `moduleName` |
| `POST` or `PUT /install` (binary) | Stream `.hap` or single-HAP `.app` to device and install | Raw binary body (`Content-Type` not `application/json`, e.g. `application/octet-stream`); supports `Content-Length`, `Transfer-Encoding: chunked` (omit `Expect: 100-continue`) (max 512 MB). Query: `?launch=true&moduleName=...&abilityName=...&forceStop=true` |
| `POST` or `PUT /install` (JSON) or `POST /install/path` | Install a `.hap` or `.app` already on the device | JSON `{"path":"/data/local/tmp/app.hap","launch":true,"moduleName":"...","abilityName":"...","forceStop":true}` or query params (`restart` alias for `forceStop`) |
| `POST /launch` or `POST /launch/{bundleName}` | Launch an installed HAP ability | JSON `{"bundleName":"...","moduleName":"...","abilityName":"...","forceStop":false}` or query params (`bundle`, `module`, `ability`, `restart` aliases) |
| `POST /stop` or `POST /stop/{bundleName}` | Stop running HAP slot(s) | Path `{bundleName}`, or JSON/query `{"bundleName":"..."}`, `{"slot":0}`, or `{"all":true}` |
| `DELETE /hap/{bundleName}` or `POST /uninstall` | Stop running slots for bundle and uninstall it | Path `{bundleName}`, or JSON/query `{"bundleName":"..."}` |
| `OPTIONS *` | CORS preflight | Returns `204 No Content` |

### HTTP Status Codes

| Status | Meaning |
| :--- | :--- |
| `200 OK` | Request succeeded (`"ok": true`) |
| `204 No Content` | CORS `OPTIONS` preflight |
| `400 Bad Request` | Invalid JSON, missing parameters, invalid slot/identifier, or corrupt HAP |
| `404 Not Found` | Unknown endpoint, missing file path, or bundle/module not installed |
| `411 Length Required` | Binary `/install` missing both `Content-Length` and `Transfer-Encoding: chunked` |
| `413 Payload Too Large` | Binary upload exceeds `512 MB` (`maxUploadBytes`) or JSON exceeds `1 MB` |
| `503 Service Unavailable` | All 10 process slots (`:hap0`–`:hap9`) are occupied |
| `500 Internal Server Error` | Unexpected installation or activity launch error |

---

## 2. Response Schema

### Install + Launch (`deploy` / `install --launch`)

```json
{
  "ok": true,
  "cmd": "install",
  "data": {
    "hap": {
      "bundleName": "com.example.app",
      "moduleName": "entry",
      "mainAbility": "EntryAbility",
      "label": "Example App",
      "versionName": "1.0.0",
      "versionCode": 1000000,
      "type": "entry",
      "abilities": [
        {
          "name": "EntryAbility",
          "type": "page",
          "launchType": "singleton",
          "exported": true
        }
      ],
      "pages": ["pages/Index"],
      "runningSlots": [0]
    },
    "launched": true,
    "stoppedSlots": [],
    "launch": {
      "bundleName": "com.example.app",
      "moduleName": "entry",
      "abilityName": "EntryAbility",
      "slot": 0,
      "stoppedSlots": []
    }
  }
}
```

### Slots (`GET /slots`)

```json
{
  "ok": true,
  "cmd": "slots",
  "data": [
    {
      "slot": 0,
      "state": "running",
      "pid": 18432,
      "bundleName": "com.example.app",
      "moduleName": "entry",
      "contentDir": "/data/user/0/app.hackeris.hoa/files/hap/com.example.app.entry"
    },
    {
      "slot": 1,
      "state": "free",
      "pid": null,
      "bundleName": null,
      "moduleName": null,
      "contentDir": null
    }
  ]
}
```

### Error

```json
{
  "ok": false,
  "error": "Installed HAP not found: com.example.missing"
}
```

---

## 3. Architecture

```text
Agent / CLI (.agents/skills/hoa-hap-control/scripts/hap_ctl.py / curl )
  │  port 8711 (HTTP binary stream or JSON)
  ▼
Main Process: HoaControlService -> HoaControlServer -> HapCommandHandler
  │                                  │
  │  streams .hap/.app to cacheDir   ▼
  └──────────────────────────▶ AndroidHapControlBackend
                                 ├── HapInstaller (extract + ELF patch + pkgContextInfo)
                                 ├── HapBundleLoader (module.json / .app unwrap / label)
                                 └── ProcessSlotManager (:hap0..:hap9 slot allocation & stop)
                                       │
                                       ▼
                                 HoaAbilityActivity0..9 (:hap0..:hap9)
```
