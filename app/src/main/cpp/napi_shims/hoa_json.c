/*
 * hoa_json.c -- Lightweight C99 JSON builder and DOM parser for HOA shims.
 */
#include "hoa_json.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOA_JSON_MAX_DEPTH 64

static int jbuf_ensure(HoaJsonBuf *b, size_t extra)
{
    if (b->error) {
        return 0;
    }
    if (b->len + extra + 1 <= b->cap) {
        return 1;
    }
    size_t ncap = b->cap ? b->cap : 256;
    while (ncap < b->len + extra + 1) {
        if (ncap > (size_t)1 << 28) {
            b->error = 1;
            return 0;
        }
        ncap *= 2;
    }
    char *np = (char *)realloc(b->data, ncap);
    if (!np) {
        b->error = 1;
        return 0;
    }
    b->data = np;
    b->cap = ncap;
    return 1;
}

void hoa_jbuf_init(HoaJsonBuf *b)
{
    memset(b, 0, sizeof(*b));
    if (jbuf_ensure(b, 0)) {
        b->data[0] = '\0';
    }
}

void hoa_jbuf_free(HoaJsonBuf *b)
{
    free(b->data);
    memset(b, 0, sizeof(*b));
}

void hoa_jbuf_raw(HoaJsonBuf *b, const char *s, size_t n)
{
    if (!s || n == 0 || !jbuf_ensure(b, n)) {
        return;
    }
    memcpy(b->data + b->len, s, n);
    b->len += n;
    b->data[b->len] = '\0';
}

void hoa_jbuf_cstr(HoaJsonBuf *b, const char *s)
{
    if (s) {
        hoa_jbuf_raw(b, s, strlen(s));
    }
}

void hoa_jbuf_str(HoaJsonBuf *b, const char *s)
{
    if (!s) {
        hoa_jbuf_null(b);
        return;
    }
    hoa_jbuf_raw(b, "\"", 1);
    for (const unsigned char *p = (const unsigned char *)s; *p; ++p) {
        unsigned char c = *p;
        switch (c) {
            case '"': hoa_jbuf_raw(b, "\\\"", 2); break;
            case '\\': hoa_jbuf_raw(b, "\\\\", 2); break;
            case '\b': hoa_jbuf_raw(b, "\\b", 2); break;
            case '\f': hoa_jbuf_raw(b, "\\f", 2); break;
            case '\n': hoa_jbuf_raw(b, "\\n", 2); break;
            case '\r': hoa_jbuf_raw(b, "\\r", 2); break;
            case '\t': hoa_jbuf_raw(b, "\\t", 2); break;
            default:
                if (c < 0x20) {
                    char esc[8];
                    snprintf(esc, sizeof(esc), "\\u%04x", (unsigned)c);
                    hoa_jbuf_raw(b, esc, 6);
                } else {
                    hoa_jbuf_raw(b, (const char *)&c, 1);
                }
                break;
        }
    }
    hoa_jbuf_raw(b, "\"", 1);
}

void hoa_jbuf_i64(HoaJsonBuf *b, int64_t v)
{
    char tmp[32];
    int n = snprintf(tmp, sizeof(tmp), "%lld", (long long)v);
    if (n > 0) {
        hoa_jbuf_raw(b, tmp, (size_t)n);
    }
}

void hoa_jbuf_double(HoaJsonBuf *b, double v)
{
    char tmp[64];
    if (!isfinite(v)) {
        hoa_jbuf_null(b);
        return;
    }
    int n = snprintf(tmp, sizeof(tmp), "%.15g", v);
    if (n > 0) {
        hoa_jbuf_raw(b, tmp, (size_t)n);
    }
}

void hoa_jbuf_bool(HoaJsonBuf *b, int v)
{
    if (v) {
        hoa_jbuf_raw(b, "true", 4);
    } else {
        hoa_jbuf_raw(b, "false", 5);
    }
}

void hoa_jbuf_null(HoaJsonBuf *b)
{
    hoa_jbuf_raw(b, "null", 4);
}

