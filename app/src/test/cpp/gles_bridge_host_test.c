#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "native_window_internal.h"

/* -------------------------------------------------------------------------
 * Extra public & test-hook declarations from the 3 C translation units
 * ------------------------------------------------------------------------- */

/* native_buffer_stub.c */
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

typedef struct HoaAhbOps {
    int (*allocate)(const HoaAHardwareBuffer_Desc *desc, HoaAHardwareBuffer **outBuffer);
    void (*acquire)(HoaAHardwareBuffer *buffer);
    void (*release)(HoaAHardwareBuffer *buffer);
    void (*describe)(const HoaAHardwareBuffer *buffer, HoaAHardwareBuffer_Desc *outDesc);
    int (*lock)(HoaAHardwareBuffer *buffer, uint64_t usage, int32_t fence,
                const ARect *rect, void **outVirtualAddress);
    int (*lockPlanes)(HoaAHardwareBuffer *buffer, uint64_t usage, int32_t fence,
                      const ARect *rect, HoaAHardwareBuffer_Planes *outPlanes);
    int (*unlock)(HoaAHardwareBuffer *buffer, int32_t *fence);
    int (*isSupported)(const HoaAHardwareBuffer_Desc *desc);
    int (*sendHandleToUnixSocket)(const HoaAHardwareBuffer *buffer, int socketFd);
    int (*recvHandleFromUnixSocket)(int socketFd, HoaAHardwareBuffer **outBuffer);
    int (*getId)(const HoaAHardwareBuffer *buffer, uint64_t *outId);
} HoaAhbOps;

void hoa_native_buffer_set_ahb_ops(const HoaAhbOps *ops);
int32_t OH_NativeBuffer_MapWaitFence(OH_NativeBuffer *buffer, int32_t fenceFd, void **virAddr);
int32_t OH_NativeBuffer_MapAndGetConfig(OH_NativeBuffer *buffer, void **virAddr, OH_NativeBuffer_Config *config);
int32_t OH_NativeBuffer_MapPlanes(OH_NativeBuffer *buffer, void **virAddr, OH_NativeBuffer_Planes *outPlanes);
int32_t OH_NativeBuffer_FromNativeWindowBuffer(OHNativeWindowBuffer *nwb, OH_NativeBuffer **buffer);
int32_t OH_NativeBuffer_SetColorSpace(OH_NativeBuffer *buffer, int32_t colorSpace);
int32_t OH_NativeBuffer_GetColorSpace(OH_NativeBuffer *buffer, int32_t *colorSpace);
int32_t OH_NativeBuffer_SetMetadataValue(OH_NativeBuffer *buffer, int32_t key, int32_t size, uint8_t *metadata);
int32_t OH_NativeBuffer_GetMetadataValue(OH_NativeBuffer *buffer, int32_t key, int32_t *size, uint8_t **metadata);
int32_t OH_NativeBuffer_IsSupported(OH_NativeBuffer_Config config, bool *isSupported);
int32_t hoa_native_buffer_send_to_socket(OH_NativeBuffer *buffer, int socket_fd);
int32_t hoa_native_buffer_recv_from_socket(int socket_fd, int32_t ohos_format, OH_NativeBuffer **out_buffer);

/* native_window_bridge.c */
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

typedef struct Region {
    struct Rect {
        int32_t x;
        int32_t y;
        uint32_t w;
        uint32_t h;
    } *rects;
    int32_t rectNumber;
} Region;

void hoa_native_window_set_anw_ops(const HoaAnwOps *ops);
OHNativeWindow *OH_NativeWindow_CreateNativeWindow(void *pSurface);
int32_t OH_NativeWindow_GetNativeObjectMagic(void *obj);
int32_t OH_NativeWindow_NativeWindowHandleOpt(OHNativeWindow *window, int code, ...);
int32_t OH_NativeWindow_GetSurfaceId(OHNativeWindow *window, uint64_t *surfaceId);
int32_t OH_NativeWindow_CreateNativeWindowFromSurfaceId(uint64_t surfaceId, OHNativeWindow **window);
int32_t OH_NativeWindow_NativeWindowRequestBuffer(OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd);
int32_t OH_NativeWindow_NativeWindowFlushBuffer(OHNativeWindow *window, OHNativeWindowBuffer *buffer, int fenceFd, Region region);
int32_t OH_NativeWindow_NativeWindowAbortBuffer(OHNativeWindow *window, OHNativeWindowBuffer *buffer);
int32_t OH_NativeWindow_GetLastFlushedBuffer(OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd, float matrix[16]);
int32_t OH_NativeWindow_GetLastFlushedBufferV2(OHNativeWindow *window, OHNativeWindowBuffer **buffer, int *fenceFd, float matrix[16]);
BufferHandle *OH_NativeWindow_GetBufferHandleFromNative(OHNativeWindowBuffer *buffer);
OHNativeWindowBuffer *OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(OH_NativeBuffer *nativeBuffer);
void OH_NativeWindow_DestroyNativeWindowBuffer(OHNativeWindowBuffer *buffer);
int32_t OH_NativeWindow_PreAllocBuffers(OHNativeWindow *window, uint32_t allocBufferCnt);

/* native_image_bridge.c */
typedef struct OH_NativeImage OH_NativeImage;
typedef struct ASurfaceTexture ASurfaceTexture;
typedef void (*OH_OnFrameAvailable)(void *context);
typedef struct OH_OnFrameAvailableListener {
    void *context;
    OH_OnFrameAvailable onFrameAvailable;
} OH_OnFrameAvailableListener;

typedef struct HoaSurfaceTextureOps {
    void (*release)(ASurfaceTexture *st);
    ANativeWindow *(*acquireANativeWindow)(ASurfaceTexture *st);
    int (*attachToGLContext)(ASurfaceTexture *st, uint32_t texName);
    int (*detachFromGLContext)(ASurfaceTexture *st);
    int (*updateTexImage)(ASurfaceTexture *st);
    int64_t (*getTimestamp)(ASurfaceTexture *st);
    void (*getTransformMatrix)(ASurfaceTexture *st, float mtx[16]);
    void *(*getCurrentEGLContext)(void);
} HoaSurfaceTextureOps;

OH_NativeBuffer *hoa_native_buffer_from_ahb(void *ahb_ptr, int32_t ohos_format);

