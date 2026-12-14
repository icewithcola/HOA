/*
 * native_buffer_stub.c -- OHOS libnative_buffer.so C NDK bridge for Android.
 *
 * Uses real Android AHardwareBuffer backing (resolved dynamically via dlsym
 * from libandroid.so for API 26+) so GLES/EGL (eglGetNativeClientBufferANDROID
 * / EGL_NATIVE_BUFFER_ANDROID) can share buffers zero-copy with the GPU.
 * Automatically falls back to aligned CPU heap memory when AHardwareBuffer is
 * unavailable (host builds, unsupported pixel formats, or allocation failure).
 *
 * Matches OHOS graphic_surface/interfaces/inner_api/surface/native_buffer.h.
 */

#define _POSIX_C_SOURCE 200809L

#include <dlfcn.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA.NativeBuffer"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#endif

#include "native_window_internal.h"

/* -------------------------------------------------------------------------
 * ABI-stable Android AHardwareBuffer declarations for dlsym (API 26+)
 * ------------------------------------------------------------------------- */

typedef struct HoaAHardwareBuffer HoaAHardwareBuffer;

typedef struct HoaAHardwareBuffer_Desc {
    uint32_t width;
    uint32_t height;
    uint32_t layers;
    uint32_t format;
    uint64_t usage;
    uint32_t stride;
    uint32_t rfu0;
    uint64_t rfu1;
} HoaAHardwareBuffer_Desc;

typedef struct HoaAHardwareBuffer_Plane {
    void *data;
    uint32_t pixelStride;
    uint32_t rowStride;
} HoaAHardwareBuffer_Plane;

typedef struct HoaAHardwareBuffer_Planes {
    uint32_t planeCount;
    HoaAHardwareBuffer_Plane planes[4];
} HoaAHardwareBuffer_Planes;

/* Android AHardwareBuffer_UsageFlags (stable NDK ABI) */
#define HOA_AHB_USAGE_CPU_READ_NEVER    0ULL
#define HOA_AHB_USAGE_CPU_READ_RARELY   2ULL
#define HOA_AHB_USAGE_CPU_READ_OFTEN    3ULL
#define HOA_AHB_USAGE_CPU_READ_MASK     0xFULL
#define HOA_AHB_USAGE_CPU_WRITE_NEVER   (0ULL << 4)
#define HOA_AHB_USAGE_CPU_WRITE_RARELY  (2ULL << 4)
#define HOA_AHB_USAGE_CPU_WRITE_OFTEN   (3ULL << 4)
#define HOA_AHB_USAGE_CPU_WRITE_MASK    (0xFULL << 4)
#define HOA_AHB_USAGE_GPU_SAMPLED_IMAGE (1ULL << 8)
#define HOA_AHB_USAGE_GPU_FRAMEBUFFER   (1ULL << 9)

typedef int (*pfn_ahb_allocate)(const HoaAHardwareBuffer_Desc *desc, HoaAHardwareBuffer **outBuffer);
typedef void (*pfn_ahb_acquire)(HoaAHardwareBuffer *buffer);
typedef void (*pfn_ahb_release)(HoaAHardwareBuffer *buffer);
typedef void (*pfn_ahb_describe)(const HoaAHardwareBuffer *buffer, HoaAHardwareBuffer_Desc *outDesc);
typedef int (*pfn_ahb_lock)(HoaAHardwareBuffer *buffer, uint64_t usage, int32_t fence,
                            const ARect *rect, void **outVirtualAddress);
typedef int (*pfn_ahb_lock_planes)(HoaAHardwareBuffer *buffer, uint64_t usage, int32_t fence,
                                   const ARect *rect, HoaAHardwareBuffer_Planes *outPlanes);
typedef int (*pfn_ahb_unlock)(HoaAHardwareBuffer *buffer, int32_t *fence);
typedef int (*pfn_ahb_is_supported)(const HoaAHardwareBuffer_Desc *desc);
typedef int (*pfn_ahb_send_handle)(const HoaAHardwareBuffer *buffer, int socketFd);
typedef int (*pfn_ahb_recv_handle)(int socketFd, HoaAHardwareBuffer **outBuffer);
typedef int (*pfn_ahb_get_id)(const HoaAHardwareBuffer *buffer, uint64_t *outId);

typedef struct HoaAhbOps {
    pfn_ahb_allocate allocate;
    pfn_ahb_acquire acquire;
    pfn_ahb_release release;
    pfn_ahb_describe describe;
    pfn_ahb_lock lock;
    pfn_ahb_lock_planes lockPlanes;
    pfn_ahb_unlock unlock;
    pfn_ahb_is_supported isSupported;
    pfn_ahb_send_handle sendHandleToUnixSocket;
    pfn_ahb_recv_handle recvHandleFromUnixSocket;
    pfn_ahb_get_id getId;
} HoaAhbOps;

static pthread_once_t g_ahb_once = PTHREAD_ONCE_INIT;
static HoaAhbOps g_ahb_ops;
static bool g_ahb_ready = false;

