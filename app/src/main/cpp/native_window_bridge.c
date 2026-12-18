/*
 * native_window_bridge.c -- OHOS libnative_window.so C NDK bridge for Android.
 *
 * Wraps Android ANativeWindow* (with software OH_NativeBuffer fallback for
 * headless/unattached windows) and implements OH_NativeWindow_* APIs matching
 * OHOS graphic_surface/interfaces/inner_api/surface/external_window.h.
 *
 * Key optimizations:
 *  - Caches applied geometry/format/transform/dataspace to eliminate redundant
 *    ANativeWindow_setBuffers* Binder/BufferQueue calls on hot paths.
 *  - Recycles OHNativeWindowBuffer descriptors (and headless pixel buffers)
 *    via a per-window pool to avoid per-frame heap allocations.
 *  - Properly waits on and closes fenceFd in FlushBuffer to prevent FD leaks.
 *  - Lazy CPU mapping for NativeWindowBuffer created from OH_NativeBuffer so
 *    AHardwareBuffer-backed buffers remain zero-copy GPU-ready until CPU access.
 */

#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/data_space.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <jni.h>
#define LOG_TAG "HOA.NativeWindow"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) ((void)0)
#endif

#include "native_window_internal.h"

/* Android ADataSpace constants (stable NDK ABI, API 28+) */
#define HOA_ADATASPACE_UNKNOWN           0
#define HOA_ADATASPACE_SRGB              142671872
#define HOA_ADATASPACE_DISPLAY_P3        143261696
#define HOA_ADATASPACE_BT709             281083904
#define HOA_ADATASPACE_BT601_625         281149440
#define HOA_ADATASPACE_BT2020            147193856
#define HOA_ADATASPACE_BT2020_PQ         163971072
#define HOA_ADATASPACE_BT2020_HLG        168165376
#define HOA_ADATASPACE_ADOBE_RGB         151715840

/* OHOS NativeObject magic values */
#define HOA_NATIVE_OBJECT_MAGIC_WINDOW        0x6E776E64 /* 'nwnd' */
#define HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER 0x6E776266 /* 'nwbf' */

#define HOA_MAX_APP_FRAMEWORK_LEN  64
#define HOA_MAX_SURFACE_SLOTS      256
#define HOA_WINDOW_BUFFER_POOL_CAP 4
#define HOA_WINDOW_MAX_METADATA_KEYS 4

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

typedef struct {
    int32_t key;
    float value;
} OHHDRMetaData;

typedef struct OHExtDataHandle {
    int32_t fd;
    uint32_t reserveInts;
    int32_t reserve[0];
} OHExtDataHandle;

/* -------------------------------------------------------------------------
 * ANativeWindow platform abstraction (direct NDK on Android, mockable on host)
 * ------------------------------------------------------------------------- */

#ifdef __ANDROID__
static inline void anw_acquire(ANativeWindow *w) { ANativeWindow_acquire(w); }
static inline void anw_release(ANativeWindow *w) { ANativeWindow_release(w); }
static inline int32_t anw_get_width(ANativeWindow *w) { return ANativeWindow_getWidth(w); }
static inline int32_t anw_get_height(ANativeWindow *w) { return ANativeWindow_getHeight(w); }
static inline int32_t anw_get_format(ANativeWindow *w) { return ANativeWindow_getFormat(w); }
static inline int32_t anw_set_geometry(ANativeWindow *w, int32_t width, int32_t height, int32_t fmt)
{
    return ANativeWindow_setBuffersGeometry(w, width, height, fmt);
}
static inline int32_t anw_set_transform(ANativeWindow *w, int32_t transform)
{
    return ANativeWindow_setBuffersTransform(w, transform);
}
static inline int32_t anw_set_dataspace(ANativeWindow *w, int32_t dataspace)
{
    return ANativeWindow_setBuffersDataSpace(w, dataspace);
}
static inline int32_t anw_lock(ANativeWindow *w, ANativeWindow_Buffer *buf, ARect *bounds)
{
    return ANativeWindow_lock(w, buf, bounds);
}
static inline int32_t anw_unlock_and_post(ANativeWindow *w)
{
    return ANativeWindow_unlockAndPost(w);
}
static inline void anw_try_allocate(ANativeWindow *w)
{
    ANativeWindow_tryAllocateBuffers(w);
}
#else
typedef struct HoaAnwOps {
    void (*acquire)(ANativeWindow *w);
    void (*release)(ANativeWindow *w);
    int32_t (*getWidth)(ANativeWindow *w);
    int32_t (*getHeight)(ANativeWindow *w);
    int32_t (*getFormat)(ANativeWindow *w);
    int32_t (*setBuffersGeometry)(ANativeWindow *w, int32_t width, int32_t height, int32_t format);
    int32_t (*setBuffersTransform)(ANativeWindow *w, int32_t transform);
    int32_t (*setBuffersDataSpace)(ANativeWindow *w, int32_t dataspace);
    int32_t (*lock)(ANativeWindow *w, ANativeWindow_Buffer *buf, ARect *bounds);
    int32_t (*unlockAndPost)(ANativeWindow *w);
    void (*tryAllocateBuffers)(ANativeWindow *w);
} HoaAnwOps;

static HoaAnwOps g_anw_ops = {0};

void hoa_native_window_set_anw_ops(const HoaAnwOps *ops)
{
    if (ops != NULL) {
        g_anw_ops = *ops;
    } else {
        memset(&g_anw_ops, 0, sizeof(g_anw_ops));
    }
}

static inline void anw_acquire(ANativeWindow *w) { if (g_anw_ops.acquire) g_anw_ops.acquire(w); }
static inline void anw_release(ANativeWindow *w) { if (g_anw_ops.release) g_anw_ops.release(w); }
static inline int32_t anw_get_width(ANativeWindow *w) { return g_anw_ops.getWidth ? g_anw_ops.getWidth(w) : 0; }
static inline int32_t anw_get_height(ANativeWindow *w) { return g_anw_ops.getHeight ? g_anw_ops.getHeight(w) : 0; }
static inline int32_t anw_get_format(ANativeWindow *w) { return g_anw_ops.getFormat ? g_anw_ops.getFormat(w) : (int32_t)HOA_AHB_FORMAT_R8G8B8A8_UNORM; }
static inline int32_t anw_set_geometry(ANativeWindow *w, int32_t width, int32_t height, int32_t fmt)
{
    return g_anw_ops.setBuffersGeometry ? g_anw_ops.setBuffersGeometry(w, width, height, fmt) : 0;
}
static inline int32_t anw_set_transform(ANativeWindow *w, int32_t transform)
{
    return g_anw_ops.setBuffersTransform ? g_anw_ops.setBuffersTransform(w, transform) : 0;
}
static inline int32_t anw_set_dataspace(ANativeWindow *w, int32_t dataspace)
{
    return g_anw_ops.setBuffersDataSpace ? g_anw_ops.setBuffersDataSpace(w, dataspace) : 0;
}
static inline int32_t anw_lock(ANativeWindow *w, ANativeWindow_Buffer *buf, ARect *bounds)
{
    return g_anw_ops.lock ? g_anw_ops.lock(w, buf, bounds) : -1;
}
static inline int32_t anw_unlock_and_post(ANativeWindow *w)
{
    return g_anw_ops.unlockAndPost ? g_anw_ops.unlockAndPost(w) : 0;
}
static inline void anw_try_allocate(ANativeWindow *w)
{
    if (g_anw_ops.tryAllocateBuffers) g_anw_ops.tryAllocateBuffers(w);
}
#endif

