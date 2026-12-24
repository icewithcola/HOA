---
name: hoa-deviceinfo-control
description: >-
  Inspects, overrides, and resets OpenHarmony DeviceInfo fields (brand,
  productModel, deviceType, osFullName, sdkApiVersion, etc.) in HOA over
  HTTP (default port 8711). Use this skill whenever an AI agent needs to
  spoof or customize device identity, OS version, or API level for a running
  HarmonyOS HAP on HOA without restarting the HAP process.
---

# HOA DeviceInfo Control

HOA exposes a shared Ktor HTTP server (`HoaControlServer`, default port `8711`) in the main process that writes DeviceInfo overrides into a shared-memory file (`filesDir/hoa_deviceinfo_state.shm`). Running HAP worker processes (`:hap0`–`:hap9`) read these overrides immediately in `libdeviceinfo_ndk.z.so` (`OH_Get*` APIs) without restarting the HAP, falling back to Android system properties / OpenHarmony defaults when a field is not overridden.

## 1. Prerequisites & Startup

Port 8711 is shared by HAP, debug, DeviceInfo, sensor, vibrator and HiLog controls.
Stopping or rebinding the service affects every client. Use HTTP REST on a trusted network.

`HoaControlServer` runs when **HOA Control** is enabled in the main process on `0.0.0.0:8711`. Forward the port over ADB and verify connectivity:

```bash
# Forward device port to host
adb forward tcp:8711 tcp:8711

# Verify connectivity
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py ping
```

> **Note**: If the device and host are on the same network, target the device IP directly with `--host <device-ip>` instead of `adb forward`.

## 2. Supported Fields (31 DeviceInfo + 8 HOA extension fields)

| Type | Count | Canonical JSON Field Names |
| :--- | :--- | :--- |
| **String** | 24 | `deviceType`, `manufacture`, `brand`, `marketName`, `productSeries`, `productModel`, `softwareModel`, `hardwareModel`, `bootloaderVersion`, `abiList`, `securityPatchTag`, `displayVersion`, `incrementalVersion`, `osReleaseType`, `osFullName`, `versionId`, `buildType`, `buildUser`, `buildHost`, `buildTime`, `buildRootHash`, `distributionOSName`, `distributionOSVersion`, `distributionOSReleaseType` |
| **Int** | 7 | `majorVersion`, `seniorVersion`, `featureVersion`, `buildVersion`, `sdkApiVersion`, `firstApiVersion`, `distributionOSApiVersion` |
| **Ext String** | 6 | `bundleAppId`, `bundleFingerprint`, `bundleAppIdentifier`, `oaid`, `aaid`, `netType` |
| **Ext Int** | 2 | `netHasDefault`, `netMetered` |

**HOA extension fields** (ids 31–38) are read by the `@ohos` NAPI shims so the 8711 controller can drive app identity, bundle signature and network state at runtime without restarting the HAP:

| Field | Consumed by | Effect |
| :--- | :--- | :--- |
| `bundleAppId` | `@ohos:bundle.bundleManager` → `signatureInfo.appId` | Signature appId (e.g. an app analytics/signature id) |
| `bundleFingerprint` | `@ohos:bundle.bundleManager` → `signatureInfo.fingerprint` / `appInfo.fingerprint` | Signature fingerprint |
| `bundleAppIdentifier` | `@ohos:bundle.bundleManager` → `BundleInfo.appIdentifier` | App identifier |
| `oaid` | `@ohos:identifier.oaid` → `getOAID()` | OAID (supersedes `HOA_OAID` env) |
| `aaid` | `@hms:core.AAID` → `getAAID()` | AAID (overrides synthetic default) |
| `netHasDefault` | `@ohos:net.connection` → `hasDefaultNetSync()` (0/1) | Network availability |
| `netType` | `@ohos:net.connection` → `getNetCapabilitiesSync()` bearer (`wifi` \| `4g` \| `5g` \| `ethernet` \| `none`) | Network type |
| `netMetered` | `@ohos:net.connection` → `isDefaultNetMeteredSync()` (0/1) | Metered flag |

