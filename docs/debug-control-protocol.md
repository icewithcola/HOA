# HOA Debug Control Port 8714 — Wire Protocol & Architecture Reference

> Dedicated debug channel for live HAP page inspection: ArkUI component tree
> dump + PNG screenshot. Skill guide: `.agents/skills/hoa-debug-control/SKILL.md`.
> Related ports: `8711` sensor/vibrator/settings (`docs/control-protocol.md`),
> `8712` HAP lifecycle (`.agents/skills/hoa-hap-control/references/protocol.md`),
> `8713` DeviceInfo (`.agents/skills/hoa-deviceinfo-control/SKILL.md`).

`DebugControlService` hosts `DebugControlServer` on TCP port `8714` by default
(configurable via intent extra `--ei port <N>` or the Settings → Developer →
Debug Control switch, valid range `1024..65535`).

Each accepted TCP connection auto-detects its protocol from the first line:
- Starts with `GET `, `POST `, `PUT `, `DELETE `, or `OPTIONS ` → handled as a
  single **HTTP/1.1** request/response with CORS headers (`Connection: close`).
- Anything else → a **persistent newline-delimited TCP session** supporting both
  plain-text commands and JSON objects until the client disconnects or `quit`.

---

## 1. Architecture

```text
External client (debug_ctl.py / curl / TCP)
  → main process  DebugControlService : DebugControlServer (port 8714)
  → AndroidDebugControlBackend (resolves target slot)
  → abstract Unix socket "\0hoa_debug_slot<N>"
  → :hapN process  HoaDebugAgent (HoaAbilityActivity)
        ├─ tree       → HoaDebugBridge.nativeDumpTree → libhoa_debug.so
        │                 → GetArkUIAnyFullNodeAPI / ArkUIFrameNodeModifier
        └─ screenshot → SurfaceView + PixelCopy → PNG
```

- **Slot selection**: `--slot N` / `slot=N` targets a specific slot (must be
  running). Without a slot, the most recently started running slot is used.
- **Threading**: the agent marshals both tree traversal and `PixelCopy` onto the
  HAP Activity main (ArkUI UI) thread; the socket handler itself runs on a
  background thread.
- **Native bridge (`libhoa_debug.so`)**: resolves `GetArkUIAnyFullNodeAPI` from
  `libarkui_android.so`, validates `ARKUI_NODE_API_VERSION`, and uses
  `ArkUIFrameNodeModifier` methods (`getPageRootNode`, `getChildrenCount`,
  `getChild`, `getNodeType`, `getInspectorId`, `getLayoutSize`,
  `getPositionToWindowWithTransform`, `isVisible`, `isAttached`,
  `getInteractionEventBindingInfo`, `getInspectorInfo`) plus
  `ContainerScope` / `PipelineContext::GetPageRootNode()`.

---

## 2. HTTP/1.1 REST Endpoints

All JSON endpoints return `Content-Type: application/json; charset=utf-8` with
`Access-Control-Allow-Origin: *`. Screenshot endpoints return `image/png`.

| Method & Path | Purpose | Query / Params |
| :--- | :--- | :--- |
| `GET /ping` | Health check | — |
| `GET /slots` (or `/`) | List slots with agent reachability | — |
| `GET /tree` | Component tree (enveloped JSON) | `slot`, `maxDepth`/`depth` (1–256, default 64), `includeInvisible`/`all`, `includeAttrs`/`attrs`, `fast` |
| `GET /tree/raw` | Raw native tree JSON (`root` object) | same as `/tree` |
| `GET /slot/{N}/tree` | Component tree for a specific slot | same as `/tree` |
| `GET /screenshot` | Raw PNG bytes (`image/png`) | `slot` |
| `GET /slot/{N}/screenshot` | Raw PNG bytes for a specific slot | — |
| `GET /screenshot/meta` | Screenshot metadata JSON (no pixels) | `slot` |
| `GET /screenshot/b64` | Screenshot metadata + `base64` PNG | `slot` |
| `OPTIONS *` | CORS preflight | Returns `204 No Content` |

