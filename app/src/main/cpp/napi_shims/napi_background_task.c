/*
 * @ohos:resourceschedule.backgroundTaskManager NAPI shim backed by HoaBackgroundTaskService.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <pthread.h>
#include <stdlib.h>
#include <string.h>

static pthread_once_t g_bg_hub_once = PTHREAD_ONCE_INIT;
static HoaEventHub g_bg_hub;

static void bg_call_js(
    napi_env env, napi_value js_cb, const char *event, const char *payload_json, void *user)
{
    (void)user;
    if (!env || !js_cb || !event) return;
    HoaJsonVal *v = hoa_json_parse(payload_json);
    napi_value recv = NULL;
    napi_value arg = NULL;
    napi_value ignored = NULL;
    napi_get_undefined(env, &recv);
    napi_create_object(env, &arg);
    if (v && v->type == HOA_JSON_OBJECT) {
        if (strcmp(event, "continuousTaskSuspend") == 0) {
            hoa_napi_set_int(env, arg, "continuousTaskId", (int32_t)hoa_json_i64(hoa_json_get(v, "continuousTaskId"), 0));
            hoa_napi_set_int(env, arg, "suspendState", (int32_t)hoa_json_i64(hoa_json_get(v, "suspendState"), 0));
            hoa_napi_set_int(env, arg, "suspendReason", (int32_t)hoa_json_i64(hoa_json_get(v, "suspendReason"), 0));
        } else {
            hoa_napi_set_int(env, arg, "id", (int32_t)hoa_json_i64(hoa_json_get(v, "id"), 0));
            hoa_napi_set_int(env, arg, "reason", (int32_t)hoa_json_i64(hoa_json_get(v, "reason"), 1));
            const char *detail = hoa_json_str(hoa_json_get(v, "detailedReason"), "");
            if (detail[0]) hoa_napi_set_str(env, arg, "detailedReason", detail);
        }
    }
    hoa_json_free(v);
    napi_call_function(env, recv, js_cb, 1, &arg, &ignored);
}

static void init_bg_hub(void)
{
    hoa_hub_init(&g_bg_hub, "resourceschedule.backgroundTaskManager", bg_call_js, NULL);
}

static napi_value convert_start_res(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value obj = hoa_napi_empty_object(env);
    if (val && val->type == HOA_JSON_OBJECT) {
        hoa_napi_set_int(env, obj, "continuousTaskId",
            (int32_t)hoa_json_i64(hoa_json_get(val, "continuousTaskId"), 1));
        hoa_napi_set_int(env, obj, "notificationId",
            (int32_t)hoa_json_i64(hoa_json_get(val, "notificationId"), 4100));
    }
    return obj;
}

static napi_value convert_task_list(napi_env env, const HoaJsonVal *val, void *user)
{
    (void)user;
    napi_value arr = hoa_napi_empty_array(env);
    size_t n = hoa_json_len(val);
    for (size_t i = 0; i < n; ++i) {
        const HoaJsonVal *item = hoa_json_at(val, i);
        if (!item || item->type != HOA_JSON_OBJECT) continue;
        napi_value obj = hoa_napi_empty_object(env);
        hoa_napi_set_str(env, obj, "abilityName", hoa_json_str(hoa_json_get(item, "abilityName"), ""));
        hoa_napi_set_str(env, obj, "bundleName", hoa_json_str(hoa_json_get(item, "bundleName"), ""));
        hoa_napi_set_int(env, obj, "continuousTaskId",
            (int32_t)hoa_json_i64(hoa_json_get(item, "continuousTaskId"), 1));
        napi_value modes = hoa_napi_empty_array(env);
        const HoaJsonVal *marr = hoa_json_get(item, "backgroundModes");
        size_t mn = hoa_json_len(marr);
        for (size_t j = 0; j < mn; ++j) {
            napi_value mv = NULL;
            napi_create_int32(env, (int32_t)hoa_json_i64(hoa_json_at(marr, j), 2), &mv);
            napi_set_element(env, modes, (uint32_t)j, mv);
        }
        napi_set_named_property(env, obj, "backgroundModes", modes);
        napi_set_element(env, arr, (uint32_t)i, obj);
    }
    return arr;
}

static napi_value BgStartRunning(napi_env env, napi_callback_info info)
{
    size_t argc = 4;
    napi_value argv[4] = { NULL, NULL, NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 3 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "startBackgroundRunning requires context, bgMode, wantAgent");
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[[");

    int is_arr = 0;
    int32_t single_mode = 0;
    int mode_count = 0;
    if (napi_is_array(env, argv[1], &is_arr) == napi_ok && is_arr) {
        uint32_t len = 0;
        napi_get_array_length(env, argv[1], &len);
        for (uint32_t i = 0; i < len; ++i) {
            napi_value el = NULL;
            int32_t m = 0;
            if (napi_get_element(env, argv[1], i, &el) == napi_ok &&
                hoa_napi_get_arg_i32(env, el, &m)) {
                if (mode_count > 0) hoa_jbuf_cstr(&jb, ",");
                hoa_jbuf_i64(&jb, m);
                mode_count++;
            }
        }
    } else if (hoa_napi_get_arg_i32(env, argv[1], &single_mode)) {
        hoa_jbuf_i64(&jb, single_mode);
        mode_count = 1;
    }

    if (mode_count == 0) {
        hoa_jbuf_free(&jb);
        return hoa_napi_async_error(env, info, 401, "Invalid bgMode argument");
    }

    char bundle[128] = { 0 };
    char ability[128] = { 0 };
    if (hoa_napi_is_object(env, argv[2])) {
        hoa_napi_get_opt_str_prop(env, argv[2], "bundleName", bundle, sizeof(bundle));
        napi_value w = NULL;
        if (napi_get_named_property(env, argv[2], "want", &w) == napi_ok && hoa_napi_is_object(env, w)) {
            if (!bundle[0]) hoa_napi_get_opt_str_prop(env, w, "bundleName", bundle, sizeof(bundle));
            hoa_napi_get_opt_str_prop(env, w, "abilityName", ability, sizeof(ability));
        }
    }

    hoa_jbuf_cstr(&jb, "],");
    hoa_jbuf_str(&jb, bundle);
    hoa_jbuf_cstr(&jb, ",");
    hoa_jbuf_str(&jb, ability);
    hoa_jbuf_cstr(&jb, "]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "resourceschedule.backgroundTaskManager", "startBackgroundRunning",
        jb.data, convert_start_res, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value BgStopRunning(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "stopBackgroundRunning requires context");
    }
    return hoa_bridge_async_call(
        env, info, "resourceschedule.backgroundTaskManager", "stopBackgroundRunning",
        "[]", NULL, NULL);
}

static napi_value BgGetAllTasks(napi_env env, napi_callback_info info)
{
    return hoa_bridge_async_call(
        env, info, "resourceschedule.backgroundTaskManager", "getAllContinuousTasks",
        "[]", convert_task_list, NULL);
}

static napi_value BgOn(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 2 || !hoa_napi_is_function(env, argv[1])) return undef;
    char ev[HOA_EVENT_NAME_MAX];
    if (hoa_napi_get_str(env, argv[0], ev, sizeof(ev), NULL)) {
        pthread_once(&g_bg_hub_once, init_bg_hub);
        hoa_hub_on(&g_bg_hub, env, ev, argv[1]);
    }
    return undef;
}

static napi_value BgOff(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1) return undef;
    char ev[HOA_EVENT_NAME_MAX];
    if (hoa_napi_get_str(env, argv[0], ev, sizeof(ev), NULL)) {
        pthread_once(&g_bg_hub_once, init_bg_hub);
        hoa_hub_off(&g_bg_hub, env, ev, argc >= 2 ? argv[1] : NULL);
    }
    return undef;
}

static napi_value BgTaskInit(napi_env env, napi_value exports)
{
    napi_value bg_mode = NULL;
    hoa_napi_set_fn(env, exports, "startBackgroundRunning", BgStartRunning);
    hoa_napi_set_fn(env, exports, "stopBackgroundRunning", BgStopRunning);
    hoa_napi_set_fn(env, exports, "getAllContinuousTasks", BgGetAllTasks);
    hoa_napi_set_fn(env, exports, "on", BgOn);
    hoa_napi_set_fn(env, exports, "off", BgOff);

    napi_create_object(env, &bg_mode);
    hoa_napi_set_int(env, bg_mode, "DATA_TRANSFER", 1);
    hoa_napi_set_int(env, bg_mode, "AUDIO_PLAYBACK", 2);
    hoa_napi_set_int(env, bg_mode, "AUDIO_RECORDING", 3);
    hoa_napi_set_int(env, bg_mode, "LOCATION", 4);
    hoa_napi_set_int(env, bg_mode, "BLUETOOTH_INTERACTION", 5);
    hoa_napi_set_int(env, bg_mode, "MULTI_DEVICE_CONNECTION", 6);
    hoa_napi_set_int(env, bg_mode, "TASK_KEEPING", 9);
    napi_set_named_property(env, exports, "BackgroundMode", bg_mode);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("resourceschedule.backgroundTaskManager", BgTaskInit)