void hoa_jbuf_key(HoaJsonBuf *b, const char *key, int *first)
{
    if (first && !*first) {
        hoa_jbuf_raw(b, ",", 1);
    }
    if (first) {
        *first = 0;
    }
    hoa_jbuf_str(b, key);
    hoa_jbuf_raw(b, ":", 1);
}

/* ── Parser ─────────────────────────────────────────────────────────────── */

typedef struct {
    const char *p;
} JParse;

static void skip_ws(JParse *jp)
{
    while (*jp->p == ' ' || *jp->p == '\t' || *jp->p == '\n' || *jp->p == '\r') {
        jp->p++;
    }
}

static HoaJsonVal *alloc_val(HoaJsonType t)
{
    HoaJsonVal *v = (HoaJsonVal *)calloc(1, sizeof(*v));
    if (v) {
        v->type = t;
    }
    return v;
}

static int parse_hex4(const char *p, uint32_t *out)
{
    uint32_t v = 0;
    for (int i = 0; i < 4; ++i) {
        unsigned char c = (unsigned char)p[i];
        v <<= 4;
        if (c >= '0' && c <= '9') v |= (uint32_t)(c - '0');
        else if (c >= 'a' && c <= 'f') v |= (uint32_t)(c - 'a' + 10);
        else if (c >= 'A' && c <= 'F') v |= (uint32_t)(c - 'A' + 10);
        else return 0;
    }
    *out = v;
    return 1;
}

static void append_utf8(HoaJsonBuf *b, uint32_t cp)
{
    char utf8[4];
    if (cp <= 0x7F) {
        utf8[0] = (char)cp;
        hoa_jbuf_raw(b, utf8, 1);
    } else if (cp <= 0x7FF) {
        utf8[0] = (char)(0xC0 | (cp >> 6));
        utf8[1] = (char)(0x80 | (cp & 0x3F));
        hoa_jbuf_raw(b, utf8, 2);
    } else if (cp <= 0xFFFF) {
        utf8[0] = (char)(0xE0 | (cp >> 12));
        utf8[1] = (char)(0x80 | ((cp >> 6) & 0x3F));
        utf8[2] = (char)(0x80 | (cp & 0x3F));
        hoa_jbuf_raw(b, utf8, 3);
    } else if (cp <= 0x10FFFF) {
        utf8[0] = (char)(0xF0 | (cp >> 18));
        utf8[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
        utf8[2] = (char)(0x80 | ((cp >> 6) & 0x3F));
        utf8[3] = (char)(0x80 | (cp & 0x3F));
        hoa_jbuf_raw(b, utf8, 4);
    }
}

static char *parse_string_raw(JParse *jp)
{
    if (*jp->p != '"') {
        return NULL;
    }
    jp->p++;
    HoaJsonBuf b;
    hoa_jbuf_init(&b);
    while (*jp->p && *jp->p != '"') {
        unsigned char c = (unsigned char)*jp->p++;
        if (c == '\\') {
            char esc = *jp->p++;
            if (!esc) {
                hoa_jbuf_free(&b);
                return NULL;
            }
            switch (esc) {
                case '"': hoa_jbuf_raw(&b, "\"", 1); break;
                case '\\': hoa_jbuf_raw(&b, "\\", 1); break;
                case '/': hoa_jbuf_raw(&b, "/", 1); break;
                case 'b': hoa_jbuf_raw(&b, "\b", 1); break;
                case 'f': hoa_jbuf_raw(&b, "\f", 1); break;
                case 'n': hoa_jbuf_raw(&b, "\n", 1); break;
                case 'r': hoa_jbuf_raw(&b, "\r", 1); break;
                case 't': hoa_jbuf_raw(&b, "\t", 1); break;
                case 'u': {
                    uint32_t u1 = 0;
                    if (!parse_hex4(jp->p, &u1)) {
                        hoa_jbuf_free(&b);
                        return NULL;
                    }
                    jp->p += 4;
                    if (u1 >= 0xD800 && u1 <= 0xDBFF &&
                        jp->p[0] == '\\' && jp->p[1] == 'u') {
                        uint32_t u2 = 0;
                        if (parse_hex4(jp->p + 2, &u2) && u2 >= 0xDC00 && u2 <= 0xDFFF) {
                            jp->p += 6;
                            u1 = 0x10000 + (((u1 - 0xD800) << 10) | (u2 - 0xDC00));
                        }
                    }
                    append_utf8(&b, u1);
                    break;
                }
                default:
                    hoa_jbuf_raw(&b, &esc, 1);
                    break;
            }
        } else {
            hoa_jbuf_raw(&b, (const char *)&c, 1);
        }
    }
    if (*jp->p != '"') {
        hoa_jbuf_free(&b);
        return NULL;
    }
    jp->p++;
    if (b.error) {
        hoa_jbuf_free(&b);
        return NULL;
    }
    if (b.data) return b.data;
    char *empty = (char *)malloc(1);
    if (empty) empty[0] = '\0';
    return empty;
}

static HoaJsonVal *parse_value(JParse *jp, int depth);

static HoaJsonVal *parse_array(JParse *jp, int depth)
{
    jp->p++; /* '[' */
    HoaJsonVal *arr = alloc_val(HOA_JSON_ARRAY);
    if (!arr) return NULL;
    skip_ws(jp);
    if (*jp->p == ']') {
        jp->p++;
        return arr;
    }
    size_t cap = 0;
    while (*jp->p) {
        HoaJsonVal *item = parse_value(jp, depth + 1);
        if (!item) {
            hoa_json_free(arr);
            return NULL;
        }
        if (arr->count == cap) {
            size_t ncap = cap ? cap * 2 : 8;
            HoaJsonVal **ni = (HoaJsonVal **)realloc(arr->items, ncap * sizeof(*ni));
            if (!ni) {
                hoa_json_free(item);
                hoa_json_free(arr);
                return NULL;
            }
            arr->items = ni;
            cap = ncap;
        }
        arr->items[arr->count++] = item;
        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
            skip_ws(jp);
        } else if (*jp->p == ']') {
            jp->p++;
            return arr;
        } else {
            hoa_json_free(arr);
            return NULL;
        }
    }
    hoa_json_free(arr);
    return NULL;
}