### HTTP Status Codes

| Status | Meaning |
| :--- | :--- |
| `200 OK` | Success (`"ok": true` for JSON) |
| `204 No Content` | CORS `OPTIONS` preflight |
| `400 Bad Request` | Invalid slot/path parameter |
| `404 Not Found` | Unknown endpoint or slot not running |
| `500 Internal Server Error` | Agent-side failure (bridge unavailable, tree dump failed, PixelCopy failed) |
| `503 Service Unavailable` | No running HAP slots or slot debug agent unreachable |

---

## 3. Persistent TCP Plain-Text Commands

One command per line (`\n` or `\r\n`); each returns one single-line JSON object.

| Command | Description | Example |
| :--- | :--- | :--- |
| `ping` | Health check | `ping` |
| `slots` / `list` | List slots + agent availability | `slots` |
| `tree [slot] [--depth <n>] [--all] [--attrs] [--fast]` | Dump component tree | `tree 0 --depth 12 --attrs` |
| `screenshot [slot]` | Screenshot metadata (no pixels) | `screenshot 0` |
| `help` | List supported text commands | `help` |
| `quit` / `exit` | Close the connection cleanly | `quit` |

> Over plain TCP the screenshot response carries metadata only; use the HTTP
> `/screenshot`, `/screenshot/b64`, or JSON `screenshot-b64` command to obtain
> pixels.

---

## 4. Persistent TCP JSON-Line Commands

```json
{"cmd":"ping"}
{"cmd":"slots"}
{"cmd":"tree","slot":0,"maxDepth":16,"includeAttrs":true,"includeInvisible":false,"fast":false}
{"cmd":"screenshot","slot":0}
{"cmd":"screenshot-b64","slot":0}
{"cmd":"quit"}
```

Aliases: `cmd` accepts `tree|dump|hierarchy`, `screenshot|shot|screencap`,
`screenshot-b64|shot-b64`, `slots|list`.

---

## 5. Response Schemas

### Tree (`tree` / `GET /tree`)

```json
{
  "ok": true,
  "cmd": "tree",
  "data": {
    "slot": 0,
    "bundleName": "com.example.demo",
    "moduleName": "entry",
    "abilityName": "EntryAbility",
    "pageUrl": "pages/Index",
    "nodeCount": 42,
    "maxDepth": 64,
    "elapsedMs": 12,
    "apiVersion": 143,
    "instanceId": 0,
    "tree": {
      "type": "Column",
      "uid": 12,
      "id": "mainColumn",
      "rect": [0, 0, 1080, 2400],
      "visible": true,
      "clickable": false,
      "children": [
        { "type": "Text", "uid": 13, "rect": [24, 40, 400, 80], "text": "Hello HOA" }
      ]
    }
  }
}
```

`GET /tree/raw` and `--raw` return the native document directly:
`{"ok":true,"apiVersion":143,"instanceId":0,"nodeCount":42,"root":{...}}`.

Node fields: `type`, `uid`, `id`, `rect`, `visible`, `detached`, `clickable`,
`text`, `enabled`, `focusable`, `focused`, `scrollable`, `checked`, `placeholder`,
and (with `includeAttrs`) `attrs`. `truncated: true` appears if the 6000-node cap
is hit.

### Screenshot (`GET /screenshot/meta` or JSON `screenshot`)

```json
{
  "ok": true,
  "cmd": "screenshot",
  "data": {
    "slot": 0,
    "bundleName": "com.example.demo",
    "moduleName": "entry",
    "abilityName": "EntryAbility",
    "width": 1080,
    "height": 2400,
    "bytes": 123456,
    "format": "png",
    "elapsedMs": 35
  }
}
```

`GET /screenshot/b64` and JSON `screenshot-b64` add `"base64": "<PNG bytes>"`.

### Slots (`slots` / `GET /slots`)

`data` is an array of `{slot, state, pid, bundleName, moduleName,
agentAvailable, foreground}`.

### Error

```json
{ "ok": false, "error": "No running HAP process slots" }
```
