/*
 * native_window_internal.h -- Internal helpers shared between
 * libnative_buffer.so, libnative_window.so, and libnative_image.so.
 */

#ifndef HOA_NATIVE_WINDOW_INTERNAL_H
#define HOA_NATIVE_WINDOW_INTERNAL_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/native_window.h>
#else
/* Host-build minimal Android NativeWindow definitions for unit tests. */
typedef struct ANativeWindow ANativeWindow;

typedef struct ARect {
    int32_t left;
    int32_t top;
    int32_t right;
    int32_t bottom;
} ARect;

typedef struct ANativeWindow_Buffer {
    int32_t width;
    int32_t height;
    int32_t stride;
    int32_t format;
    void *bits;
    uint32_t reserved[6];
} ANativeWindow_Buffer;

enum {
    ANATIVEWINDOW_TRANSFORM_IDENTITY = 0x00,
    ANATIVEWINDOW_TRANSFORM_MIRROR_HORIZONTAL = 0x01,
    ANATIVEWINDOW_TRANSFORM_MIRROR_VERTICAL = 0x02,
    ANATIVEWINDOW_TRANSFORM_ROTATE_90 = 0x04,
    ANATIVEWINDOW_TRANSFORM_ROTATE_180 = 0x03,
    ANATIVEWINDOW_TRANSFORM_ROTATE_270 = 0x07,
};
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* -------------------------------------------------------------------------
 * OHOS NativeBuffer & NativeWindow shared constants and ABI types
 * (matching graphic_surface native_buffer.h / buffer_common.h / external_window.h)
 * ------------------------------------------------------------------------- */

/* OHOS graphic_common_c.h error codes */
#define HOA_GSERROR_OK                     0
#define HOA_SURFACE_ERROR_MEM_OP           30001000
#define HOA_SURFACE_ERROR_INVALID_PARAM    40001000
#define HOA_SURFACE_ERROR_NO_BUFFER        40601000
#define HOA_SURFACE_ERROR_INVALID_OP       41201000
#define HOA_SURFACE_ERROR_BUF_STATE_INV    41207000
#define HOA_SURFACE_ERROR_BUF_NOT_INCACHE  41210000
#define HOA_SURFACE_ERROR_INTERNAL         50002000
#define HOA_SURFACE_ERROR_NO_MEM           50003000
#define HOA_SURFACE_ERROR_NOT_SUPPORT      50102000

/* OHOS NativeBuffer pixel formats (buffer_common.h OH_NativeBuffer_Format) */
enum {
    HOA_NATIVEBUFFER_PIXEL_FMT_CLUT8 = 0,
    HOA_NATIVEBUFFER_PIXEL_FMT_CLUT1 = 1,
    HOA_NATIVEBUFFER_PIXEL_FMT_CLUT4 = 2,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGB_565 = 3,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_5658 = 4,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_4444 = 5,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_4444 = 6,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGB_444 = 7,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_5551 = 8,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_5551 = 9,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGB_555 = 10,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBX_8888 = 11,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_8888 = 12,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGB_888 = 13,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGR_565 = 14,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_4444 = 15,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_4444 = 16,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_5551 = 17,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_5551 = 18,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRX_8888 = 19,
    HOA_NATIVEBUFFER_PIXEL_FMT_BGRA_8888 = 20,
    HOA_NATIVEBUFFER_PIXEL_FMT_YUV_422_I = 21,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_SP = 22,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_SP = 23,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_SP = 24,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_SP = 25,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_422_P = 26,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_422_P = 27,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_420_P = 28,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_420_P = 29,
    HOA_NATIVEBUFFER_PIXEL_FMT_YUYV_422_PKG = 30,
    HOA_NATIVEBUFFER_PIXEL_FMT_UYVY_422_PKG = 31,
    HOA_NATIVEBUFFER_PIXEL_FMT_YVYU_422_PKG = 32,
    HOA_NATIVEBUFFER_PIXEL_FMT_VYUY_422_PKG = 33,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA_1010102 = 34,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCBCR_P010 = 35,
    HOA_NATIVEBUFFER_PIXEL_FMT_YCRCB_P010 = 36,
    HOA_NATIVEBUFFER_PIXEL_FMT_RAW10 = 37,
    HOA_NATIVEBUFFER_PIXEL_FMT_BLOB = 38,
    HOA_NATIVEBUFFER_PIXEL_FMT_RGBA16_FLOAT = 39,
    HOA_NATIVEBUFFER_PIXEL_FMT_Y8 = 40,
    HOA_NATIVEBUFFER_PIXEL_FMT_Y16 = 41,
    HOA_NATIVEBUFFER_PIXEL_FMT_BUTT = 0x7FFFFFFF,
};

