#!/usr/bin/env python3
"""
HOA HAP Control CLI.

Connects to HOA's HoaControlServer (default 127.0.0.1:8711) over HTTP to
upload/install .hap or .app packages, launch or restart HAP abilities,
inspect installed HAPs and process slots, stop running HAPs, or uninstall them.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py ping
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py deploy ./entry-default-signed.hap
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py install ./entry-default-signed.hap --launch
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py install-path /data/local/tmp/app.hap --launch
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py list
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py info com.example.app
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py launch com.example.app --restart
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop com.example.app
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --slot 0
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py stop --all
  python3 .agents/skills/hoa-hap-control/scripts/hap_ctl.py uninstall com.example.app
"""

import argparse
import http.client
import json
import os
import sys
import urllib.parse

CHUNK_SIZE = 64 * 1024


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


def stream_install_file(
    host: str,
    port: int,
    timeout: float,
    file_path: str,
    launch: bool,
    module: str | None,
    ability: str | None,
    force_stop: bool,
) -> tuple[int, dict]:
    if not os.path.isfile(file_path):
        raise FileNotFoundError(f"HAP file not found: {file_path}")
    file_size = os.path.getsize(file_path)
    if file_size <= 0:
        raise ValueError(f"HAP file is empty: {file_path}")

    params: dict[str, str] = {
        "launch": "true" if launch else "false",
        "forceStop": "true" if force_stop else "false",
    }
    if module:
        params["moduleName"] = module
    if ability:
        params["abilityName"] = ability

    query = urllib.parse.urlencode(params)
    target = f"/install?{query}"

    conn = http.client.HTTPConnection(host, port, timeout=timeout)
    try:
        conn.putrequest("POST", target)
        conn.putheader("Content-Type", "application/octet-stream")
        conn.putheader("Content-Length", str(file_size))
        conn.putheader("X-Filename", os.path.basename(file_path))
        conn.putheader("Connection", "close")
        conn.endheaders()

        with open(file_path, "rb") as f:
            while True:
                chunk = f.read(CHUNK_SIZE)
                if not chunk:
                    break
                conn.send(chunk)

        resp = conn.getresponse()
        raw = resp.read().decode("utf-8", errors="replace")
        try:
            parsed = json.loads(raw) if raw else {"ok": resp.status < 400}
        except json.JSONDecodeError:
            parsed = {"ok": False, "error": f"non-JSON response ({resp.status}): {raw}"}
        return resp.status, parsed
    finally:
        conn.close()


