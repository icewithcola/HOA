#!/usr/bin/env bash
# release.sh — 构建并发布 HOA Signed Debug + Release APK 到 GitHub Releases
#
# 用法:
#   ./scripts/release.sh [选项]
#
# 选项:
#   --dry-run             构建并生成 Release 统计与说明，但不创建/推送 GitHub Release
#   --skip-build          跳过编译，直接使用现有产物打包并发布
#   --skip-arkui          跳过 ArkUI-X ninja 编译与同步
#   --skip-libb           跳过 libb.so 编译
#   --with-ccache         附带可跨目录复用的 APK 原生编译缓存
#   --clean-apk           构建前执行 ./gradlew clean（保留编译缓存）
#   --date YYYY-MM-DD     指定发布日期（默认: 北京时间当天）
#   --build-num N         指定北京时间当日秒数 S（0..86399，默认: 当前秒数）
#   --tag TAG             覆盖 GitHub Release Tag（默认: ${RELEASE_TAG_PREFIX}${VERSION_NAME}）
#   --draft               将 GitHub Release 标记为 Draft
#   --prerelease          将 GitHub Release 标记为 Pre-release
#   --notes-file FILE     附加自定义发布说明文件
#   --push                若当前 HEAD 未推送到远端，先自动执行 git push
#   --env FILE            指定 .env 文件路径（默认: <repo>/.env）
#   -h, --help            显示帮助信息
#
# 版本号规则 (与 app/build.gradle.kts 一致):
#   versionName = YY.M.D.SSSSS  (SSSSS 为北京时间当日秒数)
#   versionCode = 1000000000 + 自 2020-01-01 UTC 起的秒数
#   Release Tag = vYY.M.D.SSSSS

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
STATS_PY="$SCRIPT_DIR/release_stats.py"

# ── 颜色与日志 ──────────────────────────────────────────────────
log()  { echo "[$(date +%H:%M:%S)] $*"; }
warn() { echo "[$(date +%H:%M:%S)] WARN: $*" >&2; }
die()  { echo "[$(date +%H:%M:%S)] ERROR: $*" >&2; exit 1; }

