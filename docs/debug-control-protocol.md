# HOA Debug Control Port 8711 — Wire Protocol & Architecture Reference

This API shares the Ktor HTTP/1.1 listener on port 8711 (see [control-protocol.md](control-protocol.md)). Configure **HOA Control** in Settings. For CLI usage, see [hoa-debug-control](../.agents/skills/hoa-debug-control/SKILL.md).

## 1. Architecture

```text
External client (debug_ctl.py / curl)
  → main process  HoaControlService : HoaControlServer (port 8711)
  → AndroidDebugControlBackend (resolves target slot)
  → abstract Unix socket "\0hoa_debug_slot<N>"
  → :hapN process  HoaDebugAgent (HoaAbilityActivity)
        ├─ tree       → HoaDebugBridge.nativeDumpTree → libhoa_debug.so
        │                 → GetArkUIAnyFullNodeAPI / ArkUIFrameNodeModifier
        └─ screenshot → SurfaceView + PixelCopy → PNG
```

- **Slot selection**: `slot=N` (alias `processSlot=N`) targets a specific slot (must be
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
| `GET /debug/ping` | Health check | — |
| `GET /debug/slots` | List slots with agent reachability | — |
| `GET /tree` (alias `/dump`) | Component tree (enveloped JSON) | `slot`, `maxDepth`/`depth` (1–256, default 64), `includeInvisible`/`all`, `includeAttrs`/`attrs`, `fast` |
| `GET /tree/raw` (alias `/dump/raw`) | Raw native tree JSON (`root` object) | same as `/tree` |
| `GET /slot/{N}/tree` | Component tree for a specific slot | same as `/tree` |
| `GET /screenshot` (aliases `/shot`, `/screencap`) | Raw PNG bytes (`image/png`) | `slot` |
| `GET /slot/{N}/screenshot` | Raw PNG bytes for a specific slot | — |
| `GET /screenshot/meta` (alias `/shot/meta`) | Screenshot metadata JSON (no pixels) | `slot` |
| `GET /screenshot/b64` (alias `/shot/b64`) | Screenshot metadata + `base64` PNG | `slot` |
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

## 3. Response Schemas

### Tree (`GET /tree`)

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

`GET /tree/raw` returns the native document directly:
`{"ok":true,"apiVersion":143,"instanceId":0,"nodeCount":42,"root":{...}}`.

Node fields: `type`, `uid`, `id`, `rect`, `visible`, `detached`, `clickable`,
`text`, `enabled`, `focusable`, `focused`, `scrollable`, `checked`, `placeholder`,
and (with `includeAttrs`) `attrs`. `truncated: true` appears if the 6000-node cap
is hit.

### Screenshot (`GET /screenshot/meta`)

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

`GET /screenshot/b64` adds `"base64": "<PNG bytes>"`.

### Slots (`GET /debug/slots`)

`data` is an array of `{slot, state, pid, bundleName, moduleName,
agentAvailable, foreground}`.

### Error

```json
{ "ok": false, "error": "No running HAP process slots" }
```
