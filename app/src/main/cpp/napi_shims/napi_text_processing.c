/*
 * @hms:ai.nlp.textProcessing NAPI shim backed by ICU BreakIterator + entity extraction.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdlib.h>

static napi_value convert_word_segments(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        const HoaJsonVal *item = hoa_json_at(val, i);
        if (!item || item->type != HOA_JSON_OBJECT) continue;
        napi_value obj = hoa_napi_empty_object(env);
        hoa_napi_set_str(env, obj, "word", hoa_json_str(hoa_json_get(item, "word"), ""));
        hoa_napi_set_str(env, obj, "wordTag", hoa_json_str(hoa_json_get(item, "wordTag"), "n"));
        napi_set_element(env, arr, (uint32_t)i, obj);
    }
    return arr;
}

static napi_value convert_entities(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        const HoaJsonVal *item = hoa_json_at(val, i);
        if (!item || item->type != HOA_JSON_OBJECT) continue;
        napi_value obj = hoa_napi_empty_object(env);
        hoa_napi_set_str(env, obj, "text", hoa_json_str(hoa_json_get(item, "text"), ""));
        hoa_napi_set_str(env, obj, "type", hoa_json_str(hoa_json_get(item, "type"), "name"));
        hoa_napi_set_int(env, obj, "charOffset",
            (int32_t)hoa_json_i64(hoa_json_get(item, "charOffset"), 0));
        napi_set_element(env, arr, (uint32_t)i, obj);
    }
    return arr;
}

static napi_value TpGetWordSegment(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1) {
        return hoa_napi_async_error(env, info, 401, "text argument expected");
    }
    char *text = hoa_napi_dup_str(env, argv[0], NULL);
    if (!text) {
        return hoa_napi_async_error(env, info, 401, "text must be a string");
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, text);
    hoa_jbuf_cstr(&jb, "]");
    free(text);
    napi_value ret = hoa_bridge_async_call(
        env, info, "ai.nlp.textProcessing", "getWordSegment", jb.data, convert_word_segments, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value TpGetEntity(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = { NULL, NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1) {
        return hoa_napi_async_error(env, info, 401, "text argument expected");
    }
    char *text = hoa_napi_dup_str(env, argv[0], NULL);
    if (!text) {
        return hoa_napi_async_error(env, info, 401, "text must be a string");
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, text);
    free(text);

    if (argc >= 2 && hoa_napi_is_object(env, argv[1])) {
        napi_value types = NULL;
        int is_arr = 0;
        uint32_t len = 0;
        hoa_jbuf_cstr(&jb, ",{\"entityTypes\":[");
        if (napi_get_named_property(env, argv[1], "entityTypes", &types) == napi_ok &&
            napi_is_array(env, types, &is_arr) == napi_ok && is_arr &&
            napi_get_array_length(env, types, &len) == napi_ok) {
            int first = 1;
            for (uint32_t i = 0; i < len; ++i) {
                napi_value el = NULL;
                if (napi_get_element(env, types, i, &el) == napi_ok) {
                    char *t = hoa_napi_dup_str(env, el, NULL);
                    if (t) {
                        if (!first) hoa_jbuf_cstr(&jb, ",");
                        first = 0;
                        hoa_jbuf_str(&jb, t);
                        free(t);
                    }
                }
            }
        }
        hoa_jbuf_cstr(&jb, "]}");
    }
    hoa_jbuf_cstr(&jb, "]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "ai.nlp.textProcessing", "getEntity", jb.data, convert_entities, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value TextProcessingInit(napi_env env, napi_value exports)
{
    napi_value et = NULL;
    hoa_napi_set_fn(env, exports, "getWordSegment", TpGetWordSegment);
    hoa_napi_set_fn(env, exports, "getEntity", TpGetEntity);

    napi_create_object(env, &et);
    hoa_napi_set_str(env, et, "NAME", "name");
    hoa_napi_set_str(env, et, "TIME", "time");
    hoa_napi_set_str(env, et, "LOCATION", "location");
    hoa_napi_set_str(env, et, "EMAIL", "email");
    hoa_napi_set_str(env, et, "URL", "url");
    hoa_napi_set_str(env, et, "PHONE_NO", "phoneNo");
    hoa_napi_set_str(env, et, "EXPRESS_NO", "expressNo");
    hoa_napi_set_str(env, et, "FLIGHT_NO", "flightNo");
    hoa_napi_set_str(env, et, "VERIFICATION_CODE", "verificationCode");
    napi_set_named_property(env, exports, "EntityType", et);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("ai.nlp.textProcessing", TextProcessingInit)
