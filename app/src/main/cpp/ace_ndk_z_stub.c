/*
 * libace_ndk.z.so stub for HOA.
 *
 * OHOS HAP native .so files (e.g. XComponent users) link against
 * libace_ndk.z.so via DT_NEEDED. This stub re-exports OH_NativeXComponent_*
 * symbols from libarkui_android.so, which already exports them
 * (OH_NativeXComponent_GetXComponentId, OH_NativeXComponent_GetXComponentSize,
 * OH_NativeXComponent_RegisterCallback, etc.).
 *
 * The stub has SONAME "libace_ndk.z.so" (matching the OHOS name) and
 * DT_NEEDED "libarkui_android.so", so the dynamic linker transitively
 * resolves all NativeXComponent symbols through the stub.
 *
 * Build:
 *   NDK clang -shared -fPIC -o libace_ndk.z.so ace_ndk_z_stub.c \
 *     -Wl,-soname,libace_ndk.z.so -L<jniLibs> -larkui_android -nostartfiles -nostdlib
 */
/* empty — all symbols inherited from libarkui_android.so via DT_NEEDED */
