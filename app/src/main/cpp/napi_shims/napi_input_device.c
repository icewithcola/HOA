/*
 * @ohos.multimodalInput.inputDevice
 * Reports a virtual touch-only screen device (id 0) with complete
 * InputDeviceData, KeyboardType.NONE, FunctionKey, key-support queries,
 * repeat-delay/rate state, and listener management.
 */
#include "hoa_napi_shim.h"

#include <pthread.h>

#define HOA_VIRTUAL_TOUCHSCREEN_ID 0
#define MAX_INPUT_LISTENERS 16

static pthread_mutex_t g_input_mu = PTHREAD_MUTEX_INITIALIZER;
static napi_ref g_listeners[MAX_INPUT_LISTENERS];
static int32_t g_repeat_delay_ms = 500;
static int32_t g_repeat_rate_ms = 50;

static napi_value BuildTouchscreenInfo(napi_env env, int32_t device_id)
{
    napi_value obj = 0;
    napi_value sources = 0;
    napi_value src_str = 0;
    napi_value axes = 0;
    napi_value ax_x = 0;
    napi_value ax_y = 0;

    napi_create_object(env, &obj);
    hoa_napi_set_int(env, obj, "id", device_id);
    hoa_napi_set_str(env, obj, "name", "hoa-touchscreen");
    hoa_napi_set_int(env, obj, "bus", 0);
    hoa_napi_set_int(env, obj, "product", 1);
    hoa_napi_set_int(env, obj, "vendor", 1);
    hoa_napi_set_int(env, obj, "version", 1);
    hoa_napi_set_str(env, obj, "phys", "virtual/touchscreen");
    hoa_napi_set_str(env, obj, "uniq", "hoa-touch-0");

    napi_create_array_with_length(env, 1, &sources);
    napi_create_string_utf8(env, "touchscreen", HOA_NAPI_AUTO_LENGTH, &src_str);
    napi_set_element(env, sources, 0, src_str);
    napi_set_named_property(env, obj, "sources", sources);

    napi_create_array_with_length(env, 2, &axes);
    napi_create_object(env, &ax_x);
    hoa_napi_set_str(env, ax_x, "source", "touchscreen");
    hoa_napi_set_str(env, ax_x, "axis", "x");
    hoa_napi_set_int(env, ax_x, "min", 0);
    hoa_napi_set_int(env, ax_x, "max", 1080);
    hoa_napi_set_int(env, ax_x, "fuzz", 0);
    hoa_napi_set_int(env, ax_x, "flat", 0);
    hoa_napi_set_int(env, ax_x, "resolution", 1);
    napi_set_element(env, axes, 0, ax_x);

    napi_create_object(env, &ax_y);
    hoa_napi_set_str(env, ax_y, "source", "touchscreen");
    hoa_napi_set_str(env, ax_y, "axis", "y");
    hoa_napi_set_int(env, ax_y, "min", 0);
    hoa_napi_set_int(env, ax_y, "max", 2400);
    hoa_napi_set_int(env, ax_y, "fuzz", 0);
    hoa_napi_set_int(env, ax_y, "flat", 0);
    hoa_napi_set_int(env, ax_y, "resolution", 1);
    napi_set_element(env, axes, 1, ax_y);

    napi_set_named_property(env, obj, "axisRanges", axes);
    return obj;
}

static napi_value BuildDeviceIdsArray(napi_env env)
{
    napi_value arr = 0;
    napi_value id0 = 0;
    napi_create_array_with_length(env, 1, &arr);
    napi_create_int32(env, HOA_VIRTUAL_TOUCHSCREEN_ID, &id0);
    napi_set_element(env, arr, 0, id0);
    return arr;
}

static napi_value BuildSupportKeysArray(napi_env env, napi_value keys_arr)
{
    int is_arr = 0;
    uint32_t len = 0;
    napi_value out = 0;
    if (keys_arr == 0 || napi_is_array(env, keys_arr, &is_arr) != napi_ok || !is_arr) {
        return 0;
    }
    napi_get_array_length(env, keys_arr, &len);
    napi_create_array_with_length(env, len, &out);
    for (uint32_t i = 0; i < len; i++) {
        napi_value b = 0;
        napi_get_boolean(env, 0, &b);
        napi_set_element(env, out, i, b);
    }
    return out;
}

