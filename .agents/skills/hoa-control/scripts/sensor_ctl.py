#!/usr/bin/env python3
"""
HOA Sensor Control CLI.

Connects to HOA's control server (default 127.0.0.1:8711) to read or inject
Accelerometer, Gyroscope, and Orientation values over HTTP/JSON. Vibrator and
HiLog private-visibility controls live in their own scripts
(.agents/skills/hoa-control/scripts/vibrator_ctl.py, .agents/skills/hoa-control/scripts/log_ctl.py) — same port, same protocol.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py ping
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py list
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py set accel 0.0 0.0 9.81
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py set gyro 0.1 -0.2 0.3
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py set orientation 90.0 15.0 -10.0
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py get orientation
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py mode all hardware
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py reset all
  python3 .agents/skills/hoa-control/scripts/sensor_ctl.py demo --hz 20 --duration 5
"""

import argparse
import json
import math
import sys
import time

from control_client import (
    add_connection_args,
    connect,
    fail,
    print_response,
    send_command,
)


def main() -> int:
    parser = argparse.ArgumentParser(description="Control HOA virtual sensors (port 8711)")
    add_connection_args(parser)

    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("ping", help="Check server connectivity")
    sub.add_parser("list", help="List all supported sensors and current values")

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

    args = parser.parse_args()

    try:
        with connect(args.host, args.port) as sock:
            if args.command == "ping":
                return print_response(send_command(sock, {"cmd": "ping"}))
            elif args.command == "list":
                return print_response(send_command(sock, {"cmd": "list"}))
            elif args.command == "get":
                return print_response(send_command(sock, {"cmd": "get", "sensor": args.sensor}))
            elif args.command == "set":
                return print_response(
                    send_command(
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
                )
            elif args.command == "mode":
                return print_response(
                    send_command(sock, {"cmd": "mode", "sensor": args.sensor, "mode": args.mode})
                )
            elif args.command == "reset":
                return print_response(send_command(sock, {"cmd": "reset", "sensor": args.sensor}))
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
            return 1
    except Exception as exc:
        return fail(exc)


if __name__ == "__main__":
    sys.exit(main())
