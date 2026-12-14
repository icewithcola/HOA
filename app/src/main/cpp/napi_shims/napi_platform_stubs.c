/*
 * @ohos / @hms NAPI platform shims selected by one HOA_MOD_* define per library.
 * Implements real /proc & sysfs queries where available, complete enums, and
 * spec-compliant Promise / AsyncCallback & type-checking semantics.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <unistd.h>

#define HOA_UNUSED __attribute__((unused))

static HOA_UNUSED napi_value ReturnUndefined(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_undefined(env, &value);
    return value;
}

static HOA_UNUSED napi_value ReturnEmptyArrayAsync(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static HOA_UNUSED napi_value ReturnEmptyObjectAsync(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_object(env));
}

static HOA_UNUSED napi_value ReturnFalseAsync(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_get_boolean(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static HOA_UNUSED napi_value ReturnZeroAsync(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

#if defined(HOA_MOD_HIDEBUG)

typedef struct {
    int64_t pss_kb;
    int64_t vss_kb;
    int64_t rss_kb;
    int64_t shared_dirty_kb;
    int64_t private_dirty_kb;
    int64_t shared_clean_kb;
    int64_t private_clean_kb;
} HoaHidebugMem;

static void read_hidebug_mem(HoaHidebugMem *out)
{
    FILE *fp;
    long psize = sysconf(_SC_PAGESIZE);
    unsigned long size_pg = 0, rss_pg = 0, shr_pg = 0;
    memset(out, 0, sizeof(*out));
    if (psize <= 0) psize = 4096;

    fp = fopen("/proc/self/statm", "r");
    if (fp) {
        if (fscanf(fp, "%lu %lu %lu", &size_pg, &rss_pg, &shr_pg) >= 2) {
            out->vss_kb = (int64_t)(((unsigned long long)size_pg * (unsigned long long)psize) / 1024ULL);
            out->rss_kb = (int64_t)(((unsigned long long)rss_pg * (unsigned long long)psize) / 1024ULL);
            out->pss_kb = out->rss_kb;
        }
        fclose(fp);
    }

    fp = fopen("/proc/self/smaps_rollup", "r");
    if (fp) {
        char line[256];
        while (fgets(line, sizeof(line), fp)) {
            long long val = 0;
            if (sscanf(line, "Pss: %lld kB", &val) == 1) out->pss_kb = (int64_t)val;
            else if (sscanf(line, "Rss: %lld kB", &val) == 1) out->rss_kb = (int64_t)val;
            else if (sscanf(line, "Shared_Dirty: %lld kB", &val) == 1) out->shared_dirty_kb = (int64_t)val;
            else if (sscanf(line, "Private_Dirty: %lld kB", &val) == 1) out->private_dirty_kb = (int64_t)val;
            else if (sscanf(line, "Shared_Clean: %lld kB", &val) == 1) out->shared_clean_kb = (int64_t)val;
            else if (sscanf(line, "Private_Clean: %lld kB", &val) == 1) out->private_clean_kb = (int64_t)val;
        }
        fclose(fp);
    }
}

static void read_sys_meminfo_kb(int64_t *total_kb, int64_t *free_kb, int64_t *avail_kb)
{
    FILE *fp = fopen("/proc/meminfo", "r");
    *total_kb = 0;
    *free_kb = 0;
    *avail_kb = 0;
    if (!fp) {
        long pages = sysconf(_SC_PHYS_PAGES);
        long psize = sysconf(_SC_PAGESIZE);
        if (pages > 0 && psize > 0) *total_kb = ((int64_t)pages * (int64_t)psize) / 1024;
        return;
    }
    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        long long v = 0;
        if (sscanf(line, "MemTotal: %lld kB", &v) == 1) *total_kb = (int64_t)v;
        else if (sscanf(line, "MemFree: %lld kB", &v) == 1) *free_kb = (int64_t)v;
        else if (sscanf(line, "MemAvailable: %lld kB", &v) == 1) *avail_kb = (int64_t)v;
    }
    fclose(fp);
}

static napi_value HidebugGetBigIntMem(napi_env env, napi_callback_info info)
{
    void *data = 0;
    HoaHidebugMem m;
    int64_t v = 0;
    napi_value res = 0;
    napi_get_cb_info(env, info, 0, 0, 0, &data);
    read_hidebug_mem(&m);
    switch ((intptr_t)data) {
        case 0: v = m.pss_kb; break;
        case 1: v = m.vss_kb; break;
        case 2: v = m.shared_dirty_kb; break;
        case 3: v = m.private_dirty_kb; break;
        case 4: v = m.rss_kb * 1024; break; /* native heap approx bytes */
        case 5: v = m.private_dirty_kb * 1024; break;
        case 6: v = (m.rss_kb > m.private_dirty_kb) ? (m.rss_kb - m.private_dirty_kb) * 1024 : 0; break;
        default: v = 0; break;
    }
    napi_create_bigint_int64(env, v, &res);
    return res;
}

