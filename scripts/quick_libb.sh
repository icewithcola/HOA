#!/bin/bash
# quick_libb.sh -- Replace libb.so / libohos_compat.so inside the currently
# installed HOA APK, re-sign with the same certificate and reinstall.  Fast
# iteration loop for native-only changes (avoids a full Gradle build, which
# on this machine also needs prebuilt ArkUI-X artifacts).
set -euo pipefail

REPO="$(cd "$(dirname "$0")/.." && pwd)"
BT="$HOME/Library/Android/sdk/build-tools/34.0.0"
KS="$REPO/app/hoa.jks"
JNI="$REPO/app/src/main/jniLibs/arm64-v8a"
CXX_OBJ="$REPO/app/build/intermediates/cxx/Debug/571y6g4n/obj/arm64-v8a"
WORK=/tmp/hoa_quick
APK=/tmp/hoa_installed.apk

mkdir -p "$WORK"

if [ ! -f "$APK" ]; then
    P=$(adb shell pm path app.hackeris.hoa | tr -d '\r' | sed 's/^package://')
    adb pull "$P" "$APK"
fi

rm -f "$WORK/unsigned.apk" "$WORK/aligned.apk" "$WORK/signed.apk"
cp "$APK" "$WORK/unsigned.apk"

cd "$WORK"
mkdir -p lib/arm64-v8a

# libb.so: NDK 28 independent build output
cp "$JNI/libb.so" lib/arm64-v8a/libb.so
zip -q "$WORK/unsigned.apk" lib/arm64-v8a/libb.so

# libohos_compat.so: prefer the fresh CMake/ninja build output when present
if [ -f "$CXX_OBJ/libohos_compat.so" ]; then
    cp "$CXX_OBJ/libohos_compat.so" lib/arm64-v8a/libohos_compat.so
    zip -q "$WORK/unsigned.apk" lib/arm64-v8a/libohos_compat.so
fi

"$BT/zipalign" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:hoa123456 \
    --ks-key-alias hoa --key-pass pass:hoa123456 \
    --out "$WORK/signed.apk" "$WORK/aligned.apk"

adb install -r "$WORK/signed.apk" | tail -2
echo "installed: $(ls -la "$WORK/signed.apk")"
