/*
 * native_buffer_stub.c -- in-memory OH_NativeBuffer for HAP .so files.
 *
 * libpag.so resolves OH_NativeBuffer_Alloc / Reference / Unreference /
 * GetConfig / Map / Unmap / SetColorSpace out of libnative_buffer.so.
 * The buffer is a CPU allocation; stride defaults to width * bpp when the
 * caller leaves it at 0. OH_NativeBuffer_Config matches the 5-int32 layout
 * in graphic_surface native_buffer.h.
 */

#include <android/log.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "HOA.NativeBuffer"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

#define HOA_NATIVE_ERROR_OK 0
#define HOA_NATIVE_ERROR_INVALID_ARGUMENTS 40001000

typedef struct {
    int32_t width;
    int32_t height;
    int32_t format;
    int32_t usage;
    int32_t stride;
} OH_NativeBuffer_Config;

struct OH_NativeBuffer {
    atomic_int refcount;
    OH_NativeBuffer_Config config;
    uint8_t *bits;
    size_t size;
    int32_t color_space;
};

static int32_t bytes_per_pixel(int32_t format)
{
    switch (format) {
        case 2: return 2; /* RGB_565 */
        case 4: return 1; /* ALPHA_8 */
        case 5: return 8; /* RGBA_F16 */
        default: return 4;
    }
}

struct OH_NativeBuffer *OH_NativeBuffer_Alloc(const OH_NativeBuffer_Config *config)
{
    if (!config || config->width <= 0 || config->height <= 0) {
        return NULL;
    }
    struct OH_NativeBuffer *buffer = (struct OH_NativeBuffer *)calloc(1, sizeof(*buffer));
    if (!buffer) {
        return NULL;
    }
    buffer->config = *config;
    if (buffer->config.stride <= 0) {
        buffer->config.stride = config->width * bytes_per_pixel(config->format);
    }
    buffer->size = (size_t)buffer->config.stride * (size_t)config->height;
    if (buffer->size == 0) {
        buffer->size = 4;
    }
    buffer->bits = (uint8_t *)calloc(1, buffer->size);
    if (!buffer->bits) {
        free(buffer);
        return NULL;
    }
    atomic_init(&buffer->refcount, 1);
    return buffer;
}

int32_t OH_NativeBuffer_Reference(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_NATIVE_ERROR_INVALID_ARGUMENTS;
    }
    atomic_fetch_add(&buffer->refcount, 1);
    return HOA_NATIVE_ERROR_OK;
}

int32_t OH_NativeBuffer_Unreference(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_NATIVE_ERROR_INVALID_ARGUMENTS;
    }
    if (atomic_fetch_sub(&buffer->refcount, 1) == 1) {
        free(buffer->bits);
        buffer->bits = NULL;
        free(buffer);
    }
    return HOA_NATIVE_ERROR_OK;
}

void OH_NativeBuffer_GetConfig(struct OH_NativeBuffer *buffer, OH_NativeBuffer_Config *config)
{
    if (!buffer || !config) {
        return;
    }
    *config = buffer->config;
}

int32_t OH_NativeBuffer_Map(struct OH_NativeBuffer *buffer, void **virAddr)
{
    if (!buffer || !virAddr) {
        return HOA_NATIVE_ERROR_INVALID_ARGUMENTS;
    }
    *virAddr = buffer->bits;
    return HOA_NATIVE_ERROR_OK;
}

int32_t OH_NativeBuffer_Unmap(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_NATIVE_ERROR_INVALID_ARGUMENTS;
    }
    return HOA_NATIVE_ERROR_OK;
}

int32_t OH_NativeBuffer_SetColorSpace(struct OH_NativeBuffer *buffer, int32_t colorSpace)
{
    if (!buffer) {
        return HOA_NATIVE_ERROR_INVALID_ARGUMENTS;
    }
    buffer->color_space = colorSpace;
    return HOA_NATIVE_ERROR_OK;
}
