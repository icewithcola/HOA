/*
 * ohos_media_core_impl.c — Real in-memory implementations of OH_AVFormat_*,
 * OH_AVBuffer_*, and OH_AVMemory_* for libohos_compat.so.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __attribute__((visibility("default")))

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

static void entry_free_val(struct avfmt_entry *e) {
    if (e->type == AVFMT_STRING) {
        free(e->val.str);
        e->val.str = NULL;
    } else if (e->type == AVFMT_BUFFER || e->type == AVFMT_INT_BUFFER) {
        free(e->val.buf.addr);
        e->val.buf.addr = NULL;
        e->val.buf.size = 0;
    }
}

static struct avfmt_entry *avfmt_find(OH_AVFormat *fmt, const char *key) {
    if (!fmt || !key) return NULL;
    for (uint32_t i = 0; i < fmt->count; i++) {
        if (strcmp(fmt->entries[i].key, key) == 0) {
            return &fmt->entries[i];
        }
    }
    return NULL;
}

static struct avfmt_entry *avfmt_upsert(OH_AVFormat *fmt, const char *key, avfmt_type_t type) {
    if (!fmt || !key) return NULL;
    struct avfmt_entry *e = avfmt_find(fmt, key);
    if (e) {
        entry_free_val(e);
        e->type = type;
        return e;
    }
    if (fmt->count >= fmt->cap) {
        uint32_t new_cap = fmt->cap ? fmt->cap * 2 : 16;
        struct avfmt_entry *n = (struct avfmt_entry *)realloc(
            fmt->entries, new_cap * sizeof(struct avfmt_entry));
        if (!n) return NULL;
        fmt->entries = n;
        fmt->cap = new_cap;
    }
    e = &fmt->entries[fmt->count++];
    memset(e, 0, sizeof(*e));
    e->key = strdup(key);
    e->type = type;
    return e;
}

EXPORT OH_AVFormat *OH_AVFormat_Create(void) {
    return (OH_AVFormat *)calloc(1, sizeof(OH_AVFormat));
}

EXPORT void OH_AVFormat_Destroy(OH_AVFormat *format) {
    if (!format) return;
    for (uint32_t i = 0; i < format->count; i++) {
        entry_free_val(&format->entries[i]);
        free(format->entries[i].key);
    }
    free(format->entries);
    free(format->dump_buf);
    free(format);
}

EXPORT bool OH_AVFormat_SetIntValue(OH_AVFormat *format, const char *key, int32_t value) {
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT32);
    if (!e) return false;
    e->val.i32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetUintValue(OH_AVFormat *format, const char *key, uint32_t value) {
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_UINT32);
    if (!e) return false;
    e->val.u32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetLongValue(OH_AVFormat *format, const char *key, int64_t value) {
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT64);
    if (!e) return false;
    e->val.i64 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetFloatValue(OH_AVFormat *format, const char *key, float value) {
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_FLOAT);
    if (!e) return false;
    e->val.f32 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetDoubleValue(OH_AVFormat *format, const char *key, double value) {
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_DOUBLE);
    if (!e) return false;
    e->val.f64 = value;
    return true;
}

EXPORT bool OH_AVFormat_SetStringValue(OH_AVFormat *format, const char *key, const char *value) {
    if (!value) return false;
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_STRING);
    if (!e) return false;
    e->val.str = strdup(value);
    return e->val.str != NULL;
}

EXPORT bool OH_AVFormat_SetBuffer(OH_AVFormat *format, const char *key, const uint8_t *addr, size_t size) {
    if (!addr && size > 0) return false;
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_BUFFER);
    if (!e) return false;
    if (size > 0) {
        e->val.buf.addr = (uint8_t *)malloc(size);
        if (!e->val.buf.addr) return false;
        memcpy(e->val.buf.addr, addr, size);
    }
    e->val.buf.size = size;
    return true;
}

EXPORT bool OH_AVFormat_SetIntBuffer(OH_AVFormat *format, const char *key, const int32_t *addr, size_t size) {
    if (!addr && size > 0) return false;
    struct avfmt_entry *e = avfmt_upsert(format, key, AVFMT_INT_BUFFER);
    if (!e) return false;
    size_t bytes = size * sizeof(int32_t);
    if (bytes > 0) {
        e->val.buf.addr = (uint8_t *)malloc(bytes);
        if (!e->val.buf.addr) return false;
        memcpy(e->val.buf.addr, addr, bytes);
    }
    e->val.buf.size = size;
    return true;
}

EXPORT bool OH_AVFormat_GetIntValue(OH_AVFormat *format, const char *key, int32_t *out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT32) return false;
    *out = e->val.i32;
    return true;
}

EXPORT bool OH_AVFormat_GetUintValue(OH_AVFormat *format, const char *key, uint32_t *out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_UINT32) return false;
    *out = e->val.u32;
    return true;
}

EXPORT bool OH_AVFormat_GetLongValue(OH_AVFormat *format, const char *key, int64_t *out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT64) return false;
    *out = e->val.i64;
    return true;
}

EXPORT bool OH_AVFormat_GetFloatValue(OH_AVFormat *format, const char *key, float *out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_FLOAT) return false;
    *out = e->val.f32;
    return true;
}

EXPORT bool OH_AVFormat_GetDoubleValue(OH_AVFormat *format, const char *key, double *out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_DOUBLE) return false;
    *out = e->val.f64;
    return true;
}

EXPORT bool OH_AVFormat_GetStringValue(OH_AVFormat *format, const char *key, const char **out) {
    if (!out) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_STRING) return false;
    *out = e->val.str;
    return true;
}

EXPORT bool OH_AVFormat_GetBuffer(OH_AVFormat *format, const char *key, uint8_t **addr, size_t *size) {
    if (!addr || !size) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_BUFFER) return false;
    *addr = e->val.buf.addr;
    *size = e->val.buf.size;
    return true;
}

EXPORT bool OH_AVFormat_GetIntBuffer(OH_AVFormat *format, const char *key, int32_t **addr, size_t *size) {
    if (!addr || !size) return false;
    struct avfmt_entry *e = avfmt_find(format, key);
    if (!e || e->type != AVFMT_INT_BUFFER) return false;
    *addr = (int32_t *)e->val.buf.addr;
    *size = e->val.buf.size;
    return true;
}

EXPORT OH_AVFormat *OH_AVFormat_CreateAudioFormat(const char *mimeType, int32_t sampleRate, int32_t channelCount) {
    OH_AVFormat *fmt = OH_AVFormat_Create();
    if (!fmt) return NULL;
    if (mimeType) OH_AVFormat_SetStringValue(fmt, "OH_MD_KEY_CODEC_MIME", mimeType);
    OH_AVFormat_SetIntValue(fmt, "OH_MD_KEY_AUD_SAMPLE_RATE", sampleRate);
    OH_AVFormat_SetIntValue(fmt, "OH_MD_KEY_AUD_CHANNEL_COUNT", channelCount);
    return fmt;
}

EXPORT OH_AVFormat *OH_AVFormat_CreateVideoFormat(const char *mimeType, int32_t width, int32_t height) {
    OH_AVFormat *fmt = OH_AVFormat_Create();
    if (!fmt) return NULL;
    if (mimeType) OH_AVFormat_SetStringValue(fmt, "OH_MD_KEY_CODEC_MIME", mimeType);
    OH_AVFormat_SetIntValue(fmt, "OH_MD_KEY_WIDTH", width);
    OH_AVFormat_SetIntValue(fmt, "OH_MD_KEY_HEIGHT", height);
    return fmt;
}

EXPORT bool OH_AVFormat_Copy(OH_AVFormat *to, OH_AVFormat *from) {
    if (!to || !from) return false;
    for (uint32_t i = 0; i < from->count; i++) {
        struct avfmt_entry *e = &from->entries[i];
        switch (e->type) {
            case AVFMT_INT32:      OH_AVFormat_SetIntValue(to, e->key, e->val.i32); break;
            case AVFMT_UINT32:     OH_AVFormat_SetUintValue(to, e->key, e->val.u32); break;
            case AVFMT_INT64:      OH_AVFormat_SetLongValue(to, e->key, e->val.i64); break;
            case AVFMT_FLOAT:      OH_AVFormat_SetFloatValue(to, e->key, e->val.f32); break;
            case AVFMT_DOUBLE:     OH_AVFormat_SetDoubleValue(to, e->key, e->val.f64); break;
            case AVFMT_STRING:     OH_AVFormat_SetStringValue(to, e->key, e->val.str); break;
            case AVFMT_BUFFER:     OH_AVFormat_SetBuffer(to, e->key, e->val.buf.addr, e->val.buf.size); break;
            case AVFMT_INT_BUFFER: OH_AVFormat_SetIntBuffer(to, e->key, (const int32_t *)e->val.buf.addr, e->val.buf.size); break;
        }
    }
    return true;
}

EXPORT const char *OH_AVFormat_DumpInfo(OH_AVFormat *format) {
    if (!format) return "";
    free(format->dump_buf);
    size_t cap = 512;
    format->dump_buf = (char *)malloc(cap);
    if (!format->dump_buf) return "";
    size_t pos = 0;
    format->dump_buf[0] = '\0';
    for (uint32_t i = 0; i < format->count; i++) {
        struct avfmt_entry *e = &format->entries[i];
        char tmp[128];
        snprintf(tmp, sizeof(tmp), "%s%s", i ? ", " : "", e->key);
        size_t tlen = strlen(tmp);
        if (pos + tlen + 1 > cap) {
            cap *= 2;
            char *n = (char *)realloc(format->dump_buf, cap);
            if (!n) break;
            format->dump_buf = n;
        }
        memcpy(format->dump_buf + pos, tmp, tlen + 1);
        pos += tlen;
    }
    return format->dump_buf;
}

EXPORT uint32_t OH_AVFormat_GetKeyCount(OH_AVFormat *format) {
    return format ? format->count : 0;
}

EXPORT bool OH_AVFormat_GetKey(OH_AVFormat *format, uint32_t index, const char **key) {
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
    OH_AVCodecBufferAttr attr;
    OH_AVFormat *param;
};

EXPORT OH_AVBuffer *OH_AVBuffer_Create(int32_t capacity) {
    if (capacity <= 0) return NULL;
    OH_AVBuffer *buf = (OH_AVBuffer *)calloc(1, sizeof(OH_AVBuffer));
    if (!buf) return NULL;
    buf->data = (uint8_t *)calloc(1, (size_t)capacity);
    if (!buf->data) {
        free(buf);
        return NULL;
    }
    buf->capacity = capacity;
    return buf;
}

EXPORT int32_t OH_AVBuffer_Destroy(OH_AVBuffer *buffer) {
    if (!buffer) return 3; /* AV_ERR_INVALID_VAL */
    OH_AVFormat_Destroy(buffer->param);
    free(buffer->data);
    free(buffer);
    return 0;
}