# ── 预解析 --env 与 --help ──────────────────────────────────────
ENV_FILE="${ENV_FILE:-$PROJECT_ROOT/.env}"
ARGS=("$@")
i=0
while [ $i -lt ${#ARGS[@]} ]; do
    case "${ARGS[$i]}" in
        --env)
            i=$((i + 1))
            [ $i -lt ${#ARGS[@]} ] || die "--env 需要参数"
            ENV_FILE="${ARGS[$i]}"
            ;;
        --env=*)
            ENV_FILE="${ARGS[$i]#*=}"
            ;;
        -h|--help)
            sed -n '2,28p' "$0"
            exit 0
            ;;
    esac
    i=$((i + 1))
done

# ── 加载 .env (不覆盖外部已导出的环境变量) ─────────────────────
load_env_file() {
    local file="$1"
    [ -f "$file" ] || return 0
    log "加载环境变量文件: $file"
    while IFS= read -r raw_line || [ -n "$raw_line" ]; do
        local line="${raw_line%$'\r'}"
        # 去除前导空白
        line="${line#"${line%%[![:space:]]*}"}"
        # 跳过空行与注释
        [ -z "$line" ] && continue
        [[ "$line" == \#* ]] && continue
        # 支持 export KEY=VAL
        if [[ "$line" == export\ * ]]; then
            line="${line#export }"
            line="${line#"${line%%[![:space:]]*}"}"
        fi
        [[ "$line" == *=* ]] || continue
        local key="${line%%=*}"
        local val="${line#*=}"
        # 去除 key 尾部空白与 val 首尾空白
        key="${key%"${key##*[![:space:]]}"}"
        val="${val#"${val%%[![:space:]]*}"}"
        val="${val%"${val##*[![:space:]]}"}"
        # 去除成对单引号或双引号
        if [[ "$val" =~ ^\"(.*)\"$ ]]; then
            val="${BASH_REMATCH[1]}"
        elif [[ "$val" =~ ^\'(.*)\'$ ]]; then
            val="${BASH_REMATCH[1]}"
        fi
        # 仅当环境变量尚未设置时生效
        if [ -z "${!key+x}" ]; then
            export "$key=$val"
        fi
    done < "$file"
}

load_env_file "$ENV_FILE"

# ── 默认配置 ────────────────────────────────────────────────────
DRY_RUN="${DRY_RUN:-false}"
SKIP_BUILD="${SKIP_BUILD:-false}"
SKIP_ARKUI_BUILD="${SKIP_ARKUI_BUILD:-false}"
SKIP_LIBB_BUILD="${SKIP_LIBB_BUILD:-false}"
CLEAN_APK_BUILD="${CLEAN_APK_BUILD:-false}"
PUBLISH_CCACHE="${PUBLISH_CCACHE:-false}"
PORTABLE_CCACHE="${PORTABLE_CCACHE:-false}"
RELEASE_DRAFT="${RELEASE_DRAFT:-false}"
RELEASE_PRERELEASE="${RELEASE_PRERELEASE:-false}"
AUTO_PUSH="${AUTO_PUSH:-false}"
SKIP_GIT_CHECK="${SKIP_GIT_CHECK:-false}"

VERSION_DATE="${VERSION_DATE:-}"
BUILD_NUMBER="${BUILD_NUMBER:-}"
RELEASE_TAG_PREFIX="${RELEASE_TAG_PREFIX-v}"
RELEASE_TAG_OVERRIDE="${RELEASE_TAG_OVERRIDE:-}"
EXTRA_NOTES_FILE="${EXTRA_NOTES_FILE:-}"

GITHUB_API_URL="${GITHUB_API_URL:-https://api.github.com}"
GITHUB_TOKEN="${GITHUB_TOKEN:-}"
GITHUB_REPO="${GITHUB_REPO:-}"
RELEASE_BRANCH="${RELEASE_BRANCH:-}"

BUILD_MODE="${BUILD_MODE:-docker}"
DOCKER_IMAGE="${DOCKER_IMAGE:-hoa-builder:ubuntu22}"

# ── CLI 参数覆盖 ────────────────────────────────────────────────
while [ $# -gt 0 ]; do
    case "$1" in
        --dry-run)     DRY_RUN=true; shift ;;
        --skip-build)  SKIP_BUILD=true; shift ;;
        --skip-arkui)  SKIP_ARKUI_BUILD=true; shift ;;
        --skip-libb)   SKIP_LIBB_BUILD=true; shift ;;
        --with-ccache) PUBLISH_CCACHE=true; shift ;;
        --clean-apk)   CLEAN_APK_BUILD=true; shift ;;
        --draft)       RELEASE_DRAFT=true; shift ;;
        --prerelease)  RELEASE_PRERELEASE=true; shift ;;
        --push)        AUTO_PUSH=true; shift ;;
        --date)        VERSION_DATE="$2"; shift 2 ;;
        --date=*)      VERSION_DATE="${1#*=}"; shift ;;
        --build-num)   BUILD_NUMBER="$2"; shift 2 ;;
        --build-num=*) BUILD_NUMBER="${1#*=}"; shift ;;
        --tag)         RELEASE_TAG_OVERRIDE="$2"; shift 2 ;;
        --tag=*)       RELEASE_TAG_OVERRIDE="${1#*=}"; shift ;;
        --notes-file)  EXTRA_NOTES_FILE="$2"; shift 2 ;;
        --notes-file=*) EXTRA_NOTES_FILE="${1#*=}"; shift ;;
        --env)         shift 2 ;;
        --env=*)       shift ;;
        -h|--help)     exit 0 ;;
        *)             die "未知参数: $1 (使用 --help 查看用法)" ;;
    esac
done

# ── 依赖检查 ────────────────────────────────────────────────────
for cmd in git curl jq python3; do
    command -v "$cmd" >/dev/null 2>&1 || die "缺少依赖命令: $cmd"
done

# ── 自动探测 ArkUI-X / MUSL 路径 ───────────────────────────────
if [ -z "${ARKUI_OUT_DIR:-}" ]; then
    if [ -f "$PROJECT_ROOT/hoa-build/arkui-x-hoa/out/arkui-x/build.ninja" ] || [ -f "$PROJECT_ROOT/hoa-build/arkui-x-hoa/out/arkui-x/.ninja_log" ]; then
        ARKUI_OUT_DIR="$PROJECT_ROOT/hoa-build/arkui-x-hoa/out/arkui-x"
    elif [ -f "$PROJECT_ROOT/arkui-x/out/arkui-x/build.ninja" ] || [ -f "$PROJECT_ROOT/arkui-x/out/arkui-x/.ninja_log" ]; then
        ARKUI_OUT_DIR="$PROJECT_ROOT/arkui-x/out/arkui-x"
    else
        ARKUI_OUT_DIR=""
    fi
fi

if [ -z "${ARKUI_BUILD_DIR:-}" ] && [ -n "$ARKUI_OUT_DIR" ]; then
    ARKUI_BUILD_DIR="$ARKUI_OUT_DIR/aosp_clang_arm64_release"
fi

