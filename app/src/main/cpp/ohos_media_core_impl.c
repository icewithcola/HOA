/*
 * ohos_media_core_impl.c -- Real implementations of OH_AVFormat_*,
 * OH_AVBuffer_*, OH_AVMemory_*, OH_VideoDecoder_*, and OH_AudioCodec_*
 * for libohos_compat.so.
 *
 * Bridges OH_VideoDecoder_* / OH_AudioCodec_* to Android libmediandk.so
 * (AMediaCodec / AMediaFormat) via dlopen/dlsym when available, with a
 * thread-safe stateful software codec fallback for host tests or unsupported
 * codecs.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-MEDIA"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#endif

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

/* OH_AVErrCode values (native_averrors.h) */
typedef int32_t OH_AVErrCode;
#define AV_ERR_OK 0
#define AV_ERR_NO_MEMORY 1
#define AV_ERR_OPERATE_NOT_PERMIT 2
#define AV_ERR_INVALID_VAL 3
#define AV_ERR_IO 4
#define AV_ERR_TIMEOUT 5
#define AV_ERR_UNKNOWN 6
#define AV_ERR_SERVICE_DIED 7
#define AV_ERR_INVALID_STATE 8
#define AV_ERR_UNSUPPORT 9
#define AV_ERR_TRY_AGAIN_LATER 11

/* OH_AVCodecBufferFlags */
#define AVCODEC_BUFFER_FLAGS_NONE 0u
#define AVCODEC_BUFFER_FLAGS_EOS 1u
#define AVCODEC_BUFFER_FLAGS_SYNC_FRAME 2u
#define AVCODEC_BUFFER_FLAGS_INCOMPLETE_FRAME 4u
#define AVCODEC_BUFFER_FLAGS_CODEC_DATA 8u

/* ── OH_AVFormat ────────────────────────────────────────────────────────── */

typedef enum {
    AVFMT_INT32 = 0,
    AVFMT_UINT32,
    AVFMT_INT64,
    AVFMT_FLOAT,
    AVFMT_DOUBLE,
    AVFMT_STRING,
    AVFMT_BUFFER,
    AVFMT_INT_BUFFER,
} avfmt_type_t;

struct avfmt_entry {
    char *key;
    avfmt_type_t type;
    union {
        int32_t i32;
        uint32_t u32;
        int64_t i64;
        float f32;
        double f64;
        char *str;
        struct {
            uint8_t *addr;
            size_t size;
        } buf;
    } val;
};

typedef struct OH_AVFormat OH_AVFormat;
struct OH_AVFormat {
    struct avfmt_entry *entries;
    uint32_t count;
    uint32_t cap;
    char *dump_buf;
};

static void entry_free_val(struct avfmt_entry *e)
{
    if (e->type == AVFMT_STRING) {
        free(e->val.str);
        e->val.str = NULL;
    } else if (e->type == AVFMT_BUFFER || e->type == AVFMT_INT_BUFFER) {
        free(e->val.buf.addr);
        e->val.buf.addr = NULL;
        e->val.buf.size = 0;
    }
}

static const char *canonical_avfmt_key(const char *key)
{
    if (!key) return NULL;
    if (strncmp(key, "OH_MD_KEY_", 10) != 0) return key;
    if (strcmp(key, "OH_MD_KEY_WIDTH") == 0) return "width";
    if (strcmp(key, "OH_MD_KEY_HEIGHT") == 0) return "height";
    if (strcmp(key, "OH_MD_KEY_CODEC_MIME") == 0) return "codec_mime";
    if (strcmp(key, "OH_MD_KEY_AUD_SAMPLE_RATE") == 0) return "sample_rate";
    if (strcmp(key, "OH_MD_KEY_AUD_CHANNEL_COUNT") == 0) return "channel_count";
    if (strcmp(key, "OH_MD_KEY_DURATION") == 0) return "duration";
    if (strcmp(key, "OH_MD_KEY_BITRATE") == 0) return "bitrate";
    if (strcmp(key, "OH_MD_KEY_FRAME_RATE") == 0) return "frame_rate";
    if (strcmp(key, "OH_MD_KEY_PIXEL_FORMAT") == 0) return "pixel_format";
    if (strcmp(key, "OH_MD_KEY_CODEC_CONFIG") == 0) return "codec_config";
    if (strcmp(key, "OH_MD_KEY_ROTATION") == 0) return "rotation_angle";
    if (strcmp(key, "OH_MD_KEY_ENABLE_SYNC_MODE") == 0) return "enable_sync_mode";
    return key;
}

static struct avfmt_entry *avfmt_find(const OH_AVFormat *fmt, const char *key)
{
    if (!fmt || !key) return NULL;
    const char *ck = canonical_avfmt_key(key);
    for (uint32_t i = 0; i < fmt->count; i++) {
        if (strcmp(fmt->entries[i].key, ck) == 0 || strcmp(fmt->entries[i].key, key) == 0) {
            return &fmt->entries[i];
        }
    }
    return NULL;
}

static struct avfmt_entry *avfmt_upsert(OH_AVFormat *fmt, const char *key, avfmt_type_t type)
{
    if (!fmt || !key) return NULL;
    const char *ck = canonical_avfmt_key(key);
    struct avfmt_entry *e = avfmt_find(fmt, ck);
    if (e) {
        entry_free_val(e);
        e->type = type;
        return e;
    }
    if (fmt->count >= fmt->cap) {
        uint32_t new_cap = fmt->cap ? fmt->cap * 2 : 16;
        struct avfmt_entry *n = (struct avfmt_entry *)realloc(
            fmt->entries, (size_t)new_cap * sizeof(struct avfmt_entry));
        if (!n) return NULL;
        fmt->entries = n;
        fmt->cap = new_cap;
    }
    char *kdup = strdup(ck);
    if (!kdup) return NULL;
    e = &fmt->entries[fmt->count++];
    memset(e, 0, sizeof(*e));
    e->key = kdup;
    e->type = type;
    return e;
}

EXPORT OH_AVFormat *OH_AVFormat_Create(void)
{
    return (OH_AVFormat *)calloc(1, sizeof(OH_AVFormat));
}

EXPORT void OH_AVFormat_Destroy(OH_AVFormat *format)
{
    if (!format) return;
    for (uint32_t i = 0; i < format->count; i++) {
        entry_free_val(&format->entries[i]);
        free(format->entries[i].key);
    }
    free(format->entries);
    free(format->dump_buf);
    free(format);
}

EXPORT bool OH_AVFormat_SetIntValue(OH_AVFormat *format, const char *key, int32_t value)
{
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT32);
    if (!e) return false;
    e->val.i32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetUintValue(OH_AVFormat *format, const char *key, uint32_t value)
{
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_UINT32);
    if (!e) return false;
    e->val.u32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetLongValue(OH_AVFormat *format, const char *key, int64_t value)
{
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT64);
    if (!e) return false;
    e->val.i64 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetFloatValue(OH_AVFormat *format, const char *key, float value)
{
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_FLOAT);
    if (!e) return false;
    e->val.f32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetDoubleValue(OH_AVFormat *format, const char *key, double value)
{
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_DOUBLE);
    if (!e) return false;
    e->val.f64 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetStringValue(OH_AVFormat *format, const char *key, const char *value)
{
    if (!format || !key || !value) return false;
    char *vdup = strdup(value);
    if (!vdup) return false;
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_STRING);
    if (!e) {
        free(vdup);
        return false;
    }
    e->val.str = vdup;
    return true;
}

EXPORT bool OH_AVFormat_SetBuffer(OH_AVFormat *format, const char *key, const uint8_t *addr, size_t size)
{
    if (!format || !key) return false;
    if (!addr && size > 0) return false;
    uint8_t *copy = NULL;
    if (size > 0) {
        copy = (uint8_t *)malloc(size);
        if (!copy) return false;
        memcpy(copy, addr, size);
    }
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_BUFFER);
    if (!e) {
        free(copy);
        return false;
    }
    e->val.buf.addr = copy;
    e->val.buf.size = size;
    return true;
}

EXPORT bool OH_AVFormat_SetIntBuffer(OH_AVFormat *format, const char *key, const int32_t *addr, size_t size)
{
    if (!format || !key) return false;
    if (!addr && size > 0) return false;
    if (size > SIZE_MAX / sizeof(int32_t)) return false;
    size_t bytes = size * sizeof(int32_t);
    uint8_t *copy = NULL;
    if (bytes > 0) {
        copy = (uint8_t *)malloc(bytes);
        if (!copy) return false;
        memcpy(copy, addr, bytes);
    }
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT_BUFFER);
    if (!e) {
        free(copy);
        return false;
    }
    e->val.buf.addr = copy;
    e->val.buf.size = size;
    return true;
}

EXPORT bool OH_AVFormat_GetIntValue(OH_AVFormat *format, const char *key, int32_t *out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT32) return false;
    *out = e->val.i32;
    return true;
}

EXPORT bool OH_AVFormat_GetUintValue(OH_AVFormat *format, const char *key, uint32_t *out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_UINT32) return false;
    *out = e->val.u32;
    return true;
}

EXPORT bool OH_AVFormat_GetLongValue(OH_AVFormat *format, const char *key, int64_t *out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT64) return false;
    *out = e->val.i64;
    return true;
}

EXPORT bool OH_AVFormat_GetFloatValue(OH_AVFormat *format, const char *key, float *out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_FLOAT) return false;
    *out = e->val.f32;
    return true;
}

EXPORT bool OH_AVFormat_GetDoubleValue(OH_AVFormat *format, const char *key, double *out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_DOUBLE) return false;
    *out = e->val.f64;
    return true;
}

EXPORT bool OH_AVFormat_GetStringValue(OH_AVFormat *format, const char *key, const char **out)
{
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_STRING) return false;
    *out = e->val.str;
    return true;
}

EXPORT bool OH_AVFormat_GetBuffer(OH_AVFormat *format, const char *key, uint8_t **addr, size_t *size)
{
    if (!addr || !size) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_BUFFER) return false;
    *addr = e->val.buf.addr;
    *size = e->val.buf.size;
    return true;
}

EXPORT bool OH_AVFormat_GetIntBuffer(OH_AVFormat *format, const char *key, int32_t **addr, size_t *size)
{
    if (!addr || !size) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT_BUFFER) return false;
    *addr = (int32_t *)e->val.buf.addr;
    *size = e->val.buf.size;
    return true;
}

