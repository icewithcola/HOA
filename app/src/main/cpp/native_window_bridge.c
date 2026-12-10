/*
 * native_window_bridge.c -- OHOS libnative_window.so C NDK bridge for Android.
 *
 * Wraps Android ANativeWindow* (with metadata fallback for headless/unattached
 * windows) and implements OH_NativeWindow_* APIs matching OHOS
 * graphic_surface/interfaces/inner_api/surface/external_window.h.
 */

#include <android/log.h>
#include <android/native_window.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "native_window_internal.h"

#define LOG_TAG "HOA.NativeWindow"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

/* OHOS graphic_common_c.h error codes */
#define HOA_GSERROR_OK                0
#define HOA_SURFACE_ERROR_INVALID_PARAM 40001000
#define HOA_SURFACE_ERROR_NO_BUFFER   40601000
#define HOA_SURFACE_ERROR_NOT_SUPPORT 50102000

/* OHOS NativeObject magic values */
#define HOA_NATIVE_OBJECT_MAGIC_WINDOW        0x6E776E64 /* 'nwnd' */
#define HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER 0x6E776266 /* 'nwbf' */

#define HOA_MAX_APP_FRAMEWORK_LEN 64
#define HOA_MAX_SURFACE_SLOTS     256

/* NativeWindowOperation enum values from external_window.h */
enum {
    HOA_SET_BUFFER_GEOMETRY = 0,
    HOA_GET_BUFFER_GEOMETRY = 1,
    HOA_GET_FORMAT = 2,
    HOA_SET_FORMAT = 3,
    HOA_GET_USAGE = 4,
    HOA_SET_USAGE = 5,
    HOA_SET_STRIDE = 6,
    HOA_GET_STRIDE = 7,
    HOA_SET_SWAP_INTERVAL = 8,
    HOA_GET_SWAP_INTERVAL = 9,
    HOA_SET_TIMEOUT = 10,
    HOA_GET_TIMEOUT = 11,
    HOA_SET_COLOR_GAMUT = 12,
    HOA_GET_COLOR_GAMUT = 13,
    HOA_SET_TRANSFORM = 14,
    HOA_GET_TRANSFORM = 15,
    HOA_SET_UI_TIMESTAMP = 16,
    HOA_GET_BUFFERQUEUE_SIZE = 17,
    HOA_SET_SOURCE_TYPE = 18,
    HOA_GET_SOURCE_TYPE = 19,
    HOA_SET_APP_FRAMEWORK_TYPE = 20,
    HOA_GET_APP_FRAMEWORK_TYPE = 21,
    HOA_SET_HDR_WHITE_POINT_BRIGHTNESS = 22,
    HOA_SET_SDR_WHITE_POINT_BRIGHTNESS = 23,
    HOA_SET_DESIRED_PRESENT_TIMESTAMP = 24,
};

typedef struct Region {
    struct Rect {
        int32_t x;
        int32_t y;
        uint32_t w;
        uint32_t h;
    } *rects;
    int32_t rectNumber;
} Region;

struct NativeWindow {
    int32_t magic;
    atomic_int_fast32_t ref_count;
    pthread_mutex_t lock;
    ANativeWindow *anw;
    uint64_t surface_id;
    int32_t width;
    int32_t height;
    int32_t format;
    uint64_t usage;
    int32_t stride;
    int32_t swap_interval;
    int32_t timeout;
    int32_t color_gamut;
    int32_t transform;
    int64_t ui_timestamp;
    int64_t desired_present_timestamp;
    int32_t buffer_queue_size;
    int32_t source_type;
    char app_framework_type[HOA_MAX_APP_FRAMEWORK_LEN + 1];
    float hdr_white_point_brightness;
    float sdr_white_point_brightness;
    int32_t scaling_mode;
};

typedef struct OH_NativeBuffer OH_NativeBuffer;

typedef struct {
    int32_t width;
    int32_t height;
    int32_t format;
    int32_t usage;
    int32_t stride;
} OH_NativeBuffer_Config;

int32_t OH_NativeBuffer_Reference(OH_NativeBuffer *buffer);
int32_t OH_NativeBuffer_Unreference(OH_NativeBuffer *buffer);
void OH_NativeBuffer_GetConfig(OH_NativeBuffer *buffer, OH_NativeBuffer_Config *config);
int32_t OH_NativeBuffer_Map(OH_NativeBuffer *buffer, void **virAddr);

