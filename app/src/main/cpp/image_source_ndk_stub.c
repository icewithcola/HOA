/*
 * image_source_ndk_stub.c -- OHOS libimage_source_ndk.z.so bridge for HOA.
 *
 * Implements all 18 OH_ImageSource_* symbols from image_source_mdk.h,
 * backed by libohos_compat.so (OH_ImageSourceNative_*) and
 * libpixelmap_ndk.z.so (OH_PixelmapNative_*) via dynamic symbol lookup.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-IMAGESRC"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGW(...) ((void)0)
#endif

#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __attribute__((visibility("default")))

#define IMAGE_RESULT_SUCCESS 0
#define IMAGE_RESULT_BAD_PARAMETER (-1)
#define IMAGE_RESULT_DECODE_FAILED 62980116

typedef void *napi_env;
typedef void *napi_value;

typedef struct RawFileDescriptor {
    int fd;
    int64_t start;
    int64_t length;
} RawFileDescriptor;

struct OhosImageSource {
    char *uri;
    size_t uriSize;
    int32_t fd;
    uint8_t *buffer;
    size_t bufferSize;
};

struct OhosImageSourceOps {
    int32_t density;
    int32_t pixelFormat;
    struct {
        int32_t width;
        int32_t height;
    } size;
};

struct OhosImageDecodingOps {
    int32_t editable;
    int32_t pixelFormat;
    int32_t fitDensity;
    uint32_t index;
    uint32_t sampleSize;
    uint32_t rotate;
    struct {
        int32_t width;
        int32_t height;
    } desiredSize;
    struct {
        int32_t x;
        int32_t y;
        int32_t width;
        int32_t height;
    } desiredRegion;
};

struct OhosImageSourceInfo {
    int32_t pixelFormat;
    int32_t colorSpace;
    int32_t alphaType;
    int32_t density;
    struct {
        int32_t width;
        int32_t height;
    } size;
};

struct OhosImageSourceProperty {
    char *value;
    size_t size;
};

struct OhosImageSourceUpdateData {
    uint8_t *buffer;
    size_t bufferSize;
    uint32_t offset;
    uint32_t updateLength;
    int8_t isCompleted;
};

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

typedef struct {
    char *data;
    size_t size;
} HoaImgString;

typedef struct {
    uint32_t width;
    uint32_t height;
} HoaImgSize;

typedef struct {
    uint32_t x, y, width, height;
} HoaImgRegion;

typedef struct {
    bool loaded;
    int32_t (*srcFromData)(uint8_t *, size_t, void **);
    int32_t (*srcFromFd)(int32_t, void **);
    int32_t (*srcFromRaw)(RawFileDescriptor *, void **);
    int32_t (*srcFromUri)(char *, size_t, void **);
    int32_t (*srcRelease)(void *);
    int32_t (*srcGetInfo)(void *, int32_t, void *);
    int32_t (*srcGetFrameCount)(void *, uint32_t *);
    int32_t (*srcGetDelayList)(void *, int32_t *, size_t);
    int32_t (*srcCreatePm)(void *, void *, void **);
    int32_t (*srcCreatePmList)(void *, void *, void **, size_t);
    int32_t (*srcGetProp)(void *, HoaImgString *, HoaImgString *);
    int32_t (*srcModProp)(void *, HoaImgString *, HoaImgString *);

    int32_t (*infoCreate)(void **);
    int32_t (*infoRelease)(void *);
    int32_t (*infoGetW)(void *, uint32_t *);
    int32_t (*infoGetH)(void *, uint32_t *);

    int32_t (*optCreate)(void **);
    int32_t (*optRelease)(void *);
    int32_t (*optSetFmt)(void *, int32_t);
    int32_t (*optSetIdx)(void *, uint32_t);
    int32_t (*optSetRot)(void *, float);
    int32_t (*optSetSize)(void *, HoaImgSize *);
    int32_t (*optSetRegion)(void *, HoaImgRegion *);
    int32_t (*pmRelease)(void *);
} HoaCompatImgApi;

static HoaCompatImgApi g_api;
static pthread_once_t g_api_once = PTHREAD_ONCE_INIT;

static void *resolve_sym(void *h1, const char *name)
{
    void *s = dlsym(RTLD_DEFAULT, name);
    if (!s && h1) s = dlsym(h1, name);
    return s;
}

static void init_img_api(void)
{
    void *h = dlopen("libohos_compat.so", RTLD_LAZY);
    g_api.srcFromData = (int32_t (*)(uint8_t *, size_t, void **))resolve_sym(h, "OH_ImageSourceNative_CreateFromData");
    g_api.srcFromFd = (int32_t (*)(int32_t, void **))resolve_sym(h, "OH_ImageSourceNative_CreateFromFd");
    g_api.srcFromRaw = (int32_t (*)(RawFileDescriptor *, void **))resolve_sym(h, "OH_ImageSourceNative_CreateFromRawFile");
    g_api.srcFromUri = (int32_t (*)(char *, size_t, void **))resolve_sym(h, "OH_ImageSourceNative_CreateFromUri");
    g_api.srcRelease = (int32_t (*)(void *))resolve_sym(h, "OH_ImageSourceNative_Release");
    g_api.srcGetInfo = (int32_t (*)(void *, int32_t, void *))resolve_sym(h, "OH_ImageSourceNative_GetImageInfo");
    g_api.srcGetFrameCount = (int32_t (*)(void *, uint32_t *))resolve_sym(h, "OH_ImageSourceNative_GetFrameCount");
    g_api.srcGetDelayList = (int32_t (*)(void *, int32_t *, size_t))resolve_sym(h, "OH_ImageSourceNative_GetDelayTimeList");
    g_api.srcCreatePm = (int32_t (*)(void *, void *, void **))resolve_sym(h, "OH_ImageSourceNative_CreatePixelmap");
    g_api.srcCreatePmList = (int32_t (*)(void *, void *, void **, size_t))resolve_sym(h, "OH_ImageSourceNative_CreatePixelmapList");
    g_api.srcGetProp = (int32_t (*)(void *, HoaImgString *, HoaImgString *))resolve_sym(h, "OH_ImageSourceNative_GetImageProperty");
    g_api.srcModProp = (int32_t (*)(void *, HoaImgString *, HoaImgString *))resolve_sym(h, "OH_ImageSourceNative_ModifyImageProperty");

    g_api.infoCreate = (int32_t (*)(void **))resolve_sym(h, "OH_ImageSourceInfo_Create");
    g_api.infoRelease = (int32_t (*)(void *))resolve_sym(h, "OH_ImageSourceInfo_Release");
    g_api.infoGetW = (int32_t (*)(void *, uint32_t *))resolve_sym(h, "OH_ImageSourceInfo_GetWidth");
    g_api.infoGetH = (int32_t (*)(void *, uint32_t *))resolve_sym(h, "OH_ImageSourceInfo_GetHeight");

    g_api.optCreate = (int32_t (*)(void **))resolve_sym(h, "OH_DecodingOptions_Create");
    g_api.optRelease = (int32_t (*)(void *))resolve_sym(h, "OH_DecodingOptions_Release");
    g_api.optSetFmt = (int32_t (*)(void *, int32_t))resolve_sym(h, "OH_DecodingOptions_SetPixelFormat");
    g_api.optSetIdx = (int32_t (*)(void *, uint32_t))resolve_sym(h, "OH_DecodingOptions_SetIndex");
    g_api.optSetRot = (int32_t (*)(void *, float))resolve_sym(h, "OH_DecodingOptions_SetRotate");
    g_api.optSetSize = (int32_t (*)(void *, HoaImgSize *))resolve_sym(h, "OH_DecodingOptions_SetDesiredSize");
    g_api.optSetRegion = (int32_t (*)(void *, HoaImgRegion *))resolve_sym(h, "OH_DecodingOptions_SetDesiredRegion");
    void *hpm = dlopen("libpixelmap_ndk.z.so", RTLD_LAZY);
    g_api.pmRelease = (int32_t (*)(void *))resolve_sym(hpm, "OH_PixelmapNative_Release");

    g_api.loaded = (g_api.srcFromData && g_api.srcRelease && g_api.srcGetInfo && g_api.srcCreatePm);
}

#define HOA_MDK_IMGSRC_MAGIC 0x4D444B53u /* 'MDKS' */
typedef struct ImageSourceNative_ {
    uint32_t magic;
    pthread_mutex_t mu;
    void *nativeSrc;
    uint8_t *incBuf;
    size_t incSize;
    int32_t density;
    int32_t pixelFormat;
} ImageSourceNative;