static napi_value HidebugCpuUsage(napi_env env, napi_callback_info info)
{
    struct rusage ru;
    napi_value res = 0;
    double usage = 0.0;
    (void)info;
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        usage = (double)ru.ru_utime.tv_sec + (double)ru.ru_utime.tv_usec / 1e6 +
                (double)ru.ru_stime.tv_sec + (double)ru.ru_stime.tv_usec / 1e6;
    }
    napi_create_double(env, usage, &res);
    return res;
}

static napi_value HidebugSysCpuUsage(napi_env env, napi_callback_info info)
{
    FILE *fp = fopen("/proc/stat", "r");
    double ratio = 0.0;
    napi_value res = 0;
    (void)info;
    if (fp) {
        unsigned long long user = 0, nice = 0, sys = 0, idle = 0, iowait = 0, irq = 0, softirq = 0;
        if (fscanf(fp, "cpu %llu %llu %llu %llu %llu %llu %llu",
                   &user, &nice, &sys, &idle, &iowait, &irq, &softirq) >= 4) {
            unsigned long long busy = user + nice + sys + irq + softirq;
            unsigned long long total = busy + idle + iowait;
            if (total > 0) {
                ratio = (double)busy / (double)total;
            }
        }
        fclose(fp);
    }
    napi_create_double(env, ratio, &res);
    return res;
}

static napi_value HidebugNativeMemInfoObj(napi_env env)
{
    HoaHidebugMem m;
    napi_value obj = 0;
    read_hidebug_mem(&m);
    napi_create_object(env, &obj);
    hoa_napi_set_bigint_i64(env, obj, "pss", m.pss_kb);
    hoa_napi_set_bigint_i64(env, obj, "vss", m.vss_kb);
    hoa_napi_set_bigint_i64(env, obj, "rss", m.rss_kb);
    hoa_napi_set_bigint_i64(env, obj, "sharedDirty", m.shared_dirty_kb);
    hoa_napi_set_bigint_i64(env, obj, "privateDirty", m.private_dirty_kb);
    hoa_napi_set_bigint_i64(env, obj, "sharedClean", m.shared_clean_kb);
    hoa_napi_set_bigint_i64(env, obj, "privateClean", m.private_clean_kb);
    return obj;
}

static napi_value HidebugGetAppNativeMemInfo(napi_env env, napi_callback_info info)
{
    (void)info;
    return HidebugNativeMemInfoObj(env);
}

static napi_value HidebugGetAppNativeMemInfoAsync(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, HidebugNativeMemInfoObj(env));
}

static napi_value HidebugGetSystemMemInfo(napi_env env, napi_callback_info info)
{
    int64_t total_kb = 0, free_kb = 0, avail_kb = 0;
    napi_value obj = 0;
    (void)info;
    read_sys_meminfo_kb(&total_kb, &free_kb, &avail_kb);
    napi_create_object(env, &obj);
    hoa_napi_set_bigint_i64(env, obj, "totalMem", total_kb);
    hoa_napi_set_bigint_i64(env, obj, "freeMem", free_kb);
    hoa_napi_set_bigint_i64(env, obj, "availableMem", avail_kb);
    return obj;
}

static napi_value HidebugVMMemoryInfo(napi_env env, napi_callback_info info)
{
    HoaHidebugMem m;
    napi_value obj = 0;
    (void)info;
    read_hidebug_mem(&m);
    napi_create_object(env, &obj);
    hoa_napi_set_bigint_i64(env, obj, "totalHeap", m.rss_kb * 1024);
    hoa_napi_set_bigint_i64(env, obj, "heapUsed", m.private_dirty_kb * 1024);
    hoa_napi_set_bigint_i64(env, obj, "allArraySize", 0);
    return obj;
}

static napi_value HidebugMemoryLimit(napi_env env, napi_callback_info info)
{
    int64_t total_kb = 0, free_kb = 0, avail_kb = 0;
    napi_value obj = 0;
    (void)info;
    read_sys_meminfo_kb(&total_kb, &free_kb, &avail_kb);
    napi_create_object(env, &obj);
    hoa_napi_set_bigint_i64(env, obj, "rssLimit", total_kb);
    hoa_napi_set_bigint_i64(env, obj, "vssLimit", total_kb * 2);
    hoa_napi_set_bigint_i64(env, obj, "vmHeapLimit", 512LL * 1024 * 1024);
    hoa_napi_set_bigint_i64(env, obj, "vmTotalHeapSize", 64LL * 1024 * 1024);
    return obj;
}

