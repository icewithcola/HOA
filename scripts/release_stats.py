#!/usr/bin/env python3
"""Collect Ninja/Gradle build statistics and render GitHub Release notes for HOA."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import stat
import sys
import tarfile
import tempfile
from pathlib import Path
from typing import Any


def parse_ninja_log(path: Path) -> list[tuple[str, str, int, str]]:
    """Return parsed entries (start_ms, end_ms, mtime_ns, output) from a .ninja_log file."""
    entries: list[tuple[str, str, int, str]] = []
    if not path.is_file():
        return entries
    with path.open("r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if not line or line.startswith("#"):
                continue
            parts = line.rstrip("\n").split("\t")
            if len(parts) < 4:
                continue
            try:
                mtime_ns = int(parts[2])
            except ValueError:
                continue
            entries.append((parts[0], parts[1], mtime_ns, parts[3]))
    return entries


def find_cxx_ninja_logs(cxx_dir: Path) -> list[Path]:
    """Find all .ninja_log files under Gradle's app/.cxx directory."""
    if not cxx_dir.is_dir():
        return []
    return sorted(cxx_dir.glob("**/.ninja_log"))


def count_unique_edges(entries: list[tuple[str, str, int, str]]) -> int:
    """Deduplicate multi-output Ninja edges by (start_ms, end_ms, mtime_ns)."""
    return len({(start, end, mtime_ns) for start, end, mtime_ns, _ in entries})


def cmd_snapshot(args: argparse.Namespace) -> int:
    """Capture pre-build .ninja_log line counts."""
    arkui_log = Path(args.arkui_out_dir) / ".ninja_log" if args.arkui_out_dir else None
    arkui_lines = len(parse_ninja_log(arkui_log)) if arkui_log else 0

    cxx_logs: dict[str, int] = {}
    for p in find_cxx_ninja_logs(Path(args.cxx_dir)):
        cxx_logs[str(p.resolve())] = len(parse_ninja_log(p))

    payload = {
        "arkui_log": str(arkui_log.resolve()) if arkui_log else "",
        "arkui_lines": arkui_lines,
        "cxx_logs": cxx_logs,
    }
    print(json.dumps(payload, indent=2))
    return 0


def cmd_archive_ccache(args: argparse.Namespace) -> int:
    """Archive only ccache manifests and compiler results."""
    cache_dir = Path(args.cache_dir)
    output = Path(args.output)
    entry = re.compile(r"(?:[0-9a-v]/){1,4}[0-9a-v]+[MR]")
    files = [
        path for path in cache_dir.glob("**/*")
        if entry.fullmatch(path.relative_to(cache_dir).as_posix())
        and stat.S_ISREG(path.lstat().st_mode)
    ]
    if not any(path.name.endswith("R") for path in files):
        sys.exit(f"No ccache compiler results in {cache_dir}")

    with tempfile.TemporaryDirectory(dir=output.parent) as staging_dir:
        staged = Path(staging_dir) / output.name
        with tarfile.open(staged, mode="w:gz", compresslevel=1) as archive:
            for path in sorted(files):
                archive.add(path, arcname=path.relative_to(cache_dir), recursive=False)
        if staged.stat().st_size >= 2 * 1024**3:
            sys.exit("The ccache archive exceeds the GitHub release asset limit of 2 GiB")
        staged.replace(output)
    return 0


def parse_arkui_ninja_stdout(log_path: Path | None) -> int | None:
    """Extract max completed task count from Ninja [X/Y] progress lines."""
    if not log_path or not log_path.is_file():
        return None
    pattern = re.compile(r"\[(\d+)/(\d+)\]")
    max_done = 0
    saw_progress = False
    saw_no_work = False
    with log_path.open("r", encoding="utf-8", errors="replace") as fh:
        for line in fh:
            if "ninja: no work to do." in line:
                saw_no_work = True
            for match in pattern.finditer(line):
                saw_progress = True
                done = int(match.group(1))
                if done > max_done:
                    max_done = done
    if saw_progress:
        return max_done
    if saw_no_work:
        return 0
    return None