static napi_value InputOn(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    napi_value undefined = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (argc < 2 || !hoa_napi_string_eq(env, argv[0], "change") || !hoa_napi_is_function(env, argv[1])) {
        napi_throw_business_error(env, 401, "Parameter error: on('change', listener) expected");
        return undefined;
    }
    pthread_mutex_lock(&g_input_mu);
    for (int i = 0; i < MAX_INPUT_LISTENERS; i++) {
        if (g_listeners[i] != 0) {
            napi_value cur = 0;
            int eq = 0;
            if (napi_get_reference_value(env, g_listeners[i], &cur) == napi_ok &&
                napi_strict_equals(env, cur, argv[1], &eq) == napi_ok && eq) {
                pthread_mutex_unlock(&g_input_mu);
                return undefined;
            }
        }
    }
    for (int i = 0; i < MAX_INPUT_LISTENERS; i++) {
        if (g_listeners[i] == 0) {
            napi_create_reference(env, argv[1], 1, &g_listeners[i]);
            break;
        }
    }
    pthread_mutex_unlock(&g_input_mu);
    return undefined;
}

static napi_value InputOff(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    napi_value undefined = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (argc < 1 || !hoa_napi_string_eq(env, argv[0], "change")) {
        return undefined;
    }
    int has_fn = (argc >= 2 && hoa_napi_is_function(env, argv[1]));
    pthread_mutex_lock(&g_input_mu);
    for (int i = 0; i < MAX_INPUT_LISTENERS; i++) {
        if (g_listeners[i] == 0) {
            continue;
        }
        if (!has_fn) {
            napi_delete_reference(env, g_listeners[i]);
            g_listeners[i] = 0;
        } else {
            napi_value cur = 0;
            int eq = 0;
            if (napi_get_reference_value(env, g_listeners[i], &cur) == napi_ok &&
                napi_strict_equals(env, cur, argv[1], &eq) == napi_ok && eq) {
                napi_delete_reference(env, g_listeners[i]);
                g_listeners[i] = 0;
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_input_mu);
    return undefined;
}

static napi_value InputGetDeviceList(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, BuildDeviceIdsArray(env));
}

static napi_value InputGetDevice(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t dev_id = HOA_VIRTUAL_TOUCHSCREEN_ID;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: deviceId must be a number");
    }
    return hoa_napi_async_return(env, info, BuildTouchscreenInfo(env, dev_id));
}

static napi_value InputGetDeviceInfoSync(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    int32_t dev_id = HOA_VIRTUAL_TOUCHSCREEN_ID;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        napi_throw_business_error(env, 401, "Parameter error: deviceId must be a number");
        return hoa_napi_empty_object(env);
    }
    return BuildTouchscreenInfo(env, dev_id);
}

static napi_value InputGetKeyboardTypeSync(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    int32_t dev_id = 0;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        napi_throw_business_error(env, 401, "Parameter error: deviceId must be a number");
    }
    napi_create_int32(env, 0, &value); /* KeyboardType.NONE */
    return value;
}

static napi_value InputGetKeyboardType(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t dev_id = 0;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: deviceId must be a number");
    }
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value InputSupportKeysSync(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t dev_id = 0;
    napi_value arr = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 2 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        napi_throw_business_error(env, 401, "Parameter error: deviceId and keys array expected");
        return hoa_napi_empty_array(env);
    }
    arr = BuildSupportKeysArray(env, argv[1]);
    if (!arr) {
        napi_throw_business_error(env, 401, "Parameter error: keys must be an array");
        return hoa_napi_empty_array(env);
    }
    return arr;
}

static napi_value InputSupportKeys(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = {0, 0, 0};
    int32_t dev_id = 0;
    napi_value arr = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 2 || !hoa_napi_get_arg_i32(env, argv[0], &dev_id)) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: deviceId and keys array expected");
    }
    arr = BuildSupportKeysArray(env, argv[1]);
    if (!arr) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: keys must be an array");
    }
    return hoa_napi_async_return(env, info, arr);
}