/* -------------------------------------------------------------------------
 * Core structures
 * ------------------------------------------------------------------------- */

struct NativeWindowBuffer {
    int32_t magic;
    atomic_int_fast32_t ref_count;
    pthread_mutex_t lock;
    ANativeWindow_Buffer anw_buf;
    BufferHandle handle;
    bool locked;
    bool mapped_native_buffer;
    bool from_native_buffer;
    int32_t ohos_format;
    uint64_t usage;
    OH_NativeBuffer *native_buffer;
};

struct NativeWindow {
    int32_t magic;
    atomic_int_fast32_t ref_count;
    pthread_mutex_t lock;
    ANativeWindow *anw;
    uint64_t surface_id;
    bool owns_surface_slot;

    int32_t width;
    int32_t height;
    int32_t format; /* Always stored in OHOS OH_NativeBuffer_Format space */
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
    bool buffer_hold;

    /* OH_NativeBuffer_ColorSpace / OH_NativeBuffer_MetadataKey state */
    int32_t color_space;
    struct {
        uint8_t *data;
        int32_t size;
    } metadata[HOA_WINDOW_MAX_METADATA_KEYS];

    /* Cached ANativeWindow applied state to avoid redundant Binder/JNI/BufferQueue calls */
    bool geometry_applied;
    int32_t applied_width;
    int32_t applied_height;
    int32_t applied_android_format;
    bool transform_applied;
    int32_t applied_android_transform;
    bool dataspace_applied;
    int32_t applied_dataspace;

    /* Per-window recycled buffer pool + last flushed buffer for GetLastFlushedBuffer */
    OHNativeWindowBuffer *pool[HOA_WINDOW_BUFFER_POOL_CAP];
    int32_t pool_count;
    OHNativeWindowBuffer *last_flushed;
};

typedef struct {
    uint64_t surface_id;
    ANativeWindow *anw;
    hoa_surface_flush_callback_fn flush_cb;
    void *flush_user_data;
    bool in_use;
} SurfaceSlot;

static pthread_mutex_t g_registry_lock = PTHREAD_MUTEX_INITIALIZER;
/* Start above small 32-bit IDs used by AceSurfaceView / AceSurfaceTexture. */
static atomic_uint_fast64_t g_next_surface_id = 0x100000000ULL;
static atomic_int_fast32_t g_flush_cb_count = 0;
static SurfaceSlot g_surface_slots[HOA_MAX_SURFACE_SLOTS];

/* -------------------------------------------------------------------------
 * OH_NativeBuffer <-> OHNativeWindowBuffer interop resolver
 * ------------------------------------------------------------------------- */

static OH_NativeBuffer *resolve_window_buffer_to_native_buffer(void *nwb_ptr)
{
    if (nwb_ptr == NULL) {
        return NULL;
    }
    OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)nwb_ptr;
    if (buf->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return NULL;
    }
    pthread_mutex_lock(&buf->lock);
    if (buf->native_buffer == NULL && buf->anw_buf.width > 0 && buf->anw_buf.height > 0) {
        int32_t fmt = (buf->ohos_format > 0)
            ? buf->ohos_format
            : hoa_native_buffer_android_format_to_ohos(buf->anw_buf.format);
        int32_t bpp = hoa_native_buffer_bytes_per_pixel(fmt);
        int32_t stride_bytes = (buf->handle.stride > 0)
            ? buf->handle.stride
            : (buf->anw_buf.stride > 0 ? buf->anw_buf.stride * bpp : buf->anw_buf.width * bpp);
        buf->native_buffer = hoa_native_buffer_wrap_external(
            buf->anw_buf.bits, buf->anw_buf.width, buf->anw_buf.height,
            stride_bytes, fmt, (int32_t)(buf->usage & 0x7FFFFFFFULL));
    }
    OH_NativeBuffer *result = buf->native_buffer;
    pthread_mutex_unlock(&buf->lock);
    return result;
}

static pthread_once_t g_resolver_once = PTHREAD_ONCE_INIT;

static void register_resolver_once(void)
{
    hoa_native_buffer_set_window_buffer_resolver(resolve_window_buffer_to_native_buffer);
}

__attribute__((constructor))
static void native_window_bridge_init(void)
{
    pthread_once(&g_resolver_once, register_resolver_once);
}

/* -------------------------------------------------------------------------
 * Mapping helpers: transform, color gamut, fence wait, buffer destruction
 * ------------------------------------------------------------------------- */

static int32_t map_ohos_transform_to_android(int32_t ohos_transform)
{
    switch (ohos_transform) {
        case HOA_TRANSFORM_ROTATE_90:
            return ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        case HOA_TRANSFORM_ROTATE_180:
            return ANATIVEWINDOW_TRANSFORM_ROTATE_180;
        case HOA_TRANSFORM_ROTATE_270:
            return ANATIVEWINDOW_TRANSFORM_ROTATE_270;
        case HOA_TRANSFORM_FLIP_H:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL;
        case HOA_TRANSFORM_FLIP_V:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL;
        case HOA_TRANSFORM_FLIP_H_ROT90:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL | ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        case HOA_TRANSFORM_FLIP_V_ROT90:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL | ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        case HOA_TRANSFORM_FLIP_H_ROT180:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL;
        case HOA_TRANSFORM_FLIP_V_ROT180:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL;
        case HOA_TRANSFORM_FLIP_H_ROT270:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL | ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        case HOA_TRANSFORM_FLIP_V_ROT270:
            return ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL | ANATIVEWINDOW_TRANSFORM_ROTATE_90;
        default:
            return ANATIVEWINDOW_TRANSFORM_IDENTITY;
    }
}