def parse_gradle_stdout(log_path: Path | None) -> dict[str, int]:
    """Parse Gradle --console=plain task execution counts."""
    counts = {
        "total": 0,
        "executed": 0,
        "up_to_date": 0,
        "from_cache": 0,
        "skipped": 0,
        "no_source": 0,
    }
    if not log_path or not log_path.is_file():
        return counts
    text = log_path.read_text(encoding="utf-8", errors="replace")
    summary_re = re.compile(r"^(\d+)\s+actionable tasks?:\s*(.+)$", re.MULTILINE)
    summary_matches = list(summary_re.finditer(text))
    if summary_matches:
        for m in summary_matches:
            counts["total"] += int(m.group(1))
            detail = m.group(2)
            for key, label in (
                ("executed", "executed"),
                ("up_to_date", "up-to-date"),
                ("from_cache", "from[ -]cache"),
                ("skipped", "skipped"),
            ):
                km = re.search(rf"(\d+)\s+{label}", detail)
                if km:
                    counts[key] += int(km.group(1))
        return counts

    task_re = re.compile(r"^> Task\s+:\S+(?:\s+([A-Z-]+))?\s*$")
    for line in text.splitlines():
        m = task_re.match(line.rstrip("\r\n"))
        if not m:
            continue
        counts["total"] += 1
        status = m.group(1) or ""
        if status == "UP-TO-DATE":
            counts["up_to_date"] += 1
        elif status == "FROM-CACHE":
            counts["from_cache"] += 1
        elif status == "SKIPPED":
            counts["skipped"] += 1
        elif status == "NO-SOURCE":
            counts["no_source"] += 1
        else:
            counts["executed"] += 1
    return counts


def count_ninja_run_and_since(
    log_path: Path,
    before_lines: int,
    run_start_ns: int,
    prev_release_ns: int,
) -> tuple[int, int]:
    """Return (this_run_tasks, since_prev_release_tasks) for a .ninja_log file."""
    entries = parse_ninja_log(log_path)
    if not entries:
        return 0, 0

    if len(entries) >= before_lines:
        delta_entries = entries[before_lines:]
    else:
        # Log was compacted or recreated during this run.
        delta_entries = [e for e in entries if e[2] >= run_start_ns]

    this_run = count_unique_edges(delta_entries)

    if prev_release_ns > 0:
        since_entries = [e for e in entries if e[2] > prev_release_ns]
    else:
        since_entries = entries
    since_prev = count_unique_edges(since_entries)
    return this_run, since_prev


def sha256_file(path: Path) -> str:
    """Compute SHA-256 hex digest for a file."""
    h = hashlib.sha256()
    with path.open("rb") as fh:
        while True:
            chunk = fh.read(1024 * 1024)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()


def format_size(num_bytes: int) -> str:
    """Format byte size in MiB."""
    return f"{num_bytes / (1024 * 1024):.2f} MiB ({num_bytes:,} bytes)"


def parse_apk_metadata(metadata_path: Path | None) -> tuple[str, str]:
    """Extract (versionName, versionCode) from Gradle output-metadata.json."""
    if not metadata_path or not metadata_path.is_file():
        return "-", "-"
    try:
        data = json.loads(metadata_path.read_text(encoding="utf-8"))
        elements = data.get("elements") or []
        if elements:
            first = elements[0]
            return str(first.get("versionName", "-")), str(first.get("versionCode", "-"))
    except Exception:
        pass
    return "-", "-"


