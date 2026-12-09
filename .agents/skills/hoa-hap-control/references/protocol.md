# HOA HAP Control Wire Protocol & Architecture Reference

`HapControlServer` listens on TCP port `8712` by default (configurable via `HapControlService` intent extra `--ei port <N>` or `MainActivity` toolbar menu, valid range `1024..65535`).

Each accepted TCP connection auto-detects its protocol from the first line:
- Starts with `GET `, `POST `, `PUT `, `DELETE `, or `OPTIONS ` -> handled as an **HTTP/1.1** request/response with CORS headers (`Connection: close`).
- Anything else -> handled as a **persistent newline-delimited TCP session** supporting both plain-text commands and JSON objects until the client disconnects or sends `quit`.

---

## 1. HTTP/1.1 REST Endpoints

All JSON endpoints return `Content-Type: application/json; charset=utf-8` with `Access-Control-Allow-Origin: *`.

| Method & Path | Purpose | Body / Query Parameters |
| :--- | :--- | :--- |
| `GET /ping` | Health check | — |
| `GET /` or `GET /haps` | List all installed HAPs | — |
| `GET /hap/{bundleName}` | Get info for one bundle (all modules or filtered) | Optional query `?moduleName=...` (alias `module`) |
| `GET /slots` | Inspect all 10 process slots (`:hap0`–`:hap9`) | — |
| `POST` or `PUT /install` (binary) | Stream `.hap` or single-HAP `.app` to device and install | Raw binary body (`Content-Type` not `application/json`, e.g. `application/octet-stream`); supports `Content-Length`, `Transfer-Encoding: chunked`, and `Expect: 100-continue` (max 512 MB). Query: `?launch=true&moduleName=...&abilityName=...&forceStop=true` |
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

## 2. Persistent TCP Plain-Text Commands

Send one command per line (`\n` or `\r\n`). Every command returns one single-line JSON response ending with `\n`. Arguments containing spaces may be wrapped in single or double quotes.

| Command | Description | Example |
| :--- | :--- | :--- |
| `ping` | Health check | `ping` |
| `list` | List all installed HAPs | `list` |
| `info <bundleName> [moduleName]` | Inspect installed bundle (`get` alias accepted) | `info com.example.app` |
| `slots` | Inspect all 10 process slots | `slots` |
| `install <devicePath> [--launch] [--no-stop] [--module <m>] [--ability <a>]` | Install from device path | `install /data/local/tmp/app.hap --launch` |
| `launch <bundleName> [moduleName] [abilityName] [--restart]` | Launch or restart HAP | `launch com.example.app --restart` |
| `stop <bundleName\|all>` | Stop all slots for a bundle or all slots | `stop com.example.app` |
| `stop slot <n>` | Stop a single slot (`0..9`) | `stop slot 0` |
| `uninstall <bundleName>` | Stop and uninstall bundle | `uninstall com.example.app` |
| `help` | List supported text commands | `help` |
| `quit` / `exit` | Close persistent TCP connection cleanly | `quit` |

---

## 3. Persistent TCP JSON-Line Commands

Send one compact JSON object per line (`\n`):

```json
{"cmd":"ping"}
{"cmd":"list"}
{"cmd":"info","bundleName":"com.example.app"}
{"cmd":"slots"}
{"cmd":"install","path":"/data/local/tmp/app.hap","launch":true,"forceStop":true}
{"cmd":"launch","bundleName":"com.example.app","moduleName":"entry","abilityName":"EntryAbility","forceStop":true}
{"cmd":"stop","bundleName":"com.example.app"}
{"cmd":"stop","slot":0}
{"cmd":"stop","all":true}
{"cmd":"uninstall","bundleName":"com.example.app"}
{"cmd":"quit"}
```

---

## 4. Response Schema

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

## 5. Architecture

```text
Agent / CLI (scripts/hap_ctl.py / curl / TCP)
  │  port 8712 (HTTP binary stream or JSON/TCP)
  ▼
Main Process: HapControlService -> HapControlServer -> HapCommandHandler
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