static int32_t map_ohos_color_gamut_to_dataspace(int32_t color_gamut)
{
    switch (color_gamut) {
        case 1:  return HOA_ADATASPACE_BT601_625;  /* NATIVEBUFFER_COLOR_GAMUT_STANDARD_BT601 */
        case 2:  return HOA_ADATASPACE_BT709;      /* NATIVEBUFFER_COLOR_GAMUT_STANDARD_BT709 */
        case 3:  return HOA_ADATASPACE_DISPLAY_P3; /* NATIVEBUFFER_COLOR_GAMUT_DCI_P3 */
        case 4:  return HOA_ADATASPACE_SRGB;       /* NATIVEBUFFER_COLOR_GAMUT_SRGB */
        case 5:  return HOA_ADATASPACE_ADOBE_RGB;  /* NATIVEBUFFER_COLOR_GAMUT_ADOBE_RGB */
        case 6:  return HOA_ADATASPACE_DISPLAY_P3; /* NATIVEBUFFER_COLOR_GAMUT_DISPLAY_P3 */
        case 7:  return HOA_ADATASPACE_BT2020;     /* NATIVEBUFFER_COLOR_GAMUT_BT2020 */
        case 8:  return HOA_ADATASPACE_BT2020_PQ;  /* NATIVEBUFFER_COLOR_GAMUT_BT2100_PQ */
        case 9:  return HOA_ADATASPACE_BT2020_HLG; /* NATIVEBUFFER_COLOR_GAMUT_BT2100_HLG */
        case 10: return HOA_ADATASPACE_BT2020;     /* NATIVEBUFFER_COLOR_GAMUT_DISPLAY_BT2020 */
        default: return HOA_ADATASPACE_UNKNOWN;
    }
}

static void wait_and_close_fence(int fence_fd, int32_t timeout_ms)
{
    if (fence_fd < 0) {
        return;
    }
    int wait_ms = (timeout_ms > 0 && timeout_ms <= 3000) ? timeout_ms : 1000;
    struct pollfd pfd;
    pfd.fd = fence_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int rc;
    do {
        rc = poll(&pfd, 1, wait_ms);
    } while (rc < 0 && errno == EINTR);
    close(fence_fd);
}

static void populate_buffer_handle(OHNativeWindowBuffer *buf)
{
    int32_t fmt = (buf->ohos_format > 0)
        ? buf->ohos_format
        : hoa_native_buffer_android_format_to_ohos(buf->anw_buf.format);
    int32_t bpp = hoa_native_buffer_bytes_per_pixel(fmt);
    int32_t stride_bytes = 0;
    if (buf->from_native_buffer && buf->native_buffer != NULL) {
        OH_NativeBuffer_Config cfg;
        memset(&cfg, 0, sizeof(cfg));
        OH_NativeBuffer_GetConfig(buf->native_buffer, &cfg);
        stride_bytes = cfg.stride;
    } else if (buf->anw_buf.stride > 0) {
        stride_bytes = buf->anw_buf.stride * bpp;
    } else if (buf->anw_buf.width > 0) {
        stride_bytes = buf->anw_buf.width * bpp;
    }

    buf->handle.fd = -1;
    buf->handle.width = buf->anw_buf.width;
    buf->handle.height = buf->anw_buf.height;
    buf->handle.stride = stride_bytes;
    buf->handle.size = (stride_bytes > 0 && buf->anw_buf.height > 0 &&
                        (int64_t)stride_bytes * (int64_t)buf->anw_buf.height <= (int64_t)INT32_MAX)
        ? (stride_bytes * buf->anw_buf.height)
        : 0;
    buf->handle.format = fmt;
    buf->handle.usage = buf->usage;
    buf->handle.virAddr = buf->anw_buf.bits;
    buf->handle.phyAddr = 0;
    buf->handle.reserveFds = 0;
    buf->handle.reserveInts = 0;
}

static void destroy_window_buffer_now(OHNativeWindowBuffer *buf)
{
    if (buf == NULL) {
        return;
    }
    if (buf->native_buffer != NULL) {
        if (buf->mapped_native_buffer) {
            OH_NativeBuffer_Unmap(buf->native_buffer);
            buf->mapped_native_buffer = false;
        }
        OH_NativeBuffer_Unreference(buf->native_buffer);
        buf->native_buffer = NULL;
    }
    buf->magic = 0;
    pthread_mutex_destroy(&buf->lock);
    free(buf);
}

static void recycle_or_unref_buffer_locked(OHNativeWindow *window, OHNativeWindowBuffer *buf)
{
    if (buf == NULL) {
        return;
    }
    /* Fast path: if this is the final reference and pool has space, recycle the descriptor
     * without heap free/calloc churn on the per-frame Request/Flush hot path. */
    if (!buf->from_native_buffer &&
        window->pool_count < HOA_WINDOW_BUFFER_POOL_CAP &&
        atomic_load_explicit(&buf->ref_count, memory_order_acquire) == 1) {
        /* Keep headless CPU OH_NativeBuffer only if dimensions/format match current window;
         * clear ANativeWindow external wrapper bits since window is now unlocked. */
        if (buf->native_buffer != NULL) {
            if (window->anw != NULL) {
                hoa_native_buffer_update_external_bits(buf->native_buffer, NULL, 0, 0, 0);
            } else {
                OH_NativeBuffer_Config cfg;
                memset(&cfg, 0, sizeof(cfg));
                OH_NativeBuffer_GetConfig(buf->native_buffer, &cfg);
                if (cfg.width != window->width || cfg.height != window->height ||
                    cfg.format != window->format) {
                    if (buf->mapped_native_buffer) {
                        OH_NativeBuffer_Unmap(buf->native_buffer);
                        buf->mapped_native_buffer = false;
                    }
                    OH_NativeBuffer_Unreference(buf->native_buffer);
                    buf->native_buffer = NULL;
                }
            }
        }
        buf->locked = false;
        buf->anw_buf.bits = NULL;
        buf->handle.virAddr = NULL;
        window->pool[window->pool_count++] = buf;
        return;
    }
    OH_NativeWindow_NativeObjectUnreference(buf);
}

/* -------------------------------------------------------------------------
 * SurfaceId registry (shared with libnative_image.so)
 * ------------------------------------------------------------------------- */

