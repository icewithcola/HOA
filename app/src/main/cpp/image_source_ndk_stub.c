/*
 * image_source_ndk_stub.c -- OHOS libimage_source_ndk.z.so stub for HOA.
 *
 * Exports all 18 OH_ImageSource_* symbols from image_source_mdk.h /
 * image_source_mdk.cpp so dependent .so files (e.g. libpag.so) load cleanly.
 */

#include <android/log.h>
#include <stddef.h>
#include <stdint.h>

#define LOG_TAG "HOA-IMAGESRC"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

#define IMAGE_RESULT_SUCCESS 0
#define IMAGE_RESULT_BAD_PARAMETER (-1)
#define IMAGE_RESULT_DECODE_FAILED 62980116

typedef void *napi_env;
typedef void *napi_value;

typedef struct ImageSourceNative_ {
    int reserved;
} ImageSourceNative;

typedef struct RawFileDescriptor {
    int fd;
    int64_t start;
    int64_t length;
} RawFileDescriptor;

struct OhosImageSource;
struct OhosImageSourceOps;
struct OhosImageDecodingOps;
struct OhosImageSourceInfo;
struct OhosImageSourceProperty;
struct OhosImageSourceUpdateData;

struct OhosImageSourceDelayTimeList {
    int32_t *delayTimeList;
    size_t size;
};

struct OhosImageSourceSupportedFormat {
    char *format;
    size_t size;
};

struct OhosImageSourceSupportedFormatList {
    struct OhosImageSourceSupportedFormat **supportedFormatList;
    size_t size;
};

ImageSourceNative *OH_ImageSource_InitNative(napi_env env, napi_value source)
{
    (void)env;
    (void)source;
    LOGW("OH_ImageSource_InitNative: stub returning NULL");
    return NULL;
}

int32_t OH_ImageSource_Create(napi_env env, struct OhosImageSource *src,
                              struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)src;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_Create: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateFromUri(napi_env env, char *uri, size_t size,
                                     struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)uri;
    (void)size;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateFromUri: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateFromFd(napi_env env, int32_t fd,
                                    struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)fd;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateFromFd: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateFromData(napi_env env, uint8_t *data, size_t dataSize,
                                      struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)data;
    (void)dataSize;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateFromData: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateFromRawFile(napi_env env, RawFileDescriptor rawFile,
                                         struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)rawFile;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateFromRawFile: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateIncremental(napi_env env, struct OhosImageSource *source,
                                         struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)source;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateIncremental: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_CreateIncrementalFromData(napi_env env, uint8_t *data, size_t dataSize,
                                                 struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    (void)data;
    (void)dataSize;
    (void)ops;
    if (res) *res = NULL;
    LOGW("OH_ImageSource_CreateIncrementalFromData: stub returning IMAGE_RESULT_BAD_PARAMETER");
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_GetSupportedFormats(struct OhosImageSourceSupportedFormatList *res)
{
    if (res) {
        res->supportedFormatList = NULL;
        res->size = 0;
    }
    return IMAGE_RESULT_SUCCESS;
}

int32_t OH_ImageSource_CreatePixelMap(const ImageSourceNative *native,
                                      struct OhosImageDecodingOps *ops, napi_value *res)
{
    (void)native;
    (void)ops;
    if (res) *res = NULL;
    return IMAGE_RESULT_DECODE_FAILED;
}

int32_t OH_ImageSource_CreatePixelMapList(const ImageSourceNative *native,
                                          struct OhosImageDecodingOps *ops, napi_value *res)
{
    (void)native;
    (void)ops;
    if (res) *res = NULL;
    return IMAGE_RESULT_DECODE_FAILED;
}

int32_t OH_ImageSource_GetDelayTime(const ImageSourceNative *native,
                                    struct OhosImageSourceDelayTimeList *res)
{
    (void)native;
    if (res) {
        res->delayTimeList = NULL;
        res->size = 0;
    }
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_GetFrameCount(const ImageSourceNative *native, uint32_t *res)
{
    (void)native;
    if (res) *res = 0;
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_GetImageInfo(const ImageSourceNative *native, int32_t index,
                                    struct OhosImageSourceInfo *info)
{
    (void)native;
    (void)index;
    (void)info;
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_GetImageProperty(const ImageSourceNative *native,
                                        struct OhosImageSourceProperty *key,
                                        struct OhosImageSourceProperty *value)
{
    (void)native;
    (void)key;
    (void)value;
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_ModifyImageProperty(const ImageSourceNative *native,
                                           struct OhosImageSourceProperty *key,
                                           struct OhosImageSourceProperty *value)
{
    (void)native;
    (void)key;
    (void)value;
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_UpdateData(const ImageSourceNative *native,
                                  struct OhosImageSourceUpdateData *data)
{
    (void)native;
    (void)data;
    return IMAGE_RESULT_BAD_PARAMETER;
}

int32_t OH_ImageSource_Release(ImageSourceNative *native)
{
    (void)native;
    return IMAGE_RESULT_SUCCESS;
}
