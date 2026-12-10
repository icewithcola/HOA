/*
 * @ohos.multimodalInput.inputDevice
 * No physical keyboard is reported, so WeSee's window bridge can subscribe
 * without throwing and treats the device as touch-only.
 */
#include "hoa_napi_shim.h"

static napi_value InputOn(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    (void)info;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value InputOff(napi_env env, napi_callback_info info)
{
    return InputOn(env, info);
}

static napi_value InputGetDeviceList(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static napi_value InputGetDevice(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_object(env));
}

static napi_value InputGetKeyboardTypeSync(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_create_int32(env, 0, &value);
    return value;
}

static napi_value InputGetKeyboardType(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value InputSupportKeysSync(napi_env env, napi_callback_info info)
{
    (void)info;
    return hoa_napi_empty_array(env);
}

static napi_value InputSupportKeys(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static napi_value InputModuleInit(napi_env env, napi_value exports)
{
    napi_value keyboard = 0;
    hoa_napi_set_fn(env, exports, "on", InputOn);
    hoa_napi_set_fn(env, exports, "off", InputOff);
    hoa_napi_set_fn(env, exports, "getDeviceList", InputGetDeviceList);
    hoa_napi_set_fn(env, exports, "getDeviceIds", InputGetDeviceList);
    hoa_napi_set_fn(env, exports, "getDevice", InputGetDevice);
    hoa_napi_set_fn(env, exports, "getKeyboardType", InputGetKeyboardType);
    hoa_napi_set_fn(env, exports, "getKeyboardTypeSync", InputGetKeyboardTypeSync);
    hoa_napi_set_fn(env, exports, "supportKeys", InputSupportKeys);
    hoa_napi_set_fn(env, exports, "supportKeysSync", InputSupportKeysSync);

    napi_create_object(env, &keyboard);
    hoa_napi_set_int(env, keyboard, "NONE", 0);
    hoa_napi_set_int(env, keyboard, "UNKNOWN", 1);
    hoa_napi_set_int(env, keyboard, "ALPHABETIC_KEYBOARD", 2);
    hoa_napi_set_int(env, keyboard, "DIGITAL_KEYBOARD", 3);
    hoa_napi_set_int(env, keyboard, "HANDWRITING_PEN", 4);
    hoa_napi_set_int(env, keyboard, "REMOTE_CONTROL", 5);
    napi_set_named_property(env, exports, "KeyboardType", keyboard);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimodalInput.inputDevice", InputModuleInit)