uint64_t hoa_native_window_alloc_surface_id(void)
{
    return (uint64_t)atomic_fetch_add_explicit(&g_next_surface_id, 1, memory_order_relaxed);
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
            if (g_surface_slots[i].anw != anw) {
                if (g_surface_slots[i].anw != NULL) {
                    anw_release(g_surface_slots[i].anw);
                }
                if (anw != NULL) {
                    anw_acquire(anw);
                }
                g_surface_slots[i].anw = anw;
            }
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
        g_surface_slots[free_idx].flush_cb = NULL;
        g_surface_slots[free_idx].flush_user_data = NULL;
        if (anw != NULL) {
            anw_acquire(anw);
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
            if (g_surface_slots[i].flush_cb != NULL) {
                atomic_fetch_sub_explicit(&g_flush_cb_count, 1, memory_order_relaxed);
                g_surface_slots[i].flush_cb = NULL;
                g_surface_slots[i].flush_user_data = NULL;
            }
            if (g_surface_slots[i].anw != NULL) {
                anw_release(g_surface_slots[i].anw);
            }
            g_surface_slots[i].anw = NULL;
            g_surface_slots[i].surface_id = 0;
            g_surface_slots[i].in_use = false;
            break;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
}

void hoa_native_window_register_flush_callback(
    uint64_t surface_id, hoa_surface_flush_callback_fn cb, void *user_data)
{
    if (surface_id == 0 || cb == NULL) {
        return;
    }
    pthread_mutex_lock(&g_registry_lock);
    int free_idx = -1;
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id) {
            if (g_surface_slots[i].flush_cb == NULL) {
                atomic_fetch_add_explicit(&g_flush_cb_count, 1, memory_order_release);
            }
            g_surface_slots[i].flush_cb = cb;
            g_surface_slots[i].flush_user_data = user_data;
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
        g_surface_slots[free_idx].anw = NULL;
        g_surface_slots[free_idx].flush_cb = cb;
        g_surface_slots[free_idx].flush_user_data = user_data;
        atomic_fetch_add_explicit(&g_flush_cb_count, 1, memory_order_release);
    }
    pthread_mutex_unlock(&g_registry_lock);
}

void hoa_native_window_unregister_flush_callback(uint64_t surface_id)
{
    if (surface_id == 0) {
        return;
    }
    pthread_mutex_lock(&g_registry_lock);
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id) {
            if (g_surface_slots[i].flush_cb != NULL) {
                g_surface_slots[i].flush_cb = NULL;
                g_surface_slots[i].flush_user_data = NULL;
                atomic_fetch_sub_explicit(&g_flush_cb_count, 1, memory_order_relaxed);
            }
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
                anw_acquire(anw);
            }
            *out_anw = anw;
            pthread_mutex_unlock(&g_registry_lock);
            return true;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
    return false;
}

static bool lookup_flush_callback(
    uint64_t surface_id, hoa_surface_flush_callback_fn *out_cb, void **out_user_data)
{
    if (surface_id == 0 || atomic_load_explicit(&g_flush_cb_count, memory_order_acquire) <= 0) {
        return false;
    }
    pthread_mutex_lock(&g_registry_lock);
    for (int i = 0; i < HOA_MAX_SURFACE_SLOTS; i++) {
        if (g_surface_slots[i].in_use && g_surface_slots[i].surface_id == surface_id &&
            g_surface_slots[i].flush_cb != NULL) {
            *out_cb = g_surface_slots[i].flush_cb;
            *out_user_data = g_surface_slots[i].flush_user_data;
            pthread_mutex_unlock(&g_registry_lock);
            return true;
        }
    }
    pthread_mutex_unlock(&g_registry_lock);
    return false;
}

/* -------------------------------------------------------------------------
 * Window lifecycle
 * ------------------------------------------------------------------------- */

OHNativeWindow *hoa_native_window_create_with_id(ANativeWindow *anw, uint64_t surface_id)
{
    pthread_once(&g_resolver_once, register_resolver_once);

    OHNativeWindow *win = (OHNativeWindow *)calloc(1, sizeof(OHNativeWindow));
    if (win == NULL) {
        return NULL;
    }
    win->magic = HOA_NATIVE_OBJECT_MAGIC_WINDOW;
    atomic_init(&win->ref_count, 1);
    pthread_mutex_init(&win->lock, NULL);
    win->surface_id = (surface_id != 0) ? surface_id : hoa_native_window_alloc_surface_id();
    if (anw != NULL) {
        anw_acquire(anw);
        win->anw = anw;
        win->width = anw_get_width(anw);
        win->height = anw_get_height(anw);
        int32_t android_fmt = anw_get_format(anw);
        win->format = hoa_native_buffer_android_format_to_ohos(android_fmt);
        win->applied_width = win->width;
        win->applied_height = win->height;
        win->applied_android_format = android_fmt;
        win->geometry_applied = (win->width > 0 && win->height > 0);
    } else {
        win->format = HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888;
    }
    win->timeout = 3000;
    win->swap_interval = 1;
    win->buffer_queue_size = 3;
    win->hdr_white_point_brightness = 1.0f;
    win->sdr_white_point_brightness = 1.0f;
    return win;
}

ANativeWindow *hoa_native_window_get_anw(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return NULL;
    }
    return window->anw;
}

static void destroy_native_window_now(OHNativeWindow *win)
{
    if (win == NULL) {
        return;
    }
    if (win->owns_surface_slot && win->surface_id != 0) {
        hoa_native_window_unregister_surface(win->surface_id);
        win->owns_surface_slot = false;
    }
    if (win->last_flushed != NULL) {
        OH_NativeWindow_NativeObjectUnreference(win->last_flushed);
        win->last_flushed = NULL;
    }
    for (int32_t i = 0; i < win->pool_count; i++) {
        destroy_window_buffer_now(win->pool[i]);
        win->pool[i] = NULL;
    }
    win->pool_count = 0;

    for (int32_t i = 0; i < HOA_WINDOW_MAX_METADATA_KEYS; i++) {
        free(win->metadata[i].data);
        win->metadata[i].data = NULL;
        win->metadata[i].size = 0;
    }

    if (win->anw != NULL) {
        anw_release(win->anw);
        win->anw = NULL;
    }
    win->magic = 0;
    pthread_mutex_destroy(&win->lock);
    free(win);
}

/* -------------------------------------------------------------------------
 * Public OH_NativeWindow_* C NDK API
 * ------------------------------------------------------------------------- */

OHNativeWindow *OH_NativeWindow_CreateNativeWindow(void *pSurface)
{
    ANativeWindow *anw = (ANativeWindow *)pSurface;
    uint64_t sid = hoa_native_window_alloc_surface_id();
    OHNativeWindow *win = hoa_native_window_create_with_id(anw, sid);
    if (win != NULL) {
        hoa_native_window_register_surface(sid, anw);
        win->owns_surface_slot = true;
    }
    return win;
}