typedef struct NativeWindowBuffer {
    int32_t magic;
    atomic_int_fast32_t ref_count;
    ANativeWindow_Buffer anw_buf;
    bool locked;
    OH_NativeBuffer *native_buffer;
} OHNativeWindowBuffer;

typedef struct {
    uint64_t surface_id;
    ANativeWindow *anw;
    bool in_use;
} SurfaceSlot;

static pthread_mutex_t g_registry_lock = PTHREAD_MUTEX_INITIALIZER;
/* Start above small 32-bit IDs used by AceSurfaceView / AceSurfaceTexture. */
static atomic_uint_fast64_t g_next_surface_id = 0x100000000ULL;
static SurfaceSlot g_surface_slots[HOA_MAX_SURFACE_SLOTS];

uint64_t hoa_native_window_alloc_surface_id(void)
{
    return (uint64_t)atomic_fetch_add(&g_next_surface_id, 1);
}

void hoa_native_window_register_surface(uint64_t surface_id, ANativeWindow *anw)
{
    if (surface_id == 0) {
        return;
    }
    pthread_mutex_lock(&g_registry_lock);
    int free_idx = -1;
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id) {
            if (g_surface_slots[i].anw != NULL) {
                ANativeWindow_release(g_surface_slots[i].anw);
            }
            if (anw != NULL) {
                ANativeWindow_acquire(anw);
            }
            g_surface_slots[i].anw = anw;
            pthread_mutex_unlock(&g_registry_lock);
            return;
        }
        if (!g_surface_slots[i].in_use && free_idx < 0) {
            free_idx = i;
        }
    }
    if (free_idx >= 0) {
        g_surface_slots[free_idx].in_use = true;
        g_surface_slots[free_idx].surface_id = surface_id;
        if (anw != NULL) {
            ANativeWindow_acquire(anw);
        }
        g_surface_slots[free_idx].anw = anw;
    } else {
        LOGW("Surface registry full (%d slots); surfaceId=%llu not registered",
             HOA_MAX_SURFACE_SLOTS, (unsigned long long)surface_id);
    }
    pthread_mutex_unlock(&g_registry_lock);
}

void hoa_native_window_unregister_surface(uint64_t surface_id)
{
    if (surface_id == 0) {
        return;
    }
    pthread_mutex_lock(&g_registry_lock);
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id) {
            if (g_surface_slots[i].anw != NULL) {
                ANativeWindow_release(g_surface_slots[i].anw);
            }
            g_surface_slots[i].anw = NULL;
            g_surface_slots[i].surface_id = 0;
            g_surface_slots[i].in_use = false;
            break;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
}

static bool lookup_surface_anw(uint64_t surface_id, ANativeWindow **out_anw)
{
    if (surface_id == 0) {
        return false;
    }
    pthread_mutex_lock(&g_registry_lock);
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id) {
            ANativeWindow *anw = g_surface_slots[i].anw;
            if (anw != NULL) {
                ANativeWindow_acquire(anw);
            }
            *out_anw = anw;
            pthread_mutex_unlock(&g_registry_lock);
            return true;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
    return false;
}

OHNativeWindow *hoa_native_window_create_with_id(ANativeWindow *anw, uint64_t surface_id)
{
    OHNativeWindow *win = (OHNativeWindow *)calloc(1, sizeof(OHNativeWindow));
    if (win == NULL) {
        return NULL;
    }
    win->magic = HOA_NATIVE_OBJECT_MAGIC_WINDOW;
    atomic_init(&win->ref_count, 1);
    pthread_mutex_init(&win->lock, NULL);
    win->surface_id = (surface_id != 0) ? surface_id : hoa_native_window_alloc_surface_id();
    if (anw != NULL) {
        ANativeWindow_acquire(anw);
        win->anw = anw;
        win->width = ANativeWindow_getWidth(anw);
        win->height = ANativeWindow_getHeight(anw);
        win->format = ANativeWindow_getFormat(anw);
    } else {
        win->format = 12; /* OHOS GRAPHIC_PIXEL_FMT_RGBA_8888 */
    }
    win->timeout = 3000;
    win->swap_interval = 1;
    win->buffer_queue_size = 3;
    win->hdr_white_point_brightness = 1.0f;
    win->sdr_white_point_brightness = 1.0f;
    return win;
}

