#!/usr/bin/env bash
# Deploy one .so into the installed HOA APK without a full Gradle build.
# usage: bash scripts/patch_so.sh libnative_drawing.so [more.so ...] [--no-install]
# Picks up the freshly built file from app/build/intermediates/cxx/Debug/*/obj/arm64-v8a/
set -euo pipefail
REPO="$(cd "$(dirname "$0")/.." && pwd)"
BT="$HOME/Library/Android/sdk/build-tools/34.0.0"
KS="$REPO/app/hoa.jks"
OBJ_DIRS=( "$REPO"/app/build/intermediates/cxx/Debug/*/obj/arm64-v8a )
SERIAL="${ANDROID_SERIAL:-$(adb devices | awk '/device$/{print $1; exit}')}"
WORK=/tmp/hoa_patch_so
mkdir -p "$WORK/lib/arm64-v8a"
INSTALL=1
SOS=()
for a in "$@"; do
  if [ "$a" = "--no-install" ]; then INSTALL=0; else SOS+=("$a"); fi
done
[ "${#SOS[@]}" -gt 0 ] || { echo "usage: patch_so.sh <so-name> [...] [--no-install]"; exit 1; }

if [ ! -f "$WORK/base.apk" ] || [ "$INSTALL" = 1 ]; then
  P=$(adb -s "$SERIAL" shell pm path app.hackeris.hoa | tr -d '\r' | sed 's/^package://')
  adb -s "$SERIAL" pull "$P" "$WORK/base.apk" >/dev/null
fi
cp "$WORK/base.apk" "$WORK/unsigned.apk"
for so in "${SOS[@]}"; do
  src=""
  for d in "${OBJ_DIRS[@]}"; do
    [ -f "$d/$so" ] && src="$d/$so"
  done
  [ -n "$src" ] || { echo "not built: $so (looked in ${OBJ_DIRS[*]})"; exit 1; }
  cp "$src" "$WORK/lib/arm64-v8a/$so"
  ( cd "$WORK" && zip -q -u unsigned.apk "lib/arm64-v8a/$so" )
  echo "patched: $so ($(stat -f '%Sm' -t '%H:%M:%S' "$src"))"
done
"$BT/zipalign" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:hoa123456 --ks-key-alias hoa \
  --key-pass pass:hoa123456 --out "$WORK/signed.apk" "$WORK/aligned.apk"
if [ "$INSTALL" = 1 ]; then
  adb -s "$SERIAL" install -r -d "$WORK/signed.apk" 2>&1 | tail -1
fi
