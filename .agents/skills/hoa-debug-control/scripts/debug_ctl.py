#!/usr/bin/env python3
"""
HOA Debug Control CLI.

Connects to HOA's HoaControlServer (default 127.0.0.1:8711) to dump the live
ArkUI component tree of a running HAP page and capture PNG screenshots of the
page surface — a HOA-native alternative to `uiautomator dump` / `screencap`.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py ping
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py slots
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --slot 0 --depth 12 --attrs
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py tree --out tree.json
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot --out page.png
  python3 .agents/skills/hoa-debug-control/scripts/debug_ctl.py screenshot --slot 1 --out page1.png
"""

import argparse
import http.client
import json
import os
import sys
import urllib.parse


def request_raw(
    host: str,
    port: int,
    timeout: float,
    method: str,
    path: str,
) -> tuple[int, str, bytes]:
    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.request(method, path, headers={"Connection": "close"})
        resp = conn.getresponse()
        body = resp.read()
        content_type = resp.getheader("Content-Type", "")
        return resp.status, content_type, body
    finally:
        conn.close()


def request_json(
    host: str,
    port: int,
    timeout: float,
    path: str,
) -> tuple[int, dict]:
    status, _, body = request_raw(host, port, timeout, "GET", path)
    raw = body.decode("utf-8", errors="replace")
    try:
        parsed = json.loads(raw) if raw else {"ok": status < 400}
    except json.JSONDecodeError:
        parsed = {"ok": False, "error": f"non-JSON response ({status}): {raw[:400]}"}
    return status, parsed


def build_query(params: dict) -> str:
    filtered = {k: v for k, v in params.items() if v is not None}
    return ("?" + urllib.parse.urlencode(filtered)) if filtered else ""


def start_control_service() -> None:
    os.system(
        "adb shell am start-foreground-service "
        "-n app.hackeris.hoa/.control.HoaControlService >/dev/null 2>&1"
    )


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Dump the HOA HAP component tree and capture page screenshots (port 8711)"
    )
    parser.add_argument("--host", default="127.0.0.1", help="Target host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8711, help="Target port (default: 8711)")
    parser.add_argument("--timeout", type=float, default=30.0, help="HTTP timeout in seconds (default: 30)")

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Check debug control server connectivity")
    sub.add_parser("slots", help="List running process slots and debug agent availability")

    p_tree = sub.add_parser("tree", help="Dump the live ArkUI component tree of a running HAP page")
    p_tree.add_argument("slot", nargs="?", type=int, default=None, help="Process slot (0..9); default: active slot")
    p_tree.add_argument("--slot", dest="slot_opt", type=int, default=None, help="Process slot (0..9)")
    p_tree.add_argument("--depth", "--max-depth", dest="max_depth", type=int, default=64,
                        help="Maximum tree depth (1..256, default: 64)")
    p_tree.add_argument("--all", "--include-invisible", dest="include_invisible", action="store_true",
                        help="Include invisible/detached nodes")
    p_tree.add_argument("--attrs", "--include-attrs", dest="include_attrs", action="store_true",
                        help="Include full ArkUI component attributes")
    p_tree.add_argument("--fast", action="store_true", help="Skip per-node attribute inspection (fastest)")
    p_tree.add_argument("--raw", action="store_true", help="Print the raw tree JSON without the envelope")
    p_tree.add_argument("--out", default=None, help="Write JSON to a file instead of stdout")

    p_shot = sub.add_parser("screenshot", help="Capture a PNG screenshot of a running HAP page surface")
    p_shot.add_argument("slot", nargs="?", type=int, default=None, help="Process slot (0..9); default: active slot")
    p_shot.add_argument("--slot", dest="slot_opt", type=int, default=None, help="Process slot (0..9)")
    p_shot.add_argument("--out", "-o", default="hoa-screenshot.png", help="Output PNG file (default: hoa-screenshot.png)")

    args = parser.parse_args()

    try:
        if args.command == "ping":
            _, resp = request_json(args.host, args.port, args.timeout, "/debug/ping")
            print(json.dumps(resp, indent=2))
            return 0 if resp.get("ok") else 1

        if args.command == "slots":
            _, resp = request_json(args.host, args.port, args.timeout, "/debug/slots")
            print(json.dumps(resp, indent=2))
            return 0 if resp.get("ok") else 1

        if args.command == "tree":
            slot = args.slot_opt if args.slot_opt is not None else args.slot
            query = build_query(
                {
                    "slot": slot,
                    "maxDepth": args.max_depth,
                    "includeInvisible": "true" if args.include_invisible else None,
                    "includeAttrs": "true" if args.include_attrs else None,
                    "fast": "true" if args.fast else None,
                }
            )
            path = ("/tree/raw" if args.raw else "/tree") + query
            status, _, body = request_raw(args.host, args.port, args.timeout, "GET", path)
            text = body.decode("utf-8", errors="replace")
            if args.out:
                if status >= 400:
                    print(text, file=sys.stderr)
                    return 1
                with open(args.out, "w", encoding="utf-8") as fh:
                    fh.write(text)
                print(f"Wrote {args.out} ({len(text)} bytes)")
                return 0
            print(text)
            if status >= 400:
                return 1
            if not args.raw:
                try:
                    return 0 if json.loads(text).get("ok") else 1
                except json.JSONDecodeError:
                    return 1
            return 0

        if args.command == "screenshot":
            slot = args.slot_opt if args.slot_opt is not None else args.slot
            path = "/screenshot" + build_query({"slot": slot})
            status, content_type, body = request_raw(args.host, args.port, args.timeout, "GET", path)
            if status >= 400 or "image/png" not in content_type:
                print(body.decode("utf-8", errors="replace"), file=sys.stderr)
                return 1
            if not body.startswith(b"\x89PNG\r\n\x1a\n"):
                print("Error: server did not return PNG data", file=sys.stderr)
                return 1
            with open(args.out, "wb") as fh:
                fh.write(body)
            print(f"Wrote {args.out} ({len(body)} bytes, PNG)")
            return 0

        return 1
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