static void destroy_native_window_locked(OHNativeWindow *win)
{
    if (win == NULL) {
        return;
    }
    if (win->anw != NULL) {
        ANativeWindow_release(win->anw);
        win->anw = NULL;
    }
    win->magic = 0;
    pthread_mutex_destroy(&win->lock);
    free(win);
}

static int map_ohos_transform_to_android(int32_t ohos_transform)
{
    switch (ohos_transform) {
        case 1: return ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        case 2: return ANATIVEWINDOW_TRANSFORM_ROTATE_180;
        case 3: return ANATIVEWINDOW_TRANSFORM_ROTATE_270;
        case 4: return ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL;
        case 5: return ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL;
        default: return ANATIVEWINDOW_TRANSFORM_IDENTITY;
    }
}

OHNativeWindow *OH_NativeWindow_CreateNativeWindow(void *pSurface)
{
    ANativeWindow *anw = (ANativeWindow *)pSurface;
    uint64_t sid = hoa_native_window_alloc_surface_id();
    OHNativeWindow *win = hoa_native_window_create_with_id(anw, sid);
    if (win != NULL) {
        hoa_native_window_register_surface(sid, anw);
    }
    return win;
}

void OH_NativeWindow_DestroyNativeWindow(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return;
    }
    if (atomic_fetch_sub(&window->ref_count, 1) == 1) {
        destroy_native_window_locked(window);
    }
}

int32_t OH_NativeWindow_GetNativeObjectMagic(void *obj)
{
    if (obj == NULL) {
        return -1;
    }
    return *(const int32_t *)obj;
}

int32_t OH_NativeWindow_NativeObjectReference(void *obj)
{
    if (obj == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    int32_t magic = OH_NativeWindow_GetNativeObjectMagic(obj);
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        OHNativeWindow *win = (OHNativeWindow *)obj;
        atomic_fetch_add(&win->ref_count, 1);
        return HOA_GSERROR_OK;
    }
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)obj;
        atomic_fetch_add(&buf->ref_count, 1);
        return HOA_GSERROR_OK;
    }
    return HOA_SURFACE_ERROR_INVALID_PARAM;
}

int32_t OH_NativeWindow_NativeObjectUnreference(void *obj)
{
    if (obj == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    int32_t magic = OH_NativeWindow_GetNativeObjectMagic(obj);
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        OHNativeWindow *win = (OHNativeWindow *)obj;
        if (atomic_fetch_sub(&win->ref_count, 1) == 1) {
            destroy_native_window_locked(win);
        }
        return HOA_GSERROR_OK;
    }
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)obj;
        if (atomic_fetch_sub(&buf->ref_count, 1) == 1) {
            if (buf->native_buffer != NULL) {
                OH_NativeBuffer_Unreference(buf->native_buffer);
                buf->native_buffer = NULL;
            }
            buf->magic = 0;
            free(buf);
        }
        return HOA_GSERROR_OK;
    }
    return HOA_SURFACE_ERROR_INVALID_PARAM;
}