EXPORT int32_t OH_AVBuffer_GetBufferAttr(OH_AVBuffer *buffer, OH_AVCodecBufferAttr *attr) {
    if (!buffer || !attr) return 3;
    *attr = buffer->attr;
    return 0;
}

EXPORT int32_t OH_AVBuffer_SetBufferAttr(OH_AVBuffer *buffer, const OH_AVCodecBufferAttr *attr) {
    if (!buffer || !attr) return 3;
    buffer->attr = *attr;
    return 0;
}

EXPORT OH_AVFormat *OH_AVBuffer_GetParameter(OH_AVBuffer *buffer) {
    if (!buffer) return NULL;
    OH_AVFormat *copy = OH_AVFormat_Create();
    if (copy && buffer->param) OH_AVFormat_Copy(copy, buffer->param);
    return copy;
}

EXPORT int32_t OH_AVBuffer_SetParameter(OH_AVBuffer *buffer, const OH_AVFormat *format) {
    if (!buffer || !format) return 3;
    if (!buffer->param) buffer->param = OH_AVFormat_Create();
    if (!buffer->param) return 2;
    OH_AVFormat_Copy(buffer->param, (OH_AVFormat *)format);
    return 0;
}

EXPORT uint8_t *OH_AVBuffer_GetAddr(OH_AVBuffer *buffer) {
    return buffer ? buffer->data : NULL;
}