Unset extension fields fall back to the live OS state (module.json, `/proc/net/route`, Android ConnectivityManager). The two identity fields `oaid` / `aaid` instead have deterministic **synthetic defaults** so HAPs that require a non-empty value work out of the box (and can be overwritten/reset at any time):

| Field | Default |
| :--- | :--- |
| `oaid` | `0d000721-1145-1400-8000-000000114514` |
| `aaid` | `114514` |

`@ohos:identifier.oaid` (`getOAID()`) returns the SHM `oaid` override → else the `HOA_OAID` env var → else the default above. `@hms:core.AAID` (`getAAID()`) returns the SHM `aaid` override → else the default above. Both are re-read on every JS call, so a `deviceinfo_ctl.py set` takes effect immediately for the next call.

> **Defaults**: When not overridden, `manufacture` (`OH_GetManufacture`) and `brand` (`OH_GetBrand`) default to `"Kagura"`, while other fields fall back to Android system properties / OpenHarmony defaults.

## 3. Controlling DeviceInfo Overrides

### Option A: Python CLI (`.agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py`)

Requires Python >= 3.10 (uses PEP 604 `X | None` annotations; on macOS avoid system `/usr/bin/python3` 3.9).

```bash
# Check connectivity, inspect all fields, or list canonical field names
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py ping
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py status
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py fields
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py get brand

# Override a single field (string or integer)
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py set brand HUAWEI
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py set sdkApiVersion 14

# Clear a single field override by passing 'null' or using reset
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py set brand null
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset brand

# Override multiple fields at once (KEY=VALUE pairs or JSON)
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py override \
  brand=HUAWEI \
  marketName="HUAWEI Mate 60 Pro" \
  productModel=ALN-AL00 \
  sdkApiVersion=14

python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py override --json '{"deviceType":"tablet","sdkApiVersion":14}'

# Apply a built-in device profile preset (huawei-phone | tablet | wearable)
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py preset huawei-phone

# Reset specific fields or all overrides back to system defaults
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset brand productModel
python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset all
```

### Option B: HTTP REST (`curl`)

```bash
# Health check
curl -s http://127.0.0.1:8711/deviceinfo/ping

# Inspect all fields / single field
curl -s http://127.0.0.1:8711/status
curl -s http://127.0.0.1:8711/deviceinfo/brand

# Override multiple fields (POST or PUT to /override or /set; null clears a field)
curl -s -X POST http://127.0.0.1:8711/override \
  -H 'Content-Type: application/json' \
  -d '{"brand": "HUAWEI", "productModel": "ALN-AL00", "sdkApiVersion": 14}'

# Override a single field (POST or PUT to /deviceinfo/<field>)
curl -s -X POST http://127.0.0.1:8711/deviceinfo/brand \
  -H 'Content-Type: application/json' \
  -d '{"value": "HUAWEI"}'

# Reset specific fields or all fields
curl -s -X POST http://127.0.0.1:8711/deviceinfo/reset \
  -H 'Content-Type: application/json' \
  -d '{"field": "brand"}'
curl -s -X POST http://127.0.0.1:8711/deviceinfo/reset \
  -H 'Content-Type: application/json' \
  -d '{"all": true}'
curl -s -X DELETE http://127.0.0.1:8711/deviceinfo/brand
```

## 4. Verification & Cleanup

1. **Verify override**: Every `set`, `override`, or `reset` response returns JSON with `"ok": true`. Confirm `"overridden": true`, the expected `"value"`, and an incremented `"globalSeq"` / `"updateCount"` in `GET /status` or `GET /deviceinfo/<field>`.
2. **Cleanup after testing**: Reset all overrides so subsequent tests see the default Android-backed device properties:
   ```bash
   python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset all
   ```

## Further Reference

- CLI tool source: [deviceinfo_ctl.py](./scripts/deviceinfo_ctl.py)