static void init_ahb_ops_once(void)
{
#ifdef __ANDROID__
    void *handle = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!handle) {
        handle = RTLD_DEFAULT;
    }
    g_ahb_ops.allocate = (pfn_ahb_allocate)dlsym(handle, "AHardwareBuffer_allocate");
    g_ahb_ops.acquire = (pfn_ahb_acquire)dlsym(handle, "AHardwareBuffer_acquire");
    g_ahb_ops.release = (pfn_ahb_release)dlsym(handle, "AHardwareBuffer_release");
    g_ahb_ops.describe = (pfn_ahb_describe)dlsym(handle, "AHardwareBuffer_describe");
    g_ahb_ops.lock = (pfn_ahb_lock)dlsym(handle, "AHardwareBuffer_lock");
    g_ahb_ops.lockPlanes = (pfn_ahb_lock_planes)dlsym(handle, "AHardwareBuffer_lockPlanes");
    g_ahb_ops.unlock = (pfn_ahb_unlock)dlsym(handle, "AHardwareBuffer_unlock");
    g_ahb_ops.isSupported = (pfn_ahb_is_supported)dlsym(handle, "AHardwareBuffer_isSupported");
    g_ahb_ops.sendHandleToUnixSocket =
        (pfn_ahb_send_handle)dlsym(handle, "AHardwareBuffer_sendHandleToUnixSocket");
    g_ahb_ops.recvHandleFromUnixSocket =
        (pfn_ahb_recv_handle)dlsym(handle, "AHardwareBuffer_recvHandleFromUnixSocket");
    g_ahb_ops.getId = (pfn_ahb_get_id)dlsym(handle, "AHardwareBuffer_getId");

    g_ahb_ready = (g_ahb_ops.allocate != NULL &&
                   g_ahb_ops.acquire != NULL &&
                   g_ahb_ops.release != NULL &&
                   g_ahb_ops.describe != NULL &&
                   g_ahb_ops.lock != NULL &&
                   g_ahb_ops.unlock != NULL);
    LOGD("AHardwareBuffer dynamic init: ready=%d lockPlanes=%d isSupported=%d",
         g_ahb_ready ? 1 : 0,
         g_ahb_ops.lockPlanes != NULL ? 1 : 0,
         g_ahb_ops.isSupported != NULL ? 1 : 0);
#else
    g_ahb_ready = false;
#endif
}

static inline bool ahb_is_available(void)
{
    pthread_once(&g_ahb_once, init_ahb_ops_once);
    return g_ahb_ready;
}

#ifndef __ANDROID__
/* Host unit test hook to inject mock AHardwareBuffer operations. */
void hoa_native_buffer_set_ahb_ops(const HoaAhbOps *ops)
{
    pthread_once(&g_ahb_once, init_ahb_ops_once);
    if (ops != NULL) {
        g_ahb_ops = *ops;
        g_ahb_ready = (g_ahb_ops.allocate != NULL &&
                       g_ahb_ops.acquire != NULL &&
                       g_ahb_ops.release != NULL &&
                       g_ahb_ops.describe != NULL &&
                       g_ahb_ops.lock != NULL &&
                       g_ahb_ops.unlock != NULL);
    } else {
        memset(&g_ahb_ops, 0, sizeof(g_ahb_ops));
        g_ahb_ready = false;
    }
}
#endif

/* -------------------------------------------------------------------------
 * Metadata storage & NativeWindowBuffer resolver
 * ------------------------------------------------------------------------- */

#define HOA_MAX_METADATA_KEYS 4

typedef struct {
    bool valid;
    int32_t size;
    uint8_t *data;
} HoaMetadataSlot;

struct OH_NativeBuffer {
    atomic_int_fast32_t refcount;
    uint32_t seq_num;
    pthread_mutex_t lock;
    OH_NativeBuffer_Config config;
    uint64_t ahb_usage;
    HoaAHardwareBuffer *ahb;
    uint8_t *bits;
    void *external_bits;
    bool is_external;
    size_t size;
    void *mapped_addr;
    int32_t map_count;
    int32_t color_space;
    HoaMetadataSlot metadata[HOA_MAX_METADATA_KEYS];
};

static atomic_uint_fast32_t g_next_seq_num = 1;
static _Atomic(hoa_window_buffer_resolver_fn) g_wb_resolver;

void hoa_native_buffer_set_window_buffer_resolver(hoa_window_buffer_resolver_fn resolver)
{
    atomic_store_explicit(&g_wb_resolver, resolver, memory_order_release);
}

/* -------------------------------------------------------------------------
 * Format, stride, usage, and plane layout mapping
 * ------------------------------------------------------------------------- */

int32_t hoa_native_buffer_bytes_per_pixel(int32_t ohos_format)
{
    switch (ohos_format) {
        case HOA_NATIVEBUFFER_PIXEL_FMT_CLUT8:
        case HOA_NATIVEBUFFER_PIXEL_FMT_CLUT1:
        case HOA_NATIVEBUFFER_PIXEL_FMT_CLUT4:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BLOB:
        case HOA_NATIVEBUFFER_PIXEL_FMT_Y8:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_P:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_P:
            return 1;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_565:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_4444:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_4444:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_444:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_5551:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_5551:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_555:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGR_565:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_4444:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_4444:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_5551:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_5551:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YUV_422_I:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YUYV_422_PKG:
        case HOA_NATIVEBUFFER_PIXEL_FMT_UYVY_422_PKG:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YVYU_422_PKG:
        case HOA_NATIVEBUFFER_PIXEL_FMT_VYUY_422_PKG:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_P010:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RAW10:
        case HOA_NATIVEBUFFER_PIXEL_FMT_Y16:
            return 2;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_5658:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_888:
            return 3;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA16_FLOAT:
            return 8;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_8888:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_8888:
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_8888:
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_1010102:
        default:
            return 4;
    }
}

static bool is_yuv420_format(int32_t fmt)
{
    return fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010 ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_P010;
}

static bool is_yuv422_planar_or_sp(int32_t fmt)
{
    return fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_SP ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_SP ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_P ||
           fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_P;
}