/* OHOS NativeBuffer usage bits (native_buffer.h OH_NativeBuffer_Usage) */
#define HOA_NATIVEBUFFER_USAGE_CPU_READ       (1ULL << 0)
#define HOA_NATIVEBUFFER_USAGE_CPU_WRITE      (1ULL << 1)
#define HOA_NATIVEBUFFER_USAGE_MEM_DMA        (1ULL << 3)
#define HOA_NATIVEBUFFER_USAGE_MEM_MMZ_CACHE  (1ULL << 5)
#define HOA_NATIVEBUFFER_USAGE_HW_RENDER      (1ULL << 8)
#define HOA_NATIVEBUFFER_USAGE_HW_TEXTURE     (1ULL << 9)
#define HOA_NATIVEBUFFER_USAGE_CPU_READ_OFTEN (1ULL << 16)
#define HOA_NATIVEBUFFER_USAGE_ALIGNMENT_512  (1ULL << 18)

/* OHOS Transform types (buffer_common.h OH_NativeBuffer_TransformType) */
enum {
    HOA_TRANSFORM_ROTATE_NONE = 0,
    HOA_TRANSFORM_ROTATE_90 = 1,
    HOA_TRANSFORM_ROTATE_180 = 2,
    HOA_TRANSFORM_ROTATE_270 = 3,
    HOA_TRANSFORM_FLIP_H = 4,
    HOA_TRANSFORM_FLIP_V = 5,
    HOA_TRANSFORM_FLIP_H_ROT90 = 6,
    HOA_TRANSFORM_FLIP_V_ROT90 = 7,
    HOA_TRANSFORM_FLIP_H_ROT180 = 8,
    HOA_TRANSFORM_FLIP_V_ROT180 = 9,
    HOA_TRANSFORM_FLIP_H_ROT270 = 10,
    HOA_TRANSFORM_FLIP_V_ROT270 = 11,
};

/* Android AHardwareBuffer_Format constants (stable NDK ABI) */
#define HOA_AHB_FORMAT_R8G8B8A8_UNORM     1U
#define HOA_AHB_FORMAT_R8G8B8X8_UNORM     2U
#define HOA_AHB_FORMAT_R8G8B8_UNORM       3U
#define HOA_AHB_FORMAT_R5G6B5_UNORM       4U
#define HOA_HAL_FORMAT_BGRA_8888          5U
#define HOA_AHB_FORMAT_R16G16B16A16_FLOAT 0x16U
#define HOA_AHB_FORMAT_BLOB               0x21U
#define HOA_AHB_FORMAT_Y8Cb8Cr8_420       0x23U
#define HOA_AHB_FORMAT_R10G10B10A2_UNORM  0x2bU
#define HOA_AHB_FORMAT_YCbCr_P010         0x36U

typedef struct NativeWindow OHNativeWindow;
typedef struct NativeWindowBuffer OHNativeWindowBuffer;
typedef struct OH_NativeBuffer OH_NativeBuffer;

typedef struct {
    int32_t width;
    int32_t height;
    int32_t format;
    int32_t usage;
    int32_t stride;
} OH_NativeBuffer_Config;

typedef struct {
    uint64_t offset;
    uint32_t rowStride;
    uint32_t columnStride;
} OH_NativeBuffer_Plane;

typedef struct {
    uint32_t planeCount;
    OH_NativeBuffer_Plane planes[4];
} OH_NativeBuffer_Planes;

typedef struct HoaBufferHandle {
    int32_t fd;
    int32_t width;
    int32_t stride;
    int32_t height;
    int32_t size;
    int32_t format;
    uint64_t usage;
    void *virAddr;
    uint64_t phyAddr;
    uint32_t reserveFds;
    uint32_t reserveInts;
    int32_t reserve[0];
} BufferHandle;

/* -------------------------------------------------------------------------
 * libnative_buffer.so public & internal APIs used by libnative_window.so
 * ------------------------------------------------------------------------- */