void hoa_native_image_set_st_ops(const HoaSurfaceTextureOps *ops);
void hoa_native_image_attach_mock_st(OH_NativeImage *image, ASurfaceTexture *st, bool initially_attached);
OH_NativeImage *OH_NativeImage_Create(uint32_t textureId, uint32_t textureTarget);
OH_NativeImage *OH_NativeImage_CreateWithSingleBufferMode(uint32_t textureId, uint32_t textureTarget, bool singleBufferMode);
OH_NativeImage *OH_ConsumerSurface_Create(void);
OH_NativeImage *OH_ConsumerSurface_CreateWithSingleBufferMode(bool singleBufferMode);
OHNativeWindow *OH_NativeImage_AcquireNativeWindow(OH_NativeImage *image);
int32_t OH_NativeImage_AttachContext(OH_NativeImage *image, uint32_t textureId);
int32_t OH_NativeImage_DetachContext(OH_NativeImage *image);
int32_t OH_NativeImage_UpdateSurfaceImage(OH_NativeImage *image);
int64_t OH_NativeImage_GetTimestamp(OH_NativeImage *image);
int32_t OH_NativeImage_GetTransformMatrix(OH_NativeImage *image, float matrix[16]);
int32_t OH_NativeImage_GetTransformMatrixV2(OH_NativeImage *image, float matrix[16]);
int32_t OH_NativeImage_GetBufferMatrix(OH_NativeImage *image, float matrix[16]);
int32_t OH_NativeImage_GetSurfaceId(OH_NativeImage *image, uint64_t *surfaceId);
int32_t OH_NativeImage_SetOnFrameAvailableListener(OH_NativeImage *image, OH_OnFrameAvailableListener listener);
int32_t OH_NativeImage_UnsetOnFrameAvailableListener(OH_NativeImage *image);
int32_t OH_NativeImage_AcquireNativeWindowBuffer(OH_NativeImage *image, OHNativeWindowBuffer **nwb, int *fenceFd);
int32_t OH_NativeImage_AcquireLatestNativeWindowBuffer(OH_NativeImage *image, OHNativeWindowBuffer **nwb, int *fenceFd);
int32_t OH_NativeImage_ReleaseNativeWindowBuffer(OH_NativeImage *image, OHNativeWindowBuffer *nwb, int fenceFd);
int32_t OH_NativeImage_SetDropBufferMode(OH_NativeImage *image, bool isOpen);
int32_t OH_NativeImage_ReleaseTextImage(OH_NativeImage *image);
int32_t OH_NativeImage_GetColorSpace(OH_NativeImage *image, int32_t *colorSpace);
int32_t OH_NativeImage_IsReleased(OH_NativeImage *image, bool *isReleased);
int32_t OH_NativeImage_Release(OH_NativeImage *image);
void OH_NativeImage_Destroy(OH_NativeImage **image);

/* -------------------------------------------------------------------------
 * Helpers
 * ------------------------------------------------------------------------- */

static bool mat4_eq(const float a[16], const float b[16])
{
    for (int i = 0; i < 16; i++) {
        if (fabsf(a[i] - b[i]) > 1e-5f) {
            return false;
        }
    }
    return true;
}

static int make_signaled_fence_fd(void)
{
    int fds[2];
    assert(pipe(fds) == 0);
    uint8_t byte = 1;
    assert(write(fds[1], &byte, 1) == 1);
    close(fds[1]);
    return fds[0];
}

/* -------------------------------------------------------------------------
 * 1. Mock AHardwareBuffer implementation for testing zero-copy GPU path
 * ------------------------------------------------------------------------- */

struct HoaAHardwareBuffer {
    int refcount;
    HoaAHardwareBuffer_Desc desc;
    uint8_t *data;
    int lock_count;
};

static int g_ahb_alloc_calls = 0;
static int g_ahb_release_calls = 0;
static int g_ahb_lock_calls = 0;
static int g_ahb_unlock_calls = 0;
static int g_ahb_lock_planes_calls = 0;
static bool g_ahb_fail_bgra = false;
static bool g_ahb_fail_lock = false;
static HoaAHardwareBuffer *g_ahb_socket_slot = NULL;

static int mock_ahb_allocate(const HoaAHardwareBuffer_Desc *desc, HoaAHardwareBuffer **outBuffer)
{
    g_ahb_alloc_calls++;
    if (g_ahb_fail_bgra && desc->format == HOA_HAL_FORMAT_BGRA_8888) {
        return -EINVAL;
    }
    HoaAHardwareBuffer *buf = (HoaAHardwareBuffer *)calloc(1, sizeof(*buf));
    assert(buf != NULL);
    buf->refcount = 1;
    buf->desc = *desc;
    /* Simulate 64-pixel hardware stride alignment. */
    buf->desc.stride = (desc->width + 63U) & ~63U;
    size_t sz = (size_t)buf->desc.stride * (size_t)desc->height * 8U;
    if (sz < 256) sz = 256;
    buf->data = (uint8_t *)calloc(1, sz);
    assert(buf->data != NULL);
    *outBuffer = buf;
    return 0;
}

static void mock_ahb_acquire(HoaAHardwareBuffer *buf) { buf->refcount++; }

static void mock_ahb_release(HoaAHardwareBuffer *buf)
{
    g_ahb_release_calls++;
    if (--buf->refcount == 0) {
        assert(buf->lock_count == 0);
        free(buf->data);
        free(buf);
    }
}

static void mock_ahb_describe(const HoaAHardwareBuffer *buf, HoaAHardwareBuffer_Desc *outDesc)
{
    *outDesc = buf->desc;
}

static int mock_ahb_lock(HoaAHardwareBuffer *buf, uint64_t usage, int32_t fence,
                         const ARect *rect, void **outVirtualAddress)
{
    (void)usage;
    (void)rect;
    g_ahb_lock_calls++;
    if (fence >= 0) {
        close(fence);
    }
    if (g_ahb_fail_lock) {
        return -EINVAL;
    }
    buf->lock_count++;
    *outVirtualAddress = buf->data;
    return 0;
}

static int mock_ahb_lock_planes(HoaAHardwareBuffer *buf, uint64_t usage, int32_t fence,
                                const ARect *rect, HoaAHardwareBuffer_Planes *outPlanes)
{
    (void)usage;
    (void)rect;
    g_ahb_lock_planes_calls++;
    if (fence >= 0) {
        close(fence);
    }
    buf->lock_count++;
    memset(outPlanes, 0, sizeof(*outPlanes));
    if (buf->desc.format == HOA_AHB_FORMAT_Y8Cb8Cr8_420) {
        outPlanes->planeCount = 3;
        outPlanes->planes[0].data = buf->data;
        outPlanes->planes[0].rowStride = buf->desc.stride;
        outPlanes->planes[0].pixelStride = 1;
        outPlanes->planes[1].data = buf->data + (size_t)buf->desc.stride * buf->desc.height;
        outPlanes->planes[1].rowStride = buf->desc.stride;
        outPlanes->planes[1].pixelStride = 2;
        outPlanes->planes[2].data = buf->data + (size_t)buf->desc.stride * buf->desc.height + 1;
        outPlanes->planes[2].rowStride = buf->desc.stride;
        outPlanes->planes[2].pixelStride = 2;
    } else {
        outPlanes->planeCount = 1;
        outPlanes->planes[0].data = buf->data;
        outPlanes->planes[0].rowStride = buf->desc.stride * 4U;
        outPlanes->planes[0].pixelStride = 4;
    }
    return 0;
}

