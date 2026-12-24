#!/usr/bin/env python3
"""
HOA DeviceInfo Control CLI.

Connects to HOA's HoaControlServer (default 127.0.0.1:8711) over HTTP/JSON
to inspect, override, or reset OpenHarmony DeviceInfo (libdeviceinfo_ndk.z.so)
fields across running HAP processes (:hap0-:hap9).

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py ping
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py status
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py get brand
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py set brand HUAWEI
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py set sdkApiVersion 14
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py override brand=HUAWEI marketName="HUAWEI Mate 60 Pro" sdkApiVersion=14
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py override --json '{"brand":"HUAWEI","productModel":"ALN-AL00"}'
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset brand
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py reset all
  python3 .agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py fields
"""

import argparse
import http.client
import json
import sys
import urllib.parse

STRING_FIELDS = (
    "deviceType",
    "manufacture",
    "brand",
    "marketName",
    "productSeries",
    "productModel",
    "softwareModel",
    "hardwareModel",
    "bootloaderVersion",
    "abiList",
    "securityPatchTag",
    "displayVersion",
    "incrementalVersion",
    "osReleaseType",
    "osFullName",
    "versionId",
    "buildType",
    "buildUser",
    "buildHost",
    "buildTime",
    "buildRootHash",
    "distributionOSName",
    "distributionOSVersion",
    "distributionOSReleaseType",
)

INT_FIELDS = (
    "majorVersion",
    "seniorVersion",
    "featureVersion",
    "buildVersion",
    "sdkApiVersion",
    "firstApiVersion",
    "distributionOSApiVersion",
)

# HOA extension fields (ids 31..38) read by the @ohos NAPI shims so the
# 8711 controller can drive app identity / signature / network state at
# runtime without restarting the HAP.
EXT_STRING_FIELDS = (
    "bundleAppId",
    "bundleFingerprint",
    "bundleAppIdentifier",
    "oaid",
    "aaid",
    "netType",
)

EXT_INT_FIELDS = (
    "netHasDefault",
    "netMetered",
)

ALL_FIELDS = (
    set(STRING_FIELDS)
    | set(INT_FIELDS)
    | set(EXT_STRING_FIELDS)
    | set(EXT_INT_FIELDS)
)
INT_FIELD_SET = set(INT_FIELDS) | set(EXT_INT_FIELDS)

PRESETS = {
    "huawei-phone": {
        "deviceType": "phone",
        "manufacture": "HUAWEI",
        "brand": "HUAWEI",
        "marketName": "HUAWEI Mate 60 Pro",
        "productSeries": "ALN",
        "productModel": "ALN-AL00",
        "osFullName": "OpenHarmony-5.0.0.71",
        "displayVersion": "ALN-AL00 5.0.0.71(SP1C00E71R4P1)",
        "osReleaseType": "Release",
        "majorVersion": 5,
        "seniorVersion": 0,
        "featureVersion": 0,
        "buildVersion": 71,
        "sdkApiVersion": 14,
        "firstApiVersion": 12,
        "distributionOSName": "HarmonyOS",
        "distributionOSVersion": "5.0.0",
        "distributionOSApiVersion": 50000,
        "distributionOSReleaseType": "Release",
    },
    "tablet": {
        "deviceType": "tablet",
        "manufacture": "HUAWEI",
        "brand": "HUAWEI",
        "marketName": "HUAWEI MatePad Pro",
        "productSeries": "WGR",
        "productModel": "WGR-W09",
        "sdkApiVersion": 14,
    },
    "wearable": {
        "deviceType": "wearable",
        "manufacture": "HUAWEI",
        "brand": "HUAWEI",
        "marketName": "HUAWEI WATCH 4",
        "productSeries": "ARC",
        "productModel": "ARC-AL00",
        "sdkApiVersion": 14,
    },
}


def request_json(
    host: str,
    port: int,
    timeout: float,
    method: str,
    path: str,
    body_obj: dict | None = None,
) -> tuple[int, dict]:
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        headers = {"Connection": "close"}
        body_bytes = None
        if body_obj is not None:
            body_bytes = json.dumps(body_obj, separators=(",", ":")).encode("utf-8")
            headers["Content-Type"] = "application/json; charset=utf-8"
            headers["Content-Length"] = str(len(body_bytes))
        conn.request(method, path, body=body_bytes, headers=headers)
        resp = conn.getresponse()
        raw = resp.read().decode("utf-8", errors="replace")
        try:
            parsed = json.loads(raw) if raw else {"ok": resp.status < 400}
        except json.JSONDecodeError:
            parsed = {"ok": False, "error": f"non-JSON response ({resp.status}): {raw}"}
        return resp.status, parsed
    finally:
        conn.close()


def parse_field_value(field: str, raw_value: str) -> str | int | None:
    if raw_value == "null":
        return None
    if field in INT_FIELD_SET:
        try:
            return int(raw_value, 0)
        except ValueError as exc:
            raise ValueError(f"Field '{field}' requires an integer value, got '{raw_value}'") from exc
    return raw_value


