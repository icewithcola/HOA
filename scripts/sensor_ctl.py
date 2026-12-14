#!/usr/bin/env python3
"""
HOA Sensor Control CLI.

Connects to HOA's SensorControlServer (default 127.0.0.1:8711) to read or
inject Accelerometer, Gyroscope, and Orientation values over TCP/JSON.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 scripts/sensor_ctl.py ping
  python3 scripts/sensor_ctl.py list
  python3 scripts/sensor_ctl.py set accel 0.0 0.0 9.81
  python3 scripts/sensor_ctl.py set gyro 0.1 -0.2 0.3
  python3 scripts/sensor_ctl.py set orientation 90.0 15.0 -10.0
  python3 scripts/sensor_ctl.py get orientation
  python3 scripts/sensor_ctl.py mode all hardware
  python3 scripts/sensor_ctl.py reset all
  python3 scripts/sensor_ctl.py demo --hz 20 --duration 5
  python3 scripts/sensor_ctl.py vibrator status
  python3 scripts/sensor_ctl.py vibrator events --since-seq 0
  python3 scripts/sensor_ctl.py vibrator clear
  python3 scripts/sensor_ctl.py vibrator setting off
  python3 scripts/sensor_ctl.py private-logs on
"""

import argparse
import json
import math
import socket
import sys
import time


def send_command(sock: socket.socket, payload: dict) -> dict:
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


def connect(host: str, port: int) -> socket.socket:
    sock = socket.create_connection((host, port), timeout=5.0)
    sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return sock