static int mock_ahb_unlock(HoaAHardwareBuffer *buf, int32_t *fence)
{
    g_ahb_unlock_calls++;
    assert(buf->lock_count > 0);
    buf->lock_count--;
    if (fence != NULL) *fence = -1;
    return 0;
}

static int mock_ahb_is_supported(const HoaAHardwareBuffer_Desc *desc)
{
    return (desc->width > 0 && desc->height > 0 && desc->format != 0) ? 1 : 0;
}

static int mock_ahb_send_socket(const HoaAHardwareBuffer *buf, int fd)
{
    (void)fd;
    g_ahb_socket_slot = (HoaAHardwareBuffer *)buf;
    mock_ahb_acquire(g_ahb_socket_slot);
    return 0;
}

static int mock_ahb_recv_socket(int fd, HoaAHardwareBuffer **out)
{
    (void)fd;
    if (!g_ahb_socket_slot) return -EINVAL;
    *out = g_ahb_socket_slot;
    g_ahb_socket_slot = NULL;
    return 0;
}

/* -------------------------------------------------------------------------
 * Test 1: OH_NativeBuffer CPU fallback + formats + planes + fence + metadata
 * ------------------------------------------------------------------------- */

static void test_native_buffer_cpu_fallback(void)
{
    hoa_native_buffer_set_ahb_ops(NULL);

    /* RGBA_8888 (format 12) */
    OH_NativeBuffer_Config cfg = {
        .width = 100, .height = 50,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888,
        .usage = (int32_t)(HOA_NATIVEBUFFER_USAGE_CPU_READ | HOA_NATIVEBUFFER_USAGE_CPU_WRITE),
        .stride = 0
    };
    OH_NativeBuffer *buf = OH_NativeBuffer_Alloc(&cfg);
    assert(buf != NULL);
    assert(hoa_native_buffer_get_ahb(buf) == NULL);

    OH_NativeBuffer_Config got;
    OH_NativeBuffer_GetConfig(buf, &got);
    assert(got.width == 100 && got.height == 50);
    assert(got.format == HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888);
    assert(got.stride == 400); /* 100 * 4, already 8-byte aligned */

    uint32_t seq1 = OH_NativeBuffer_GetSeqNum(buf);
    assert(seq1 > 0 && seq1 != UINT32_MAX);

    /* Map / MapAndGetConfig / Unmap */
    void *addr1 = NULL, *addr2 = NULL;
    assert(OH_NativeBuffer_Map(buf, &addr1) == HOA_GSERROR_OK);
    assert(addr1 != NULL);
    memset(addr1, 0xAB, 400);
    OH_NativeBuffer_Config got2;
    assert(OH_NativeBuffer_MapAndGetConfig(buf, &addr2, &got2) == HOA_GSERROR_OK);
    assert(addr2 == addr1 && got2.stride == 400);
    assert(OH_NativeBuffer_Unmap(buf) == HOA_GSERROR_OK);
    assert(OH_NativeBuffer_Unmap(buf) == HOA_GSERROR_OK);

    /* MapWaitFence: rejects fd < 0, waits and closes valid fd */
    assert(OH_NativeBuffer_MapWaitFence(buf, -1, &addr1) == HOA_SURFACE_ERROR_INVALID_PARAM);
    int fence = make_signaled_fence_fd();
    assert(OH_NativeBuffer_MapWaitFence(buf, fence, &addr1) == HOA_GSERROR_OK);
    assert(fcntl(fence, F_GETFD) == -1 && errno == EBADF);
    assert(OH_NativeBuffer_Unmap(buf) == HOA_GSERROR_OK);

    /* ColorSpace */
    int32_t cs = -1;
    assert(OH_NativeBuffer_SetColorSpace(buf, 12 /* OH_COLORSPACE_P3_FULL */) == HOA_GSERROR_OK);
    assert(OH_NativeBuffer_GetColorSpace(buf, &cs) == HOA_GSERROR_OK && cs == 12);
    assert(OH_NativeBuffer_SetColorSpace(buf, 999) == HOA_SURFACE_ERROR_INVALID_PARAM);

    /* Metadata deep copy */
    uint8_t meta_in[4] = { 1, 2, 3, 4 };
    assert(OH_NativeBuffer_SetMetadataValue(buf, 1, 4, meta_in) == HOA_GSERROR_OK);
    meta_in[0] = 0xFF;
    int32_t meta_sz = 0;
    uint8_t *meta_out = NULL;
    assert(OH_NativeBuffer_GetMetadataValue(buf, 1, &meta_sz, &meta_out) == HOA_GSERROR_OK);
    assert(meta_sz == 4 && meta_out[0] == 1 && meta_out[3] == 4);
    free(meta_out);
    assert(OH_NativeBuffer_GetMetadataValue(buf, 2, &meta_sz, &meta_out) == HOA_SURFACE_ERROR_BUF_STATE_INV);
    assert(OH_NativeBuffer_SetMetadataValue(buf, 99, 4, meta_in) == HOA_SURFACE_ERROR_NOT_SUPPORT);

    /* Refcounting */
    assert(OH_NativeBuffer_Reference(buf) == HOA_GSERROR_OK);
    assert(OH_NativeBuffer_Unreference(buf) == HOA_GSERROR_OK);
    assert(OH_NativeBuffer_Unreference(buf) == HOA_GSERROR_OK);

    /* RGBA16_FLOAT (format 39) = 8 bpp + ALIGNMENT_512 */
    OH_NativeBuffer_Config f16_cfg = {
        .width = 10, .height = 4,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_RGBA16_FLOAT,
        .usage = (int32_t)HOA_NATIVEBUFFER_USAGE_ALIGNMENT_512,
        .stride = 0
    };
    OH_NativeBuffer *f16 = OH_NativeBuffer_Alloc(&f16_cfg);
    assert(f16 != NULL);
    OH_NativeBuffer_GetConfig(f16, &got);
    assert(got.stride == 512); /* 10*8=80 rounded up to 512 */
    assert(OH_NativeBuffer_GetSeqNum(f16) > seq1);
    OH_NativeBuffer_Unreference(f16);

    /* YUV420_SP (NV12) multi-plane layout */
    OH_NativeBuffer_Config nv12_cfg = {
        .width = 64, .height = 32,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP,
        .usage = (int32_t)HOA_NATIVEBUFFER_USAGE_CPU_READ,
        .stride = 0
    };
    OH_NativeBuffer *nv12 = OH_NativeBuffer_Alloc(&nv12_cfg);
    assert(nv12 != NULL);
    OH_NativeBuffer_Planes planes;
    assert(OH_NativeBuffer_MapPlanes(nv12, &addr1, &planes) == HOA_GSERROR_OK);
    assert(planes.planeCount == 2);
    assert(planes.planes[0].offset == 0 && planes.planes[0].rowStride == 64 && planes.planes[0].columnStride == 1);
    assert(planes.planes[1].offset == 64 * 32 && planes.planes[1].rowStride == 64 && planes.planes[1].columnStride == 2);
    OH_NativeBuffer_Unmap(nv12);
    OH_NativeBuffer_Unreference(nv12);

    /* IsSupported */
    bool sup = false;
    assert(OH_NativeBuffer_IsSupported(cfg, &sup) == HOA_GSERROR_OK && sup == true);
    OH_NativeBuffer_Config bad_cfg = { .width = 0, .height = 10, .format = 12, .usage = 0, .stride = 0 };
    assert(OH_NativeBuffer_IsSupported(bad_cfg, &sup) == HOA_GSERROR_OK && sup == false);

    printf("[PASS] test_native_buffer_cpu_fallback\n");
}