EXPORT OH_AVFormat *OH_AVFormat_CreateAudioFormat(const char *mimeType, int32_t sampleRate, int32_t channelCount)
{
    if (!mimeType) return NULL;
    OH_AVFormat *fmt = OH_AVFormat_Create();
    if (!fmt) return NULL;
    OH_AVFormat_SetStringValue(fmt, "codec_mime", mimeType);
    OH_AVFormat_SetIntValue(fmt, "sample_rate", sampleRate);
    OH_AVFormat_SetIntValue(fmt, "channel_count", channelCount);
    return fmt;
}

EXPORT OH_AVFormat *OH_AVFormat_CreateVideoFormat(const char *mimeType, int32_t width, int32_t height)
{
    if (!mimeType) return NULL;
    OH_AVFormat *fmt = OH_AVFormat_Create();
    if (!fmt) return NULL;
    OH_AVFormat_SetStringValue(fmt, "codec_mime", mimeType);
    OH_AVFormat_SetIntValue(fmt, "width", width);
    OH_AVFormat_SetIntValue(fmt, "height", height);
    return fmt;
}

EXPORT bool OH_AVFormat_Copy(OH_AVFormat *to, OH_AVFormat *from)
{
    if (!to || !from) return false;
    if (to == from) return true;
    for (uint32_t i = 0; i < from->count; i++) {
        struct avfmt_entry *e = &from->entries[i];
        bool ok = false;
        switch (e->type) {
            case AVFMT_INT32:      ok = OH_AVFormat_SetIntValue(to, e->key, e->val.i32); break;
            case AVFMT_UINT32:     ok = OH_AVFormat_SetUintValue(to, e->key, e->val.u32); break;
            case AVFMT_INT64:      ok = OH_AVFormat_SetLongValue(to, e->key, e->val.i64); break;
            case AVFMT_FLOAT:      ok = OH_AVFormat_SetFloatValue(to, e->key, e->val.f32); break;
            case AVFMT_DOUBLE:     ok = OH_AVFormat_SetDoubleValue(to, e->key, e->val.f64); break;
            case AVFMT_STRING:     ok = OH_AVFormat_SetStringValue(to, e->key, e->val.str); break;
            case AVFMT_BUFFER:     ok = OH_AVFormat_SetBuffer(to, e->key, e->val.buf.addr, e->val.buf.size); break;
            case AVFMT_INT_BUFFER: ok = OH_AVFormat_SetIntBuffer(to, e->key, (const int32_t *)e->val.buf.addr, e->val.buf.size); break;
        }
        if (!ok) return false;
    }
    return true;
}

EXPORT const char *OH_AVFormat_DumpInfo(OH_AVFormat *format)
{
    if (!format) return "";
    free(format->dump_buf);
    size_t cap = 512;
    format->dump_buf = (char *)malloc(cap);
    if (!format->dump_buf) return "";
    size_t pos = 0;
    format->dump_buf[0] = '\0';
    for (uint32_t i = 0; i < format->count; i++) {
        struct avfmt_entry *e = &format->entries[i];
        char tmp[256];
        const char *sep = i ? ", " : "";
        switch (e->type) {
            case AVFMT_INT32:
                snprintf(tmp, sizeof(tmp), "%s%s = %d", sep, e->key, e->val.i32);
                break;
            case AVFMT_UINT32:
                snprintf(tmp, sizeof(tmp), "%s%s = %u", sep, e->key, e->val.u32);
                break;
            case AVFMT_INT64:
                snprintf(tmp, sizeof(tmp), "%s%s = %lld", sep, e->key, (long long)e->val.i64);
                break;
            case AVFMT_FLOAT:
                snprintf(tmp, sizeof(tmp), "%s%s = %g", sep, e->key, (double)e->val.f32);
                break;
            case AVFMT_DOUBLE:
                snprintf(tmp, sizeof(tmp), "%s%s = %g", sep, e->key, e->val.f64);
                break;
            case AVFMT_STRING:
                snprintf(tmp, sizeof(tmp), "%s%s = %s", sep, e->key, e->val.str ? e->val.str : "");
                break;
            case AVFMT_BUFFER:
                snprintf(tmp, sizeof(tmp), "%s%s = <buf:%zu>", sep, e->key, e->val.buf.size);
                break;
            case AVFMT_INT_BUFFER:
                snprintf(tmp, sizeof(tmp), "%s%s = <intbuf:%zu>", sep, e->key, e->val.buf.size);
                break;
        }
        size_t tlen = strlen(tmp);
        if (pos + tlen + 1 > cap) {
            while (pos + tlen + 1 > cap) cap *= 2;
            char *n = (char *)realloc(format->dump_buf, cap);
            if (!n) break;
            format->dump_buf = n;
        }
        memcpy(format->dump_buf + pos, tmp, tlen + 1);
        pos += tlen;
    }
    return format->dump_buf;
}

EXPORT uint32_t OH_AVFormat_GetKeyCount(OH_AVFormat *format)
{
    return format ? format->count : 0;
}

EXPORT bool OH_AVFormat_GetKey(OH_AVFormat *format, uint32_t index, const char **key)
{
    if (!format || !key || index >= format->count) return false;
    *key = format->entries[index].key;
    return true;
}

/* ── OH_AVBuffer & OH_AVMemory ──────────────────────────────────────────── */

typedef struct {
    int64_t pts;
    int32_t size;
    int32_t offset;
    uint32_t flags;
} OH_AVCodecBufferAttr;

typedef struct OH_AVBuffer OH_AVBuffer;
struct OH_AVBuffer {
    uint8_t *data;
    int32_t capacity;
    bool owns_data;
    OH_AVCodecBufferAttr attr;
    OH_AVFormat *param;
};

static OH_AVBuffer *avbuffer_wrap_external(uint8_t *ptr, int32_t capacity)
{
    OH_AVBuffer *buf = (OH_AVBuffer *)calloc(1, sizeof(OH_AVBuffer));
    if (!buf) return NULL;
    buf->data = ptr;
    buf->capacity = capacity;
    buf->owns_data = false;
    return buf;
}

/* Reuse a pre-allocated external-buffer wrapper instead of calloc/free per
 * frame.  The Android MediaCodec buffer index -> OH_AVBuffer* mapping is stable
 * for the life of a codec, so the wrappers are created once alongside the
 * codec and only their data/capacity/attr fields are refreshed per callback. */
static void avbuffer_rebind_external(OH_AVBuffer *buf, uint8_t *ptr, int32_t capacity)
{
    buf->data = ptr;
    buf->capacity = capacity;
    buf->owns_data = false;
    buf->attr.pts = 0;
    buf->attr.size = 0;
    buf->attr.offset = 0;
    buf->attr.flags = 0;
}

EXPORT OH_AVBuffer *OH_AVBuffer_Create(int32_t capacity)
{
    if (capacity <= 0) return NULL;
    OH_AVBuffer *buf = (OH_AVBuffer *)calloc(1, sizeof(OH_AVBuffer));
    if (!buf) return NULL;
    buf->data = (uint8_t *)calloc(1, (size_t)capacity);
    if (!buf->data) {
        free(buf);
        return NULL;
    }
    buf->capacity = capacity;
    buf->owns_data = true;
    return buf;
}

EXPORT int32_t OH_AVBuffer_Destroy(OH_AVBuffer *buffer)
{
    if (!buffer) return AV_ERR_INVALID_VAL;
    OH_AVFormat_Destroy(buffer->param);
    if (buffer->owns_data) {
        free(buffer->data);
    }
    free(buffer);
    return AV_ERR_OK;
}

EXPORT int32_t OH_AVBuffer_GetBufferAttr(OH_AVBuffer *buffer, OH_AVCodecBufferAttr *attr)
{
    if (!buffer || !attr) return AV_ERR_INVALID_VAL;
    *attr = buffer->attr;
    return AV_ERR_OK;
}

EXPORT int32_t OH_AVBuffer_SetBufferAttr(OH_AVBuffer *buffer, const OH_AVCodecBufferAttr *attr)
{
    if (!buffer || !attr) return AV_ERR_INVALID_VAL;
    if (attr->offset < 0 || attr->size < 0) return AV_ERR_INVALID_VAL;
    if (buffer->capacity > 0 && ((int64_t)attr->offset + (int64_t)attr->size) > (int64_t)buffer->capacity) {
        return AV_ERR_INVALID_VAL;
    }
    buffer->attr = *attr;
    return AV_ERR_OK;
}

EXPORT OH_AVFormat *OH_AVBuffer_GetParameter(OH_AVBuffer *buffer)
{
    if (!buffer) return NULL;
    OH_AVFormat *copy = OH_AVFormat_Create();
    if (copy && buffer->param) OH_AVFormat_Copy(copy, buffer->param);
    return copy;
}

EXPORT int32_t OH_AVBuffer_SetParameter(OH_AVBuffer *buffer, const OH_AVFormat *format)
{
    if (!buffer || !format) return AV_ERR_INVALID_VAL;
    if (!buffer->param) buffer->param = OH_AVFormat_Create();
    if (!buffer->param) return AV_ERR_NO_MEMORY;
    OH_AVFormat_Copy(buffer->param, (OH_AVFormat *)format);
    return AV_ERR_OK;
}

EXPORT uint8_t *OH_AVBuffer_GetAddr(OH_AVBuffer *buffer)
{
    return buffer ? buffer->data : NULL;
}

EXPORT int32_t OH_AVBuffer_GetCapacity(OH_AVBuffer *buffer)
{
    return buffer ? buffer->capacity : -1;
}

EXPORT void *OH_AVBuffer_GetNativeBuffer(OH_AVBuffer *buffer)
{
    (void)buffer;
    return NULL;
}

typedef struct OH_AVMemory OH_AVMemory;
struct OH_AVMemory {
    uint8_t *data;
    int32_t size;
    bool owns_data;
};

EXPORT OH_AVMemory *OH_AVMemory_Create(int32_t size)
{
    if (size <= 0) return NULL;
    OH_AVMemory *mem = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
    if (!mem) return NULL;
    mem->data = (uint8_t *)calloc(1, (size_t)size);
    if (!mem->data) {
        free(mem);
        return NULL;
    }
    mem->size = size;
    mem->owns_data = true;
    return mem;
}

EXPORT uint8_t *OH_AVMemory_GetAddr(OH_AVMemory *mem)
{
    return mem ? mem->data : NULL;
}

