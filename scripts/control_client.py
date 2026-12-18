#!/usr/bin/env python3
"""HTTP transport for the HOA sensor, vibration and log clients."""

from contextlib import contextmanager
from http.client import HTTPConnection
from urllib.parse import quote, urlencode
import argparse
import json
import sys

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8711


def add_connection_args(parser: argparse.ArgumentParser) -> None:
    """Register the shared --host / --port options on a parser or subparser."""
    parser.add_argument("--host", default=DEFAULT_HOST, help=f"Target host (default: {DEFAULT_HOST})")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"Target port (default: {DEFAULT_PORT})")


@contextmanager
def connect(host: str = DEFAULT_HOST, port: int = DEFAULT_PORT):
    conn = HTTPConnection(host, port, timeout=5)
    try:
        yield conn
    finally:
        conn.close()


def send_command(conn: HTTPConnection, payload: dict) -> dict:
    data = payload.copy()
    cmd = data.pop("cmd")
    sensor = quote(data.get("sensor", "all"), safe="")
    routes = {
        "ping": ("GET", "/ping"),
        "list": ("GET", "/sensors"),
        "get": ("GET", "/sensors" if sensor == "all" else f"/sensor/{sensor}"),
        "set": ("PUT", f"/sensor/{sensor}"),
        "mode": ("POST", f"/mode/{sensor}"),
        "reset": ("POST", "/reset"),
        "batch": ("PUT", "/sensors"),
        "vibrator_status": ("GET", "/vibrator"),
        "vibrator_events": ("GET", "/vibrator/events"),
        "vibrator_clear": ("DELETE", "/vibrator/events"),
        "vibrator_setting": ("PUT" if "enabled" in data else "GET", "/vibrator/setting"),
        "setting_get": ("GET", "/settings"),
        "setting_set": ("PUT", "/settings"),
    }
    method, path = routes[cmd]
    if cmd in ("vibrator_status", "vibrator_events"):
        path += "?" + urlencode(data)
    if cmd == "setting_set":
        data = {"showPrivateLogs": data["value"]}
    body = json.dumps(data).encode() if method in ("POST", "PUT") else None
    conn.request(method, path, body, {"Content-Type": "application/json"})
    with conn.getresponse() as response:
        return json.loads(response.read())


def request(host: str, port: int, payload: dict) -> dict:
    """One-shot command: connect, send one HTTP request, close."""
    with connect(host, port) as sock:
        return send_command(sock, payload)


def print_response(resp: dict) -> int:
    """Print a response as pretty JSON and return a shell exit code."""
    print(json.dumps(resp, indent=2))
    return 0 if resp.get("ok") else 1


def fail(exc: Exception) -> int:
    print(f"Error: {exc}", file=sys.stderr)
    return 1