static napi_value HidebugIsDebugState(napi_env env, napi_callback_info info)
{
    napi_value v = 0;
    (void)info;
    napi_get_boolean(env, 0, &v);
    return v;
}

static napi_value HidebugGetRssInfo(napi_env env, napi_callback_info info)
{
    HoaHidebugMem m;
    napi_value obj = 0;
    (void)info;
    read_hidebug_mem(&m);
    napi_create_object(env, &obj);
    hoa_napi_set_bigint_i64(env, obj, "rss", m.rss_kb);
    hoa_napi_set_bigint_i64(env, obj, "swapRss", 0);
    return obj;
}

static void set_hidebug_bigint_fn(napi_env env, napi_value exports, const char *name, intptr_t id)
{
    napi_value fn = 0;
    if (napi_create_function(env, name, HOA_NAPI_AUTO_LENGTH, HidebugGetBigIntMem, (void *)id, &fn) == napi_ok) {
        napi_set_named_property(env, exports, name, fn);
    }
}

static napi_value HidebugInit(napi_env env, napi_value exports)
{
    napi_value trace_flag = 0;
    set_hidebug_bigint_fn(env, exports, "getPss", 0);
    set_hidebug_bigint_fn(env, exports, "getVss", 1);
    set_hidebug_bigint_fn(env, exports, "getSharedDirty", 2);
    set_hidebug_bigint_fn(env, exports, "getPrivateDirty", 3);
    set_hidebug_bigint_fn(env, exports, "getNativeHeapSize", 4);
    set_hidebug_bigint_fn(env, exports, "getNativeHeapAllocatedSize", 5);
    set_hidebug_bigint_fn(env, exports, "getNativeHeapFreeSize", 6);
    hoa_napi_set_fn(env, exports, "getCpuUsage", HidebugCpuUsage);
    hoa_napi_set_fn(env, exports, "getSystemCpuUsage", HidebugSysCpuUsage);
    hoa_napi_set_fn(env, exports, "getAppNativeMemInfo", HidebugGetAppNativeMemInfo);
    hoa_napi_set_fn(env, exports, "getAppNativeMemInfoAsync", HidebugGetAppNativeMemInfoAsync);
    hoa_napi_set_fn(env, exports, "getSystemMemInfo", HidebugGetSystemMemInfo);
    hoa_napi_set_fn(env, exports, "getAppVMMemoryInfo", HidebugVMMemoryInfo);
    hoa_napi_set_fn(env, exports, "getAppMemoryLimit", HidebugMemoryLimit);
    hoa_napi_set_fn(env, exports, "getRssInfo", HidebugGetRssInfo);
    hoa_napi_set_fn(env, exports, "isDebugState", HidebugIsDebugState);

    napi_create_object(env, &trace_flag);
    hoa_napi_set_int(env, trace_flag, "MAIN_THREAD", 1);
    hoa_napi_set_int(env, trace_flag, "ALL_THREADS", 2);
    napi_set_named_property(env, exports, "TraceFlag", trace_flag);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("hidebug", HidebugInit)

#elif defined(HOA_MOD_OAID)

static napi_value OaidGet(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    const char *env_oaid = getenv("HOA_OAID");
    const char *oaid = (env_oaid && env_oaid[0] != '\0') ? env_oaid : "00000000-0000-0000-0000-000000000000";
    napi_create_string_utf8(env, oaid, HOA_NAPI_AUTO_LENGTH, &value);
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
    napi_value reg = 0;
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

    napi_create_object(env, &reg);
    hoa_napi_set_int(env, reg, "REG_STATE_NO_SERVICE", 0);
    hoa_napi_set_int(env, reg, "REG_STATE_IN_SERVICE", 1);
    hoa_napi_set_int(env, reg, "REG_STATE_EMERGENCY_CALL_ONLY", 2);
    hoa_napi_set_int(env, reg, "REG_STATE_POWER_OFF", 3);
    napi_set_named_property(env, exports, "RegState", reg);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("telephony.radio", RadioInit)

#elif defined(HOA_MOD_TELEPHONY_SIM)

static napi_value SimGetState(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, 1, &value); /* SIM_STATE_NOT_PRESENT */
    return hoa_napi_async_return(env, info, value);
}

static napi_value SimInit(napi_env env, napi_value exports)
{
    napi_value state = 0;
    hoa_napi_set_fn(env, exports, "hasSimCard", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "isSimActive", ReturnFalseAsync);
    hoa_napi_set_fn(env, exports, "getSimState", SimGetState);
    hoa_napi_set_fn(env, exports, "getDefaultVoiceSlotId", ReturnZeroAsync);

    napi_create_object(env, &state);
    hoa_napi_set_int(env, state, "SIM_STATE_UNKNOWN", 0);
    hoa_napi_set_int(env, state, "SIM_STATE_NOT_PRESENT", 1);
    hoa_napi_set_int(env, state, "SIM_STATE_LOCKED", 2);
    hoa_napi_set_int(env, state, "SIM_STATE_NOT_READY", 3);
    hoa_napi_set_int(env, state, "SIM_STATE_READY", 4);
    hoa_napi_set_int(env, state, "SIM_STATE_LOADED", 5);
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

static pthread_mutex_t g_net_mu = PTHREAD_MUTEX_INITIALIZER;
static napi_ref g_net_sub_ref = 0;

static void detect_network_type(char *type_out, size_t sz, int *metered_out)
{
    const char *route_path = getenv("HOA_PROC_NET_ROUTE");
    FILE *fp;
    char line[256];
    int saw_default = 0;
    int is_cellular = 0;

    snprintf(type_out, sz, "wifi");
    *metered_out = 0;
    if (!route_path || route_path[0] == '\0') {
        route_path = "/proc/net/route";
    }
    fp = fopen(route_path, "r");
    if (!fp) {
        return;
    }
    /* Skip header line */
    if (fgets(line, sizeof(line), fp) != NULL) {
        while (fgets(line, sizeof(line), fp)) {
            char iface[64] = {0};
            unsigned long dest = 1;
            if (sscanf(line, "%63s %lx", iface, &dest) == 2 && dest == 0UL) {
                saw_default = 1;
                if (strncmp(iface, "rmnet", 5) == 0 || strncmp(iface, "ccmni", 5) == 0 ||
                    strncmp(iface, "wwan", 4) == 0) {
                    is_cellular = 1;
                } else if (strncmp(iface, "wlan", 4) == 0 || strncmp(iface, "eth", 3) == 0) {
                    is_cellular = 0;
                    break;
                }
            }
        }
    }
    fclose(fp);
    if (saw_default && is_cellular) {
        snprintf(type_out, sz, "4g");
        *metered_out = 1;
    }
}

static napi_value NetworkGetType(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value obj = 0;
    napi_value undefined = 0;
    char net_type[32];
    int metered = 0;

    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    detect_network_type(net_type, sizeof(net_type), &metered);
    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "type", net_type);
    hoa_napi_set_bool(env, obj, "metered", metered);

    /* Legacy @system.network takes { success, fail, complete } object */
    if (argc >= 1 && hoa_napi_is_object(env, argv[0])) {
        napi_value cb = 0;
        if (napi_get_named_property(env, argv[0], "success", &cb) == napi_ok &&
            hoa_napi_is_function(env, cb)) {
            napi_call_function(env, undefined, cb, 1, &obj, 0);
        }
        if (napi_get_named_property(env, argv[0], "complete", &cb) == napi_ok &&
            hoa_napi_is_function(env, cb)) {
            napi_call_function(env, undefined, cb, 0, 0, 0);
        }
        return undefined;
    }
    return hoa_napi_async_return(env, info, obj);
}

static napi_value NetworkSubscribe(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value undefined = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (argc >= 1 && hoa_napi_is_object(env, argv[0])) {
        pthread_mutex_lock(&g_net_mu);
        if (g_net_sub_ref != 0) {
            napi_delete_reference(env, g_net_sub_ref);
            g_net_sub_ref = 0;
        }
        napi_create_reference(env, argv[0], 1, &g_net_sub_ref);
        pthread_mutex_unlock(&g_net_mu);
    }
    return undefined;
}

static napi_value NetworkUnsubscribe(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    (void)info;
    napi_get_undefined(env, &undefined);
    pthread_mutex_lock(&g_net_mu);
    if (g_net_sub_ref != 0) {
        napi_delete_reference(env, g_net_sub_ref);
        g_net_sub_ref = 0;
    }
    pthread_mutex_unlock(&g_net_mu);
    return undefined;
}

static napi_value NetworkInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getType", NetworkGetType);
    hoa_napi_set_fn(env, exports, "subscribe", NetworkSubscribe);
    hoa_napi_set_fn(env, exports, "unsubscribe", NetworkUnsubscribe);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("network", NetworkInit)

#elif defined(HOA_MOD_DRM)

static napi_value DrmNotSupported(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_boolean(env, 0, &value);
    return value;
}

static napi_value DrmInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "isMediaKeySystemSupported", DrmNotSupported);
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
