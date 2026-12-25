/*
 * pixelmap_napi_bridge.cpp -- ArkUI-X interop for HOA's pixelmap NDK bridge.
 *
 * ArkUI-X's OH_PixelmapNative is a C++ class whose only member is
 *   std::shared_ptr<OHOS::Media::PixelMap> pixelmap_;
 * and every OH_ArkUI_* / image NDK entry point that accepts an
 * OH_PixelmapNative* (e.g. OH_ArkUI_DrawableDescriptor_CreateFromPixelMap)
 * calls pixelMap->GetInnerPixelmap() on it, i.e. reads the first 16 bytes as
 * a libc++ shared_ptr.
 *
 * HOA's NDK implementation (pixelmap_ndk_bridge.c) is a plain C struct, so
 * the shared_ptr slot has to be maintained from C++.  This file:
 *   - keeps `OH_PixelmapNative::cppPixmap` populated with a real
 *     Media::PixelMap mirroring the C struct's pixel buffer, and clears it
 *     on release;
 *   - implements OH_PixelmapNative_ConvertPixelmapNativeToNapi /
 *     FromNapi by going through ArkUI-X's own PixelMapNapi so JS sees a
 *     genuine PixelMap object instead of a raw struct pointer.
 */
#include "hoa_pixelmap_types.h"

#include <android/log.h>
#include <new>

#include "pixel_map.h"
#include "pixel_map_napi.h"
#include "image_type.h"

#define LOG_TAG "HOA-PIXELMAP"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {

using MediaPixelMap = OHOS::Media::PixelMap;
using MediaPixelMapPtr = std::shared_ptr<MediaPixelMap>;

/* The 16-byte slot at the front of OH_PixelmapNative.  The C bridge
 * calloc()s the struct, and a zeroed libc++ shared_ptr IS a valid empty
 * shared_ptr, so it is safe to assign to it without placement new. */
inline MediaPixelMapPtr *cpp_slot(OH_PixelmapNative *pm)
{
    return reinterpret_cast<MediaPixelMapPtr *>(pm->cppPixmap);
}

MediaPixelMapPtr build_media_pixelmap(const OH_PixelmapNative *pm)
{
    if (pm == nullptr || pm->pixels == nullptr || pm->width == 0 || pm->height == 0) {
        return nullptr;
    }
    OHOS::Media::InitializationOptions opts;
    opts.size.width = static_cast<int32_t>(pm->width);
    opts.size.height = static_cast<int32_t>(pm->height);
    auto fmt = static_cast<OHOS::Media::PixelFormat>(pm->pixelFormat);
    if (fmt == OHOS::Media::PixelFormat::UNKNOWN) {
        fmt = OHOS::Media::PixelFormat::RGBA_8888;
    }
    opts.srcPixelFormat = fmt;
    opts.pixelFormat = fmt;
    opts.alphaType = static_cast<OHOS::Media::AlphaType>(pm->alphaType);
    opts.srcRowStride = static_cast<int32_t>(pm->rowStride);
    opts.editable = pm->editable;
    opts.allocatorType = OHOS::Media::AllocatorType::HEAP_ALLOC;

    auto result = MediaPixelMap::CreateFromPixels(
        pm->pixels, static_cast<uint32_t>(pm->bufferSize), opts);
    if (result.first == nullptr) {
        LOGW("CreateFromPixels failed (%dx%d fmt=%d stride=%u bytes=%zu) rc=%d",
             pm->width, pm->height, pm->pixelFormat, pm->rowStride, pm->bufferSize,
             result.second);
        return nullptr;
    }
    return MediaPixelMapPtr(std::move(result.first));
}

} // namespace

