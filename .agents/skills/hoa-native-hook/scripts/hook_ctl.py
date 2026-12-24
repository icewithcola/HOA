#!/usr/bin/env python3
r"""
HOA Native Hook Control CLI (hooks file + HOA-HOOK logcat + symbol lookup).

Manages the runtime inline-hook control file read by libb.so's `hoa_hook.c`
(`HOA_HOOK_FILE`, default on-device:
`/data/user/0/app.hackeris.hoa/files/hoa_hooks.txt`).  Each non-comment line is
`<so_basename> <symbol_name>`; the hook is installed when the HAP process
dlopen()s that .so, so no APK reinstall is needed — only a HAP restart.

Operates purely over `adb` (plus `run-as app.hackeris.hoa`) — no other modules
are imported.  Requires Python >= 3.10 (PEP 604 `X | None` annotations); 3.12 is
recommended.  Note macOS's system /usr/bin/python3 is 3.9 and fails at import
time, so pick an interpreter at runtime instead of hardcoding a path:

  PY=$(for c in python3.13 python3.12 python3.11 python3.10 python3; do
         command -v "$c" >/dev/null 2>&1 || continue
         "$c" -c 'import sys; sys.exit(0 if sys.version_info >= (3,10) else 1)' >/dev/null 2>&1 || continue
         command -v "$c"; break
       done)

Usage examples (`--bundle` defaults to `com.example.app`):
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py get
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set libexample.so kfun:foo\(\)\{\}
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set < hooks.txt
  cat hooks.txt | $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set -
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py clear
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py logs --since '12-17 16:16:00.000'
  $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py resolve libexample.so homeChannelBarIndicator --bundle com.example.app
"""

import argparse
import os
import shutil
import subprocess
import sys
import tempfile

PACKAGE = "app.hackeris.hoa"
HOOKS_REL_PATH = "files/hoa_hooks.txt"
HOOKS_LOG_TAG = "HOA-HOOK"
# Host scratch file copied in by `adb push` + `run-as cp`: piping into
# `adb shell run-as ... sh -c 'cat > ...'` is unreliable on current adb builds
# (the shell wrapper can truncate stdin).
HOOKS_HOST_TMP = "/data/local/tmp/hoa_hooks.txt"
DEFAULT_HAP_BUNDLE = "com.example.app"
DEFAULT_NDK_ROOT = os.path.expanduser("~/Library/Android/sdk/ndk/30.0.15729638")


def adb_base() -> list[str]:
    """Return the configured adb command (HOA_ADB env or `adb`)."""
    return os.environ.get("HOA_ADB", "adb").split()


def run(cmd: list[str], **kwargs) -> subprocess.CompletedProcess:
    return subprocess.run(cmd, capture_output=True, text=True, **kwargs)


def run_or_die(cmd: list[str], **kwargs) -> subprocess.CompletedProcess:
    proc = run(cmd, **kwargs)
    if proc.returncode != 0:
        err = (proc.stderr or proc.stdout or "").strip()
        raise RuntimeError(f"command failed ({proc.returncode}): {' '.join(cmd)}\n{err}")
    return proc


def adb_check() -> None:
    """Fail early with a clear message when no adb device is attached."""
    proc = run(adb_base() + ["get-state"])
    if proc.returncode != 0 or proc.stdout.strip() != "device":
        raise RuntimeError(
            "no adb device ready; connect the device or set HOA_ADB. "
            f"adb get-state said: {(proc.stderr or proc.stdout).strip()}"
        )


def run_as(args: list[str], stdin_data: str | None = None) -> subprocess.CompletedProcess:
    """Run a command as the HOA app's uid via `adb shell run-as`."""
    cmd = adb_base() + ["shell", "run-as", PACKAGE] + args
    return run(cmd, input=stdin_data)


def read_hooks() -> str:
    proc = run(adb_base() + ["shell", "run-as", PACKAGE, "cat", HOOKS_REL_PATH])
    if proc.returncode != 0:
        err = (proc.stderr or "").strip()
        if "No such file" in err:
            return ""
        raise RuntimeError(f"failed to read {HOOKS_REL_PATH}: {err}")
    return proc.stdout