void OH_NativeWindow_DestroyNativeWindow(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return;
    }
    if (atomic_fetch_sub_explicit(&window->ref_count, 1, memory_order_acq_rel) == 1) {
        destroy_native_window_now(window);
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
        atomic_fetch_add_explicit(&win->ref_count, 1, memory_order_relaxed);
        return HOA_GSERROR_OK;
    }
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)obj;
        atomic_fetch_add_explicit(&buf->ref_count, 1, memory_order_relaxed);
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
        if (atomic_fetch_sub_explicit(&win->ref_count, 1, memory_order_acq_rel) == 1) {
            destroy_native_window_now(win);
        }
        return HOA_GSERROR_OK;
    }
    if (magic == HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        OHNativeWindowBuffer *buf = (OHNativeWindowBuffer *)obj;
        if (atomic_fetch_sub_explicit(&buf->ref_count, 1, memory_order_acq_rel) == 1) {
            destroy_window_buffer_now(buf);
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

    int32_t ret = HOA_GSERROR_OK;
    va_list args;
    va_start(args, code);
    pthread_mutex_lock(&window->lock);

    switch (code) {
        case HOA_SET_BUFFER_GEOMETRY: {
            int32_t width = va_arg(args, int32_t);
            int32_t height = va_arg(args, int32_t);
            if (width < 0 || height < 0 || ((width == 0) != (height == 0))) {
                ret = HOA_SURFACE_ERROR_INVALID_PARAM;
                break;
            }
            window->width = width;
            window->height = height;
            if (window->anw != NULL) {
                int32_t android_fmt = hoa_native_buffer_ohos_format_to_android(window->format);
                if (!window->geometry_applied ||
                    window->applied_width != width ||
                    window->applied_height != height ||
                    (android_fmt != 0 && window->applied_android_format != android_fmt)) {
                    if (anw_set_geometry(window->anw, width, height, android_fmt) == 0) {
                        window->applied_width = width;
                        window->applied_height = height;
                        if (android_fmt != 0) {
                            window->applied_android_format = android_fmt;
                        }
                        window->geometry_applied = true;
                    }
                }
            }
            break;
        }
        case HOA_GET_BUFFER_GEOMETRY: {
            /* external_window.h: [out] int32_t *height, [out] int32_t *width */
            int32_t *height = va_arg(args, int32_t *);
            int32_t *width = va_arg(args, int32_t *);
            if (window->anw != NULL && (window->width <= 0 || window->height <= 0)) {
                window->width = anw_get_width(window->anw);
                window->height = anw_get_height(window->anw);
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
            int32_t ohos_fmt = va_arg(args, int32_t);
            window->format = ohos_fmt;
            if (window->anw != NULL) {
                int32_t android_fmt = hoa_native_buffer_ohos_format_to_android(ohos_fmt);
                if (android_fmt != 0 && android_fmt != window->applied_android_format) {
                    int32_t w = (window->width > 0 && window->height > 0) ? window->width : 0;
                    int32_t h = (window->width > 0 && window->height > 0) ? window->height : 0;
                    if (anw_set_geometry(window->anw, w, h, android_fmt) == 0) {
                        window->applied_android_format = android_fmt;
                        if (w > 0 && h > 0) {
                            window->applied_width = w;
                            window->applied_height = h;
                            window->geometry_applied = true;
                        }
                    }
                }
            }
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
                if (window->stride > 0) {
                    *stride = window->stride;
                } else if (window->width > 0) {
                    *stride = window->width * hoa_native_buffer_bytes_per_pixel(window->format);
                } else {
                    *stride = 0;
                }
            }
            break;
        }
        case HOA_SET_SWAP_INTERVAL: {
            int32_t interval = va_arg(args, int32_t);
            if (interval < 0) {
                ret = HOA_SURFACE_ERROR_INVALID_PARAM;
                break;
            }
            window->swap_interval = interval;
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
            int32_t gamut = va_arg(args, int32_t);
            window->color_gamut = gamut;
            if (window->anw != NULL) {
                int32_t ds = map_ohos_color_gamut_to_dataspace(gamut);
                if (ds != HOA_ADATASPACE_UNKNOWN &&
                    (!window->dataspace_applied || window->applied_dataspace != ds)) {
                    if (anw_set_dataspace(window->anw, ds) == 0) {
                        window->applied_dataspace = ds;
                        window->dataspace_applied = true;
                    }
                }
            }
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
                int32_t android_transform = map_ohos_transform_to_android(transform);
                if (!window->transform_applied ||
                    window->applied_android_transform != android_transform) {
                    if (anw_set_transform(window->anw, android_transform) == 0) {
                        window->applied_android_transform = android_transform;
                        window->transform_applied = true;
                    }
                }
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
            if (fw == NULL || strlen(fw) > HOA_MAX_APP_FRAMEWORK_LEN) {
                ret = HOA_SURFACE_ERROR_INVALID_PARAM;
                break;
            }
            strncpy(window->app_framework_type, fw, HOA_MAX_APP_FRAMEWORK_LEN);
            window->app_framework_type[HOA_MAX_APP_FRAMEWORK_LEN] = '\0';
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
            float brightness = (float)va_arg(args, double);
            if (brightness < 0.0f || brightness > 1.0f) {
                ret = HOA_SURFACE_ERROR_INVALID_PARAM;
                break;
            }
            window->hdr_white_point_brightness = brightness;
            break;
        }
        case HOA_SET_SDR_WHITE_POINT_BRIGHTNESS: {
            float brightness = (float)va_arg(args, double);
            if (brightness < 0.0f || brightness > 1.0f) {
                ret = HOA_SURFACE_ERROR_INVALID_PARAM;
                break;
            }
            window->sdr_white_point_brightness = brightness;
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
    return ret;
}

int32_t OH_NativeWindow_GetSurfaceId(OHNativeWindow *window, uint64_t *surfaceId)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW || surfaceId == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    /* surface_id is immutable after creation — lock-free read. */
    *surfaceId = window->surface_id;
    return HOA_GSERROR_OK;
}

/* ArkUI-X (libarkui_android.so) also exports
 * OH_NativeWindow_CreateNativeWindowFromSurfaceId; its implementation looks
 * up the native window in ArkUI-X's own SurfaceUtils registry, which is where
 * ArkUI-X registers XComponent surfaces (RenderSurfaceImpl::CreateNativeWindow
 * -> SurfaceUtils::AddNativeWindow(surfaceId_, nativeWindow_)).  HOA's
 * libnative_window.so shadows that symbol, so our small surfaceIds (0,1,...)
 * are not found in our own registry (which only holds ids we allocated
 * ourselves, >= 0x100000000).
 * Fall back to ArkUI-X's implementation for surface ids we don't know. */
typedef int32_t (*arkui_create_from_surface_id_fn)(uint64_t, OHNativeWindow **);

/* -------------------------------------------------------------------------
 * JNI bridge: ArkUI-X XComponent surfaceId -> Android ANativeWindow*
 *
 * ArkUI-X's SurfaceUtils registry stores its own C++ OHNativeWindow object,
 * not an Android ANativeWindow*.  But ArkUI-X also registers the real
 * android.view.Surface in `ohos.ace.adapter.AceSurfaceHolder`, and Android's
 * ANativeWindow_fromSurface() can convert that to an ANativeWindow*.
 * We look it up through `app.hackeris.hoa.graphics.HoaSurfaceBridge`.
 * ------------------------------------------------------------------------- */
#ifdef __ANDROID__
static _Atomic(JavaVM *) g_jvm;
static pthread_mutex_t g_jni_lock = PTHREAD_MUTEX_INITIALIZER;
static jclass g_ace_surface_holder_cls = NULL;
static jmethodID g_get_surface_mid = NULL;

static pthread_once_t g_jni_detach_once = PTHREAD_ONCE_INIT;
static pthread_key_t g_jni_detach_key;

static void jni_thread_detach_destructor(void *value)
{
    JavaVM *vm = (JavaVM *)value;
    if (vm != NULL) {
        JNIEnv *env = NULL;
        if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) {
            (*vm)->DetachCurrentThread(vm);
        }
    }
}

static void create_detach_key_once(void)
{
    pthread_key_create(&g_jni_detach_key, jni_thread_detach_destructor);
}

static JNIEnv *acquire_env(void)
{
    JavaVM *vm = atomic_load_explicit(&g_jvm, memory_order_acquire);
    if (vm == NULL) {
        return NULL;
    }
    JNIEnv *env = NULL;
    jint res = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_OK) {
        return env;
    }
    if (res == JNI_EDETACHED) {
        pthread_once(&g_jni_detach_once, create_detach_key_once);
        if ((*vm)->AttachCurrentThreadAsDaemon(vm, &env, NULL) != JNI_OK) {
            return NULL;
        }
        pthread_setspecific(g_jni_detach_key, vm);
        return env;
    }
    return NULL;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR;
    }
    /* ArkUI-X's AceSurfaceHolder maps (instanceId, surfaceId) -> android.view.Surface.
     * It lives in the app's dex, so resolve and cache the class here (JNI_OnLoad runs on
     * a Java thread with the app classloader) and later invoke the static method from
     * native threads via the cached jclass/methodID. */
    jclass local_cls = (*env)->FindClass(env, "ohos/ace/adapter/AceSurfaceHolder");
    if (local_cls != NULL) {
        jmethodID mid = (*env)->GetStaticMethodID(
            env, local_cls, "getSurface", "(IJ)Landroid/view/Surface;");
        if (mid != NULL) {
            pthread_mutex_lock(&g_jni_lock);
            g_ace_surface_holder_cls = (jclass)(*env)->NewGlobalRef(env, local_cls);
            g_get_surface_mid = mid;
            pthread_mutex_unlock(&g_jni_lock);
        } else {
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
            }
            LOGE("JNI_OnLoad: AceSurfaceHolder.getSurface missing");
        }
        (*env)->DeleteLocalRef(env, local_cls);
    } else {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        LOGW("JNI_OnLoad: AceSurfaceHolder class not found");
    }
    atomic_store_explicit(&g_jvm, vm, memory_order_release);
    return JNI_VERSION_1_6;
}