if [ -z "${MUSL_DIR:-}" ]; then
    if [ -d "$PROJECT_ROOT/hoa-build/arkui-x-hoa/third_party/musl" ]; then
        MUSL_DIR="$PROJECT_ROOT/hoa-build/arkui-x-hoa/third_party/musl"
    elif [ -d "$PROJECT_ROOT/arkui-x/third_party/musl" ]; then
        MUSL_DIR="$PROJECT_ROOT/arkui-x/third_party/musl"
    else
        MUSL_DIR=""
    fi
fi

# ── 解析 GitHub 仓库与 Git 状态 ─────────────────────────────────
detect_github_repo() {
    local remote_url
    remote_url="$(git -C "$PROJECT_ROOT" remote get-url origin 2>/dev/null || true)"
    [ -n "$remote_url" ] || return 1
    python3 - "$remote_url" <<'PY'
import re, sys
url = sys.argv[1].strip()
m = re.search(r"[:/]([^/:]+/[^/]+?)(?:\.git)?$", url)
if m:
    print(m.group(1))
PY
}

if [ -z "$GITHUB_REPO" ]; then
    GITHUB_REPO="$(detect_github_repo || true)"
fi
[ -n "$GITHUB_REPO" ] || die "无法确定 GITHUB_REPO，请在 .env 中设置 (例如 owner/repo)"

if [ "$DRY_RUN" != "true" ] && [ -z "$GITHUB_TOKEN" ]; then
    die "环境变量 GITHUB_TOKEN 未设置，请在 $ENV_FILE 中配置 GitHub Personal Access Token"
fi

GIT_COMMIT="$(git -C "$PROJECT_ROOT" rev-parse HEAD)"
GIT_SHORT_COMMIT="$(git -C "$PROJECT_ROOT" rev-parse --short HEAD)"
GIT_BRANCH="${RELEASE_BRANCH:-$(git -C "$PROJECT_ROOT" rev-parse --abbrev-ref HEAD)}"
TARGET_COMMITISH="${RELEASE_BRANCH:-$GIT_COMMIT}"

if [ "$DRY_RUN" != "true" ] && [ "$SKIP_GIT_CHECK" != "true" ]; then
    if [ -z "$(git -C "$PROJECT_ROOT" branch -r --contains "$GIT_COMMIT" 2>/dev/null)" ]; then
        if [ "$AUTO_PUSH" = "true" ]; then
            log "当前 HEAD ($GIT_SHORT_COMMIT) 尚未推送到远端，执行 git push..."
            git -C "$PROJECT_ROOT" push origin "$GIT_BRANCH"
        else
            die "当前提交 $GIT_SHORT_COMMIT 尚未推送到 origin。请先 git push，或使用 --push / AUTO_PUSH=true"
        fi
    fi
fi

# ── 查询 GitHub Releases / 本地 Tags 确定版本号与上次发布 ───────
RELEASE_WORK_DIR="$PROJECT_ROOT/build/release"
mkdir -p "$RELEASE_WORK_DIR"
if [ "$PUBLISH_CCACHE" = "true" ]; then
    PORTABLE_CCACHE=true
fi
# Keep release attachments isolated from the user's general-purpose cache.
NATIVE_CACHE_DIR="$RELEASE_WORK_DIR/ccache-native"
NATIVE_CACHE_ENV=""
if [ "$PORTABLE_CCACHE" = "true" ]; then
    NATIVE_CACHE_ENV="export CCACHE_DIR=$(printf '%q' "$NATIVE_CACHE_DIR") CCACHE_BASEDIR=$(printf '%q' "$PROJECT_ROOT") CCACHE_COMPILERCHECK=content HOA_PORTABLE_CCACHE=true"
fi

RELEASES_JSON="$RELEASE_WORK_DIR/github_releases.json"
echo "[]" > "$RELEASES_JSON"

if [ -n "$GITHUB_TOKEN" ]; then
    log "查询 GitHub Releases ($GITHUB_REPO)..."
    http_code="$(curl -sS -o "$RELEASES_JSON" -w "%{http_code}" \
        -H "Accept: application/vnd.github+json" \
        -H "Authorization: Bearer $GITHUB_TOKEN" \
        "$GITHUB_API_URL/repos/$GITHUB_REPO/releases?per_page=100" || echo "000")"
    if [ "$http_code" != "200" ]; then
        if [ "$DRY_RUN" = "true" ]; then
            warn "查询 GitHub Releases 返回 HTTP $http_code（dry-run 将回退使用本地 git tags）"
            echo "[]" > "$RELEASES_JSON"
        else
            cat "$RELEASES_JSON" >&2 || true
            die "查询 GitHub Releases 失败 (HTTP $http_code)"
        fi
    fi
fi

