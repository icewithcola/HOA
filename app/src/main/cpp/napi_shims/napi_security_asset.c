/*
 * @ohos:security.asset NAPI shim backed by AndroidKeyStore AES-GCM store (HoaAssetStore).
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char B64_ALPHABET[] =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static char *hoa_b64_encode(const uint8_t *in, size_t len)
{
    size_t out_len = ((len + 2) / 3) * 4;
    char *out = (char *)malloc(out_len + 1);
    if (!out) return NULL;
    size_t j = 0;
    for (size_t i = 0; i < len; i += 3) {
        uint32_t b0 = in[i];
        uint32_t b1 = (i + 1 < len) ? in[i + 1] : 0;
        uint32_t b2 = (i + 2 < len) ? in[i + 2] : 0;
        uint32_t t = (b0 << 16) | (b1 << 8) | b2;
        out[j++] = B64_ALPHABET[(t >> 18) & 0x3F];
        out[j++] = B64_ALPHABET[(t >> 12) & 0x3F];
        out[j++] = (i + 1 < len) ? B64_ALPHABET[(t >> 6) & 0x3F] : '=';
        out[j++] = (i + 2 < len) ? B64_ALPHABET[t & 0x3F] : '=';
    }
    out[j] = '\0';
    return out;
}

static int b64_val(unsigned char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

static uint8_t *hoa_b64_decode(const char *s, size_t *out_len)
{
    if (!s) return NULL;
    size_t slen = strlen(s);
    if (slen % 4 != 0) return NULL;
    size_t max_len = (slen / 4) * 3;
    uint8_t *out = (uint8_t *)malloc(max_len + 1);
    if (!out) return NULL;
    size_t j = 0;
    for (size_t i = 0; i < slen; i += 4) {
        int v0 = b64_val((unsigned char)s[i]);
        int v1 = b64_val((unsigned char)s[i + 1]);
        int v2 = (s[i + 2] == '=') ? 0 : b64_val((unsigned char)s[i + 2]);
        int v3 = (s[i + 3] == '=') ? 0 : b64_val((unsigned char)s[i + 3]);
        if (v0 < 0 || v1 < 0 || v2 < 0 || v3 < 0) {
            free(out);
            return NULL;
        }
        uint32_t t = ((uint32_t)v0 << 18) | ((uint32_t)v1 << 12) | ((uint32_t)v2 << 6) | (uint32_t)v3;
        out[j++] = (uint8_t)((t >> 16) & 0xFF);
        if (s[i + 2] != '=') out[j++] = (uint8_t)((t >> 8) & 0xFF);
        if (s[i + 3] != '=') out[j++] = (uint8_t)(t & 0xFF);
    }
    if (out_len) *out_len = j;
    return out;
}

typedef struct {
    HoaJsonBuf *jb;
    int first;
} AssetMapSerCtx;

static void serialize_tag_entry(napi_env env, int32_t tag, napi_value val, AssetMapSerCtx *ctx)
{
    char key_buf[32];
    snprintf(key_buf, sizeof(key_buf), "%d", tag);

    uint32_t tag_type = ((uint32_t)tag) & 0xF0000000u;
    if (tag_type == 0x20000000u) {
        int is_ta = 0;
        if (napi_is_typedarray(env, val, &is_ta) == napi_ok && is_ta) {
            napi_typedarray_type ta_type = napi_uint8_array;
            size_t len = 0, byte_off = 0;
            void *data = NULL;
            napi_value ab = NULL;
            if (napi_get_typedarray_info(env, val, &ta_type, &len, &data, &ab, &byte_off) == napi_ok && data) {
                size_t elem_sz = 1;
                if (ta_type == napi_int16_array || ta_type == napi_uint16_array) elem_sz = 2;
                else if (ta_type == napi_int32_array || ta_type == napi_uint32_array || ta_type == napi_float32_array) elem_sz = 4;
                else if (ta_type == napi_float64_array || ta_type == napi_bigint64_array || ta_type == napi_biguint64_array) elem_sz = 8;
                char *b64 = hoa_b64_encode((const uint8_t *)data, len * elem_sz);
                if (b64) {
                    hoa_jbuf_key(ctx->jb, key_buf, &ctx->first);
                    hoa_jbuf_str(ctx->jb, b64);
                    free(b64);
                }
                return;
            }
        }
        void *ab_data = NULL;
        size_t ab_len = 0;
        if (napi_get_arraybuffer_info(env, val, &ab_data, &ab_len) == napi_ok && ab_data) {
            char *b64 = hoa_b64_encode((const uint8_t *)ab_data, ab_len);
            if (b64) {
                hoa_jbuf_key(ctx->jb, key_buf, &ctx->first);
                hoa_jbuf_str(ctx->jb, b64);
                free(b64);
            }
            return;
        }
        size_t slen = 0;
        char *str = hoa_napi_dup_str(env, val, &slen);
        if (str) {
            char *b64 = hoa_b64_encode((const uint8_t *)str, slen);
            if (b64) {
                hoa_jbuf_key(ctx->jb, key_buf, &ctx->first);
                hoa_jbuf_str(ctx->jb, b64);
                free(b64);
            }
            free(str);
        }
        return;
    }

    int bv = 0;
    if (hoa_napi_get_arg_bool(env, val, &bv)) {
        hoa_jbuf_key(ctx->jb, key_buf, &ctx->first);
        hoa_jbuf_bool(ctx->jb, bv);
        return;
    }

    int64_t iv = 0;
    napi_valuetype t = napi_undefined;
    if (napi_typeof(env, val, &t) == napi_ok && t == napi_number &&
        napi_get_value_int64(env, val, &iv) == napi_ok) {
        hoa_jbuf_key(ctx->jb, key_buf, &ctx->first);
        hoa_jbuf_i64(ctx->jb, iv);
    }
}

static napi_value AssetMapForEachCb(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    void *data = NULL;
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, &data);
    AssetMapSerCtx *ctx = (AssetMapSerCtx *)data;
    if (!ctx || argc < 2) return undef;

    int32_t tag = 0;
    if (hoa_napi_get_arg_i32(env, argv[1], &tag)) {
        serialize_tag_entry(env, tag, argv[0], ctx);
    }
    return undef;
}

static int serialize_asset_map(napi_env env, napi_value map_val, HoaJsonBuf *jb)
{
    if (!hoa_napi_is_object(env, map_val)) return 0;

    AssetMapSerCtx ctx;
    ctx.jb = jb;
    ctx.first = 1;
    hoa_jbuf_cstr(jb, "{");

    napi_value foreach_fn = NULL;
    if (napi_get_named_property(env, map_val, "forEach", &foreach_fn) == napi_ok &&
        hoa_napi_is_function(env, foreach_fn)) {
        napi_value cb = NULL, ignored = NULL;
        napi_create_function(env, "assetSerCb", HOA_NAPI_AUTO_LENGTH, AssetMapForEachCb, &ctx, &cb);
        napi_call_function(env, map_val, foreach_fn, 1, &cb, &ignored);
    } else {
        /* Plain object fallback */
        napi_value keys = NULL;
        uint32_t len = 0;
        if (napi_get_property_names(env, map_val, &keys) == napi_ok &&
            napi_get_array_length(env, keys, &len) == napi_ok) {
            for (uint32_t i = 0; i < len; ++i) {
                napi_value k = NULL, v = NULL;
                if (napi_get_element(env, keys, i, &k) != napi_ok) continue;
                char kbuf[32];
                if (!hoa_napi_get_str(env, k, kbuf, sizeof(kbuf), NULL)) continue;
                int32_t tag = (int32_t)strtol(kbuf, NULL, 10);
                if (napi_get_named_property(env, map_val, kbuf, &v) == napi_ok) {
                    serialize_tag_entry(env, tag, v, &ctx);
                }
            }
        }
    }

    hoa_jbuf_cstr(jb, "}");
    return !jb->error;
}