/* Returns a new ANativeWindow* reference (caller must ANativeWindow_release), or NULL. */
static ANativeWindow *anw_from_ace_surface_id(uint64_t surfaceId)
{
    pthread_mutex_lock(&g_jni_lock);
    jclass cls = g_ace_surface_holder_cls;
    jmethodID mid = g_get_surface_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (cls == NULL || mid == NULL) {
        return NULL;
    }
    JNIEnv *env = acquire_env();
    if (env == NULL) {
        return NULL;
    }
    /* The instance id is not known to native code; probe a small range of ids
     * (a HAP process runs a single ArkUI-X instance, normally instance 0..7). */
    jobject surface = NULL;
    for (int instance = 0; instance < 8 && surface == NULL; instance++) {
        surface = (*env)->CallStaticObjectMethod(
            env, cls, mid, (jint)instance, (jlong)surfaceId);
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
            surface = NULL;
            break;
        }
    }
    if (surface == NULL) {
        return NULL;
    }
    ANativeWindow *anw = ANativeWindow_fromSurface(env, surface);
    (*env)->DeleteLocalRef(env, surface);
    return anw;
}
#else
static ANativeWindow *anw_from_ace_surface_id(uint64_t surfaceId)
{
    (void)surfaceId;
    return NULL;
}
#endif

static arkui_create_from_surface_id_fn resolve_arkui_create_from_surface_id(void)
{
    static arkui_create_from_surface_id_fn fn;
    static int tried;
    if (!tried) {
        tried = 1;
        void *h = dlopen("libarkui_android.so", RTLD_NOW | RTLD_NOLOAD);
        if (!h) h = dlopen("libarkui_android.so", RTLD_NOW | RTLD_GLOBAL);
        if (h) fn = (arkui_create_from_surface_id_fn)dlsym(
            h, "OH_NativeWindow_CreateNativeWindowFromSurfaceId");
    }
    return fn;
}

