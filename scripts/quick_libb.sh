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

# libohos_compat.so / libnative_drawing.so / libnative_window.so: prefer the
# fresh CMake/ninja build outputs when present (native-only iteration without a
# full Gradle build).  libnative_media_codecbase.so carries the device codec
# capability table (hardware decoder names) and libohaudio.so the audio stream
# bridge, so media-only iterations must push them too.
for so in libohos_compat.so libnative_drawing.so libnative_window.so libnative_media_codecbase.so libohaudio.so libavplayer.so; do
    if [ -f "$CXX_OBJ/$so" ]; then
        cp "$CXX_OBJ/$so" "lib/arm64-v8a/$so"
        zip -q "$WORK/unsigned.apk" "lib/arm64-v8a/$so"
    fi
done

"$BT/zipalign" -f -p 4 "$WORK/unsigned.apk" "$WORK/aligned.apk"
"$BT/apksigner" sign --ks "$KS" --ks-pass pass:hoa123456 \
    --ks-key-alias hoa --key-pass pass:hoa123456 \
    --out "$WORK/signed.apk" "$WORK/aligned.apk"

adb install -r "$WORK/signed.apk" | tail -2
echo "installed: $(ls -la "$WORK/signed.apk")"