# ── 解析日期并计算 versionName / versionCode ───────────────────
read -r VERSION_DATE VERSION_NAME VERSION_CODE <<< "$(python3 - "$VERSION_DATE" "$BUILD_NUMBER" "$SKIP_BUILD" "$PROJECT_ROOT" <<'PYVERSION'
import datetime as dt
import json
import re
import sys
from pathlib import Path

zone = dt.timezone(dt.timedelta(hours=8))
now = dt.datetime.now(zone)
date_override, seconds_override, skip_build, root = sys.argv[1:]
date = dt.date.fromisoformat(date_override) if date_override else now.date()
seconds = int(seconds_override) if seconds_override else now.hour * 3600 + now.minute * 60 + now.second
if skip_build == "true":
    metadata = Path(root) / "app/build/outputs/apk"
    debug, release = [
        json.loads((metadata / variant / "output-metadata.json").read_text())["elements"][0]
        for variant in ("debug", "release")
    ]
    for field in ("versionName", "versionCode"):
        if debug[field] != release[field]:
            sys.exit(f"Debug/Release 的 {field} 不一致")
    match = re.fullmatch(r"(\d{2})\.(\d{1,2})\.(\d{1,2})\.(\d{5})", debug["versionName"])
    if not match:
        sys.exit("--skip-build 需要使用新版本号规则生成的 APK")
    year, month, day, build = map(int, match.groups())
    apk_date = dt.date(2000 + year, month, day)
    if (date_override and date != apk_date) or (seconds_override and seconds != build):
        sys.exit("指定版本与现有 APK 版本不一致")
    date, seconds = apk_date, build
if not 0 <= seconds < 86400:
    sys.exit("BUILD_NUMBER 必须是 0..86399 的整数")

build_time = dt.datetime.combine(date, dt.time(), zone) + dt.timedelta(seconds=seconds)
epoch = dt.datetime(2020, 1, 1, tzinfo=dt.timezone.utc)
code = 1_000_000_000 + int((build_time - epoch).total_seconds())
if not 1_000_000_000 <= code <= 2_100_000_000:
    sys.exit("构建日期超出 versionCode 支持范围")
if skip_build == "true" and code != debug["versionCode"]:
    sys.exit("现有 APK 的 versionCode 与 versionName 不一致")
print(date.isoformat(), f"{date:%y}.{date.month}.{date.day}.{seconds:05d}", code)
PYVERSION
)" || die "无法计算版本号"
[ -n "$VERSION_CODE" ] || die "无法计算版本号"
RELEASE_TAG="${RELEASE_TAG_OVERRIDE:-${RELEASE_TAG_PREFIX}${VERSION_NAME}}"
RELEASE_TITLE="HOA ${VERSION_NAME} (${VERSION_DATE})"

log "本次发布信息:"
log "  Repository  = $GITHUB_REPO"
log "  Version     = $VERSION_NAME (versionCode=$VERSION_CODE)"
log "  Tag / Title = $RELEASE_TAG / $RELEASE_TITLE"
log "  Commit      = $GIT_SHORT_COMMIT ($GIT_BRANCH)"

# ── 获取上次发布信息（用于统计两次发布间的 Ninja Tasks）────────
PREV_INFO_FILE="$RELEASE_WORK_DIR/prev_release.json"
python3 - "$PROJECT_ROOT" "$RELEASES_JSON" "$RELEASE_TAG" "$PREV_INFO_FILE" <<'PY'
import datetime, json, subprocess, sys
from pathlib import Path

repo_root, releases_file, current_tag, out_file = sys.argv[1:5]
prev_tag = ""
prev_ts = 0

try:
    releases = json.loads(Path(releases_file).read_text(encoding="utf-8"))
    for rel in releases:
        if rel.get("draft"):
            continue
        tag = rel.get("tag_name") or ""
        if not tag or tag == current_tag:
            continue
        ts_str = rel.get("published_at") or rel.get("created_at") or ""
        if ts_str:
            dt = datetime.datetime.fromisoformat(ts_str.replace("Z", "+00:00"))
            prev_tag = tag
            prev_ts = int(dt.timestamp())
            break
except Exception:
    pass

if not prev_tag:
    try:
        out = subprocess.check_output(
            ["git", "-C", repo_root, "for-each-ref", "--sort=-creatordate", "--format=%(refname:short)\t%(creatordate:unix)", "refs/tags"],
            text=True,
        )
        for line in out.splitlines():
            parts = line.split("\t")
            if len(parts) == 2 and parts[0] and parts[0] != current_tag:
                prev_tag = parts[0]
                prev_ts = int(parts[1])
                break
    except Exception:
        pass

Path(out_file).write_text(json.dumps({"tag": prev_tag, "ts": prev_ts}), encoding="utf-8")
PY
PREV_TAG="$(jq -r '.tag' "$PREV_INFO_FILE")"
PREV_TS="$(jq -r '.ts' "$PREV_INFO_FILE")"

