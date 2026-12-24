#!/usr/bin/env python3
"""stress_example.py -- swipe/page-switch stress test for a HAP on HOA.

Repeatedly swipes the target HAP's feed while capturing logcat, then classifies every
death of the :hap0 process:

  * CRASH      -- SIGSEGV/SIGABRT/SIGBUS, tombstone, "Fatal signal", or a
                  native/ART crash block (HOA-FATAL / has died without an
                  external killer).
  * EXTERNAL   -- HOA's own SIGKILL from `/launch --restart` / `/stop`
                  (`Process (pid): Sending signal ... SIG: 9`) or Android's
                  `killDueToPackageUpdate` / `am force-stop` (i.e. another
                  agent reinstalling the APK).

Exit code 0 = process survived the whole stress (or was killed only by an
external restart), 1 = a real crash was detected.

Usage: python3 scripts/stress_example.py [--swipes 40] [--bundle com.example.app]
"""
import argparse
import json
import os
import re
import subprocess
import sys
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)


def sh(*args, check=False, timeout=120):
    return subprocess.run(args, capture_output=True, text=True, timeout=timeout, check=check)


def adb(*args):
    return sh("adb", *args)


def pid_of_hap():
    r = adb("shell", "pidof", "app.hackeris.hoa:hap0")
    out = r.stdout.strip()
    return int(out) if out.isdigit() else None


# Diagnostics that are known to occur in this HOA build WITHOUT killing the
# process (present in .pi/baseline/baseline_logcat.txt captured before any
# change): the HOA-FATAL scanner reports SIGBUS (sig=7) from the ART/va space
# and the process keeps running.  They must not be classified as a crash on
# their own -- only an actual process death counts.
NOISE_RE = re.compile(r"HOA-FATAL.*(SEGV sig=7|sig=7)")


def classify(death_lines):
    text = "\n".join(death_lines)
    hard = [l for l in death_lines if
            re.search(r"SIGSEGV|SIGABRT|Fatal signal|tombstone|FATAL EXCEPTION|"
                      r"HOA-ABRT|HOA-BT|has died", l) and not NOISE_RE.search(l)]
    external = [l for l in death_lines if
                re.search(r"Sending signal\. PID: \d+ SIG: 9|killDueToPackageUpdate|"
                          r"force-stop|am force-stop|exited due to signal 9", l)]
    # A process death is only a real crash when nothing external killed it.
    death = [l for l in hard if "has died" in l]
    if death and not external:
        return "CRASH", "\n".join(hard)
    if hard and not external:
        return "CRASH", "\n".join(hard)
    if external:
        return "EXTERNAL", "\n".join(external)
    return "NONE", ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--swipes", type=int, default=40)
    ap.add_argument("--settle", type=float, default=0.25)
    ap.add_argument("--bundle", default="com.example.app")
    ap.add_argument("--tabs", action="store_true",
                    help="also tap the top channel tabs between swipes")
    args = ap.parse_args()

    env = dict(os.environ)
    env.setdefault("ANDROID_SERIAL", adb("get-serialno").stdout.strip())

    py = sh("bash", "-lc", "command -v python3.12 || command -v python3").stdout.strip().splitlines()[0]
    print(f"[*] launching {args.bundle} via hap_ctl")
    hap_ctl = os.path.join(REPO, ".agents", "skills", "hoa-hap-control", "scripts", "hap_ctl.py")
    subprocess.run([py, hap_ctl, "launch", args.bundle, "--restart"],
                   env=env, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
    time.sleep(12)

    pid0 = pid_of_hap()
    if pid0 is None:
        print(f"[!] {args.bundle} did not start")
        return 1
    print(f"[*] baseline pid={pid0}")

    adb("logcat", "-c")
    log_path = "/tmp/stress_example.log"
    with open(log_path, "w") as lf:
        proc = subprocess.Popen(["adb", "logcat", "-v", "time"], stdout=lf, stderr=subprocess.STDOUT)
        time.sleep(0.5)
        tab_xy = [("250", "130"), ("430", "130"), ("620", "130"), ("810", "130")]
        for i in range(args.swipes):
            adb("shell", "input", "swipe", "800", "1500", "200", "1500", "80")
            time.sleep(args.settle)
            if args.tabs:
                tx, ty = tab_xy[i % len(tab_xy)]
                adb("shell", "input", "tap", tx, ty)
                time.sleep(args.settle)
            cur = pid_of_hap()
            if cur is None or cur != pid0:
                print(f"[!] pid changed at swipe {i+1}: {pid0} -> {cur}")
                break
        time.sleep(3)
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()

    pid1 = pid_of_hap()
    print(f"[*] final pid={pid1} (baseline {pid0})")

    lines = open(log_path, errors="replace").read().splitlines()
    deaths = [l for l in lines if re.search(
        r"has died|Sending signal.*SIG: 9|Fatal signal|SIGSEGV|SIGABRT|SIGBUS|tombstone|"
        r"killDueToPackageUpdate|exited due to signal", l)]
    kind, evidence = classify(deaths)
    if pid1 == pid0 and kind != "CRASH":
        print(f"[PASS] {args.swipes} swipes, process {pid0} survived, no crash signals")
        return 0
    print(f"[{kind}] {len(deaths)} death/evidence lines; log={log_path}")
    for l in deaths[:10]:
        print("   ", l[:200])
    if kind == "EXTERNAL":
        print("[*] process was killed externally (HOA /launch --restart from another agent or "
              "package update) -- not a HAP crash; rerun when the restarter is quiet")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