def write_hooks(content: str) -> None:
    """Overwrite the on-device hooks file via a push + `run-as cp`."""
    if content and not content.endswith("\n"):
        content += "\n"
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as tmp:
        tmp.write(content)
        host_path = tmp.name
    try:
        proc = run(adb_base() + ["push", host_path, HOOKS_HOST_TMP])
        if proc.returncode != 0:
            raise RuntimeError(f"adb push failed: {(proc.stderr or proc.stdout).strip()}")
        proc = run(adb_base() + ["shell", "run-as", PACKAGE, "cp",
                                 HOOKS_HOST_TMP, HOOKS_REL_PATH])
        if proc.returncode != 0:
            raise RuntimeError(
                f"failed to write {HOOKS_REL_PATH}: {(proc.stderr or proc.stdout).strip()}")
    finally:
        try:
            os.unlink(host_path)
        except OSError:
            pass


def cmd_get(_args) -> int:
    adb_check()
    sys.stdout.write(read_hooks())
    return 0


def cmd_set(args) -> int:
    adb_check()
    lines = collect_lines(args.lines)
    cleaned = [ln.rstrip("\n") for ln in lines if ln.strip() and not ln.lstrip().startswith("#")]
    if not cleaned:
        raise RuntimeError("set: no hook lines supplied (use --lines, stdin, or `clear`)")
    write_hooks("\n".join(cleaned))
    print(f"wrote {len(cleaned)} hook line(s) to {HOOKS_REL_PATH}")
    for ln in cleaned:
        print(f"  {ln}")
    return 0


def collect_lines(argv_lines: list[str]) -> list[str]:
    """Read hook lines from stdin when `-` is passed or stdin is a pipe."""
    stdin_piped = not sys.stdin.isatty()
    if argv_lines == ["-"] or (not argv_lines and stdin_piped):
        data = sys.stdin.read()
        return data.splitlines()
    if argv_lines:
        return argv_lines
    raise RuntimeError("no input: pass lines as arguments, `-`, or pipe via stdin")


def cmd_clear(_args) -> int:
    adb_check()
    write_hooks("")
    print(f"cleared {HOOKS_REL_PATH}")
    return 0


def cmd_logs(args) -> int:
    adb_check()
    base = adb_base() + ["logcat", "-d", "-v", "threadtime"]
    if args.since:
        # logcat accepts `-T <timestamp|count>` or `-t <time>` depending on the
        # build; try -T first and fall back to -t for relative ages like 5m.
        for flag in ("-T", "-t"):
            proc = run(base + [flag, args.since, "-s", HOOKS_LOG_TAG])
            if proc.returncode == 0:
                print(proc.stdout, end="")
                return 0
            err = (proc.stderr or proc.stdout or "").strip()
        raise RuntimeError(f"logcat failed: {err}")
    proc = run(base + ["-s", HOOKS_LOG_TAG])
    if proc.returncode != 0:
        raise RuntimeError(f"logcat failed: {(proc.stderr or proc.stdout).strip()}")
    print(proc.stdout, end="")
    return 0


def find_llvm_tool(name: str) -> str:
    """Locate an LLVM binutils tool (llvm-nm, llvm-objdump, llvm-addr2line)."""
    found = shutil.which(name)
    if found:
        return found
    for root in (os.environ.get("HOA_NDK_ROOT", DEFAULT_NDK_ROOT), os.environ.get("ANDROID_NDK_HOME", "")):
        if not root:
            continue
        for triple in ("darwin-x86_64", "darwin-arm64", "linux-x86_64"):
            cand = os.path.join(root, "toolchains", "llvm", "prebuilt", triple, "bin", name)
            if os.path.isfile(cand):
                return cand
    raise RuntimeError(
        f"{name} not found; set HOA_NDK_ROOT or add it to PATH "
        f"(looked under {DEFAULT_NDK_ROOT}/toolchains/llvm/prebuilt/*/bin)"
    )


def device_so_path(bundle: str, module: str, so: str) -> str:
    return f"files/hap/{bundle}.{module}/libs/arm64-v8a/{so}"


