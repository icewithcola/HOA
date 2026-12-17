/*
 * @ohos:resourceschedule.workScheduler NAPI shim backed by HoaWorkSchedulerManager + JobScheduler.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static pthread_mutex_t g_ws_mu = PTHREAD_MUTEX_INITIALIZER;
static int g_ws_sub_id = 0;
static napi_threadsafe_function g_ws_tsfn = NULL;

static napi_value json_to_work_info(napi_env env, const HoaJsonVal *v)
{
    napi_value obj = hoa_napi_empty_object(env);
    if (!v || v->type != HOA_JSON_OBJECT) return obj;
    hoa_napi_set_int(env, obj, "workId", (int32_t)hoa_json_i64(hoa_json_get(v, "workId"), 0));
    hoa_napi_set_str(env, obj, "bundleName", hoa_json_str(hoa_json_get(v, "bundleName"), ""));
    hoa_napi_set_str(env, obj, "abilityName", hoa_json_str(hoa_json_get(v, "abilityName"), ""));
    if (hoa_json_get(v, "networkType")) {
        hoa_napi_set_int(env, obj, "networkType", (int32_t)hoa_json_i64(hoa_json_get(v, "networkType"), 0));
    }
    if (hoa_json_get(v, "isRepeat")) {
        hoa_napi_set_bool(env, obj, "isRepeat", hoa_json_bool(hoa_json_get(v, "isRepeat"), 0));
    }
    if (hoa_json_get(v, "repeatCycleTime")) {
        hoa_napi_set_i64(env, obj, "repeatCycleTime", hoa_json_i64(hoa_json_get(v, "repeatCycleTime"), 0));
    }
    if (hoa_json_get(v, "isPersisted")) {
        hoa_napi_set_bool(env, obj, "isPersisted", hoa_json_bool(hoa_json_get(v, "isPersisted"), 0));
    }
    if (hoa_json_get(v, "isCharging")) {
        hoa_napi_set_bool(env, obj, "isCharging", hoa_json_bool(hoa_json_get(v, "isCharging"), 0));
    }
    if (hoa_json_get(v, "isDeepIdle")) {
        hoa_napi_set_bool(env, obj, "isDeepIdle", hoa_json_bool(hoa_json_get(v, "isDeepIdle"), 0));
    }
    return obj;
}

typedef struct {
    char *event;
    char *payload;
} WsDispatchItem;

static void ws_tsfn_call_js(napi_env env, napi_value js_cb, void *context, void *data)
{
    WsDispatchItem *item = (WsDispatchItem *)data;
    (void)js_cb;
    (void)context;
    if (!item) return;
    if (env) {
        napi_value global = NULL, fn = NULL;
        if (napi_get_global(env, &global) == napi_ok && global &&
            napi_get_named_property(env, global, "__hoaWorkSchedulerDispatch", &fn) == napi_ok &&
            hoa_napi_is_function(env, fn)) {
            HoaJsonVal *v = hoa_json_parse(item->payload);
            napi_value args[2];
            args[0] = json_to_work_info(env, v);
            const char *kind = (strcmp(item->event, "workStop") == 0) ? "stop" : "start";
            napi_create_string_utf8(env, kind, HOA_NAPI_AUTO_LENGTH, &args[1]);
            napi_value recv = NULL, res = NULL;
            napi_get_undefined(env, &recv);
            napi_call_function(env, recv, fn, 2, args, &res);
            hoa_json_free(v);
        }
    }
    free(item->event);
    free(item->payload);
    free(item);
}

static void ws_bridge_cb(const char *module, const char *event, const char *payload_json, void *user)
{
    (void)module;
    (void)user;
    pthread_mutex_lock(&g_ws_mu);
    napi_threadsafe_function tsfn = g_ws_tsfn;
    if (tsfn) {
        WsDispatchItem *item = (WsDispatchItem *)calloc(1, sizeof(*item));
        if (item) {
            item->event = hoa_strdup(event ? event : "workStart");
            item->payload = hoa_strdup(payload_json ? payload_json : "{}");
            if (!item->event || !item->payload ||
                napi_call_threadsafe_function(tsfn, item, napi_tsfn_nonblocking) != napi_ok) {
                free(item->event);
                free(item->payload);
                free(item);
            }
        }
    }
    pthread_mutex_unlock(&g_ws_mu);
}

static void ensure_ws_dispatch_listener(napi_env env)
{
    pthread_mutex_lock(&g_ws_mu);
    if (!g_ws_tsfn) {
        napi_value res_name = NULL, noop = NULL;
        napi_create_string_utf8(env, "hoaWorkScheduler", HOA_NAPI_AUTO_LENGTH, &res_name);
        napi_create_function(env, "wsNoop", HOA_NAPI_AUTO_LENGTH, NULL, NULL, &noop);
        if (napi_create_threadsafe_function(env, noop, NULL, res_name, 0, 1,
                NULL, NULL, NULL, ws_tsfn_call_js, &g_ws_tsfn) == napi_ok && g_ws_tsfn) {
            napi_unref_threadsafe_function(env, g_ws_tsfn);
            g_ws_sub_id = hoa_bridge_subscribe("resourceschedule.workScheduler", ws_bridge_cb, NULL);
        }
    }
    pthread_mutex_unlock(&g_ws_mu);
}

static int serialize_work_info(napi_env env, napi_value obj, HoaJsonBuf *jb)
{
    int32_t work_id = -1;
    char bundle[128] = { 0 };
    char ability[128] = { 0 };
    int first = 1;

    if (!hoa_napi_is_object(env, obj)) return 0;
    work_id = hoa_napi_get_i32(env, obj, "workId", -1);
    hoa_napi_get_opt_str_prop(env, obj, "bundleName", bundle, sizeof(bundle));
    hoa_napi_get_opt_str_prop(env, obj, "abilityName", ability, sizeof(ability));
    if (work_id < 0 || !bundle[0] || !ability[0]) return 0;

    hoa_jbuf_cstr(jb, "{");
    hoa_jbuf_key(jb, "workId", &first);
    hoa_jbuf_i64(jb, work_id);
    hoa_jbuf_key(jb, "bundleName", &first);
    hoa_jbuf_str(jb, bundle);
    hoa_jbuf_key(jb, "abilityName", &first);
    hoa_jbuf_str(jb, ability);

    int64_t i64v = 0;
    int bv = 0;
    if (hoa_napi_get_opt_i64_prop(env, obj, "networkType", &i64v)) {
        hoa_jbuf_key(jb, "networkType", &first);
        hoa_jbuf_i64(jb, i64v);
    }
    if (hoa_napi_get_opt_bool_prop(env, obj, "isRepeat", &bv)) {
        hoa_jbuf_key(jb, "isRepeat", &first);
        hoa_jbuf_bool(jb, bv);
    }
    if (hoa_napi_get_opt_i64_prop(env, obj, "repeatCycleTime", &i64v)) {
        hoa_jbuf_key(jb, "repeatCycleTime", &first);
        hoa_jbuf_i64(jb, i64v);
    }
    if (hoa_napi_get_opt_bool_prop(env, obj, "isPersisted", &bv)) {
        hoa_jbuf_key(jb, "isPersisted", &first);
        hoa_jbuf_bool(jb, bv);
    }
    if (hoa_napi_get_opt_bool_prop(env, obj, "isCharging", &bv)) {
        hoa_jbuf_key(jb, "isCharging", &first);
        hoa_jbuf_bool(jb, bv);
    }
    if (hoa_napi_get_opt_bool_prop(env, obj, "isDeepIdle", &bv)) {
        hoa_jbuf_key(jb, "isDeepIdle", &first);
        hoa_jbuf_bool(jb, bv);
    }
    if (hoa_napi_get_opt_i64_prop(env, obj, "batteryStatus", &i64v)) {
        hoa_jbuf_key(jb, "batteryStatus", &first);
        hoa_jbuf_i64(jb, i64v);
    }
    if (hoa_napi_get_opt_i64_prop(env, obj, "storageRequest", &i64v)) {
        hoa_jbuf_key(jb, "storageRequest", &first);
        hoa_jbuf_i64(jb, i64v);
    }
    hoa_jbuf_cstr(jb, "}");
    return !jb->error;
}

static napi_value WsStartWork(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    ensure_ws_dispatch_listener(env);

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    if (argc < 1 || !serialize_work_info(env, argv[0], &jb)) {
        hoa_jbuf_free(&jb);
        napi_throw_business_error(env, 401, "Invalid WorkInfo parameter");
        return undef;
    }
    hoa_jbuf_cstr(&jb, "]");

    HoaJsonVal *root = NULL;
    int32_t code = 0;
    char err[256];
    if (!hoa_bridge_rpc("resourceschedule.workScheduler", "startWork", jb.data, &root, NULL, &code, err, sizeof(err))) {
        hoa_jbuf_free(&jb);
        napi_throw_business_error(env, code > 0 ? code : 401, err);
        return undef;
    }
    hoa_json_free(root);
    hoa_jbuf_free(&jb);
    return undef;
}

static napi_value WsStopWork(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    if (argc < 1 || !serialize_work_info(env, argv[0], &jb)) {
        hoa_jbuf_free(&jb);
        napi_throw_business_error(env, 401, "Invalid WorkInfo parameter");
        return undef;
    }
    int need_cancel = 0;
    if (argc >= 2) hoa_napi_get_arg_bool(env, argv[1], &need_cancel);
    hoa_jbuf_cstr(&jb, ",");
    hoa_jbuf_bool(&jb, need_cancel);
    hoa_jbuf_cstr(&jb, "]");

    HoaJsonVal *root = NULL;
    int32_t code = 0;
    char err[256];
    if (!hoa_bridge_rpc("resourceschedule.workScheduler", "stopWork", jb.data, &root, NULL, &code, err, sizeof(err))) {
        hoa_jbuf_free(&jb);
        napi_throw_business_error(env, code > 0 ? code : 401, err);
        return undef;
    }
    hoa_json_free(root);
    hoa_jbuf_free(&jb);
    return undef;
}

static napi_value convert_work_info(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    return json_to_work_info(env, val);
}

static napi_value convert_work_array(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        napi_set_element(env, arr, (uint32_t)i, json_to_work_info(env, hoa_json_at(val, i)));
    }
    return arr;
}

static napi_value convert_bool_res(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value b = NULL;
    napi_get_boolean(env, hoa_json_bool(val, 0), &b);
    return b;
}

static napi_value WsGetWorkStatus(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    int32_t work_id = -1;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &work_id) || work_id < 0) {
        return hoa_napi_async_error(env, info, 401, "workId must be a non-negative integer");
    }
    char args[64];
    snprintf(args, sizeof(args), "[%d]", work_id);
    return hoa_bridge_async_call(
        env, info, "resourceschedule.workScheduler", "getWorkStatus", args, convert_work_info, NULL);
}

static napi_value WsObtainAllWorks(napi_env env, napi_callback_info info)
{
    return hoa_bridge_async_call(
        env, info, "resourceschedule.workScheduler", "obtainAllWorks", "[]", convert_work_array, NULL);
}

static napi_value WsStopAndClearWorks(napi_env env, napi_callback_info info)
{
    napi_value undef = NULL;
    (void)info;
    napi_get_undefined(env, &undef);
    HoaJsonVal *root = NULL;
    hoa_bridge_rpc("resourceschedule.workScheduler", "stopAndClearWorks", "[]", &root, NULL, NULL, NULL, 0);
    hoa_json_free(root);
    return undef;
}

static napi_value WsIsLastWorkTimeOut(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    int32_t work_id = -1;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &work_id) || work_id < 0) {
        return hoa_napi_async_error(env, info, 401, "workId must be a non-negative integer");
    }
    char args[64];
    snprintf(args, sizeof(args), "[%d]", work_id);
    return hoa_bridge_async_call(
        env, info, "resourceschedule.workScheduler", "isLastWorkTimeOut", args, convert_bool_res, NULL);
}

static napi_value WorkSchedulerInit(napi_env env, napi_value exports)
{
    napi_value net = NULL, chg = NULL, bat = NULL, stg = NULL;
    hoa_napi_set_fn(env, exports, "startWork", WsStartWork);
    hoa_napi_set_fn(env, exports, "stopWork", WsStopWork);
    hoa_napi_set_fn(env, exports, "getWorkStatus", WsGetWorkStatus);
    hoa_napi_set_fn(env, exports, "obtainAllWorks", WsObtainAllWorks);
    hoa_napi_set_fn(env, exports, "stopAndClearWorks", WsStopAndClearWorks);
    hoa_napi_set_fn(env, exports, "isLastWorkTimeOut", WsIsLastWorkTimeOut);

    napi_create_object(env, &net);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_ANY", 0);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_MOBILE", 1);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_WIFI", 2);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_BLUETOOTH", 3);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_WIFI_P2P", 4);
    hoa_napi_set_int(env, net, "NETWORK_TYPE_ETHERNET", 5);
    napi_set_named_property(env, exports, "NetworkType", net);

    napi_create_object(env, &chg);
    hoa_napi_set_int(env, chg, "CHARGING_PLUGGED_ANY", 0);
    hoa_napi_set_int(env, chg, "CHARGING_PLUGGED_AC", 1);
    hoa_napi_set_int(env, chg, "CHARGING_PLUGGED_USB", 2);
    hoa_napi_set_int(env, chg, "CHARGING_PLUGGED_WIRELESS", 3);
    napi_set_named_property(env, exports, "ChargingType", chg);

    napi_create_object(env, &bat);
    hoa_napi_set_int(env, bat, "BATTERY_STATUS_LOW", 0);
    hoa_napi_set_int(env, bat, "BATTERY_STATUS_OKAY", 1);
    hoa_napi_set_int(env, bat, "BATTERY_STATUS_LOW_OR_OKAY", 2);
    napi_set_named_property(env, exports, "BatteryStatus", bat);

    napi_create_object(env, &stg);
    hoa_napi_set_int(env, stg, "STORAGE_LEVEL_LOW", 0);
    hoa_napi_set_int(env, stg, "STORAGE_LEVEL_OKAY", 1);
    hoa_napi_set_int(env, stg, "STORAGE_LEVEL_LOW_OR_OKAY", 2);
    napi_set_named_property(env, exports, "StorageRequest", stg);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("resourceschedule.workScheduler", WorkSchedulerInit)
