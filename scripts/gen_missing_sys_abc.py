"""Generates the pure-ABC stub modules that ArkUI-X does not implement.

Some HAPs import @ohos / @hms modules that ArkUI-X never ships. When the
ability runtime cannot resolve a module, `import X from "..."` evaluates to
`undefined`; anything that subclasses it then throws
"parent class is not constructor" during module evaluation, which aborts
the whole entry ability script before any page can be created.

Each stub exports a permissive Proxy that works both as a namespace and as a
base class (a class-like proxy target is required for `extends`).

Usage:
  python3 scripts/gen_missing_sys_abc.py --es2abc <path-to-es2abc> [--out <dir>]
"""
import argparse
import os
import subprocess
import sys

DEFAULT_ABCS = [
    "application", "bluetoothmanager", "calendarmanager", "call", "contact",
    "hfp", "hid", "inputconsumer", "inputmethod", "jsleakwatcher",
    "logincomponent", "map", "netquality", "observer", "pan", "pbap",
    "photopickercomponent", "pipwindow", "power", "productviewmanager",
    "rcp", "sendablepreferences", "startupconfigentry", "startupmanager",
]

UNIVERSAL_SOURCE = """\
const __handler = {
    get(target, prop) {
        if (prop === 'then') return undefined;
        if (prop === 'prototype' || prop === 'name' || prop === 'length' ||
            prop === 'call' || prop === 'apply' || prop === 'bind') {
            return target[prop];
        }
        if (prop === 'toString' || prop === 'valueOf') return () => '';
        if (typeof prop === 'symbol') return proxy;
        return proxy;
    },
    apply() { return undefined; },
    construct() { return {}; }
};
const proxy = new Proxy(function () {}, __handler);
export default proxy;
"""


def compile_abc(name: str, source: str, es2abc: str, out_dir: str) -> bool:
    src_dir = os.path.join(out_dir, "_src")
    os.makedirs(src_dir, exist_ok=True)
    js_path = os.path.join(src_dir, name + ".js")
    abc_path = os.path.join(out_dir, name + ".abc")
    with open(js_path, "w", encoding="utf-8") as f:
        f.write(source)
    proc = subprocess.run([es2abc, "--module", "--output", abc_path, js_path],
                          capture_output=True, text=True)
    if proc.returncode != 0:
        print(f"[FAIL] {name}: {proc.stderr.strip()[:300]}", file=sys.stderr)
        return False
    print(f"[ OK ] {name}.abc ({os.path.getsize(abc_path)} bytes)")
    return True


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--es2abc", required=True, help="path to es2abc binary")
    parser.add_argument(
        "--out",
        default=os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))),
                             "app/src/main/assets/sys/systemres/abc"),
        help="output directory for .abc files",
    )
    parser.add_argument("--names", default="",
                        help="comma separated abc basenames (default: known missing set)")
    args = parser.parse_args()
    os.makedirs(args.out, exist_ok=True)

    names = [n.strip() for n in args.names.split(",") if n.strip()] or DEFAULT_ABCS
    failures = sum(0 if compile_abc(n, UNIVERSAL_SOURCE, args.es2abc, args.out) else 1
                   for n in names)
    return 1 if failures else 0


if __name__ == "__main__":
    raise SystemExit(main())