int32_t OH_NativeWindow_CreateNativeWindowFromSurfaceId(uint64_t surfaceId, OHNativeWindow **window)
{
    if (window == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    ANativeWindow *anw = NULL;
    bool found = lookup_surface_anw(surfaceId, &anw);
    if (!found) {
        /* ArkUI-X XComponent surface: resolve the real Android ANativeWindow via JNI
         * (AceSurfaceHolder -> android.view.Surface -> ANativeWindow_fromSurface), then
         * wrap it in a HOA OHNativeWindow so every OH_NativeWindow_* API works and
         * media decoders can extract the ANativeWindow* (extract_anw). */
        anw = anw_from_ace_surface_id(surfaceId);
        if (anw != NULL) {
            LOGW("CreateNativeWindowFromSurfaceId: surfaceId=%llu resolved to ANativeWindow %p",
                 (unsigned long long)surfaceId, (void *)anw);
            OHNativeWindow *win_jni = hoa_native_window_create_with_id(anw, surfaceId);
            anw_release(anw);
            if (win_jni != NULL) {
                *window = win_jni;
                return HOA_GSERROR_OK;
            }
            return HOA_SURFACE_ERROR_NO_MEM;
        }
        /* Fall back to ArkUI-X's own registry (returns an ArkUI-X OHNativeWindow object). */
        arkui_create_from_surface_id_fn arkui_fn = resolve_arkui_create_from_surface_id();
        if (arkui_fn) {
            OHNativeWindow *ark_win = NULL;
            int32_t rc = arkui_fn(surfaceId, &ark_win);
            if (rc == 0 && ark_win != NULL) {
                LOGW("CreateNativeWindowFromSurfaceId: surfaceId=%llu resolved by ArkUI-X %p",
                     (unsigned long long)surfaceId, (void *)ark_win);
                *window = ark_win;
                return HOA_GSERROR_OK;
            }
        }
        LOGW("CreateNativeWindowFromSurfaceId: surfaceId=%llu not found in registry",
             (unsigned long long)surfaceId);
    }
    OHNativeWindow *win = hoa_native_window_create_with_id(anw, surfaceId);
    if (anw != NULL) {
        anw_release(anw);
    }
    if (win == NULL) {
        return HOA_SURFACE_ERROR_NO_MEM;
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

void OH_NativeWindow_SetBufferHold(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return;
    }
    pthread_mutex_lock(&window->lock);
    window->buffer_hold = true;
    pthread_mutex_unlock(&window->lock);
}

int32_t OH_NativeWindow_NativeWindowSetMetaData(
    OHNativeWindow *window, uint32_t sequence, int32_t size, const OHHDRMetaData *metaData)
{
    (void)sequence;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        size <= 0 || metaData == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowSetMetaDataSet(
    OHNativeWindow *window, uint32_t sequence, int32_t key, int32_t size, const uint8_t *metaData)
{
    (void)sequence;
    (void)key;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        size <= 0 || metaData == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowSetTunnelHandle(
    OHNativeWindow *window, const OHExtDataHandle *handle)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW || handle == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowAttachBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer *buffer)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowDetachBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer *buffer)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_GSERROR_OK;
}

BufferHandle *OH_NativeWindow_GetBufferHandleFromNative(OHNativeWindowBuffer *buffer)
{
    if (buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        return NULL;
    }
    pthread_mutex_lock(&buffer->lock);
    if (buffer->from_native_buffer && buffer->native_buffer != NULL &&
        !buffer->mapped_native_buffer && buffer->handle.virAddr == NULL) {
        void *bits = NULL;
        if (OH_NativeBuffer_Map(buffer->native_buffer, &bits) == HOA_GSERROR_OK) {
            buffer->mapped_native_buffer = true;
            buffer->anw_buf.bits = bits;
            buffer->handle.virAddr = bits;
        }
    }
    pthread_mutex_unlock(&buffer->lock);
    return &buffer->handle;
}

int32_t OH_NativeWindow_NativeWindowRequestBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || fenceFd == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&window->lock);
    OHNativeWindowBuffer *buf = NULL;
    if (window->pool_count > 0) {
        buf = window->pool[--window->pool_count];
        window->pool[window->pool_count] = NULL;
    }
    ANativeWindow *anw = window->anw;
    int32_t win_w = window->width;
    int32_t win_h = window->height;
    int32_t win_fmt = window->format;
    uint64_t win_usage = window->usage;
    int32_t win_stride = window->stride;
    pthread_mutex_unlock(&window->lock);

    if (buf == NULL) {
        buf = (OHNativeWindowBuffer *)calloc(1, sizeof(OHNativeWindowBuffer));
        if (buf == NULL) {
            return HOA_SURFACE_ERROR_NO_BUFFER;
        }
        pthread_mutex_init(&buf->lock, NULL);
    }
    buf->magic = HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER;
    atomic_init(&buf->ref_count, 1);
    buf->ohos_format = win_fmt;
    buf->usage = win_usage;
    buf->locked = false;

    if (anw != NULL) {
        if (anw_lock(anw, &buf->anw_buf, NULL) != 0) {
            pthread_mutex_lock(&window->lock);
            recycle_or_unref_buffer_locked(window, buf);
            pthread_mutex_unlock(&window->lock);
            return HOA_SURFACE_ERROR_NO_BUFFER;
        }
        buf->locked = true;
        buf->ohos_format = hoa_native_buffer_android_format_to_ohos(buf->anw_buf.format);
        populate_buffer_handle(buf);
        if (buf->native_buffer != NULL) {
            hoa_native_buffer_update_external_bits(
                buf->native_buffer, buf->anw_buf.bits,
                buf->anw_buf.width, buf->anw_buf.height, buf->handle.stride);
        }
    } else {
        /* Headless / software window: reuse or allocate an OH_NativeBuffer backing. */
        int32_t w = (win_w > 0) ? win_w : 1;
        int32_t h = (win_h > 0) ? win_h : 1;
        if (buf->native_buffer == NULL) {
            OH_NativeBuffer_Config cfg;
            cfg.width = w;
            cfg.height = h;
            cfg.format = win_fmt;
            cfg.usage = (int32_t)(win_usage & 0x7FFFFFFFULL);
            cfg.stride = win_stride;
            buf->native_buffer = OH_NativeBuffer_Alloc(&cfg);
        }
        if (buf->native_buffer != NULL) {
            OH_NativeBuffer_Config cfg;
            memset(&cfg, 0, sizeof(cfg));
            OH_NativeBuffer_GetConfig(buf->native_buffer, &cfg);
            void *bits = NULL;
            if (!buf->mapped_native_buffer &&
                OH_NativeBuffer_Map(buf->native_buffer, &bits) == HOA_GSERROR_OK) {
                buf->mapped_native_buffer = true;
            } else if (buf->mapped_native_buffer) {
                OH_NativeBuffer_Map(buf->native_buffer, &bits);
                OH_NativeBuffer_Unmap(buf->native_buffer);
            }
            int32_t bpp = hoa_native_buffer_bytes_per_pixel(cfg.format);
            buf->anw_buf.width = cfg.width;
            buf->anw_buf.height = cfg.height;
            buf->anw_buf.stride = (bpp > 0) ? (cfg.stride / bpp) : cfg.width;
            buf->anw_buf.format = hoa_native_buffer_ohos_format_to_android(cfg.format);
            buf->anw_buf.bits = bits;
            buf->ohos_format = cfg.format;
            buf->handle.fd = -1;
            buf->handle.width = cfg.width;
            buf->handle.height = cfg.height;
            buf->handle.stride = cfg.stride;
            buf->handle.size = (cfg.stride > 0 && cfg.height > 0 &&
                                (int64_t)cfg.stride * (int64_t)cfg.height <= (int64_t)INT32_MAX)
                ? (cfg.stride * cfg.height)
                : 0;
            buf->handle.format = cfg.format;
            buf->handle.usage = win_usage;
            buf->handle.virAddr = bits;
        } else {
            buf->anw_buf.width = w;
            buf->anw_buf.height = h;
            buf->anw_buf.stride = w;
            buf->anw_buf.format = hoa_native_buffer_ohos_format_to_android(win_fmt);
            buf->anw_buf.bits = NULL;
            populate_buffer_handle(buf);
        }
    }

    *fenceFd = -1;
    *buffer = buf;
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_NativeWindowFlushBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer *buffer, int fenceFd, Region region)
{
    (void)region;
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || buffer->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW_BUFFER) {
        if (fenceFd >= 0) {
            close(fenceFd);
        }
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }

    /* Wait on and close caller-owned sync fence to avoid FD leaks. */
    int32_t timeout_ms;
    ANativeWindow *anw;
    uint64_t surface_id;
    int64_t timestamp;
    int32_t transform;

    pthread_mutex_lock(&window->lock);
    timeout_ms = window->timeout;
    anw = window->anw;
    surface_id = window->surface_id;
    timestamp = window->ui_timestamp;
    transform = window->transform;
    pthread_mutex_unlock(&window->lock);

    wait_and_close_fence(fenceFd, timeout_ms);

    if (anw != NULL && buffer->locked) {
        anw_unlock_and_post(anw);
        pthread_mutex_lock(&buffer->lock);
        buffer->locked = false;
        buffer->anw_buf.bits = NULL;
        buffer->handle.virAddr = NULL;
        if (!buffer->from_native_buffer && buffer->native_buffer != NULL) {
            hoa_native_buffer_update_external_bits(buffer->native_buffer, NULL, 0, 0, 0);
        }
        pthread_mutex_unlock(&buffer->lock);
    }

    /* Notify consumer OH_NativeImage queue if registered for this surfaceId. */
    hoa_surface_flush_callback_fn flush_cb = NULL;
    void *flush_user_data = NULL;
    if (lookup_flush_callback(surface_id, &flush_cb, &flush_user_data)) {
        flush_cb(surface_id, buffer, timestamp, transform, flush_user_data);
    }

    /* Update last_flushed_buffer (recycles previous last_flushed if unreferenced). */
    pthread_mutex_lock(&window->lock);
    OHNativeWindowBuffer *prev = window->last_flushed;
    if (prev != buffer) {
        OH_NativeWindow_NativeObjectReference(buffer);
        window->last_flushed = buffer;
        if (prev != NULL) {
            recycle_or_unref_buffer_locked(window, prev);
        }
    }
    recycle_or_unref_buffer_locked(window, buffer);
    pthread_mutex_unlock(&window->lock);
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
        /* Android public NDK ANativeWindow has no cancelBuffer; unlock to avoid wedging surface. */
        anw_unlock_and_post(window->anw);
        pthread_mutex_lock(&buffer->lock);
        buffer->locked = false;
        buffer->anw_buf.bits = NULL;
        buffer->handle.virAddr = NULL;
        if (!buffer->from_native_buffer && buffer->native_buffer != NULL) {
            hoa_native_buffer_update_external_bits(buffer->native_buffer, NULL, 0, 0, 0);
        }
        pthread_mutex_unlock(&buffer->lock);
    }
    pthread_mutex_lock(&window->lock);
    recycle_or_unref_buffer_locked(window, buffer);
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_GetLastFlushedBufferV2(
    OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd, float matrix[16])
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        buffer == NULL || fenceFd == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    OHNativeWindowBuffer *last = window->last_flushed;
    int32_t transform = window->transform;
    if (last != NULL) {
        OH_NativeWindow_NativeObjectReference(last);
    }
    pthread_mutex_unlock(&window->lock);

    if (last == NULL) {
        return HOA_SURFACE_ERROR_BUF_STATE_INV;
    }
    *buffer = last;
    *fenceFd = -1;
    if (matrix != NULL) {
        hoa_matrix4_from_ohos_transform_v2(transform, matrix);
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_GetLastFlushedBuffer(
    OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd, float matrix[16])
{
    int32_t rc = OH_NativeWindow_GetLastFlushedBufferV2(window, buffer, fenceFd, matrix);
    if (rc == HOA_GSERROR_OK && matrix != NULL) {
        /* V1 omits leading Y-flip (identity for ROTATE_NONE). */
        hoa_matrix4_toggle_flip_v(matrix, matrix);
    }
    return rc;
}

int32_t OH_NativeWindow_CleanCache(OHNativeWindow *window)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    if (window->last_flushed != NULL) {
        OH_NativeWindow_NativeObjectUnreference(window->last_flushed);
        window->last_flushed = NULL;
    }
    for (int32_t i = 0; i < window->pool_count; i++) {
        destroy_window_buffer_now(window->pool[i]);
        window->pool[i] = NULL;
    }
    window->pool_count = 0;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

OHNativeWindowBuffer *OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(
    OH_NativeBuffer *nativeBuffer)
{
    pthread_once(&g_resolver_once, register_resolver_once);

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
    pthread_mutex_init(&buf->lock, NULL);
    buf->native_buffer = nativeBuffer;
    buf->from_native_buffer = true;

    OH_NativeBuffer_Config config;
    memset(&config, 0, sizeof(config));
    OH_NativeBuffer_GetConfig(nativeBuffer, &config);

    int32_t bpp = hoa_native_buffer_bytes_per_pixel(config.format);
    buf->ohos_format = config.format;
    buf->usage = (uint64_t)(uint32_t)config.usage;
    buf->anw_buf.width = config.width;
    buf->anw_buf.height = config.height;
    buf->anw_buf.stride = (bpp > 0 && config.stride > 0) ? (config.stride / bpp) : config.width;
    buf->anw_buf.format = hoa_native_buffer_ohos_format_to_android(config.format);
    /* Do NOT eagerly OH_NativeBuffer_Map here: AHardwareBuffer-backed buffers must remain
     * unlocked for zero-copy GPU/EGL access; map lazily only on GetBufferHandleFromNative. */
    buf->anw_buf.bits = NULL;
    populate_buffer_handle(buf);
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
        anw_try_allocate(window->anw);
    }
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_SetColorSpace(OHNativeWindow *window, int32_t colorSpace)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        colorSpace < 0 || colorSpace > 31) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    window->color_space = colorSpace;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_GetColorSpace(OHNativeWindow *window, int32_t *colorSpace)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        colorSpace == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&window->lock);
    *colorSpace = window->color_space;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_SetMetadataValue(
    OHNativeWindow *window, int32_t metadataKey, int32_t size, uint8_t *metadata)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        metadata == NULL || size <= 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (metadataKey < 0 || metadataKey >= HOA_WINDOW_MAX_METADATA_KEYS) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    uint8_t *copy = (uint8_t *)malloc((size_t)size);
    if (copy == NULL) {
        return HOA_SURFACE_ERROR_NO_MEM;
    }
    memcpy(copy, metadata, (size_t)size);
    pthread_mutex_lock(&window->lock);
    free(window->metadata[metadataKey].data);
    window->metadata[metadataKey].data = copy;
    window->metadata[metadataKey].size = size;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeWindow_GetMetadataValue(
    OHNativeWindow *window, int32_t metadataKey, int32_t *size, uint8_t **metadata)
{
    if (window == NULL || window->magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW ||
        size == NULL || metadata == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (metadataKey < 0 || metadataKey >= HOA_WINDOW_MAX_METADATA_KEYS) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    pthread_mutex_lock(&window->lock);
    int32_t stored = window->metadata[metadataKey].size;
    if (stored <= 0 || window->metadata[metadataKey].data == NULL) {
        pthread_mutex_unlock(&window->lock);
        return HOA_SURFACE_ERROR_BUF_STATE_INV;
    }
    uint8_t *out = (uint8_t *)malloc((size_t)stored);
    if (out == NULL) {
        pthread_mutex_unlock(&window->lock);
        return HOA_SURFACE_ERROR_NO_MEM;
    }
    memcpy(out, window->metadata[metadataKey].data, (size_t)stored);
    *size = stored;
    *metadata = out;
    pthread_mutex_unlock(&window->lock);
    return HOA_GSERROR_OK;
}
