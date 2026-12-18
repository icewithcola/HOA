#!/usr/bin/env bash
# Build an APK using the existing HOA build environment.
set -euo pipefail

PROJECT_ROOT="$(cd "$(dirname "$0")" && pwd)"
cd "$PROJECT_ROOT"

if [ "$#" -eq 0 ]; then
    set -- assembleDebug
fi

case "${BUILD_MODE:-docker}" in
    docker)
        exec docker run --rm \
            -v "$PROJECT_ROOT:$PROJECT_ROOT" \
            -w "$PROJECT_ROOT" \
            -e HOME="$PROJECT_ROOT/hoa-build/home" \
            -e GRADLE_USER_HOME="$PROJECT_ROOT/hoa-build/gradle-home" \
            -e ANDROID_HOME="$PROJECT_ROOT/hoa-build/android-sdk" \
            "${DOCKER_IMAGE:-hoa-builder:ubuntu22}" \
            ./gradlew --no-daemon --build-cache --console=plain "$@"
        ;;
    local)
        exec ./gradlew --build-cache --console=plain "$@"
        ;;
    *)
        echo "BUILD_MODE 必须为 docker 或 local" >&2
        exit 1
        ;;
esac