static napi_value convert_query_maps(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    napi_value global = NULL, map_ctor = NULL;
    int has_map = (napi_get_global(env, &global) == napi_ok && global &&
                   napi_get_named_property(env, global, "Map", &map_ctor) == napi_ok &&
                   hoa_napi_is_function(env, map_ctor));

    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        const HoaJsonVal *entry = hoa_json_at(val, i);
        if (!entry || entry->type != HOA_JSON_OBJECT) continue;
        napi_value map_obj = NULL, set_fn = NULL;
        if (has_map && napi_new_instance(env, map_ctor, 0, NULL, &map_obj) == napi_ok && map_obj &&
            napi_get_named_property(env, map_obj, "set", &set_fn) == napi_ok &&
            hoa_napi_is_function(env, set_fn)) {
            for (size_t k = 0; k < entry->count; ++k) {
                const char *kstr = entry->keys[k];
                const HoaJsonVal *v = entry->items[k];
                if (!kstr || !v) continue;
                int32_t tag = (int32_t)strtol(kstr, NULL, 10);
                uint32_t tag_type = ((uint32_t)tag) & 0xF0000000u;
                napi_value js_k = NULL, js_v = NULL;
                napi_create_int32(env, tag, &js_k);
                if (tag_type == 0x20000000u && v->type == HOA_JSON_STRING) {
                    size_t blen = 0;
                    uint8_t *bytes = hoa_b64_decode(v->str_val, &blen);
                    void *ab_ptr = NULL;
                    napi_value ab = NULL;
                    if (napi_create_arraybuffer(env, blen, &ab_ptr, &ab) == napi_ok && ab) {
                        if (bytes && blen > 0 && ab_ptr) memcpy(ab_ptr, bytes, blen);
                        napi_create_typedarray(env, napi_uint8_array, blen, ab, 0, &js_v);
                    }
                    free(bytes);
                } else if (v->type == HOA_JSON_BOOL) {
                    napi_get_boolean(env, v->bool_val, &js_v);
                } else if (v->type == HOA_JSON_NUMBER) {
                    napi_create_int32(env, (int32_t)v->int_val, &js_v);
                }
                if (js_k && js_v) {
                    napi_value pair[2] = { js_k, js_v };
                    napi_value ignored = NULL;
                    napi_call_function(env, map_obj, set_fn, 2, pair, &ignored);
                }
            }
            napi_set_element(env, arr, (uint32_t)i, map_obj);
        } else {
            napi_set_element(env, arr, (uint32_t)i, hoa_napi_empty_object(env));
        }
    }
    return arr;
}