OH_NativeBuffer *OH_NativeBuffer_Alloc(const OH_NativeBuffer_Config *config);
int32_t OH_NativeBuffer_Reference(OH_NativeBuffer *buffer);
int32_t OH_NativeBuffer_Unreference(OH_NativeBuffer *buffer);
void OH_NativeBuffer_GetConfig(OH_NativeBuffer *buffer, OH_NativeBuffer_Config *config);
int32_t OH_NativeBuffer_Map(OH_NativeBuffer *buffer, void **virAddr);
int32_t OH_NativeBuffer_Unmap(OH_NativeBuffer *buffer);
uint32_t OH_NativeBuffer_GetSeqNum(OH_NativeBuffer *buffer);

/** Return underlying AHardwareBuffer* (opaque void*) or NULL if CPU-backed. */
void *hoa_native_buffer_get_ahb(OH_NativeBuffer *buffer);

/** Wrap an externally owned CPU buffer (not freed on unref). */
OH_NativeBuffer *hoa_native_buffer_wrap_external(
    void *bits, int32_t width, int32_t height, int32_t stride_bytes,
    int32_t format, int32_t usage);

/** Update externally owned buffer pointer/geometry (e.g. after re-lock). */
void hoa_native_buffer_update_external_bits(
    OH_NativeBuffer *buffer, void *bits, int32_t width, int32_t height,
    int32_t stride_bytes);

/** Register callback allowing OH_NativeBuffer_FromNativeWindowBuffer without circular link. */
typedef OH_NativeBuffer *(*hoa_window_buffer_resolver_fn)(void *native_window_buffer);
void hoa_native_buffer_set_window_buffer_resolver(hoa_window_buffer_resolver_fn resolver);

/** Pixel format helpers (shared across native_buffer and native_window). */
int32_t hoa_native_buffer_ohos_format_to_android(int32_t ohos_format);
int32_t hoa_native_buffer_android_format_to_ohos(int32_t android_format);
int32_t hoa_native_buffer_bytes_per_pixel(int32_t ohos_format);

/* -------------------------------------------------------------------------
 * libnative_window.so internal APIs used by libnative_image.so
 * ------------------------------------------------------------------------- */

uint64_t hoa_native_window_alloc_surface_id(void);
void hoa_native_window_register_surface(uint64_t surface_id, ANativeWindow *anw);
void hoa_native_window_unregister_surface(uint64_t surface_id);
OHNativeWindow *hoa_native_window_create_with_id(ANativeWindow *anw, uint64_t surface_id);
ANativeWindow *hoa_native_window_get_anw(OHNativeWindow *window);

void OH_NativeWindow_DestroyNativeWindow(OHNativeWindow *window);
int32_t OH_NativeWindow_NativeObjectReference(void *obj);
int32_t OH_NativeWindow_NativeObjectUnreference(void *obj);
int32_t OH_NativeWindow_CleanCache(OHNativeWindow *window);

/** Consumer flush hook so OH_NativeImage can queue flushed buffers for AcquireNativeWindowBuffer. */
typedef void (*hoa_surface_flush_callback_fn)(
    uint64_t surface_id,
    OHNativeWindowBuffer *buffer,
    int64_t timestamp,
    int32_t transform,
    void *user_data);

void hoa_native_window_register_flush_callback(
    uint64_t surface_id, hoa_surface_flush_callback_fn cb, void *user_data);
void hoa_native_window_unregister_flush_callback(uint64_t surface_id);

/* -------------------------------------------------------------------------
 * OpenGL ES column-major 4x4 texture transform matrix helpers
 * Matching OHOS SurfaceUtils::ComputeTransformMatrix / ComputeTransformMatrixV2
 * and Android SurfaceTexture.getTransformMatrix conventions.
 * ------------------------------------------------------------------------- */

static inline void hoa_matrix4_identity(float out[16])
{
    memset(out, 0, sizeof(float) * 16);
    out[0] = 1.0f;
    out[5] = 1.0f;
    out[10] = 1.0f;
    out[15] = 1.0f;
}

/* Column-major vertical flip: (u, v) -> (u, 1 - v). */
static inline void hoa_matrix4_flip_v(float out[16])
{
    memset(out, 0, sizeof(float) * 16);
    out[0] = 1.0f;
    out[5] = -1.0f;
    out[10] = 1.0f;
    out[13] = 1.0f;
    out[15] = 1.0f;
}