if [ -n "$PREV_TAG" ]; then
    log "  Prev Release= $PREV_TAG (ts=$PREV_TS)"
else
    log "  Prev Release= <无（首次发布，将统计当前构建树全部记录）>"
fi

# ── 检查是否存在同 Tag 发布 ─────────────────────────────────────
if [ "$DRY_RUN" != "true" ] && [ -n "$GITHUB_TOKEN" ]; then
    existing_id="$(jq -r --arg tag "$RELEASE_TAG" '.[] | select(.tag_name == $tag) | .id' "$RELEASES_JSON" | head -n1)"
    if [ -n "$existing_id" ]; then
        die "GitHub Release Tag '$RELEASE_TAG' 已存在 (id=$existing_id)。请递增 --build-num 或指定 --tag"
    fi
fi

# ── 记录构建前 .ninja_log 快照 ──────────────────────────────────
SNAPSHOT_FILE="$RELEASE_WORK_DIR/ninja_snapshot_before.json"
RUN_START_TS="$(date +%s)"
python3 "$STATS_PY" snapshot \
    --arkui-out-dir "${ARKUI_OUT_DIR:-}" \
    --cxx-dir "$PROJECT_ROOT/app/.cxx" \
    > "$SNAPSHOT_FILE"

ARKUI_BUILD_LOG="$RELEASE_WORK_DIR/arkui_ninja.log"
GRADLE_BUILD_LOG="$RELEASE_WORK_DIR/gradle_build.log"
DEBUG_SIGN_LOG="$RELEASE_WORK_DIR/debug_apksigner.log"
RELEASE_SIGN_LOG="$RELEASE_WORK_DIR/release_apksigner.log"
: > "$ARKUI_BUILD_LOG"
: > "$GRADLE_BUILD_LOG"
: > "$DEBUG_SIGN_LOG"
: > "$RELEASE_SIGN_LOG"

LIBB_STATUS="skipped"
if [ "$SKIP_BUILD" = "true" ]; then
    LIBB_STATUS="skipped (--skip-build)"
elif [ "$SKIP_LIBB_BUILD" = "true" ]; then
    LIBB_STATUS="skipped (--skip-libb)"
fi

# ── 执行构建 (Docker 或 Local) ──────────────────────────────────
run_in_builder() {
    local inner_cmd="$1"
    if [ "$BUILD_MODE" = "docker" ]; then
        command -v docker >/dev/null 2>&1 || die "BUILD_MODE=docker 但未找到 docker 命令"
        docker run --rm \
            -v "$PROJECT_ROOT:$PROJECT_ROOT" \
            -w "$PROJECT_ROOT" \
            -e HOME="$PROJECT_ROOT/hoa-build/home" \
            -e GRADLE_USER_HOME="$PROJECT_ROOT/hoa-build/gradle-home" \
            -e CCACHE_DIR="${CCACHE_DIR:-$PROJECT_ROOT/hoa-build/home/.ccache}" \
            -e ANDROID_HOME="$PROJECT_ROOT/hoa-build/android-sdk" \
            -e ANDROID_NDK_HOME="$PROJECT_ROOT/hoa-build/android-sdk/ndk/28.2.13676358" \
            "$DOCKER_IMAGE" \
            bash -c "$inner_cmd"
    elif [ "$BUILD_MODE" = "local" ]; then
        bash -c "$inner_cmd"
    else
        die "不支持的 BUILD_MODE: $BUILD_MODE (应为 docker 或 local)"
    fi
}

preserve_arkui_ccache() {
    local root="$1" out="$2"
    local ccache_exec

    # Preserve the existing compiler wrapper if Ninja regenerates GN files.
    # Changing the wrapper here would invalidate existing Ninja command hashes.
    if [ -f "$out/toolchain.ninja" ] &&
        grep -Eq '^[[:space:]]*command = ([^[:space:]]*/)?ccache[[:space:]]' "$out/toolchain.ninja" &&
        ccache_exec="$(command -v ccache)"; then
        export USE_CCACHE=1 CCACHE_EXEC="$ccache_exec"
        export CCACHE_BASEDIR="${CCACHE_BASEDIR:-$root}"
    fi
}