EXPORT int32_t OH_AVMemory_GetSize(OH_AVMemory *mem)
{
    return mem ? mem->size : -1;
}

EXPORT int32_t OH_AVMemory_Destroy(OH_AVMemory *mem)
{
    if (!mem) return AV_ERR_INVALID_VAL;
    if (mem->owns_data) {
        free(mem->data);
    }
    free(mem);
    return AV_ERR_OK;
}

/* ── Android libmediandk.so dynamic loader ──────────────────────────────── */

typedef struct AMediaCodec AMediaCodec;
typedef struct AMediaFormat AMediaFormat;

typedef struct {
    int32_t offset;
    int32_t size;
    int64_t presentationTimeUs;
    uint32_t flags;
} HoaAMediaCodecBufferInfo;

typedef struct {
    bool loaded;
    void *handle;
    AMediaCodec *(*createDecoderByType)(const char *mime);
    AMediaCodec *(*createEncoderByType)(const char *mime);
    AMediaCodec *(*createCodecByName)(const char *name);
    int32_t (*deleteCodec)(AMediaCodec *mc);
    int32_t (*configure)(AMediaCodec *mc, const AMediaFormat *fmt, void *surface, void *crypto, uint32_t flags);
    int32_t (*start)(AMediaCodec *mc);
    int32_t (*stop)(AMediaCodec *mc);
    int32_t (*flush)(AMediaCodec *mc);
    int32_t (*setParameters)(AMediaCodec *mc, const AMediaFormat *params);
    ssize_t (*dequeueInputBuffer)(AMediaCodec *mc, int64_t timeoutUs);
    uint8_t *(*getInputBuffer)(AMediaCodec *mc, size_t idx, size_t *out_size);
    int32_t (*queueInputBuffer)(AMediaCodec *mc, size_t idx, off_t offset, size_t size, uint64_t time, uint32_t flags);
    ssize_t (*dequeueOutputBuffer)(AMediaCodec *mc, HoaAMediaCodecBufferInfo *info, int64_t timeoutUs);
    uint8_t *(*getOutputBuffer)(AMediaCodec *mc, size_t idx, size_t *out_size);
    int32_t (*releaseOutputBuffer)(AMediaCodec *mc, size_t idx, bool render);
    int32_t (*releaseOutputBufferAtTime)(AMediaCodec *mc, size_t idx, int64_t timestampNs);
    AMediaFormat *(*getOutputFormat)(AMediaCodec *mc);

    AMediaFormat *(*fmtNew)(void);
    int32_t (*fmtDelete)(AMediaFormat *fmt);
    void (*fmtSetString)(AMediaFormat *fmt, const char *name, const char *value);
    void (*fmtSetInt32)(AMediaFormat *fmt, const char *name, int32_t value);
    void (*fmtSetInt64)(AMediaFormat *fmt, const char *name, int64_t value);
    void (*fmtSetFloat)(AMediaFormat *fmt, const char *name, float value);
    void (*fmtSetBuffer)(AMediaFormat *fmt, const char *name, const void *data, size_t size);
    bool (*fmtGetInt32)(AMediaFormat *fmt, const char *name, int32_t *out);
    bool (*fmtGetInt64)(AMediaFormat *fmt, const char *name, int64_t *out);
    bool (*fmtGetFloat)(AMediaFormat *fmt, const char *name, float *out);
    bool (*fmtGetString)(AMediaFormat *fmt, const char *name, const char **out);
} HoaMediaNdk;

static HoaMediaNdk g_mndk;
static pthread_once_t g_mndk_once = PTHREAD_ONCE_INIT;

static void init_mediandk(void)
{
    void *h = dlopen("libmediandk.so", RTLD_LAZY);
    if (!h) return;
    g_mndk.handle = h;
    g_mndk.createDecoderByType = (AMediaCodec *(*)(const char *))dlsym(h, "AMediaCodec_createDecoderByType");
    g_mndk.createEncoderByType = (AMediaCodec *(*)(const char *))dlsym(h, "AMediaCodec_createEncoderByType");
    g_mndk.createCodecByName = (AMediaCodec *(*)(const char *))dlsym(h, "AMediaCodec_createCodecByName");
    g_mndk.deleteCodec = (int32_t (*)(AMediaCodec *))dlsym(h, "AMediaCodec_delete");
    g_mndk.configure = (int32_t (*)(AMediaCodec *, const AMediaFormat *, void *, void *, uint32_t))dlsym(h, "AMediaCodec_configure");
    g_mndk.start = (int32_t (*)(AMediaCodec *))dlsym(h, "AMediaCodec_start");
    g_mndk.stop = (int32_t (*)(AMediaCodec *))dlsym(h, "AMediaCodec_stop");
    g_mndk.flush = (int32_t (*)(AMediaCodec *))dlsym(h, "AMediaCodec_flush");
    g_mndk.setParameters = (int32_t (*)(AMediaCodec *, const AMediaFormat *))dlsym(h, "AMediaCodec_setParameters");
    g_mndk.dequeueInputBuffer = (ssize_t (*)(AMediaCodec *, int64_t))dlsym(h, "AMediaCodec_dequeueInputBuffer");
    g_mndk.getInputBuffer = (uint8_t *(*)(AMediaCodec *, size_t, size_t *))dlsym(h, "AMediaCodec_getInputBuffer");
    g_mndk.queueInputBuffer = (int32_t (*)(AMediaCodec *, size_t, off_t, size_t, uint64_t, uint32_t))dlsym(h, "AMediaCodec_queueInputBuffer");
    g_mndk.dequeueOutputBuffer = (ssize_t (*)(AMediaCodec *, HoaAMediaCodecBufferInfo *, int64_t))dlsym(h, "AMediaCodec_dequeueOutputBuffer");
    g_mndk.getOutputBuffer = (uint8_t *(*)(AMediaCodec *, size_t, size_t *))dlsym(h, "AMediaCodec_getOutputBuffer");
    g_mndk.releaseOutputBuffer = (int32_t (*)(AMediaCodec *, size_t, bool))dlsym(h, "AMediaCodec_releaseOutputBuffer");
    g_mndk.releaseOutputBufferAtTime = (int32_t (*)(AMediaCodec *, size_t, int64_t))dlsym(h, "AMediaCodec_releaseOutputBufferAtTime");
    g_mndk.getOutputFormat = (AMediaFormat *(*)(AMediaCodec *))dlsym(h, "AMediaCodec_getOutputFormat");

    g_mndk.fmtNew = (AMediaFormat *(*)(void))dlsym(h, "AMediaFormat_new");
    g_mndk.fmtDelete = (int32_t (*)(AMediaFormat *))dlsym(h, "AMediaFormat_delete");
    g_mndk.fmtSetString = (void (*)(AMediaFormat *, const char *, const char *))dlsym(h, "AMediaFormat_setString");
    g_mndk.fmtSetInt32 = (void (*)(AMediaFormat *, const char *, int32_t))dlsym(h, "AMediaFormat_setInt32");
    g_mndk.fmtSetInt64 = (void (*)(AMediaFormat *, const char *, int64_t))dlsym(h, "AMediaFormat_setInt64");
    g_mndk.fmtSetFloat = (void (*)(AMediaFormat *, const char *, float))dlsym(h, "AMediaFormat_setFloat");
    g_mndk.fmtSetBuffer = (void (*)(AMediaFormat *, const char *, const void *, size_t))dlsym(h, "AMediaFormat_setBuffer");
    g_mndk.fmtGetInt32 = (bool (*)(AMediaFormat *, const char *, int32_t *))dlsym(h, "AMediaFormat_getInt32");
    g_mndk.fmtGetInt64 = (bool (*)(AMediaFormat *, const char *, int64_t *))dlsym(h, "AMediaFormat_getInt64");
    g_mndk.fmtGetFloat = (bool (*)(AMediaFormat *, const char *, float *))dlsym(h, "AMediaFormat_getFloat");
    g_mndk.fmtGetString = (bool (*)(AMediaFormat *, const char *, const char **))dlsym(h, "AMediaFormat_getString");

    g_mndk.loaded = (g_mndk.createDecoderByType && g_mndk.deleteCodec && g_mndk.configure &&
                     g_mndk.start && g_mndk.stop && g_mndk.flush &&
                     g_mndk.dequeueInputBuffer && g_mndk.getInputBuffer && g_mndk.queueInputBuffer &&
                     g_mndk.dequeueOutputBuffer && g_mndk.getOutputBuffer && g_mndk.releaseOutputBuffer &&
                     g_mndk.fmtNew && g_mndk.fmtDelete && g_mndk.fmtSetString && g_mndk.fmtSetInt32);
}

static const char *ohos_key_to_android(const char *k)
{
    if (!k) return NULL;
    if (strcmp(k, "codec_mime") == 0) return "mime";
    if (strcmp(k, "sample_rate") == 0) return "sample-rate";
    if (strcmp(k, "channel_count") == 0) return "channel-count";
    if (strcmp(k, "frame_rate") == 0) return "frame-rate";
    if (strcmp(k, "max_input_size") == 0) return "max-input-size";
    if (strcmp(k, "codec_config") == 0) return "csd-0";
    if (strcmp(k, "rotation_angle") == 0) return "rotation-degrees";
    if (strcmp(k, "i_frame_interval") == 0) return "i-frame-interval";
    if (strcmp(k, "pixel_format") == 0) return "color-format";
    if (strcmp(k, "audio_sample_format") == 0) return "pcm-encoding";
    if (strcmp(k, "aac_is_adts") == 0) return "is-adts";
    if (strcmp(k, "duration") == 0) return "durationUs";
    return k;
}

/* Derive an Android mime type from a codec component name.
 * OH_VideoDecoder_CreateByName()/OH_AudioCodec_CreateByName() take a name only, so
 * the OH format handed to Configure() normally carries no codec_mime. Android's
 * AMediaCodec_configure() rejects a format without "mime" (BAD_VALUE / -22), so we
 * must reconstruct it from the component name. */
