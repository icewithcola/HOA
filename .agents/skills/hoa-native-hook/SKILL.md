---
name: hoa-native-hook
description: >-
  Installs and inspects runtime inline hooks on native .so functions inside a
  running OpenHarmony HAP process on HOA (`hoa_hook.c`, control file
  `files/hoa_hooks.txt`, logcat tag `HOA-HOOK`).  Use this skill whenever an AI
  agent needs to observe the real AArch64 arguments (x0-x7 / s0-s3) of a
  Kotlin/Native `kfun:*` function in a HAP's .so without rebuilding or
  modifying the HAP, when a HAP native crash or bad-value bug (e.g. a negative
  Dp passed into a Kuikly composable) has to be traced to the exact call site,
  or when working with `.agents/skills/hoa-native-hook/scripts/hook_ctl.py`.
---

# HOA Native Inline Hook

HOA can patch a HAP `.so` **in memory** right after it is `dlopen()`ed.  The
engine ([`hoa_hook.c`](../../../app/src/main/cpp/hoa_hook.c)) runs from
`libb.so` inside the HAP process and is invoked from the existing `patchGot`
JNI hook ([`elf_patch_jni.c`](../../../app/src/main/cpp/elf_patch_jni.c) calls
`hoa_hook_apply_for(basename)` for each loaded HAP `.so`, and also attempts
`hoa_hook_apply_for("libarkui_android.so")` once per process so exported NAPI
entry points like `napi_throw_error` can be hooked too).

What it does per hooked function:

1. Copies the first 4 A64 instructions (16 bytes) of the target into a
   per-hook **relocated prologue**.
2. Overwrites the function entry with `b <trampoline>`.
3. The **trampoline** saves `x0-x7`, `q0-q7` (`s0-s3` + rest), `x29/x30`,
   calls the logger, restores everything, then branches into the relocated
   prologue which replays the stolen instructions and jumps to `target + 16`.

So the hook is transparent to the callee (registers and return value unchanged)
and only *observes* the argument registers on entry.

`libb.so` only re-reads the hook list when a HAP process starts and loads the
`.so`; changing the hook list therefore needs a **HAP restart, not an APK
reinstall**.

## 1. Control File & Format

The hook list is a text file read on every install pass:

- `HOA_HOOK_FILE` environment variable if set, else
- `/data/user/0/app.hackeris.hoa/files/hoa_hooks.txt` (on device:
  `files/hoa_hooks.txt`).

One hook per line — `<so_basename> <symbol_name>`, `#` starts a comment:

```text
# hook a Kuikly composable default function in libexample.so
libexample.so kfun:com.example.app.compose.home.view#homeChannelBarIndicator$default(com.tencent.kuikly.compose.foundation.pager.PagerState;kotlin.Function1<...>){}...
```

Notes:

- `<so_basename>` is the bare file name (`libexample.so`), matched against the
  basename of the loaded `.so` (`dl_iterate_phdr`).
- `<symbol_name>` must be the **full mangled symbol** including the entire Kotlin
  parameter signature (`kfun:...#foo(...){}...`).  There is no substring or
  wildcard support; get the exact name with `llvm-nm` (see section 5).
- Lines longer than 1023 bytes are truncated by `fgets`, so keep the symbol on
  one line and do not prepend spaces beyond the `so sym` split (`sscanf
  "%63s %511s"`).

Write it on device directly (if the adb build supports stdin redirection; when
in doubt use the CLI in section 2, which always works):

```bash
adb shell run-as app.hackeris.hoa sh -c 'cat > files/hoa_hooks.txt' < hoa_hooks.txt
```

The CLI (`$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set ...`) is the reliable path: it pushes a
host temp file to `/data/local/tmp/hoa_hooks.txt` and copies it into place with
`run-as cp`, because piping content through
`adb shell run-as app.hackeris.hoa sh -c 'cat > files/hoa_hooks.txt'` may be
truncated to 0 bytes on newer adb releases.

## 2. CLI: `.agents/skills/hoa-native-hook/scripts/hook_ctl.py`

Pure-stdlib helper driving `adb` (no other repo modules).  It needs **Python
>= 3.10** (the repo scripts use PEP 604 `X | None` annotations); 3.12 is
recommended.