int32_t hoa_native_buffer_ohos_format_to_android(int32_t ohos_format)
{
    switch (ohos_format) {
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888:
            return (int32_t)HOA_AHB_FORMAT_R8G8B8A8_UNORM;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_8888:
            return (int32_t)HOA_AHB_FORMAT_R8G8B8X8_UNORM;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_888:
            return (int32_t)HOA_AHB_FORMAT_R8G8B8_UNORM;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGB_565:
            return (int32_t)HOA_AHB_FORMAT_R5G6B5_UNORM;
        case HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_8888:
            return (int32_t)HOA_HAL_FORMAT_BGRA_8888;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA16_FLOAT:
            return (int32_t)HOA_AHB_FORMAT_R16G16B16A16_FLOAT;
        case HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_1010102:
            return (int32_t)HOA_AHB_FORMAT_R10G10B10A2_UNORM;
        case HOA_NATIVEBUFFER_PIXEL_FMT_BLOB:
            return (int32_t)HOA_AHB_FORMAT_BLOB;
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P:
            return (int32_t)HOA_AHB_FORMAT_Y8Cb8Cr8_420;
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010:
        case HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_P010:
            return (int32_t)HOA_AHB_FORMAT_YCbCr_P010;
        default:
            return 0;
    }
}

int32_t hoa_native_buffer_android_format_to_ohos(int32_t android_format)
{
    switch ((uint32_t)android_format) {
        case HOA_AHB_FORMAT_R8G8B8A8_UNORM:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888;
        case HOA_AHB_FORMAT_R8G8B8X8_UNORM:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_8888;
        case HOA_AHB_FORMAT_R8G8B8_UNORM:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGB_888;
        case HOA_AHB_FORMAT_R5G6B5_UNORM:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGB_565;
        case HOA_HAL_FORMAT_BGRA_8888:
            return HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_8888;
        case HOA_AHB_FORMAT_R16G16B16A16_FLOAT:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGBA16_FLOAT;
        case HOA_AHB_FORMAT_R10G10B10A2_UNORM:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_1010102;
        case HOA_AHB_FORMAT_BLOB:
            return HOA_NATIVEBUFFER_PIXEL_FMT_BLOB;
        case HOA_AHB_FORMAT_Y8Cb8Cr8_420:
            return HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP;
        case HOA_AHB_FORMAT_YCbCr_P010:
            return HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010;
        default:
            return HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888;
    }
}

static uint64_t map_ohos_usage_to_ahb(uint64_t ohos_usage)
{
    if (ohos_usage == 0) {
        return HOA_AHB_USAGE_CPU_READ_OFTEN |
               HOA_AHB_USAGE_CPU_WRITE_OFTEN |
               HOA_AHB_USAGE_GPU_SAMPLED_IMAGE;
    }

    uint64_t ahb = 0;
    if (ohos_usage & HOA_NATIVEBUFFER_USAGE_CPU_READ_OFTEN) {
        ahb |= HOA_AHB_USAGE_CPU_READ_OFTEN;
    } else if (ohos_usage & HOA_NATIVEBUFFER_USAGE_CPU_READ) {
        ahb |= HOA_AHB_USAGE_CPU_READ_RARELY;
    }
    if (ohos_usage & HOA_NATIVEBUFFER_USAGE_CPU_WRITE) {
        ahb |= HOA_AHB_USAGE_CPU_WRITE_OFTEN;
    }
    if (ohos_usage & HOA_NATIVEBUFFER_USAGE_HW_RENDER) {
        ahb |= HOA_AHB_USAGE_GPU_FRAMEBUFFER;
    }
    if (ohos_usage & HOA_NATIVEBUFFER_USAGE_HW_TEXTURE) {
        ahb |= HOA_AHB_USAGE_GPU_SAMPLED_IMAGE;
    }
    if ((ohos_usage & HOA_NATIVEBUFFER_USAGE_MEM_DMA) &&
        !(ahb & (HOA_AHB_USAGE_GPU_SAMPLED_IMAGE | HOA_AHB_USAGE_GPU_FRAMEBUFFER))) {
        ahb |= HOA_AHB_USAGE_GPU_SAMPLED_IMAGE;
    }
    if (ahb == 0) {
        ahb = HOA_AHB_USAGE_CPU_READ_RARELY | HOA_AHB_USAGE_CPU_WRITE_RARELY;
    }
    return ahb;
}

static uint64_t map_ahb_usage_to_ohos(uint64_t ahb_usage)
{
    uint64_t ohos = 0;
    uint64_t cpu_read = ahb_usage & HOA_AHB_USAGE_CPU_READ_MASK;
    if (cpu_read == HOA_AHB_USAGE_CPU_READ_OFTEN) {
        ohos |= HOA_NATIVEBUFFER_USAGE_CPU_READ | HOA_NATIVEBUFFER_USAGE_CPU_READ_OFTEN;
    } else if (cpu_read != 0) {
        ohos |= HOA_NATIVEBUFFER_USAGE_CPU_READ;
    }
    if ((ahb_usage & HOA_AHB_USAGE_CPU_WRITE_MASK) != 0) {
        ohos |= HOA_NATIVEBUFFER_USAGE_CPU_WRITE;
    }
    if (ahb_usage & HOA_AHB_USAGE_GPU_FRAMEBUFFER) {
        ohos |= HOA_NATIVEBUFFER_USAGE_HW_RENDER;
    }
    if (ahb_usage & HOA_AHB_USAGE_GPU_SAMPLED_IMAGE) {
        ohos |= HOA_NATIVEBUFFER_USAGE_HW_TEXTURE;
    }
    return ohos;
}

static size_t compute_plane_total_size(int32_t stride_bytes, int32_t height, int32_t format)
{
    if (stride_bytes <= 0 || height <= 0) {
        return 0;
    }
    if (format == HOA_NATIVEBUFFER_PIXEL_FMT_BLOB) {
        return (size_t)stride_bytes;
    }
    size_t rows = (size_t)height;
    if (is_yuv420_format(format)) {
        rows = (size_t)height + ((size_t)height + 1U) / 2U;
    } else if (is_yuv422_planar_or_sp(format)) {
        rows = (size_t)height * 2U;
    }
    if (rows > SIZE_MAX / (size_t)stride_bytes) {
        return 0;
    }
    return (size_t)stride_bytes * rows;
}

