/*
 * pixelmap_ndk_bridge.c -- OHOS libpixelmap_ndk.z.so bridge for HOA.
 *
 * Provides a real in-memory OH_PixelmapNative / OH_Pixelmap_ImageInfo /
 * OH_Pixelmap_InitializationOptions implementation and exports all symbols
 * from image/pixelmap_native.h plus legacy OH_PixelMap_* APIs.
 */

#include <android/log.h>
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>

#define LOG_TAG "HOA-PIXELMAP"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

typedef int32_t Image_ErrorCode;
#define IMAGE_SUCCESS 0
#define IMAGE_BAD_PARAMETER 401

typedef struct OH_PixelmapNative {
    uint32_t width;
    uint32_t height;
    uint32_t rowStride;
    int32_t pixelFormat;
    int32_t alphaType;
    int32_t srcPixelFormat;
    int32_t alphaMode;
    bool editable;
    bool released;
    uint32_t uniqueId;
    uint8_t *pixels;
    size_t bufferSize;
    void *colorSpace;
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

static uint32_t bytes_per_pixel(int32_t fmt)
{
    switch (fmt) {
        case 2: return 2; /* RGB_565 */
        case 4: return 1; /* ALPHA_8 */
        case 5: return 8; /* RGBA_F16 */
        default: return 4; /* RGBA_8888 / BGRA_8888 */
    }
}

/* ── OH_PixelmapInitializationOptions_* ───────────────────────────────── */

Image_ErrorCode OH_PixelmapInitializationOptions_Create(OH_Pixelmap_InitializationOptions **options)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    OH_Pixelmap_InitializationOptions *opt = (OH_Pixelmap_InitializationOptions *)calloc(1, sizeof(*opt));
    if (!opt) return 62980104;
    opt->pixelFormat = 3; /* PIXEL_FORMAT_RGBA_8888 */
    opt->srcPixelFormat = 3;
    opt->alphaType = 2; /* UNPREMUL */
    opt->editable = true;
    *options = opt;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_Release(OH_Pixelmap_InitializationOptions *options)
{
    free(options);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t *width)
{
    if (!options || !width) return IMAGE_BAD_PARAMETER;
    *width = options->width;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t width)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->width = width;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t *height)
{
    if (!options || !height) return IMAGE_BAD_PARAMETER;
    *height = options->height;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t height)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->height = height;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetRowStride(OH_Pixelmap_InitializationOptions *options, uint32_t *rowStride)
{
    if (!options || !rowStride) return IMAGE_BAD_PARAMETER;
    *rowStride = options->rowStride;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetRowStride(OH_Pixelmap_InitializationOptions *options, uint32_t rowStride)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->rowStride = rowStride;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t *pixelFormat)
{
    if (!options || !pixelFormat) return IMAGE_BAD_PARAMETER;
    *pixelFormat = options->pixelFormat;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t pixelFormat)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->pixelFormat = pixelFormat;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t *srcPixelFormat)
{
    if (!options || !srcPixelFormat) return IMAGE_BAD_PARAMETER;
    *srcPixelFormat = options->srcPixelFormat;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t srcPixelFormat)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->srcPixelFormat = srcPixelFormat;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t *alphaType)
{
    if (!options || !alphaType) return IMAGE_BAD_PARAMETER;
    *alphaType = options->alphaType;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t alphaType)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->alphaType = alphaType;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_GetEditable(OH_Pixelmap_InitializationOptions *options, bool *editable)
{
    if (!options || !editable) return IMAGE_BAD_PARAMETER;
    *editable = options->editable;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapInitializationOptions_SetEditable(OH_Pixelmap_InitializationOptions *options, bool editable)
{
    if (!options) return IMAGE_BAD_PARAMETER;
    options->editable = editable;
    return IMAGE_SUCCESS;
}

/* ── OH_PixelmapImageInfo_* ─────────────────────────────────────────────── */

Image_ErrorCode OH_PixelmapImageInfo_Create(OH_Pixelmap_ImageInfo **info)
{
    if (!info) return IMAGE_BAD_PARAMETER;
    *info = (OH_Pixelmap_ImageInfo *)calloc(1, sizeof(OH_Pixelmap_ImageInfo));
    return *info ? IMAGE_SUCCESS : 62980104;
}

Image_ErrorCode OH_PixelmapImageInfo_Release(OH_Pixelmap_ImageInfo *info)
{
    free(info);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetWidth(OH_Pixelmap_ImageInfo *info, uint32_t *width)
{
    if (!info || !width) return IMAGE_BAD_PARAMETER;
    *width = info->width;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetHeight(OH_Pixelmap_ImageInfo *info, uint32_t *height)
{
    if (!info || !height) return IMAGE_BAD_PARAMETER;
    *height = info->height;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetRowStride(OH_Pixelmap_ImageInfo *info, uint32_t *rowStride)
{
    if (!info || !rowStride) return IMAGE_BAD_PARAMETER;
    *rowStride = info->rowStride;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetPixelFormat(OH_Pixelmap_ImageInfo *info, int32_t *pixelFormat)
{
    if (!info || !pixelFormat) return IMAGE_BAD_PARAMETER;
    *pixelFormat = info->pixelFormat;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetAlphaType(OH_Pixelmap_ImageInfo *info, int32_t *alphaType)
{
    if (!info || !alphaType) return IMAGE_BAD_PARAMETER;
    *alphaType = info->alphaType;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetAlphaMode(OH_Pixelmap_ImageInfo *info, int32_t *alphaMode)
{
    if (!info || !alphaMode) return IMAGE_BAD_PARAMETER;
    *alphaMode = info->alphaMode;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapImageInfo_GetDynamicRange(OH_Pixelmap_ImageInfo *info, bool *isHdr)
{
    if (!info || !isHdr) return IMAGE_BAD_PARAMETER;
    *isHdr = info->isHdr;
    return IMAGE_SUCCESS;
}

/* ── OH_PixelmapNative_* ────────────────────────────────────────────────── */

static OH_PixelmapNative *alloc_pixelmap(uint32_t w, uint32_t h, uint32_t stride,
                                         int32_t fmt, int32_t alphaType, bool editable,
                                         const uint8_t *srcData, size_t srcLen)
{
    OH_PixelmapNative *pm = (OH_PixelmapNative *)calloc(1, sizeof(*pm));
    if (!pm) return NULL;
    uint32_t bpp = bytes_per_pixel(fmt);
    if (stride == 0) stride = w * bpp;
    size_t bufSize = (size_t)stride * (size_t)h;
    if (bufSize == 0) bufSize = 4;
    pm->pixels = (uint8_t *)calloc(1, bufSize);
    if (!pm->pixels) {
        free(pm);
        return NULL;
    }
    if (srcData && srcLen > 0) {
        size_t copyLen = srcLen < bufSize ? srcLen : bufSize;
        memcpy(pm->pixels, srcData, copyLen);
    }
    pm->width = w;
    pm->height = h;
    pm->rowStride = stride;
    pm->pixelFormat = fmt;
    pm->alphaType = alphaType;
    pm->editable = editable;
    pm->released = false;
    pm->bufferSize = bufSize;
    pm->uniqueId = atomic_fetch_add(&g_next_unique_id, 1);
    return pm;
}

Image_ErrorCode OH_PixelmapNative_CreatePixelmap(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, OH_PixelmapNative **pixelmap)
{
    if (!options || !pixelmap) return IMAGE_BAD_PARAMETER;
    *pixelmap = alloc_pixelmap(options->width, options->height, options->rowStride,
                               options->pixelFormat, options->alphaType, options->editable,
                               data, dataLength);
    return *pixelmap ? IMAGE_SUCCESS : 62980104;
}

Image_ErrorCode OH_PixelmapNative_CreatePixelmapUsingAllocator(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, int32_t allocator, OH_PixelmapNative **pixelmap)
{
    (void)allocator;
    return OH_PixelmapNative_CreatePixelmap(data, dataLength, options, pixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreateEmptyPixelmap(OH_Pixelmap_InitializationOptions *options,
    OH_PixelmapNative **pixelmap)
{
    return OH_PixelmapNative_CreatePixelmap(NULL, 0, options, pixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreateEmptyPixelmapUsingAllocator(OH_Pixelmap_InitializationOptions *options,
    int32_t allocator, OH_PixelmapNative **pixelmap)
{
    (void)allocator;
    return OH_PixelmapNative_CreateEmptyPixelmap(options, pixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromNativeBuffer(void *nativeBuffer, OH_PixelmapNative **pixelmap)
{
    (void)nativeBuffer;
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    *pixelmap = alloc_pixelmap(1, 1, 4, 3, 2, true, NULL, 0);
    return *pixelmap ? IMAGE_SUCCESS : 62980104;
}

Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromSurface(const char *surfaceId, size_t length,
    OH_PixelmapNative **pixelmap)
{
    (void)surfaceId; (void)length;
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    *pixelmap = alloc_pixelmap(1, 1, 4, 3, 2, true, NULL, 0);
    return *pixelmap ? IMAGE_SUCCESS : 62980104;
}

Image_ErrorCode OH_PixelmapNative_CreatePixelmapFromSurfaceWithTransformation(const char *surfaceId, size_t length,
    bool transformEnabled, OH_PixelmapNative **pixelmap)
{
    (void)transformEnabled;
    return OH_PixelmapNative_CreatePixelmapFromSurface(surfaceId, length, pixelmap);
}

Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeToNapi(void *env, OH_PixelmapNative *pixelmapNative, void **pixelmapNapi)
{
    (void)env; (void)pixelmapNative;
    if (pixelmapNapi) *pixelmapNapi = NULL;
    LOGW("OH_PixelmapNative_ConvertPixelmapNativeToNapi: stub");
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeFromNapi(void *env, void *pixelmapNapi, OH_PixelmapNative **pixelmapNative)
{
    (void)env; (void)pixelmapNapi;
    if (!pixelmapNative) return IMAGE_BAD_PARAMETER;
    *pixelmapNative = alloc_pixelmap(1, 1, 4, 3, 2, true, NULL, 0);
    LOGW("OH_PixelmapNative_ConvertPixelmapNativeFromNapi: stub");
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ReadPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize)
{
    if (!pixelmap || !destination || !bufferSize) return IMAGE_BAD_PARAMETER;
    size_t n = *bufferSize < pixelmap->bufferSize ? *bufferSize : pixelmap->bufferSize;
    memcpy(destination, pixelmap->pixels, n);
    *bufferSize = n;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_WritePixels(OH_PixelmapNative *pixelmap, uint8_t *source, size_t bufferSize)
{
    if (!pixelmap || !source) return IMAGE_BAD_PARAMETER;
    size_t n = bufferSize < pixelmap->bufferSize ? bufferSize : pixelmap->bufferSize;
    memcpy(pixelmap->pixels, source, n);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ReadPixelsFromArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area)
{
    if (!pixelmap || !area || !area->pixels) return IMAGE_BAD_PARAMETER;
    size_t n = area->pixelsSize < pixelmap->bufferSize ? area->pixelsSize : pixelmap->bufferSize;
    memcpy(area->pixels, pixelmap->pixels, n);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_WritePixelsToArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area)
{
    if (!pixelmap || !area || !area->pixels) return IMAGE_BAD_PARAMETER;
    size_t n = area->pixelsSize < pixelmap->bufferSize ? area->pixelsSize : pixelmap->bufferSize;
    memcpy(pixelmap->pixels, area->pixels, n);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_GetArgbPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize)
{
    return OH_PixelmapNative_ReadPixels(pixelmap, destination, bufferSize);
}

Image_ErrorCode OH_PixelmapNative_ToSdr(OH_PixelmapNative *pixelmap)
{
    return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER;
}

Image_ErrorCode OH_PixelmapNative_GetImageInfo(OH_PixelmapNative *pixelmap, OH_Pixelmap_ImageInfo *imageInfo)
{
    if (!pixelmap || !imageInfo) return IMAGE_BAD_PARAMETER;
    imageInfo->width = pixelmap->width;
    imageInfo->height = pixelmap->height;
    imageInfo->rowStride = pixelmap->rowStride;
    imageInfo->pixelFormat = pixelmap->pixelFormat;
    imageInfo->alphaType = pixelmap->alphaType;
    imageInfo->alphaMode = pixelmap->alphaMode;
    imageInfo->isHdr = false;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_SetOpacity(OH_PixelmapNative *pixelmap, float value) { (void)value; return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER; }
Image_ErrorCode OH_PixelmapNative_Opacity(OH_PixelmapNative *pixelmap, float rate) { return OH_PixelmapNative_SetOpacity(pixelmap, rate); }
Image_ErrorCode OH_PixelmapNative_ApplyScale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY)
{
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    if (scaleX > 0) pixelmap->width = (uint32_t)(pixelmap->width * scaleX);
    if (scaleY > 0) pixelmap->height = (uint32_t)(pixelmap->height * scaleY);
    return IMAGE_SUCCESS;
}
Image_ErrorCode OH_PixelmapNative_Scale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY) { return OH_PixelmapNative_ApplyScale(pixelmap, scaleX, scaleY); }
Image_ErrorCode OH_PixelmapNative_ApplyScaleWithAntiAliasing(OH_PixelmapNative *pixelmap, float scaleX, float scaleY, int32_t level) { (void)level; return OH_PixelmapNative_ApplyScale(pixelmap, scaleX, scaleY); }
Image_ErrorCode OH_PixelmapNative_ScaleWithAntiAliasing(OH_PixelmapNative *pixelmap, float scaleX, float scaleY, int32_t level) { return OH_PixelmapNative_ApplyScaleWithAntiAliasing(pixelmap, scaleX, scaleY, level); }
Image_ErrorCode OH_PixelmapNative_ApplyTranslate(OH_PixelmapNative *pixelmap, float x, float y) { (void)x; (void)y; return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER; }
Image_ErrorCode OH_PixelmapNative_Translate(OH_PixelmapNative *pixelmap, float x, float y) { return OH_PixelmapNative_ApplyTranslate(pixelmap, x, y); }

Image_ErrorCode OH_PixelmapNative_Clone(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap)
{
    if (!srcPixelmap || !dstPixelmap) return IMAGE_BAD_PARAMETER;
    *dstPixelmap = alloc_pixelmap(srcPixelmap->width, srcPixelmap->height, srcPixelmap->rowStride,
                                  srcPixelmap->pixelFormat, srcPixelmap->alphaType, srcPixelmap->editable,
                                  srcPixelmap->pixels, srcPixelmap->bufferSize);
    return *dstPixelmap ? IMAGE_SUCCESS : 62980104;
}

Image_ErrorCode OH_PixelmapNative_CreateAlphaPixelmap(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap)
{
    return OH_PixelmapNative_Clone(srcPixelmap, dstPixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreateCroppedAndScaledPixelMap(OH_PixelmapNative *srcPixelmap, Image_Region *region,
    Image_Scale *scale, int32_t level, OH_PixelmapNative **dstPixelmap)
{
    (void)region; (void)scale; (void)level;
    return OH_PixelmapNative_Clone(srcPixelmap, dstPixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreateScaledPixelMap(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap,
    float scaleX, float scaleY)
{
    (void)scaleX; (void)scaleY;
    return OH_PixelmapNative_Clone(srcPixelmap, dstPixelmap);
}

Image_ErrorCode OH_PixelmapNative_CreateScaledPixelMapWithAntiAliasing(OH_PixelmapNative *srcPixelmap,
    OH_PixelmapNative **dstPixelmap, float scaleX, float scaleY, int32_t level)
{
    (void)level;
    return OH_PixelmapNative_CreateScaledPixelMap(srcPixelmap, dstPixelmap, scaleX, scaleY);
}

Image_ErrorCode OH_PixelmapNative_ApplyRotate(OH_PixelmapNative *pixelmap, float angle) { (void)angle; return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER; }
Image_ErrorCode OH_PixelmapNative_Rotate(OH_PixelmapNative *pixelmap, float angle) { return OH_PixelmapNative_ApplyRotate(pixelmap, angle); }
Image_ErrorCode OH_PixelmapNative_ApplyFlip(OH_PixelmapNative *pixelmap, bool horizontal, bool vertical) { (void)horizontal; (void)vertical; return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER; }
Image_ErrorCode OH_PixelmapNative_Flip(OH_PixelmapNative *pixelmap, bool horizontal, bool vertical) { return OH_PixelmapNative_ApplyFlip(pixelmap, horizontal, vertical); }
Image_ErrorCode OH_PixelmapNative_ApplyCrop(OH_PixelmapNative *pixelmap, Image_Region *region) { (void)region; return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER; }
Image_ErrorCode OH_PixelmapNative_Crop(OH_PixelmapNative *pixelmap, Image_Region *region) { return OH_PixelmapNative_ApplyCrop(pixelmap, region); }

Image_ErrorCode OH_PixelmapNative_Release(OH_PixelmapNative *pixelmap)
{
    if (!pixelmap) return IMAGE_SUCCESS;
    pixelmap->released = true;
    free(pixelmap->pixels);
    pixelmap->pixels = NULL;
    free(pixelmap);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_Destroy(OH_PixelmapNative **pixelmap)
{
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    OH_PixelmapNative_Release(*pixelmap);
    *pixelmap = NULL;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ConvertAlphaType(OH_PixelmapNative *src, OH_PixelmapNative *dst, bool isPremul)
{
    (void)isPremul;
    if (!src || !dst) return IMAGE_BAD_PARAMETER;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ConvertAlphaFormat(OH_PixelmapNative *src, OH_PixelmapNative *dst, bool isPremul)
{
    return OH_PixelmapNative_ConvertAlphaType(src, dst, isPremul);
}

Image_ErrorCode OH_PixelMapNative_ConvertPixelFormat(OH_PixelmapNative *src, OH_PixelmapNative *dst, int32_t dstFormat)
{
    (void)dstFormat;
    if (!src || !dst) return IMAGE_BAD_PARAMETER;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_SetMemoryName(OH_PixelmapNative *pixelmap, char *name, size_t *size)
{
    (void)name; (void)size;
    return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER;
}

Image_ErrorCode OH_PixelmapNative_GetNativeBuffer(OH_PixelmapNative *pixelmap, void **nativeBuffer)
{
    (void)pixelmap;
    if (nativeBuffer) *nativeBuffer = NULL;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_GetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void **value)
{
    (void)pixelmap; (void)key;
    if (value) *value = NULL;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_SetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void *value)
{
    (void)pixelmap; (void)key; (void)value;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_GetColorSpaceNative(OH_PixelmapNative *pixelmap, void **colorSpaceNative)
{
    if (!pixelmap || !colorSpaceNative) return IMAGE_BAD_PARAMETER;
    *colorSpaceNative = pixelmap->colorSpace;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_SetColorSpaceNative(OH_PixelmapNative *pixelmap, void *colorSpaceNative)
{
    if (!pixelmap) return IMAGE_BAD_PARAMETER;
    pixelmap->colorSpace = colorSpaceNative;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_AccessPixels(OH_PixelmapNative *pixelmap, void **addr)
{
    if (!pixelmap || !addr) return IMAGE_BAD_PARAMETER;
    *addr = pixelmap->pixels;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_UnaccessPixels(OH_PixelmapNative *pixelmap)
{
    return pixelmap ? IMAGE_SUCCESS : IMAGE_BAD_PARAMETER;
}

Image_ErrorCode OH_PixelmapNative_GetAllocationByteCount(OH_PixelmapNative *pixelmap, uint32_t *allocationByteCount)
{
    if (!pixelmap || !allocationByteCount) return IMAGE_BAD_PARAMETER;
    *allocationByteCount = (uint32_t)pixelmap->bufferSize;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_GetByteCount(OH_PixelmapNative *pixelmap, uint32_t *byteCount)
{
    return OH_PixelmapNative_GetAllocationByteCount(pixelmap, byteCount);
}

Image_ErrorCode OH_PixelmapNative_GetUniqueId(OH_PixelmapNative *pixelmap, uint32_t *uniqueId)
{
    if (!pixelmap || !uniqueId) return IMAGE_BAD_PARAMETER;
    *uniqueId = pixelmap->uniqueId;
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_IsReleased(OH_PixelmapNative *pixelmap, bool *released)
{
    if (!pixelmap || !released) return IMAGE_BAD_PARAMETER;
    *released = pixelmap->released;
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

int32_t OH_PixelMap_CreatePixelMap(void *env, OhosPixelMapCreateOps info, void *buf, size_t len, void **res)
{
    (void)env; (void)buf; (void)len; (void)res;
    LOGW("OH_PixelMap_CreatePixelMap: legacy stub (%ux%u)", info.width, info.height);
    return 0;
}

int32_t OH_PixelMap_CreatePixelMapWithStride(void *env, OhosPixelMapCreateOps info,
    void *buf, size_t len, int32_t rowStride, void **res)
{
    (void)env; (void)buf; (void)len; (void)res;
    LOGW("OH_PixelMap_CreatePixelMapWithStride: legacy stub (%ux%u stride=%d)",
         info.width, info.height, rowStride);
    return 0;
}

int32_t OH_PixelMap_CreateAlphaPixelMap(void *env, void *source, void **alpha)
{
    (void)env; (void)source; (void)alpha;
    return 0;
}

void *OH_PixelMap_InitNativePixelMap(void *env, void *source)
{
    (void)env; (void)source;
    return alloc_pixelmap(1, 1, 4, 3, 2, true, NULL, 0);
}

int32_t OH_PixelMap_GetBytesNumberPerRow(const void *native, int32_t *numBytes)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!pm || !numBytes) return -1;
    *numBytes = (int32_t)pm->rowStride;
    return 0;
}

int32_t OH_PixelMap_GetIsEditable(const void *native, int32_t *editable)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!pm || !editable) return -1;
    *editable = pm->editable ? 1 : 0;
    return 0;
}

int32_t OH_PixelMap_IsSupportAlpha(const void *native, int32_t *alpha)
{
    (void)native;
    if (alpha) *alpha = 1;
    return 0;
}

int32_t OH_PixelMap_SetAlphaAble(const void *native, int32_t alpha) { (void)native; (void)alpha; return 0; }
int32_t OH_PixelMap_GetDensity(const void *native, int32_t *density) { (void)native; if (density) *density = 160; return 0; }
int32_t OH_PixelMap_SetDensity(const void *native, int32_t density) { (void)native; (void)density; return 0; }
int32_t OH_PixelMap_SetOpacity(const void *native, float opacity) { (void)native; (void)opacity; return 0; }

int32_t OH_PixelMap_Scale(const void *native, float x, float y)
{
    return OH_PixelmapNative_ApplyScale((OH_PixelmapNative *)native, x, y);
}

int32_t OH_PixelMap_Translate(const void *native, float x, float y) { (void)native; (void)x; (void)y; return 0; }
int32_t OH_PixelMap_Rotate(const void *native, float angle) { (void)native; (void)angle; return 0; }
int32_t OH_PixelMap_Flip(const void *native, int32_t x, int32_t y) { (void)native; (void)x; (void)y; return 0; }
int32_t OH_PixelMap_Crop(const void *native, int32_t x, int32_t y, int32_t w, int32_t h) { (void)native; (void)x; (void)y; (void)w; (void)h; return 0; }

int32_t OH_PixelMap_GetImageInfo(const void *native, OhosPixelMapInfo *info)
{
    const OH_PixelmapNative *pm = (const OH_PixelmapNative *)native;
    if (!pm || !info) return -1;
    info->width = pm->width;
    info->height = pm->height;
    info->rowSize = pm->rowStride;
    info->pixelFormat = pm->pixelFormat;
    return 0;
}

int32_t OH_PixelMap_AccessPixels(const void *native, void **addrPtr)
{
    return OH_PixelmapNative_AccessPixels((OH_PixelmapNative *)native, addrPtr);
}

int32_t OH_PixelMap_UnAccessPixels(const void *native)
{
    return OH_PixelmapNative_UnaccessPixels((OH_PixelmapNative *)native);
}