static bool valid_mdk_src(const ImageSourceNative *s)
{
    return s != NULL && s->magic == HOA_MDK_IMGSRC_MAGIC;
}

static ImageSourceNative *wrap_native_src(void *nativeSrc, const struct OhosImageSourceOps *ops)
{
    ImageSourceNative *wrap = (ImageSourceNative *)calloc(1, sizeof(*wrap));
    if (!wrap) return NULL;
    wrap->magic = HOA_MDK_IMGSRC_MAGIC;
    pthread_mutex_init(&wrap->mu, NULL);
    wrap->nativeSrc = nativeSrc;
    if (ops) {
        wrap->density = ops->density;
        wrap->pixelFormat = ops->pixelFormat;
    }
    return wrap;
}

EXPORT ImageSourceNative *OH_ImageSource_InitNative(napi_env env, napi_value source)
{
    (void)env;
    ImageSourceNative *cand = (ImageSourceNative *)source;
    return valid_mdk_src(cand) ? cand : NULL;
}

EXPORT int32_t OH_ImageSource_CreateFromUri(napi_env env, char *uri, size_t size,
                                            struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    if (!uri || size == 0 || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    if (!g_api.loaded || !g_api.srcFromUri) { *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    void *ns = NULL;
    if (g_api.srcFromUri(uri, size, &ns) != 0 || !ns) {
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    ImageSourceNative *w = wrap_native_src(ns, ops);
    if (!w) { g_api.srcRelease(ns); *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    *res = (napi_value)w;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_CreateFromFd(napi_env env, int32_t fd,
                                           struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    if (fd < 0 || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    if (!g_api.loaded || !g_api.srcFromFd) { *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    void *ns = NULL;
    if (g_api.srcFromFd(fd, &ns) != 0 || !ns) {
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    ImageSourceNative *w = wrap_native_src(ns, ops);
    if (!w) { g_api.srcRelease(ns); *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    *res = (napi_value)w;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_CreateFromData(napi_env env, uint8_t *data, size_t dataSize,
                                             struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    if (!data || dataSize == 0 || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    if (!g_api.loaded) { *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    void *ns = NULL;
    if (g_api.srcFromData(data, dataSize, &ns) != 0 || !ns) {
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    ImageSourceNative *w = wrap_native_src(ns, ops);
    if (!w) { g_api.srcRelease(ns); *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    *res = (napi_value)w;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_CreateFromRawFile(napi_env env, RawFileDescriptor rawFile,
                                                struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    if (rawFile.fd < 0 || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    if (!g_api.loaded || !g_api.srcFromRaw) { *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    void *ns = NULL;
    if (g_api.srcFromRaw(&rawFile, &ns) != 0 || !ns) {
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    ImageSourceNative *w = wrap_native_src(ns, ops);
    if (!w) { g_api.srcRelease(ns); *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    *res = (napi_value)w;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_Create(napi_env env, struct OhosImageSource *src,
                                     struct OhosImageSourceOps *ops, napi_value *res)
{
    if (!src || !res) return IMAGE_RESULT_BAD_PARAMETER;
    if (src->buffer && src->bufferSize > 0) {
        return OH_ImageSource_CreateFromData(env, src->buffer, src->bufferSize, ops, res);
    }
    if (src->uri && src->uriSize > 0) {
        return OH_ImageSource_CreateFromUri(env, src->uri, src->uriSize, ops, res);
    }
    if (src->fd >= 0) {
        return OH_ImageSource_CreateFromFd(env, src->fd, ops, res);
    }
    *res = NULL;
    return IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT int32_t OH_ImageSource_CreateIncrementalFromData(napi_env env, uint8_t *data, size_t dataSize,
                                                        struct OhosImageSourceOps *ops, napi_value *res)
{
    (void)env;
    if (!res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    ImageSourceNative *w = wrap_native_src(NULL, ops);
    if (!w) { *res = NULL; return IMAGE_RESULT_DECODE_FAILED; }
    if (data && dataSize > 0) {
        w->incBuf = (uint8_t *)malloc(dataSize);
        if (!w->incBuf) {
            pthread_mutex_destroy(&w->mu);
            free(w);
            *res = NULL;
            return IMAGE_RESULT_DECODE_FAILED;
        }
        memcpy(w->incBuf, data, dataSize);
        w->incSize = dataSize;
        if (g_api.loaded) {
            g_api.srcFromData(w->incBuf, w->incSize, &w->nativeSrc);
        }
    }
    *res = (napi_value)w;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_CreateIncremental(napi_env env, struct OhosImageSource *source,
                                                struct OhosImageSourceOps *ops, napi_value *res)
{
    if (!source || !res) return IMAGE_RESULT_BAD_PARAMETER;
    return OH_ImageSource_CreateIncrementalFromData(env, source->buffer, source->bufferSize, ops, res);
}

EXPORT int32_t OH_ImageSource_GetSupportedFormats(struct OhosImageSourceSupportedFormatList *res)
{
    if (!res) return IMAGE_RESULT_BAD_PARAMETER;
    static const char *kFormats[5] = {
        "image/jpeg", "image/png", "image/gif", "image/webp", "image/bmp"
    };
    struct OhosImageSourceSupportedFormat **arr =
        (struct OhosImageSourceSupportedFormat **)calloc(5, sizeof(*arr));
    if (!arr) return IMAGE_RESULT_BAD_PARAMETER;
    for (size_t i = 0; i < 5; i++) {
        arr[i] = (struct OhosImageSourceSupportedFormat *)calloc(1, sizeof(struct OhosImageSourceSupportedFormat));
        if (arr[i]) {
            arr[i]->size = strlen(kFormats[i]);
            arr[i]->format = strdup(kFormats[i]);
        }
    }
    res->supportedFormatList = arr;
    res->size = 5;
    return IMAGE_RESULT_SUCCESS;
}

static void *build_decoding_options(const struct OhosImageDecodingOps *ops)
{
    if (!ops || !g_api.optCreate) return NULL;
    void *opt = NULL;
    if (g_api.optCreate(&opt) != 0 || !opt) return NULL;
    if (ops->pixelFormat && g_api.optSetFmt) g_api.optSetFmt(opt, ops->pixelFormat);
    if (g_api.optSetIdx) g_api.optSetIdx(opt, ops->index);
    if (ops->rotate && g_api.optSetRot) g_api.optSetRot(opt, (float)ops->rotate);
    if (ops->desiredSize.width > 0 && ops->desiredSize.height > 0 && g_api.optSetSize) {
        HoaImgSize sz = { (uint32_t)ops->desiredSize.width, (uint32_t)ops->desiredSize.height };
        g_api.optSetSize(opt, &sz);
    }
    if (ops->desiredRegion.width > 0 && ops->desiredRegion.height > 0 && g_api.optSetRegion) {
        HoaImgRegion reg = {
            (uint32_t)(ops->desiredRegion.x > 0 ? ops->desiredRegion.x : 0),
            (uint32_t)(ops->desiredRegion.y > 0 ? ops->desiredRegion.y : 0),
            (uint32_t)ops->desiredRegion.width,
            (uint32_t)ops->desiredRegion.height
        };
        g_api.optSetRegion(opt, &reg);
    }
    return opt;
}

EXPORT int32_t OH_ImageSource_CreatePixelMap(const ImageSourceNative *native,
                                             struct OhosImageDecodingOps *ops, napi_value *res)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc) {
        pthread_mutex_unlock(&s->mu);
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    void *opt = build_decoding_options(ops);
    void *pm = NULL;
    int32_t rc = g_api.srcCreatePm(s->nativeSrc, opt, &pm);
    if (opt && g_api.optRelease) g_api.optRelease(opt);
    pthread_mutex_unlock(&s->mu);
    if (rc != 0 || !pm) {
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    *res = (napi_value)pm;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_CreatePixelMapList(const ImageSourceNative *native,
                                                 struct OhosImageDecodingOps *ops, napi_value *res)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.srcGetFrameCount || !g_api.srcCreatePmList) {
        pthread_mutex_unlock(&s->mu);
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    uint32_t count = 0;
    if (g_api.srcGetFrameCount(s->nativeSrc, &count) != 0 || count == 0) {
        pthread_mutex_unlock(&s->mu);
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    void **arr = (void **)calloc(count, sizeof(void *));
    if (!arr) {
        pthread_mutex_unlock(&s->mu);
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    void *opt = build_decoding_options(ops);
    int32_t rc = g_api.srcCreatePmList(s->nativeSrc, opt, arr, count);
    if (opt && g_api.optRelease) g_api.optRelease(opt);
    pthread_mutex_unlock(&s->mu);
    if (rc != 0) {
        free(arr);
        *res = NULL;
        return IMAGE_RESULT_DECODE_FAILED;
    }
    *res = (napi_value)arr[0];
    if (g_api.pmRelease) {
        for (uint32_t i = 1; i < count; i++) {
            if (arr[i]) g_api.pmRelease(arr[i]);
        }
    }
    free(arr);
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_GetDelayTime(const ImageSourceNative *native,
                                           struct OhosImageSourceDelayTimeList *res)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.srcGetFrameCount || !g_api.srcGetDelayList) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    uint32_t count = 0;
    if (g_api.srcGetFrameCount(s->nativeSrc, &count) != 0 || count == 0) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    int32_t *list = (int32_t *)calloc(count, sizeof(int32_t));
    if (!list) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    int32_t rc = g_api.srcGetDelayList(s->nativeSrc, list, count);
    pthread_mutex_unlock(&s->mu);
    if (rc != 0) {
        free(list);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    res->delayTimeList = list;
    res->size = count;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_GetFrameCount(const ImageSourceNative *native, uint32_t *res)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !res) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.srcGetFrameCount) {
        pthread_mutex_unlock(&s->mu);
        *res = 0;
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    int32_t rc = g_api.srcGetFrameCount(s->nativeSrc, res);
    pthread_mutex_unlock(&s->mu);
    return rc == 0 ? IMAGE_RESULT_SUCCESS : IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT int32_t OH_ImageSource_GetImageInfo(const ImageSourceNative *native, int32_t index,
                                           struct OhosImageSourceInfo *info)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !info || index < 0) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.infoCreate || !g_api.infoRelease ||
        !g_api.infoGetW || !g_api.infoGetH) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    void *ni = NULL;
    if (g_api.infoCreate(&ni) != 0 || !ni) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    int32_t rc = g_api.srcGetInfo(s->nativeSrc, index, ni);
    uint32_t w = 0, h = 0;
    if (rc == 0) {
        g_api.infoGetW(ni, &w);
        g_api.infoGetH(ni, &h);
    }
    g_api.infoRelease(ni);
    int32_t density = s->density ? s->density : 160;
    int32_t fmt = s->pixelFormat ? s->pixelFormat : 3;
    pthread_mutex_unlock(&s->mu);
    if (rc != 0) return IMAGE_RESULT_BAD_PARAMETER;

    info->size.width = (int32_t)w;
    info->size.height = (int32_t)h;
    info->pixelFormat = fmt;
    info->colorSpace = 0;
    info->density = density;
    info->alphaType = 3;
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_GetImageProperty(const ImageSourceNative *native,
                                               struct OhosImageSourceProperty *key,
                                               struct OhosImageSourceProperty *value)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !key || !key->value || !value) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.srcGetProp) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    HoaImgString k = { key->value, key->size ? key->size : strlen(key->value) };
    HoaImgString v = { NULL, 0 };
    int32_t rc = g_api.srcGetProp(s->nativeSrc, &k, &v);
    pthread_mutex_unlock(&s->mu);
    if (rc != 0 || !v.data) return IMAGE_RESULT_BAD_PARAMETER;
    if (value->value && value->size > 0) {
        size_t copy = v.size < (value->size - 1) ? v.size : (value->size - 1);
        memcpy(value->value, v.data, copy);
        value->value[copy] = '\0';
        value->size = v.size;
        free(v.data);
    } else {
        value->value = v.data;
        value->size = v.size;
    }
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_ModifyImageProperty(const ImageSourceNative *native,
                                                  struct OhosImageSourceProperty *key,
                                                  struct OhosImageSourceProperty *value)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !key || !key->value || !value || !value->value) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    if (!g_api.loaded || !s->nativeSrc || !g_api.srcModProp) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    HoaImgString k = { key->value, key->size ? key->size : strlen(key->value) };
    HoaImgString v = { value->value, value->size ? value->size : strlen(value->value) };
    int32_t rc = g_api.srcModProp(s->nativeSrc, &k, &v);
    pthread_mutex_unlock(&s->mu);
    return rc == 0 ? IMAGE_RESULT_SUCCESS : IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT int32_t OH_ImageSource_UpdateData(const ImageSourceNative *native,
                                         struct OhosImageSourceUpdateData *data)
{
    ImageSourceNative *s = (ImageSourceNative *)native;
    if (!valid_mdk_src(s) || !data || !data->buffer || data->updateLength == 0) {
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    if ((size_t)data->offset + (size_t)data->updateLength > data->bufferSize) {
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&s->mu);
    size_t newSize = s->incSize + (size_t)data->updateLength;
    uint8_t *nb = (uint8_t *)realloc(s->incBuf, newSize);
    if (!nb) {
        pthread_mutex_unlock(&s->mu);
        return IMAGE_RESULT_BAD_PARAMETER;
    }
    memcpy(nb + s->incSize, data->buffer + data->offset, data->updateLength);
    s->incBuf = nb;
    s->incSize = newSize;

    if (data->isCompleted && g_api.loaded) {
        if (s->nativeSrc) {
            g_api.srcRelease(s->nativeSrc);
            s->nativeSrc = NULL;
        }
        g_api.srcFromData(s->incBuf, s->incSize, &s->nativeSrc);
    }
    pthread_mutex_unlock(&s->mu);
    return IMAGE_RESULT_SUCCESS;
}

EXPORT int32_t OH_ImageSource_Release(ImageSourceNative *native)
{
    if (!native) return IMAGE_RESULT_SUCCESS;
    if (!valid_mdk_src(native)) return IMAGE_RESULT_BAD_PARAMETER;
    pthread_once(&g_api_once, init_img_api);
    pthread_mutex_lock(&native->mu);
    native->magic = 0;
    if (native->nativeSrc && g_api.srcRelease) {
        g_api.srcRelease(native->nativeSrc);
        native->nativeSrc = NULL;
    }
    free(native->incBuf);
    native->incBuf = NULL;
    pthread_mutex_unlock(&native->mu);
    pthread_mutex_destroy(&native->mu);
    free(native);
    return IMAGE_RESULT_SUCCESS;
}