extern "C" {

/* Called by the C bridge after allocating or mutating a pixelmap so the
 * shared_ptr ArkUI-X reads always mirrors the current buffer. */
void hoa_pixelmap_cpp_sync(OH_PixelmapNative *pm)
{
    if (pm == nullptr) {
        return;
    }
    MediaPixelMapPtr *slot = cpp_slot(pm);
    MediaPixelMapPtr fresh = build_media_pixelmap(pm);
    if (pm->cppPixmap[0] != nullptr) {
        /* Slot already holds a live shared_ptr: replace it. */
        *slot = std::move(fresh);
    } else if (fresh) {
        /* First publish: construct the shared_ptr in place (the C bridge
         * calloc()s the struct, so the slot is all-zero, not a live object). */
        new (slot) MediaPixelMapPtr(std::move(fresh));
    }
}

/* Called right before the C bridge frees the struct. */
void hoa_pixelmap_cpp_release(OH_PixelmapNative *pm)
{
    if (pm == nullptr) {
        return;
    }
    MediaPixelMapPtr *slot = cpp_slot(pm);
    if (pm->cppPixmap[0] != nullptr) {
        slot->~shared_ptr();
    }
    memset(pm->cppPixmap, 0, sizeof(pm->cppPixmap));
}

Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeToNapi(void *env,
    OH_PixelmapNative *pixelmapNative, void **pixelmapNapi)
{
    if (pixelmapNative == nullptr || pixelmapNapi == nullptr) {
        return IMAGE_BAD_PARAMETER;
    }
    napi_env napiEnv = reinterpret_cast<napi_env>(env);
    if (napiEnv == nullptr) {
        return IMAGE_BAD_PARAMETER;
    }
    MediaPixelMapPtr *slot = cpp_slot(pixelmapNative);
    if (!*slot) {
        hoa_pixelmap_cpp_sync(pixelmapNative);
    }
    if (!*slot) {
        return IMAGE_BAD_PARAMETER;
    }
    napi_value jsPixelMap =
        OHOS::Media::PixelMapNapi::CreatePixelMap(napiEnv, *slot);
    if (jsPixelMap == nullptr) {
        LOGW("PixelMapNapi::CreatePixelMap failed");
        return IMAGE_ALLOC_FAILED;
    }
    *pixelmapNapi = reinterpret_cast<void *>(jsPixelMap);
    return IMAGE_SUCCESS;
}

Image_ErrorCode OH_PixelmapNative_ConvertPixelmapNativeFromNapi(void *env,
    void *pixelmapNapi, OH_PixelmapNative **pixelmapNative)
{
    if (pixelmapNative == nullptr) {
        return IMAGE_BAD_PARAMETER;
    }
    napi_env napiEnv = reinterpret_cast<napi_env>(env);
    napi_value jsPixelMap = reinterpret_cast<napi_value>(pixelmapNapi);
    if (napiEnv == nullptr || jsPixelMap == nullptr) {
        return IMAGE_BAD_PARAMETER;
    }
    std::shared_ptr<MediaPixelMap> mediaPm =
        OHOS::Media::PixelMapNapi::GetPixelMap(napiEnv, jsPixelMap);
    if (!mediaPm) {
        LOGW("PixelMapNapi::GetPixelMap returned null");
        return IMAGE_BAD_PARAMETER;
    }

    int32_t width = mediaPm->GetWidth();
    int32_t height = mediaPm->GetHeight();
    int32_t rowStride = mediaPm->GetRowStride();
    const uint8_t *pixels = mediaPm->GetPixels();
    if (width <= 0 || height <= 0 || pixels == nullptr) {
        return IMAGE_BAD_PARAMETER;
    }
    if (rowStride <= 0) {
        rowStride = width * 4;
    }

    OH_Pixelmap_InitializationOptions opts;
    memset(&opts, 0, sizeof(opts));
    opts.width = static_cast<uint32_t>(width);
    opts.height = static_cast<uint32_t>(height);
    opts.rowStride = static_cast<uint32_t>(rowStride);
    opts.pixelFormat = static_cast<int32_t>(mediaPm->GetPixelFormat());
    opts.srcPixelFormat = opts.pixelFormat;
    opts.alphaType = static_cast<int32_t>(mediaPm->GetAlphaType());
    opts.editable = true;

    size_t byteCount = static_cast<size_t>(mediaPm->GetByteCount());
    if (byteCount == 0) {
        byteCount = static_cast<size_t>(rowStride) * static_cast<size_t>(height);
    }
    Image_ErrorCode rc = OH_PixelmapNative_CreatePixelmap(
        const_cast<uint8_t *>(pixels), byteCount, &opts, pixelmapNative);
    return rc;
}

} // extern "C"