static napi_value InputSetRepeatDelay(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t delay = 0;
    napi_value undef = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &delay) || delay < 300 || delay > 1000) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: delay must be within [300, 1000]");
    }
    pthread_mutex_lock(&g_input_mu);
    g_repeat_delay_ms = delay;
    pthread_mutex_unlock(&g_input_mu);
    napi_get_undefined(env, &undef);
    return hoa_napi_async_return(env, info, undef);
}

static napi_value InputGetRepeatDelay(napi_env env, napi_callback_info info)
{
    napi_value val = 0;
    int32_t d;
    pthread_mutex_lock(&g_input_mu);
    d = g_repeat_delay_ms;
    pthread_mutex_unlock(&g_input_mu);
    napi_create_int32(env, d, &val);
    return hoa_napi_async_return(env, info, val);
}

static napi_value InputSetRepeatRate(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t rate = 0;
    napi_value undef = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &rate) || rate < 36 || rate > 100) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: rate must be within [36, 100]");
    }
    pthread_mutex_lock(&g_input_mu);
    g_repeat_rate_ms = rate;
    pthread_mutex_unlock(&g_input_mu);
    napi_get_undefined(env, &undef);
    return hoa_napi_async_return(env, info, undef);
}

static napi_value InputGetRepeatRate(napi_env env, napi_callback_info info)
{
    napi_value val = 0;
    int32_t r;
    pthread_mutex_lock(&g_input_mu);
    r = g_repeat_rate_ms;
    pthread_mutex_unlock(&g_input_mu);
    napi_create_int32(env, r, &val);
    return hoa_napi_async_return(env, info, val);
}

static napi_value InputModuleInit(napi_env env, napi_value exports)
{
    napi_value keyboard = 0;
    napi_value fnkey = 0;
    hoa_napi_set_fn(env, exports, "on", InputOn);
    hoa_napi_set_fn(env, exports, "off", InputOff);
    hoa_napi_set_fn(env, exports, "getDeviceList", InputGetDeviceList);
    hoa_napi_set_fn(env, exports, "getDeviceIds", InputGetDeviceList);
    hoa_napi_set_fn(env, exports, "getDevice", InputGetDevice);
    hoa_napi_set_fn(env, exports, "getDeviceInfo", InputGetDevice);
    hoa_napi_set_fn(env, exports, "getDeviceInfoSync", InputGetDeviceInfoSync);
    hoa_napi_set_fn(env, exports, "getKeyboardType", InputGetKeyboardType);
    hoa_napi_set_fn(env, exports, "getKeyboardTypeSync", InputGetKeyboardTypeSync);
    hoa_napi_set_fn(env, exports, "supportKeys", InputSupportKeys);
    hoa_napi_set_fn(env, exports, "supportKeysSync", InputSupportKeysSync);
    hoa_napi_set_fn(env, exports, "setKeyboardRepeatDelay", InputSetRepeatDelay);
    hoa_napi_set_fn(env, exports, "getKeyboardRepeatDelay", InputGetRepeatDelay);
    hoa_napi_set_fn(env, exports, "setKeyboardRepeatRate", InputSetRepeatRate);
    hoa_napi_set_fn(env, exports, "getKeyboardRepeatRate", InputGetRepeatRate);

    napi_create_object(env, &keyboard);
    hoa_napi_set_int(env, keyboard, "NONE", 0);
    hoa_napi_set_int(env, keyboard, "UNKNOWN", 1);
    hoa_napi_set_int(env, keyboard, "ALPHABETIC_KEYBOARD", 2);
    hoa_napi_set_int(env, keyboard, "DIGITAL_KEYBOARD", 3);
    hoa_napi_set_int(env, keyboard, "HANDWRITING_PEN", 4);
    hoa_napi_set_int(env, keyboard, "REMOTE_CONTROL", 5);
    napi_set_named_property(env, exports, "KeyboardType", keyboard);

    napi_create_object(env, &fnkey);
    hoa_napi_set_int(env, fnkey, "CAPS_LOCK", 1);
    napi_set_named_property(env, exports, "FunctionKey", fnkey);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimodalInput.inputDevice", InputModuleInit)