/* -------------------------------------------------------------------------
 * Test 2: OH_NativeBuffer with mock AHardwareBuffer zero-copy backing
 * ------------------------------------------------------------------------- */

static void test_native_buffer_ahb_path(void)
{
    g_ahb_alloc_calls = 0;
    g_ahb_release_calls = 0;
    g_ahb_lock_calls = 0;
    g_ahb_unlock_calls = 0;
    g_ahb_lock_planes_calls = 0;
    g_ahb_fail_bgra = true;

    HoaAhbOps ops = {
        .allocate = mock_ahb_allocate,
        .acquire = mock_ahb_acquire,
        .release = mock_ahb_release,
        .describe = mock_ahb_describe,
        .lock = mock_ahb_lock,
        .lockPlanes = mock_ahb_lock_planes,
        .unlock = mock_ahb_unlock,
        .isSupported = mock_ahb_is_supported,
        .sendHandleToUnixSocket = mock_ahb_send_socket,
        .recvHandleFromUnixSocket = mock_ahb_recv_socket,
    };
    hoa_native_buffer_set_ahb_ops(&ops);

    OH_NativeBuffer_Config cfg = {
        .width = 100, .height = 40,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888,
        .usage = (int32_t)(HOA_NATIVEBUFFER_USAGE_CPU_READ_OFTEN |
                           HOA_NATIVEBUFFER_USAGE_CPU_WRITE |
                           HOA_NATIVEBUFFER_USAGE_HW_TEXTURE),
        .stride = 0
    };
    OH_NativeBuffer *buf = OH_NativeBuffer_Alloc(&cfg);
    assert(buf != NULL);
    assert(g_ahb_alloc_calls == 1);
    assert(hoa_native_buffer_get_ahb(buf) != NULL);

    /* Hardware stride: 100px aligned to 64px = 128px * 4bpp = 512 bytes! */
    OH_NativeBuffer_Config got;
    OH_NativeBuffer_GetConfig(buf, &got);
    assert(got.stride == 512);

    /* Nested Map only locks AHB once; Unmap unlocks once when map_count reaches 0. */
    void *p1 = NULL, *p2 = NULL;
    assert(OH_NativeBuffer_Map(buf, &p1) == HOA_GSERROR_OK && p1 != NULL);
    assert(OH_NativeBuffer_Map(buf, &p2) == HOA_GSERROR_OK && p2 == p1);
    assert(g_ahb_lock_calls == 1);
    assert(OH_NativeBuffer_Unmap(buf) == HOA_GSERROR_OK);
    assert(g_ahb_unlock_calls == 0);
    assert(OH_NativeBuffer_Unmap(buf) == HOA_GSERROR_OK);
    assert(g_ahb_unlock_calls == 1);

    /* Socket send/recv round-trip + reverse AHB->OHOS usage mapping */
    assert(hoa_native_buffer_send_to_socket(buf, 1) == HOA_GSERROR_OK);
    OH_NativeBuffer *recvd = NULL;
    assert(hoa_native_buffer_recv_from_socket(1, HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888, &recvd) == HOA_GSERROR_OK);
    assert(recvd != NULL && hoa_native_buffer_get_ahb(recvd) == hoa_native_buffer_get_ahb(buf));
    OH_NativeBuffer_Config recvd_cfg;
    OH_NativeBuffer_GetConfig(recvd, &recvd_cfg);
    /* Must map AHB GPU_SAMPLED_IMAGE -> OHOS HW_TEXTURE (1<<9), NOT HW_RENDER (1<<8)! */
    assert((recvd_cfg.usage & HOA_NATIVEBUFFER_USAGE_HW_TEXTURE) != 0);
    assert((recvd_cfg.usage & HOA_NATIVEBUFFER_USAGE_HW_RENDER) == 0);
    assert((recvd_cfg.usage & HOA_NATIVEBUFFER_USAGE_CPU_READ_OFTEN) != 0);
    assert((recvd_cfg.usage & HOA_NATIVEBUFFER_USAGE_CPU_WRITE) != 0);
    OH_NativeBuffer_Unreference(recvd);

    /* MapWaitFence on AHB lock failure MUST preserve caller's fenceFd (no double-close)! */
    g_ahb_fail_lock = true;
    int err_fence = make_signaled_fence_fd();
    void *bad_ptr = NULL;
    assert(OH_NativeBuffer_MapWaitFence(buf, err_fence, &bad_ptr) == HOA_SURFACE_ERROR_INTERNAL);
    assert(fcntl(err_fence, F_GETFD) != -1);
    close(err_fence);
    g_ahb_fail_lock = false;

    /* Overflow check in IsSupported (both RGBA and BLOB) */
    bool sup_ovf = true;
    OH_NativeBuffer_Config ovf_cfg = { 0x40000000, 4, HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888, 0, 0 };
    assert(OH_NativeBuffer_IsSupported(ovf_cfg, &sup_ovf) == HOA_GSERROR_OK && sup_ovf == false);
    OH_NativeBuffer_Config blob_ovf = { 0x40000000, 4, HOA_NATIVEBUFFER_PIXEL_FMT_BLOB, 0, 0 };
    assert(OH_NativeBuffer_IsSupported(blob_ovf, &sup_ovf) == HOA_GSERROR_OK && sup_ovf == false);

    /* Auto-unlock on Unreference if caller forgot to Unmap */
    assert(OH_NativeBuffer_Map(buf, &p1) == HOA_GSERROR_OK);
    assert(g_ahb_lock_calls == 3);
    OH_NativeBuffer_Unreference(buf);
    assert(g_ahb_unlock_calls == 2);

    /* AHB lockPlanes path for YUV420 */
    OH_NativeBuffer_Config yuv_cfg = {
        .width = 64, .height = 32,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP,
        .usage = (int32_t)(HOA_NATIVEBUFFER_USAGE_CPU_READ | HOA_NATIVEBUFFER_USAGE_HW_TEXTURE),
        .stride = 0
    };
    OH_NativeBuffer *yuv = OH_NativeBuffer_Alloc(&yuv_cfg);
    assert(yuv != NULL && hoa_native_buffer_get_ahb(yuv) != NULL);
    OH_NativeBuffer_Planes planes;
    assert(OH_NativeBuffer_MapPlanes(yuv, &p1, &planes) == HOA_GSERROR_OK);
    assert(g_ahb_lock_planes_calls == 1);
    assert(planes.planeCount == 3);
    assert(planes.planes[0].offset == 0);
    assert(planes.planes[1].offset == 64 * 32 && planes.planes[1].columnStride == 2);
    OH_NativeBuffer_Unmap(yuv);
    OH_NativeBuffer_Unreference(yuv);

    /* Automatic CPU fallback when AHB rejects BGRA_8888 */
    OH_NativeBuffer_Config bgra_cfg = {
        .width = 32, .height = 16,
        .format = HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_8888,
        .usage = (int32_t)HOA_NATIVEBUFFER_USAGE_CPU_WRITE,
        .stride = 0
    };
    OH_NativeBuffer *bgra = OH_NativeBuffer_Alloc(&bgra_cfg);
    assert(bgra != NULL);
    assert(hoa_native_buffer_get_ahb(bgra) == NULL); /* Fell back cleanly to CPU */
    assert(OH_NativeBuffer_Map(bgra, &p1) == HOA_GSERROR_OK && p1 != NULL);
    OH_NativeBuffer_Unmap(bgra);
    OH_NativeBuffer_Unreference(bgra);

    hoa_native_buffer_set_ahb_ops(NULL);
    printf("[PASS] test_native_buffer_ahb_path\n");
}

