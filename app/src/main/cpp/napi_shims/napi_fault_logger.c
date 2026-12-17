/*
 * @ohos:faultLogger NAPI shim backed by HoaFaultLogger.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdio.h>

static napi_value convert_fault_logs(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        const HoaJsonVal *item = hoa_json_at(val, i);
        if (!item || item->type != HOA_JSON_OBJECT) continue;
        napi_value obj = hoa_napi_empty_object(env);
        hoa_napi_set_i64(env, obj, "timestamp", hoa_json_i64(hoa_json_get(item, "timestamp"), 0));
        hoa_napi_set_int(env, obj, "pid", (int32_t)hoa_json_i64(hoa_json_get(item, "pid"), 0));
        hoa_napi_set_int(env, obj, "uid", (int32_t)hoa_json_i64(hoa_json_get(item, "uid"), 0));
        hoa_napi_set_int(env, obj, "type", (int32_t)hoa_json_i64(hoa_json_get(item, "type"), 0));
        hoa_napi_set_str(env, obj, "reason", hoa_json_str(hoa_json_get(item, "reason"), ""));
        hoa_napi_set_str(env, obj, "module", hoa_json_str(hoa_json_get(item, "module"), ""));
        hoa_napi_set_str(env, obj, "fullLog", hoa_json_str(hoa_json_get(item, "fullLog"), ""));
        napi_set_element(env, arr, (uint32_t)i, obj);
    }
    return arr;
}

static napi_value FlQuerySelfFaultLog(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    int32_t fault_type = 0;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc >= 1 && !hoa_napi_is_function(env, argv[0])) {
        if (!hoa_napi_get_arg_i32(env, argv[0], &fault_type)) {
            return hoa_napi_async_error(env, info, 401, "faultType must be a number");
        }
    }
    char args[64];
    snprintf(args, sizeof(args), "[%d]", fault_type);
    return hoa_bridge_async_call(
        env, info, "faultLogger", "querySelfFaultLog", args, convert_fault_logs, NULL);
}

static napi_value FaultLoggerInit(napi_env env, napi_value exports)
{
    napi_value ft = NULL;
    hoa_napi_set_fn(env, exports, "query", FlQuerySelfFaultLog);
    hoa_napi_set_fn(env, exports, "querySelfFaultLog", FlQuerySelfFaultLog);

    napi_create_object(env, &ft);
    hoa_napi_set_int(env, ft, "NO_SPECIFIC", 0);
    hoa_napi_set_int(env, ft, "CPP_CRASH", 2);
    hoa_napi_set_int(env, ft, "JS_CRASH", 3);
    hoa_napi_set_int(env, ft, "APP_FREEZE", 4);
    napi_set_named_property(env, exports, "FaultType", ft);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("faultLogger", FaultLoggerInit)
