/*
 * @hms:core.AAID shim for HOA.
 *
 * The ArkUI-X plugin (libhms_security.so, hms_security_mock.js) returns a
 * fixed "mock-aaid-00000000-..." string and cannot be overridden at runtime.
 * This shim registers "core.AAID" from its own .so; loaded AFTER
 * libhms_security.so so it lands on the head of NativeModuleManager's list.
 *
 * getAAID() reads the 8713 DeviceInfo SHM `aaid` override (set through
 * `deviceinfo_ctl.py set aaid ...`), else falls back to the deterministic
 * synthetic default (HOA_EXT_DEFAULT_AAID).
 *
 * API shape (per @hms:core.AAID):
 *   getAAID(): Promise<string>
 *   getAAID(callback): void       (callback(err, aaid))
 *   deleteAAID(): Promise<void>
 *   deleteAAID(callback): void
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#include "hoa_ext_state.h"

#include <string.h>

static const char *aaid_value(void)
{
    static char buf[128];
    if (hoa_ext_state_get_str_or_default(HOA_DI_AAID, buf, sizeof(buf))) {
        return buf;
    }
    return HOA_EXT_DEFAULT_AAID;
}

static napi_value AaidGet(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_string_utf8(env, aaid_value(), HOA_NAPI_AUTO_LENGTH, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AaidDelete(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    napi_get_undefined(env, &undefined);
    return hoa_napi_async_return(env, info, undefined);
}

static napi_value AaidInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getAAID", AaidGet);
    hoa_napi_set_fn(env, exports, "deleteAAID", AaidDelete);
    hoa_napi_set_fn(env, exports, "default", AaidInit);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("core.AAID", AaidInit)
