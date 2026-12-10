/*
 * @ohos.batteryInfo
 * Reports a present, healthy battery that is not charging.
 */
#include "hoa_napi_shim.h"

static napi_value BatteryModuleInit(napi_env env, napi_value exports)
{
    napi_value charge = 0;
    napi_value health = 0;
    napi_value plugged = 0;
    napi_value level = 0;

    hoa_napi_set_int(env, exports, "batterySOC", 85);
    hoa_napi_set_int(env, exports, "chargingStatus", 2);
    hoa_napi_set_int(env, exports, "healthStatus", 1);
    hoa_napi_set_int(env, exports, "pluggedType", 0);
    hoa_napi_set_int(env, exports, "voltage", 4000000);
    hoa_napi_set_str(env, exports, "technology", "Li-poly");
    hoa_napi_set_int(env, exports, "batteryTemperature", 250);
    hoa_napi_set_bool(env, exports, "isBatteryPresent", 1);
    hoa_napi_set_int(env, exports, "batteryCapacityLevel", 1);

    napi_create_object(env, &charge);
    hoa_napi_set_int(env, charge, "NONE", 0);
    hoa_napi_set_int(env, charge, "ENABLE", 1);
    hoa_napi_set_int(env, charge, "DISABLE", 2);
    hoa_napi_set_int(env, charge, "FULL", 3);
    napi_set_named_property(env, exports, "BatteryChargeState", charge);

    napi_create_object(env, &health);
    hoa_napi_set_int(env, health, "UNKNOWN", 0);
    hoa_napi_set_int(env, health, "GOOD", 1);
    hoa_napi_set_int(env, health, "OVERHEAT", 2);
    hoa_napi_set_int(env, health, "OVERVOLTAGE", 3);
    hoa_napi_set_int(env, health, "COLD", 4);
    hoa_napi_set_int(env, health, "DEAD", 5);
    napi_set_named_property(env, exports, "BatteryHealthState", health);

    napi_create_object(env, &plugged);
    hoa_napi_set_int(env, plugged, "NONE", 0);
    hoa_napi_set_int(env, plugged, "AC", 1);
    hoa_napi_set_int(env, plugged, "USB", 2);
    hoa_napi_set_int(env, plugged, "WIRELESS", 3);
    napi_set_named_property(env, exports, "BatteryPluggedType", plugged);

    napi_create_object(env, &level);
    hoa_napi_set_int(env, level, "LEVEL_NONE", 0);
    hoa_napi_set_int(env, level, "LEVEL_NORMAL", 1);
    hoa_napi_set_int(env, level, "LEVEL_HIGH", 2);
    hoa_napi_set_int(env, level, "LEVEL_FULL", 3);
    napi_set_named_property(env, exports, "BatteryCapacityLevel", level);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("batteryInfo", BatteryModuleInit)
