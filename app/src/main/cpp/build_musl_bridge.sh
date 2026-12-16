#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"

REPO_ROOT="$(cd ../../../.. && pwd)"
MUSL="${MUSL:-$REPO_ROOT/arkui-x/third_party/musl}"

if [ -z "${ANDROID_NDK_HOME:-}" ]; then
    echo "错误: 环境变量 ANDROID_NDK_HOME 未设置" >&2
    echo "" >&2
    echo "请设置后再运行，例如:" >&2
    echo "  export ANDROID_NDK_HOME=/path/to/ndk/28.2.13676358" >&2
    exit 1
fi
NDK="$ANDROID_NDK_HOME"

if [ ! -d "$NDK" ]; then
    echo "ERROR: NDK not found at $NDK" >&2
    echo "  Set ANDROID_NDK_HOME to a valid NDK path." >&2
    exit 1
fi

if [ ! -d "$MUSL" ]; then
    echo "ERROR: musl not found at $MUSL" >&2
    echo "  Set MUSL=/path/to/musl." >&2
    exit 1
fi

make_args=(all NDK="$NDK" MUSL="$MUSL")
if [ "${HOA_PORTABLE_CCACHE:-false}" = "true" ]; then
    make_args+=(OBJDIR="$PWD/obj/portable")
fi
exec make -f Makefile.musl_bridge -j"$(nproc)" "${make_args[@]}"