if [ "$SKIP_BUILD" != "true" ]; then
    # 1. ArkUI-X Ninja + Sync
    if [ "$SKIP_ARKUI_BUILD" != "true" ] && [ -n "$ARKUI_OUT_DIR" ] && [ -f "$ARKUI_OUT_DIR/build.ninja" ]; then
        log "Step 1/4: 编译并同步 ArkUI-X ($ARKUI_OUT_DIR)..."
        ARKUI_ROOT_DIR="$(cd "$ARKUI_OUT_DIR/../.." && pwd)"
        NINJA_BIN="$ARKUI_ROOT_DIR/prebuilts/build-tools/linux-x86/bin/ninja"
        if [ ! -x "$NINJA_BIN" ]; then
            NINJA_BIN="ninja"
        fi
        NINJA_CMD="$(printf '%q' "$NINJA_BIN") -w dupbuild=warn -C $(printf '%q' "$ARKUI_OUT_DIR")"
        if [ -n "${ARKUI_NINJA_TARGETS:-}" ]; then
            NINJA_CMD+=" $ARKUI_NINJA_TARGETS"
        fi
        run_in_builder "$(declare -f preserve_arkui_ccache)
            set -euo pipefail
            preserve_arkui_ccache $(printf '%q %q' "$ARKUI_ROOT_DIR" "$ARKUI_OUT_DIR")
            $NINJA_CMD" 2>&1 | tee "$ARKUI_BUILD_LOG"
        if [ -d "$ARKUI_BUILD_DIR" ]; then
            ARKUI_BUILD="$ARKUI_BUILD_DIR" bash "$SCRIPT_DIR/sync_arkui_x.sh"
        fi
    else
        log "Step 1/4: 跳过 ArkUI-X 编译"
    fi

    # 2. libb.so
    if [ "$SKIP_LIBB_BUILD" != "true" ]; then
        [ -n "$MUSL_DIR" ] || die "找不到 MUSL 目录，请设置 MUSL_DIR 或使用 --skip-libb"
        log "Step 2/4: 编译 libb.so (MUSL=$MUSL_DIR)..."
        run_in_builder "set -euo pipefail
            $NATIVE_CACHE_ENV
            cd $(printf '%q' "$PROJECT_ROOT/app/src/main/cpp")
            MUSL=$(printf '%q' "$MUSL_DIR") CCACHE=\$(command -v ccache || true) bash build_musl_bridge.sh"
        LIBB_STATUS='built (`libb.so`)'
    else
        log "Step 2/4: 跳过 libb.so 编译"
    fi

    # 3. Gradle Signed Debug + Release APK
    log "Step 3/4: 构建 Signed Debug + Release APK (versionName=$VERSION_NAME, versionCode=$VERSION_CODE)..."
    GRADLE_ARGS=(
        assembleDebug
        assembleRelease
        --no-daemon
        --build-cache
        --console=plain
        "-PhoaVersionCode=$VERSION_CODE"
        "-PhoaVersionName=$VERSION_NAME"
    )
    if [ "$CLEAN_APK_BUILD" = "true" ]; then
        GRADLE_ARGS=(clean "${GRADLE_ARGS[@]}")
    fi
    if [ "$PORTABLE_CCACHE" = "true" ]; then
        GRADLE_ARGS+=(-PhoaPortableNativeCache=true)
    fi
    if [ -n "${HOA_KEYSTORE_PATH:-}" ]; then
        GRADLE_ARGS+=("-PhoaKeystorePath=$HOA_KEYSTORE_PATH")
    fi
    if [ -n "${HOA_KEYSTORE_PASSWORD:-}" ]; then
        GRADLE_ARGS+=("-PhoaKeystorePassword=$HOA_KEYSTORE_PASSWORD")
    fi
    if [ -n "${HOA_KEY_ALIAS:-}" ]; then
        GRADLE_ARGS+=("-PhoaKeyAlias=$HOA_KEY_ALIAS")
    fi
    if [ -n "${HOA_KEY_PASSWORD:-}" ]; then
        GRADLE_ARGS+=("-PhoaKeyPassword=$HOA_KEY_PASSWORD")
    fi

    GRADLE_CMD="./gradlew"
    for a in "${GRADLE_ARGS[@]}"; do
        GRADLE_CMD+=" $(printf '%q' "$a")"
    done
    run_in_builder "set -euo pipefail
        $NATIVE_CACHE_ENV
        launcher_args=()
        if ccache_exec=\$(command -v ccache); then
            launcher_args+=(\"-PhoaCompilerLauncher=\$ccache_exec\")
        fi
        $GRADLE_CMD \"\${launcher_args[@]}\"" 2>&1 | tee "$GRADLE_BUILD_LOG"
else
    log "跳过全部编译步骤 (--skip-build)"
fi

# ── 验证 APK 产物、签名与版本元数据 ────────────────────────────
DEBUG_APK_SRC="$PROJECT_ROOT/app/build/outputs/apk/debug/app-debug.apk"
RELEASE_APK_SRC="$PROJECT_ROOT/app/build/outputs/apk/release/app-release.apk"
DEBUG_META="$PROJECT_ROOT/app/build/outputs/apk/debug/output-metadata.json"
RELEASE_META="$PROJECT_ROOT/app/build/outputs/apk/release/output-metadata.json"

[ -f "$DEBUG_APK_SRC" ] || die "找不到 Debug APK: $DEBUG_APK_SRC"
[ -f "$RELEASE_APK_SRC" ] || die "找不到 Release APK: $RELEASE_APK_SRC"

DEBUG_APK_OUT="$RELEASE_WORK_DIR/HOA-${VERSION_NAME}-debug.apk"
RELEASE_APK_OUT="$RELEASE_WORK_DIR/HOA-${VERSION_NAME}-release.apk"
cp -f "$DEBUG_APK_SRC" "$DEBUG_APK_OUT"
cp -f "$RELEASE_APK_SRC" "$RELEASE_APK_OUT"

log "Step 4/4: 校验 APK 签名与版本信息..."
APKSIGNER_BIN="$PROJECT_ROOT/hoa-build/android-sdk/build-tools/34.0.0/apksigner"
if [ -x "$APKSIGNER_BIN" ] || [ -f "$APKSIGNER_BIN" ]; then
    run_in_builder "set -euo pipefail; '$APKSIGNER_BIN' verify --print-certs '$DEBUG_APK_OUT'" > "$DEBUG_SIGN_LOG"
    run_in_builder "set -euo pipefail; '$APKSIGNER_BIN' verify --print-certs '$RELEASE_APK_OUT'" > "$RELEASE_SIGN_LOG"
elif command -v apksigner >/dev/null 2>&1; then
    apksigner verify --print-certs "$DEBUG_APK_OUT" > "$DEBUG_SIGN_LOG"
    apksigner verify --print-certs "$RELEASE_APK_OUT" > "$RELEASE_SIGN_LOG"
else
    warn "未找到 apksigner，跳过签名校验"
fi

if [ "$SKIP_BUILD" != "true" ]; then
    for meta in "$DEBUG_META" "$RELEASE_META"; do
        [ -f "$meta" ] || continue
        actual_ver="$(jq -r '.elements[0].versionName // ""' "$meta")"
        actual_code="$(jq -r '.elements[0].versionCode // ""' "$meta")"
        [ "$actual_ver" = "$VERSION_NAME" ] || die "$meta 中 versionName ($actual_ver) 与预期 ($VERSION_NAME) 不一致"
        [ "$actual_code" = "$VERSION_CODE" ] || die "$meta 中 versionCode ($actual_code) 与预期 ($VERSION_CODE) 不一致"
    done
fi

# ── 收集 Commit Log 与编译统计 ──────────────────────────────────
GIT_LOG_FILE="$RELEASE_WORK_DIR/git_changes.txt"
if [ -n "$PREV_TAG" ] && git -C "$PROJECT_ROOT" rev-parse -q --verify "refs/tags/$PREV_TAG" >/dev/null 2>&1; then
    git -C "$PROJECT_ROOT" log "${PREV_TAG}..HEAD" --oneline > "$GIT_LOG_FILE" || true
else
    git -C "$PROJECT_ROOT" log -n 20 --oneline > "$GIT_LOG_FILE" || true
fi

RELEASE_BODY_FILE="$RELEASE_WORK_DIR/release_body.md"
RELEASE_SUMMARY_JSON="$RELEASE_WORK_DIR/release_summary.json"
RELEASE_ASSETS=("$DEBUG_APK_OUT" "$RELEASE_APK_OUT")
CACHE_ARCHIVE=""
if [ "$PUBLISH_CCACHE" = "true" ]; then
    CACHE_ARCHIVE="$RELEASE_WORK_DIR/HOA-${VERSION_NAME}-native-ccache.tar.gz"
    log "打包 APK 原生编译缓存: $NATIVE_CACHE_DIR"
    python3 "$STATS_PY" archive-ccache --cache-dir "$NATIVE_CACHE_DIR" --output "$CACHE_ARCHIVE"
    RELEASE_ASSETS+=("$CACHE_ARCHIVE")
fi

python3 "$STATS_PY" summarize \
    --snapshot-before "$SNAPSHOT_FILE" \
    --run-start-ts "$RUN_START_TS" \
    --prev-release-tag "$PREV_TAG" \
    --prev-release-ts "$PREV_TS" \
    --arkui-out-dir "${ARKUI_OUT_DIR:-}" \
    --cxx-dir "$PROJECT_ROOT/app/.cxx" \
    --arkui-build-log "$ARKUI_BUILD_LOG" \
    --gradle-build-log "$GRADLE_BUILD_LOG" \
    --libb-status "$LIBB_STATUS" \
    --version-name "$VERSION_NAME" \
    --version-code "$VERSION_CODE" \
    --release-tag "$RELEASE_TAG" \
    --release-date "$VERSION_DATE" \
    --git-commit "$GIT_SHORT_COMMIT" \
    --git-branch "$GIT_BRANCH" \
    --debug-apk "$DEBUG_APK_OUT" \
    --release-apk "$RELEASE_APK_OUT" \
    --debug-metadata "$DEBUG_META" \
    --release-metadata "$RELEASE_META" \
    --debug-sign-log "$DEBUG_SIGN_LOG" \
    --release-sign-log "$RELEASE_SIGN_LOG" \
    --ccache-archive "$CACHE_ARCHIVE" \
    --extra-notes-file "$EXTRA_NOTES_FILE" \
    --git-log-file "$GIT_LOG_FILE" \
    --output-body "$RELEASE_BODY_FILE" \
    --output-json "$RELEASE_SUMMARY_JSON"

log "构建统计摘要:"
jq '{version_name, version_code, release_tag, total_run_ninja, total_since_ninja, arkui_run_ninja, arkui_since_ninja, cxx_run_ninja, cxx_since_ninja, gradle}' "$RELEASE_SUMMARY_JSON"

if [ "$DRY_RUN" = "true" ]; then
    log "=== DRY-RUN 模式：不推送 GitHub Release ==="
    log "待上传产物:"
    ls -lh "${RELEASE_ASSETS[@]}"
    echo ""
    echo "================ Release Body Preview ================"
    cat "$RELEASE_BODY_FILE"
    echo "======================================================"
    exit 0
fi

# ── 创建 GitHub Release 并上传 APK ─────────────────────────────
log "创建 GitHub Release: $RELEASE_TAG ..."
CREATE_PAYLOAD="$RELEASE_WORK_DIR/create_release_payload.json"
CREATE_RESP="$RELEASE_WORK_DIR/create_release_resp.json"

jq -n \
    --arg tag_name "$RELEASE_TAG" \
    --arg target_commitish "$TARGET_COMMITISH" \
    --arg name "$RELEASE_TITLE" \
    --rawfile body "$RELEASE_BODY_FILE" \
    --argjson draft "$RELEASE_DRAFT" \
    --argjson prerelease "$RELEASE_PRERELEASE" \
    '{
        tag_name: $tag_name,
        target_commitish: $target_commitish,
        name: $name,
        body: $body,
        draft: $draft,
        prerelease: $prerelease
    }' > "$CREATE_PAYLOAD"