int32_t OH_NativeWindow_NativeWindowHandleOpt(OHNativeWindow *window, int code, ...)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }

    va_list args;
    va_start(args, code);
    pthread_mutex_lock(&window->lock);

    switch (code) {
        case HOA_SET_BUFFER_GEOMETRY: {
            int32_t width = va_arg(args, int32_t);
            int32_t height = va_arg(args, int32_t);
            window->width = width;
            window->height = height;
            if (window->anw != NULL && ((width > 0 && height > 0) || (width == 0 && height == 0))) {
                ANativeWindow_setBuffersGeometry(window->anw, width, height, 0);
            }
            break;
        }
        case HOA_GET_BUFFER_GEOMETRY: {
            /* external_window.h: [out] int32_t *height, [out] int32_t *width */
            int32_t *height = va_arg(args, int32_t *);
            int32_t *width = va_arg(args, int32_t *);
            if (window->anw != NULL && window->width <= 0 && window->height <= 0) {
                window->width = ANativeWindow_getWidth(window->anw);
                window->height = ANativeWindow_getHeight(window->anw);
            }
            if (height != NULL) {
                *height = window->height;
            }
            if (width != NULL) {
                *width = window->width;
            }
            break;
        }
        case HOA_GET_FORMAT: {
            int32_t *format = va_arg(args, int32_t *);
            if (format != NULL) {
                *format = window->format;
            }
            break;
        }
        case HOA_SET_FORMAT: {
            window->format = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_USAGE: {
            uint64_t *usage = va_arg(args, uint64_t *);
            if (usage != NULL) {
                *usage = window->usage;
            }
            break;
        }
        case HOA_SET_USAGE: {
            window->usage = va_arg(args, uint64_t);
            break;
        }
        case HOA_SET_STRIDE: {
            window->stride = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_STRIDE: {
            int32_t *stride = va_arg(args, int32_t *);
            if (stride != NULL) {
                *stride = window->stride;
            }
            break;
        }
        case HOA_SET_SWAP_INTERVAL: {
            window->swap_interval = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_SWAP_INTERVAL: {
            int32_t *interval = va_arg(args, int32_t *);
            if (interval != NULL) {
                *interval = window->swap_interval;
            }
            break;
        }
        case HOA_SET_TIMEOUT: {
            window->timeout = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_TIMEOUT: {
            int32_t *timeout = va_arg(args, int32_t *);
            if (timeout != NULL) {
                *timeout = window->timeout;
            }
            break;
        }
        case HOA_SET_COLOR_GAMUT: {
            window->color_gamut = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_COLOR_GAMUT: {
            int32_t *color_gamut = va_arg(args, int32_t *);
            if (color_gamut != NULL) {
                *color_gamut = window->color_gamut;
            }
            break;
        }
        case HOA_SET_TRANSFORM: {
            int32_t transform = va_arg(args, int32_t);
            window->transform = transform;
            if (window->anw != NULL) {
                ANativeWindow_setBuffersTransform(
                    window->anw, map_ohos_transform_to_android(transform));
            }
            break;
        }
        case HOA_GET_TRANSFORM: {
            int32_t *transform = va_arg(args, int32_t *);
            if (transform != NULL) {
                *transform = window->transform;
            }
            break;
        }
        case HOA_SET_UI_TIMESTAMP: {
            uint64_t ts = va_arg(args, uint64_t);
            window->ui_timestamp = (int64_t)ts;
            break;
        }
        case HOA_GET_BUFFERQUEUE_SIZE: {
            int32_t *size = va_arg(args, int32_t *);
            if (size != NULL) {
                *size = window->buffer_queue_size;
            }
            break;
        }
        case HOA_SET_SOURCE_TYPE: {
            window->source_type = va_arg(args, int32_t);
            break;
        }
        case HOA_GET_SOURCE_TYPE: {
            int32_t *source_type = va_arg(args, int32_t *);
            if (source_type != NULL) {
                *source_type = window->source_type;
            }
            break;
        }
        case HOA_SET_APP_FRAMEWORK_TYPE: {
            const char *fw = va_arg(args, const char *);
            if (fw != NULL) {
                strncpy(window->app_framework_type, fw, HOA_MAX_APP_FRAMEWORK_LEN);
                window->app_framework_type[HOA_MAX_APP_FRAMEWORK_LEN] = '\0';
            }
            break;
        }
        case HOA_GET_APP_FRAMEWORK_TYPE: {
            const char **fw = va_arg(args, const char **);
            if (fw != NULL) {
                *fw = window->app_framework_type;
            }
            break;
        }
        case HOA_SET_HDR_WHITE_POINT_BRIGHTNESS: {
            window->hdr_white_point_brightness = (float)va_arg(args, double);
            break;
        }
        case HOA_SET_SDR_WHITE_POINT_BRIGHTNESS: {
            window->sdr_white_point_brightness = (float)va_arg(args, double);
            break;
        }
        case HOA_SET_DESIRED_PRESENT_TIMESTAMP: {
            window->desired_present_timestamp = va_arg(args, int64_t);
            break;
        }
        default:
            LOGW("OH_NativeWindow_NativeWindowHandleOpt: unknown code %d", code);
            break;
    }

    pthread_mutex_unlock(&window->lock);
    va_end(args);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_GetSurfaceId(OHNativeWindow *window, uint64_t *surfaceId)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW || surfaceId == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    *surfaceId = window->surface_id;
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_CreateNativeWindowFromSurfaceId(uint64_t surfaceId, OHNativeWindow **window)
{
    if (window == NULL || surfaceId == 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    ANativeWindow *anw = NULL;
    bool found = lookup_surface_anw(surfaceId, &anw);
    if (!found) {
        LOGW("CreateNativeWindowFromSurfaceId: surfaceId=%llu not found in registry",
             (unsigned long long)surfaceId);
    }
    OHNativeWindow *win = hoa_native_window_create_with_id(anw, surfaceId);
    if (anw != NULL) {
        ANativeWindow_release(anw);
    }
    if (win == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    *window = win;
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowSetScalingMode(
    OHNativeWindow *window, uint32_t sequence, int32_t scalingMode)
{
    (void)sequence;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        scalingMode < 0 || scalingMode > 3) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    window->scaling_mode = scalingMode;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowSetScalingModeV2(
    OHNativeWindow *window, int32_t scalingMode)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        scalingMode < 0 || scalingMode > 4) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    window->scaling_mode = scalingMode;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowRequestBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || fenceFd == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)calloc(1, sizeof(OHNativeWindowBuffer));
    if (buf == NULL) {
        return HOA_SURFACE_ERROR_NO_BUFFER;
    }
    buf->magic = HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER;
    atomic_init(&buf->ref_count, 1);
    if (window->anw != NULL) {
        if (ANativeWindow_lock(window->anw, &buf->anw_buf, NULL) != 0) {
            free(buf);
            return HOA_SURFACE_ERROR_NO_BUFFER;
        }
        buf->locked = true;
    }
    *fenceFd = -1;
    *buffer = buf;
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowFlushBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer *buffer, int fenceFd, Region region)
{
    (void)fenceFd;
    (void)region;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (window->anw != NULL && buffer->locked) {
        ANativeWindow_unlockAndPost(window->anw);
        buffer->locked = false;
    }
    OH_NativeWindow_NativeObjectUnreference(buffer);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowAbortBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer *buffer)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (window->anw != NULL && buffer->locked) {
        ANativeWindow_unlockAndPost(window->anw);
        buffer->locked = false;
    }
    OH_NativeWindow_NativeObjectUnreference(buffer);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_CleanCache(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

OHNativeWindowBuffer *OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(OH_NativeBuffer *nativeBuffer)
{
    if (nativeBuffer == NULL) {
        return NULL;
    }
    if (OH_NativeBuffer_Reference(nativeBuffer) != HOA_GSERROR_OK) {
        return NULL;
    }
    OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)calloc(1, sizeof(*buf));
    if (buf == NULL) {
        OH_NativeBuffer_Unreference(nativeBuffer);
        return NULL;
    }
    buf->magic = HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER;
    atomic_init(&buf->ref_count, 1);
    buf->native_buffer = nativeBuffer;

    OH_NativeBuffer_Config config;
    memset(&config, 0, sizeof(config));
    OH_NativeBuffer_GetConfig(nativeBuffer, &config);
    buf->anw_buf.width = config.width;
    buf->anw_buf.height = config.height;
    buf->anw_buf.stride = config.stride;
    buf->anw_buf.format = config.format;

    void *bits = NULL;
    if (OH_NativeBuffer_Map(nativeBuffer, &bits) == HOA_GSERROR_OK) {
        buf->anw_buf.bits = bits;
    }
    return buf;
}

void OH_NativeWindow_DestroyNativeWindowBuffer(OHNativeWindowBuffer *buffer)
{
    if (buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return;
    }
    OH_NativeWindow_NativeObjectUnreference(buffer);
}

int32_t OH_NativeWindow_PreAllocBuffers(OHNativeWindow *window, uint32_t allocBufferCnt)
{
    (void)allocBufferCnt;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (window->anw != NULL) {
        ANativeWindow_tryAllocateBuffers(window->anw);
    }
    return HOA_GSERROR_OK;
}
