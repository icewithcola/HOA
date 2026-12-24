#!/usr/bin/env python3
"""
HOA Log Control CLI.

Connects to HOA's control server (default 127.0.0.1:8711) to read or toggle the
"Show private HiLog values" setting (setting key ``show_private_logs``). Sensor
and vibrator controls live in their own scripts (.agents/skills/hoa-control/scripts/sensor_ctl.py,
.agents/skills/hoa-control/scripts/vibrator_ctl.py) — same port, same protocol.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-control/scripts/log_ctl.py private-logs
  python3 .agents/skills/hoa-control/scripts/log_ctl.py private-logs on
  python3 .agents/skills/hoa-control/scripts/log_ctl.py private-logs off
"""

import argparse
import sys

from control_client import add_connection_args, fail, print_response, request


def main() -> int:
    parser = argparse.ArgumentParser(description="Control HOA HiLog private argument visibility (port 8711)")
    add_connection_args(parser)

    sub = parser.add_subparsers(dest="command", required=True)

    p_private_logs = sub.add_parser("private-logs", help="Get or set private HiLog visibility")
    p_private_logs.add_argument("state", nargs="?", choices=["on", "off"], help="Omit to read the current setting")

    args = parser.parse_args()

    try:
        if args.command == "private-logs":
            payload = {"cmd": "setting_get", "key": "show_private_logs"}
            if args.state is not None:
                payload.update(cmd="setting_set", value=args.state == "on")
            return print_response(request(args.host, args.port, payload))
        return 1
    except Exception as exc:
        return fail(exc)


if __name__ == "__main__":
    sys.exit(main())
