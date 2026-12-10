/*
 * Safe @ohos / @hms NAPI stubs selected by one HOA_MOD_* define per library.
 * Queries return empty or disabled values so startup imports do not throw.
 */
#include "hoa_napi_shim.h"

static napi_value ReturnZero(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_create_int32(env, 0, &value);
    return value;
}

static napi_value ReturnFalse(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_boolean(env, 0, &value);
    return value;
}

static napi_value ReturnUndefined(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_undefined(env, &value);
    return value;
}

static napi_value ReturnEmptyArrayAsync(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static napi_value ReturnEmptyObjectAsync(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_object(env));
}

static napi_value ReturnFalseAsync(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_get_boolean(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value ReturnZeroAsync(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

#if defined(HOA_MOD_HIDEBUG)

static napi_value HidebugMemoryInfo(napi_env env, napi_callback_info info)
{
    napi_value obj = 0;
    (void)info;
    napi_create_object(env, &obj);
    hoa_napi_set_i64(env, obj, "totalPss", 0);
    hoa_napi_set_i64(env, obj, "vss", 0);
    hoa_napi_set_i64(env, obj, "rss", 0);
    hoa_napi_set_i64(env, obj, "sharedDirty", 0);
    hoa_napi_set_i64(env, obj, "privateDirty", 0);
    return obj;
}

static napi_value HidebugInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getPss", ReturnZero);
    hoa_napi_set_fn(env, exports, "getVss", ReturnZero);
    hoa_napi_set_fn(env, exports, "getSharedDirty", ReturnZero);
    hoa_napi_set_fn(env, exports, "getPrivateDirty", ReturnZero);
    hoa_napi_set_fn(env, exports, "getNativeHeapSize", ReturnZero);
    hoa_napi_set_fn(env, exports, "getNativeHeapAllocatedSize", ReturnZero);
    hoa_napi_set_fn(env, exports, "getNativeHeapFreeSize", ReturnZero);
    hoa_napi_set_fn(env, exports, "getCpuUsage", ReturnZero);
    hoa_napi_set_fn(env, exports, "getSystemCpuUsage", ReturnZero);
    hoa_napi_set_fn(env, exports, "getAppVMMemoryInfo", HidebugMemoryInfo);
    hoa_napi_set_fn(env, exports, "getAppMemoryLimit", HidebugMemoryInfo);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("hidebug", HidebugInit)

#elif defined(HOA_MOD_OAID)

static napi_value OaidGet(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_string_utf8(env, "00000000-0000-0000-0000-000000000000", HOA_NAPI_AUTO_LENGTH, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value OaidInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getOAID", OaidGet);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("identifier.oaid", OaidInit)

#elif defined(HOA_MOD_CACHE_DOWNLOAD)

static napi_value CacheDownloadInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "download", ReturnEmptyObjectAsync);
    hoa_napi_set_fn(env, exports, "cancel", ReturnUndefined);
    hoa_napi_set_fn(env, exports, "setMemoryCacheSize", ReturnUndefined);
    hoa_napi_set_fn(env, exports, "setFileCacheSize", ReturnUndefined);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("request.cacheDownload", CacheDownloadInit)

#elif defined(HOA_MOD_TELEPHONY_RADIO)

static napi_value RadioNetworkState(napi_env env, napi_callback_info info)
{
    napi_value obj = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "longOperatorName", "");
    hoa_napi_set_str(env, obj, "shortOperatorName", "");
    hoa_napi_set_str(env, obj, "plmnNumeric", "");
    hoa_napi_set_bool(env, obj, "isRoaming", 0);
    hoa_napi_set_int(env, obj, "regState", 0);
    hoa_napi_set_int(env, obj, "nsaState", 0);
    return hoa_napi_async_return(env, info, obj);
}

static napi_value RadioInit(napi_env env, napi_value exports)
{
    napi_value technology = 0;
    napi_value network = 0;
    hoa_napi_set_fn(env, exports, "isRadioOn", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "getNetworkState", RadioNetworkState);
    hoa_napi_set_fn(env, exports, "getSignalInformation", ReturnEmptyArrayAsync);
    hoa_napi_set_fn(env, exports, "getPrimarySlotId", ReturnZeroAsync);

    napi_create_object(env, &technology);
    hoa_napi_set_int(env, technology, "RADIO_TECHNOLOGY_UNKNOWN", 0);
    hoa_napi_set_int(env, technology, "RADIO_TECHNOLOGY_GSM", 1);
    hoa_napi_set_int(env, technology, "RADIO_TECHNOLOGY_LTE", 11);
    hoa_napi_set_int(env, technology, "RADIO_TECHNOLOGY_NR", 16);
    napi_set_named_property(env, exports, "RadioTechnology", technology);

    napi_create_object(env, &network);
    hoa_napi_set_int(env, network, "NETWORK_TYPE_UNKNOWN", 0);
    hoa_napi_set_int(env, network, "NETWORK_TYPE_GSM", 1);
    hoa_napi_set_int(env, network, "NETWORK_TYPE_LTE", 5);
    hoa_napi_set_int(env, network, "NETWORK_TYPE_NR", 6);
    napi_set_named_property(env, exports, "NetworkType", network);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("telephony.radio", RadioInit)

#elif defined(HOA_MOD_TELEPHONY_SIM)

static napi_value SimInit(napi_env env, napi_value exports)
{
    napi_value state = 0;
    hoa_napi_set_fn(env, exports, "hasSimCard", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "isSimActive", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "getSimState", ReturnZeroAsync);
    hoa_napi_set_fn(env, exports, "getDefaultVoiceSlotId", ReturnZeroAsync);

    napi_create_object(env, &state);
    hoa_napi_set_int(env, state, "SIM_STATE_UNKNOWN", 0);
    hoa_napi_set_int(env, state, "SIM_STATE_NOT_PRESENT", 1);
    hoa_napi_set_int(env, state, "SIM_STATE_LOCKED", 2);
    hoa_napi_set_int(env, state, "SIM_STATE_READY", 4);
    napi_set_named_property(env, exports, "SimState", state);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("telephony.sim", SimInit)

#elif defined(HOA_MOD_TELEPHONY_DATA)

static napi_value DataInit(napi_env env, napi_value exports)
{
    napi_value state = 0;
    hoa_napi_set_fn(env, exports, "isCellularDataEnabled", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "getDefaultCellularDataSlotId", ReturnZeroAsync);
    hoa_napi_set_fn(env, exports, "getCellularDataState", ReturnZeroAsync);

    napi_create_object(env, &state);
    hoa_napi_set_int(env, state, "DATA_STATE_UNKNOWN", -1);
    hoa_napi_set_int(env, state, "DATA_STATE_DISCONNECTED", 0);
    hoa_napi_set_int(env, state, "DATA_STATE_CONNECTING", 1);
    hoa_napi_set_int(env, state, "DATA_STATE_CONNECTED", 2);
    hoa_napi_set_int(env, state, "DATA_STATE_SUSPENDED", 3);
    napi_set_named_property(env, exports, "DataConnectState", state);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("telephony.data", DataInit)

#elif defined(HOA_MOD_NETWORK)

static napi_value NetworkGetType(napi_env env, napi_callback_info info)
{
    napi_value obj = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "type", "wifi");
    hoa_napi_set_bool(env, obj, "metered", 0);
    return hoa_napi_async_return(env, info, obj);
}

static napi_value NetworkInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getType", NetworkGetType);
    hoa_napi_set_fn(env, exports, "subscribe", ReturnUndefined);
    hoa_napi_set_fn(env, exports, "unsubscribe", ReturnUndefined);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("network", NetworkInit)

#elif defined(HOA_MOD_DRM)

static napi_value DrmInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "isMediaKeySystemSupported", ReturnFalse);
    hoa_napi_set_fn(env, exports, "createMediaKeySystem", ReturnEmptyObjectAsync);
    hoa_napi_set_fn(env, exports, "getMediaKeySystems", ReturnEmptyArrayAsync);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimedia.drm", DrmInit)

#elif defined(HOA_MOD_CAMERA)

static napi_value CameraSupported(napi_env env, napi_callback_info info)
{
    (void)info;
    return hoa_napi_empty_array(env);
}

static napi_value CameraManager(napi_env env, napi_callback_info info)
{
    napi_value manager = 0;
    (void)info;
    napi_create_object(env, &manager);
    hoa_napi_set_fn(env, manager, "getSupportedCameras", CameraSupported);
    hoa_napi_set_fn(env, manager, "getSupportedOutputCapability", ReturnEmptyObjectAsync);
    return manager;
}

static napi_value CameraInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getCameraManager", CameraManager);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimedia.camera", CameraInit)

#elif defined(HOA_MOD_CAMERA_PICKER)

static napi_value CameraPickerInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "pick", ReturnEmptyObjectAsync);
    hoa_napi_set_fn(env, exports, "createPicker", ReturnEmptyObjectAsync);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimedia.cameraPicker", CameraPickerInit)

#elif defined(HOA_MOD_HANDOVER)

static napi_value HandoverInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "on", ReturnUndefined);
    hoa_napi_set_fn(env, exports, "off", ReturnUndefined);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("networkboost.handover", HandoverInit)

#elif defined(HOA_MOD_UPDATE_MANAGER)

static napi_value UpdateCheck(napi_env env, napi_callback_info info)
{
    napi_value obj = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_int(env, obj, "updateAvailable", 0);
    return hoa_napi_async_return(env, info, obj);
}

static napi_value UpdateInit(napi_env env, napi_value exports)
{
    napi_value available = 0;
    napi_value shown = 0;
    hoa_napi_set_fn(env, exports, "checkAppUpdate", UpdateCheck);
    hoa_napi_set_fn(env, exports, "showUpdateDialog", ReturnZeroAsync);

    napi_create_object(env, &available);
    hoa_napi_set_int(env, available, "LATER_VERSION_NOT_EXIST", 0);
    hoa_napi_set_int(env, available, "LATER_VERSION_EXIST", 1);
    napi_set_named_property(env, exports, "UpdateAvailableCode", available);

    napi_create_object(env, &shown);
    hoa_napi_set_int(env, shown, "SHOW_DIALOG_SUCCESS", 0);
    hoa_napi_set_int(env, shown, "SHOW_DIALOG_FAILURE", 1);
    napi_set_named_property(env, exports, "ShowUpdateResultCode", shown);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("core.appgalleryservice.updateManager", UpdateInit)

#else
#error "Select one HOA_MOD_* platform stub"
#endif
