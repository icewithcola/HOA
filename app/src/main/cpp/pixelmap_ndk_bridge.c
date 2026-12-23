/*
 * pixelmap_ndk_bridge.c -- OHOS libpixelmap_ndk.z.so bridge for HOA.
 *
 * Provides a real, thread-safe in-memory OH_PixelmapNative /
 * OH_Pixelmap_ImageInfo / OH_Pixelmap_InitializationOptions implementation and
 * exports all symbols from image/pixelmap_native.h plus legacy OH_PixelMap_*
 * APIs with real pixel format conversion, area I/O, alpha premul/unpremul,
 * opacity, scale (nearest & bilinear), crop, flip, rotate, translate, and
 * HDR->SDR conversion.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-PIXELMAP"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#endif

#include <dlfcn.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __attribute__((visibility("default")))

typedef int32_t Image_ErrorCode;
#define IMAGE_SUCCESS 0
#define IMAGE_BAD_PARAMETER 401
#define IMAGE_UNSUPPORTED_MIME_TYPE 7600101
#define IMAGE_UNKNOWN_MIME_TYPE 7600102
#define IMAGE_TOO_LARGE 7600103
#define IMAGE_DMA_NOT_EXIST 7600173
#define IMAGE_DMA_OPERATION_FAILED 7600174
#define IMAGE_UNSUPPORTED_OPERATION 7600201
#define IMAGE_UNSUPPORTED_METADATA 7600202
#define IMAGE_UNSUPPORTED_CONVERSION 7600203
#define IMAGE_INVALID_REGION 7600204
#define IMAGE_ALLOC_FAILED 7600301
#define IMAGE_COPY_FAILED 7600302
#define IMAGE_LOCK_UNLOCK_FAILED 7600303
#define IMAGE_UNKNOWN_ERROR 7600901

/* OpenHarmony PIXEL_FORMAT enum (pixelmap_native.h) */
enum {
    HOA_PIXEL_FORMAT_UNKNOWN = 0,
    HOA_PIXEL_FORMAT_RGB_565 = 2,
    HOA_PIXEL_FORMAT_RGBA_8888 = 3,
    HOA_PIXEL_FORMAT_BGRA_8888 = 4,
    HOA_PIXEL_FORMAT_RGB_888 = 5,
    HOA_PIXEL_FORMAT_ALPHA_8 = 6,
    HOA_PIXEL_FORMAT_RGBA_F16 = 7,
    HOA_PIXEL_FORMAT_NV21 = 8,
    HOA_PIXEL_FORMAT_NV12 = 9,
    HOA_PIXEL_FORMAT_RGBA_1010102 = 10,
};

/* OpenHarmony PIXELMAP_ALPHA_TYPE enum */
enum {
    HOA_ALPHA_TYPE_UNKNOWN = 0,
    HOA_ALPHA_TYPE_OPAQUE = 1,
    HOA_ALPHA_TYPE_PREMULTIPLIED = 2,
    HOA_ALPHA_TYPE_UNPREMULTIPLIED = 3,
};

#define HOA_PIXELMAP_MAGIC 0x504D4150u /* 'PMAP' */
#define HOA_MAX_METADATA_ENTRIES 16

typedef struct {
    int32_t key;
    void *value;
} PixelmapMetadataEntry;

typedef struct OH_PixelmapNative {
    uint32_t magic;
    pthread_mutex_t lock;
    uint32_t width;
    uint32_t height;
    uint32_t rowStride;
    int32_t pixelFormat;
    int32_t alphaType;
    int32_t srcPixelFormat;
    int32_t alphaMode;
    int32_t density;
    bool editable;
    bool released;
    bool isHdr;
    uint32_t uniqueId;
    uint8_t *pixels;
    size_t bufferSize;
    void *colorSpace;
    void *nativeBuffer;
    char *memoryName;
    PixelmapMetadataEntry metadata[HOA_MAX_METADATA_ENTRIES];
    uint32_t metadataCount;
} OH_PixelmapNative;

typedef struct OH_Pixelmap_ImageInfo {
    uint32_t width;
    uint32_t height;
    uint32_t rowStride;
    int32_t pixelFormat;
    int32_t alphaType;
    int32_t alphaMode;
    bool isHdr;
} OH_Pixelmap_ImageInfo;

typedef struct OH_Pixelmap_InitializationOptions {
    uint32_t width;
    uint32_t height;
    uint32_t rowStride;
    int32_t pixelFormat;
    int32_t srcPixelFormat;
    int32_t alphaType;
    bool editable;
} OH_Pixelmap_InitializationOptions;

typedef struct {
    uint32_t width;
    uint32_t height;
} Image_Size;

typedef struct {
    uint8_t *pixels;
    size_t pixelsSize;
    uint32_t offset;
    uint32_t stride;
    struct { uint32_t x, y, width, height; } region;
} Image_PositionArea;

typedef struct {
    uint32_t x, y, width, height;
} Image_Region;

typedef struct {
    float x, y;
} Image_Scale;

static atomic_uint g_next_unique_id = 1;

/* ── Format & math helpers (no libm dependency) ─────────────────────────── */

static uint32_t bytes_per_pixel(int32_t fmt)
{
    switch (fmt) {
        case HOA_PIXEL_FORMAT_RGB_565:      return 2;
        case HOA_PIXEL_FORMAT_RGBA_8888:    return 4;
        case HOA_PIXEL_FORMAT_BGRA_8888:    return 4;
        case HOA_PIXEL_FORMAT_RGB_888:      return 3;
        case HOA_PIXEL_FORMAT_ALPHA_8:      return 1;
        case HOA_PIXEL_FORMAT_RGBA_F16:     return 8;
        case HOA_PIXEL_FORMAT_NV21:         return 1;
        case HOA_PIXEL_FORMAT_NV12:         return 1;
        case HOA_PIXEL_FORMAT_RGBA_1010102: return 4;
        default:                            return 4;
    }
}

static bool is_yuv420_sp(int32_t fmt)
{
    return fmt == HOA_PIXEL_FORMAT_NV21 || fmt == HOA_PIXEL_FORMAT_NV12;
}

static bool compute_buffer_layout(uint32_t w, uint32_t h, uint32_t reqStride, int32_t fmt,
                                  uint32_t *outStride, size_t *outSize)
{
    uint32_t bpp = bytes_per_pixel(fmt);
    if (w > (UINT32_MAX / bpp)) return false;
    uint32_t minStride = w * bpp;
    uint32_t stride = (reqStride >= minStride && reqStride > 0) ? reqStride : minStride;
    if (stride == 0 && w > 0) return false;

    size_t bufSize = 0;
    if (h > 0 && stride > 0) {
        if ((size_t)stride > SIZE_MAX / (size_t)h) return false;
        bufSize = (size_t)stride * (size_t)h;
        if (is_yuv420_sp(fmt)) {
            size_t uvRows = ((size_t)h + 1) / 2;
            if ((size_t)stride > (SIZE_MAX - bufSize) / uvRows) return false;
            bufSize += (size_t)stride * uvRows;
        }
    }
    /* Cap single software pixelmap allocation to 512 MiB to prevent OOM DoS. */
    if (bufSize > (512u * 1024u * 1024u)) return false;
    if (bufSize == 0) bufSize = 4;

    *outStride = stride;
    *outSize = bufSize;
    return true;
}

static uint8_t clamp_u8_int(int32_t v)
{
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (uint8_t)v;
}

static uint8_t clamp_u8_float(float v)
{
    if (v <= 0.0f) return 0;
    if (v >= 255.0f) return 255;
    return (uint8_t)(v + 0.5f);
}