static const char *hoa_guess_mime_from_name(const char *name)
{
    if (!name || !name[0]) return NULL;
    if (strstr(name, "hevc") || strstr(name, "h265")) return "video/hevc";
    if (strstr(name, "avc") || strstr(name, "h264") || strstr(name, "h.264")) return "video/avc";
    if (strstr(name, "vp9")) return "video/x-vnd.on2.vp9";
    if (strstr(name, "vp8")) return "video/x-vnd.on2.vp8";
    if (strstr(name, "av1")) return "video/av01";
    if (strstr(name, "mpeg4")) return "video/mp4v-es";
    if (strstr(name, "mpeg2")) return "video/mpeg2";
    if (strstr(name, "aac")) return "audio/mp4a-latm";
    if (strstr(name, "opus")) return "audio/opus";
    if (strstr(name, "vorbis")) return "audio/vorbis";
    if (strstr(name, "flac")) return "audio/flac";
    if (strstr(name, "mp3")) return "audio/mpeg";
    if (strstr(name, "raw")) return "audio/raw";
    return NULL;
}

static AMediaFormat *ohos_format_to_android(const OH_AVFormat *src, const char *fallbackMime)
{
    if (!g_mndk.loaded || !g_mndk.fmtNew) return NULL;
    AMediaFormat *af = g_mndk.fmtNew();
    if (!af) return NULL;

    bool hasMime = false;
    if (src) {
        for (uint32_t i = 0; i < src->count; i++) {
            const struct avfmt_entry *e = &src->entries[i];
            const char *ak = ohos_key_to_android(e->key);
            if (!ak) continue;
            if (strcmp(ak, "mime") == 0) hasMime = true;
            switch (e->type) {
                case AVFMT_INT32:
                    if (strcmp(ak, "color-format") == 0) {
                        /* Map OH_AVPixelFormat (1=I420, 2=NV12, 3=NV21, 5=RGBA) to MediaCodec flexible YUV420 */
                        int32_t cf = 0x7F420888; /* COLOR_FormatYUV420Flexible */
                        g_mndk.fmtSetInt32(af, ak, cf);
                    } else {
                        g_mndk.fmtSetInt32(af, ak, e->val.i32);
                    }
                    break;
                case AVFMT_UINT32:
                    g_mndk.fmtSetInt32(af, ak, (int32_t)e->val.u32);
                    break;
                case AVFMT_INT64:
                    if (g_mndk.fmtSetInt64) g_mndk.fmtSetInt64(af, ak, e->val.i64);
                    break;
                case AVFMT_FLOAT:
                    if (g_mndk.fmtSetFloat) g_mndk.fmtSetFloat(af, ak, e->val.f32);
                    break;
                case AVFMT_DOUBLE:
                    if (g_mndk.fmtSetFloat) g_mndk.fmtSetFloat(af, ak, (float)e->val.f64);
                    break;
                case AVFMT_STRING:
                    if (e->val.str) g_mndk.fmtSetString(af, ak, e->val.str);
                    break;
                case AVFMT_BUFFER:
                    if (g_mndk.fmtSetBuffer && e->val.buf.addr && e->val.buf.size > 0) {
                        g_mndk.fmtSetBuffer(af, ak, e->val.buf.addr, e->val.buf.size);
                    }
                    break;
                default:
                    break;
            }
        }
    }
    if (!hasMime && fallbackMime && fallbackMime[0]) {
        g_mndk.fmtSetString(af, "mime", fallbackMime);
    }
    return af;
}

static OH_AVFormat *android_format_to_ohos(AMediaFormat *af)
{
    OH_AVFormat *out = OH_AVFormat_Create();
    if (!out || !af || !g_mndk.loaded) return out;

    int32_t iv = 0;
    int64_t lv = 0;
    float fv = 0.0f;
    const char *sv = NULL;

    if (g_mndk.fmtGetString && g_mndk.fmtGetString(af, "mime", &sv) && sv) {
        OH_AVFormat_SetStringValue(out, "codec_mime", sv);
    }
    if (g_mndk.fmtGetInt32) {
        if (g_mndk.fmtGetInt32(af, "width", &iv)) OH_AVFormat_SetIntValue(out, "width", iv);
        if (g_mndk.fmtGetInt32(af, "height", &iv)) OH_AVFormat_SetIntValue(out, "height", iv);
        if (g_mndk.fmtGetInt32(af, "stride", &iv)) OH_AVFormat_SetIntValue(out, "stride", iv);
        if (g_mndk.fmtGetInt32(af, "slice-height", &iv)) OH_AVFormat_SetIntValue(out, "video_slice_height", iv);
        if (g_mndk.fmtGetInt32(af, "sample-rate", &iv)) OH_AVFormat_SetIntValue(out, "sample_rate", iv);
        if (g_mndk.fmtGetInt32(af, "channel-count", &iv)) OH_AVFormat_SetIntValue(out, "channel_count", iv);
        if (g_mndk.fmtGetInt32(af, "bitrate", &iv)) OH_AVFormat_SetIntValue(out, "bitrate", iv);
        if (g_mndk.fmtGetInt32(af, "crop-left", &iv)) OH_AVFormat_SetIntValue(out, "video_crop_left", iv);
        if (g_mndk.fmtGetInt32(af, "crop-right", &iv)) OH_AVFormat_SetIntValue(out, "video_crop_right", iv);
        if (g_mndk.fmtGetInt32(af, "crop-top", &iv)) OH_AVFormat_SetIntValue(out, "video_crop_top", iv);
        if (g_mndk.fmtGetInt32(af, "crop-bottom", &iv)) OH_AVFormat_SetIntValue(out, "video_crop_bottom", iv);
    }
    if (g_mndk.fmtGetInt64 && g_mndk.fmtGetInt64(af, "durationUs", &lv)) {
        OH_AVFormat_SetLongValue(out, "duration", lv);
    }
    if (g_mndk.fmtGetFloat && g_mndk.fmtGetFloat(af, "frame-rate", &fv)) {
        OH_AVFormat_SetDoubleValue(out, "frame_rate", (double)fv);
    }
    return out;
}

static uint32_t ohos_flags_to_android(uint32_t ohFlags)
{
    uint32_t af = 0;
    if (ohFlags & AVCODEC_BUFFER_FLAGS_EOS) af |= 4u;        /* AMEDIACODEC_BUFFER_FLAG_END_OF_STREAM */
    if (ohFlags & AVCODEC_BUFFER_FLAGS_SYNC_FRAME) af |= 1u; /* AMEDIACODEC_BUFFER_FLAG_KEY_FRAME */
    if (ohFlags & AVCODEC_BUFFER_FLAGS_CODEC_DATA) af |= 2u; /* AMEDIACODEC_BUFFER_FLAG_CODEC_CONFIG */
    return af;
}

static uint32_t android_flags_to_ohos(uint32_t aFlags)
{
    uint32_t oh = 0;
    if (aFlags & 4u) oh |= AVCODEC_BUFFER_FLAGS_EOS;
    if (aFlags & 1u) oh |= AVCODEC_BUFFER_FLAGS_SYNC_FRAME;
    if (aFlags & 2u) oh |= AVCODEC_BUFFER_FLAGS_CODEC_DATA;
    return oh;
}

/* Safely extract ANativeWindow* from HOA's OHNativeWindow wrapper. */
#define HOA_NATIVE_WINDOW_MAGIC 0x6E776E64
typedef struct {
    int32_t magic;
    atomic_int_fast32_t ref_count;
    pthread_mutex_t lock;
    void *anw;
} HoaNativeWindowPrefix;

static void *extract_anw(void *ohWindow)
{
    if (!ohWindow) return NULL;
#ifdef __ANDROID__
    HoaNativeWindowPrefix *w = (HoaNativeWindowPrefix *)ohWindow;
    if (w->magic == HOA_NATIVE_WINDOW_MAGIC) {
        return w->anw;
    }
#endif
    return NULL;
}

/* ── Unified OH_AVCodec (OH_VideoDecoder_* & OH_AudioCodec_*) ───────────── */

typedef struct OH_AVCodec OH_AVCodec;

typedef void (*OH_AVCodecOnError)(OH_AVCodec *codec, int32_t errorCode, void *userData);
typedef void (*OH_AVCodecOnStreamChanged)(OH_AVCodec *codec, OH_AVFormat *format, void *userData);
typedef void (*OH_AVCodecOnNeedInputData)(OH_AVCodec *codec, uint32_t index, OH_AVMemory *data, void *userData);
typedef void (*OH_AVCodecOnNewOutputData)(OH_AVCodec *codec, uint32_t index, OH_AVMemory *data, OH_AVCodecBufferAttr *attr, void *userData);
typedef void (*OH_AVCodecOnNeedInputBuffer)(OH_AVCodec *codec, uint32_t index, OH_AVBuffer *buffer, void *userData);
typedef void (*OH_AVCodecOnNewOutputBuffer)(OH_AVCodec *codec, uint32_t index, OH_AVBuffer *buffer, void *userData);

typedef struct OH_AVCodecAsyncCallback {
    OH_AVCodecOnError onError;
    OH_AVCodecOnStreamChanged onStreamChanged;
    OH_AVCodecOnNeedInputData onNeedInputData;
    OH_AVCodecOnNewOutputData onNewOutputData;
} OH_AVCodecAsyncCallback;

typedef struct OH_AVCodecCallback {
    OH_AVCodecOnError onError;
    OH_AVCodecOnStreamChanged onStreamChanged;
    OH_AVCodecOnNeedInputBuffer onNeedInputBuffer;
    OH_AVCodecOnNewOutputBuffer onNewOutputBuffer;
} OH_AVCodecCallback;

typedef enum {
    CODEC_STATE_IDLE = 0,
    CODEC_STATE_CONFIGURED,
    CODEC_STATE_PREPARED,
    CODEC_STATE_RUNNING,
    CODEC_STATE_FLUSHED,
    CODEC_STATE_STOPPED,
    CODEC_STATE_ERROR,
} CodecState;

#define HOA_CODEC_MAGIC 0x41564344u /* 'AVCD' */
#define HOA_CODEC_SLOTS 8
#define HOA_CODEC_MAX_SLOTS 64
#define HOA_CODEC_DEFAULT_BUF_SIZE (256 * 1024)

struct OH_AVCodec {
    uint32_t magic;
    bool isVideo;
    bool isEncoder;
    char mime[128];
    char name[128];

    pthread_mutex_t mu;
    pthread_cond_t cv;

    CodecState state;
    bool syncMode;
    bool hasNewCb;
    bool hasLegacyCb;
    OH_AVCodecCallback newCb;
    OH_AVCodecAsyncCallback legacyCb;
    void *userData;

    void *ohWindow;
    void *anw;
    OH_AVFormat *configFmt;
    OH_AVFormat *outputFmt;