def cmd_resolve(args) -> int:
    """Dump the device-side .so to a temp file and search its .symtab."""
    adb_check()
    rel = device_so_path(args.bundle, args.module, args.so)
    proc = run(adb_base() + ["shell", "run-as", PACKAGE, "stat", "-c", "%s", rel])
    if proc.returncode != 0:
        raise RuntimeError(
            f"{rel} not found on device under files/hap/<bundle>.<module>/libs/arm64-v8a/. "
            "Pass --bundle/--module if the default module differs."
        )
    size = proc.stdout.strip()
    nm = find_llvm_tool("llvm-nm")
    with tempfile.NamedTemporaryFile(prefix="hoa_so_", suffix=".so", delete=False) as tmp:
        tmp_path = tmp.name
    try:
        # Direct `run-as ... cat` streams the (often 400MB+) .so straight over
        # adb; a `sh -c` redirect wrapper truncates under this adb version.
        cmd = adb_base() + ["shell", "run-as", PACKAGE, "cat", rel]
        with open(tmp_path, "wb") as out:
            dl = subprocess.run(cmd, stdout=out, stderr=subprocess.PIPE)
        if dl.returncode != 0:
            raise RuntimeError(f"failed to pull {rel}: {dl.stderr.decode('utf-8', 'replace')}")
        print(f"pulled {rel} ({size} bytes) -> {tmp_path}", file=sys.stderr)
        nm_cmd = [nm, "-n"]
        if args.sizes:
            nm_cmd.append("-S")
        nm_cmd.append(tmp_path)
        nm_out = run_or_die(nm_cmd)
        pattern = args.pattern or args.sym
        matches: list[str] = []
        for line in nm_out.stdout.splitlines():
            if not line.strip():
                continue
            parts = line.split(None, 4 if args.sizes else 3)
            name_idx = 3 if args.sizes else 2
            if len(parts) <= name_idx:
                continue
            sym_name = parts[name_idx]
            if pattern in sym_name or pattern in line:
                matches.append(line)
        if not matches:
            print(f"no symbol matching '{pattern}' in {args.so}", file=sys.stderr)
            return 1
        for line in matches[: args.limit]:
            print(line)
        if len(matches) > args.limit:
            print(f"... {len(matches) - args.limit} more match(es); raise --limit", file=sys.stderr)
        return 0
    finally:
        if not args.keep:
            try:
                os.unlink(tmp_path)
            except OSError:
                pass
        else:
            print(f"kept {tmp_path}", file=sys.stderr)


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Manage HOA runtime native inline-hook control file and HOA-HOOK logs",
        epilog="Hooks file format: one `<so_basename> <symbol_name>` per line, `#` comments. "
               "Changes take effect on next HAP process start (no APK reinstall).",
    )
    sub = parser.add_subparsers(dest="command", required=True)

    sub.add_parser("get", help="Print the current on-device hooks file")

    p_set = sub.add_parser("set", help="Replace the on-device hooks file with new lines")
    p_set.add_argument("lines", nargs="*",
                       help="Hook lines as `<so> <sym>`; omit or pass `-` to read from stdin")

    sub.add_parser("clear", help="Empty the on-device hooks file")

    p_logs = sub.add_parser("logs", help="Dump HOA-HOOK logcat lines")
    p_logs.add_argument("--since", default=None,
                        help="Only lines since this logcat timestamp (e.g. '12-17 16:16:00.000')")

    p_resolve = sub.add_parser("resolve", help="Pull an installed HAP .so and locate kfun: symbols via llvm-nm")
    p_resolve.add_argument("so", help="Library basename (e.g. libexample.so)")
    p_resolve.add_argument("sym", nargs="?", default=None, help="Symbol substring to match")
    p_resolve.add_argument("--pattern", default=None,
                           help="Override the substring filter (e.g. 'homeChannelBarIndicator')")
    p_resolve.add_argument("--bundle", default=DEFAULT_HAP_BUNDLE,
                           help=f"Installed HAP bundleName (default: {DEFAULT_HAP_BUNDLE})")
    p_resolve.add_argument("--module", default="entry", help="Module name under files/hap/<bundle>.<module> (default: entry)")
    p_resolve.add_argument("--sizes", action="store_true", help="Also print symbol sizes (llvm-nm -S)")
    p_resolve.add_argument("--limit", type=int, default=40, help="Max matching lines to print (default: 40)")
    p_resolve.add_argument("--keep", action="store_true", help="Keep the pulled .so temp file")

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    if args.command == "resolve" and not (args.sym or args.pattern):
        parser.error("resolve requires <sym> or --pattern")

    handlers = {
        "get": cmd_get,
        "set": cmd_set,
        "clear": cmd_clear,
        "logs": cmd_logs,
        "resolve": cmd_resolve,
    }
    try:
        return handlers[args.command](args)
    except Exception as exc:
        print(f"Error: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