static HoaJsonVal *parse_object(JParse *jp, int depth)
{
    jp->p++; /* '{' */
    HoaJsonVal *obj = alloc_val(HOA_JSON_OBJECT);
    if (!obj) return NULL;
    skip_ws(jp);
    if (*jp->p == '}') {
        jp->p++;
        return obj;
    }
    size_t cap = 0;
    while (*jp->p) {
        skip_ws(jp);
        char *key = parse_string_raw(jp);
        if (!key) {
            hoa_json_free(obj);
            return NULL;
        }
        skip_ws(jp);
        if (*jp->p != ':') {
            free(key);
            hoa_json_free(obj);
            return NULL;
        }
        jp->p++;
        HoaJsonVal *val = parse_value(jp, depth + 1);
        if (!val) {
            free(key);
            hoa_json_free(obj);
            return NULL;
        }
        if (obj->count == cap) {
            size_t ncap = cap ? cap * 2 : 8;
            char **nk = (char **)realloc(obj->keys, ncap * sizeof(*nk));
            HoaJsonVal **ni = (HoaJsonVal **)realloc(obj->items, ncap * sizeof(*ni));
            if (!nk || !ni) {
                if (nk) obj->keys = nk;
                if (ni) obj->items = ni;
                free(key);
                hoa_json_free(val);
                hoa_json_free(obj);
                return NULL;
            }
            obj->keys = nk;
            obj->items = ni;
            cap = ncap;
        }
        obj->keys[obj->count] = key;
        obj->items[obj->count] = val;
        obj->count++;
        skip_ws(jp);
        if (*jp->p == ',') {
            jp->p++;
        } else if (*jp->p == '}') {
            jp->p++;
            return obj;
        } else {
            hoa_json_free(obj);
            return NULL;
        }
    }
    hoa_json_free(obj);
    return NULL;
}