def main() -> int:
    parser = argparse.ArgumentParser(description="Control HOA HAP installation and lifecycle")
    parser.add_argument("--host", default="127.0.0.1", help="Target host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8711, help="Target port (default: 8711)")
    parser.add_argument("--timeout", type=float, default=120.0, help="Request timeout in seconds (default: 120)")

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Check HAP control server connectivity")
    sub.add_parser("list", help="List all installed HAPs")
    sub.add_parser("slots", help="Inspect process slots (:hap0-:hap9)")

    p_info = sub.add_parser("info", help="Show details for an installed bundle")
    p_info.add_argument("bundle", help="OHOS bundleName")
    p_info.add_argument("--module", default=None, help="Optional moduleName filter")

    p_install = sub.add_parser("install", help="Upload and install a local .hap or .app file")
    p_install.add_argument("file", help="Local path to .hap or .app file")
    p_install.add_argument("--launch", action="store_true", help="Launch HAP immediately after installing")
    p_install.add_argument("--module", default=None, help="Module name to launch")
    p_install.add_argument("--ability", default=None, help="Ability name to launch")
    p_install.add_argument("--no-stop", action="store_true", help="Do not stop running instances before installing")

    p_deploy = sub.add_parser("deploy", help="Upload, install, and launch a local .hap or .app file")
    p_deploy.add_argument("file", help="Local path to .hap or .app file")
    p_deploy.add_argument("--module", default=None, help="Module name to launch")
    p_deploy.add_argument("--ability", default=None, help="Ability name to launch")
    p_deploy.add_argument("--no-stop", action="store_true", help="Do not stop running instances before installing")

    p_install_path = sub.add_parser("install-path", help="Install a .hap or .app already present on the Android device")
    p_install_path.add_argument("device_path", help="Path on Android device")
    p_install_path.add_argument("--launch", action="store_true", help="Launch HAP immediately after installing")
    p_install_path.add_argument("--module", default=None, help="Module name to launch")
    p_install_path.add_argument("--ability", default=None, help="Ability name to launch")
    p_install_path.add_argument("--no-stop", action="store_true", help="Do not stop running instances before installing")

    p_launch = sub.add_parser("launch", help="Launch an installed HAP")
    p_launch.add_argument("bundle", help="OHOS bundleName")
    p_launch.add_argument("--module", default=None, help="Optional moduleName")
    p_launch.add_argument("--ability", default=None, help="Optional abilityName")
    p_launch.add_argument("--restart", action="store_true", help="Force-stop existing instances of this bundle first")

    p_stop = sub.add_parser("stop", help="Stop running HAP(s)")
    p_stop.add_argument("bundle", nargs="?", default=None, help="OHOS bundleName to stop")
    p_stop.add_argument("--slot", type=int, default=None, help="Process slot index (0..9) to stop")
    p_stop.add_argument("--all", action="store_true", help="Stop all running HAP slots")

    p_uninstall = sub.add_parser("uninstall", help="Stop and uninstall a HAP bundle")
    p_uninstall.add_argument("bundle", help="OHOS bundleName")

    args = parser.parse_args()

    try:
        if args.command == "ping":
            _, resp = request_json(args.host, args.port, args.timeout, "GET", "/hap/ping")
        elif args.command == "list":
            _, resp = request_json(args.host, args.port, args.timeout, "GET", "/haps")
        elif args.command == "slots":
            _, resp = request_json(args.host, args.port, args.timeout, "GET", "/slots")
        elif args.command == "info":
            encoded = urllib.parse.quote(args.bundle, safe="")
            path = f"/hap/{encoded}"
            if args.module:
                path += "?" + urllib.parse.urlencode({"moduleName": args.module})
            _, resp = request_json(args.host, args.port, args.timeout, "GET", path)
        elif args.command == "install":
            _, resp = stream_install_file(
                args.host,
                args.port,
                args.timeout,
                args.file,
                launch=args.launch,
                module=args.module,
                ability=args.ability,
                force_stop=not args.no_stop,
            )
        elif args.command == "deploy":
            _, resp = stream_install_file(
                args.host,
                args.port,
                args.timeout,
                args.file,
                launch=True,
                module=args.module,
                ability=args.ability,
                force_stop=not args.no_stop,
            )
        elif args.command == "install-path":
            payload: dict = {
                "path": args.device_path,
                "launch": args.launch,
                "forceStop": not args.no_stop,
            }
            if args.module:
                payload["moduleName"] = args.module
            if args.ability:
                payload["abilityName"] = args.ability
            _, resp = request_json(args.host, args.port, args.timeout, "POST", "/install/path", payload)
        elif args.command == "launch":
            payload = {
                "bundleName": args.bundle,
                "forceStop": args.restart,
            }
            if args.module:
                payload["moduleName"] = args.module
            if args.ability:
                payload["abilityName"] = args.ability
            _, resp = request_json(args.host, args.port, args.timeout, "POST", "/launch", payload)
        elif args.command == "stop":
            targets = int(args.bundle is not None) + int(args.slot is not None) + int(args.all)
            if targets != 1:
                parser.error("stop requires exactly one of: <bundle>, --slot <n>, or --all")
            if args.all:
                payload = {"all": True}
            elif args.slot is not None:
                payload = {"slot": args.slot}
            else:
                payload = {"bundleName": args.bundle}
            _, resp = request_json(args.host, args.port, args.timeout, "POST", "/stop", payload)
        elif args.command == "uninstall":
            encoded = urllib.parse.quote(args.bundle, safe="")
            _, resp = request_json(args.host, args.port, args.timeout, "DELETE", f"/hap/{encoded}")
        else:
            parser.error(f"unknown command: {args.command}")
            return 1

        print(json.dumps(resp, indent=2, ensure_ascii=False))
        return 0 if resp.get("ok") else 1
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
