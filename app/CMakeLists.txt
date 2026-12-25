cmake_minimum_required(VERSION 3.18.1)
project("hoa_native_stubs")

if(HOA_PORTABLE_CCACHE)
    get_filename_component(HOA_PROJECT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." REALPATH)
    add_compile_options("-ffile-prefix-map=${HOA_PROJECT_ROOT}=.")
endif()

# Give Android Studio a compilation context for the separately built libb.so.
# This object target is never linked or included in the default APK build.
set(bridge_makefile "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/Makefile.musl_bridge")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${bridge_makefile}")
file(READ "${bridge_makefile}" bridge_rules)
string(REGEX MATCHALL "[$][(]SRCDIR[)]/[a-zA-Z0-9_]+[.]c" bridge_sources "${bridge_rules}")
string(REPLACE "$(SRCDIR)" "src/main/cpp" bridge_sources "${bridge_sources}")
add_library(hoa_bridge_index OBJECT EXCLUDE_FROM_ALL ${bridge_sources})
target_compile_definitions(hoa_bridge_index PRIVATE __HISPARK_LINUX__ _GNU_SOURCE)
target_compile_options(hoa_bridge_index PRIVATE -std=c11)

# libace_napi.z.so — OHOS NAPI stub
# Re-exports NAPI symbols from libarkui_android.so at runtime.
# SONAME must be "libace_napi.z.so" to match OHOS HAP DT_NEEDED.
add_library(ace_napi_z SHARED src/main/cpp/ace_napi_z_stub.c)

set_target_properties(ace_napi_z PROPERTIES
    OUTPUT_NAME "ace_napi.z"
    LINK_FLAGS "-Wl,-soname,libace_napi.z.so -nostartfiles -nostdlib"
)

# Link against libarkui_android.so to validate symbols at link time.
# At runtime, the dynamic linker resolves them transitively through the APK.
target_link_directories(ace_napi_z PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(ace_napi_z PRIVATE arkui_android ohos_compat)

# libhilog_ndk.z.so — OHOS hilog NDK stub
# Formats HiLog privacy specifiers before forwarding to Android logcat.
# SONAME must be "libhilog_ndk.z.so" to match OHOS HAP DT_NEEDED.
set(HILOG_ROOT ${CMAKE_SOURCE_DIR}/../arkui-x/base/hiviewdfx/hilog)
set(HILOG_SECUREC ${CMAKE_SOURCE_DIR}/../arkui-x/third_party/bounds_checking_function)
add_library(hilog_securec STATIC
    ${HILOG_SECUREC}/src/memcpy_s.c
    ${HILOG_SECUREC}/src/secureprintoutput_a.c
    ${HILOG_SECUREC}/src/vsprintf_s.c
)
target_include_directories(hilog_securec PUBLIC ${HILOG_SECUREC}/include)
set_target_properties(hilog_securec PROPERTIES C_VISIBILITY_PRESET hidden POSITION_INDEPENDENT_CODE ON)

add_library(hilog_ndk_z SHARED
    src/main/cpp/hilog_stub.c
    ${HILOG_ROOT}/frameworks/libhilog/vsnprintf/vsnprintf_s_p.c
)

target_include_directories(hilog_ndk_z PRIVATE
    ${HILOG_ROOT}/frameworks/libhilog/vsnprintf/include
    ${HILOG_ROOT}/frameworks/libhilog/include
    ${HILOG_ROOT}/platform
)

set_target_properties(hilog_ndk_z PROPERTIES
    OUTPUT_NAME "hilog_ndk.z"
    LINK_FLAGS "-Wl,-soname,libhilog_ndk.z.so -nostartfiles"
)

target_link_libraries(hilog_ndk_z PRIVATE log hilog_securec)

# libohaudio.so — OHOS OHAudio C NDK bridge backed by miniaudio (AAudio + OpenSL ES)
# Implements OH_AudioStreamBuilder_* / OH_AudioRenderer_* / OH_AudioCapturer_*
# and AudioManager/Session/Routing/Stream/Volume/Resource NDK APIs.
# SONAME must be "libohaudio.so" to match OHOS HAP DT_NEEDED.
add_library(ohaudio SHARED src/main/cpp/ohaudio_bridge.c)

set_target_properties(ohaudio PROPERTIES
    OUTPUT_NAME "ohaudio"
    LINK_FLAGS "-Wl,-soname,libohaudio.so"
)

target_include_directories(ohaudio PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
    ${CMAKE_SOURCE_DIR}/src/main/cpp/third_party/miniaudio
)

target_link_libraries(ohaudio PRIVATE log m dl)

# librawfile.z.so — OHOS RawFile native API bridge
# Provides OH_ResourceManager_* functions for reading HAP rawfile resources.
# Maps rawfile paths to the HAP extraction directory on the filesystem.
# SONAME must be "librawfile.z.so" to match OHOS HAP DT_NEEDED.
add_library(rawfile_z SHARED src/main/cpp/rawfile_bridge.cpp)

set_target_properties(rawfile_z PROPERTIES
    OUTPUT_NAME "rawfile.z"
    LINK_FLAGS "-Wl,-soname,librawfile.z.so -nostartfiles"
)

target_include_directories(rawfile_z PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp/rawfile
)

target_link_libraries(rawfile_z PRIVATE log)

# libbundle_ndk.z.so — OHOS Bundle native API bridge
# Provides OH_NativeBundle_* functions for querying app info from module.json.
# SONAME must be "libbundle_ndk.z.so" to match OHOS HAP DT_NEEDED.
add_library(bundle_ndk_z SHARED src/main/cpp/bundle_bridge.c)

set_target_properties(bundle_ndk_z PROPERTIES
    OUTPUT_NAME "bundle_ndk.z"
    LINK_FLAGS "-Wl,-soname,libbundle_ndk.z.so -nostartfiles"
)

target_include_directories(bundle_ndk_z PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp/bundle
)

# libsettings_napi.z.so — now built by ArkUI-X plugins/settings/build_settings.sh
# and synced via scripts/sync_arkui_x.sh

# libohsensor.so — OHOS Sensor C NDK + SHM/JNI bridge
# Provides OH_Sensor_* native APIs and shared-memory mock override support.
# SONAME must be "libohsensor.so" to match OHOS HAP DT_NEEDED.
add_library(ohsensor SHARED
    src/main/cpp/sensor_bridge.c
    src/main/cpp/sensor_jni.c
)

set_target_properties(ohsensor PROPERTIES
    OUTPUT_NAME "ohsensor"
    LINK_FLAGS "-Wl,-soname,libohsensor.so"
)

target_include_directories(ohsensor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_libraries(ohsensor PRIVATE log)

# libsensor_napi.so — @ohos.sensor / @kit.SensorServiceKit NAPI module
# Registers NAPI module "sensor" backed by libohsensor.so.
add_library(sensor_napi SHARED src/main/cpp/sensor_napi.c)

set_target_properties(sensor_napi PROPERTIES
    OUTPUT_NAME "sensor_napi"
    LINK_FLAGS "-Wl,-soname,libsensor_napi.so"
)

target_include_directories(sensor_napi PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_directories(sensor_napi PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(sensor_napi PRIVATE ohsensor arkui_android log)

# libohvibrator.z.so — OHOS Vibrator C NDK + JNI bridge
# Provides OH_Vibrator_* native APIs routed through HoaVibratorBridge.
# SONAME must be "libohvibrator.z.so" to match OHOS HAP DT_NEEDED.
add_library(ohvibrator_z SHARED
    src/main/cpp/vibrator_bridge.c
    src/main/cpp/vibrator_jni.c
)

set_target_properties(ohvibrator_z PROPERTIES
    OUTPUT_NAME "ohvibrator.z"
    LINK_FLAGS "-Wl,-soname,libohvibrator.z.so"
)

target_include_directories(ohvibrator_z PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_libraries(ohvibrator_z PRIVATE log)

# libace_ndk.z.so — OHOS NativeXComponent NDK stub
# Re-exports OH_NativeXComponent_* symbols from libarkui_android.so at runtime.
# SONAME must be "libace_ndk.z.so" to match OHOS HAP DT_NEEDED.
add_library(ace_ndk_z SHARED src/main/cpp/ace_ndk_z_stub.c)

set_target_properties(ace_ndk_z PROPERTIES
    OUTPUT_NAME "ace_ndk.z"
    LINK_FLAGS "-Wl,-soname,libace_ndk.z.so -nostartfiles -nostdlib"
)

target_link_directories(ace_ndk_z PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(ace_ndk_z PRIVATE arkui_android ohos_compat)

# libdeviceinfo_ndk.z.so — OHOS DeviceInfo C NDK + SHM/JNI bridge
# Reads SHM overrides with Android system property / OHOS default fallbacks.
# SONAME must be "libdeviceinfo_ndk.z.so" to match OHOS HAP DT_NEEDED.
add_library(deviceinfo_ndk_z SHARED
    src/main/cpp/deviceinfo_ndk_stub.c
    src/main/cpp/deviceinfo_jni.c
)

set_target_properties(deviceinfo_ndk_z PROPERTIES
    OUTPUT_NAME "deviceinfo_ndk.z"
    LINK_FLAGS "-Wl,-soname,libdeviceinfo_ndk.z.so"
)

target_include_directories(deviceinfo_ndk_z PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_libraries(deviceinfo_ndk_z PRIVATE log)

# libnative_buffer.so — in-memory OH_NativeBuffer used by libpag.so.
# SONAME must be "libnative_buffer.so" to match OHOS HAP DT_NEEDED.
add_library(native_buffer SHARED src/main/cpp/native_buffer_stub.c)

set_target_properties(native_buffer PROPERTIES
    OUTPUT_NAME "native_buffer"
    LINK_FLAGS "-Wl,-soname,libnative_buffer.so"
)

target_link_libraries(native_buffer PRIVATE log)

# libnative_window.so — OHOS NativeWindow C NDK bridge
# Wraps Android ANativeWindow* with metadata fallback and surfaceId registry.
# SONAME must be "libnative_window.so" to match OHOS HAP DT_NEEDED.
add_library(native_window SHARED src/main/cpp/native_window_bridge.c)

set_target_properties(native_window PROPERTIES
    OUTPUT_NAME "native_window"
    LINK_FLAGS "-Wl,-soname,libnative_window.so"
)

target_include_directories(native_window PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_libraries(native_window PRIVATE android nativewindow log native_buffer)

# libnative_image.so — OHOS NativeImage C NDK + SurfaceTexture JNI bridge
# Backed by Android SurfaceTexture + NDK ASurfaceTexture (libandroid.so).
# SONAME must be "libnative_image.so" to match OHOS HAP DT_NEEDED.
add_library(native_image SHARED src/main/cpp/native_image_bridge.c)

set_target_properties(native_image PROPERTIES
    OUTPUT_NAME "native_image"
    LINK_FLAGS "-Wl,-soname,libnative_image.so"
)

target_include_directories(native_image PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_libraries(native_image PRIVATE native_window android log)

# libuv.so — Full libuv built from arkui-x/third_party/libuv
# Exports all uv_* symbols directly with SONAME "libuv.so".
set(LIBUV_DIR ${CMAKE_SOURCE_DIR}/../arkui-x/third_party/libuv)
add_library(uv SHARED
    ${LIBUV_DIR}/src/fs-poll.c
    ${LIBUV_DIR}/src/idna.c
    ${LIBUV_DIR}/src/inet.c
    ${LIBUV_DIR}/src/random.c
    ${LIBUV_DIR}/src/strscpy.c
    ${LIBUV_DIR}/src/strtok.c
    ${LIBUV_DIR}/src/thread-common.c
    ${LIBUV_DIR}/src/threadpool.c
    ${LIBUV_DIR}/src/timer.c
    ${LIBUV_DIR}/src/uv-common.c
    ${LIBUV_DIR}/src/uv-data-getter-setters.c
    ${LIBUV_DIR}/src/version.c
    ${LIBUV_DIR}/src/unix/async.c
    ${LIBUV_DIR}/src/unix/core.c
    ${LIBUV_DIR}/src/unix/dl.c
    ${LIBUV_DIR}/src/unix/fs.c
    ${LIBUV_DIR}/src/unix/getaddrinfo.c
    ${LIBUV_DIR}/src/unix/getnameinfo.c
    ${LIBUV_DIR}/src/unix/linux.c
    ${LIBUV_DIR}/src/unix/loop-watcher.c
    ${LIBUV_DIR}/src/unix/loop.c
    ${LIBUV_DIR}/src/unix/pipe.c
    ${LIBUV_DIR}/src/unix/poll.c
    ${LIBUV_DIR}/src/unix/process.c
    ${LIBUV_DIR}/src/unix/procfs-exepath.c
    ${LIBUV_DIR}/src/unix/proctitle.c
    ${LIBUV_DIR}/src/unix/random-devurandom.c
    ${LIBUV_DIR}/src/unix/random-getentropy.c
    ${LIBUV_DIR}/src/unix/random-getrandom.c
    ${LIBUV_DIR}/src/unix/random-sysctl-linux.c
    ${LIBUV_DIR}/src/unix/signal.c
    ${LIBUV_DIR}/src/unix/stream.c
    ${LIBUV_DIR}/src/unix/tcp.c
    ${LIBUV_DIR}/src/unix/thread.c
    ${LIBUV_DIR}/src/unix/tty.c
    ${LIBUV_DIR}/src/unix/udp.c
    src/main/cpp/uv_android_compat.c
)

set_target_properties(uv PROPERTIES
    OUTPUT_NAME "uv"
    LINK_FLAGS "-Wl,-soname,libuv.so"
)

target_include_directories(uv PRIVATE
    ${LIBUV_DIR}/include
    ${LIBUV_DIR}/src
    ${LIBUV_DIR}/src/unix
)

target_compile_definitions(uv PRIVATE _GNU_SOURCE _POSIX_C_SOURCE=200112)
target_compile_options(uv PRIVATE -Wno-unused-parameter -Wno-incompatible-pointer-types)
target_link_libraries(uv PRIVATE dl)

# libglobal_resmgr.so — OHOS global.resmgr NAPI + resmgr.abc module
# Fixes RequireNapi("global.resmgr") failure from jsPreload.js.
add_library(global_resmgr SHARED src/main/cpp/global_resmgr_stub.cpp)

set_target_properties(global_resmgr PROPERTIES
    OUTPUT_NAME "global_resmgr"
    LINK_FLAGS "-Wl,-soname,libglobal_resmgr.so"
)

target_include_directories(global_resmgr PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)

target_link_directories(global_resmgr PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(global_resmgr PRIVATE arkui_android log)

# libavplayer.so — OHOS AVPlayer C NDK stub
add_library(avplayer SHARED src/main/cpp/avplayer_stub.c)

set_target_properties(avplayer PROPERTIES
    OUTPUT_NAME "avplayer"
    LINK_FLAGS "-Wl,-soname,libavplayer.so"
)

target_link_libraries(avplayer PRIVATE log)

# libhoa_debug.so — HOA Debug Control JNI bridge (ArkUI component tree dump).
# Resolves GetArkUIAnyFullNodeAPI from the already-loaded libarkui_android.so at
# runtime (dlopen RTLD_NOLOAD) and walks the tree through ArkUIFrameNodeModifier.
# Only the header-only arkoala_api.h is needed; no link-time dependency on
# libarkui_android.so or ACE C++ symbols.
set(HOA_DEBUG_INCLUDES
    ${CMAKE_SOURCE_DIR}/../arkui-x/foundation/arkui/ace_engine/frameworks
    ${CMAKE_SOURCE_DIR}/../arkui-x/foundation/arkui/ace_engine/interfaces/inner_api/ace_kit/include
)
add_library(hoa_debug SHARED src/main/cpp/hoa_debug_bridge.cpp)
set_target_properties(hoa_debug PROPERTIES
    OUTPUT_NAME "hoa_debug"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    LINK_FLAGS "-Wl,-soname,libhoa_debug.so"
)
target_include_directories(hoa_debug PRIVATE ${HOA_DEBUG_INCLUDES})
target_link_libraries(hoa_debug PRIVATE dl log)

# libnative_drawing.so — OHOS 2D Drawing C NDK bridge + stubs
#
# native_drawing_rosen_bridge.cpp forwards OH_Drawing_Canvas calls that arrive
# with a foreign ArkUI-X Rosen Drawing::Canvas (from OH_ArkUI_DrawContext_GetCanvas)
# onto its CoreCanvas C++ methods in libarkui_android.so (see the header for
# the full story).  It compiles against the Rosen headers in arkui-x/.
set(HOA_ROSEN_DRAWING_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../arkui-x/foundation/graphic/graphic_2d)
set(HOA_ARKUI_X_ROOT ${CMAKE_CURRENT_SOURCE_DIR}/../arkui-x)

# FreeType: HOA's text renderer (hoa_text_render.c) rasterizes glyphs itself
# because ArkUI-X's libarkui_android.so does not export its text engine.  The
# source archive is vendored under arkui-x/third_party/freetype; unpack it
# into the build tree at configure time so 20 MB of source doesn't have to be
# committed twice.
set(HOA_FREETYPE_ARCHIVE ${HOA_ARKUI_X_ROOT}/third_party/freetype/freetype-2.13.3.tar.xz)
set(HOA_FREETYPE_SRC_DIR ${CMAKE_CURRENT_BINARY_DIR}/freetype-src)
if(NOT EXISTS ${HOA_FREETYPE_SRC_DIR}/freetype-2.13.3/CMakeLists.txt)
    message(STATUS "Unpacking vendored FreeType sources")
    file(MAKE_DIRECTORY ${HOA_FREETYPE_SRC_DIR})
    execute_process(
        COMMAND ${CMAKE_COMMAND} -E tar xf ${HOA_FREETYPE_ARCHIVE}
        WORKING_DIRECTORY ${HOA_FREETYPE_SRC_DIR}
        RESULT_VARIABLE HOA_FT_UNPACK_RC)
    if(NOT HOA_FT_UNPACK_RC EQUAL 0)
        message(FATAL_ERROR "Failed to unpack ${HOA_FREETYPE_ARCHIVE}")
    endif()
endif()
# Minimal, dependency-free build (no zlib / bzip2 / png / harfbuzz / brotli).
set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
set(BUILD_SHARED_LIBS OFF)
add_subdirectory(${HOA_FREETYPE_SRC_DIR}/freetype-2.13.3
                 ${CMAKE_CURRENT_BINARY_DIR}/freetype-build EXCLUDE_FROM_ALL)

add_library(native_drawing SHARED
    src/main/cpp/native_drawing_bridge.c
    src/main/cpp/native_drawing_stubs.c
    src/main/cpp/native_drawing_rosen_bridge.cpp
    src/main/cpp/hoa_text_render.c
)

set_target_properties(native_drawing PROPERTIES
    OUTPUT_NAME "native_drawing"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    LINK_FLAGS "-Wl,-soname,libnative_drawing.so"
)

target_include_directories(native_drawing PRIVATE
    ${HOA_ROSEN_DRAWING_ROOT}/rosen/modules/2d_graphics/include
    ${HOA_ROSEN_DRAWING_ROOT}/rosen/modules/2d_graphics/src
    ${HOA_ROSEN_DRAWING_ROOT}/rosen/modules/2d_graphics/src/drawing
    ${HOA_ROSEN_DRAWING_ROOT}/rosen/modules/2d_graphics/src/drawing/engine_adapter
    ${HOA_ROSEN_DRAWING_ROOT}/rosen/modules/render_service_base/include
    ${HOA_ARKUI_X_ROOT}/third_party/skia/m133
    ${HOA_ARKUI_X_ROOT}/third_party/bounds_checking_function/include
)

# Link against libarkui_android.so so the Rosen Drawing::* C++ methods used by
# native_drawing_rosen_bridge.cpp resolve at link time (the .so is present in
# the APK and loaded by every HAP process anyway).
target_link_directories(native_drawing PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(native_drawing PRIVATE arkui_android log m freetype)

# libnative_display_manager.so — OHOS DisplayManager C NDK + Android DisplayMetrics JNI bridge
add_library(native_display_manager SHARED src/main/cpp/native_display_manager_bridge.c)

set_target_properties(native_display_manager PROPERTIES
    OUTPUT_NAME "native_display_manager"
    LINK_FLAGS "-Wl,-soname,libnative_display_manager.so"
)

target_link_libraries(native_display_manager PRIVATE log)

# libpixelmap_ndk.z.so — OHOS Pixelmap C NDK bridge
# pixelmap_napi_bridge.cpp keeps the ArkUI-X std::shared_ptr<Media::PixelMap>
# prefix in OH_PixelmapNative valid and implements the *ToNapi/*FromNapi
# conversions, so HAPs (ImageKnife) that hand a PixelMap to ArkUI get a real
# JS PixelMap object instead of a raw struct pointer.
set(HOA_IMAGE_FRAMEWORK_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../arkui-x/foundation/multimedia/image_framework)
add_library(pixelmap_ndk_z SHARED
    src/main/cpp/pixelmap_ndk_bridge.c
    src/main/cpp/pixelmap_napi_bridge.cpp
)

set_target_properties(pixelmap_ndk_z PROPERTIES
    OUTPUT_NAME "pixelmap_ndk.z"
    LINK_FLAGS "-Wl,-soname,libpixelmap_ndk.z.so -Wl,--version-script=${CMAKE_SOURCE_DIR}/src/main/cpp/pixelmap_ndk.map"
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
)

target_include_directories(pixelmap_ndk_z PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp
    ${HOA_IMAGE_FRAMEWORK_DIR}/interfaces/innerkits/include
    ${HOA_IMAGE_FRAMEWORK_DIR}/interfaces/kits/js/common/include
    ${HOA_ARKUI_X_ROOT}/commonlibrary/c_utils/base/include
    ${HOA_ROSEN_DRAWING_ROOT}/utils/color_manager/export
    ${HOA_ARKUI_X_ROOT}/third_party/skia/m133
    ${HOA_ARKUI_X_ROOT}/third_party/node/src
    ${HOA_ARKUI_X_ROOT}/foundation/arkui/napi/interfaces/kits/napi
    ${HOA_ARKUI_X_ROOT}/foundation/arkui/napi/interfaces/kits
    ${HOA_ARKUI_X_ROOT}/foundation/arkui/napi/interfaces/inner_api
    ${HOA_ARKUI_X_ROOT}/foundation/arkui/napi/native_engine
    ${HOA_ARKUI_X_ROOT}/foundation/arkui/napi
)
target_compile_definitions(pixelmap_ndk_z PRIVATE
    USE_M133_SKIA=1 ANDROID_PLATFORM CROSS_PLATFORM SK_BUILD_FOR_ANDROID
)

target_link_directories(pixelmap_ndk_z PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(pixelmap_ndk_z PRIVATE arkui_android log)

# libohcrypto.so — OHOS Crypto Framework C NDK bridge backed by libcrypto_openssl.so
add_library(ohcrypto SHARED src/main/cpp/ohcrypto_bridge.c)

set_target_properties(ohcrypto PROPERTIES
    OUTPUT_NAME "ohcrypto"
    LINK_FLAGS "-Wl,-soname,libohcrypto.so"
)

target_include_directories(ohcrypto PRIVATE
    ${CMAKE_SOURCE_DIR}/../arkui-x/base/security/crypto_framework/interfaces/kits/native/include
)

target_link_libraries(ohcrypto PRIVATE log dl)

# libffrt.z.so — OHOS FFRT C NDK bridge backed by pthreads
add_library(ffrt_z SHARED src/main/cpp/ffrt_bridge.c)

set_target_properties(ffrt_z PROPERTIES
    OUTPUT_NAME "ffrt.z"
    LINK_FLAGS "-Wl,-soname,libffrt.z.so"
)

target_link_libraries(ffrt_z PRIVATE log)

# libjsvm.so — OpenHarmony JSVM backed by QuickJS
set(QUICKJS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/third_party/quickjs")
add_library(jsvm SHARED
    src/main/cpp/jsvm_quickjs.c
    ${QUICKJS_ROOT}/quickjs.c
    ${QUICKJS_ROOT}/cutils.c
    ${QUICKJS_ROOT}/dtoa.c
    ${QUICKJS_ROOT}/libregexp.c
    ${QUICKJS_ROOT}/libunicode.c
)
target_include_directories(jsvm PRIVATE
    ${QUICKJS_ROOT}
    ${CMAKE_CURRENT_SOURCE_DIR}/src/main/cpp/third_party/jsvm
)
target_compile_definitions(jsvm PRIVATE _GNU_SOURCE CONFIG_VERSION="2026-06-04")
set_target_properties(jsvm PROPERTIES
    OUTPUT_NAME "jsvm"
    C_VISIBILITY_PRESET hidden
    LINK_FLAGS "-Wl,-soname,libjsvm.so"
)
target_link_libraries(jsvm PRIVATE m log)

# libnative_media_codecbase.so — OHOS AVCodec Base & Capability C NDK stub
add_library(native_media_codecbase SHARED src/main/cpp/native_media_codecbase_stub.c)

set_target_properties(native_media_codecbase PROPERTIES
    OUTPUT_NAME "native_media_codecbase"
    LINK_FLAGS "-Wl,-soname,libnative_media_codecbase.so"
)

target_link_libraries(native_media_codecbase PRIVATE log)

# libimage_source_ndk.z.so — OHOS ImageSource MDK stub
add_library(image_source_ndk_z SHARED src/main/cpp/image_source_ndk_stub.c)

set_target_properties(image_source_ndk_z PROPERTIES
    OUTPUT_NAME "image_source_ndk.z"
    LINK_FLAGS "-Wl,-soname,libimage_source_ndk.z.so"
)

target_link_libraries(image_source_ndk_z PRIVATE log)

# libohos_compat.so — Centralized OHOS NDK compat stubs + real Android bridges
add_library(ohos_compat SHARED
    src/main/cpp/ohos_compat.c
    src/main/cpp/ohos_compat_impl.c
    src/main/cpp/ohos_media_core_impl.c
)
set_target_properties(ohos_compat PROPERTIES
    OUTPUT_NAME "ohos_compat"
    LINK_FLAGS "-Wl,-soname,libohos_compat.so -Wl,--no-as-needed"
)
# A HAP's .so (e.g. libexample.so) reaches deviceinfo / display / vibrator / pixelmap NDK
# symbols only through libqos.so and libhitrace_ndk.z.so, both of which
# DT_NEEDED libohos_compat.so. Keep those edges even when this .so does
# not call the symbols directly.
target_link_libraries(ohos_compat PRIVATE
    android
    log
    pixelmap_ndk_z
    deviceinfo_ndk_z
    native_display_manager
    ohvibrator_z
)

# 16 empty SONAME stubs resolving symbols via DT_NEEDED libohos_compat.so
function(add_ohos_compat_stub target_name out_name soname src_file)
    add_library(${target_name} SHARED src/main/cpp/${src_file})
    set_target_properties(${target_name} PROPERTIES
        OUTPUT_NAME "${out_name}"
        LINK_FLAGS "-Wl,-soname,${soname} -nostartfiles -nostdlib"
    )
    target_link_libraries(${target_name} PRIVATE ohos_compat)
endfunction()

add_ohos_compat_stub(qos                   "qos"                   "libqos.so"                   "qos_stub.c")
add_ohos_compat_stub(hitrace_ndk_z         "hitrace_ndk.z"         "libhitrace_ndk.z.so"         "hitrace_ndk_z_stub.c")
add_ohos_compat_stub(native_window_manager "native_window_manager" "libnative_window_manager.so" "native_window_manager_stub.c")
add_ohos_compat_stub(ability_runtime       "ability_runtime"       "libability_runtime.so"       "ability_runtime_stub.c")
add_ohos_compat_stub(ohfileuri             "ohfileuri"             "libohfileuri.so"             "ohfileuri_stub.c")
add_ohos_compat_stub(image_source          "image_source"          "libimage_source.so"          "image_source_stub.c")
add_ohos_compat_stub(image_packer_ndk_z    "image_packer_ndk.z"    "libimage_packer_ndk.z.so"    "image_packer_ndk_z_stub.c")

# libpixelmap.so is the SONAME libThumbPlayer.so DT_NEEDs for
# OH_PixelmapImageInfo_*. The implementation lives in libpixelmap_ndk.z.so,
# so this stub must record that dependency ahead of libohos_compat.so.
add_library(pixelmap SHARED src/main/cpp/pixelmap_stub.c)
set_target_properties(pixelmap PROPERTIES
    OUTPUT_NAME "pixelmap"
    LINK_FLAGS "-Wl,-soname,libpixelmap.so -nostartfiles -Wl,--no-as-needed"
)
target_link_libraries(pixelmap PRIVATE pixelmap_ndk_z ohos_compat)
add_ohos_compat_stub(rcp_c                 "rcp_c"                 "librcp_c.so"                 "rcp_c_stub.c")
add_ohos_compat_stub(ohresmgr              "ohresmgr"              "libohresmgr.so"              "ohresmgr_stub.c")
add_ohos_compat_stub(native_vsync          "native_vsync"          "libnative_vsync.so"          "native_vsync_stub.c")
add_ohos_compat_stub(ohhidebug             "ohhidebug"             "libohhidebug.so"             "ohhidebug_stub.c")
add_ohos_compat_stub(native_media_core     "native_media_core"     "libnative_media_core.so"     "native_media_core_stub.c")
add_ohos_compat_stub(native_media_acodec   "native_media_acodec"   "libnative_media_acodec.so"   "native_media_acodec_stub.c")
add_ohos_compat_stub(native_media_vdec     "native_media_vdec"     "libnative_media_vdec.so"     "native_media_vdec_stub.c")
add_ohos_compat_stub(native_display_soloist "native_display_soloist" "libnative_display_soloist.so" "native_display_soloist_stub.c")
add_ohos_compat_stub(device_security_mode_z "device_security_mode.z" "libdevice_security_mode.z.so" "device_security_mode_z_stub.c")
add_ohos_compat_stub(native_drm          "native_drm"          "libnative_drm.so"          "native_drm_stub.c")
add_ohos_compat_stub(ohcommonevent       "ohcommonevent"       "libohcommonevent.so"       "ohcommonevent_stub.c")
add_ohos_compat_stub(image_packer        "image_packer"        "libimage_packer.so"        "image_packer_stub.c")
add_ohos_compat_stub(native_media_adec   "native_media_adec"   "libnative_media_adec.so"   "native_media_adec_stub.c")
add_ohos_compat_stub(native_effect        "native_effect"        "libnative_effect.so"        "native_effect_stub.c")
add_ohos_compat_stub(native_media_avcencinfo "native_media_avcencinfo" "libnative_media_avcencinfo.so" "native_media_avcencinfo_stub.c")
add_ohos_compat_stub(native_media_avdemuxer  "native_media_avdemuxer"  "libnative_media_avdemuxer.so"  "native_media_avdemuxer_stub.c")
add_ohos_compat_stub(native_media_avsource   "native_media_avsource"   "libnative_media_avsource.so"   "native_media_avsource_stub.c")
add_ohos_compat_stub(ohpreferences       "ohpreferences"       "libohpreferences.so"       "ohpreferences_stub.c")
add_ohos_compat_stub(udmf                "udmf"                "libudmf.so"                "udmf_stub.c")

# @ohos / @hms NAPI shims. Each library registers its module name from a
# constructor so NativeModuleManager can dlopen it by the conventional
# lib<flattened-module>.so path.
function(add_hoa_napi_shim target_name output_name src_file mod_define)
    add_library(${target_name} SHARED ${src_file})
    if(NOT "${mod_define}" STREQUAL "")
        target_compile_definitions(${target_name} PRIVATE ${mod_define}=1)
    endif()
    set_target_properties(${target_name} PROPERTIES
        OUTPUT_NAME "${output_name}"
        LINK_FLAGS "-Wl,-soname,lib${output_name}.so"
    )
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims
        ${CMAKE_SOURCE_DIR}/src/main/cpp
    )
    target_link_directories(${target_name} PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
    if("${output_name}" STREQUAL "graphics_displaysync")
        target_link_libraries(${target_name} PRIVATE arkui_android ohos_compat log)
    else()
        target_link_libraries(${target_name} PRIVATE arkui_android log)
    endif()
endfunction()

add_hoa_napi_shim(multimodalinput_inputdevice multimodalinput_inputdevice src/main/cpp/napi_shims/napi_input_device.c HOA_MOD_INPUT_DEVICE)
add_hoa_napi_shim(batteryinfo batteryinfo src/main/cpp/napi_shims/napi_battery_info.c HOA_MOD_BATTERY)
add_hoa_napi_shim(graphics_displaysync graphics_displaysync src/main/cpp/napi_shims/napi_display_sync.c HOA_MOD_DISPLAY_SYNC)
add_hoa_napi_shim(app_ability_wantconstant app_ability_wantconstant src/main/cpp/napi_shims/napi_ability_shims.c HOA_MOD_WANTCONSTANT)
add_hoa_napi_shim(app_ability_appmanager app_ability_appmanager src/main/cpp/napi_shims/napi_ability_shims.c HOA_MOD_APPMANAGER)
add_hoa_napi_shim(app_ability_sendablecontextmanager app_ability_sendablecontextmanager src/main/cpp/napi_shims/napi_ability_shims.c HOA_MOD_SENDABLE_CONTEXT)
add_hoa_napi_shim(data_sendablepreferences data_sendablepreferences src/main/cpp/napi_shims/napi_sendable_preferences.c "")
add_hoa_napi_shim(app_appstartup_startupmanager app_appstartup_startupmanager src/main/cpp/napi_shims/napi_startup_manager.c "")
# @ohos:hilog — ArkUI-X cross-platform engine does not link plugins/hilog, so
# frameworks that log through hilog lose all their diagnostics.
add_hoa_napi_shim(hilog_napi hilog_napi src/main/cpp/napi_shims/napi_hilog.c "")
target_sources(app_appstartup_startupmanager PRIVATE src/main/cpp/napi_shims/hoa_json.c)
add_hoa_napi_shim(app_ability_wantagent app_ability_wantagent src/main/cpp/napi_shims/napi_ability_shims.c HOA_MOD_WANTAGENT)
add_hoa_napi_shim(hidebug hidebug src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_HIDEBUG)
add_hoa_napi_shim(identifier_oaid identifier_oaid src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_OAID)
add_hoa_napi_shim(request_cachedownload request_cachedownload src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_CACHE_DOWNLOAD)
add_hoa_napi_shim(telephony_radio telephony_radio src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_TELEPHONY_RADIO)
add_hoa_napi_shim(telephony_sim telephony_sim src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_TELEPHONY_SIM)
add_hoa_napi_shim(telephony_data telephony_data src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_TELEPHONY_DATA)
add_hoa_napi_shim(network network src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_NETWORK)
add_hoa_napi_shim(multimedia_drm multimedia_drm src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_DRM)
add_hoa_napi_shim(multimedia_camera multimedia_camera src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_CAMERA)
add_hoa_napi_shim(multimedia_camerapicker multimedia_camerapicker src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_CAMERA_PICKER)
add_hoa_napi_shim(networkboost_handover networkboost_handover src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_HANDOVER)
add_hoa_napi_shim(core_appgalleryservice_updatemanager core_appgalleryservice_updatemanager src/main/cpp/napi_shims/napi_platform_stubs.c HOA_MOD_UPDATE_MANAGER)

# libcore_aaid.so -- @hms:core.AAID shim backed by the DeviceInfo SHM
# `aaid` override (default HOA_EXT_DEFAULT_AAID).
add_library(core_aaid SHARED src/main/cpp/napi_shims/napi_aaid.c)
set_target_properties(core_aaid PROPERTIES
    OUTPUT_NAME "core_aaid"
    LINK_FLAGS "-Wl,-soname,libcore_aaid.so"
)
target_include_directories(core_aaid PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)
target_link_directories(core_aaid PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(core_aaid PRIVATE arkui_android log)

# libbundle_bundlemanager.so -- @ohos:bundle.bundleManager shim backed by module.json
# + DeviceInfo SHM signature overrides.
add_library(bundle_bundlemanager SHARED src/main/cpp/napi_shims/napi_bundle_manager.c src/main/cpp/napi_shims/hoa_json.c)
set_target_properties(bundle_bundlemanager PROPERTIES
    OUTPUT_NAME "bundle_bundlemanager"
    LINK_FLAGS "-Wl,-soname,libbundle_bundlemanager.so"
)
target_include_directories(bundle_bundlemanager PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)
target_link_directories(bundle_bundlemanager PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(bundle_bundlemanager PRIVATE arkui_android hoa_platform_bridge log)

# libnet_connection.so -- @ohos:net.connection implementation.
# Replaces the ArkUI-X plugin copy (which lacked getNetCapabilitiesSync /
# hasDefaultNetSync / getConnectionPropertiesSync / getAllNetsSync etc. and
# made HAPs fail with "undefined is not callable").  Reads
# network-state overrides from the DeviceInfo SHM.
add_library(net_connection SHARED src/main/cpp/napi_shims/napi_net_connection.c)
set_target_properties(net_connection PROPERTIES
    OUTPUT_NAME "net_connection"
    LINK_FLAGS "-Wl,-soname,libnet_connection.so"
)
target_include_directories(net_connection PRIVATE
    ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims
    ${CMAKE_SOURCE_DIR}/src/main/cpp
)
target_link_directories(net_connection PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
target_link_libraries(net_connection PRIVATE arkui_android log)

# libhoa_platform_bridge.so — JNI JSON RPC + event bus & shared JSON parser for NAPI shims
add_library(hoa_platform_bridge SHARED
    src/main/cpp/napi_shims/hoa_platform_bridge.c
    src/main/cpp/napi_shims/hoa_json.c
)
set_target_properties(hoa_platform_bridge PROPERTIES
    OUTPUT_NAME "hoa_platform_bridge"
    LINK_FLAGS "-Wl,-soname,libhoa_platform_bridge.so"
)
target_include_directories(hoa_platform_bridge PRIVATE ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims)
target_link_libraries(hoa_platform_bridge PRIVATE log)

function(add_hoa_bridge_napi_shim target_name output_name src_file mod_define)
    add_library(${target_name} SHARED ${src_file})
    if(NOT "${mod_define}" STREQUAL "")
        target_compile_definitions(${target_name} PRIVATE ${mod_define}=1)
    endif()
    set_target_properties(${target_name} PROPERTIES
        OUTPUT_NAME "${output_name}"
        LINK_FLAGS "-Wl,-soname,lib${output_name}.so"
    )
    target_include_directories(${target_name} PRIVATE ${CMAKE_SOURCE_DIR}/src/main/cpp/napi_shims)
    target_link_directories(${target_name} PRIVATE ${CMAKE_SOURCE_DIR}/src/main/jniLibs/${ANDROID_ABI})
    target_link_libraries(${target_name} PRIVATE arkui_android hoa_platform_bridge log)
endfunction()

add_hoa_bridge_napi_shim(multimedia_avsession multimedia_avsession src/main/cpp/napi_shims/napi_avsession.c "")
add_hoa_bridge_napi_shim(resourceschedule_backgroundtaskmanager resourceschedule_backgroundtaskmanager src/main/cpp/napi_shims/napi_background_task.c "")
add_hoa_bridge_napi_shim(resourceschedule_workscheduler resourceschedule_workscheduler src/main/cpp/napi_shims/napi_work_scheduler.c "")
add_hoa_bridge_napi_shim(fileshare fileshare src/main/cpp/napi_shims/napi_fileshare.c "")
add_hoa_bridge_napi_shim(arkui_uimaterial arkui_uimaterial src/main/cpp/napi_shims/napi_ui_material.c "")
add_hoa_bridge_napi_shim(ai_nlp_textprocessing ai_nlp_textprocessing src/main/cpp/napi_shims/napi_text_processing.c "")
add_hoa_bridge_napi_shim(faultlogger faultlogger src/main/cpp/napi_shims/napi_fault_logger.c "")
add_hoa_bridge_napi_shim(security_asset security_asset src/main/cpp/napi_shims/napi_security_asset.c "")
add_hoa_bridge_napi_shim(file_fileuri file_fileuri src/main/cpp/napi_shims/napi_file_uri.c "")
add_hoa_bridge_napi_shim(app_form_formbindingdata app_form_formbindingdata src/main/cpp/napi_shims/napi_form_shims.c HOA_MOD_FORM_BINDING_DATA)
add_hoa_bridge_napi_shim(app_form_formprovider app_form_formprovider src/main/cpp/napi_shims/napi_form_shims.c HOA_MOD_FORM_PROVIDER)
