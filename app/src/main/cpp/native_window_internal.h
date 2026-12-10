/*
 * native_window_internal.h -- Internal helpers shared between
 * libnative_window.so and libnative_image.so.
 */

#ifndef HOA_NATIVE_WINDOW_INTERNAL_H
#define HOA_NATIVE_WINDOW_INTERNAL_H

#include <stdint.h>
#include <android/native_window.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct NativeWindow OHNativeWindow;

/**
 * Allocate a unique non-zero 64-bit surface ID.
 */
uint64_t hoa_native_window_alloc_surface_id(void);

/**
 * Register or update an ANativeWindow* associated with a surfaceId.
 * Acquires a reference on anw if non-NULL.
 */
void hoa_native_window_register_surface(uint64_t surface_id, ANativeWindow *anw);

/**
 * Unregister a surfaceId when its backing producer/consumer is destroyed.
 */
void hoa_native_window_unregister_surface(uint64_t surface_id);

/**
 * Create an OHNativeWindow* wrapping an optional ANativeWindow* and surfaceId.
 * Returns NULL on allocation failure.
 */
OHNativeWindow *hoa_native_window_create_with_id(ANativeWindow *anw, uint64_t surface_id);

void OH_NativeWindow_DestroyNativeWindow(OHNativeWindow *window);

#ifdef __cplusplus
}
#endif

#endif /* HOA_NATIVE_WINDOW_INTERNAL_H */
