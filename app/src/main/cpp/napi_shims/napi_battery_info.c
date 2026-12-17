/*
 * @ohos.batteryInfo
 * Reads live battery telemetry from /sys/class/power_supply (or HOA_POWER_SUPPLY_DIR)
 * with safe defaults when sysfs is inaccessible, and implements stateful
 * battery config APIs plus all @ohos.batteryInfo enums.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#include <ctype.h>
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

typedef struct {
    int32_t soc;
    int32_t charging_status;
    int32_t health_status;
    int32_t plugged_type;
    int32_t voltage_uv;
    int32_t temp_deci_c;
    int32_t present;
    int32_t capacity_level;
    int32_t remaining_charge_time_ms;
    int32_t total_energy_mah;
    int32_t now_current_ma;
    int32_t remaining_energy_mah;
    char technology[64];
} HoaBatterySnapshot;

enum {
    BATTERY_CHARGE_NONE = 0,
    BATTERY_CHARGE_ENABLE = 1,
    BATTERY_CHARGE_DISABLE = 2,
    BATTERY_CHARGE_FULL = 3,
};

enum {
    BATTERY_HEALTH_UNKNOWN = 0,
    BATTERY_HEALTH_GOOD = 1,
    BATTERY_HEALTH_OVERHEAT = 2,
    BATTERY_HEALTH_OVERVOLTAGE = 3,
    BATTERY_HEALTH_COLD = 4,
    BATTERY_HEALTH_DEAD = 5,
};

enum {
    BATTERY_PLUGGED_NONE = 0,
    BATTERY_PLUGGED_AC = 1,
    BATTERY_PLUGGED_USB = 2,
    BATTERY_PLUGGED_WIRELESS = 3,
};

enum {
    CAPACITY_LEVEL_NONE = 0,
    CAPACITY_LEVEL_FULL = 1,
    CAPACITY_LEVEL_HIGH = 2,
    CAPACITY_LEVEL_NORMAL = 3,
    CAPACITY_LEVEL_LOW = 4,
    CAPACITY_LEVEL_WARNING = 5,
    CAPACITY_LEVEL_CRITICAL = 6,
    CAPACITY_LEVEL_SHUTDOWN = 7,
};

static int read_sysfs_str(const char *dir, const char *name, char *out, size_t out_sz)
{
    char path[512];
    FILE *fp;
    size_t n;
    snprintf(path, sizeof(path), "%s/%s", dir, name);
    fp = fopen(path, "r");
    if (!fp) {
        return 0;
    }
    if (!fgets(out, (int)out_sz, fp)) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r' || isspace((unsigned char)out[n - 1]))) {
        out[--n] = '\0';
    }
    return n > 0;
}

static int read_sysfs_i64(const char *dir, const char *name, int64_t *out)
{
    char buf[64];
    char *end = NULL;
    if (!read_sysfs_str(dir, name, buf, sizeof(buf))) {
        return 0;
    }
    long long v = strtoll(buf, &end, 10);
    if (end == buf) {
        return 0;
    }
    *out = (int64_t)v;
    return 1;
}

static int32_t map_capacity_level(int32_t soc)
{
    if (soc < 0) return CAPACITY_LEVEL_NONE;
    if (soc >= 100) return CAPACITY_LEVEL_FULL;
    if (soc >= 80) return CAPACITY_LEVEL_HIGH;
    if (soc >= 20) return CAPACITY_LEVEL_NORMAL;
    if (soc >= 10) return CAPACITY_LEVEL_LOW;
    if (soc >= 5) return CAPACITY_LEVEL_WARNING;
    if (soc >= 2) return CAPACITY_LEVEL_CRITICAL;
    return CAPACITY_LEVEL_SHUTDOWN;
}

static void read_battery_snapshot(HoaBatterySnapshot *out)
{
    const char *root = getenv("HOA_POWER_SUPPLY_DIR");
    DIR *dir;
    struct dirent *ent;
    int found_battery = 0;

    if (!root || root[0] == '\0') {
        root = "/sys/class/power_supply";
    }

    memset(out, 0, sizeof(*out));
    out->soc = 85;
    out->charging_status = BATTERY_CHARGE_DISABLE;
    out->health_status = BATTERY_HEALTH_GOOD;
    out->plugged_type = BATTERY_PLUGGED_NONE;
    out->voltage_uv = 4000000;
    out->temp_deci_c = 250;
    out->present = 1;
    out->capacity_level = CAPACITY_LEVEL_HIGH;
    out->remaining_charge_time_ms = -1;
    out->total_energy_mah = 4000;
    out->now_current_ma = 0;
    out->remaining_energy_mah = 3400;
    snprintf(out->technology, sizeof(out->technology), "Li-poly");

    dir = opendir(root);
    if (!dir) {
        return;
    }

    while ((ent = readdir(dir)) != NULL) {
        char entry_dir[512];
        char type_buf[64];
        if (ent->d_name[0] == '.') {
            continue;
        }
        snprintf(entry_dir, sizeof(entry_dir), "%s/%s", root, ent->d_name);
        if (!read_sysfs_str(entry_dir, "type", type_buf, sizeof(type_buf))) {
            continue;
        }
        if (strcmp(type_buf, "Battery") == 0 && !found_battery) {
            char str_buf[64];
            int64_t val = 0;
            found_battery = 1;
            if (read_sysfs_i64(entry_dir, "capacity", &val)) {
                if (val < 0) val = 0;
                if (val > 100) val = 100;
                out->soc = (int32_t)val;
            }
            if (read_sysfs_str(entry_dir, "status", str_buf, sizeof(str_buf))) {
                if (strcmp(str_buf, "Charging") == 0) out->charging_status = BATTERY_CHARGE_ENABLE;
                else if (strcmp(str_buf, "Full") == 0) out->charging_status = BATTERY_CHARGE_FULL;
                else if (strcmp(str_buf, "Discharging") == 0 || strcmp(str_buf, "Not charging") == 0)
                    out->charging_status = BATTERY_CHARGE_DISABLE;
                else out->charging_status = BATTERY_CHARGE_NONE;
            }
            if (read_sysfs_str(entry_dir, "health", str_buf, sizeof(str_buf))) {
                if (strcmp(str_buf, "Good") == 0) out->health_status = BATTERY_HEALTH_GOOD;
                else if (strcmp(str_buf, "Overheat") == 0) out->health_status = BATTERY_HEALTH_OVERHEAT;
                else if (strcmp(str_buf, "Over voltage") == 0) out->health_status = BATTERY_HEALTH_OVERVOLTAGE;
                else if (strcmp(str_buf, "Cold") == 0) out->health_status = BATTERY_HEALTH_COLD;
                else if (strcmp(str_buf, "Dead") == 0) out->health_status = BATTERY_HEALTH_DEAD;
                else out->health_status = BATTERY_HEALTH_UNKNOWN;
            }
            if (read_sysfs_i64(entry_dir, "voltage_now", &val)) out->voltage_uv = (int32_t)val;
            if (read_sysfs_i64(entry_dir, "temp", &val)) out->temp_deci_c = (int32_t)val;
            if (read_sysfs_i64(entry_dir, "present", &val)) out->present = (val != 0) ? 1 : 0;
            if (read_sysfs_i64(entry_dir, "current_now", &val)) out->now_current_ma = (int32_t)(val / 1000);
            if (read_sysfs_i64(entry_dir, "charge_full", &val) || read_sysfs_i64(entry_dir, "charge_full_design", &val)) {
                out->total_energy_mah = (int32_t)(val / 1000);
            }
            if (read_sysfs_i64(entry_dir, "charge_now", &val)) {
                out->remaining_energy_mah = (int32_t)(val / 1000);
            } else {
                out->remaining_energy_mah = (out->total_energy_mah * out->soc) / 100;
            }
            if (read_sysfs_i64(entry_dir, "time_to_full_now", &val) && val >= 0) {
                out->remaining_charge_time_ms = (int32_t)(val * 1000);
            }
            if (read_sysfs_str(entry_dir, "technology", str_buf, sizeof(str_buf))) {
                snprintf(out->technology, sizeof(out->technology), "%s", str_buf);
            }
            out->capacity_level = map_capacity_level(out->soc);
        } else {
            int64_t online = 0;
            if (read_sysfs_i64(entry_dir, "online", &online) && online == 1) {
                if (strncmp(type_buf, "USB", 3) == 0) {
                    out->plugged_type = BATTERY_PLUGGED_USB;
                } else if (strcmp(type_buf, "Mains") == 0 || strcmp(type_buf, "AC") == 0) {
                    out->plugged_type = BATTERY_PLUGGED_AC;
                } else if (strcmp(type_buf, "Wireless") == 0) {
                    out->plugged_type = BATTERY_PLUGGED_WIRELESS;
                }
            }
        }
    }
    closedir(dir);
}

#define MAX_BATTERY_CONFIGS 32
typedef struct {
    char key[64];
    char val[128];
} HoaBatteryConfigEntry;

static pthread_mutex_t g_cfg_mu = PTHREAD_MUTEX_INITIALIZER;
static HoaBatteryConfigEntry g_cfg[MAX_BATTERY_CONFIGS];
static size_t g_cfg_count = 0;

// Battery snapshot TTL cache.
//
// Each batteryInfo.* getter used to re-scan /sys/class/power_supply
// (opendir + ~10 open/read/close) on every property read — a JS screen
// reading several properties paid ~50 syscalls on the UI thread.  Battery
// state changes slowly, so a short TTL cache is plenty.
#define BATTERY_SNAPSHOT_TTL_MS 500

static pthread_mutex_t g_snap_mu = PTHREAD_MUTEX_INITIALIZER;
static HoaBatterySnapshot g_snap_cache;
static int64_t g_snap_cached_at_ms = 0;
static int g_snap_valid = 0;

static int64_t now_monotonic_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
}

static void get_battery_snapshot(HoaBatterySnapshot *out)
{
    int64_t now = now_monotonic_ms();
    pthread_mutex_lock(&g_snap_mu);
    if (g_snap_valid && now - g_snap_cached_at_ms < BATTERY_SNAPSHOT_TTL_MS) {
        *out = g_snap_cache;
        pthread_mutex_unlock(&g_snap_mu);
        return;
    }
    read_battery_snapshot(&g_snap_cache);
    g_snap_cached_at_ms = now;
    g_snap_valid = 1;
    *out = g_snap_cache;
    pthread_mutex_unlock(&g_snap_mu);
}

static napi_value GetBatteryIntProp(napi_env env, napi_callback_info info)
{
    void *data = NULL;
    HoaBatterySnapshot snap;
    napi_value res = NULL;
    int32_t field = 0;
    napi_get_cb_info(env, info, NULL, NULL, NULL, &data);
    field = (int32_t)(intptr_t)data;
    get_battery_snapshot(&snap);
    switch (field) {
        case 0: napi_create_int32(env, snap.soc, &res); break;
        case 1: napi_create_int32(env, snap.charging_status, &res); break;
        case 2: napi_create_int32(env, snap.health_status, &res); break;
        case 3: napi_create_int32(env, snap.plugged_type, &res); break;
        case 4: napi_create_int32(env, snap.voltage_uv, &res); break;
        case 5: napi_create_int32(env, snap.temp_deci_c, &res); break;
        case 6: napi_get_boolean(env, snap.present, &res); break;
        case 7: napi_create_int32(env, snap.capacity_level, &res); break;
        case 8: napi_create_int32(env, snap.remaining_charge_time_ms, &res); break;
        case 9: napi_create_int32(env, snap.total_energy_mah, &res); break;
        case 10: napi_create_int32(env, snap.now_current_ma, &res); break;
        case 11: napi_create_int32(env, snap.remaining_energy_mah, &res); break;
        case 12: napi_create_string_utf8(env, snap.technology, HOA_NAPI_AUTO_LENGTH, &res); break;
        default: napi_get_undefined(env, &res); break;
    }
    return res;
}

static napi_value SetBatteryConfig(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    char key[64];
    char val[128];
    napi_value res = NULL;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 2 || !hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL) ||
        !hoa_napi_get_str(env, argv[1], val, sizeof(val), NULL) || key[0] == '\0') {
        napi_throw_business_error(env, 401, "Parameter error: sceneName and sceneValue must be strings");
        napi_create_int32(env, -1, &res);
        return res;
    }
    pthread_mutex_lock(&g_cfg_mu);
    int updated = 0;
    for (size_t i = 0; i < g_cfg_count; i++) {
        if (strcmp(g_cfg[i].key, key) == 0) {
            snprintf(g_cfg[i].val, sizeof(g_cfg[i].val), "%s", val);
            updated = 1;
            break;
        }
    }
    if (!updated && g_cfg_count < MAX_BATTERY_CONFIGS) {
        snprintf(g_cfg[g_cfg_count].key, sizeof(g_cfg[g_cfg_count].key), "%s", key);
        snprintf(g_cfg[g_cfg_count].val, sizeof(g_cfg[g_cfg_count].val), "%s", val);
        g_cfg_count++;
        updated = 1;
    }
    pthread_mutex_unlock(&g_cfg_mu);
    napi_create_int32(env, updated ? 0 : -1, &res);
    return res;
}

static napi_value GetBatteryConfig(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    char key[64];
    char val[128] = "";
    napi_value res = NULL;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL)) {
        napi_throw_business_error(env, 401, "Parameter error: sceneName must be a string");
        napi_create_string_utf8(env, "", HOA_NAPI_AUTO_LENGTH, &res);
        return res;
    }
    pthread_mutex_lock(&g_cfg_mu);
    for (size_t i = 0; i < g_cfg_count; i++) {
        if (strcmp(g_cfg[i].key, key) == 0) {
            snprintf(val, sizeof(val), "%s", g_cfg[i].val);
            break;
        }
    }
    pthread_mutex_unlock(&g_cfg_mu);
    napi_create_string_utf8(env, val, HOA_NAPI_AUTO_LENGTH, &res);
    return res;
}

static napi_value IsBatteryConfigSupported(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    char key[64];
    napi_value res = NULL;
    int supported = 0;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 1 || !hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL)) {
        napi_throw_business_error(env, 401, "Parameter error: sceneName must be a string");
        napi_get_boolean(env, 0, &res);
        return res;
    }
    pthread_mutex_lock(&g_cfg_mu);
    for (size_t i = 0; i < g_cfg_count; i++) {
        if (strcmp(g_cfg[i].key, key) == 0) {
            supported = 1;
            break;
        }
    }
    pthread_mutex_unlock(&g_cfg_mu);
    napi_get_boolean(env, supported, &res);
    return res;
}

static napi_value BatteryModuleInit(napi_env env, napi_value exports)
{
    napi_value charge = 0;
    napi_value health = 0;
    napi_value plugged = 0;
    napi_value level = 0;
    napi_value common_keys = 0;

    static const struct {
        const char *name;
        intptr_t field_id;
    } prop_defs[] = {
        {"batterySOC", 0},
        {"chargingStatus", 1},
        {"healthStatus", 2},
        {"pluggedType", 3},
        {"voltage", 4},
        {"batteryTemperature", 5},
        {"isBatteryPresent", 6},
        {"batteryCapacityLevel", 7},
        {"estimatedRemainingChargeTime", 8},
        {"totalEnergy", 9},
        {"nowCurrent", 10},
        {"remainingEnergy", 11},
        {"technology", 12},
    };
    napi_property_descriptor descs[13];
    memset(descs, 0, sizeof(descs));
    for (size_t i = 0; i < sizeof(prop_defs) / sizeof(prop_defs[0]); i++) {
        descs[i].utf8name = prop_defs[i].name;
        descs[i].getter = GetBatteryIntProp;
        descs[i].attributes = napi_enumerable;
        descs[i].data = (void *)prop_defs[i].field_id;
    }
    napi_define_properties(env, exports, sizeof(prop_defs) / sizeof(prop_defs[0]), descs);

    hoa_napi_set_fn(env, exports, "setBatteryConfig", SetBatteryConfig);
    hoa_napi_set_fn(env, exports, "getBatteryConfig", GetBatteryConfig);
    hoa_napi_set_fn(env, exports, "isBatteryConfigSupported", IsBatteryConfigSupported);

    napi_create_object(env, &charge);
    hoa_napi_set_int(env, charge, "NONE", BATTERY_CHARGE_NONE);
    hoa_napi_set_int(env, charge, "ENABLE", BATTERY_CHARGE_ENABLE);
    hoa_napi_set_int(env, charge, "DISABLE", BATTERY_CHARGE_DISABLE);
    hoa_napi_set_int(env, charge, "FULL", BATTERY_CHARGE_FULL);
    napi_set_named_property(env, exports, "BatteryChargeState", charge);

    napi_create_object(env, &health);
    hoa_napi_set_int(env, health, "UNKNOWN", BATTERY_HEALTH_UNKNOWN);
    hoa_napi_set_int(env, health, "GOOD", BATTERY_HEALTH_GOOD);
    hoa_napi_set_int(env, health, "OVERHEAT", BATTERY_HEALTH_OVERHEAT);
    hoa_napi_set_int(env, health, "OVERVOLTAGE", BATTERY_HEALTH_OVERVOLTAGE);
    hoa_napi_set_int(env, health, "COLD", BATTERY_HEALTH_COLD);
    hoa_napi_set_int(env, health, "DEAD", BATTERY_HEALTH_DEAD);
    napi_set_named_property(env, exports, "BatteryHealthState", health);

    napi_create_object(env, &plugged);
    hoa_napi_set_int(env, plugged, "NONE", BATTERY_PLUGGED_NONE);
    hoa_napi_set_int(env, plugged, "AC", BATTERY_PLUGGED_AC);
    hoa_napi_set_int(env, plugged, "USB", BATTERY_PLUGGED_USB);
    hoa_napi_set_int(env, plugged, "WIRELESS", BATTERY_PLUGGED_WIRELESS);
    napi_set_named_property(env, exports, "BatteryPluggedType", plugged);

    napi_create_object(env, &level);
    hoa_napi_set_int(env, level, "LEVEL_NONE", CAPACITY_LEVEL_NONE);
    hoa_napi_set_int(env, level, "LEVEL_FULL", CAPACITY_LEVEL_FULL);
    hoa_napi_set_int(env, level, "LEVEL_HIGH", CAPACITY_LEVEL_HIGH);
    hoa_napi_set_int(env, level, "LEVEL_NORMAL", CAPACITY_LEVEL_NORMAL);
    hoa_napi_set_int(env, level, "LEVEL_LOW", CAPACITY_LEVEL_LOW);
    hoa_napi_set_int(env, level, "LEVEL_WARNING", CAPACITY_LEVEL_WARNING);
    hoa_napi_set_int(env, level, "LEVEL_CRITICAL", CAPACITY_LEVEL_CRITICAL);
    hoa_napi_set_int(env, level, "LEVEL_SHUTDOWN", CAPACITY_LEVEL_SHUTDOWN);
    napi_set_named_property(env, exports, "BatteryCapacityLevel", level);

    napi_create_object(env, &common_keys);
    hoa_napi_set_str(env, common_keys, "EXTRA_SOC", "soc");
    hoa_napi_set_str(env, common_keys, "EXTRA_CHARGE_STATE", "chargeState");
    hoa_napi_set_str(env, common_keys, "EXTRA_HEALTH_STATE", "healthState");
    hoa_napi_set_str(env, common_keys, "EXTRA_PLUGGED_TYPE", "pluggedType");
    hoa_napi_set_str(env, common_keys, "EXTRA_VOLTAGE", "voltage");
    hoa_napi_set_str(env, common_keys, "EXTRA_TECHNOLOGY", "technology");
    hoa_napi_set_str(env, common_keys, "EXTRA_TEMPERATURE", "temperature");
    hoa_napi_set_str(env, common_keys, "EXTRA_PRESENT", "present");
    hoa_napi_set_str(env, common_keys, "EXTRA_CAPACITY_LEVEL", "capacityLevel");
    napi_set_named_property(env, exports, "CommonEventBatteryChangedKey", common_keys);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("batteryInfo", BatteryModuleInit)