static uint64_t compute_lock_usage(uint64_t ahb_usage)
{
    uint64_t cpu_flags = ahb_usage & (HOA_AHB_USAGE_CPU_READ_MASK | HOA_AHB_USAGE_CPU_WRITE_MASK);
    if (cpu_flags != 0) {
        return cpu_flags;
    }
    return HOA_AHB_USAGE_CPU_READ_RARELY;
}

static bool compute_cpu_layout(
    int32_t width, int32_t height, int32_t format, uint64_t usage,
    int32_t requested_stride, int32_t *out_stride, size_t *out_size)
{
    if (width <= 0 || height <= 0) {
        return false;
    }
    int32_t bpp = hoa_native_buffer_bytes_per_pixel(format);
    if ((int64_t)width > (int64_t)INT32_MAX / bpp) {
        return false;
    }
    int64_t min_stride = (int64_t)width * (int64_t)bpp;
    int64_t align = (usage & HOA_NATIVEBUFFER_USAGE_ALIGNMENT_512) ? 512 : 8;
    int64_t stride = requested_stride;
    if (stride < min_stride) {
        stride = (min_stride + align - 1) & ~(align - 1);
    }
    if (stride <= 0 || stride > INT32_MAX) {
        return false;
    }

    size_t rows = (size_t)height;
    if (is_yuv420_format(format)) {
        rows = (size_t)height + ((size_t)height + 1U) / 2U;
    } else if (is_yuv422_planar_or_sp(format)) {
        rows = (size_t)height * 2U;
    }
    if (rows > SIZE_MAX / (size_t)stride) {
        return false;
    }
    size_t total = (size_t)stride * rows;
    if (total == 0) {
        total = 4;
    }

    *out_stride = (int32_t)stride;
    *out_size = total;
    return true;
}

static bool is_valid_ohos_format(int32_t format)
{
    return format >= HOA_NATIVEBUFFER_PIXEL_FMT_CLUT8 &&
           format <= HOA_NATIVEBUFFER_PIXEL_FMT_Y16;
}

static int wait_fence_fd(int32_t fence_fd, int timeout_ms)
{
    if (fence_fd < 0) {
        return 0;
    }
    struct pollfd pfd;
    pfd.fd = fence_fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int rc;
    do {
        rc = poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);
    return (rc >= 0) ? 0 : -1;
}

static void fill_cpu_planes(const struct OH_NativeBuffer *buffer, OH_NativeBuffer_Planes *out_planes)
{
    memset(out_planes, 0, sizeof(*out_planes));
    int32_t fmt = buffer->config.format;
    uint32_t stride = (uint32_t)buffer->config.stride;
    uint32_t height = (uint32_t)buffer->config.height;

    if (fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP ||
        fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP) {
        /* 2 planes: Y (full), interleaved UV/VU (half height, same row stride, col stride 2) */
        out_planes->planeCount = 2;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = 1;
        out_planes->planes[1].offset = (uint64_t)stride * (uint64_t)height;
        out_planes->planes[1].rowStride = stride;
        out_planes->planes[1].columnStride = 2;
    } else if (fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010 ||
               fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_P010) {
        /* 2 planes: 16-bit Y, 16-bit interleaved UV */
        out_planes->planeCount = 2;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = 2;
        out_planes->planes[1].offset = (uint64_t)stride * (uint64_t)height;
        out_planes->planes[1].rowStride = stride;
        out_planes->planes[1].columnStride = 4;
    } else if (fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P ||
               fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P) {
        /* 3 planes: Y, U/V (half width, half height), V/U */
        uint32_t uv_stride = (stride + 1U) / 2U;
        uint32_t uv_height = (height + 1U) / 2U;
        uint64_t y_size = (uint64_t)stride * (uint64_t)height;
        uint64_t u_size = (uint64_t)uv_stride * (uint64_t)uv_height;
        out_planes->planeCount = 3;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = 1;
        out_planes->planes[1].offset = y_size;
        out_planes->planes[1].rowStride = uv_stride;
        out_planes->planes[1].columnStride = 1;
        out_planes->planes[2].offset = y_size + u_size;
        out_planes->planes[2].rowStride = uv_stride;
        out_planes->planes[2].columnStride = 1;
    } else if (fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_SP ||
               fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_SP) {
        out_planes->planeCount = 2;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = 1;
        out_planes->planes[1].offset = (uint64_t)stride * (uint64_t)height;
        out_planes->planes[1].rowStride = stride;
        out_planes->planes[1].columnStride = 2;
    } else if (fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_P ||
               fmt == HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_P) {
        uint32_t uv_stride = (stride + 1U) / 2U;
        uint64_t y_size = (uint64_t)stride * (uint64_t)height;
        uint64_t u_size = (uint64_t)uv_stride * (uint64_t)height;
        out_planes->planeCount = 3;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = 1;
        out_planes->planes[1].offset = y_size;
        out_planes->planes[1].rowStride = uv_stride;
        out_planes->planes[1].columnStride = 1;
        out_planes->planes[2].offset = y_size + u_size;
        out_planes->planes[2].rowStride = uv_stride;
        out_planes->planes[2].columnStride = 1;
    } else {
        out_planes->planeCount = 1;
        out_planes->planes[0].offset = 0;
        out_planes->planes[0].rowStride = stride;
        out_planes->planes[0].columnStride = (uint32_t)hoa_native_buffer_bytes_per_pixel(fmt);
    }
}