    /* Android MediaCodec handle (NULL in software fallback mode) */
    AMediaCodec *mc;
    OH_AVBuffer *mcInWrap[HOA_CODEC_MAX_SLOTS];
    OH_AVBuffer *mcOutWrap[HOA_CODEC_MAX_SLOTS];
    OH_AVMemory *mcInMem[HOA_CODEC_MAX_SLOTS];
    OH_AVMemory *mcOutMem[HOA_CODEC_MAX_SLOTS];
    bool mcWrapReady;   /* per-slot wrappers pre-allocated (no churn per frame) */

    /* Software fallback buffer queues */
    OH_AVBuffer *swInBufs[HOA_CODEC_SLOTS];
    OH_AVBuffer *swOutBufs[HOA_CODEC_SLOTS];
    OH_AVMemory *swInMems[HOA_CODEC_SLOTS];
    OH_AVMemory *swOutMems[HOA_CODEC_SLOTS];
    bool swInOwnedByClient[HOA_CODEC_SLOTS];
    bool swOutReady[HOA_CODEC_SLOTS];
    bool swOutOwnedByClient[HOA_CODEC_SLOTS];
    uint32_t swInFreeQ[HOA_CODEC_SLOTS];
    uint32_t swInFreeHead, swInFreeTail, swInFreeCount;
    uint32_t swOutReadyQ[HOA_CODEC_SLOTS];
    uint32_t swOutReadyHead, swOutReadyTail, swOutReadyCount;

    /* Async pump thread */
    bool workerRunning;
    bool workerStop;
    bool mcConfigured;   /* AMediaCodec configure() done (deferred until Start) */
    pthread_t workerThread;
};

static bool valid_codec(const OH_AVCodec *c, bool expectVideo)
{
    return c != NULL && c->magic == HOA_CODEC_MAGIC && c->isVideo == expectVideo;
}

static void sw_reset_queues_locked(OH_AVCodec *c)
{
    c->swInFreeHead = c->swInFreeTail = c->swInFreeCount = 0;
    c->swOutReadyHead = c->swOutReadyTail = c->swOutReadyCount = 0;
    for (uint32_t i = 0; i < HOA_CODEC_SLOTS; i++) {
        c->swInOwnedByClient[i] = false;
        c->swOutReady[i] = false;
        c->swOutOwnedByClient[i] = false;
        c->swInFreeQ[c->swInFreeTail] = i;
        c->swInFreeTail = (c->swInFreeTail + 1) % HOA_CODEC_SLOTS;
        c->swInFreeCount++;
    }
}

static void sw_ensure_buffers_locked(OH_AVCodec *c)
{
    int32_t bufSz = HOA_CODEC_DEFAULT_BUF_SIZE;
    if (c->configFmt) {
        int32_t req = 0;
        if (OH_AVFormat_GetIntValue(c->configFmt, "max_input_size", &req) && req > 0 && req <= 16 * 1024 * 1024) {
            bufSz = req;
        }
    }
    for (uint32_t i = 0; i < HOA_CODEC_SLOTS; i++) {
        if (!c->swInBufs[i]) {
            c->swInBufs[i] = OH_AVBuffer_Create(bufSz);
        }
        if (!c->swOutBufs[i]) {
            c->swOutBufs[i] = OH_AVBuffer_Create(bufSz);
        }
        if (!c->swInMems[i] && c->swInBufs[i]) {
            c->swInMems[i] = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
            if (c->swInMems[i]) {
                c->swInMems[i]->data = c->swInBufs[i]->data;
                c->swInMems[i]->size = c->swInBufs[i]->capacity;
                c->swInMems[i]->owns_data = false;
            }
        }
        if (!c->swOutMems[i] && c->swOutBufs[i]) {
            c->swOutMems[i] = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
            if (c->swOutMems[i]) {
                c->swOutMems[i]->data = c->swOutBufs[i]->data;
                c->swOutMems[i]->size = c->swOutBufs[i]->capacity;
                c->swOutMems[i]->owns_data = false;
            }
        }
    }
    sw_reset_queues_locked(c);
}

static void free_mc_wrappers(OH_AVCodec *c)
{
    for (int i = 0; i < HOA_CODEC_MAX_SLOTS; i++) {
        if (c->mcInWrap[i]) { OH_AVBuffer_Destroy(c->mcInWrap[i]); c->mcInWrap[i] = NULL; }
        if (c->mcOutWrap[i]) { OH_AVBuffer_Destroy(c->mcOutWrap[i]); c->mcOutWrap[i] = NULL; }
        if (c->mcInMem[i]) { OH_AVMemory_Destroy(c->mcInMem[i]); c->mcInMem[i] = NULL; }
        if (c->mcOutMem[i]) { OH_AVMemory_Destroy(c->mcOutMem[i]); c->mcOutMem[i] = NULL; }
    }
    c->mcWrapReady = false;
}

/* Allocate the per-slot OH_AVBuffer/OH_AVMemory wrappers exactly once.  Buffer
 * indices handed out by Android MediaCodec live as long as the configured
 * codec, and we refresh the pointer/capacity/attr fields in place on every
 * callback -- this removes a calloc()+free() pair for each input and output
 * frame (4 allocations/frame at 30 fps = ~240/s). */
static void ensure_mc_wrappers_locked(OH_AVCodec *c)
{
    if (c->mcWrapReady) return;
    for (int i = 0; i < HOA_CODEC_MAX_SLOTS; i++) {
        if (!c->mcInWrap[i]) c->mcInWrap[i] = avbuffer_wrap_external(NULL, 0);
        if (!c->mcOutWrap[i]) c->mcOutWrap[i] = avbuffer_wrap_external(NULL, 0);
        if (!c->mcInMem[i]) c->mcInMem[i] = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
        if (!c->mcOutMem[i]) c->mcOutMem[i] = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
    }
    c->mcWrapReady = true;
}

static void *codec_async_worker(void *arg)
{
    OH_AVCodec *c = (OH_AVCodec *)arg;
    while (true) {
        pthread_mutex_lock(&c->mu);
        if (c->workerStop || c->state != CODEC_STATE_RUNNING) {
            pthread_mutex_unlock(&c->mu);
            break;
        }

        AMediaCodec *mc = c->mc;
        OH_AVCodecCallback newCb = c->newCb;
        OH_AVCodecAsyncCallback legCb = c->legacyCb;
        bool hasNew = c->hasNewCb;
        bool hasLeg = c->hasLegacyCb;
        void *ud = c->userData;

        if (mc && g_mndk.loaded) {
            pthread_mutex_unlock(&c->mu);
            /* Adaptive polling.  The old loop called
             * dequeueInputBuffer(5000) then dequeueOutputBuffer(5000): an idle
             * codec (paused / seeking / buffering) was woken ~400x/s per codec,
             * and even a busy codec paid a 5 ms stall whenever the input side
             * was temporarily full.  Now input is non-blocking, and the output
             * wait is only blocking when there was no input work to do -- so a
             * busy 30 fps codec never sleeps, while an idle one parks until the
             * next frame is decodable (still returning immediately when it is). */
            ssize_t inIdx = g_mndk.dequeueInputBuffer(mc, 0);
            if (inIdx >= 0 && inIdx < HOA_CODEC_MAX_SLOTS) {
                size_t cap = 0;
                uint8_t *ptr = g_mndk.getInputBuffer(mc, (size_t)inIdx, &cap);
                pthread_mutex_lock(&c->mu);
                if (!c->workerStop && c->state == CODEC_STATE_RUNNING) {
                    ensure_mc_wrappers_locked(c);
                    OH_AVBuffer *b = c->mcInWrap[inIdx];
                    OH_AVMemory *m = c->mcInMem[inIdx];
                    if (b) avbuffer_rebind_external(b, ptr, (int32_t)cap);
                    if (m) {
                        m->data = ptr;
                        m->size = (int32_t)cap;
                        m->owns_data = false;
                    }
                    pthread_mutex_unlock(&c->mu);
                    if (hasNew && newCb.onNeedInputBuffer && b) {
                        newCb.onNeedInputBuffer(c, (uint32_t)inIdx, b, ud);
                    } else if (hasLeg && legCb.onNeedInputData && m) {
                        legCb.onNeedInputData(c, (uint32_t)inIdx, m, ud);
                    }
                } else {
                    pthread_mutex_unlock(&c->mu);
                }
            }

            HoaAMediaCodecBufferInfo info;
            memset(&info, 0, sizeof(info));
            /* If an input buffer was just handed to the client, keep the loop
             * non-blocking so its PushInputBuffer() is picked up immediately;
             * otherwise block briefly (10 ms rather than the old 5 ms spin on
             * both dequeue calls) so an idle codec stops waking 400x/s. */
            int64_t outTimeoutUs = (inIdx >= 0) ? 0 : 10000;
            ssize_t outIdx = g_mndk.dequeueOutputBuffer(mc, &info, outTimeoutUs);
            if (outIdx == -2) { /* AMEDIACODEC_INFO_OUTPUT_FORMAT_CHANGED */
                AMediaFormat *af = g_mndk.getOutputFormat ? g_mndk.getOutputFormat(mc) : NULL;
                OH_AVFormat *of = android_format_to_ohos(af);
                if (af && g_mndk.fmtDelete) g_mndk.fmtDelete(af);
                pthread_mutex_lock(&c->mu);
                OH_AVFormat_Destroy(c->outputFmt);
                c->outputFmt = of;
                bool active = (!c->workerStop && c->state == CODEC_STATE_RUNNING);
                pthread_mutex_unlock(&c->mu);
                if (active && of) {
                    if (hasNew && newCb.onStreamChanged) newCb.onStreamChanged(c, of, ud);
                    else if (hasLeg && legCb.onStreamChanged) legCb.onStreamChanged(c, of, ud);
                }
            } else if (outIdx >= 0 && outIdx < HOA_CODEC_MAX_SLOTS) {
                size_t cap = 0;
                uint8_t *ptr = g_mndk.getOutputBuffer(mc, (size_t)outIdx, &cap);
                OH_AVCodecBufferAttr attr;
                attr.pts = info.presentationTimeUs;
                attr.size = info.size;
                attr.offset = info.offset;
                attr.flags = android_flags_to_ohos(info.flags);

                pthread_mutex_lock(&c->mu);
                if (!c->workerStop && c->state == CODEC_STATE_RUNNING) {
                    ensure_mc_wrappers_locked(c);
                    OH_AVBuffer *b = c->mcOutWrap[outIdx];
                    OH_AVMemory *m = c->mcOutMem[outIdx];
                    if (b) { avbuffer_rebind_external(b, ptr, (int32_t)cap); b->attr = attr; }
                    if (m) {
                        m->data = ptr;
                        m->size = (int32_t)cap;
                        m->owns_data = false;
                    }
                    pthread_mutex_unlock(&c->mu);
                    if (hasNew && newCb.onNewOutputBuffer && b) {
                        newCb.onNewOutputBuffer(c, (uint32_t)outIdx, b, ud);
                    } else if (hasLeg && legCb.onNewOutputData && m) {
                        legCb.onNewOutputData(c, (uint32_t)outIdx, m, &attr, ud);
                    }
                } else {
                    pthread_mutex_unlock(&c->mu);
                }
            }
            continue;
        }

        /* Software fallback async delivery */
        bool delivered = false;
        if (c->swInFreeCount > 0) {
            uint32_t idx = c->swInFreeQ[c->swInFreeHead];
            c->swInFreeHead = (c->swInFreeHead + 1) % HOA_CODEC_SLOTS;
            c->swInFreeCount--;
            c->swInOwnedByClient[idx] = true;
            OH_AVBuffer *b = c->swInBufs[idx];
            OH_AVMemory *m = c->swInMems[idx];
            pthread_mutex_unlock(&c->mu);
            if (hasNew && newCb.onNeedInputBuffer && b) {
                newCb.onNeedInputBuffer(c, idx, b, ud);
            } else if (hasLeg && legCb.onNeedInputData && m) {
                legCb.onNeedInputData(c, idx, m, ud);
            }
            delivered = true;
            pthread_mutex_lock(&c->mu);
        }
        if (!c->workerStop && c->state == CODEC_STATE_RUNNING && c->swOutReadyCount > 0) {
            uint32_t idx = c->swOutReadyQ[c->swOutReadyHead];
            c->swOutReadyHead = (c->swOutReadyHead + 1) % HOA_CODEC_SLOTS;
            c->swOutReadyCount--;
            c->swOutReady[idx] = false;
            c->swOutOwnedByClient[idx] = true;
            OH_AVBuffer *b = c->swOutBufs[idx];
            OH_AVMemory *m = c->swOutMems[idx];
            OH_AVCodecBufferAttr attr = b ? b->attr : (OH_AVCodecBufferAttr){0};
            pthread_mutex_unlock(&c->mu);
            if (hasNew && newCb.onNewOutputBuffer && b) {
                newCb.onNewOutputBuffer(c, idx, b, ud);
            } else if (hasLeg && legCb.onNewOutputData && m) {
                legCb.onNewOutputData(c, idx, m, &attr, ud);
            }
            delivered = true;
            pthread_mutex_lock(&c->mu);
        }
        if (!delivered && !c->workerStop && c->state == CODEC_STATE_RUNNING) {
            pthread_cond_wait(&c->cv, &c->mu);
        }
        pthread_mutex_unlock(&c->mu);
    }
    return NULL;
}