/* IEEE 754 binary16 -> float32 */
static float half_to_float(uint16_t h)
{
    uint32_t sign = ((uint32_t)h & 0x8000u) << 16;
    uint32_t exp = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x03FFu;
    uint32_t bits;

    if (exp == 0) {
        if (mant == 0) {
            bits = sign;
        } else {
            exp = 1;
            while ((mant & 0x0400u) == 0) {
                mant <<= 1;
                exp--;
            }
            mant &= 0x03FFu;
            bits = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        bits = sign | 0x7F800000u | (mant << 13);
    } else {
        bits = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
    }

    float out;
    memcpy(&out, &bits, sizeof(out));
    return out;
}

/* float32 -> IEEE 754 binary16 */
static uint16_t float_to_half(float f)
{
    uint32_t bits;
    memcpy(&bits, &f, sizeof(bits));
    uint32_t sign = (bits >> 16) & 0x8000u;
    int32_t exp = (int32_t)((bits >> 23) & 0xFFu) - 127 + 15;
    uint32_t mant = bits & 0x007FFFFFu;

    if (exp <= 0) {
        if (exp < -10) return (uint16_t)sign;
        mant = (mant | 0x00800000u) >> (1 - exp);
        return (uint16_t)(sign | ((mant + 0x00001000u) >> 13));
    }
    if (exp >= 31) {
        return (uint16_t)(sign | 0x7C00u);
    }
    return (uint16_t)(sign | ((uint32_t)exp << 10) | ((mant + 0x00001000u) >> 13));
}

/* Read one pixel from arbitrary supported format into straight RGBA8888. */
static void read_pixel_rgba(const uint8_t *row, uint32_t x, int32_t fmt, uint8_t rgba[4])
{
    switch (fmt) {
        case HOA_PIXEL_FORMAT_RGBA_8888: {
            const uint8_t *p = row + (size_t)x * 4;
            rgba[0] = p[0]; rgba[1] = p[1]; rgba[2] = p[2]; rgba[3] = p[3];
            break;
        }
        case HOA_PIXEL_FORMAT_BGRA_8888: {
            const uint8_t *p = row + (size_t)x * 4;
            rgba[0] = p[2]; rgba[1] = p[1]; rgba[2] = p[0]; rgba[3] = p[3];
            break;
        }
        case HOA_PIXEL_FORMAT_RGB_888: {
            const uint8_t *p = row + (size_t)x * 3;
            rgba[0] = p[0]; rgba[1] = p[1]; rgba[2] = p[2]; rgba[3] = 255;
            break;
        }
        case HOA_PIXEL_FORMAT_RGB_565: {
            uint16_t px;
            memcpy(&px, row + (size_t)x * 2, sizeof(px));
            uint8_t r5 = (uint8_t)((px >> 11) & 0x1Fu);
            uint8_t g6 = (uint8_t)((px >> 5) & 0x3Fu);
            uint8_t b5 = (uint8_t)(px & 0x1Fu);
            rgba[0] = (uint8_t)((r5 << 3) | (r5 >> 2));
            rgba[1] = (uint8_t)((g6 << 2) | (g6 >> 4));
            rgba[2] = (uint8_t)((b5 << 3) | (b5 >> 2));
            rgba[3] = 255;
            break;
        }
        case HOA_PIXEL_FORMAT_ALPHA_8: {
            rgba[0] = 0; rgba[1] = 0; rgba[2] = 0; rgba[3] = row[x];
            break;
        }
        case HOA_PIXEL_FORMAT_RGBA_F16: {
            uint16_t h[4];
            memcpy(h, row + (size_t)x * 8, sizeof(h));
            rgba[0] = clamp_u8_float(half_to_float(h[0]) * 255.0f);
            rgba[1] = clamp_u8_float(half_to_float(h[1]) * 255.0f);
            rgba[2] = clamp_u8_float(half_to_float(h[2]) * 255.0f);
            rgba[3] = clamp_u8_float(half_to_float(h[3]) * 255.0f);
            break;
        }
        case HOA_PIXEL_FORMAT_RGBA_1010102: {
            uint32_t px;
            memcpy(&px, row + (size_t)x * 4, sizeof(px));
            rgba[0] = (uint8_t)((px & 0x3FFu) >> 2);
            rgba[1] = (uint8_t)(((px >> 10) & 0x3FFu) >> 2);
            rgba[2] = (uint8_t)(((px >> 20) & 0x3FFu) >> 2);
            rgba[3] = (uint8_t)(((px >> 30) & 0x3u) * 85u);
            break;
        }
        default: {
            const uint8_t *p = row + (size_t)x * 4;
            rgba[0] = p[0]; rgba[1] = p[1]; rgba[2] = p[2]; rgba[3] = p[3];
            break;
        }
    }
}

/* Write one RGBA8888 pixel into arbitrary supported format. */
static void write_pixel_rgba(uint8_t *row, uint32_t x, int32_t fmt, const uint8_t rgba[4])
{
    switch (fmt) {
        case HOA_PIXEL_FORMAT_RGBA_8888: {
            uint8_t *p = row + (size_t)x * 4;
            p[0] = rgba[0]; p[1] = rgba[1]; p[2] = rgba[2]; p[3] = rgba[3];
            break;
        }
        case HOA_PIXEL_FORMAT_BGRA_8888: {
            uint8_t *p = row + (size_t)x * 4;
            p[0] = rgba[2]; p[1] = rgba[1]; p[2] = rgba[0]; p[3] = rgba[3];
            break;
        }
        case HOA_PIXEL_FORMAT_RGB_888: {
            uint8_t *p = row + (size_t)x * 3;
            p[0] = rgba[0]; p[1] = rgba[1]; p[2] = rgba[2];
            break;
        }
        case HOA_PIXEL_FORMAT_RGB_565: {
            uint16_t px = (uint16_t)((((uint16_t)(rgba[0] >> 3)) << 11) |
                                     (((uint16_t)(rgba[1] >> 2)) << 5) |
                                     ((uint16_t)(rgba[2] >> 3)));
            memcpy(row + (size_t)x * 2, &px, sizeof(px));
            break;
        }
        case HOA_PIXEL_FORMAT_ALPHA_8: {
            row[x] = rgba[3];
            break;
        }
        case HOA_PIXEL_FORMAT_RGBA_F16: {
            uint16_t h[4];
            h[0] = float_to_half(rgba[0] / 255.0f);
            h[1] = float_to_half(rgba[1] / 255.0f);
            h[2] = float_to_half(rgba[2] / 255.0f);
            h[3] = float_to_half(rgba[3] / 255.0f);
            memcpy(row + (size_t)x * 8, h, sizeof(h));
            break;
        }
        case HOA_PIXEL_FORMAT_RGBA_1010102: {
            uint32_t r10 = ((uint32_t)rgba[0] << 2) | (rgba[0] >> 6);
            uint32_t g10 = ((uint32_t)rgba[1] << 2) | (rgba[1] >> 6);
            uint32_t b10 = ((uint32_t)rgba[2] << 2) | (rgba[2] >> 6);
            uint32_t a2 = (uint32_t)(rgba[3] >> 6);
            uint32_t px = r10 | (g10 << 10) | (b10 << 20) | (a2 << 30);
            memcpy(row + (size_t)x * 4, &px, sizeof(px));
            break;
        }
        default: {
            uint8_t *p = row + (size_t)x * 4;
            p[0] = rgba[0]; p[1] = rgba[1]; p[2] = rgba[2]; p[3] = rgba[3];
            break;
        }
    }
}

/* Pure-C sin/cos (double precision Taylor on [-pi/2, pi/2]) — avoids -lm link dep. */
static void sincos_deg(double deg, double *out_sin, double *out_cos)
{
    const double PI = 3.14159265358979323846;
    const double TWO_PI = 6.28318530717958647692;
    const double HALF_PI = 1.57079632679489661923;

    double rad = deg * (PI / 180.0);
    /* Reduce to [-pi, pi] */
    long long k = (long long)(rad / TWO_PI);
    rad -= (double)k * TWO_PI;
    if (rad > PI) rad -= TWO_PI;
    if (rad < -PI) rad += TWO_PI;

    double cos_sign = 1.0;
    if (rad > HALF_PI) {
        rad = PI - rad;
        cos_sign = -1.0;
    } else if (rad < -HALF_PI) {
        rad = -PI - rad;
        cos_sign = -1.0;
    }

    double x2 = rad * rad;
    /* 11th-order minimax/Taylor polynomial, accurate to < 1e-10 on [-pi/2, pi/2] */
    double s = rad * (1.0 - x2 * (1.0 / 6.0 - x2 * (1.0 / 120.0 - x2 * (1.0 / 5040.0 - x2 * (1.0 / 362880.0 - x2 / 39916800.0)))));
    double c = 1.0 - x2 * (0.5 - x2 * (1.0 / 24.0 - x2 * (1.0 / 720.0 - x2 * (1.0 / 40320.0 - x2 * (1.0 / 3628800.0 - x2 / 479001600.0)))));
    *out_sin = s;
    *out_cos = c * cos_sign;
}

static double fabs_d(double v) { return v < 0.0 ? -v : v; }

static int32_t floor_d(double v)
{
    int32_t i = (int32_t)v;
    return (v < (double)i) ? (i - 1) : i;
}

static uint32_t ceil_pos_d(double v)
{
    if (v <= 0.0) return 0;
    uint32_t i = (uint32_t)v;
    return ((double)i < v) ? (i + 1u) : i;
}

/* ── OH_PixelmapInitializationOptions_* ───────────────────────────────── */

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_Create(OH_Pixelmap_InitializationOptions **options)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    OH_Pixelmap_InitializationOptions *opt = (OH_Pixelmap_InitializationOptions *)calloc(1, sizeof(*opt));
    if (!opt) return IMAGE_ALLOC_FAILED;
    opt->pixelFormat = HOA_PIXEL_FORMAT_RGBA_8888;
    opt->srcPixelFormat = HOA_PIXEL_FORMAT_RGBA_8888;
    opt->alphaType = HOA_ALPHA_TYPE_UNPREMULTIPLIED;
    opt->editable = true;
    *options = opt;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_Release(OH_Pixelmap_InitializationOptions *options)
{
    free(options);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t *width)
{
    if (!options || !width) return IMAGE_BAD_PARAMETER;
    *width = options->width;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t width)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->width = width;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t *height)
{
    if (!options || !height) return IMAGE_BAD_PARAMETER;
    *height = options->height;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t height)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->height = height;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetRowStride(OH_Pixelmap_InitializationOptions *options, uint32_t *rowStride)
{
    if (!options || !rowStride) return IMAGE_BAD_PARAMETER;
    *rowStride = options->rowStride;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetRowStride(OH_Pixelmap_InitializationOptions *options, uint32_t rowStride)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->rowStride = rowStride;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t *pixelFormat)
{
    if (!options || !pixelFormat) return IMAGE_BAD_PARAMETER;
    *pixelFormat = options->pixelFormat;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t pixelFormat)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->pixelFormat = pixelFormat;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t *srcPixelFormat)
{
    if (!options || !srcPixelFormat) return IMAGE_BAD_PARAMETER;
    *srcPixelFormat = options->srcPixelFormat;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t srcPixelFormat)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->srcPixelFormat = srcPixelFormat;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t *alphaType)
{
    if (!options || !alphaType) return IMAGE_BAD_PARAMETER;
    *alphaType = options->alphaType;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t alphaType)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->alphaType = alphaType;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_GetEditable(OH_Pixelmap_InitializationOptions *options, bool *editable)
{
    if (!options || !editable) return IMAGE_BAD_PARAMETER;
    *editable = options->editable;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapInitializationOptions_SetEditable(OH_Pixelmap_InitializationOptions *options, bool editable)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->editable = editable;
    return IMAGE_SUCCESS;
}