static struct OH_NativeBuffer *alloc_buffer_struct(void)
{
    struct OH_NativeBuffer *buffer = (struct OH_NativeBuffer *)calloc(1, sizeof(*buffer));
    if (!buffer) {
        return NULL;
    }
    atomic_init(&buffer->refcount, 1);
    buffer->seq_num = (uint32_t)atomic_fetch_add_explicit(&g_next_seq_num, 1, memory_order_relaxed);
    if (buffer->seq_num == 0 || buffer->seq_num == UINT32_MAX) {
        buffer->seq_num = 1;
    }
    pthread_mutex_init(&buffer->lock, NULL);
    return buffer;
}

static void destroy_buffer_struct(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return;
    }
    if (buffer->ahb != NULL) {
        if (buffer->map_count > 0 && g_ahb_ops.unlock != NULL) {
            g_ahb_ops.unlock(buffer->ahb, NULL);
            buffer->map_count = 0;
            buffer->mapped_addr = NULL;
        }
        if (g_ahb_ops.release != NULL) {
            g_ahb_ops.release(buffer->ahb);
        }
        buffer->ahb = NULL;
    }
    if (!buffer->is_external && buffer->bits != NULL) {
        free(buffer->bits);
        buffer->bits = NULL;
    }
    buffer->external_bits = NULL;
    for (int i = 0; i < HOA_MAX_METADATA_KEYS; i++) {
        free(buffer->metadata[i].data);
        buffer->metadata[i].data = NULL;
        buffer->metadata[i].valid = false;
        buffer->metadata[i].size = 0;
    }
    pthread_mutex_destroy(&buffer->lock);
    free(buffer);
}

/* -------------------------------------------------------------------------
 * Internal interop helpers
 * ------------------------------------------------------------------------- */

void *hoa_native_buffer_get_ahb(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return NULL;
    }
    return (void *)buffer->ahb;
}

struct OH_NativeBuffer *hoa_native_buffer_from_ahb(void *ahb_ptr, int32_t ohos_format)
{
    if (!ahb_ptr || !ahb_is_available()) {
        return NULL;
    }
    HoaAHardwareBuffer *ahb = (HoaAHardwareBuffer *)ahb_ptr;
    HoaAHardwareBuffer_Desc desc;
    memset(&desc, 0, sizeof(desc));
    g_ahb_ops.describe(ahb, &desc);
    if (desc.width == 0 || desc.height == 0) {
        return NULL;
    }
    struct OH_NativeBuffer *buffer = alloc_buffer_struct();
    if (!buffer) {
        return NULL;
    }
    g_ahb_ops.acquire(ahb);
    buffer->ahb = ahb;
    buffer->ahb_usage = desc.usage;
    int32_t fmt = is_valid_ohos_format(ohos_format)
        ? ohos_format
        : hoa_native_buffer_android_format_to_ohos((int32_t)desc.format);
    int32_t bpp = hoa_native_buffer_bytes_per_pixel(fmt);
    int32_t stride_px = (desc.stride > 0) ? (int32_t)desc.stride : (int32_t)desc.width;
    int32_t stride_bytes = (desc.format == HOA_AHB_FORMAT_BLOB) ? stride_px : (stride_px * bpp);
    buffer->config.width = (int32_t)desc.width;
    buffer->config.height = (int32_t)desc.height;
    buffer->config.format = fmt;
    buffer->config.usage = (int32_t)(map_ahb_usage_to_ohos(desc.usage) & 0x7FFFFFFFULL);
    buffer->config.stride = stride_bytes;
    buffer->size = compute_plane_total_size(stride_bytes, (int32_t)desc.height, fmt);
    return buffer;
}

struct OH_NativeBuffer *hoa_native_buffer_wrap_external(
    void *bits, int32_t width, int32_t height, int32_t stride_bytes,
    int32_t format, int32_t usage)
{
    if (width <= 0 || height <= 0) {
        return NULL;
    }
    struct OH_NativeBuffer *buffer = alloc_buffer_struct();
    if (!buffer) {
        return NULL;
    }
    int32_t bpp = hoa_native_buffer_bytes_per_pixel(format);
    buffer->is_external = true;
    buffer->external_bits = bits;
    buffer->config.width = width;
    buffer->config.height = height;
    buffer->config.format = format;
    buffer->config.usage = usage;
    buffer->config.stride = (stride_bytes > 0) ? stride_bytes : (width * bpp);
    buffer->size = (size_t)buffer->config.stride * (size_t)height;
    return buffer;
}

void hoa_native_buffer_update_external_bits(
    struct OH_NativeBuffer *buffer, void *bits, int32_t width, int32_t height,
    int32_t stride_bytes)
{
    if (!buffer || !buffer->is_external) {
        return;
    }
    pthread_mutex_lock(&buffer->lock);
    buffer->external_bits = bits;
    if (width > 0) {
        buffer->config.width = width;
    }
    if (height > 0) {
        buffer->config.height = height;
    }
    if (stride_bytes > 0) {
        buffer->config.stride = stride_bytes;
    }
    buffer->size = (size_t)buffer->config.stride * (size_t)buffer->config.height;
    pthread_mutex_unlock(&buffer->lock);
}