/* -------------------------------------------------------------------------
 * 2. Mock ANativeWindow for testing handle-opt caching, pool, fences, interop
 * ------------------------------------------------------------------------- */

struct ANativeWindow {
    int refcount;
    int32_t width;
    int32_t height;
    int32_t format;
    int32_t transform;
    int32_t dataspace;
    int set_geom_calls;
    int set_transform_calls;
    int set_dataspace_calls;
    int lock_calls;
    int unlock_calls;
    int prealloc_calls;
    uint8_t pixels[64 * 64 * 4];
};

static void mock_anw_acquire(ANativeWindow *w) { w->refcount++; }
static void mock_anw_release(ANativeWindow *w) { w->refcount--; }
static int32_t mock_anw_get_width(ANativeWindow *w) { return w->width; }
static int32_t mock_anw_get_height(ANativeWindow *w) { return w->height; }
static int32_t mock_anw_get_format(ANativeWindow *w) { return w->format; }
static int32_t mock_anw_set_geom(ANativeWindow *w, int32_t width, int32_t height, int32_t fmt)
{
    w->set_geom_calls++;
    if (width > 0 && height > 0) {
        w->width = width;
        w->height = height;
    }
    if (fmt != 0) w->format = fmt;
    return 0;
}
static int32_t mock_anw_set_transform(ANativeWindow *w, int32_t t)
{
    w->set_transform_calls++;
    w->transform = t;
    return 0;
}
static int32_t mock_anw_set_dataspace(ANativeWindow *w, int32_t ds)
{
    w->set_dataspace_calls++;
    w->dataspace = ds;
    return 0;
}
static int32_t mock_anw_lock(ANativeWindow *w, ANativeWindow_Buffer *buf, ARect *bounds)
{
    (void)bounds;
    w->lock_calls++;
    buf->width = w->width;
    buf->height = w->height;
    buf->stride = w->width;
    buf->format = w->format;
    buf->bits = w->pixels;
    return 0;
}
static int32_t mock_anw_unlock(ANativeWindow *w)
{
    w->unlock_calls++;
    return 0;
}
static void mock_anw_prealloc(ANativeWindow *w) { w->prealloc_calls++; }