def main() -> int:
    parser = argparse.ArgumentParser(description="Control HOA virtual sensors and settings")
    parser.add_argument("--host", default="127.0.0.1", help="Target host (default: 127.0.0.1)")
    parser.add_argument("--port", type=int, default=8711, help="Target port (default: 8711)")

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Check server connectivity")
    sub.add_parser("list", help="List all supported sensors and current values")
    p_private_logs = sub.add_parser("private-logs", help="Get or set private HiLog visibility")
    p_private_logs.add_argument("state", nargs="?", choices=["on", "off"], help="Omit to read the current setting")

    p_get = sub.add_parser("get", help="Get one or all sensors")
    p_get.add_argument("sensor", nargs="?", default="all", help="Sensor name/id or 'all'")

    p_set = sub.add_parser("set", help="Set mock values for a sensor (switches to mock mode)")
    p_set.add_argument("sensor", help="accel | gyro | orientation | 1 | 2 | 256")
    p_set.add_argument("x", type=float, help="X value (or alpha in deg for orientation)")
    p_set.add_argument("y", type=float, help="Y value (or beta in deg for orientation)")
    p_set.add_argument("z", type=float, help="Z value (or gamma in deg for orientation)")
    p_set.add_argument("--accuracy", type=int, default=3, choices=[0, 1, 2, 3], help="Accuracy (0..3)")
    p_set.add_argument("--timestamp", type=int, default=0, help="Timestamp in ns (0 = auto)")

    p_mode = sub.add_parser("mode", help="Switch sensor mode between mock and hardware")
    p_mode.add_argument("sensor", help="accel | gyro | orientation | all")
    p_mode.add_argument("mode", choices=["mock", "hardware"], help="Target mode")

    p_reset = sub.add_parser("reset", help="Reset sensor(s) back to hardware mode")
    p_reset.add_argument("sensor", nargs="?", default="all", help="accel | gyro | orientation | all")

    p_demo = sub.add_parser("demo", help="Stream synthetic sine/cosine accel, gyro & orientation waves")
    p_demo.add_argument("--hz", type=float, default=20.0, help="Update rate in Hz (default: 20)")
    p_demo.add_argument("--duration", type=float, default=5.0, help="Duration in seconds (default: 5)")

    p_vib = sub.add_parser("vibrator", help="Inspect vibrator triggers/events and toggle Settings passthrough")
    vib_sub = p_vib.add_subparsers(dest="vib_action", required=True)

    p_vib_status = vib_sub.add_parser("status", help="Get vibrator trigger state and recorded events")
    p_vib_status.add_argument("--since-seq", type=int, default=0, help="Only include events with seq > N")
    p_vib_status.add_argument("--limit", type=int, default=64, help="Max events to return")

    p_vib_events = vib_sub.add_parser("events", help="List recorded vibrator events")
    p_vib_events.add_argument("--since-seq", type=int, default=0, help="Only include events with seq > N")
    p_vib_events.add_argument("--limit", type=int, default=64, help="Max events to return")

    vib_sub.add_parser("clear", help="Clear recorded vibrator events and reset trigger counters")

    p_vib_setting = vib_sub.add_parser("setting", help="Get or set vibrator passthrough switch in Settings")
    p_vib_setting.add_argument(
        "state",
        nargs="?",
        choices=["on", "off", "true", "false"],
        help="Optional target state (omit to read current setting)",
    )

    args = parser.parse_args()

    try:
        with connect(args.host, args.port) as sock:
            if args.command == "ping":
                resp = send_command(sock, {"cmd": "ping"})
                print(json.dumps(resp, indent=2))
            elif args.command == "list":
                resp = send_command(sock, {"cmd": "list"})
                print(json.dumps(resp, indent=2))
            elif args.command == "private-logs":
                payload = {"cmd": "setting_get", "key": "show_private_logs"}
                if args.state is not None:
                    payload.update(cmd="setting_set", value=args.state == "on")
                resp = send_command(sock, payload)
                print(json.dumps(resp, indent=2))
            elif args.command == "get":
                resp = send_command(sock, {"cmd": "get", "sensor": args.sensor})
                print(json.dumps(resp, indent=2))
            elif args.command == "set":
                resp = send_command(
                    sock,
                    {
                        "cmd": "set",
                        "sensor": args.sensor,
                        "x": args.x,
                        "y": args.y,
                        "z": args.z,
                        "accuracy": args.accuracy,
                        "timestamp": args.timestamp,
                    },
                )
                print(json.dumps(resp, indent=2))
            elif args.command == "mode":
                resp = send_command(sock, {"cmd": "mode", "sensor": args.sensor, "mode": args.mode})
                print(json.dumps(resp, indent=2))
            elif args.command == "reset":
                resp = send_command(sock, {"cmd": "reset", "sensor": args.sensor})
                print(json.dumps(resp, indent=2))
            elif args.command == "demo":
                interval = 1.0 / max(args.hz, 1.0)
                start = time.monotonic()
                frames = 0
                while True:
                    t = time.monotonic() - start
                    if t > args.duration:
                        break
                    ax = 2.5 * math.sin(2.0 * math.pi * 0.5 * t)
                    ay = 2.5 * math.cos(2.0 * math.pi * 0.5 * t)
                    az = 9.80665 + 0.5 * math.sin(2.0 * math.pi * 1.0 * t)
                    gx = 0.8 * math.cos(2.0 * math.pi * 0.5 * t)
                    gy = -0.8 * math.sin(2.0 * math.pi * 0.5 * t)
                    gz = 0.3 * math.sin(2.0 * math.pi * 0.25 * t)
                    alpha = (t * 45.0) % 360.0
                    beta = 25.0 * math.sin(2.0 * math.pi * 0.5 * t)
                    gamma = 15.0 * math.cos(2.0 * math.pi * 0.5 * t)
                    resp = send_command(
                        sock,
                        {
                            "cmd": "batch",
                            "accel": [round(ax, 4), round(ay, 4), round(az, 4)],
                            "gyro": [round(gx, 4), round(gy, 4), round(gz, 4)],
                            "orientation": [round(alpha, 4), round(beta, 4), round(gamma, 4)],
                        },
                    )
                    if not resp.get("ok"):
                        print(f"Demo error: {resp}", file=sys.stderr)
                        return 1
                    frames += 1
                    next_t = start + frames * interval
                    sleep_for = next_t - time.monotonic()
                    if sleep_for > 0:
                        time.sleep(sleep_for)
                print(json.dumps({"ok": True, "cmd": "demo", "frames": frames}))
                return 0
            elif args.command == "vibrator":
                if args.vib_action == "status":
                    resp = send_command(
                        sock,
                        {"cmd": "vibrator_status", "sinceSeq": args.since_seq, "limit": args.limit},
                    )
                    print(json.dumps(resp, indent=2))
                elif args.vib_action == "events":
                    resp = send_command(
                        sock,
                        {"cmd": "vibrator_events", "sinceSeq": args.since_seq, "limit": args.limit},
                    )
                    print(json.dumps(resp, indent=2))
                elif args.vib_action == "clear":
                    resp = send_command(sock, {"cmd": "vibrator_clear"})
                    print(json.dumps(resp, indent=2))
                elif args.vib_action == "setting":
                    payload = {"cmd": "vibrator_setting"}
                    if args.state is not None:
                        payload["enabled"] = args.state in ("on", "true")
                    resp = send_command(sock, payload)
                    print(json.dumps(resp, indent=2))
            return 0 if resp.get("ok") else 1
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
