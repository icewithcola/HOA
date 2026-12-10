cmake_minimum_required(VERSION 3.18.1)
project("hoa_native_stubs")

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
target_link_libraries(ace_napi_z PRIVATE arkui_android)

# libhilog_ndk.z.so — OHOS hilog NDK stub
# Forwards OH_LOG_Print to Android's __android_log_print.
# SONAME must be "libhilog_ndk.z.so" to match OHOS HAP DT_NEEDED.
add_library(hilog_ndk_z SHARED src/main/cpp/hilog_stub.c)

set_target_properties(hilog_ndk_z PROPERTIES
    OUTPUT_NAME "hilog_ndk.z"
    LINK_FLAGS "-Wl,-soname,libhilog_ndk.z.so -nostartfiles"
)

target_link_libraries(hilog_ndk_z PRIVATE log)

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
target_link_libraries(ace_ndk_z PRIVATE arkui_android)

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

# libnative_buffer.so — OHOS NativeBuffer SONAME stub
# SONAME must be "libnative_buffer.so" to match OHOS HAP DT_NEEDED.
add_library(native_buffer SHARED src/main/cpp/native_buffer_stub.c)

set_target_properties(native_buffer PROPERTIES
    OUTPUT_NAME "native_buffer"
    LINK_FLAGS "-Wl,-soname,libnative_buffer.so -nostartfiles -nostdlib"
)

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

target_link_libraries(native_window PRIVATE android nativewindow log)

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