static void stop_worker_locked(OH_AVCodec *c)
{
    if (!c->workerRunning) return;
    c->workerStop = true;
    pthread_cond_broadcast(&c->cv);
    pthread_t th = c->workerThread;
    c->workerRunning = false;
    pthread_mutex_unlock(&c->mu);
    pthread_join(th, NULL);
    pthread_mutex_lock(&c->mu);
    c->workerStop = false;
}

static OH_AVCodec *codec_create_common(const char *mime, const char *name, bool isVideo, bool isEncoder)
{
    if ((!mime || !mime[0]) && (!name || !name[0])) return NULL;
    pthread_once(&g_mndk_once, init_mediandk);

    OH_AVCodec *c = (OH_AVCodec *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->magic = HOA_CODEC_MAGIC;
    c->isVideo = isVideo;
    c->isEncoder = isEncoder;
    if (mime) snprintf(c->mime, sizeof(c->mime), "%s", mime);
    if (name) snprintf(c->name, sizeof(c->name), "%s", name);
    pthread_mutex_init(&c->mu, NULL);
    pthread_cond_init(&c->cv, NULL);
    c->state = CODEC_STATE_IDLE;

    if (g_mndk.loaded) {
        if (name && name[0] && g_mndk.createCodecByName) {
            c->mc = g_mndk.createCodecByName(name);
        }
        if (!c->mc && mime && mime[0]) {
            if (isEncoder && g_mndk.createEncoderByType) {
                c->mc = g_mndk.createEncoderByType(mime);
            } else if (!isEncoder && g_mndk.createDecoderByType) {
                c->mc = g_mndk.createDecoderByType(mime);
            }
        }
    }
    return c;
}

static OH_AVErrCode codec_destroy_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    c->magic = 0;
    stop_worker_locked(c);
    if (c->mc && g_mndk.loaded) {
        if (c->state == CODEC_STATE_RUNNING || c->state == CODEC_STATE_FLUSHED) {
            g_mndk.stop(c->mc);
        }
        g_mndk.deleteCodec(c->mc);
        c->mc = NULL;
    }
    free_mc_wrappers(c);
    for (uint32_t i = 0; i < HOA_CODEC_SLOTS; i++) {
        if (c->swInBufs[i]) OH_AVBuffer_Destroy(c->swInBufs[i]);
        if (c->swOutBufs[i]) OH_AVBuffer_Destroy(c->swOutBufs[i]);
        if (c->swInMems[i]) OH_AVMemory_Destroy(c->swInMems[i]);
        if (c->swOutMems[i]) OH_AVMemory_Destroy(c->swOutMems[i]);
    }
    OH_AVFormat_Destroy(c->configFmt);
    OH_AVFormat_Destroy(c->outputFmt);
    pthread_mutex_unlock(&c->mu);
    pthread_cond_destroy(&c->cv);
    pthread_mutex_destroy(&c->mu);
    free(c);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_configure_common(OH_AVCodec *c, const OH_AVFormat *format, bool expectVideo)
{
    if (!valid_codec(c, expectVideo) || !format) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_IDLE) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    OH_AVFormat_Destroy(c->configFmt);
    c->configFmt = OH_AVFormat_Create();
    if (!c->configFmt || !OH_AVFormat_Copy(c->configFmt, (OH_AVFormat *)format)) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_NO_MEMORY;
    }
    int32_t syncFlag = 0;
    if (OH_AVFormat_GetIntValue(c->configFmt, "enable_sync_mode", &syncFlag) && syncFlag != 0) {
        c->syncMode = true;
    }
    OH_AVFormat_Destroy(c->outputFmt);
    c->outputFmt = OH_AVFormat_Create();
    if (c->outputFmt) {
        OH_AVFormat_Copy(c->outputFmt, c->configFmt);
    }

    /* Android's AMediaCodec_configure() must be called with the output surface. The OHOS
     * API allows OH_VideoDecoder_SetSurface() to be called after Configure() (players
     * routinely do so to attach an XComponent surface created later), so defer the
     * actual AMediaCodec configure/start to Start(). */
    c->mcConfigured = false;
    if (!c->mc) {
        sw_ensure_buffers_locked(c);
    }
    c->state = CODEC_STATE_CONFIGURED;
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_prepare_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_CONFIGURED && c->state != CODEC_STATE_PREPARED) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    c->state = CODEC_STATE_PREPARED;
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_start_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_CONFIGURED && c->state != CODEC_STATE_PREPARED &&
        c->state != CODEC_STATE_FLUSHED && c->state != CODEC_STATE_STOPPED) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (c->mc && g_mndk.loaded) {
        int32_t st = 0;
        bool fresh = false;
        if (!c->mcConfigured) {
            const char *mime = c->mime[0] ? c->mime : NULL;
            if (!mime) mime = hoa_guess_mime_from_name(c->name[0] ? c->name : NULL);
            AMediaFormat *af = c->configFmt ? ohos_format_to_android(c->configFmt, mime) : NULL;
            if (af) {
                st = g_mndk.configure(c->mc, af, c->anw, NULL, c->isEncoder ? 1u : 0u);
                g_mndk.fmtDelete(af);
                if (st != 0) {
                    LOGW("AMediaCodec_configure failed (%d); falling back to software mode", st);
                    g_mndk.deleteCodec(c->mc);
                    c->mc = NULL;
                } else {
                    c->mcConfigured = true;
                    fresh = true;
                    LOGD("configured %s (mime=%s, surface=%p, %ux%u)",
                         c->name[0] ? c->name : c->mime, mime ? mime : "?", c->anw,
                         (unsigned)0, (unsigned)0);
                }
            } else {
                /* No format available - cannot configure, bail to software path. */
                LOGW("no format for AMediaCodec_configure; software fallback");
                g_mndk.deleteCodec(c->mc);
                c->mc = NULL;
                st = -1;
            }
        }
        if (c->mc && g_mndk.loaded) {
            if (fresh || c->state == CODEC_STATE_CONFIGURED || c->state == CODEC_STATE_PREPARED) {
                st = g_mndk.start(c->mc);
                if (st != 0) {
                    LOGW("AMediaCodec_start failed (%d)", st);
                    c->state = CODEC_STATE_ERROR;
                    pthread_mutex_unlock(&c->mu);
                    return AV_ERR_UNKNOWN;
                }
            }
            /* After flush()/stop() the Android codec remains Running: do not call start() again. */
        }
        if (!c->mc) sw_ensure_buffers_locked(c);
    } else {
        sw_ensure_buffers_locked(c);
    }
    c->state = CODEC_STATE_RUNNING;

    if (!c->syncMode && (c->hasNewCb || c->hasLegacyCb) && !c->workerRunning) {
        c->workerStop = false;
        if (pthread_create(&c->workerThread, NULL, codec_async_worker, c) == 0) {
            c->workerRunning = true;
        }
    }
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_stop_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING && c->state != CODEC_STATE_FLUSHED) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    c->state = CODEC_STATE_STOPPED;
    stop_worker_locked(c);
    if (c->mc && g_mndk.loaded) {
        g_mndk.stop(c->mc);
    }
    sw_reset_queues_locked(c);
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_flush_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING && c->state != CODEC_STATE_FLUSHED) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    c->state = CODEC_STATE_FLUSHED;
    stop_worker_locked(c);
    if (c->mc && g_mndk.loaded) {
        g_mndk.flush(c->mc);
    }
    sw_reset_queues_locked(c);
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_reset_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    c->state = CODEC_STATE_IDLE;
    stop_worker_locked(c);
    if (c->mc && g_mndk.loaded) {
        g_mndk.stop(c->mc);
    }
    free_mc_wrappers(c);
    OH_AVFormat_Destroy(c->configFmt);
    c->configFmt = NULL;
    OH_AVFormat_Destroy(c->outputFmt);
    c->outputFmt = NULL;
    sw_reset_queues_locked(c);
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVFormat *codec_get_output_desc_common(OH_AVCodec *c, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return NULL;
    pthread_mutex_lock(&c->mu);
    if (c->mc && g_mndk.loaded && g_mndk.getOutputFormat &&
        (c->state == CODEC_STATE_RUNNING || c->state == CODEC_STATE_FLUSHED)) {
        AMediaFormat *af = g_mndk.getOutputFormat(c->mc);
        if (af) {
            OH_AVFormat *of = android_format_to_ohos(af);
            g_mndk.fmtDelete(af);
            pthread_mutex_unlock(&c->mu);
            return of;
        }
    }
    OH_AVFormat *copy = OH_AVFormat_Create();
    if (copy && c->outputFmt) {
        OH_AVFormat_Copy(copy, c->outputFmt);
    } else if (copy && c->configFmt) {
        OH_AVFormat_Copy(copy, c->configFmt);
    }
    pthread_mutex_unlock(&c->mu);
    return copy;
}

