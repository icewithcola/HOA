/*
 * hoa_pixelmap_types.h -- layout shared by the C pixelmap bridge
 * (pixelmap_ndk_bridge.c) and its C++ ArkUI-X interop shim
 * (pixelmap_napi_bridge.cpp).
 *
 * ArkUI-X's C++ class ``OHOS::Media::OH_PixelmapNative`` is literally
 *   struct OH_PixelmapNative { std::shared_ptr<Media::PixelMap> pixelmap_; };
 * and the OH_ArkUI_* NDK entry points (e.g.
 * OH_ArkUI_DrawableDescriptor_CreateFromPixelMap) read that first 16-byte
 * field as a libc++ shared_ptr { ptr, control_block }.
 *
 * Our bridge keeps its own (richer) bookkeeping, but the object handed to
 * ArkUI-X MUST begin with a real shared_ptr.  That slot lives at offset 0
 * (``cppPixmap``) and is managed by the C++ shim; the C side only ever
 * zero-initialises it and, on release, asks the shim to drop it.
 */
#ifndef HOA_PIXELMAP_TYPES_H
#define HOA_PIXELMAP_TYPES_H

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define HOA_PIXELMAP_MAGIC 0x504D4150u /* 'PMAP' */
#define HOA_MAX_METADATA_ENTRIES 16

/* Size of std::shared_ptr<Media::PixelMap> (two pointers on aarch64). */
#define HOA_CPP_SHARED_PTR_WORDS 2

typedef struct {
    int32_t key;
    void *value;
} PixelmapMetadataEntry;

typedef struct OH_PixelmapNative {
    /* MUST stay first: ArkUI-X reads this as std::shared_ptr<Media::PixelMap>. */
    void *cppPixmap[HOA_CPP_SHARED_PTR_WORDS];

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

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t Image_ErrorCode;
#ifndef IMAGE_SUCCESS
#define IMAGE_SUCCESS 0
#define IMAGE_BAD_PARAMETER 401
#define IMAGE_ALLOC_FAILED 7600301
#endif

/* Provided by pixelmap_ndk_bridge.c. */
Image_ErrorCode OH_PixelmapNative_CreatePixelmap(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, OH_PixelmapNative **pixelmap);

/* Implemented by pixelmap_napi_bridge.cpp (weakly referenced from the C
 * bridge so the pure-C host test still links without it). */
void hoa_pixelmap_cpp_sync(OH_PixelmapNative *pm);
void hoa_pixelmap_cpp_release(OH_PixelmapNative *pm);

#ifdef __cplusplus
}
#endif

#endif /* HOA_PIXELMAP_TYPES_H */
