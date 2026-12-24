#!/usr/bin/env python3
"""
HOA Vibrator Control CLI.

Connects to HOA's control server (default 127.0.0.1:8711) to inspect recorded
HAP vibration events and toggle the vibrator passthrough switch. Sensor and
HiLog private-visibility controls live in their own scripts
(.agents/skills/hoa-control/scripts/sensor_ctl.py, .agents/skills/hoa-control/scripts/log_ctl.py) — same port, same protocol.

Usage examples:
  adb forward tcp:8711 tcp:8711
  python3 .agents/skills/hoa-control/scripts/vibrator_ctl.py status
  python3 .agents/skills/hoa-control/scripts/vibrator_ctl.py events --since-seq 0
  python3 .agents/skills/hoa-control/scripts/vibrator_ctl.py clear
  python3 .agents/skills/hoa-control/scripts/vibrator_ctl.py setting off
"""

import argparse
import sys

from control_client import add_connection_args, fail, print_response, request


def main() -> int:
    parser = argparse.ArgumentParser(description="Inspect HOA vibrator triggers and passthrough setting (port 8711)")
    add_connection_args(parser)

    sub = parser.add_subparsers(dest="action", required=True)

    p_status = sub.add_parser("status", help="Get vibrator trigger state and recorded events")
    p_status.add_argument("--since-seq", type=int, default=0, help="Only include events with seq > N")
    p_status.add_argument("--limit", type=int, default=64, help="Max events to return")

    p_events = sub.add_parser("events", help="List recorded vibrator events")
    p_events.add_argument("--since-seq", type=int, default=0, help="Only include events with seq > N")
    p_events.add_argument("--limit", type=int, default=64, help="Max events to return")

    sub.add_parser("clear", help="Clear recorded vibrator events and reset trigger counters")

    p_setting = sub.add_parser("setting", help="Get or set vibrator passthrough switch in Settings")
    p_setting.add_argument(
        "state",
        nargs="?",
        choices=["on", "off", "true", "false"],
        help="Optional target state (omit to read current setting)",
    )

    args = parser.parse_args()

    try:
        if args.action == "status":
            payload = {"cmd": "vibrator_status", "sinceSeq": args.since_seq, "limit": args.limit}
        elif args.action == "events":
            payload = {"cmd": "vibrator_events", "sinceSeq": args.since_seq, "limit": args.limit}
        elif args.action == "clear":
            payload = {"cmd": "vibrator_clear"}
        else:  # setting
            payload = {"cmd": "vibrator_setting"}
            if args.state is not None:
                payload["enabled"] = args.state in ("on", "true")
        return print_response(request(args.host, args.port, payload))
    except Exception as exc:
        return fail(exc)


if __name__ == "__main__":
    sys.exit(main())