static OH_AVErrCode codec_set_param_common(OH_AVCodec *c, const OH_AVFormat *format, bool expectVideo)
{
    if (!valid_codec(c, expectVideo) || !format) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (!c->configFmt) c->configFmt = OH_AVFormat_Create();
    if (c->configFmt) OH_AVFormat_Copy(c->configFmt, (OH_AVFormat *)format);
    if (c->mc && g_mndk.loaded && g_mndk.setParameters) {
        AMediaFormat *af = ohos_format_to_android(format, NULL);
        if (af) {
            g_mndk.setParameters(c->mc, af);
            g_mndk.fmtDelete(af);
        }
    }
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static void make_abs_timeout(int64_t timeoutUs, struct timespec *ts)
{
    clock_gettime(CLOCK_REALTIME, ts);
    int64_t addNs = timeoutUs * 1000LL;
    ts->tv_sec += addNs / 1000000000LL;
    ts->tv_nsec += addNs % 1000000000LL;
    if (ts->tv_nsec >= 1000000000LL) {
        ts->tv_sec += 1;
        ts->tv_nsec -= 1000000000LL;
    }
}

static OH_AVErrCode codec_query_input_common(OH_AVCodec *c, uint32_t *index, int64_t timeoutUs, bool expectVideo)
{
    if (!valid_codec(c, expectVideo) || !index) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (c->mc && g_mndk.loaded) {
        AMediaCodec *mc = c->mc;
        pthread_mutex_unlock(&c->mu);
        ssize_t idx = g_mndk.dequeueInputBuffer(mc, timeoutUs);
        if (idx < 0) return AV_ERR_TRY_AGAIN_LATER;
        if (idx >= HOA_CODEC_MAX_SLOTS) return AV_ERR_UNKNOWN;
        size_t cap = 0;
        uint8_t *ptr = g_mndk.getInputBuffer(mc, (size_t)idx, &cap);
        pthread_mutex_lock(&c->mu);
        ensure_mc_wrappers_locked(c);
        if (c->mcInWrap[idx]) avbuffer_rebind_external(c->mcInWrap[idx], ptr, (int32_t)cap);
        pthread_mutex_unlock(&c->mu);
        *index = (uint32_t)idx;
        return AV_ERR_OK;
    }

    while (c->swInFreeCount == 0 && c->state == CODEC_STATE_RUNNING) {
        if (timeoutUs == 0) {
            pthread_mutex_unlock(&c->mu);
            return AV_ERR_TRY_AGAIN_LATER;
        }
        if (timeoutUs > 0) {
            struct timespec ts;
            make_abs_timeout(timeoutUs, &ts);
            int rc = pthread_cond_timedwait(&c->cv, &c->mu, &ts);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&c->mu);
                return AV_ERR_TRY_AGAIN_LATER;
            }
        } else {
            pthread_cond_wait(&c->cv, &c->mu);
        }
    }
    if (c->state != CODEC_STATE_RUNNING || c->swInFreeCount == 0) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    uint32_t idx = c->swInFreeQ[c->swInFreeHead];
    c->swInFreeHead = (c->swInFreeHead + 1) % HOA_CODEC_SLOTS;
    c->swInFreeCount--;
    c->swInOwnedByClient[idx] = true;
    *index = idx;
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVBuffer *codec_get_input_common(OH_AVCodec *c, uint32_t index, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return NULL;
    pthread_mutex_lock(&c->mu);
    OH_AVBuffer *res = NULL;
    if (c->mc) {
        if (index < HOA_CODEC_MAX_SLOTS) res = c->mcInWrap[index];
    } else {
        if (index < HOA_CODEC_SLOTS) res = c->swInBufs[index];
    }
    pthread_mutex_unlock(&c->mu);
    return res;
}

static OH_AVErrCode codec_push_input_common(OH_AVCodec *c, uint32_t index, const OH_AVCodecBufferAttr *overrideAttr, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }

    if (c->mc && g_mndk.loaded) {
        if (index >= HOA_CODEC_MAX_SLOTS) {
            pthread_mutex_unlock(&c->mu);
            return AV_ERR_INVALID_VAL;
        }
        OH_AVCodecBufferAttr attr = {0};
        if (overrideAttr) {
            attr = *overrideAttr;
        } else if (c->mcInWrap[index]) {
            attr = c->mcInWrap[index]->attr;
        }
        AMediaCodec *mc = c->mc;
        pthread_mutex_unlock(&c->mu);
        int32_t st = g_mndk.queueInputBuffer(mc, index, (off_t)attr.offset, (size_t)attr.size,
                                             (uint64_t)(attr.pts >= 0 ? attr.pts : 0),
                                             ohos_flags_to_android(attr.flags));
        return (st == 0) ? AV_ERR_OK : AV_ERR_UNKNOWN;
    }

    if (index >= HOA_CODEC_SLOTS || !c->swInOwnedByClient[index]) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_VAL;
    }
    c->swInOwnedByClient[index] = false;
    OH_AVBuffer *inBuf = c->swInBufs[index];
    OH_AVCodecBufferAttr attr = overrideAttr ? *overrideAttr : (inBuf ? inBuf->attr : (OH_AVCodecBufferAttr){0});

    /* Find a free output slot to deliver decoded/passthrough frame */
    int outSlot = -1;
    for (uint32_t i = 0; i < HOA_CODEC_SLOTS; i++) {
        if (!c->swOutReady[i] && !c->swOutOwnedByClient[i]) {
            outSlot = (int)i;
            break;
        }
    }
    if (outSlot >= 0 && c->swOutBufs[outSlot] && inBuf) {
        OH_AVBuffer *outBuf = c->swOutBufs[outSlot];
        int32_t copyLen = attr.size;
        if (copyLen < 0) copyLen = 0;
        if (attr.offset < 0 || attr.offset > inBuf->capacity) copyLen = 0;
        else if (copyLen > inBuf->capacity - attr.offset) copyLen = inBuf->capacity - attr.offset;
        if (copyLen > outBuf->capacity) copyLen = outBuf->capacity;
        if (copyLen > 0) {
            memcpy(outBuf->data, inBuf->data + attr.offset, (size_t)copyLen);
        }
        outBuf->attr.pts = attr.pts;
        outBuf->attr.offset = 0;
        outBuf->attr.size = copyLen;
        outBuf->attr.flags = attr.flags;
        c->swOutReady[outSlot] = true;
        c->swOutReadyQ[c->swOutReadyTail] = (uint32_t)outSlot;
        c->swOutReadyTail = (c->swOutReadyTail + 1) % HOA_CODEC_SLOTS;
        c->swOutReadyCount++;
    }

    /* Return input slot to free queue */
    c->swInFreeQ[c->swInFreeTail] = index;
    c->swInFreeTail = (c->swInFreeTail + 1) % HOA_CODEC_SLOTS;
    c->swInFreeCount++;
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVErrCode codec_query_output_common(OH_AVCodec *c, uint32_t *index, int64_t timeoutUs, bool expectVideo)
{
    if (!valid_codec(c, expectVideo) || !index) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }

    if (c->mc && g_mndk.loaded) {
        AMediaCodec *mc = c->mc;
        pthread_mutex_unlock(&c->mu);
        HoaAMediaCodecBufferInfo info;
        memset(&info, 0, sizeof(info));
        ssize_t idx = g_mndk.dequeueOutputBuffer(mc, &info, timeoutUs);
        if (idx == -2) { /* OUTPUT_FORMAT_CHANGED */
            AMediaFormat *af = g_mndk.getOutputFormat ? g_mndk.getOutputFormat(mc) : NULL;
            if (af) {
                OH_AVFormat *of = android_format_to_ohos(af);
                g_mndk.fmtDelete(af);
                pthread_mutex_lock(&c->mu);
                OH_AVFormat_Destroy(c->outputFmt);
                c->outputFmt = of;
                pthread_mutex_unlock(&c->mu);
            }
            return AV_ERR_TRY_AGAIN_LATER;
        }
        if (idx < 0) return AV_ERR_TRY_AGAIN_LATER;
        if (idx >= HOA_CODEC_MAX_SLOTS) return AV_ERR_UNKNOWN;
        size_t cap = 0;
        uint8_t *ptr = g_mndk.getOutputBuffer(mc, (size_t)idx, &cap);
        pthread_mutex_lock(&c->mu);
        ensure_mc_wrappers_locked(c);
        OH_AVBuffer *wrap = c->mcOutWrap[idx];
        if (wrap) {
            avbuffer_rebind_external(wrap, ptr, (int32_t)cap);
            wrap->attr.pts = info.presentationTimeUs;
            wrap->attr.offset = info.offset;
            wrap->attr.size = info.size;
            wrap->attr.flags = android_flags_to_ohos(info.flags);
        }
        pthread_mutex_unlock(&c->mu);
        *index = (uint32_t)idx;
        return AV_ERR_OK;
    }

    while (c->swOutReadyCount == 0 && c->state == CODEC_STATE_RUNNING) {
        if (timeoutUs == 0) {
            pthread_mutex_unlock(&c->mu);
            return AV_ERR_TRY_AGAIN_LATER;
        }
        if (timeoutUs > 0) {
            struct timespec ts;
            make_abs_timeout(timeoutUs, &ts);
            int rc = pthread_cond_timedwait(&c->cv, &c->mu, &ts);
            if (rc == ETIMEDOUT) {
                pthread_mutex_unlock(&c->mu);
                return AV_ERR_TRY_AGAIN_LATER;
            }
        } else {
            pthread_cond_wait(&c->cv, &c->mu);
        }
    }
    if (c->state != CODEC_STATE_RUNNING || c->swOutReadyCount == 0) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    uint32_t idx = c->swOutReadyQ[c->swOutReadyHead];
    c->swOutReadyHead = (c->swOutReadyHead + 1) % HOA_CODEC_SLOTS;
    c->swOutReadyCount--;
    c->swOutReady[idx] = false;
    c->swOutOwnedByClient[idx] = true;
    *index = idx;
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