macOS's built-in `/usr/bin/python3` is **3.9** (shipped with the Xcode command
line tools) and dies at import time with
`TypeError: unsupported operand type(s) for |` on
`.agents/skills/hoa-hap-control/scripts/hap_ctl.py`,
`.agents/skills/hoa-deviceinfo-control/scripts/deviceinfo_ctl.py` and
`.agents/skills/hoa-native-hook/scripts/hook_ctl.py`.  Do **not** hardcode an
absolute interpreter path — discover one at runtime instead:

```bash
# Pick the first Python >= 3.10 on PATH (3.12+ recommended)
PY=$(for c in python3.13 python3.12 python3.11 python3.10 python3; do
       command -v "$c" >/dev/null 2>&1 || continue
       "$c" -c 'import sys; sys.exit(0 if sys.version_info >= (3,10) else 1)' >/dev/null 2>&1 || continue
       command -v "$c"; break
     done)
$PY -V   # must print 3.10 or newer; empty $PY means: install a newer Python
```

If that loop prints nothing, install a modern interpreter once — e.g.
`uv python install 3.12` (puts a `python3.12` shim on PATH) or
`brew install python@3.12` — then re-run the loop.

```bash
# Show the current hooks file
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py get

# Replace it with one hook (or several lines as separate args)
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set "libexample.so kfun:com.example.app.compose.home.view#homeChannelBarIndicator\$default(...){}..."

# Replace it from a local file / heredoc via stdin
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set - < hoa_hooks.txt
cat hoa_hooks.txt | $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set -

# Empty the list
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py clear

# Dump HOA-HOOK lines from logcat (optionally since a timestamp)
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py logs
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py logs --since "12-17 16:16:00.000"

# Pull the installed HAP's .so to a temp file and grep kfun: symbols with llvm-nm
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py resolve libexample.so 'homeChannelBarIndicator$default'
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py resolve libexample.so --bundle com.example.app --module entry --pattern homeChannelBar
```

- `set` accepts arguments, `-`, or piped stdin; blank lines and `#` comments are
  dropped before writing.  The file is written via `adb push` +
  `run-as cp` because piping into `adb shell run-as ... sh -c 'cat > ...'` can
  truncate on newer adb builds.
- `resolve` expects the installed module at
  `files/hap/<bundle>.<module>/libs/arm64-v8a/<so>`; `--bundle` defaults to
  `com.example.app` and `--module` to `entry`, so the default path is
  `files/hap/com.example.app.entry/libs/arm64-v8a/<so>`.  It reads the
  **device** copy (the one that actually runs) into a temp file,
  runs `llvm-nm -n` and prints matching lines (`--keep` retains the `.so`).

## 3. Instrumenting & Iterating

### 3.1 Prerequisites

```bash
# Bring HOA to the foreground first — avoids Android BAL blocking activity launches
adb shell am start -n app.hackeris.hoa/.MainActivity

# Start shared HOA control (8711) if not already running, and forward the port
adb shell am start-foreground-service \
  -n app.hackeris.hoa/.control.HoaControlService --ei port 8711
adb forward tcp:8711 tcp:8711

$PY .agents/skills/hoa-hap-control/scripts/hap_ctl.py slots          # see running HAP slots (see section 2 for $PY)
```

Always use the discovered `$PY` (>= 3.10) from section 2 instead of letting a
bare `python3` resolve to macOS's system 3.9.

### 3.2 Hook loop

1. **Find the symbol** in the device `.so` (section 5) and write it to the hooks
   file: `$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py set "<so> <symbol>"`.
2. **Restart the HAP** so the `.so` is loaded again (the hook is installed during
   `patchGot` at dlopen time):
   ```bash
   $PY .agents/skills/hoa-hap-control/scripts/hap_ctl.py launch <bundleName> --restart
   # or with the console: .agents/skills/hoa-hap-control/SKILL.md
   ```
3. **Drive the page** so the target function runs (tap, scroll, open the screen).
4. **Read results**:
   ```bash
   adb logcat -d -v threadtime > /tmp/x.log
   rg "HOA-HOOK" /tmp/x.log
   # or
   $PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py logs --since "12-17 16:16:00.000"
   ```