static void test_native_window_bridge(void)
{
    HoaAnwOps anw_ops = {
        .acquire = mock_anw_acquire,
        .release = mock_anw_release,
        .getWidth = mock_anw_get_width,
        .getHeight = mock_anw_get_height,
        .getFormat = mock_anw_get_format,
        .setBuffersGeometry = mock_anw_set_geom,
        .setBuffersTransform = mock_anw_set_transform,
        .setBuffersDataSpace = mock_anw_set_dataspace,
        .lock = mock_anw_lock,
        .unlockAndPost = mock_anw_unlock,
        .tryAllocateBuffers = mock_anw_prealloc,
    };
    hoa_native_window_set_anw_ops(&anw_ops);

    struct ANativeWindow mock_anw;
    memset(&mock_anw, 0, sizeof(mock_anw));
    mock_anw.refcount = 1;
    mock_anw.width = 64;
    mock_anw.height = 64;
    mock_anw.format = (int32_t)HOA_AHB_FORMAT_R8G8B8A8_UNORM;

    OHNativeWindow *win = OH_NativeWindow_CreateNativeWindow(&mock_anw);
    assert(win != NULL);
    assert(hoa_native_window_get_anw(win) == &mock_anw);

    /* Format must be converted to OHOS format (12 = RGBA_8888), not Android 1! */
    int32_t fmt = -1;
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 2 /* GET_FORMAT */, &fmt) == HOA_GSERROR_OK);
    assert(fmt == HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888);

    /* HandleOpt caching: setting same geometry (64x64) skips redundant setBuffersGeometry! */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 0 /* SET_BUFFER_GEOMETRY */, 64, 64) == HOA_GSERROR_OK);
    assert(mock_anw.set_geom_calls == 0);

    /* Changing geometry to 32x48 invokes setBuffersGeometry once, repeating 5x invokes 0 extra times! */
    for (int i = 0; i < 6; i++) {
        assert(OH_NativeWindow_NativeWindowHandleOpt(win, 0, 32, 48) == HOA_GSERROR_OK);
    }
    assert(mock_anw.set_geom_calls == 1);

    /* GET_BUFFER_GEOMETRY arg order is (&height, &width)! */
    int32_t out_h = 0, out_w = 0;
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 1 /* GET_BUFFER_GEOMETRY */, &out_h, &out_w) == HOA_GSERROR_OK);
    assert(out_w == 32 && out_h == 48);

    /* Invalid geometry rejected */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 0, -1, 10) == HOA_SURFACE_ERROR_INVALID_PARAM);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 0, 10, 0) == HOA_SURFACE_ERROR_INVALID_PARAM);

    /* SET_FORMAT caching */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 3 /* SET_FORMAT */, HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888) == HOA_GSERROR_OK);
    assert(mock_anw.set_geom_calls == 1); /* unchanged! */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 3, HOA_NATIVEBUFFER_PIXEL_FMT_RGB_565) == HOA_GSERROR_OK);
    assert(mock_anw.set_geom_calls == 2);
    assert(mock_anw.format == (int32_t)HOA_AHB_FORMAT_R5G6B5_UNORM);
    /* Restore RGBA_8888 */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 3, HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888) == HOA_GSERROR_OK);

    /* SET_TRANSFORM caching + extended flip+rot mapping */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 14 /* SET_TRANSFORM */, HOA_TRANSFORM_FLIP_H_ROT90) == HOA_GSERROR_OK);
    assert(mock_anw.set_transform_calls == 1);
    assert(mock_anw.transform == (ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL | ANATIVEWINDOW_TRANSFORM_ROTATE_90));
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 14, HOA_TRANSFORM_FLIP_H_ROT90) == HOA_GSERROR_OK);
    assert(mock_anw.set_transform_calls == 1); /* cached! */

    /* SET_COLOR_GAMUT -> Android ADataSpace caching */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 12 /* SET_COLOR_GAMUT */, 6 /* DISPLAY_P3 */) == HOA_GSERROR_OK);
    assert(mock_anw.set_dataspace_calls == 1);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 12, 6) == HOA_GSERROR_OK);
    assert(mock_anw.set_dataspace_calls == 1); /* cached! */

    /* Validation checks: framework type > 64 chars, brightness out of [0,1], swap interval < 0 */
    char long_fw[80];
    memset(long_fw, 'a', 70);
    long_fw[70] = '\0';
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 20, long_fw) == HOA_SURFACE_ERROR_INVALID_PARAM);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 20, "ArkUI") == HOA_GSERROR_OK);
    const char *got_fw = NULL;
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 21, &got_fw) == HOA_GSERROR_OK);
    assert(strcmp(got_fw, "ArkUI") == 0);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 22, 1.5) == HOA_SURFACE_ERROR_INVALID_PARAM);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 22, 0.75) == HOA_GSERROR_OK);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 8, -1) == HOA_SURFACE_ERROR_INVALID_PARAM);
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 8, 0) == HOA_GSERROR_OK);

    /* RequestBuffer -> GetBufferHandleFromNative -> FromNativeWindowBuffer -> FlushBuffer (fence close!) */
    Region empty_region = { NULL, 0 };
    for (int frame = 0; frame < 6; frame++) {
        OHNativeWindowBuffer *nwb = NULL;
        int out_fence = 99;
        assert(OH_NativeWindow_NativeWindowRequestBuffer(win, &nwb, &out_fence) == HOA_GSERROR_OK);
        assert(nwb != NULL && out_fence == -1);

        BufferHandle *bh = OH_NativeWindow_GetBufferHandleFromNative(nwb);
        assert(bh != NULL && bh->width == 32 && bh->height == 48 && bh->stride == 32 * 4);
        assert(bh->virAddr == mock_anw.pixels);

        OH_NativeBuffer *nb = NULL;
        assert(OH_NativeBuffer_FromNativeWindowBuffer(nwb, &nb) == HOA_GSERROR_OK);
        assert(nb != NULL);

        int fence_in = make_signaled_fence_fd();
        assert(OH_NativeWindow_NativeWindowFlushBuffer(win, nwb, fence_in, empty_region) == HOA_GSERROR_OK);
        /* Verify fence FD was closed (zero FD leak)! */
        assert(fcntl(fence_in, F_GETFD) == -1 && errno == EBADF);
    }
    assert(mock_anw.lock_calls == 6 && mock_anw.unlock_calls == 6);

    /* GetLastFlushedBufferV2 vs V1 */
    assert(OH_NativeWindow_NativeWindowHandleOpt(win, 14, HOA_TRANSFORM_ROTATE_NONE) == HOA_GSERROR_OK);
    OHNativeWindowBuffer *last = NULL;
    int last_fence = 0;
    float mat_v2[16], mat_v1[16], expected_flip[16], expected_id[16];
    hoa_matrix4_flip_v(expected_flip);
    hoa_matrix4_identity(expected_id);
    /* Verify GetLastFlushedBuffer clears dangling virAddr after unlock! */
    assert(OH_NativeWindow_GetLastFlushedBufferV2(win, &last, &last_fence, mat_v2) == HOA_GSERROR_OK);
    assert(last != NULL && last_fence == -1 && mat4_eq(mat_v2, expected_flip));
    BufferHandle *last_bh = OH_NativeWindow_GetBufferHandleFromNative(last);
    assert(last_bh != NULL && last_bh->virAddr == NULL);
    OH_NativeWindow_NativeObjectUnreference(last);

    assert(OH_NativeWindow_GetLastFlushedBuffer(win, &last, &last_fence, mat_v1) == HOA_GSERROR_OK);
    assert(last != NULL && mat4_eq(mat_v1, expected_id));
    OH_NativeWindow_NativeObjectUnreference(last);

    /* SurfaceId round-trip */
    uint64_t sid = 0;
    assert(OH_NativeWindow_GetSurfaceId(win, &sid) == HOA_GSERROR_OK && sid != 0);
    OHNativeWindow *win2 = NULL;
    assert(OH_NativeWindow_CreateNativeWindowFromSurfaceId(sid, &win2) == HOA_GSERROR_OK && win2 != NULL);
    assert(hoa_native_window_get_anw(win2) == &mock_anw);
    OH_NativeWindow_DestroyNativeWindow(win2);

    assert(OH_NativeWindow_PreAllocBuffers(win, 3) == HOA_GSERROR_OK);
    assert(mock_anw.prealloc_calls == 1);
    assert(OH_NativeWindow_CleanCache(win) == HOA_GSERROR_OK);

    /* Destroy auto-unregisters surface slot and releases ANativeWindow ref! */
    OH_NativeWindow_DestroyNativeWindow(win);
    assert(mock_anw.refcount == 1);

    /* Regression: 300 (>256) Create/Destroy cycles must NOT leak refs or fill surface registry! */
    for (int i = 0; i < 300; i++) {
        OHNativeWindow *w = OH_NativeWindow_CreateNativeWindow(&mock_anw);
        assert(w != NULL);
        uint64_t s = 0;
        assert(OH_NativeWindow_GetSurfaceId(w, &s) == HOA_GSERROR_OK && s != 0);
        OHNativeWindow *looked = NULL;
        assert(OH_NativeWindow_CreateNativeWindowFromSurfaceId(s, &looked) == HOA_GSERROR_OK);
        assert(hoa_native_window_get_anw(looked) == &mock_anw);
        OH_NativeWindow_DestroyNativeWindow(looked);
        OH_NativeWindow_DestroyNativeWindow(w);
    }
    assert(mock_anw.refcount == 1);

    /* Verify CreateNativeWindowBufferFromNativeBuffer keeps AHB unlocked until GetBufferHandleFromNative */
    g_ahb_lock_calls = 0;
    g_ahb_unlock_calls = 0;
    HoaAhbOps ahb_ops = {
        .allocate = mock_ahb_allocate,
        .acquire = mock_ahb_acquire,
        .release = mock_ahb_release,
        .describe = mock_ahb_describe,
        .lock = mock_ahb_lock,
        .unlock = mock_ahb_unlock,
    };
    hoa_native_buffer_set_ahb_ops(&ahb_ops);
    OH_NativeBuffer_Config nb_cfg = { 16, 16, HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888,
        (int32_t)(HOA_NATIVEBUFFER_USAGE_CPU_READ | HOA_NATIVEBUFFER_USAGE_HW_TEXTURE), 0 };
    OH_NativeBuffer *gpu_nb = OH_NativeBuffer_Alloc(&nb_cfg);
    assert(gpu_nb != NULL);
    OHNativeWindowBuffer *nwb_from_nb = OH_NativeWindow_CreateNativeWindowBufferFromNativeBuffer(gpu_nb);
    assert(nwb_from_nb != NULL);
    assert(g_ahb_lock_calls == 0); /* Zero-copy GPU-ready: NOT eagerly locked! */

    OH_NativeBuffer *roundtrip = NULL;
    assert(OH_NativeBuffer_FromNativeWindowBuffer(nwb_from_nb, &roundtrip) == HOA_GSERROR_OK);
    assert(roundtrip == gpu_nb);

    /* Now request CPU handle -> lazily maps */
    BufferHandle *bh2 = OH_NativeWindow_GetBufferHandleFromNative(nwb_from_nb);
    assert(bh2 != NULL && bh2->virAddr != NULL && g_ahb_lock_calls == 1);
    OH_NativeWindow_DestroyNativeWindowBuffer(nwb_from_nb);
    assert(g_ahb_unlock_calls == 1); /* Cleanly unmapped on destroy! */
    OH_NativeBuffer_Unreference(gpu_nb);

    hoa_native_buffer_set_ahb_ops(NULL);
    hoa_native_window_set_anw_ops(NULL);
    printf("[PASS] test_native_window_bridge\n");
}