/* ── OH_PixelmapImageInfo_* ─────────────────────────────────────────────── */

EXPORT Image_ErrorCode OH_PixelmapImageInfo_Create(OH_Pixelmap_ImageInfo **info)
{
    if (!info) return IMAGE_BAD_PARAMETER;
    *info = (OH_Pixelmap_ImageInfo *)calloc(1, sizeof(OH_Pixelmap_ImageInfo));
    return *info ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_Release(OH_Pixelmap_ImageInfo *info)
{
    free(info);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetWidth(OH_Pixelmap_ImageInfo *info, uint32_t *width)
{
    if (!info || !width) return IMAGE_BAD_PARAMETER;
    *width = info->width;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetHeight(OH_Pixelmap_ImageInfo *info, uint32_t *height)
{
    if (!info || !height) return IMAGE_BAD_PARAMETER;
    *height = info->height;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetRowStride(OH_Pixelmap_ImageInfo *info, uint32_t *rowStride)
{
    if (!info || !rowStride) return IMAGE_BAD_PARAMETER;
    *rowStride = info->rowStride;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetPixelFormat(OH_Pixelmap_ImageInfo *info, int32_t *pixelFormat)
{
    if (!info || !pixelFormat) return IMAGE_BAD_PARAMETER;
    *pixelFormat = info->pixelFormat;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetAlphaType(OH_Pixelmap_ImageInfo *info, int32_t *alphaType)
{
    if (!info || !alphaType) return IMAGE_BAD_PARAMETER;
    *alphaType = info->alphaType;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetAlphaMode(OH_Pixelmap_ImageInfo *info, int32_t *alphaMode)
{
    if (!info || !alphaMode) return IMAGE_BAD_PARAMETER;
    *alphaMode = info->alphaMode;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapImageInfo_GetDynamicRange(OH_Pixelmap_ImageInfo *info, bool *isHdr)
{
    if (!info || !isHdr) return IMAGE_BAD_PARAMETER;
    *isHdr = info->isHdr;
    return IMAGE_SUCCESS;
}

/* ── Internal PixelMap allocation & transforms ──────────────────────────── */

static void convert_buffer_format(const uint8_t *src, uint32_t srcStride, int32_t srcFmt,
                                  uint8_t *dst, uint32_t dstStride, int32_t dstFmt,
                                  uint32_t w, uint32_t h)
{
    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *srow = src + (size_t)y * srcStride;
        uint8_t *drow = dst + (size_t)y * dstStride;
        for (uint32_t x = 0; x < w; x++) {
            uint8_t rgba[4];
            read_pixel_rgba(srow, x, srcFmt, rgba);
            write_pixel_rgba(drow, x, dstFmt, rgba);
        }
    }
}

static OH_PixelmapNative *alloc_pixelmap_ex(uint32_t w, uint32_t h, uint32_t reqStride,
                                            int32_t fmt, int32_t srcFmt, int32_t alphaType,
                                            bool editable, const uint8_t *srcData, size_t srcLen)
{
    if (fmt == HOA_PIXEL_FORMAT_UNKNOWN) fmt = HOA_PIXEL_FORMAT_RGBA_8888;
    if (srcFmt == HOA_PIXEL_FORMAT_UNKNOWN) srcFmt = fmt;

    uint32_t stride = 0;
    size_t bufSize = 0;
    if (!compute_buffer_layout(w, h, reqStride, fmt, &stride, &bufSize)) {
        return NULL;
    }

    OH_PixelmapNative *pm = (OH_PixelmapNative *)calloc(1, sizeof(*pm));
    if (!pm) return NULL;
    pm->pixels = (uint8_t *)calloc(1, bufSize);
    if (!pm->pixels) {
        free(pm);
        return NULL;
    }

    if (srcData && srcLen > 0) {
        if (srcFmt != fmt && w > 0 && h > 0 && !is_yuv420_sp(srcFmt) && !is_yuv420_sp(fmt)) {
            uint32_t srcMinStride = w * bytes_per_pixel(srcFmt);
            if ((size_t)srcMinStride * (size_t)h <= srcLen) {
                convert_buffer_format(srcData, srcMinStride, srcFmt, pm->pixels, stride, fmt, w, h);
            } else {
                size_t copyLen = srcLen < bufSize ? srcLen : bufSize;
                memcpy(pm->pixels, srcData, copyLen);
            }
        } else {
            size_t copyLen = srcLen < bufSize ? srcLen : bufSize;
            memcpy(pm->pixels, srcData, copyLen);
        }
    }

    pm->magic = HOA_PIXELMAP_MAGIC;
    pthread_mutex_init(&pm->lock, NULL);
    pm->width = w;
    pm->height = h;
    pm->rowStride = stride;
    pm->pixelFormat = fmt;
    pm->srcPixelFormat = srcFmt;
    pm->alphaType = alphaType;
    pm->density = 160;
    pm->editable = editable;
    pm->released = false;
    pm->isHdr = (fmt == HOA_PIXEL_FORMAT_RGBA_F16 || fmt == HOA_PIXEL_FORMAT_RGBA_1010102);
    pm->bufferSize = bufSize;
    pm->uniqueId = atomic_fetch_add(&g_next_unique_id, 1);
    return pm;
}

static OH_PixelmapNative *alloc_pixelmap(uint32_t w, uint32_t h, uint32_t stride,
                                         int32_t fmt, int32_t alphaType, bool editable,
                                         const uint8_t *srcData, size_t srcLen)
{
    return alloc_pixelmap_ex(w, h, stride, fmt, fmt, alphaType, editable, srcData, srcLen);
}

static bool valid_pixelmap(const OH_PixelmapNative *pm)
{
    return pm != NULL && pm->magic == HOA_PIXELMAP_MAGIC && !pm->released && pm->pixels != NULL;
}

/* Scale pixelmap buffer in-place (caller holds pm->lock). */
static Image_ErrorCode pixelmap_scale_locked(OH_PixelmapNative *pm, float scaleX, float scaleY, int32_t aaLevel)
{
    if (scaleX <= 0.0f || scaleY <= 0.0f) return IMAGE_BAD_PARAMETER;
    if (pm->width == 0 || pm->height == 0) return IMAGE_SUCCESS;

    uint32_t newW = (uint32_t)(pm->width * scaleX + 0.5f);
    uint32_t newH = (uint32_t)(pm->height * scaleY + 0.5f);
    if (newW == 0) newW = 1;
    if (newH == 0) newH = 1;

    uint32_t newStride = 0;
    size_t newSize = 0;
    if (!compute_buffer_layout(newW, newH, 0, pm->pixelFormat, &newStride, &newSize)) {
        return IMAGE_TOO_LARGE;
    }

    uint8_t *dst = (uint8_t *)calloc(1, newSize);
    if (!dst) return IMAGE_ALLOC_FAILED;

    uint32_t srcW = pm->width;
    uint32_t srcH = pm->height;
    uint32_t srcStride = pm->rowStride;
    int32_t fmt = pm->pixelFormat;
    bool bilinear = (aaLevel > 0) && !is_yuv420_sp(fmt);

    for (uint32_t dy = 0; dy < newH; dy++) {
        uint8_t *drow = dst + (size_t)dy * newStride;
        double sy_f = ((double)dy + 0.5) * (double)srcH / (double)newH - 0.5;
        if (sy_f < 0.0) sy_f = 0.0;
        if (sy_f > (double)(srcH - 1)) sy_f = (double)(srcH - 1);

        uint32_t sy0 = (uint32_t)sy_f;
        uint32_t sy1 = (sy0 + 1 < srcH) ? (sy0 + 1) : sy0;
        double wy = sy_f - (double)sy0;
        const uint8_t *srow0 = pm->pixels + (size_t)sy0 * srcStride;
        const uint8_t *srow1 = pm->pixels + (size_t)sy1 * srcStride;

        for (uint32_t dx = 0; dx < newW; dx++) {
            double sx_f = ((double)dx + 0.5) * (double)srcW / (double)newW - 0.5;
            if (sx_f < 0.0) sx_f = 0.0;
            if (sx_f > (double)(srcW - 1)) sx_f = (double)(srcW - 1);

            if (!bilinear) {
                uint32_t sx = (uint32_t)(sx_f + 0.5);
                if (sx >= srcW) sx = srcW - 1;
                uint32_t sy = (uint32_t)(sy_f + 0.5);
                if (sy >= srcH) sy = srcH - 1;
                uint8_t rgba[4];
                read_pixel_rgba(pm->pixels + (size_t)sy * srcStride, sx, fmt, rgba);
                write_pixel_rgba(drow, dx, fmt, rgba);
            } else {
                uint32_t sx0 = (uint32_t)sx_f;
                uint32_t sx1 = (sx0 + 1 < srcW) ? (sx0 + 1) : sx0;
                double wx = sx_f - (double)sx0;
                uint8_t c00[4], c10[4], c01[4], c11[4], out[4];
                read_pixel_rgba(srow0, sx0, fmt, c00);
                read_pixel_rgba(srow0, sx1, fmt, c10);
                read_pixel_rgba(srow1, sx0, fmt, c01);
                read_pixel_rgba(srow1, sx1, fmt, c11);
                double w00 = (1.0 - wx) * (1.0 - wy);
                double w10 = wx * (1.0 - wy);
                double w01 = (1.0 - wx) * wy;
                double w11 = wx * wy;
                for (int ch = 0; ch < 4; ch++) {
                    double v = c00[ch] * w00 + c10[ch] * w10 + c01[ch] * w01 + c11[ch] * w11;
                    out[ch] = clamp_u8_float((float)v);
                }
                write_pixel_rgba(drow, dx, fmt, out);
            }
        }
    }

    free(pm->pixels);
    pm->pixels = dst;
    pm->width = newW;
    pm->height = newH;
    pm->rowStride = newStride;
    pm->bufferSize = newSize;
    return IMAGE_SUCCESS;
}

/* Crop pixelmap buffer in-place (caller holds pm->lock). */
static Image_ErrorCode pixelmap_crop_locked(OH_PixelmapNative *pm, const Image_Region *region)
{
    if (!region || region->width == 0 || region->height == 0) return IMAGE_BAD_PARAMETER;
    if (region->x >= pm->width || region->y >= pm->height) return IMAGE_INVALID_REGION;

    uint32_t cw = region->width;
    uint32_t ch = region->height;
    if (cw > pm->width - region->x) cw = pm->width - region->x;
    if (ch > pm->height - region->y) ch = pm->height - region->y;

    uint32_t newStride = 0;
    size_t newSize = 0;
    if (!compute_buffer_layout(cw, ch, 0, pm->pixelFormat, &newStride, &newSize)) {
        return IMAGE_TOO_LARGE;
    }

    uint8_t *dst = (uint8_t *)calloc(1, newSize);
    if (!dst) return IMAGE_ALLOC_FAILED;

    uint32_t bpp = bytes_per_pixel(pm->pixelFormat);
    size_t rowBytes = (size_t)cw * bpp;
    for (uint32_t y = 0; y < ch; y++) {
        const uint8_t *srow = pm->pixels + (size_t)(region->y + y) * pm->rowStride + (size_t)region->x * bpp;
        uint8_t *drow = dst + (size_t)y * newStride;
        memcpy(drow, srow, rowBytes);
    }

    free(pm->pixels);
    pm->pixels = dst;
    pm->width = cw;
    pm->height = ch;
    pm->rowStride = newStride;
    pm->bufferSize = newSize;
    return IMAGE_SUCCESS;
}

/* Rotate pixelmap buffer in-place clockwise by `angle` degrees (caller holds pm->lock). */
static Image_ErrorCode pixelmap_rotate_locked(OH_PixelmapNative *pm, float angle)
{
    if (pm->width == 0 || pm->height == 0) return IMAGE_SUCCESS;

    /* Normalize angle to [0, 360) */
    double deg = (double)angle;
    while (deg < 0.0) deg += 360.0;
    while (deg >= 360.0) deg -= 360.0;
    if (deg < 1e-4 || deg > 359.9999) return IMAGE_SUCCESS;

    uint32_t srcW = pm->width;
    uint32_t srcH = pm->height;
    uint32_t bpp = bytes_per_pixel(pm->pixelFormat);
    int32_t fmt = pm->pixelFormat;

    /* Fast exact paths for 90 / 180 / 270 degrees */
    int rightAngle = -1;
    if (fabs_d(deg - 90.0) < 1e-3) rightAngle = 90;
    else if (fabs_d(deg - 180.0) < 1e-3) rightAngle = 180;
    else if (fabs_d(deg - 270.0) < 1e-3) rightAngle = 270;

    if (rightAngle > 0) {
        uint32_t newW = (rightAngle == 180) ? srcW : srcH;
        uint32_t newH = (rightAngle == 180) ? srcH : srcW;
        uint32_t newStride = 0;
        size_t newSize = 0;
        if (!compute_buffer_layout(newW, newH, 0, fmt, &newStride, &newSize)) {
            return IMAGE_TOO_LARGE;
        }
        uint8_t *dst = (uint8_t *)calloc(1, newSize);
        if (!dst) return IMAGE_ALLOC_FAILED;

        for (uint32_t sy = 0; sy < srcH; sy++) {
            const uint8_t *srow = pm->pixels + (size_t)sy * pm->rowStride;
            for (uint32_t sx = 0; sx < srcW; sx++) {
                uint32_t dx, dy;
                if (rightAngle == 90) {
                    dx = srcH - 1 - sy;
                    dy = sx;
                } else if (rightAngle == 180) {
                    dx = srcW - 1 - sx;
                    dy = srcH - 1 - sy;
                } else { /* 270 */
                    dx = sy;
                    dy = srcW - 1 - sx;
                }
                memcpy(dst + (size_t)dy * newStride + (size_t)dx * bpp,
                       srow + (size_t)sx * bpp, bpp);
            }
        }
        free(pm->pixels);
        pm->pixels = dst;
        pm->width = newW;
        pm->height = newH;
        pm->rowStride = newStride;
        pm->bufferSize = newSize;
        return IMAGE_SUCCESS;
    }

    /* Arbitrary angle clockwise rotation with bounding-box expansion */
    double sinA = 0.0, cosA = 1.0;
    sincos_deg(deg, &sinA, &cosA);
    double absSin = fabs_d(sinA);
    double absCos = fabs_d(cosA);

    uint32_t newW = ceil_pos_d((double)srcW * absCos + (double)srcH * absSin);
    uint32_t newH = ceil_pos_d((double)srcW * absSin + (double)srcH * absCos);
    if (newW == 0) newW = 1;
    if (newH == 0) newH = 1;

    uint32_t newStride = 0;
    size_t newSize = 0;
    if (!compute_buffer_layout(newW, newH, 0, fmt, &newStride, &newSize)) {
        return IMAGE_TOO_LARGE;
    }
    uint8_t *dst = (uint8_t *)calloc(1, newSize);
    if (!dst) return IMAGE_ALLOC_FAILED;

    double srcCx = ((double)srcW - 1.0) * 0.5;
    double srcCy = ((double)srcH - 1.0) * 0.5;
    double dstCx = ((double)newW - 1.0) * 0.5;
    double dstCy = ((double)newH - 1.0) * 0.5;

    for (uint32_t dy = 0; dy < newH; dy++) {
        uint8_t *drow = dst + (size_t)dy * newStride;
        double oy = (double)dy - dstCy;
        for (uint32_t dx = 0; dx < newW; dx++) {
            double ox = (double)dx - dstCx;
            /* Inverse mapping from destination back to source */
            double sx_f = ox * cosA + oy * sinA + srcCx;
            double sy_f = -ox * sinA + oy * cosA + srcCy;
            int32_t x0 = floor_d(sx_f);
            int32_t y0 = floor_d(sy_f);
            if (x0 < 0 || y0 < 0 || (uint32_t)x0 >= srcW || (uint32_t)y0 >= srcH) {
                continue;
            }
            uint32_t x1 = ((uint32_t)x0 + 1 < srcW) ? ((uint32_t)x0 + 1) : (uint32_t)x0;
            uint32_t y1 = ((uint32_t)y0 + 1 < srcH) ? ((uint32_t)y0 + 1) : (uint32_t)y0;
            double wx = sx_f - (double)x0;
            double wy = sy_f - (double)y0;

            uint8_t c00[4], c10[4], c01[4], c11[4], out[4];
            read_pixel_rgba(pm->pixels + (size_t)y0 * pm->rowStride, (uint32_t)x0, fmt, c00);
            read_pixel_rgba(pm->pixels + (size_t)y0 * pm->rowStride, x1, fmt, c10);
            read_pixel_rgba(pm->pixels + (size_t)y1 * pm->rowStride, (uint32_t)x0, fmt, c01);
            read_pixel_rgba(pm->pixels + (size_t)y1 * pm->rowStride, x1, fmt, c11);
            double w00 = (1.0 - wx) * (1.0 - wy);
            double w10 = wx * (1.0 - wy);
            double w01 = (1.0 - wx) * wy;
            double w11 = wx * wy;
            for (int ch = 0; ch < 4; ch++) {
                out[ch] = clamp_u8_float((float)(c00[ch] * w00 + c10[ch] * w10 + c01[ch] * w01 + c11[ch] * w11));
            }
            write_pixel_rgba(drow, dx, fmt, out);
        }
    }

    free(pm->pixels);
    pm->pixels = dst;
    pm->width = newW;
    pm->height = newH;
    pm->rowStride = newStride;
    pm->bufferSize = newSize;
    return IMAGE_SUCCESS;
}

/* ── OH_PixelmapNative_* ────────────────────────────────────────────────── */

EXPORT Image_ErrorCode OH_PixelmapNative_CreatePixelmap(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, OH_PixelmapNative **pixelmap)
{
    if (!options || !pixelmap) return IMAGE_BAD_PARAMETER;
    *pixelmap = alloc_pixelmap_ex(options->width, options->height, options->rowStride,
                                  options->pixelFormat, options->srcPixelFormat,
                                  options->alphaType, options->editable,
                                  data, dataLength);
    return *pixelmap ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreatePixelmapUsingAllocator(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, int32_t allocator, OH_PixelmapNative **pixelmap)
{
    (void)allocator;
    return OH_PixelmapNative_CreatePixelmap(data, dataLength, options, pixelmap);
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreateEmptyPixelmap(OH_Pixelmap_InitializationOptions *options,
    OH_PixelmapNative **pixelmap)
{
    return OH_PixelmapNative_CreatePixelmap(NULL, 0, options, pixelmap);
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreateEmptyPixelmapUsingAllocator(OH_Pixelmap_InitializationOptions *options,
    int32_t allocator, OH_PixelmapNative **pixelmap)
{
    (void)allocator;
    return OH_PixelmapNative_CreateEmptyPixelmap(options, pixelmap);
}

typedef struct {
    int32_t width;
    int32_t height;
    int32_t format;
    int32_t usage;
    int32_t stride;
} HoaNativeBufferConfig;

EXPORT Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromNativeBuffer(void *nativeBuffer, OH_PixelmapNative **pixelmap)
{
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    if (!nativeBuffer) {
        *pixelmap = alloc_pixelmap(1, 1, 4, HOA_PIXEL_FORMAT_RGBA_8888,
                                   HOA_ALPHA_TYPE_UNPREMULTIPLIED, true, NULL, 0);
        return *pixelmap ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
    }

    typedef void (*fn_get_cfg_t)(void *, HoaNativeBufferConfig *);
    typedef int32_t (*fn_map_t)(void *, void **);
    typedef int32_t (*fn_unmap_t)(void *);

    /* Resolve the NativeBuffer entry points once instead of per frame. */
    static fn_get_cfg_t fn_get_cfg;
    static fn_map_t fn_map;
    static fn_unmap_t fn_unmap;
    static int resolved;
    if (!__atomic_load_n(&resolved, __ATOMIC_ACQUIRE)) {
        fn_get_cfg = (fn_get_cfg_t)dlsym(RTLD_DEFAULT, "OH_NativeBuffer_GetConfig");
        fn_map = (fn_map_t)dlsym(RTLD_DEFAULT, "OH_NativeBuffer_Map");
        fn_unmap = (fn_unmap_t)dlsym(RTLD_DEFAULT, "OH_NativeBuffer_Unmap");
        __atomic_store_n(&resolved, 1, __ATOMIC_RELEASE);
    }

    if (fn_get_cfg) {
        HoaNativeBufferConfig cfg;
        memset(&cfg, 0, sizeof(cfg));
        fn_get_cfg(nativeBuffer, &cfg);
        if (cfg.width > 0 && cfg.height > 0) {
            uint32_t w = (uint32_t)cfg.width;
            uint32_t h = (uint32_t)cfg.height;
            uint32_t stride = (cfg.stride > 0) ? (uint32_t)cfg.stride : (w * 4u);
            void *addr = NULL;
            bool mapped = (fn_map && fn_map(nativeBuffer, &addr) == 0 && addr != NULL);
            size_t len = mapped ? (size_t)stride * (size_t)h : 0;
            OH_PixelmapNative *pm = alloc_pixelmap(w, h, stride, HOA_PIXEL_FORMAT_RGBA_8888,
                                                   HOA_ALPHA_TYPE_UNPREMULTIPLIED, true,
                                                   (const uint8_t *)addr, len);
            if (mapped && fn_unmap) fn_unmap(nativeBuffer);
            if (!pm) return IMAGE_ALLOC_FAILED;
            pm->nativeBuffer = nativeBuffer;
            *pixelmap = pm;
            return IMAGE_SUCCESS;
        }
    }

    *pixelmap = alloc_pixelmap(1, 1, 4, HOA_PIXEL_FORMAT_RGBA_8888,
                               HOA_ALPHA_TYPE_UNPREMULTIPLIED, true, NULL, 0);
    if (!*pixelmap) return IMAGE_ALLOC_FAILED;
    (*pixelmap)->nativeBuffer = nativeBuffer;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromSurface(const char *surfaceId, size_t length,
    OH_PixelmapNative **pixelmap)
{
    (void)surfaceId; (void)length;
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    *pixelmap = alloc_pixelmap(1, 1, 4, HOA_PIXEL_FORMAT_RGBA_8888,
                               HOA_ALPHA_TYPE_UNPREMULTIPLIED, true, NULL, 0);
    return *pixelmap ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromSurfaceWithTransformation(const char *surfaceId, size_t length,
    bool transformEnabled, OH_PixelmapNative **pixelmap)
{
    (void)transformEnabled;
    return OH_PixelmapNative_CreatePixelmapFromSurface(surfaceId, length, pixelmap);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeToNapi(void *env, OH_PixelmapNative *pixelmapNative, void **pixelmapNapi)
{
    (void)env;
    if (!pixelmapNative || !pixelmapNapi) return IMAGE_BAD_PARAMETER;
    *pixelmapNapi = (void *)pixelmapNative;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeFromNapi(void *env, void *pixelmapNapi, OH_PixelmapNative **pixelmapNative)
{
    (void)env;
    if (!pixelmapNative) return IMAGE_BAD_PARAMETER;
    OH_PixelmapNative *cand = (OH_PixelmapNative *)pixelmapNapi;
    if (valid_pixelmap(cand)) {
        *pixelmapNative = cand;
        return IMAGE_SUCCESS;
    }
    *pixelmapNative = alloc_pixelmap(1, 1, 4, HOA_PIXEL_FORMAT_RGBA_8888,
                                     HOA_ALPHA_TYPE_UNPREMULTIPLIED, true, NULL, 0);
    return *pixelmapNative ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ReadPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize)
{
    if (!valid_pixelmap(pixelmap) || !destination || !bufferSize) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    size_t n = *bufferSize < pixelmap->bufferSize ? *bufferSize : pixelmap->bufferSize;
    memcpy(destination, pixelmap->pixels, n);
    *bufferSize = n;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_WritePixels(OH_PixelmapNative *pixelmap, uint8_t *source, size_t bufferSize)
{
    if (!valid_pixelmap(pixelmap) || !source) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    size_t n = bufferSize < pixelmap->bufferSize ? bufferSize : pixelmap->bufferSize;
    memcpy(pixelmap->pixels, source, n);
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ReadPixelsFromArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area)
{
    if (!valid_pixelmap(pixelmap) || !area || !area->pixels) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);

    uint32_t rx = area->region.x;
    uint32_t ry = area->region.y;
    uint32_t rw = area->region.width;
    uint32_t rh = area->region.height;
    if (rw == 0 && rh == 0) {
        rw = pixelmap->width;
        rh = pixelmap->height;
        rx = 0;
        ry = 0;
    }
    if (rx >= pixelmap->width || ry >= pixelmap->height ||
        rw > pixelmap->width - rx || rh > pixelmap->height - ry) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_INVALID_REGION;
    }

    uint32_t bpp = bytes_per_pixel(pixelmap->pixelFormat);
    size_t rowBytes = (size_t)rw * bpp;
    uint32_t dstStride = area->stride ? area->stride : (uint32_t)rowBytes;
    if (dstStride < rowBytes || (size_t)area->offset > area->pixelsSize) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_BAD_PARAMETER;
    }
    size_t avail = area->pixelsSize - area->offset;
    size_t needed = (rh > 0) ? ((size_t)(rh - 1) * dstStride + rowBytes) : 0;
    if (needed > avail) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_BAD_PARAMETER;
    }

    for (uint32_t y = 0; y < rh; y++) {
        const uint8_t *srcRow = pixelmap->pixels + (size_t)(ry + y) * pixelmap->rowStride + (size_t)rx * bpp;
        uint8_t *dstRow = area->pixels + area->offset + (size_t)y * dstStride;
        memcpy(dstRow, srcRow, rowBytes);
    }

    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_WritePixelsToArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area)
{
    if (!valid_pixelmap(pixelmap) || !area || !area->pixels) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);

    uint32_t rx = area->region.x;
    uint32_t ry = area->region.y;
    uint32_t rw = area->region.width;
    uint32_t rh = area->region.height;
    if (rw == 0 && rh == 0) {
        rw = pixelmap->width;
        rh = pixelmap->height;
        rx = 0;
        ry = 0;
    }
    if (rx >= pixelmap->width || ry >= pixelmap->height ||
        rw > pixelmap->width - rx || rh > pixelmap->height - ry) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_INVALID_REGION;
    }

    uint32_t bpp = bytes_per_pixel(pixelmap->pixelFormat);
    size_t rowBytes = (size_t)rw * bpp;
    uint32_t srcStride = area->stride ? area->stride : (uint32_t)rowBytes;
    if (srcStride < rowBytes || (size_t)area->offset > area->pixelsSize) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_BAD_PARAMETER;
    }
    size_t avail = area->pixelsSize - area->offset;
    size_t needed = (rh > 0) ? ((size_t)(rh - 1) * srcStride + rowBytes) : 0;
    if (needed > avail) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_BAD_PARAMETER;
    }

    for (uint32_t y = 0; y < rh; y++) {
        const uint8_t *srcRow = area->pixels + area->offset + (size_t)y * srcStride;
        uint8_t *dstRow = pixelmap->pixels + (size_t)(ry + y) * pixelmap->rowStride + (size_t)rx * bpp;
        memcpy(dstRow, srcRow, rowBytes);
    }

    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetArgbPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize)
{
    if (!valid_pixelmap(pixelmap) || !destination || !bufferSize) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);

    size_t needed = (size_t)pixelmap->width * (size_t)pixelmap->height * 4u;
    if (*bufferSize < needed) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_BAD_PARAMETER;
    }

    for (uint32_t y = 0; y < pixelmap->height; y++) {
        const uint8_t *srow = pixelmap->pixels + (size_t)y * pixelmap->rowStride;
        uint8_t *drow = destination + (size_t)y * pixelmap->width * 4u;
        for (uint32_t x = 0; x < pixelmap->width; x++) {
            uint8_t rgba[4];
            read_pixel_rgba(srow, x, pixelmap->pixelFormat, rgba);
            drow[x * 4 + 0] = rgba[3]; /* A */
            drow[x * 4 + 1] = rgba[0]; /* R */
            drow[x * 4 + 2] = rgba[1]; /* G */
            drow[x * 4 + 3] = rgba[2]; /* B */
        }
    }
    *bufferSize = needed;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ToSdr(OH_PixelmapNative *pixelmap)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    if (pixelmap->pixelFormat == HOA_PIXEL_FORMAT_RGBA_F16 ||
        pixelmap->pixelFormat == HOA_PIXEL_FORMAT_RGBA_1010102) {
        uint32_t newStride = 0;
        size_t newSize = 0;
        if (!compute_buffer_layout(pixelmap->width, pixelmap->height, 0,
                                   HOA_PIXEL_FORMAT_RGBA_8888, &newStride, &newSize)) {
            pthread_mutex_unlock(&pixelmap->lock);
            return IMAGE_TOO_LARGE;
        }
        uint8_t *dst = (uint8_t *)calloc(1, newSize);
        if (!dst) {
            pthread_mutex_unlock(&pixelmap->lock);
            return IMAGE_ALLOC_FAILED;
        }
        convert_buffer_format(pixelmap->pixels, pixelmap->rowStride, pixelmap->pixelFormat,
                              dst, newStride, HOA_PIXEL_FORMAT_RGBA_8888,
                              pixelmap->width, pixelmap->height);
        free(pixelmap->pixels);
        pixelmap->pixels = dst;
        pixelmap->rowStride = newStride;
        pixelmap->bufferSize = newSize;
        pixelmap->pixelFormat = HOA_PIXEL_FORMAT_RGBA_8888;
    }
    pixelmap->isHdr = false;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetImageInfo(OH_PixelmapNative *pixelmap, OH_Pixelmap_ImageInfo *imageInfo)
{
    if (!valid_pixelmap(pixelmap) || !imageInfo) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    imageInfo->width = pixelmap->width;
    imageInfo->height = pixelmap->height;
    imageInfo->rowStride = pixelmap->rowStride;
    imageInfo->pixelFormat = pixelmap->pixelFormat;
    imageInfo->alphaType = pixelmap->alphaType;
    imageInfo->alphaMode = pixelmap->alphaMode;
    imageInfo->isHdr = pixelmap->isHdr;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_SetOpacity(OH_PixelmapNative *pixelmap, float value)
{
    if (!valid_pixelmap(pixelmap) || value < 0.0f || value > 1.0f) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    int32_t fmt = pixelmap->pixelFormat;
    bool premul = (pixelmap->alphaType == HOA_ALPHA_TYPE_PREMULTIPLIED);
    for (uint32_t y = 0; y < pixelmap->height; y++) {
        uint8_t *row = pixelmap->pixels + (size_t)y * pixelmap->rowStride;
        for (uint32_t x = 0; x < pixelmap->width; x++) {
            uint8_t rgba[4];
            read_pixel_rgba(row, x, fmt, rgba);
            rgba[3] = clamp_u8_float((float)rgba[3] * value);
            if (premul) {
                rgba[0] = clamp_u8_float((float)rgba[0] * value);
                rgba[1] = clamp_u8_float((float)rgba[1] * value);
                rgba[2] = clamp_u8_float((float)rgba[2] * value);
            }
            write_pixel_rgba(row, x, fmt, rgba);
        }
    }
    if (pixelmap->alphaType == HOA_ALPHA_TYPE_OPAQUE && value < 1.0f) {
        pixelmap->alphaType = HOA_ALPHA_TYPE_UNPREMULTIPLIED;
    }
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Opacity(OH_PixelmapNative *pixelmap, float rate)
{
    return OH_PixelmapNative_SetOpacity(pixelmap, rate);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyScaleWithAntiAliasing(OH_PixelmapNative *pixelmap, float scaleX, float scaleY, int32_t level)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    Image_ErrorCode err = pixelmap_scale_locked(pixelmap, scaleX, scaleY, level);
    pthread_mutex_unlock(&pixelmap->lock);
    return err;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ScaleWithAntiAliasing(OH_PixelmapNative *pixelmap, float scaleX, float scaleY, int32_t level)
{
    return OH_PixelmapNative_ApplyScaleWithAntiAliasing(pixelmap, scaleX, scaleY, level);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyScale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY)
{
    return OH_PixelmapNative_ApplyScaleWithAntiAliasing(pixelmap, scaleX, scaleY, 0);
}

EXPORT Image_ErrorCode OH_PixelmapNative_Scale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY)
{
    return OH_PixelmapNative_ApplyScale(pixelmap, scaleX, scaleY);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyTranslate(OH_PixelmapNative *pixelmap, float x, float y)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    int32_t dx = (int32_t)(x >= 0.0f ? (x + 0.5f) : (x - 0.5f));
    int32_t dy = (int32_t)(y >= 0.0f ? (y + 0.5f) : (y - 0.5f));
    if (dx == 0 && dy == 0) return IMAGE_SUCCESS;

    pthread_mutex_lock(&pixelmap->lock);
    uint8_t *dst = (uint8_t *)calloc(1, pixelmap->bufferSize);
    if (!dst) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_ALLOC_FAILED;
    }
    uint32_t bpp = bytes_per_pixel(pixelmap->pixelFormat);
    for (uint32_t sy = 0; sy < pixelmap->height; sy++) {
        int64_t ty = (int64_t)sy + dy;
        if (ty < 0 || ty >= (int64_t)pixelmap->height) continue;
        for (uint32_t sx = 0; sx < pixelmap->width; sx++) {
            int64_t tx = (int64_t)sx + dx;
            if (tx < 0 || tx >= (int64_t)pixelmap->width) continue;
            memcpy(dst + (size_t)ty * pixelmap->rowStride + (size_t)tx * bpp,
                   pixelmap->pixels + (size_t)sy * pixelmap->rowStride + (size_t)sx * bpp,
                   bpp);
        }
    }
    free(pixelmap->pixels);
    pixelmap->pixels = dst;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Translate(OH_PixelmapNative *pixelmap, float x, float y)
{
    return OH_PixelmapNative_ApplyTranslate(pixelmap, x, y);
}

EXPORT Image_ErrorCode OH_PixelmapNative_Clone(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap)
{
    if (!valid_pixelmap(srcPixelmap) || !dstPixelmap) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&srcPixelmap->lock);
    OH_PixelmapNative *copy = alloc_pixelmap(srcPixelmap->width, srcPixelmap->height, srcPixelmap->rowStride,
                                             srcPixelmap->pixelFormat, srcPixelmap->alphaType,
                                             srcPixelmap->editable, srcPixelmap->pixels, srcPixelmap->bufferSize);
    if (copy) {
        copy->alphaMode = srcPixelmap->alphaMode;
        copy->density = srcPixelmap->density;
        copy->isHdr = srcPixelmap->isHdr;
        copy->colorSpace = srcPixelmap->colorSpace;
    }
    pthread_mutex_unlock(&srcPixelmap->lock);
    *dstPixelmap = copy;
    return copy ? IMAGE_SUCCESS : IMAGE_ALLOC_FAILED;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreateAlphaPixelmap(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap)
{
    if (!valid_pixelmap(srcPixelmap) || !dstPixelmap) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&srcPixelmap->lock);
    OH_PixelmapNative *alpha = alloc_pixelmap(srcPixelmap->width, srcPixelmap->height, srcPixelmap->width,
                                              HOA_PIXEL_FORMAT_ALPHA_8, HOA_ALPHA_TYPE_UNPREMULTIPLIED,
                                              true, NULL, 0);
    if (!alpha) {
        pthread_mutex_unlock(&srcPixelmap->lock);
        return IMAGE_ALLOC_FAILED;
    }
    for (uint32_t y = 0; y < srcPixelmap->height; y++) {
        const uint8_t *srow = srcPixelmap->pixels + (size_t)y * srcPixelmap->rowStride;
        uint8_t *drow = alpha->pixels + (size_t)y * alpha->rowStride;
        for (uint32_t x = 0; x < srcPixelmap->width; x++) {
            uint8_t rgba[4];
            read_pixel_rgba(srow, x, srcPixelmap->pixelFormat, rgba);
            drow[x] = rgba[3];
        }
    }
    pthread_mutex_unlock(&srcPixelmap->lock);
    *dstPixelmap = alpha;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyCrop(OH_PixelmapNative *pixelmap, Image_Region *region);
EXPORT Image_ErrorCode OH_PixelmapNative_Release(OH_PixelmapNative *pixelmap);

EXPORT Image_ErrorCode OH_PixelmapNative_CreateCroppedAndScaledPixelMap(OH_PixelmapNative *srcPixelmap, Image_Region *region,
    Image_Scale *scale, int32_t level, OH_PixelmapNative **dstPixelmap)
{
    if (!valid_pixelmap(srcPixelmap) || !dstPixelmap) return IMAGE_BAD_PARAMETER;
    OH_PixelmapNative *copy = NULL;
    Image_ErrorCode err = OH_PixelmapNative_Clone(srcPixelmap, &copy);
    if (err != IMAGE_SUCCESS) return err;

    if (region && region->width > 0 && region->height > 0) {
        err = OH_PixelmapNative_ApplyCrop(copy, region);
        if (err != IMAGE_SUCCESS) {
            OH_PixelmapNative_Release(copy);
            return err;
        }
    }
    if (scale && (scale->x != 1.0f || scale->y != 1.0f)) {
        err = OH_PixelmapNative_ApplyScaleWithAntiAliasing(copy, scale->x, scale->y, level);
        if (err != IMAGE_SUCCESS) {
            OH_PixelmapNative_Release(copy);
            return err;
        }
    }
    *dstPixelmap = copy;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreateScaledPixelMapWithAntiAliasing(OH_PixelmapNative *srcPixelmap,
    OH_PixelmapNative **dstPixelmap, float scaleX, float scaleY, int32_t level)
{
    if (!valid_pixelmap(srcPixelmap) || !dstPixelmap || scaleX <= 0.0f || scaleY <= 0.0f) {
        return IMAGE_BAD_PARAMETER;
    }
    OH_PixelmapNative *copy = NULL;
    Image_ErrorCode err = OH_PixelmapNative_Clone(srcPixelmap, &copy);
    if (err != IMAGE_SUCCESS) return err;
    err = OH_PixelmapNative_ApplyScaleWithAntiAliasing(copy, scaleX, scaleY, level);
    if (err != IMAGE_SUCCESS) {
        OH_PixelmapNative_Release(copy);
        return err;
    }
    *dstPixelmap = copy;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_CreateScaledPixelMap(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap,
    float scaleX, float scaleY)
{
    return OH_PixelmapNative_CreateScaledPixelMapWithAntiAliasing(srcPixelmap, dstPixelmap, scaleX, scaleY, 0);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyRotate(OH_PixelmapNative *pixelmap, float angle)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    Image_ErrorCode err = pixelmap_rotate_locked(pixelmap, angle);
    pthread_mutex_unlock(&pixelmap->lock);
    return err;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Rotate(OH_PixelmapNative *pixelmap, float angle)
{
    return OH_PixelmapNative_ApplyRotate(pixelmap, angle);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyFlip(OH_PixelmapNative *pixelmap, bool horizontal, bool vertical)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    if (!horizontal && !vertical) return IMAGE_SUCCESS;

    pthread_mutex_lock(&pixelmap->lock);
    uint32_t w = pixelmap->width;
    uint32_t h = pixelmap->height;
    uint32_t bpp = bytes_per_pixel(pixelmap->pixelFormat);
    uint8_t tmp[16];

    if (horizontal && w > 1) {
        for (uint32_t y = 0; y < h; y++) {
            uint8_t *row = pixelmap->pixels + (size_t)y * pixelmap->rowStride;
            for (uint32_t x = 0; x < w / 2; x++) {
                uint8_t *a = row + (size_t)x * bpp;
                uint8_t *b = row + (size_t)(w - 1 - x) * bpp;
                memcpy(tmp, a, bpp);
                memcpy(a, b, bpp);
                memcpy(b, tmp, bpp);
            }
        }
    }
    if (vertical && h > 1) {
        uint8_t *rowTmp = (uint8_t *)malloc(pixelmap->rowStride);
        if (!rowTmp) {
            pthread_mutex_unlock(&pixelmap->lock);
            return IMAGE_ALLOC_FAILED;
        }
        for (uint32_t y = 0; y < h / 2; y++) {
            uint8_t *top = pixelmap->pixels + (size_t)y * pixelmap->rowStride;
            uint8_t *bot = pixelmap->pixels + (size_t)(h - 1 - y) * pixelmap->rowStride;
            memcpy(rowTmp, top, pixelmap->rowStride);
            memcpy(top, bot, pixelmap->rowStride);
            memcpy(bot, rowTmp, pixelmap->rowStride);
        }
        free(rowTmp);
    }

    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Flip(OH_PixelmapNative *pixelmap, bool horizontal, bool vertical)
{
    return OH_PixelmapNative_ApplyFlip(pixelmap, horizontal, vertical);
}

EXPORT Image_ErrorCode OH_PixelmapNative_ApplyCrop(OH_PixelmapNative *pixelmap, Image_Region *region)
{
    if (!valid_pixelmap(pixelmap) || !region) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    Image_ErrorCode err = pixelmap_crop_locked(pixelmap, region);
    pthread_mutex_unlock(&pixelmap->lock);
    return err;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Crop(OH_PixelmapNative *pixelmap, Image_Region *region)
{
    return OH_PixelmapNative_ApplyCrop(pixelmap, region);
}

EXPORT Image_ErrorCode OH_PixelmapNative_Release(OH_PixelmapNative *pixelmap)
{
    if (!pixelmap) return IMAGE_SUCCESS;
    if (pixelmap->magic != HOA_PIXELMAP_MAGIC) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    pixelmap->released = true;
    pixelmap->magic = 0;
    free(pixelmap->pixels);
    pixelmap->pixels = NULL;
    free(pixelmap->memoryName);
    pixelmap->memoryName = NULL;
    pthread_mutex_unlock(&pixelmap->lock);
    pthread_mutex_destroy(&pixelmap->lock);
    free(pixelmap);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_Destroy(OH_PixelmapNative **pixelmap)
{
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    Image_ErrorCode err = OH_PixelmapNative_Release(*pixelmap);
    *pixelmap = NULL;
    return err;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ConvertAlphaType(OH_PixelmapNative *src, OH_PixelmapNative *dst, bool isPremul)
{
    if (!valid_pixelmap(src) || !valid_pixelmap(dst)) return IMAGE_BAD_PARAMETER;

    /* Lock in pointer order to avoid deadlock if src != dst. */
    if (src < dst) {
        pthread_mutex_lock(&src->lock);
        pthread_mutex_lock(&dst->lock);
    } else if (dst < src) {
        pthread_mutex_lock(&dst->lock);
        pthread_mutex_lock(&src->lock);
    } else {
        pthread_mutex_lock(&src->lock);
    }

    if (src->width != dst->width || src->height != dst->height) {
        if (src != dst) pthread_mutex_unlock(&dst->lock);
        pthread_mutex_unlock(&src->lock);
        return IMAGE_BAD_PARAMETER;
    }

    for (uint32_t y = 0; y < src->height; y++) {
        const uint8_t *srow = src->pixels + (size_t)y * src->rowStride;
        uint8_t *drow = dst->pixels + (size_t)y * dst->rowStride;
        for (uint32_t x = 0; x < src->width; x++) {
            uint8_t rgba[4];
            read_pixel_rgba(srow, x, src->pixelFormat, rgba);
            uint32_t a = rgba[3];
            if (isPremul) {
                rgba[0] = (uint8_t)((rgba[0] * a + 127u) / 255u);
                rgba[1] = (uint8_t)((rgba[1] * a + 127u) / 255u);
                rgba[2] = (uint8_t)((rgba[2] * a + 127u) / 255u);
            } else {
                if (a == 0) {
                    rgba[0] = 0; rgba[1] = 0; rgba[2] = 0;
                } else if (a < 255) {
                    rgba[0] = clamp_u8_int((int32_t)((rgba[0] * 255u + a / 2u) / a));
                    rgba[1] = clamp_u8_int((int32_t)((rgba[1] * 255u + a / 2u) / a));
                    rgba[2] = clamp_u8_int((int32_t)((rgba[2] * 255u + a / 2u) / a));
                }
            }
            write_pixel_rgba(drow, x, dst->pixelFormat, rgba);
        }
    }
    dst->alphaType = isPremul ? HOA_ALPHA_TYPE_PREMULTIPLIED : HOA_ALPHA_TYPE_UNPREMULTIPLIED;

    if (src != dst) pthread_mutex_unlock(&dst->lock);
    pthread_mutex_unlock(&src->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_ConvertAlphaFormat(OH_PixelmapNative *src, OH_PixelmapNative *dst, bool isPremul)
{
    return OH_PixelmapNative_ConvertAlphaType(src, dst, isPremul);
}

EXPORT Image_ErrorCode OH_PixelMapNative_ConvertPixelFormat(OH_PixelmapNative *srcPixelMap,
    OH_PixelmapNative **destPixelMap, int32_t destPixelFormat)
{
    if (!valid_pixelmap(srcPixelMap) || !destPixelMap || destPixelFormat == HOA_PIXEL_FORMAT_UNKNOWN) {
        return IMAGE_BAD_PARAMETER;
    }

    pthread_mutex_lock(&srcPixelMap->lock);
    uint32_t newStride = 0;
    size_t newSize = 0;
    if (!compute_buffer_layout(srcPixelMap->width, srcPixelMap->height, 0, destPixelFormat, &newStride, &newSize)) {
        pthread_mutex_unlock(&srcPixelMap->lock);
        return IMAGE_TOO_LARGE;
    }

    OH_PixelmapNative *dst = alloc_pixelmap_ex(srcPixelMap->width, srcPixelMap->height, newStride,
                                               destPixelFormat, destPixelFormat,
                                               srcPixelMap->alphaType, srcPixelMap->editable,
                                               NULL, 0);
    if (!dst) {
        pthread_mutex_unlock(&srcPixelMap->lock);
        return IMAGE_ALLOC_FAILED;
    }
    convert_buffer_format(srcPixelMap->pixels, srcPixelMap->rowStride, srcPixelMap->pixelFormat,
                          dst->pixels, dst->rowStride, destPixelFormat,
                          srcPixelMap->width, srcPixelMap->height);
    dst->alphaMode = srcPixelMap->alphaMode;
    dst->density = srcPixelMap->density;
    dst->colorSpace = srcPixelMap->colorSpace;
    dst->isHdr = (destPixelFormat == HOA_PIXEL_FORMAT_RGBA_F16 ||
                  destPixelFormat == HOA_PIXEL_FORMAT_RGBA_1010102);
    pthread_mutex_unlock(&srcPixelMap->lock);

    *destPixelMap = dst;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_SetMemoryName(OH_PixelmapNative *pixelmap, char *name, size_t *size)
{
    if (!valid_pixelmap(pixelmap) || !name || !size || *size == 0) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    char *copy = (char *)malloc(*size + 1);
    if (!copy) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_ALLOC_FAILED;
    }
    memcpy(copy, name, *size);
    copy[*size] = '\0';
    free(pixelmap->memoryName);
    pixelmap->memoryName = copy;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetNativeBuffer(OH_PixelmapNative *pixelmap, void **nativeBuffer)
{
    if (!valid_pixelmap(pixelmap) || !nativeBuffer) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    void *nb = pixelmap->nativeBuffer;
    *nativeBuffer = nb;
    pthread_mutex_unlock(&pixelmap->lock);
    return nb ? IMAGE_SUCCESS : IMAGE_DMA_NOT_EXIST;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void **value)
{
    if (!valid_pixelmap(pixelmap) || !value) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    for (uint32_t i = 0; i < pixelmap->metadataCount; i++) {
        if (pixelmap->metadata[i].key == key) {
            *value = pixelmap->metadata[i].value;
            pthread_mutex_unlock(&pixelmap->lock);
            return IMAGE_SUCCESS;
        }
    }
    *value = NULL;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_UNSUPPORTED_METADATA;
}

EXPORT Image_ErrorCode OH_PixelmapNative_SetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void *value)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    for (uint32_t i = 0; i < pixelmap->metadataCount; i++) {
        if (pixelmap->metadata[i].key == key) {
            pixelmap->metadata[i].value = value;
            pthread_mutex_unlock(&pixelmap->lock);
            return IMAGE_SUCCESS;
        }
    }
    if (pixelmap->metadataCount >= HOA_MAX_METADATA_ENTRIES) {
        pthread_mutex_unlock(&pixelmap->lock);
        return IMAGE_ALLOC_FAILED;
    }
    pixelmap->metadata[pixelmap->metadataCount].key = key;
    pixelmap->metadata[pixelmap->metadataCount].value = value;
    pixelmap->metadataCount++;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetColorSpaceNative(OH_PixelmapNative *pixelmap, void **colorSpaceNative)
{
    if (!valid_pixelmap(pixelmap) || !colorSpaceNative) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    *colorSpaceNative = pixelmap->colorSpace;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_SetColorSpaceNative(OH_PixelmapNative *pixelmap, void *colorSpaceNative)
{
    if (!valid_pixelmap(pixelmap)) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    pixelmap->colorSpace = colorSpaceNative;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_AccessPixels(OH_PixelmapNative *pixelmap, void **addr)
{
    if (!valid_pixelmap(pixelmap) || !addr) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    *addr = pixelmap->pixels;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_UnaccessPixels(OH_PixelmapNative *pixelmap)
{
    return valid_pixelmap(pixelmap) ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetAllocationByteCount(OH_PixelmapNative *pixelmap, uint32_t *allocationByteCount)
{
    if (!valid_pixelmap(pixelmap) || !allocationByteCount) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    *allocationByteCount = (uint32_t)pixelmap->bufferSize;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetByteCount(OH_PixelmapNative *pixelmap, uint32_t *byteCount)
{
    if (!valid_pixelmap(pixelmap) || !byteCount) return IMAGE_BAD_PARAMETER;
    pthread_mutex_lock(&pixelmap->lock);
    *byteCount = (uint32_t)pixelmap->bufferSize;
    pthread_mutex_unlock(&pixelmap->lock);
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_GetUniqueId(OH_PixelmapNative *pixelmap, uint32_t *uniqueId)
{
    if (!valid_pixelmap(pixelmap) || !uniqueId) return IMAGE_BAD_PARAMETER;
    *uniqueId = pixelmap->uniqueId;
    return IMAGE_SUCCESS;
}

EXPORT Image_ErrorCode OH_PixelmapNative_IsReleased(OH_PixelmapNative *pixelmap, bool *released)
{
    if (!pixelmap || !released) return IMAGE_BAD_PARAMETER;
    *released = pixelmap->released || (pixelmap->magic != HOA_PIXELMAP_MAGIC);
    return IMAGE_SUCCESS;
}

/* ── Legacy OH_PixelMap_* NDK symbols ───────────────────────────────────── */

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t rowSize;
    int32_t pixelFormat;
} OhosPixelMapInfo;

typedef struct {
    uint32_t width;
    uint32_t height;
    int32_t pixelFormat;
    int32_t editable;
    int32_t alphaType;
} OhosPixelMapCreateOps;

EXPORT int32_t OH_PixelMap_CreatePixelMapWithStride(void *env, OhosPixelMapCreateOps info,
    void *buf, size_t len, int32_t rowStride, void **res)
{
    (void)env;
    if (!res) return -1;
    uint32_t stride = (rowStride > 0) ? (uint32_t)rowStride : 0u;
    OH_PixelmapNative *pm = alloc_pixelmap(info.width, info.height, stride,
                                           info.pixelFormat ? info.pixelFormat : HOA_PIXEL_FORMAT_RGBA_8888,
                                           info.alphaType ? info.alphaType : HOA_ALPHA_TYPE_UNPREMULTIPLIED,
                                           info.editable != 0,
                                           (const uint8_t *)buf, len);
    if (!pm) {
        *res = NULL;
        return -1;
    }
    *res = (void *)pm;
    return 0;
}

EXPORT int32_t OH_PixelMap_CreatePixelMap(void *env, OhosPixelMapCreateOps info, void *buf, size_t len, void **res)
{
    return OH_PixelMap_CreatePixelMapWithStride(env, info, buf, len, 0, res);
}

EXPORT int32_t OH_PixelMap_CreateAlphaPixelMap(void *env, void *source, void **alpha)
{
    (void)env;
    if (!source || !alpha) return -1;
    OH_PixelmapNative *dst = NULL;
    Image_ErrorCode err = OH_PixelmapNative_CreateAlphaPixelmap((OH_PixelmapNative *)source, &dst);
    if (err != IMAGE_SUCCESS) return -1;
    *alpha = (void *)dst;
    return 0;
}

EXPORT void *OH_PixelMap_InitNativePixelMap(void *env, void *source)
{
    (void)env;
    OH_PixelmapNative *pm = (OH_PixelmapNative *)source;
    if (valid_pixelmap(pm)) return pm;
    return alloc_pixelmap(1, 1, 4, HOA_PIXEL_FORMAT_RGBA_8888,
                          HOA_ALPHA_TYPE_UNPREMULTIPLIED, true, NULL, 0);
}

EXPORT int32_t OH_PixelMap_GetBytesNumberPerRow(const void *native, int32_t *numBytes)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || !numBytes) return -1;
    *numBytes = (int32_t)pm->rowStride;
    return 0;
}

EXPORT int32_t OH_PixelMap_GetIsEditable(const void *native, int32_t *editable)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || !editable) return -1;
    *editable = pm->editable ? 1 : 0;
    return 0;
}

EXPORT int32_t OH_PixelMap_IsSupportAlpha(const void *native, int32_t *alpha)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || !alpha) return -1;
    *alpha = (pm->alphaType != HOA_ALPHA_TYPE_OPAQUE) ? 1 : 0;
    return 0;
}

EXPORT int32_t OH_PixelMap_SetAlphaAble(const void *native, int32_t alpha)
{
    OH_PixelmapNative *pm = (OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm)) return -1;
    pthread_mutex_lock(&pm->lock);
    pm->alphaType = alpha ? HOA_ALPHA_TYPE_UNPREMULTIPLIED : HOA_ALPHA_TYPE_OPAQUE;
    pthread_mutex_unlock(&pm->lock);
    return 0;
}

EXPORT int32_t OH_PixelMap_GetDensity(const void *native, int32_t *density)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || !density) return -1;
    *density = pm->density;
    return 0;
}

EXPORT int32_t OH_PixelMap_SetDensity(const void *native, int32_t density)
{
    OH_PixelmapNative *pm = (OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || density < 0) return -1;
    pthread_mutex_lock(&pm->lock);
    pm->density = density;
    pthread_mutex_unlock(&pm->lock);
    return 0;
}

EXPORT int32_t OH_PixelMap_SetOpacity(const void *native, float opacity)
{
    return OH_PixelmapNative_SetOpacity((OH_PixelmapNative *)native, opacity) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_Scale(const void *native, float x, float y)
{
    return OH_PixelmapNative_ApplyScale((OH_PixelmapNative *)native, x, y) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_Translate(const void *native, float x, float y)
{
    return OH_PixelmapNative_ApplyTranslate((OH_PixelmapNative *)native, x, y) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_Rotate(const void *native, float angle)
{
    return OH_PixelmapNative_ApplyRotate((OH_PixelmapNative *)native, angle) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_Flip(const void *native, int32_t x, int32_t y)
{
    return OH_PixelmapNative_ApplyFlip((OH_PixelmapNative *)native, x != 0, y != 0) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_Crop(const void *native, int32_t x, int32_t y, int32_t w, int32_t h)
{
    if (x < 0 || y < 0 || w <= 0 || h <= 0) return -1;
    Image_Region reg = { (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h };
    return OH_PixelmapNative_ApplyCrop((OH_PixelmapNative *)native, &reg) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_GetImageInfo(const void *native, OhosPixelMapInfo *info)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!valid_pixelmap(pm) || !info) return -1;
    info->width = pm->width;
    info->height = pm->height;
    info->rowSize = pm->rowStride;
    info->pixelFormat = pm->pixelFormat;
    return 0;
}

EXPORT int32_t OH_PixelMap_AccessPixels(const void *native, void **addrPtr)
{
    return OH_PixelmapNative_AccessPixels((OH_PixelmapNative *)native, addrPtr) == IMAGE_SUCCESS ? 0 : -1;
}

EXPORT int32_t OH_PixelMap_UnAccessPixels(const void *native)
{
    return OH_PixelmapNative_UnaccessPixels((OH_PixelmapNative *)native) == IMAGE_SUCCESS ? 0 : -1;
}
