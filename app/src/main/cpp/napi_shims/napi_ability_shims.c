/*
 * AbilityKit NAPI shims selected by one HOA_MOD_* define per shared library.
 */
#include "hoa_napi_shim.h"

#if defined(HOA_MOD_WANTCONSTANT)

static napi_value WantConstantInit(napi_env env, napi_value exports)
{
    napi_value flags = 0;
    napi_value params = 0;
    napi_create_object(env, &flags);
    hoa_napi_set_int(env, flags, "FLAG_AUTH_READ_URI_PERMISSION", 0x00000001);
    hoa_napi_set_int(env, flags, "FLAG_AUTH_WRITE_URI_PERMISSION", 0x00000002);
    hoa_napi_set_int(env, flags, "FLAG_ABILITY_CONTINUATION", 0x00000008);
    hoa_napi_set_int(env, flags, "FLAG_AUTH_PERSISTABLE_URI_PERMISSION", 0x00000040);
    hoa_napi_set_int(env, flags, "FLAG_INSTALL_ON_DEMAND", 0x00000800);
    hoa_napi_set_int(env, flags, "FLAG_START_WITHOUT_TIPS", 0x40000000);
    napi_set_named_property(env, exports, "Flags", flags);

    napi_create_object(env, &params);
    hoa_napi_set_str(env, params, "ABILITY_BACK_TO_OTHER_MISSION_STACK", "ability.backToOtherMissionStack");
    hoa_napi_set_str(env, params, "ABILITY_RECOVERY_RESTART", "ohos.aafwk.param.abilityRecoveryRestart");
    hoa_napi_set_str(env, params, "CONTENT_TITLE_KEY", "ohos.extra.param.key.contentTitle");
    hoa_napi_set_str(env, params, "SHARE_ABSTRACT_KEY", "ohos.extra.param.key.shareAbstract");
    hoa_napi_set_str(env, params, "SHARE_URL_KEY", "ohos.extra.param.key.shareUrl");
    hoa_napi_set_str(env, params, "SUPPORT_MISSION_REVERSAL_KEY", "ohos.extra.param.key.supportMissionReversal");
    napi_set_named_property(env, exports, "Params", params);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.wantConstant", WantConstantInit)

#elif defined(HOA_MOD_APPMANAGER)

static napi_value AppFalse(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_boolean(env, 0, &value);
    return value;
}

static napi_value AppMemorySize(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_create_int32(env, 512, &value);
    return value;
}

static napi_value AppProcessMemory(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AppRunningProcesses(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static napi_value AppManagerInit(napi_env env, napi_value exports)
{
    napi_value app_state = 0;
    napi_value process_state = 0;
    hoa_napi_set_fn(env, exports, "isRunningInStabilityTest", AppFalse);
    hoa_napi_set_fn(env, exports, "isRamConstrainedDevice", AppFalse);
    hoa_napi_set_fn(env, exports, "getAppMemorySize", AppMemorySize);
    hoa_napi_set_fn(env, exports, "getProcessMemoryByPid", AppProcessMemory);
    hoa_napi_set_fn(env, exports, "getRunningProcessInformation", AppRunningProcesses);

    napi_create_object(env, &app_state);
    hoa_napi_set_int(env, app_state, "STATE_CREATE", 0);
    hoa_napi_set_int(env, app_state, "STATE_FOREGROUND", 2);
    hoa_napi_set_int(env, app_state, "STATE_ACTIVE", 3);
    hoa_napi_set_int(env, app_state, "STATE_BACKGROUND", 4);
    hoa_napi_set_int(env, app_state, "STATE_DESTROY", 5);
    napi_set_named_property(env, exports, "ApplicationState", app_state);

    napi_create_object(env, &process_state);
    hoa_napi_set_int(env, process_state, "STATE_CREATE", 0);
    hoa_napi_set_int(env, process_state, "STATE_FOREGROUND", 2);
    hoa_napi_set_int(env, process_state, "STATE_ACTIVE", 3);
    hoa_napi_set_int(env, process_state, "STATE_BACKGROUND", 4);
    napi_set_named_property(env, exports, "ProcessState", process_state);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.appManager", AppManagerInit)

#elif defined(HOA_MOD_SENDABLE_CONTEXT)

static napi_value ConvertIdentity(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value undefined = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc > 0 && argv[0] != 0) {
        return argv[0];
    }
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SendableContextInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "convertFromContext", ConvertIdentity);
    hoa_napi_set_fn(env, exports, "convertToContext", ConvertIdentity);
    hoa_napi_set_fn(env, exports, "convertToUIAbilityContext", ConvertIdentity);
    hoa_napi_set_fn(env, exports, "convertToApplicationContext", ConvertIdentity);
    hoa_napi_set_fn(env, exports, "convertToAbilityStageContext", ConvertIdentity);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.sendableContextManager", SendableContextInit)

#elif defined(HOA_MOD_WANTAGENT)

static napi_value WantAgentGet(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_object(env));
}

static napi_value WantAgentBundle(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_string_utf8(env, "", HOA_NAPI_AUTO_LENGTH, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentUid(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentDone(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    napi_get_undefined(env, &undefined);
    return hoa_napi_async_return(env, info, undefined);
}

static napi_value WantAgentEqual(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_get_boolean(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentInit(napi_env env, napi_value exports)
{
    napi_value operation = 0;
    napi_value flags = 0;
    hoa_napi_set_fn(env, exports, "getWantAgent", WantAgentGet);
    hoa_napi_set_fn(env, exports, "getBundleName", WantAgentBundle);
    hoa_napi_set_fn(env, exports, "getUid", WantAgentUid);
    hoa_napi_set_fn(env, exports, "cancel", WantAgentDone);
    hoa_napi_set_fn(env, exports, "trigger", WantAgentDone);
    hoa_napi_set_fn(env, exports, "equal", WantAgentEqual);

    napi_create_object(env, &operation);
    hoa_napi_set_int(env, operation, "UNKNOWN_TYPE", 0);
    hoa_napi_set_int(env, operation, "START_ABILITY", 1);
    hoa_napi_set_int(env, operation, "START_ABILITIES", 2);
    hoa_napi_set_int(env, operation, "START_SERVICE", 3);
    hoa_napi_set_int(env, operation, "SEND_COMMON_EVENT", 4);
    napi_set_named_property(env, exports, "OperationType", operation);

    napi_create_object(env, &flags);
    hoa_napi_set_int(env, flags, "ONE_TIME_FLAG", 1);
    hoa_napi_set_int(env, flags, "NO_BUILD_FLAG", 2);
    hoa_napi_set_int(env, flags, "CANCEL_PRESENT_FLAG", 4);
    hoa_napi_set_int(env, flags, "UPDATE_PRESENT_FLAG", 8);
    hoa_napi_set_int(env, flags, "CONSTANT_FLAG", 16);
    hoa_napi_set_int(env, flags, "REPLACE_ELEMENT", 32);
    hoa_napi_set_int(env, flags, "REPLACE_ACTION", 64);
    hoa_napi_set_int(env, flags, "REPLACE_URI", 128);
    hoa_napi_set_int(env, flags, "REPLACE_ENTITIES", 256);
    hoa_napi_set_int(env, flags, "REPLACE_BUNDLE", 512);
    napi_set_named_property(env, exports, "WantAgentFlags", flags);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.wantAgent", WantAgentInit)

#else
#error "Select one HOA_MOD_* ability shim"
#endif