5. **Change the hook list**, restart the HAP again — no reinstall, no rebuild.

If you changed `libb.so` itself (e.g. a new `hoa_hook.c` feature), fast-validate
with `scripts/quick_libb.sh` (swaps a locally built `libb.so`, plus
`libohos_compat.so` / `libnative_drawing.so` / `libnative_window.so` /
`libnative_media_codecbase.so` / `libohaudio.so` / `libavplayer.so` when
present in CMake output, into the installed APK, re-signs and reinstalls)
instead of a full Gradle build.

### 3.3 Log output

Logcat tag is `HOA-HOOK`.  On successful installation:

```text
HOA-HOOK: HOOK installed: <so> <sym> @ <addr> (tramp=<addr>)
```

On a matched call:

```text
HOA-HOOK: HOOK <so> <sym> x0=0x... x1=0x... ... x7=0x...
          | s0=24.0000(0x41c00000) s1=0.0000(0x00000000)
            s2=0.0000(0x00000000) s3=0.0000(0x00000000)
HOA-HOOK:   x0 obj=0x...: ... | ...
HOA-HOOK:   x0 str(len=...)=...          # when x0/x1/x2 points to a Kotlin String
HOA-HOOK:   fp=0x... lr=0x... sp=0x...
```

`x0-x7` are the AArch64 argument registers on entry, `s0-s3` the first four
floating-point/vector registers decoded as `float` plus raw hex bits.  For
Kotlin/Native `kfun:*` functions, `x0` is usually the receiver / first
parameter (`PagerState`, `Function1`, …) and the rest follow in order, so match
the values against the Kotlin signature to identify which argument is wrong
(e.g. an `Int` argument passed as `x2=0xffffffff00000000` is a Kotlin `Int`
boxed into the low 32 bits with a garbage high word, and `s0=24.0000(0x41c00000)`
decodes a `Float` `Dp` value of 24.0).  Check the argument order against the
signature rather than assuming the first register always maps to the first
source-level parameter.

When a hook cannot be installed, `hoa_hook.c` logs one of:

- `hook <so> <sym>: symbol not found` — the symbol string does not match
  exactly (wrong signature / wrong `.so` / not in `.symtab`).
- `hook <so> <sym>: first 16 bytes contain PC-relative insn #<n> (0x...);
  refusing` — see section 4.
- `hook <so> <sym>: unaligned target <addr>` / `entry patch failed` /
  `no executable memory` — rare structural failures.

## 4. Limitations & Caveats

1. **Prologue must be PC-relative-free (first 16 bytes).**  The first 4
   instructions are copied verbatim into the relocated prologue, so none of
   them may be `adrp`/`adr`/`ldr literal`/`b`/`bl`/`b.cond`/`cbz`/`cbnz`/
   `tbz`/`tbnz`; if one is, `hoa_hook_install` logs `refusing` and skips the
   hook.  Typical composable entry prologues (`sub sp`, `stp`, `mov`) are fine.
   Inspect before hooking:
   ```bash
   NDK=~/Library/Android/sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/darwin-x86_64/bin
   $NDK/llvm-objdump -d --start-address=0x<addr> --stop-address=0x<addr+16> /tmp/dev.so
   ```

2. **`kfun:*` symbols are local (`.symtab` LOCAL), not in `.dynsym`.**  `dlsym`
   cannot see them; `hoa_hook.c` parses the on-disk ELF's `.symtab` itself.  So
   the symbol must exist in the `.symtab` of the **installed device** `.so`.

3. **The device `.so` differs from the HAP's original file.**  HOA's ELF patch
   rewrites `.dynstr` (`libc.so`→`libb.so`, `libc++_shared.so`→`libcpp_n1_oh.so`)
   and the installed copy has different load addresses.  Always pull the file
   that the device actually runs for disassembly/symbol lookup:
   ```bash
   # requires root or use the run-as variant below for app-private files
   adb shell su -c 'cat /data/user/0/app.hackeris.hoa/files/hap/<bundle>.<module>/libs/arm64-v8a/<lib>.so' > /tmp/dev.so
   # non-root fallback (used by `hook_ctl.py resolve`):
   adb shell run-as app.hackeris.hoa cat files/hap/<bundle>.<module>/libs/arm64-v8a/<lib>.so > /tmp/dev.so
   ```
   Then analyze with the NDK tools:
   ```bash
   $NDK/llvm-nm -n /tmp/dev.so | grep 'kfun:...'
   $NDK/llvm-nm -n -S -C /tmp/dev.so | grep <pattern>   # sizes + demangle
   $NDK/llvm-addr2line -e /tmp/dev.so -f -C 0x<rel>     # decode a relative offset
   ```