static OH_AVBuffer *codec_get_output_common(OH_AVCodec *c, uint32_t index, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return NULL;
    pthread_mutex_lock(&c->mu);
    OH_AVBuffer *res = NULL;
    if (c->mc) {
        if (index < HOA_CODEC_MAX_SLOTS) res = c->mcOutWrap[index];
    } else {
        if (index < HOA_CODEC_SLOTS) res = c->swOutBufs[index];
    }
    pthread_mutex_unlock(&c->mu);
    return res;
}

static OH_AVErrCode codec_release_output_common(OH_AVCodec *c, uint32_t index, bool render, bool hasTime, int64_t tsNs, bool expectVideo)
{
    if (!valid_codec(c, expectVideo)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&c->mu);
    if (c->state != CODEC_STATE_RUNNING) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (c->mc && g_mndk.loaded) {
        AMediaCodec *mc = c->mc;
        pthread_mutex_unlock(&c->mu);
        int32_t st;
        if (render && hasTime && g_mndk.releaseOutputBufferAtTime) {
            st = g_mndk.releaseOutputBufferAtTime(mc, index, tsNs);
        } else {
            st = g_mndk.releaseOutputBuffer(mc, index, render);
        }
        return (st == 0) ? AV_ERR_OK : AV_ERR_UNKNOWN;
    }
    if (index >= HOA_CODEC_SLOTS || !c->swOutOwnedByClient[index]) {
        pthread_mutex_unlock(&c->mu);
        return AV_ERR_INVALID_VAL;
    }
    c->swOutOwnedByClient[index] = false;
    pthread_cond_broadcast(&c->cv);
    pthread_mutex_unlock(&c->mu);
    return AV_ERR_OK;
}

/* ── OH_VideoDecoder_* (27 exports) ─────────────────────────────────────── */

EXPORT OH_AVCodec *OH_VideoDecoder_CreateByMime(const char *mime)
{
    return codec_create_common(mime, NULL, true, false);
}

EXPORT OH_AVCodec *OH_VideoDecoder_CreateByName(const char *name)
{
    return codec_create_common(NULL, name, true, false);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Destroy(OH_AVCodec *codec)
{
    return codec_destroy_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_SetCallback(OH_AVCodec *codec, OH_AVCodecAsyncCallback callback, void *userData)
{
    if (!valid_codec(codec, true)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&codec->mu);
    if (codec->state != CODEC_STATE_IDLE && codec->state != CODEC_STATE_CONFIGURED) {
        pthread_mutex_unlock(&codec->mu);
        return AV_ERR_INVALID_STATE;
    }
    codec->legacyCb = callback;
    codec->hasLegacyCb = true;
    codec->hasNewCb = false;
    codec->userData = userData;
    pthread_mutex_unlock(&codec->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_VideoDecoder_RegisterCallback(OH_AVCodec *codec, OH_AVCodecCallback callback, void *userData)
{
    if (!valid_codec(codec, true)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&codec->mu);
    if (codec->state != CODEC_STATE_IDLE && codec->state != CODEC_STATE_CONFIGURED) {
        pthread_mutex_unlock(&codec->mu);
        return AV_ERR_INVALID_STATE;
    }
    codec->newCb = callback;
    codec->hasNewCb = true;
    codec->hasLegacyCb = false;
    codec->userData = userData;
    pthread_mutex_unlock(&codec->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_VideoDecoder_SetSurface(OH_AVCodec *codec, void *window)
{
    if (!valid_codec(codec, true) || !window) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&codec->mu);
    codec->ohWindow = window;
    codec->anw = extract_anw(window);
    pthread_mutex_unlock(&codec->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_VideoDecoder_Configure(OH_AVCodec *codec, OH_AVFormat *format)
{
    return codec_configure_common(codec, format, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Prepare(OH_AVCodec *codec)
{
    return codec_prepare_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Start(OH_AVCodec *codec)
{
    return codec_start_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Stop(OH_AVCodec *codec)
{
    return codec_stop_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Flush(OH_AVCodec *codec)
{
    return codec_flush_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_Reset(OH_AVCodec *codec)
{
    return codec_reset_common(codec, true);
}

EXPORT OH_AVFormat *OH_VideoDecoder_GetOutputDescription(OH_AVCodec *codec)
{
    return codec_get_output_desc_common(codec, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_SetParameter(OH_AVCodec *codec, OH_AVFormat *format)
{
    return codec_set_param_common(codec, format, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_PushInputData(OH_AVCodec *codec, uint32_t index, OH_AVCodecBufferAttr attr)
{
    return codec_push_input_common(codec, index, &attr, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_RenderOutputData(OH_AVCodec *codec, uint32_t index)
{
    return codec_release_output_common(codec, index, true, false, 0, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_FreeOutputData(OH_AVCodec *codec, uint32_t index)
{
    return codec_release_output_common(codec, index, false, false, 0, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_PushInputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_push_input_common(codec, index, NULL, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_RenderOutputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_release_output_common(codec, index, true, false, 0, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_RenderOutputBufferAtTime(OH_AVCodec *codec, uint32_t index, int64_t renderTimestampNs)
{
    return codec_release_output_common(codec, index, true, true, renderTimestampNs, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_FreeOutputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_release_output_common(codec, index, false, false, 0, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_IsValid(OH_AVCodec *codec, bool *isValid)
{
    if (!codec || !isValid) return AV_ERR_INVALID_VAL;
    *isValid = valid_codec(codec, true);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_VideoDecoder_SetDecryptionConfig(OH_AVCodec *codec, void *mediaKeySession, bool secureVideoPath)
{
    (void)mediaKeySession;
    (void)secureVideoPath;
    if (!valid_codec(codec, true)) return AV_ERR_INVALID_VAL;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_VideoDecoder_QueryInputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs)
{
    return codec_query_input_common(codec, index, timeoutUs, true);
}

EXPORT OH_AVBuffer *OH_VideoDecoder_GetInputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_get_input_common(codec, index, true);
}

EXPORT OH_AVErrCode OH_VideoDecoder_QueryOutputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs)
{
    return codec_query_output_common(codec, index, timeoutUs, true);
}

EXPORT OH_AVBuffer *OH_VideoDecoder_GetOutputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_get_output_common(codec, index, true);
}

/* ── OH_AudioCodec_* (20 exports) ───────────────────────────────────────── */

EXPORT OH_AVCodec *OH_AudioCodec_CreateByMime(const char *mime, bool isEncoder)
{
    return codec_create_common(mime, NULL, false, isEncoder);
}

EXPORT OH_AVCodec *OH_AudioCodec_CreateByName(const char *name)
{
    bool isEnc = (name && strstr(name, "encoder") != NULL);
    return codec_create_common(NULL, name, false, isEnc);
}

EXPORT OH_AVErrCode OH_AudioCodec_Destroy(OH_AVCodec *codec)
{
    return codec_destroy_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_RegisterCallback(OH_AVCodec *codec, OH_AVCodecCallback callback, void *userData)
{
    if (!valid_codec(codec, false)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&codec->mu);
    if (codec->state != CODEC_STATE_IDLE && codec->state != CODEC_STATE_CONFIGURED) {
        pthread_mutex_unlock(&codec->mu);
        return AV_ERR_INVALID_STATE;
    }
    codec->newCb = callback;
    codec->hasNewCb = true;
    codec->hasLegacyCb = false;
    codec->userData = userData;
    pthread_mutex_unlock(&codec->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AudioCodec_Configure(OH_AVCodec *codec, const OH_AVFormat *format)
{
    return codec_configure_common(codec, format, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_Prepare(OH_AVCodec *codec)
{
    return codec_prepare_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_Start(OH_AVCodec *codec)
{
    return codec_start_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_Stop(OH_AVCodec *codec)
{
    return codec_stop_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_Flush(OH_AVCodec *codec)
{
    return codec_flush_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_Reset(OH_AVCodec *codec)
{
    return codec_reset_common(codec, false);
}

EXPORT OH_AVFormat *OH_AudioCodec_GetOutputDescription(OH_AVCodec *codec)
{
    return codec_get_output_desc_common(codec, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_SetParameter(OH_AVCodec *codec, const OH_AVFormat *format)
{
    return codec_set_param_common(codec, format, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_PushInputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_push_input_common(codec, index, NULL, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_FreeOutputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_release_output_common(codec, index, false, false, 0, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_IsValid(OH_AVCodec *codec, bool *isValid)
{
    if (!codec || !isValid) return AV_ERR_INVALID_VAL;
    *isValid = valid_codec(codec, false);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AudioCodec_SetDecryptionConfig(OH_AVCodec *codec, void *mediaKeySession, bool secureAudio)
{
    (void)mediaKeySession;
    (void)secureAudio;
    if (!valid_codec(codec, false)) return AV_ERR_INVALID_VAL;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AudioCodec_QueryInputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs)
{
    return codec_query_input_common(codec, index, timeoutUs, false);
}

EXPORT OH_AVBuffer *OH_AudioCodec_GetInputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_get_input_common(codec, index, false);
}

EXPORT OH_AVErrCode OH_AudioCodec_QueryOutputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs)
{
    return codec_query_output_common(codec, index, timeoutUs, false);
}

EXPORT OH_AVBuffer *OH_AudioCodec_GetOutputBuffer(OH_AVCodec *codec, uint32_t index)
{
    return codec_get_output_common(codec, index, false);
}