def parse_kv_pair(item: str) -> tuple[str, str | int | None]:
    if "=" not in item:
        raise ValueError(f"Expected FIELD=VALUE, got '{item}'")
    field, raw_value = item.split("=", 1)
    field = field.strip()
    if not field:
        raise ValueError(f"Empty field name in '{item}'")
    return field, parse_field_value(field, raw_value)


def main() -> int:
    parser = argparse.ArgumentParser(description="Control HOA DeviceInfo overrides")
    parser.add_argument("--host", default="127.0.0.1", help="Target host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8711, help="Target port (default: 8711)")
    parser.add_argument("--timeout", type=float, default=5.0, help="HTTP timeout in seconds (default: 5.0)")

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Check server connectivity")
    sub.add_parser("status", help="Show global DeviceInfo override status and all fields")
    sub.add_parser("list", help="Alias for status")
    sub.add_parser("fields", help="List all canonical DeviceInfo field names and types")

    p_get = sub.add_parser("get", help="Get one field or all fields")
    p_get.add_argument("field", nargs="?", default="all", help="Canonical field name or 'all'")

    p_set = sub.add_parser("set", help="Set a single DeviceInfo field override (or 'null' to clear)")
    p_set.add_argument("field", help="Canonical field name (e.g. brand, productModel, sdkApiVersion)")
    p_set.add_argument("value", help="Value to set (use 'null' to clear override)")

    p_override = sub.add_parser("override", help="Set multiple DeviceInfo field overrides at once")
    p_override.add_argument("pairs", nargs="*", help="FIELD=VALUE pairs (use FIELD=null to clear)")
    p_override.add_argument("--json", dest="json_str", help="JSON object of field overrides")
    p_override.add_argument("--file", dest="json_file", help="Path to JSON file of field overrides")

    p_reset = sub.add_parser("reset", help="Reset one, several, or all DeviceInfo overrides")
    p_reset.add_argument("fields", nargs="*", help="Field name(s) to reset, or 'all' (default: all)")

    p_preset = sub.add_parser("preset", help="Apply a built-in device profile preset")
    p_preset.add_argument("name", choices=sorted(PRESETS.keys()), help="Preset name")

    args = parser.parse_args()

    if args.command == "fields":
        print(
            json.dumps(
                {
                    "stringFields": list(STRING_FIELDS),
                    "intFields": list(INT_FIELDS),
                    "extStringFields": list(EXT_STRING_FIELDS),
                    "extIntFields": list(EXT_INT_FIELDS),
                    "total": len(ALL_FIELDS),
                },
                indent=2,
            )
        )
        return 0

    try:
        if args.command == "ping":
            status, resp = request_json(args.host, args.port, args.timeout, "GET", "/deviceinfo/ping")
        elif args.command in ("status", "list"):
            status, resp = request_json(args.host, args.port, args.timeout, "GET", "/status")
        elif args.command == "get":
            if args.field == "all":
                status, resp = request_json(args.host, args.port, args.timeout, "GET", "/status")
            else:
                encoded = urllib.parse.quote(args.field, safe="")
                status, resp = request_json(args.host, args.port, args.timeout, "GET", f"/deviceinfo/{encoded}")
        elif args.command == "set":
            val = parse_field_value(args.field, args.value)
            encoded = urllib.parse.quote(args.field, safe="")
            status, resp = request_json(
                args.host,
                args.port,
                args.timeout,
                "POST",
                f"/deviceinfo/{encoded}",
                {"value": val},
            )
        elif args.command == "override":
            payload: dict = {}
            if args.json_file:
                with open(args.json_file, "r", encoding="utf-8") as fh:
                    loaded = json.load(fh)
                if not isinstance(loaded, dict):
                    raise ValueError("--file must contain a JSON object")
                payload.update(loaded)
            if args.json_str:
                loaded = json.loads(args.json_str)
                if not isinstance(loaded, dict):
                    raise ValueError("--json must be a JSON object")
                payload.update(loaded)
            for item in args.pairs:
                k, v = parse_kv_pair(item)
                payload[k] = v
            if not payload:
                raise ValueError("Provide at least one FIELD=VALUE pair, --json, or --file")
            status, resp = request_json(args.host, args.port, args.timeout, "POST", "/override", payload)
        elif args.command == "reset":
            targets = args.fields
            if not targets or targets == ["all"]:
                body: dict = {"all": True}
            elif len(targets) == 1:
                body = {"field": targets[0]}
            else:
                body = {"fields": targets}
            status, resp = request_json(args.host, args.port, args.timeout, "POST", "/deviceinfo/reset", body)
        elif args.command == "preset":
            status, resp = request_json(
                args.host,
                args.port,
                args.timeout,
                "POST",
                "/override",
                PRESETS[args.name],
            )
        else:
            raise ValueError(f"Unknown command: {args.command}")

        print(json.dumps(resp, indent=2))
        return 0 if (status < 400 and resp.get("ok")) else 1
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