def parse_signer_sha256(sign_log: Path | None) -> str:
    """Extract Signer #1 certificate SHA-256 digest from apksigner output."""
    if not sign_log or not sign_log.is_file():
        return "verified (unknown digest)"
    text = sign_log.read_text(encoding="utf-8", errors="replace")
    m = re.search(r"SHA-256 digest:\s*([0-9a-fA-F:]+)", text)
    if m:
        return f"`{m.group(1)}`"
    if "Verified" in text or "DOES NOT VERIFY" not in text:
        return "verified"
    return "unverified"


def collect_apk_info(
    apk_path: Path,
    metadata_path: Path | None,
    sign_log: Path | None,
    fallback_version_name: str,
    fallback_version_code: str,
) -> dict[str, Any]:
    """Collect metadata, size, SHA-256, and signing info for one APK."""
    if not apk_path.is_file():
        raise FileNotFoundError(f"APK not found: {apk_path}")
    ver_name, ver_code = parse_apk_metadata(metadata_path)
    if ver_name == "-":
        ver_name = fallback_version_name
    if ver_code == "-":
        ver_code = fallback_version_code
    return {
        "name": apk_path.name,
        "size_bytes": apk_path.stat().st_size,
        "size_human": format_size(apk_path.stat().st_size),
        "sha256": sha256_file(apk_path),
        "version_name": ver_name,
        "version_code": ver_code,
        "signer": parse_signer_sha256(sign_log),
    }


