/*
 * @ohos:fileshare NAPI shim backed by HoaFileShareManager.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdlib.h>

static int serialize_policies(napi_env env, napi_value arr_val, HoaJsonBuf *jb)
{
    int is_arr = 0;
    uint32_t len = 0;
    if (!arr_val || napi_is_array(env, arr_val, &is_arr) != napi_ok || !is_arr ||
        napi_get_array_length(env, arr_val, &len) != napi_ok) {
        return 0;
    }
    hoa_jbuf_cstr(jb, "[[");
    for (uint32_t i = 0; i < len; ++i) {
        napi_value item = NULL, uri_v = NULL;
        if (napi_get_element(env, arr_val, i, &item) != napi_ok || !hoa_napi_is_object(env, item)) {
            return 0;
        }
        if (napi_get_named_property(env, item, "uri", &uri_v) != napi_ok) return 0;
        char *uri = hoa_napi_dup_str(env, uri_v, NULL);
        if (!uri) return 0;
        int32_t mode = hoa_napi_get_i32(env, item, "operationMode", 1);
        if (i > 0) hoa_jbuf_cstr(jb, ",");
        hoa_jbuf_cstr(jb, "{\"uri\":");
        hoa_jbuf_str(jb, uri);
        hoa_jbuf_cstr(jb, ",\"operationMode\":");
        hoa_jbuf_i64(jb, mode);
        hoa_jbuf_cstr(jb, "}");
        free(uri);
    }
    hoa_jbuf_cstr(jb, "]]");
    return !jb->error;
}

static napi_value convert_bool_array(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        napi_value b = NULL;
        napi_get_boolean(env, hoa_json_bool(hoa_json_at(val, i), 0), &b);
        napi_set_element(env, arr, (uint32_t)i, b);
    }
    return arr;
}

static napi_value FsPolicyCall(
    napi_env env, napi_callback_info info, const char *method, HoaJsonToNapiFn conv)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1) {
        return hoa_napi_async_error(env, info, 401, "Policy array expected");
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    if (!serialize_policies(env, argv[0], &jb)) {
        hoa_jbuf_free(&jb);
        return hoa_napi_async_error(env, info, 401, "Invalid PolicyInfo array");
    }
    napi_value ret = hoa_bridge_async_call(env, info, "fileshare", method, jb.data, conv, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value FsPersist(napi_env env, napi_callback_info info)
{
    return FsPolicyCall(env, info, "persistPermission", NULL);
}

static napi_value FsRevoke(napi_env env, napi_callback_info info)
{
    return FsPolicyCall(env, info, "revokePermission", NULL);
}

static napi_value FsActivate(napi_env env, napi_callback_info info)
{
    return FsPolicyCall(env, info, "activatePermission", NULL);
}

static napi_value FsDeactivate(napi_env env, napi_callback_info info)
{
    return FsPolicyCall(env, info, "deactivatePermission", NULL);
}

static napi_value FsCheck(napi_env env, napi_callback_info info)
{
    return FsPolicyCall(env, info, "checkPersistentPermission", convert_bool_array);
}

static napi_value FileShareInit(napi_env env, napi_value exports)
{
    napi_value op_mode = NULL, err_code = NULL;
    hoa_napi_set_fn(env, exports, "persistPermission", FsPersist);
    hoa_napi_set_fn(env, exports, "revokePermission", FsRevoke);
    hoa_napi_set_fn(env, exports, "activatePermission", FsActivate);
    hoa_napi_set_fn(env, exports, "deactivatePermission", FsDeactivate);
    hoa_napi_set_fn(env, exports, "checkPersistentPermission", FsCheck);

    napi_create_object(env, &op_mode);
    hoa_napi_set_int(env, op_mode, "READ_MODE", 1);
    hoa_napi_set_int(env, op_mode, "WRITE_MODE", 2);
    napi_set_named_property(env, exports, "OperationMode", op_mode);

    napi_create_object(env, &err_code);
    hoa_napi_set_int(env, err_code, "PERSISTENCE_FORBIDDEN", 1);
    hoa_napi_set_int(env, err_code, "INVALID_MODE", 2);
    hoa_napi_set_int(env, err_code, "INVALID_PATH", 3);
    hoa_napi_set_int(env, err_code, "PERMISSION_NOT_PERSISTED", 4);
    napi_set_named_property(env, exports, "PolicyErrorCode", err_code);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("fileshare", FileShareInit)