static HoaJsonVal *parse_value(JParse *jp, int depth)
{
    if (depth > HOA_JSON_MAX_DEPTH) {
        return NULL;
    }
    skip_ws(jp);
    char c = *jp->p;
    if (c == '\0') return NULL;
    if (c == '{') return parse_object(jp, depth);
    if (c == '[') return parse_array(jp, depth);
    if (c == '"') {
        char *s = parse_string_raw(jp);
        if (!s) return NULL;
        HoaJsonVal *v = alloc_val(HOA_JSON_STRING);
        if (!v) {
            free(s);
            return NULL;
        }
        v->str_val = s;
        return v;
    }
    if (strncmp(jp->p, "true", 4) == 0 && !isalnum((unsigned char)jp->p[4]) && jp->p[4] != '_') {
        jp->p += 4;
        HoaJsonVal *v = alloc_val(HOA_JSON_BOOL);
        if (v) v->bool_val = 1;
        return v;
    }
    if (strncmp(jp->p, "false", 5) == 0 && !isalnum((unsigned char)jp->p[5]) && jp->p[5] != '_') {
        jp->p += 5;
        HoaJsonVal *v = alloc_val(HOA_JSON_BOOL);
        if (v) v->bool_val = 0;
        return v;
    }
    if (strncmp(jp->p, "null", 4) == 0 && !isalnum((unsigned char)jp->p[4]) && jp->p[4] != '_') {
        jp->p += 4;
        return alloc_val(HOA_JSON_NULL);
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
        char *end = NULL;
        double d = strtod(jp->p, &end);
        if (end == jp->p) return NULL;
        char *iend = NULL;
        long long iv = strtoll(jp->p, &iend, 10);
        HoaJsonVal *v = alloc_val(HOA_JSON_NUMBER);
        if (v) {
            v->num_val = d;
            v->int_val = (iend == end) ? (int64_t)iv : (int64_t)d;
        }
        jp->p = end;
        return v;
    }
    return NULL;
}

HoaJsonVal *hoa_json_parse(const char *src)
{
    if (!src) return NULL;
    JParse jp = { src };
    return parse_value(&jp, 0);
}

void hoa_json_free(HoaJsonVal *v)
{
    if (!v) return;
    free(v->str_val);
    if (v->keys) {
        for (size_t i = 0; i < v->count; ++i) {
            free(v->keys[i]);
        }
        free(v->keys);
    }
    if (v->items) {
        for (size_t i = 0; i < v->count; ++i) {
            hoa_json_free(v->items[i]);
        }
        free(v->items);
    }
    free(v);
}

const HoaJsonVal *hoa_json_get(const HoaJsonVal *obj, const char *key)
{
    if (!obj || obj->type != HOA_JSON_OBJECT || !key) return NULL;
    for (size_t i = 0; i < obj->count; ++i) {
        if (obj->keys[i] && strcmp(obj->keys[i], key) == 0) {
            return obj->items[i];
        }
    }
    return NULL;
}

const char *hoa_json_str(const HoaJsonVal *v, const char *fallback)
{
    return (v && v->type == HOA_JSON_STRING && v->str_val) ? v->str_val : fallback;
}

int64_t hoa_json_i64(const HoaJsonVal *v, int64_t fallback)
{
    if (!v) return fallback;
    if (v->type == HOA_JSON_NUMBER) return v->int_val;
    if (v->type == HOA_JSON_BOOL) return v->bool_val ? 1 : 0;
    return fallback;
}

double hoa_json_double(const HoaJsonVal *v, double fallback)
{
    if (!v) return fallback;
    if (v->type == HOA_JSON_NUMBER) return v->num_val;
    if (v->type == HOA_JSON_BOOL) return v->bool_val ? 1.0 : 0.0;
    return fallback;
}

int hoa_json_bool(const HoaJsonVal *v, int fallback)
{
    if (!v) return fallback;
    if (v->type == HOA_JSON_BOOL) return v->bool_val;
    if (v->type == HOA_JSON_NUMBER) return v->num_val != 0.0;
    return fallback;
}

size_t hoa_json_len(const HoaJsonVal *arr)
{
    return (arr && arr->type == HOA_JSON_ARRAY) ? arr->count : 0;
}

const HoaJsonVal *hoa_json_at(const HoaJsonVal *arr, size_t idx)
{
    if (!arr || arr->type != HOA_JSON_ARRAY || idx >= arr->count) return NULL;
    return arr->items[idx];
}