EXPORT int32_t OH_AVBuffer_GetCapacity(OH_AVBuffer *buffer) {
    return buffer ? buffer->capacity : -1;
}

EXPORT void *OH_AVBuffer_GetNativeBuffer(OH_AVBuffer *buffer) {
    (void)buffer;
    return NULL;
}

typedef struct OH_AVMemory OH_AVMemory;
struct OH_AVMemory {
    uint8_t *data;
    int32_t size;
};

EXPORT OH_AVMemory *OH_AVMemory_Create(int32_t size) {
    if (size <= 0) return NULL;
    OH_AVMemory *mem = (OH_AVMemory *)calloc(1, sizeof(OH_AVMemory));
    if (!mem) return NULL;
    mem->data = (uint8_t *)calloc(1, (size_t)size);
    if (!mem->data) {
        free(mem);
        return NULL;
    }
    mem->size = size;
    return mem;
}

EXPORT uint8_t *OH_AVMemory_GetAddr(OH_AVMemory *mem) {
    return mem ? mem->data : NULL;
}

EXPORT int32_t OH_AVMemory_GetSize(OH_AVMemory *mem) {
    return mem ? mem->size : -1;
}

EXPORT int32_t OH_AVMemory_Destroy(OH_AVMemory *mem) {
    if (!mem) return 3;
    free(mem->data);
    free(mem);
    return 0;
}