/* Column-major 4x4 matrix product: out = lMat * rMat (aliasing-safe). */
static inline void hoa_matrix4_multiply(
    const float lMat[16], const float rMat[16], float out[16])
{
    float tmp[16];
    for (int col = 0; col < 4; col++) {
        int base = col * 4;
        float r0 = rMat[base + 0];
        float r1 = rMat[base + 1];
        float r2 = rMat[base + 2];
        float r3 = rMat[base + 3];
        tmp[base + 0] = lMat[0] * r0 + lMat[4] * r1 + lMat[8]  * r2 + lMat[12] * r3;
        tmp[base + 1] = lMat[1] * r0 + lMat[5] * r1 + lMat[9]  * r2 + lMat[13] * r3;
        tmp[base + 2] = lMat[2] * r0 + lMat[6] * r1 + lMat[10] * r2 + lMat[14] * r3;
        tmp[base + 3] = lMat[3] * r0 + lMat[7] * r1 + lMat[11] * r2 + lMat[15] * r3;
    }
    memcpy(out, tmp, sizeof(tmp));
}

/* Convert an OpenGL V2/Android matrix (with leading Y-flip) to OHOS V1 (no leading Y-flip) or vice versa.
 * Since flipV * flipV == I, left-multiplying by flipV toggles the Y-flip cleanly. */
static inline void hoa_matrix4_toggle_flip_v(const float in[16], float out[16])
{
    float flip_v[16];
    hoa_matrix4_flip_v(flip_v);
    hoa_matrix4_multiply(flip_v, in, out);
}

/* Compute OHOS V2 column-major transform matrix for an OHOS GraphicTransformType (no crop). */
static inline void hoa_matrix4_from_ohos_transform_v2(int32_t transform, float out[16])
{
    static const float kRot90[16]  = { 0,  1, 0, 0,  -1,  0, 0, 0,  0, 0, 1, 0,  1, 0, 0, 1 };
    static const float kRot180[16] = {-1,  0, 0, 0,   0, -1, 0, 0,  0, 0, 1, 0,  1, 1, 0, 1 };
    static const float kRot270[16] = { 0, -1, 0, 0,   1,  0, 0, 0,  0, 0, 1, 0,  0, 1, 0, 1 };
    static const float kFlipH[16]  = {-1,  0, 0, 0,   0,  1, 0, 0,  0, 0, 1, 0,  1, 0, 0, 1 };
    static const float kFlipV[16]  = { 1,  0, 0, 0,   0, -1, 0, 0,  0, 0, 1, 0,  0, 1, 0, 1 };

    /* Match OHOS SurfaceUtils::ComputeTransformMatrixV2 rotation swap (90 <-> 270). */
    int32_t mapped = transform;
    if (mapped == HOA_TRANSFORM_ROTATE_90) {
        mapped = HOA_TRANSFORM_ROTATE_270;
    } else if (mapped == HOA_TRANSFORM_ROTATE_270) {
        mapped = HOA_TRANSFORM_ROTATE_90;
    }

    float base[16];
    hoa_matrix4_identity(base);
    switch (mapped) {
        case HOA_TRANSFORM_ROTATE_90:      memcpy(base, kRot90, sizeof(base)); break;
        case HOA_TRANSFORM_ROTATE_180:     memcpy(base, kRot180, sizeof(base)); break;
        case HOA_TRANSFORM_ROTATE_270:     memcpy(base, kRot270, sizeof(base)); break;
        case HOA_TRANSFORM_FLIP_H:         memcpy(base, kFlipH, sizeof(base)); break;
        case HOA_TRANSFORM_FLIP_V:         memcpy(base, kFlipV, sizeof(base)); break;
        case HOA_TRANSFORM_FLIP_H_ROT90:   hoa_matrix4_multiply(kFlipV, kRot90, base); break;
        case HOA_TRANSFORM_FLIP_V_ROT90:   hoa_matrix4_multiply(kFlipH, kRot90, base); break;
        case HOA_TRANSFORM_FLIP_H_ROT180:  memcpy(base, kFlipV, sizeof(base)); break;
        case HOA_TRANSFORM_FLIP_V_ROT180:  memcpy(base, kFlipH, sizeof(base)); break;
        case HOA_TRANSFORM_FLIP_H_ROT270:  hoa_matrix4_multiply(kFlipH, kRot90, base); break;
        case HOA_TRANSFORM_FLIP_V_ROT270:  hoa_matrix4_multiply(kFlipV, kRot90, base); break;
        default: break;
    }
    hoa_matrix4_multiply(kFlipV, base, out);
}

#ifdef __cplusplus
}
#endif

#endif /* HOA_NATIVE_WINDOW_INTERNAL_H */