create_http="$(curl -sS -o "$CREATE_RESP" -w "%{http_code}" \
    -X POST \
    -H "Accept: application/vnd.github+json" \
    -H "Authorization: Bearer $GITHUB_TOKEN" \
    -H "Content-Type: application/json" \
    --data-binary "@$CREATE_PAYLOAD" \
    "$GITHUB_API_URL/repos/$GITHUB_REPO/releases")"

[ "$create_http" = "201" ] || {
    cat "$CREATE_RESP" >&2 || true
    die "创建 GitHub Release 失败 (HTTP $create_http)"
}

RELEASE_HTML_URL="$(jq -r '.html_url' "$CREATE_RESP")"
UPLOAD_URL_TMPL="$(jq -r '.upload_url' "$CREATE_RESP")"
UPLOAD_BASE="${UPLOAD_URL_TMPL%%\{*}"

upload_asset() {
    local file_path="$1"
    local content_type="$2"
    local file_name
    file_name="$(basename "$file_path")"
    local resp_file="$RELEASE_WORK_DIR/upload_${file_name}.json"
    log "上传附件: $file_name ($(du -h "$file_path" | cut -f1))..."
    local upload_http
    upload_http="$(curl -sS --retry 3 -o "$resp_file" -w "%{http_code}" \
        -X POST \
        -H "Accept: application/vnd.github+json" \
        -H "Authorization: Bearer $GITHUB_TOKEN" \
        -H "Content-Type: $content_type" \
        --upload-file "$file_path" \
        "${UPLOAD_BASE}?name=${file_name}")"
    [ "$upload_http" = "201" ] || {
        cat "$resp_file" >&2 || true
        die "上传附件 $file_name 失败 (HTTP $upload_http)，Release 页面: $RELEASE_HTML_URL"
    }
    local dl_url
    dl_url="$(jq -r '.browser_download_url' "$resp_file")"
    log "  上传完成: $dl_url"
}

upload_asset "$DEBUG_APK_OUT" application/vnd.android.package-archive
upload_asset "$RELEASE_APK_OUT" application/vnd.android.package-archive
if [ -n "$CACHE_ARCHIVE" ]; then
    upload_asset "$CACHE_ARCHIVE" application/gzip
fi

log "发布成功!"
log "Release 页面: $RELEASE_HTML_URL"