static napi_value AssetSimpleOp(
    napi_env env, napi_callback_info info, const char *method, HoaJsonToNapiFn conv)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "AssetMap expected");
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    if (!serialize_asset_map(env, argv[0], &jb)) {
        hoa_jbuf_free(&jb);
        return hoa_napi_async_error(env, info, 401, "Failed to serialize AssetMap");
    }
    hoa_jbuf_cstr(&jb, "]");
    napi_value ret = hoa_bridge_async_call(env, info, "security.asset", method, jb.data, conv, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AssetAdd(napi_env env, napi_callback_info info)
{
    return AssetSimpleOp(env, info, "add", NULL);
}

static napi_value AssetQuery(napi_env env, napi_callback_info info)
{
    return AssetSimpleOp(env, info, "query", convert_query_maps);
}

static napi_value AssetRemove(napi_env env, napi_callback_info info)
{
    return AssetSimpleOp(env, info, "remove", NULL);
}

static napi_value AssetUpdate(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 2 || !hoa_napi_is_object(env, argv[0]) || !hoa_napi_is_object(env, argv[1])) {
        return hoa_napi_async_error(env, info, 401, "query and attributesToUpdate AssetMaps expected");
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    if (!serialize_asset_map(env, argv[0], &jb)) {
        hoa_jbuf_free(&jb);
        return hoa_napi_async_error(env, info, 401, "Invalid query AssetMap");
    }
    hoa_jbuf_cstr(&jb, ",");
    if (!serialize_asset_map(env, argv[1], &jb)) {
        hoa_jbuf_free(&jb);
        return hoa_napi_async_error(env, info, 401, "Invalid update AssetMap");
    }
    hoa_jbuf_cstr(&jb, "]");
    napi_value ret = hoa_bridge_async_call(env, info, "security.asset", "update", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AssetInit(napi_env env, napi_value exports)
{
    napi_value tag = NULL, tag_type = NULL, acc = NULL, auth = NULL;
    napi_value cr = NULL, rt = NULL, ec = NULL;

    hoa_napi_set_fn(env, exports, "add", AssetAdd);
    hoa_napi_set_fn(env, exports, "query", AssetQuery);
    hoa_napi_set_fn(env, exports, "remove", AssetRemove);
    hoa_napi_set_fn(env, exports, "update", AssetUpdate);
    hoa_napi_set_fn(env, exports, "addSync", AssetAdd);
    hoa_napi_set_fn(env, exports, "querySync", AssetQuery);
    hoa_napi_set_fn(env, exports, "removeSync", AssetRemove);
    hoa_napi_set_fn(env, exports, "updateSync", AssetUpdate);
    hoa_napi_set_fn(env, exports, "preQuery", AssetQuery);
    hoa_napi_set_fn(env, exports, "preQuerySync", AssetQuery);
    hoa_napi_set_fn(env, exports, "postQuery", AssetRemove);
    hoa_napi_set_fn(env, exports, "postQuerySync", AssetRemove);
    hoa_napi_set_fn(env, exports, "querySyncResult", AssetQuery);

    napi_create_object(env, &tag_type);
    hoa_napi_set_int(env, tag_type, "BOOL", 0x04000000);
    hoa_napi_set_int(env, tag_type, "NUMBER", 0x08000000);
    hoa_napi_set_int(env, tag_type, "BYTES", 0x20000000);
    napi_set_named_property(env, exports, "TagType", tag_type);

    napi_create_object(env, &tag);
    hoa_napi_set_int(env, tag, "SECRET", 0x20000001);
    hoa_napi_set_int(env, tag, "ALIAS", 0x20000002);
    hoa_napi_set_int(env, tag, "LABEL", 0x20000003);
    hoa_napi_set_int(env, tag, "GROUP_ID", 0x20000004);
    hoa_napi_set_int(env, tag, "DATA_LABEL_NORMAL_1", 0x20000030);
    hoa_napi_set_int(env, tag, "DATA_LABEL_NORMAL_2", 0x20000031);
    hoa_napi_set_int(env, tag, "DATA_LABEL_NORMAL_3", 0x20000032);
    hoa_napi_set_int(env, tag, "DATA_LABEL_NORMAL_4", 0x20000033);
    hoa_napi_set_int(env, tag, "ACCESSIBILITY", 0x08000001);
    hoa_napi_set_int(env, tag, "AUTH_TYPE", 0x08000002);
    hoa_napi_set_int(env, tag, "AUTH_VALIDITY_PERIOD", 0x08000003);
    hoa_napi_set_int(env, tag, "SYNC_TYPE", 0x08000004);
    hoa_napi_set_int(env, tag, "RETURN_TYPE", 0x08000008);
    hoa_napi_set_int(env, tag, "CONFLICT_RESOLUTION", 0x08000009);
    hoa_napi_set_int(env, tag, "RETURN_LIMIT", 0x0800000a);
    hoa_napi_set_int(env, tag, "RETURN_OFFSET", 0x0800000b);
    hoa_napi_set_int(env, tag, "OPERATION_TYPE", 0x0800000c);
    hoa_napi_set_int(env, tag, "RETURN_ORDERED_BY", 0x0800000d);
    hoa_napi_set_int(env, tag, "REQUIRE_PASSWORD_SET", 0x04000001);
    hoa_napi_set_int(env, tag, "IS_PERSISTENT", 0x04000002);
    hoa_napi_set_int(env, tag, "REQUIRE_ATTR_ENCRYPTED", 0x04000003);
    napi_set_named_property(env, exports, "Tag", tag);

    napi_create_object(env, &acc);
    hoa_napi_set_int(env, acc, "DEVICE_POWERED_ON", 0);
    hoa_napi_set_int(env, acc, "DEVICE_FIRST_UNLOCKED", 1);
    hoa_napi_set_int(env, acc, "DEVICE_UNLOCKED", 2);
    napi_set_named_property(env, exports, "Accessibility", acc);

    napi_create_object(env, &auth);
    hoa_napi_set_int(env, auth, "NONE", 0);
    hoa_napi_set_int(env, auth, "ANY", 0xff);
    napi_set_named_property(env, exports, "AuthType", auth);

    napi_create_object(env, &cr);
    hoa_napi_set_int(env, cr, "OVERWRITE", 0);
    hoa_napi_set_int(env, cr, "THROW_ERROR", 1);
    napi_set_named_property(env, exports, "ConflictResolution", cr);

    napi_create_object(env, &rt);
    hoa_napi_set_int(env, rt, "ALL", 0);
    hoa_napi_set_int(env, rt, "ATTRIBUTES", 1);
    napi_set_named_property(env, exports, "ReturnType", rt);

    {
        napi_value st = NULL;
        napi_create_object(env, &st);
        hoa_napi_set_int(env, st, "NEVER", 0);
        hoa_napi_set_int(env, st, "THIS_DEVICE", 1 << 0);
        hoa_napi_set_int(env, st, "TRUSTED_DEVICE", 1 << 1);
        hoa_napi_set_int(env, st, "TRUSTED_ACCOUNT", 1 << 2);
        napi_set_named_property(env, exports, "SyncType", st);
    }
    {
        napi_value wt = NULL;
        napi_create_object(env, &wt);
        hoa_napi_set_int(env, wt, "NEVER", 0);
        hoa_napi_set_int(env, wt, "TRUSTED_ACCOUNT", 1);
        napi_set_named_property(env, exports, "WrapType", wt);
    }
    {
        napi_value ot = NULL;
        napi_create_object(env, &ot);
        hoa_napi_set_int(env, ot, "NEED_SYNC", 0);
        hoa_napi_set_int(env, ot, "NEED_LOGOUT", 1);
        napi_set_named_property(env, exports, "OperationType", ot);
    }
    napi_create_object(env, &ec);
    hoa_napi_set_int(env, ec, "PERMISSION_DENIED", 201);
    hoa_napi_set_int(env, ec, "INVALID_ARGUMENT", 401);
    hoa_napi_set_int(env, ec, "SERVICE_UNAVAILABLE", 24000001);
    hoa_napi_set_int(env, ec, "NOT_FOUND", 24000002);
    hoa_napi_set_int(env, ec, "DUPLICATED", 24000003);
    hoa_napi_set_int(env, ec, "ACCESS_DENIED", 24000004);
    hoa_napi_set_int(env, ec, "CRYPTO_ERROR", 24000009);
    napi_set_named_property(env, exports, "ErrorCode", ec);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("security.asset", AssetInit)