/* -------------------------------------------------------------------------
 * 3. Mock ASurfaceTexture + OH_NativeImage tests (matrices, caching, consumer queue)
 * ------------------------------------------------------------------------- */

static int g_st_attach_calls = 0;
static int g_st_detach_calls = 0;
static int g_st_update_calls = 0;
static int g_st_ts_calls = 0;
static int g_st_mtx_calls = 0;
static int g_st_release_calls = 0;
static uint32_t g_st_last_tex = 0;
static int64_t g_st_mock_ts = 123456789LL;
static float g_st_mock_mtx[16];
static void *g_mock_egl_ctx = NULL;

static void *mock_get_egl_ctx(void) { return g_mock_egl_ctx; }

static void mock_st_release(ASurfaceTexture *st) { (void)st; g_st_release_calls++; }
static int mock_st_attach(ASurfaceTexture *st, uint32_t tex) { (void)st; g_st_attach_calls++; g_st_last_tex = tex; return 0; }
static int mock_st_detach(ASurfaceTexture *st) { (void)st; g_st_detach_calls++; return 0; }
static int mock_st_update(ASurfaceTexture *st) { (void)st; g_st_update_calls++; return 0; }
static int64_t mock_st_get_ts(ASurfaceTexture *st) { (void)st; g_st_ts_calls++; return g_st_mock_ts; }
static void mock_st_get_mtx(ASurfaceTexture *st, float mtx[16])
{
    (void)st;
    g_st_mtx_calls++;
    memcpy(mtx, g_st_mock_mtx, sizeof(float) * 16);
}

static int g_frame_cb_count = 0;
static void test_frame_cb(void *ctx)
{
    int *counter = (int *)ctx;
    (*counter)++;
    g_frame_cb_count++;
}