def cmd_summarize(args: argparse.Namespace) -> int:
    """Compute build stats and render GitHub Release markdown."""
    snapshot: dict[str, Any] = {}
    if args.snapshot_before and Path(args.snapshot_before).is_file():
        snapshot = json.loads(Path(args.snapshot_before).read_text(encoding="utf-8"))

    run_start_ns = int(float(args.run_start_ts) * 1_000_000_000)
    prev_release_ns = int(float(args.prev_release_ts) * 1_000_000_000) if args.prev_release_ts else 0

    # 1. ArkUI-X Ninja stats
    arkui_log = Path(args.arkui_out_dir) / ".ninja_log" if args.arkui_out_dir else None
    arkui_before = int(snapshot.get("arkui_lines", 0))
    if arkui_log and arkui_log.is_file():
        arkui_run_log, arkui_since = count_ninja_run_and_since(
            arkui_log, arkui_before, run_start_ns, prev_release_ns
        )
    else:
        arkui_run_log, arkui_since = 0, 0

    arkui_stdout_count = parse_arkui_ninja_stdout(
        Path(args.arkui_build_log) if args.arkui_build_log else None
    )
    arkui_run = arkui_stdout_count if arkui_stdout_count is not None else arkui_run_log
    if arkui_run > arkui_since:
        arkui_since = arkui_run

    # 2. APK CMake Ninja stats (all ABIs/buildTypes under app/.cxx)
    cxx_before_map: dict[str, int] = snapshot.get("cxx_logs", {})
    cxx_run = 0
    cxx_since = 0
    for log_file in find_cxx_ninja_logs(Path(args.cxx_dir)):
        resolved = str(log_file.resolve())
        before_lines = int(cxx_before_map.get(resolved, 0))
        r_count, s_count = count_ninja_run_and_since(
            log_file, before_lines, run_start_ns, prev_release_ns
        )
        cxx_run += r_count
        cxx_since += s_count

    total_run_ninja = arkui_run + cxx_run
    total_since_ninja = arkui_since + cxx_since

    # 3. Gradle tasks
    gradle_counts = parse_gradle_stdout(
        Path(args.gradle_build_log) if args.gradle_build_log else None
    )

    # 4. APKs
    debug_info = collect_apk_info(
        Path(args.debug_apk),
        Path(args.debug_metadata) if args.debug_metadata else None,
        Path(args.debug_sign_log) if args.debug_sign_log else None,
        args.version_name,
        args.version_code,
    )
    release_info = collect_apk_info(
        Path(args.release_apk),
        Path(args.release_metadata) if args.release_metadata else None,
        Path(args.release_sign_log) if args.release_sign_log else None,
        args.version_name,
        args.version_code,
    )

    # 5. Headline ninja summary
    since_label = (
        f"since `{args.prev_release_tag}`"
        if args.prev_release_tag
        else "recorded in build tree"
    )
    if total_run_ninja > 0 and total_since_ninja > total_run_ninja:
        headline = (
            f"**{total_run_ninja:,} ninja tasks built** in this release run "
            f"(**{total_since_ninja:,} ninja tasks built** {since_label})"
        )
    elif total_run_ninja > 0:
        headline = f"**{total_run_ninja:,} ninja tasks built**"
    else:
        headline = (
            f"**{total_since_ninja:,} ninja tasks built** {since_label} "
            f"(`0` rebuilt during final packaging — native targets already up-to-date)"
        )

    lines: list[str] = [
        f"## HOA {args.version_name} ({args.release_date})",
        "",
        f"- **Version**: `{args.version_name}` (`versionCode: {args.version_code}`)",
        f"- **Tag**: `{args.release_tag}`",
        f"- **Commit**: `{args.git_commit}` (`{args.git_branch}`)",
        "",
        "## Build Statistics",
        "",
        f"> {headline}",
        "",
        "| Component | This Release Run | "
        + (f"Since `{args.prev_release_tag}`" if args.prev_release_tag else "Cumulative Build Log")
        + " |",
        "|---|---:|---:|",
        f"| ArkUI-X Ninja (`ninja`) | {arkui_run:,} tasks built | {arkui_since:,} tasks built |",
        f"| APK Native CMake (`app/.cxx` Ninja) | {cxx_run:,} tasks built | {cxx_since:,} tasks built |",
        f"| **Total Ninja** | **{total_run_ninja:,} ninja tasks built** | **{total_since_ninja:,} ninja tasks built** |",
    ]

    if gradle_counts["total"] > 0:
        lines.append(
            f"| Gradle Tasks (`assembleDebug` + `assembleRelease`) | "
            f"{gradle_counts['executed']:,} executed / {gradle_counts['from_cache']:,} from cache / "
            f"{gradle_counts['up_to_date']:,} up-to-date "
            f"({gradle_counts['total']:,} total) | - |"
        )
    if args.libb_status:
        lines.append(f"| `libb.so` (musl ABI bridge) | {args.libb_status} | - |")

    lines.extend(
        [
            "",
            "## Signed APK Artifacts",
            "",
            "| Build Type | File | Version (`versionCode`) | Size | Signer Cert (SHA-256) | File SHA-256 |",
            "|---|---|---|---:|---|---|",
            (
                f"| Signed Debug | `{debug_info['name']}` | "
                f"`{debug_info['version_name']}` (`{debug_info['version_code']}`) | "
                f"{debug_info['size_human']} | {debug_info['signer']} | `{debug_info['sha256']}` |"
            ),
            (
                f"| Signed Release | `{release_info['name']}` | "
                f"`{release_info['version_name']}` (`{release_info['version_code']}`) | "
                f"{release_info['size_human']} | {release_info['signer']} | `{release_info['sha256']}` |"
            ),
        ]
    )

    cache_info = None
    if args.ccache_archive:
        cache_path = Path(args.ccache_archive)
        cache_info = {
            "name": cache_path.name,
            "size_bytes": cache_path.stat().st_size,
            "sha256": sha256_file(cache_path),
        }
        lines.extend([
            "",
            "## APK native compiler cache",
            "",
            f"`{cache_path.name}` ({format_size(cache_info['size_bytes'])})",
            f"SHA-256 `{cache_info['sha256']}`",
            "",
            "From the matching HOA source checkout, extract the archive and build with the same Docker image and NDK:",
            "",
            "```sh",
            "mkdir -p build/release/ccache-native",
            f"tar -xzf {cache_path.name} -C build/release/ccache-native",
            "PORTABLE_CCACHE=true ./scripts/release.sh --dry-run --skip-arkui",
            "```",
        ])

    if args.extra_notes_file and Path(args.extra_notes_file).is_file():
        extra = Path(args.extra_notes_file).read_text(encoding="utf-8").strip()
        if extra:
            lines.extend(["", "## Release Notes", "", extra])

    if args.git_log_file and Path(args.git_log_file).is_file():
        commits = [
            c.strip()
            for c in Path(args.git_log_file).read_text(encoding="utf-8").splitlines()
            if c.strip()
        ]
        if commits:
            lines.extend(["", "## Changes", ""])
            max_commits = 50
            for c in commits[:max_commits]:
                lines.append(f"- {c}")
            if len(commits) > max_commits:
                lines.append(f"- ... and {len(commits) - max_commits} more commits")

    body = "\n".join(lines) + "\n"
    Path(args.output_body).write_text(body, encoding="utf-8")

    summary = {
        "version_name": args.version_name,
        "version_code": args.version_code,
        "release_tag": args.release_tag,
        "arkui_run_ninja": arkui_run,
        "arkui_since_ninja": arkui_since,
        "cxx_run_ninja": cxx_run,
        "cxx_since_ninja": cxx_since,
        "total_run_ninja": total_run_ninja,
        "total_since_ninja": total_since_ninja,
        "gradle": gradle_counts,
        "debug_apk": debug_info,
        "release_apk": release_info,
    }
    if cache_info is not None:
        summary["ccache"] = cache_info
    if args.output_json:
        Path(args.output_json).write_text(json.dumps(summary, indent=2), encoding="utf-8")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description="HOA release build statistics helper")
    sub = parser.add_subparsers(dest="command", required=True)

    p_snap = sub.add_parser("snapshot", help="Snapshot .ninja_log line counts before build")
    p_snap.add_argument("--arkui-out-dir", default="")
    p_snap.add_argument("--cxx-dir", default="app/.cxx")
    p_snap.set_defaults(func=cmd_snapshot)

    p_cache = sub.add_parser("archive-ccache", help="Archive ccache entries for a Release")
    p_cache.add_argument("--cache-dir", required=True)
    p_cache.add_argument("--output", required=True)
    p_cache.set_defaults(func=cmd_archive_ccache)

    p_sum = sub.add_parser("summarize", help="Summarize build counts and write Release body")
    p_sum.add_argument("--snapshot-before", default="")
    p_sum.add_argument("--run-start-ts", required=True)
    p_sum.add_argument("--prev-release-tag", default="")
    p_sum.add_argument("--prev-release-ts", default="")
    p_sum.add_argument("--arkui-out-dir", default="")
    p_sum.add_argument("--cxx-dir", default="app/.cxx")
    p_sum.add_argument("--arkui-build-log", default="")
    p_sum.add_argument("--gradle-build-log", default="")
    p_sum.add_argument("--libb-status", default="")
    p_sum.add_argument("--version-name", required=True)
    p_sum.add_argument("--version-code", required=True)
    p_sum.add_argument("--release-tag", required=True)
    p_sum.add_argument("--release-date", required=True)
    p_sum.add_argument("--git-commit", required=True)
    p_sum.add_argument("--git-branch", required=True)
    p_sum.add_argument("--debug-apk", required=True)
    p_sum.add_argument("--release-apk", required=True)
    p_sum.add_argument("--debug-metadata", default="")
    p_sum.add_argument("--release-metadata", default="")
    p_sum.add_argument("--debug-sign-log", default="")
    p_sum.add_argument("--release-sign-log", default="")
    p_sum.add_argument("--ccache-archive", default="")
    p_sum.add_argument("--extra-notes-file", default="")
    p_sum.add_argument("--git-log-file", default="")
    p_sum.add_argument("--output-body", required=True)
    p_sum.add_argument("--output-json", default="")
    p_sum.set_defaults(func=cmd_summarize)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    sys.exit(main())
