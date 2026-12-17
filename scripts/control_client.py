#!/usr/bin/env python3
"""
Shared plumbing for HOA control CLIs (port 8711).

All HOA control endpoints (sensor / vibrator / settings) share one dual-protocol
TCP/HTTP server (`SensorControlServer`, default port 8711) and the same
newline-delimited JSON command channel. This module holds only the transport
plumbing (argument defaults, TCP connect, JSON-lines request/response, error
reporting) so that each CLI script owns its own commands without duplicating
socket code. See docs/control-protocol.md for the wire protocol.
"""

import argparse
import json
import socket
import sys

DEFAULT_HOST = "127.0.0.1"
DEFAULT_PORT = 8711


def add_connection_args(parser: argparse.ArgumentParser) -> None:
    """Register the shared --host / --port options on a parser or subparser."""
    parser.add_argument("--host", default=DEFAULT_HOST, help=f"Target host (default: {DEFAULT_HOST})")
    parser.add_argument("--port", type=int, default=DEFAULT_PORT, help=f"Target port (default: {DEFAULT_PORT})")


def connect(host: str = DEFAULT_HOST, port: int = DEFAULT_PORT) -> socket.socket:
    """Open a TCP connection to the HOA control server."""
    sock = socket.create_connection((host, port), timeout=5.0)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return sock


def send_command(sock: socket.socket, payload: dict) -> dict:
    """Send one JSON command as a single line and return the parsed JSON response."""
    line = json.dumps(payload, separators=(",", ":")) + "\n"
    sock.sendall(line.encode("utf-8"))
    buf = bytearray()
    while True:
        chunk = sock.recv(4096)
        if not chunk:
            raise ConnectionError("Server closed connection")
        buf.extend(chunk)
        nl = buf.find(b"\n")
        if nl >= 0:
            raw = buf[:nl].decode("utf-8")
            return json.loads(raw)


def request(host: str, port: int, payload: dict) -> dict:
    """One-shot command: connect, send one JSON command, close."""
    with connect(host, port) as sock:
        return send_command(sock, payload)


def print_response(resp: dict) -> int:
    """Print a response as pretty JSON and return a shell exit code."""
    print(json.dumps(resp, indent=2))
    return 0 if resp.get("ok") else 1


def fail(exc: Exception) -> int:
    print(f"Error: {exc}", file=sys.stderr)
    return 1