static void test_native_image_bridge(void)
{
    /* 3a. Matrix algebra verification: V2 vs V1 & flipV involution */
    float id[16], fv[16], m90[16], toggled[16], restored[16];
    hoa_matrix4_identity(id);
    hoa_matrix4_flip_v(fv);
    hoa_matrix4_toggle_flip_v(fv, toggled);
    assert(mat4_eq(toggled, id));

    hoa_matrix4_from_ohos_transform_v2(HOA_TRANSFORM_ROTATE_90, m90);
    hoa_matrix4_toggle_flip_v(m90, toggled);
    hoa_matrix4_toggle_flip_v(toggled, restored);
    assert(mat4_eq(restored, m90));

    /* 3b. Mock ASurfaceTexture caching & GL attach/detach state machine */
    g_st_attach_calls = g_st_detach_calls = g_st_update_calls = 0;
    g_st_ts_calls = g_st_mtx_calls = g_st_release_calls = 0;
    hoa_matrix4_flip_v(g_st_mock_mtx);

    HoaSurfaceTextureOps st_ops = {
        .release = mock_st_release,
        .attachToGLContext = mock_st_attach,
        .detachFromGLContext = mock_st_detach,
        .updateTexImage = mock_st_update,
        .getTimestamp = mock_st_get_ts,
        .getTransformMatrix = mock_st_get_mtx,
        .getCurrentEGLContext = mock_get_egl_ctx,
    };
    hoa_native_image_set_st_ops(&st_ops);

    OH_NativeImage *img = OH_NativeImage_Create(0, 0x8D65);
    assert(img != NULL);
    int dummy_st = 42;
    int egl_ctx_a = 1, egl_ctx_b = 2;
    g_mock_egl_ctx = &egl_ctx_a;
    hoa_native_image_attach_mock_st(img, (ASurfaceTexture *)&dummy_st, false);

    /* Attach to tex 7 in EGL context A */
    assert(OH_NativeImage_AttachContext(img, 7) == HOA_GSERROR_OK);
    assert(g_st_attach_calls == 1 && g_st_detach_calls == 0 && g_st_last_tex == 7);
    /* Re-attaching to same tex 7 in SAME EGL context A is a no-op! */
    assert(OH_NativeImage_AttachContext(img, 7) == HOA_GSERROR_OK);
    assert(g_st_attach_calls == 1 && g_st_detach_calls == 0);
    /* Switching to EGL context B with SAME tex 7 MUST NOT skip attach! */
    g_mock_egl_ctx = &egl_ctx_b;
    assert(OH_NativeImage_AttachContext(img, 7) == HOA_GSERROR_OK);
    assert(g_st_attach_calls == 2 && g_st_detach_calls == 0 && g_st_last_tex == 7);
    /* Switching to tex 9 in same context B auto-detaches then attaches 9 */
    assert(OH_NativeImage_AttachContext(img, 9) == HOA_GSERROR_OK);
    assert(g_st_detach_calls == 1 && g_st_attach_calls == 3 && g_st_last_tex == 9);

    /* UpdateSurfaceImage queries ASurfaceTexture ONCE; Get* reads cache with 0 extra calls! */
    assert(OH_NativeImage_UpdateSurfaceImage(img) == HOA_GSERROR_OK);
    assert(g_st_update_calls == 1 && g_st_ts_calls == 1 && g_st_mtx_calls == 1);

    for (int i = 0; i < 5; i++) {
        assert(OH_NativeImage_GetTimestamp(img) == 123456789LL);
        float m1[16], m2[16], mb[16];
        assert(OH_NativeImage_GetTransformMatrix(img, m1) == HOA_GSERROR_OK);
        assert(OH_NativeImage_GetTransformMatrixV2(img, m2) == HOA_GSERROR_OK);
        assert(OH_NativeImage_GetBufferMatrix(img, mb) == HOA_GSERROR_OK);
        assert(mat4_eq(m2, fv));
        assert(mat4_eq(mb, fv));
        assert(mat4_eq(m1, id));
    }
    assert(g_st_ts_calls == 1 && g_st_mtx_calls == 1); /* Zero redundant ASurfaceTexture calls! */

    /* Detach twice -> only 1 native detach */
    assert(OH_NativeImage_DetachContext(img) == HOA_GSERROR_OK);
    assert(OH_NativeImage_DetachContext(img) == HOA_GSERROR_OK);
    assert(g_st_detach_calls == 2);

    bool is_rel = true;
    assert(OH_NativeImage_IsReleased(img, &is_rel) == HOA_GSERROR_OK && is_rel == false);
    assert(OH_NativeImage_ReleaseTextImage(img) == HOA_GSERROR_OK);
    assert(OH_NativeImage_IsReleased(img, &is_rel) == HOA_GSERROR_OK && is_rel == true);

    OH_NativeImage_Destroy(&img);
    assert(img == NULL && g_st_release_calls == 1);
    hoa_native_image_set_st_ops(NULL);

    /* 3c. Producer -> ConsumerSurface buffer queue + Acquire / AcquireLatest / Release + Listener */
    OH_NativeImage *consumer = OH_ConsumerSurface_Create();
    assert(consumer != NULL);
    int local_cb_hits = 0;
    g_frame_cb_count = 0;
    OH_OnFrameAvailableListener listener = { .context = &local_cb_hits, .onFrameAvailable = test_frame_cb };
    assert(OH_NativeImage_SetOnFrameAvailableListener(consumer, listener) == HOA_GSERROR_OK);

    OHNativeWindow *prod_win = OH_NativeImage_AcquireNativeWindow(consumer);
    assert(prod_win != NULL);
    assert(OH_NativeWindow_NativeWindowHandleOpt(prod_win, 0, 16, 16) == HOA_GSERROR_OK);

    /* Flush 3 frames with distinct timestamps */
    Region empty_region = { NULL, 0 };
    for (int f = 1; f <= 3; f++) {
        OHNativeWindowBuffer *pbuf = NULL;
        int pfence = -1;
        assert(OH_NativeWindow_NativeWindowHandleOpt(prod_win, 16 /* SET_UI_TIMESTAMP */, (uint64_t)(f * 1000)) == HOA_GSERROR_OK);
        assert(OH_NativeWindow_NativeWindowRequestBuffer(prod_win, &pbuf, &pfence) == HOA_GSERROR_OK);
        assert(OH_NativeWindow_NativeWindowFlushBuffer(prod_win, pbuf, -1, empty_region) == HOA_GSERROR_OK);
    }
    assert(local_cb_hits == 3 && g_frame_cb_count == 3);

    /* Acquire FIFO frame 1 */
    OHNativeWindowBuffer *cbuf = NULL;
    int cfence = 0;
    assert(OH_NativeImage_AcquireNativeWindowBuffer(consumer, &cbuf, &cfence) == HOA_GSERROR_OK);
    assert(cbuf != NULL && cfence == -1 && OH_NativeImage_GetTimestamp(consumer) == 1000);
    int rel_fence = make_signaled_fence_fd();
    assert(OH_NativeImage_ReleaseNativeWindowBuffer(consumer, cbuf, rel_fence) == HOA_GSERROR_OK);
    assert(fcntl(rel_fence, F_GETFD) == -1 && errno == EBADF); /* Fence FD closed! */

    /* AcquireLatest skips frame 2 and returns frame 3 */
    assert(OH_NativeImage_AcquireLatestNativeWindowBuffer(consumer, &cbuf, &cfence) == HOA_GSERROR_OK);
    assert(cbuf != NULL && OH_NativeImage_GetTimestamp(consumer) == 3000);
    assert(OH_NativeImage_ReleaseNativeWindowBuffer(consumer, cbuf, -1) == HOA_GSERROR_OK);

    /* Queue is now empty -> NO_BUFFER */
    assert(OH_NativeImage_AcquireNativeWindowBuffer(consumer, &cbuf, &cfence) == HOA_SURFACE_ERROR_NO_BUFFER);

    /* Unset listener and verify Release + Destroy */
    assert(OH_NativeImage_UnsetOnFrameAvailableListener(consumer) == HOA_GSERROR_OK);
    assert(OH_NativeImage_Release(consumer) == HOA_GSERROR_OK);
    OH_NativeImage_Destroy(&consumer);
    assert(consumer == NULL);

    printf("[PASS] test_native_image_bridge\n");
}

int main(void)
{
    test_native_buffer_cpu_fallback();
    test_native_buffer_ahb_path();
    test_native_window_bridge();
    test_native_image_bridge();
    printf("All GLES/NativeBuffer/NativeWindow/NativeImage host C tests passed!\n");
    return 0;
}