4. **Load base for absolute↔relative address conversion.**  Kernel logs print
   the load base of each `.so` under tag `HOA-CXA`:
   ```text
   HOA-CXA: cxx-abi <so>: rebound=N already-ok=M base=0x...
   ```
   Use `relative = absolute - base` to map a runtime address from a `HOA-HOOK`
   line or crash backtrace onto an `llvm-nm`/`llvm-objdump` address.

5. **Kotlin/Native exception stacks can be distorted after a hook.**  Konan's
   unwinder may mis-print frames whose entry is `b trampoline`; do not trust the
   stack to find the throw site.  Use the hooked `x0-x7`/`s0-s3` values as the
   source of truth for which call and which argument is bad.

6. **One hook per (so, symbol); installed once.**  Re-listing the same pair is
   idempotent.  A failed install is not cached, so it retries on the next
   matching `patchGot` (i.e. next `.so` load / HAP restart).

## 5. Getting the Exact `kfun:` Symbol

On the device `.so`:

```bash
NDK=~/Library/Android/sdk/ndk/30.0.15729638/toolchains/llvm/prebuilt/darwin-x86_64/bin

# list all Kotlin-native function symbols in address order
$NDK/llvm-nm -n /tmp/dev.so | grep ' t kfun:' | head

# narrow to the function of interest (name part before "(")
$NDK/llvm-nm -n /tmp/dev.so | grep 'kfun:com.example.app.compose.home.view#homeChannelBarIndicator'

# or let the CLI do the pull + search
$PY .agents/skills/hoa-native-hook/scripts/hook_ctl.py resolve libexample.so 'homeChannelBarIndicator$default' --limit 5   # $PY: see section 2
```

Copy the **whole** symbol name (`kfun:...#name(<full params>){}<full return>`)
into the hooks file.  `llvm-nm` prefixes the address (`0000000006333740 t ...`);
only the text from `kfun:` onward is the symbol.

## 6. Verification & Troubleshooting

1. After restarting the HAP, `hook_ctl.py logs` (or
   `adb logcat -d -v threadtime | rg HOA-HOOK`) must show
   `HOOK installed: <so> <sym> @ ...`.  If it shows `refusing`, the prologue has
   a PC-relative instruction — pick a different function or an inner helper.
2. During interaction, `HOOK <so> <sym> x0=...` lines confirm the function is
   reached; if none appear, the function was not called (wrong function,
   different path, or composable skipped).
3. `symbol not found` → the symbol string differs (missing full parameter
   signature, trailing newline, or the `.so` is not the device copy).
4. **Do not hook paths already known to be hot / asynchronous** without care:
   the logger runs on the hooked thread with a single `__android_log_print`;
   high-frequency hooks flood logcat and slow the app.
5. To stop observing, `hook_ctl.py clear` (or remove the line) and restart the
   HAP.  Hooks do not persist across process starts by themselves.

## Further Reference

- Engine source: [`app/src/main/cpp/hoa_hook.c`](../../../app/src/main/cpp/hoa_hook.c)
- Call site: [`app/src/main/cpp/elf_patch_jni.c`](../../../app/src/main/cpp/elf_patch_jni.c)
  (`Java_app_hackeris_hoa_hap_ElfPatcher_patchGot` → `hoa_hook_apply_for`)
- Control-file writer / loader: `hoa_hook_apply_for`, `hook_file_path` in
  `hoa_hook.c`
- CLI tool source: [`hook_ctl.py`](./scripts/hook_ctl.py)
- HAP launch/slot control: [`.agents/skills/hoa-hap-control/SKILL.md`](../hoa-hap-control/SKILL.md)
- ArkUI tree + screenshots: [`.agents/skills/hoa-debug-control/SKILL.md`](../hoa-debug-control/SKILL.md)
