/*
 * hoa_json.h -- Lightweight C99 JSON builder and DOM parser for HOA shims.
 */
#ifndef HOA_JSON_H
#define HOA_JSON_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOA_JSON_API __attribute__((visibility("default")))

typedef struct {
    char *data;
    size_t len;
    size_t cap;
    int error;
} HoaJsonBuf;

HOA_JSON_API void hoa_jbuf_init(HoaJsonBuf *b);
HOA_JSON_API void hoa_jbuf_free(HoaJsonBuf *b);
HOA_JSON_API void hoa_jbuf_raw(HoaJsonBuf *b, const char *s, size_t n);
HOA_JSON_API void hoa_jbuf_cstr(HoaJsonBuf *b, const char *s);
HOA_JSON_API void hoa_jbuf_str(HoaJsonBuf *b, const char *s);
HOA_JSON_API void hoa_jbuf_i64(HoaJsonBuf *b, int64_t v);
HOA_JSON_API void hoa_jbuf_double(HoaJsonBuf *b, double v);
HOA_JSON_API void hoa_jbuf_bool(HoaJsonBuf *b, int v);
HOA_JSON_API void hoa_jbuf_null(HoaJsonBuf *b);
HOA_JSON_API void hoa_jbuf_key(HoaJsonBuf *b, const char *key, int *first);

typedef enum {
    HOA_JSON_NULL = 0,
    HOA_JSON_BOOL,
    HOA_JSON_NUMBER,
    HOA_JSON_STRING,
    HOA_JSON_ARRAY,
    HOA_JSON_OBJECT
} HoaJsonType;

typedef struct HoaJsonVal HoaJsonVal;

struct HoaJsonVal {
    HoaJsonType type;
    int bool_val;
    double num_val;
    int64_t int_val;
    char *str_val;
    size_t count;
    char **keys;
    HoaJsonVal **items;
};

HOA_JSON_API HoaJsonVal *hoa_json_parse(const char *src);
HOA_JSON_API void hoa_json_free(HoaJsonVal *v);
HOA_JSON_API const HoaJsonVal *hoa_json_get(const HoaJsonVal *obj, const char *key);
HOA_JSON_API const char *hoa_json_str(const HoaJsonVal *v, const char *fallback);
HOA_JSON_API int64_t hoa_json_i64(const HoaJsonVal *v, int64_t fallback);
HOA_JSON_API double hoa_json_double(const HoaJsonVal *v, double fallback);
HOA_JSON_API int hoa_json_bool(const HoaJsonVal *v, int fallback);
HOA_JSON_API size_t hoa_json_len(const HoaJsonVal *arr);
HOA_JSON_API const HoaJsonVal *hoa_json_at(const HoaJsonVal *arr, size_t idx);

#ifdef __cplusplus
}
#endif

#endif /* HOA_JSON_H */