int32_t hoa_native_buffer_send_to_socket(struct OH_NativeBuffer *buffer, int socket_fd)
{
    if (!buffer || socket_fd < 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (!buffer->ahb || !ahb_is_available() || !g_ahb_ops.sendHandleToUnixSocket) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    int rc = g_ahb_ops.sendHandleToUnixSocket(buffer->ahb, socket_fd);
    return (rc == 0) ? HOA_GSERROR_OK : HOA_SURFACE_ERROR_INTERNAL;
}

int32_t hoa_native_buffer_recv_from_socket(
    int socket_fd, int32_t ohos_format, struct OH_NativeBuffer **out_buffer)
{
    if (socket_fd < 0 || !out_buffer) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (!ahb_is_available() || !g_ahb_ops.recvHandleFromUnixSocket) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    HoaAHardwareBuffer *ahb = NULL;
    int rc = g_ahb_ops.recvHandleFromUnixSocket(socket_fd, &ahb);
    if (rc != 0 || ahb == NULL) {
        return HOA_SURFACE_ERROR_INTERNAL;
    }
    struct OH_NativeBuffer *buf = hoa_native_buffer_from_ahb(ahb, ohos_format);
    /* hoa_native_buffer_from_ahb acquired its own ref; release the recv ref. */
    g_ahb_ops.release(ahb);
    if (!buf) {
        return HOA_SURFACE_ERROR_NO_MEM;
    }
    *out_buffer = buf;
    return HOA_GSERROR_OK;
}

/* -------------------------------------------------------------------------
 * Public OH_NativeBuffer_* C NDK API
 * ------------------------------------------------------------------------- */

struct OH_NativeBuffer *OH_NativeBuffer_Alloc(const OH_NativeBuffer_Config *config)
{
    if (!config || config->width <= 0 || config->height <= 0) {
        return NULL;
    }
    struct OH_NativeBuffer *buffer = alloc_buffer_struct();
    if (!buffer) {
        return NULL;
    }
    buffer->config = *config;

    /* 1. Try real Android AHardwareBuffer allocation for zero-copy GPU interop. */
    int32_t android_fmt = hoa_native_buffer_ohos_format_to_android(config->format);
    if (android_fmt != 0 && ahb_is_available()) {
        uint64_t ahb_usage = map_ohos_usage_to_ahb((uint64_t)(uint32_t)config->usage);
        HoaAHardwareBuffer_Desc desc;
        memset(&desc, 0, sizeof(desc));
        desc.width = (uint32_t)config->width;
        desc.height = (uint32_t)config->height;
        desc.layers = 1;
        desc.format = (uint32_t)android_fmt;
        desc.usage = ahb_usage;

        /* Android BLOB requires height == 1 and width == total byte size. */
        bool ahb_desc_valid = true;
        if (desc.format == HOA_AHB_FORMAT_BLOB) {
            uint64_t blob_bytes = (uint64_t)(uint32_t)config->width * (uint64_t)(uint32_t)config->height;
            if (blob_bytes == 0 || blob_bytes > (uint64_t)INT32_MAX) {
                ahb_desc_valid = false;
            } else {
                desc.width = (uint32_t)blob_bytes;
                desc.height = 1;
            }
        }

        HoaAHardwareBuffer *ahb = NULL;
        int rc = ahb_desc_valid ? g_ahb_ops.allocate(&desc, &ahb) : -EINVAL;
        if (rc == 0 && ahb != NULL) {
            HoaAHardwareBuffer_Desc actual;
            memset(&actual, 0, sizeof(actual));
            g_ahb_ops.describe(ahb, &actual);

            int32_t bpp = hoa_native_buffer_bytes_per_pixel(config->format);
            int32_t stride_px = (actual.stride > 0) ? (int32_t)actual.stride : (int32_t)desc.width;
            int32_t stride_bytes = (desc.format == HOA_AHB_FORMAT_BLOB)
                ? stride_px
                : (stride_px * bpp);

            buffer->ahb = ahb;
            buffer->ahb_usage = ahb_usage;
            buffer->config.stride = stride_bytes;
            buffer->size = compute_plane_total_size(stride_bytes, config->height, config->format);
            return buffer;
        }
        LOGW("AHardwareBuffer_allocate(%dx%d fmt=%d->%d usage=0x%llx) failed (%d); falling back to CPU",
             config->width, config->height, config->format, android_fmt,
             (unsigned long long)ahb_usage, rc);
    }

    /* 2. Aligned CPU fallback allocation. */
    int32_t stride = 0;
    size_t total_size = 0;
    if (!compute_cpu_layout(config->width, config->height, config->format,
                            (uint64_t)(uint32_t)config->usage, config->stride,
                            &stride, &total_size)) {
        destroy_buffer_struct(buffer);
        return NULL;
    }
    buffer->config.stride = stride;
    buffer->size = total_size;
    buffer->bits = (uint8_t *)calloc(1, total_size);
    if (!buffer->bits) {
        destroy_buffer_struct(buffer);
        return NULL;
    }
    return buffer;
}

int32_t OH_NativeBuffer_Reference(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    atomic_fetch_add_explicit(&buffer->refcount, 1, memory_order_relaxed);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_Unreference(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (atomic_fetch_sub_explicit(&buffer->refcount, 1, memory_order_acq_rel) == 1) {
        destroy_buffer_struct(buffer);
    }
    return HOA_GSERROR_OK;
}

void OH_NativeBuffer_GetConfig(struct OH_NativeBuffer *buffer, OH_NativeBuffer_Config *config)
{
    if (!buffer || !config) {
        return;
    }
    pthread_mutex_lock(&buffer->lock);
    *config = buffer->config;
    pthread_mutex_unlock(&buffer->lock);
}

void OH_NativeBuffer_GetNativeBufferConfig(const struct OH_NativeBuffer *buffer, OH_NativeBuffer_Config *config)
{
    OH_NativeBuffer_GetConfig((struct OH_NativeBuffer *)buffer, config);
}

uint32_t OH_NativeBuffer_GetSeqNum(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return UINT32_MAX;
    }
    return buffer->seq_num;
}

static int32_t map_locked_internal(struct OH_NativeBuffer *buffer, int32_t fence_fd, void **virAddr)
{
    if (buffer->ahb != NULL) {
        if (buffer->map_count > 0 && buffer->mapped_addr != NULL) {
            if (fence_fd >= 0) {
                wait_fence_fd(fence_fd, 3000);
                close(fence_fd);
            }
            buffer->map_count++;
            *virAddr = buffer->mapped_addr;
            return HOA_GSERROR_OK;
        }
        /* Wait on fence_fd before locking with fence=-1 so that on any lock failure
         * fence_fd remains open for caller cleanup (per OHOS native_buffer.h contract)
         * without double-close risk from AHardwareBuffer_lock. */
        if (fence_fd >= 0 && wait_fence_fd(fence_fd, 3000) != 0) {
            return HOA_SURFACE_ERROR_INTERNAL;
        }
        void *addr = NULL;
        uint64_t lock_usage = compute_lock_usage(buffer->ahb_usage);
        int rc = g_ahb_ops.lock(buffer->ahb, lock_usage, -1, NULL, &addr);
        if (rc != 0 || addr == NULL) {
            if (rc == 0 && addr == NULL && g_ahb_ops.unlock != NULL) {
                g_ahb_ops.unlock(buffer->ahb, NULL);
            }
            LOGW("AHardwareBuffer_lock failed: rc=%d addr=%p usage=0x%llx",
                 rc, addr, (unsigned long long)lock_usage);
            return HOA_SURFACE_ERROR_INTERNAL;
        }
        if (fence_fd >= 0) {
            close(fence_fd);
        }
        buffer->mapped_addr = addr;
        buffer->map_count = 1;
        *virAddr = addr;
        return HOA_GSERROR_OK;
    }

    void *ptr = buffer->is_external ? buffer->external_bits : (void *)buffer->bits;
    if (ptr == NULL) {
        return HOA_SURFACE_ERROR_INTERNAL;
    }
    if (fence_fd >= 0) {
        if (wait_fence_fd(fence_fd, 3000) != 0) {
            return HOA_SURFACE_ERROR_INTERNAL;
        }
        close(fence_fd);
    }
    buffer->mapped_addr = ptr;
    buffer->map_count++;
    *virAddr = ptr;
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_Map(struct OH_NativeBuffer *buffer, void **virAddr)
{
    if (!buffer || !virAddr) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    int32_t rc = map_locked_internal(buffer, -1, virAddr);
    pthread_mutex_unlock(&buffer->lock);
    return rc;
}

int32_t OH_NativeBuffer_MapWaitFence(struct OH_NativeBuffer *buffer, int32_t fenceFd, void **virAddr)
{
    if (!buffer || !virAddr || fenceFd < 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    int32_t rc = map_locked_internal(buffer, fenceFd, virAddr);
    pthread_mutex_unlock(&buffer->lock);
    return rc;
}

int32_t OH_NativeBuffer_MapAndGetConfig(
    struct OH_NativeBuffer *buffer, void **virAddr, OH_NativeBuffer_Config *config)
{
    if (!buffer || !virAddr || !config) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    int32_t rc = map_locked_internal(buffer, -1, virAddr);
    if (rc == HOA_GSERROR_OK) {
        *config = buffer->config;
    }
    pthread_mutex_unlock(&buffer->lock);
    return rc;
}

int32_t OH_NativeBuffer_MapPlanes(
    struct OH_NativeBuffer *buffer, void **virAddr, OH_NativeBuffer_Planes *outPlanes)
{
    if (!buffer || !virAddr || !outPlanes) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    if (buffer->ahb != NULL && g_ahb_ops.lockPlanes != NULL && buffer->map_count == 0) {
        HoaAHardwareBuffer_Planes ahb_planes;
        memset(&ahb_planes, 0, sizeof(ahb_planes));
        uint64_t lock_usage = compute_lock_usage(buffer->ahb_usage);
        int rc = g_ahb_ops.lockPlanes(buffer->ahb, lock_usage, -1, NULL, &ahb_planes);
        if (rc == 0 && ahb_planes.planeCount > 0 && ahb_planes.planes[0].data != NULL) {
            void *base = ahb_planes.planes[0].data;
            buffer->mapped_addr = base;
            buffer->map_count = 1;
            *virAddr = base;
            memset(outPlanes, 0, sizeof(*outPlanes));
            uint32_t count = ahb_planes.planeCount < 4U ? ahb_planes.planeCount : 4U;
            outPlanes->planeCount = count;
            for (uint32_t i = 0; i < count; i++) {
                uintptr_t p = (uintptr_t)ahb_planes.planes[i].data;
                uintptr_t b = (uintptr_t)base;
                outPlanes->planes[i].offset = (p >= b) ? (uint64_t)(p - b) : 0ULL;
                outPlanes->planes[i].rowStride = ahb_planes.planes[i].rowStride;
                outPlanes->planes[i].columnStride = ahb_planes.planes[i].pixelStride;
            }
            pthread_mutex_unlock(&buffer->lock);
            return HOA_GSERROR_OK;
        }
    }

    int32_t rc = map_locked_internal(buffer, -1, virAddr);
    if (rc == HOA_GSERROR_OK) {
        fill_cpu_planes(buffer, outPlanes);
    }
    pthread_mutex_unlock(&buffer->lock);
    return rc;
}

int32_t OH_NativeBuffer_Unmap(struct OH_NativeBuffer *buffer)
{
    if (!buffer) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    int32_t ret = HOA_GSERROR_OK;
    if (buffer->map_count > 0) {
        buffer->map_count--;
        if (buffer->map_count == 0) {
            if (buffer->ahb != NULL) {
                int rc = g_ahb_ops.unlock(buffer->ahb, NULL);
                if (rc != 0) {
                    LOGW("AHardwareBuffer_unlock failed: rc=%d", rc);
                    ret = HOA_SURFACE_ERROR_INTERNAL;
                }
            }
            buffer->mapped_addr = NULL;
        }
    }
    pthread_mutex_unlock(&buffer->lock);
    return ret;
}

int32_t OH_NativeBuffer_FromNativeWindowBuffer(
    OHNativeWindowBuffer *nativeWindowBuffer, struct OH_NativeBuffer **buffer)
{
    if (!nativeWindowBuffer || !buffer) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    hoa_window_buffer_resolver_fn resolver =
        atomic_load_explicit(&g_wb_resolver, memory_order_acquire);
    if (!resolver) {
        return HOA_SURFACE_ERROR_INVALID_OP;
    }
    struct OH_NativeBuffer *nb = resolver(nativeWindowBuffer);
    if (!nb) {
        return HOA_SURFACE_ERROR_INVALID_OP;
    }
    *buffer = nb;
    return HOA_GSERROR_OK;
}

struct OH_NativeBuffer *OH_NativeBufferFromNativeWindowBuffer(OHNativeWindowBuffer *nativeWindowBuffer)
{
    struct OH_NativeBuffer *nb = NULL;
    if (OH_NativeBuffer_FromNativeWindowBuffer(nativeWindowBuffer, &nb) != HOA_GSERROR_OK) {
        return NULL;
    }
    return nb;
}

int32_t OH_NativeBuffer_SetColorSpace(struct OH_NativeBuffer *buffer, int32_t colorSpace)
{
    if (!buffer || colorSpace < 0 || colorSpace > 31) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    buffer->color_space = colorSpace;
    pthread_mutex_unlock(&buffer->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_GetColorSpace(struct OH_NativeBuffer *buffer, int32_t *colorSpace)
{
    if (!buffer || !colorSpace) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&buffer->lock);
    *colorSpace = buffer->color_space;
    pthread_mutex_unlock(&buffer->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_SetMetadataValue(
    struct OH_NativeBuffer *buffer, int32_t metadataKey, int32_t size, uint8_t *metadata)
{
    if (!buffer || !metadata || size <= 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (metadataKey < 0 || metadataKey >= HOA_MAX_METADATA_KEYS) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    uint8_t *copy = (uint8_t *)malloc((size_t)size);
    if (!copy) {
        return HOA_SURFACE_ERROR_NO_MEM;
    }
    memcpy(copy, metadata, (size_t)size);

    pthread_mutex_lock(&buffer->lock);
    free(buffer->metadata[metadataKey].data);
    buffer->metadata[metadataKey].data = copy;
    buffer->metadata[metadataKey].size = size;
    buffer->metadata[metadataKey].valid = true;
    pthread_mutex_unlock(&buffer->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_GetMetadataValue(
    struct OH_NativeBuffer *buffer, int32_t metadataKey, int32_t *size, uint8_t **metadata)
{
    if (!buffer || !size || !metadata) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (metadataKey < 0 || metadataKey >= HOA_MAX_METADATA_KEYS) {
        return HOA_SURFACE_ERROR_NOT_SUPPORT;
    }
    pthread_mutex_lock(&buffer->lock);
    HoaMetadataSlot *slot = &buffer->metadata[metadataKey];
    if (!slot->valid || !slot->data || slot->size <= 0) {
        pthread_mutex_unlock(&buffer->lock);
        return HOA_SURFACE_ERROR_BUF_STATE_INV;
    }
    uint8_t *out = (uint8_t *)malloc((size_t)slot->size);
    if (!out) {
        pthread_mutex_unlock(&buffer->lock);
        return HOA_SURFACE_ERROR_NO_MEM;
    }
    memcpy(out, slot->data, (size_t)slot->size);
    *size = slot->size;
    *metadata = out;
    pthread_mutex_unlock(&buffer->lock);
    return HOA_GSERROR_OK;
}

int32_t OH_NativeBuffer_IsSupported(OH_NativeBuffer_Config config, bool *isSupported)
{
    if (!isSupported) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    if (config.width <= 0 || config.height <= 0 || !is_valid_ohos_format(config.format)) {
        *isSupported = false;
        return HOA_GSERROR_OK;
    }
    if (config.format == HOA_NATIVEBUFFER_PIXEL_FMT_BLOB) {
        uint64_t blob_bytes = (uint64_t)(uint32_t)config.width * (uint64_t)(uint32_t)config.height;
        if (blob_bytes == 0 || blob_bytes > (uint64_t)INT32_MAX) {
            *isSupported = false;
            return HOA_GSERROR_OK;
        }
    }
    int32_t tmp_stride = 0;
    size_t tmp_size = 0;
    if (!compute_cpu_layout(
            config.width, config.height, config.format,
            (uint64_t)(uint32_t)config.usage, config.stride,
            &tmp_stride, &tmp_size)) {
        *isSupported = false;
        return HOA_GSERROR_OK;
    }

    int32_t android_fmt = hoa_native_buffer_ohos_format_to_android(config.format);
    if (android_fmt != 0 && ahb_is_available() && g_ahb_ops.isSupported != NULL) {
        HoaAHardwareBuffer_Desc desc;
        memset(&desc, 0, sizeof(desc));
        desc.width = (uint32_t)config.width;
        desc.height = (uint32_t)config.height;
        desc.layers = 1;
        desc.format = (uint32_t)android_fmt;
        desc.usage = map_ohos_usage_to_ahb((uint64_t)(uint32_t)config.usage);
        bool desc_ok = true;
        if (desc.format == HOA_AHB_FORMAT_BLOB) {
            uint64_t blob_bytes = (uint64_t)(uint32_t)config.width * (uint64_t)(uint32_t)config.height;
            if (blob_bytes == 0 || blob_bytes > (uint64_t)INT32_MAX) {
                desc_ok = false;
            } else {
                desc.width = (uint32_t)blob_bytes;
                desc.height = 1;
            }
        }
        if (desc_ok && g_ahb_ops.isSupported(&desc)) {
            *isSupported = true;
            return HOA_GSERROR_OK;
        }
    }
    *isSupported = true;
    return HOA_GSERROR_OK;
}
