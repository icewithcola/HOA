/*
 * AbilityKit NAPI shims selected by one HOA_MOD_* define per shared library.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#define LOG_TAG "HOA-SCTX"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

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

static int32_t read_total_ram_mb(void)
{
    long pages = sysconf(_SC_PHYS_PAGES);
    long psize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && psize > 0) {
        long long mb = ((long long)pages * (long long)psize) / (1024LL * 1024LL);
        if (mb > 0 && mb < 0x7fffffffLL) {
            return (int32_t)mb;
        }
    }
    return 512;
}

static int32_t read_proc_rss_kb(int32_t pid)
{
    char path[64];
    FILE *fp;
    unsigned long size_pages = 0, rss_pages = 0;
    long psize = sysconf(_SC_PAGESIZE);
    if (psize <= 0) psize = 4096;
    if (pid <= 0) {
        snprintf(path, sizeof(path), "/proc/self/statm");
    } else {
        snprintf(path, sizeof(path), "/proc/%d/statm", pid);
    }
    fp = fopen(path, "r");
    if (!fp) {
        return 0;
    }
    if (fscanf(fp, "%lu %lu", &size_pages, &rss_pages) != 2) {
        fclose(fp);
        return 0;
    }
    fclose(fp);
    return (int32_t)(((unsigned long long)rss_pages * (unsigned long long)psize) / 1024ULL);
}

/*
 * On OHOS the callback path inside an app process reports its OWN bundle name
 * as `processName` (e.g. com.example.app).  Under HOA the process is
 * actually `app.hackeris.hoa:hapN`, so /proc/self/cmdline cannot be used
 * verbatim: HAP SDKs such as Qimei compare
 *   bundleManager.getBundleInfoForSelfSync().name === processName
 * (AppInfo.u6 in qimei 8.1.8) and abort the whole init when they differ.
 *
 * Resolve the active HAP bundle name from its module.json instead, falling
 * back to the Android process name only when no HAP slot is mapped.  The
 * bundle name contains no ':' or '/', so it is a safe processName value for
 * any SDK pattern-matching on the string.
 */
static int read_active_bundle_name(char *out, size_t out_sz)
{
    const char *base = "/data/user/0/app.hackeris.hoa/files/hap";
    char best_path[512] = "";
    time_t best_mtime = 0;
    DIR *d = opendir(base);
    if (!d) return 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s/module.json", base, ent->d_name);
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime >= best_mtime) {
            best_mtime = st.st_mtime;
            snprintf(best_path, sizeof(best_path), "%s", path);
        }
    }
    closedir(d);
    if (!best_path[0]) return 0;

    FILE *fp = fopen(best_path, "rb");
    if (!fp) return 0;
    char buf[65536];
    size_t n = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    if (n == 0) return 0;
    buf[n] = '\0';

    const char *key = "\"bundleName\"";
    const char *p = strstr(buf, key);
    if (!p) return 0;
    p += strlen(key);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '"') return 0;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_sz) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i > 0;
}

static void read_proc_name(char *out, size_t out_sz)
{
    char bundle[128] = "";
    if (read_active_bundle_name(bundle, sizeof(bundle))) {
        snprintf(out, out_sz, "%s", bundle);
        return;
    }
    FILE *fp = fopen("/proc/self/cmdline", "rb");
    snprintf(out, out_sz, "app.hackeris.hoa");
    if (!fp) {
        return;
    }
    size_t n = fread(out, 1, out_sz - 1, fp);
    fclose(fp);
    if (n > 0) {
        out[n] = '\0';
    }
}

static napi_value AppStabilityTest(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_get_boolean(env, 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AppRamConstrained(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    int32_t mb = read_total_ram_mb();
    napi_get_boolean(env, mb <= 2048 ? 1 : 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AppMemorySize(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    napi_create_int32(env, read_total_ram_mb(), &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AppProcessMemory(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    int32_t pid = 0;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_get_arg_i32(env, argv[0], &pid) || pid < 0) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: pid must be a non-negative integer");
    }
    napi_create_int32(env, read_proc_rss_kb(pid), &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value AppRunningProcesses(napi_env env, napi_callback_info info)
{
    napi_value arr = 0;
    napi_value proc = 0;
    napi_value bundles = 0;
    char proc_name[128];

    read_proc_name(proc_name, sizeof(proc_name));
    napi_create_array_with_length(env, 1, &arr);
    napi_create_object(env, &proc);
    hoa_napi_set_int(env, proc, "pid", (int32_t)getpid());
    hoa_napi_set_int(env, proc, "uid", (int32_t)getuid());
    hoa_napi_set_str(env, proc, "processName", proc_name);
    hoa_napi_set_int(env, proc, "state", 2); /* STATE_FOREGROUND */
    hoa_napi_set_int(env, proc, "bundleType", 0);
    hoa_napi_set_int(env, proc, "appCloneIndex", 0);
    bundles = hoa_napi_empty_array(env);
    napi_set_named_property(env, proc, "bundleNames", bundles);
    napi_set_element(env, arr, 0, proc);
    return hoa_napi_async_return(env, info, arr);
}

static napi_value AppManagerInit(napi_env env, napi_value exports)
{
    napi_value app_state = 0;
    napi_value process_state = 0;
    hoa_napi_set_fn(env, exports, "isRunningInStabilityTest", AppStabilityTest);
    hoa_napi_set_fn(env, exports, "isRamConstrainedDevice", AppRamConstrained);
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

extern napi_status napi_define_sendable_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value parent, napi_value *result);
extern napi_status napi_wrap_sendable(napi_env env, napi_value js_object,
    void *native_object, napi_finalize finalize_cb, void *finalize_hint);
extern napi_status napi_unwrap_sendable(napi_env env, napi_value js_object, void **result);

/* Converted contexts must be real sendable objects (ARKTS shared-memory type
 * checking rejects plain objects), but the original Context carries the real
 * methods consumers call right after convertTo*. So keep a reference to the
 * source context on the sendable wrapper via napi_wrap_sendable and hand the
 * original object back when converting the other way. */
static napi_ref g_sendable_ctx_ctor = NULL;

typedef struct {
    napi_ref src_ref;
} SendableCtxData;

static void SendableCtxFinalize(napi_env env, void *data, void *hint)
{
    (void)hint;
    SendableCtxData *d = (SendableCtxData *)data;
    if (d) {
        if (d->src_ref) napi_delete_reference(env, d->src_ref);
        free(d);
    }
}

static napi_value SendableCtxCtor(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    return js_this;
}

static napi_value SendableCtxNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value MakeSendableCtx(napi_env env, napi_value source)
{
    napi_value cons = NULL;
    if (!g_sendable_ctx_ctor ||
        napi_get_reference_value(env, g_sendable_ctx_ctor, &cons) != napi_ok || !cons) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        return undefined;
    }
    napi_value inst = NULL;
    if (napi_new_instance(env, cons, 0, NULL, &inst) != napi_ok || !inst) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        return undefined;
    }
    SendableCtxData *data = (SendableCtxData *)calloc(1, sizeof(*data));
    if (data && source) {
        napi_create_reference(env, source, 1, &data->src_ref);
    }
    if (data) {
        napi_wrap_sendable(env, inst, data, SendableCtxFinalize, NULL);
    }
    return inst;
}

/* @ohos:app.ability.sendableContextManager.convertFromContext */
static napi_value ConvertFromContext(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    return MakeSendableCtx(env, argc >= 1 ? argv[0] : NULL);
}

/* convertToContext / convertTo*: recover the original Context object. */
static napi_value ConvertBack(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc >= 1 && argv[0]) {
        void *data = NULL;
        if (napi_unwrap_sendable(env, argv[0], &data) == napi_ok && data) {
            SendableCtxData *d = (SendableCtxData *)data;
            napi_value src = NULL;
            if (d->src_ref &&
                napi_get_reference_value(env, d->src_ref, &src) == napi_ok && src) {
                return src;
            }
        }
        /* Not a wrapper we created: pass through so callers still get a value. */
        return argv[0];
    }
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SendableContextInit(napi_env env, napi_value exports)
{
    napi_property_descriptor methods[] = {
        { "on", NULL, SendableCtxNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "off", NULL, SendableCtxNoop, NULL, NULL, NULL, napi_default_method, NULL },
    };
    napi_value ctor = NULL;
    if (napi_define_sendable_class(env, "SendableContext", HOA_NAPI_AUTO_LENGTH, SendableCtxCtor,
            NULL, sizeof(methods) / sizeof(methods[0]), methods, NULL, &ctor) == napi_ok
            && ctor != NULL) {
        napi_create_reference(env, ctor, 1, &g_sendable_ctx_ctor);
    }

    hoa_napi_set_fn(env, exports, "convertFromContext", ConvertFromContext);
    hoa_napi_set_fn(env, exports, "convertToContext", ConvertBack);
    hoa_napi_set_fn(env, exports, "convertToUIAbilityContext", ConvertBack);
    hoa_napi_set_fn(env, exports, "convertToApplicationContext", ConvertBack);
    hoa_napi_set_fn(env, exports, "convertToAbilityStageContext", ConvertBack);
    hoa_napi_set_fn(env, exports, "setEventHubMultithreadingEnabled", SendableCtxNoop);
    napi_set_named_property(env, exports, "sendableContextManager", exports);
    napi_set_named_property(env, exports, "default", exports);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.sendableContextManager", SendableContextInit)

#elif defined(HOA_MOD_WANTAGENT)

typedef struct {
    int32_t operation_type;
    int32_t request_code;
    int32_t uid;
    int32_t canceled;
    int32_t is_local;
    char bundle_name[128];
    char ability_name[128];
    char action[128];
    char uri[256];
} HoaWantAgentState;

static void DestroyWantAgent(napi_env env, void *data, void *hint)
{
    (void)env;
    (void)hint;
    free(data);
}

static void extract_str_prop(napi_env env, napi_value obj, const char *key, char *out, size_t out_sz)
{
    napi_value prop = 0;
    if (!hoa_napi_is_object(env, obj)) {
        return;
    }
    if (napi_get_named_property(env, obj, key, &prop) == napi_ok) {
        hoa_napi_get_str(env, prop, out, out_sz, NULL);
    }
}

static HoaWantAgentState *agent_from_arg(napi_env env, napi_value val)
{
    HoaWantAgentState *st = 0;
    if (!hoa_napi_is_object(env, val)) {
        return 0;
    }
    if (napi_unwrap(env, val, (void **)&st) != napi_ok) {
        return 0;
    }
    return st;
}

static napi_value build_want_agent_obj(napi_env env, napi_value info_arg, int32_t is_local)
{
    HoaWantAgentState *st = (HoaWantAgentState *)calloc(1, sizeof(*st));
    napi_value obj = 0;
    napi_value wants = 0;
    napi_value first_want = 0;
    napi_value want_copy = 0;
    int is_arr = 0;
    uint32_t arr_len = 0;

    if (!st) {
        return hoa_napi_empty_object(env);
    }
    st->uid = (int32_t)getuid();
    st->is_local = is_local;
    st->operation_type = hoa_napi_get_i32(env, info_arg, "operationType", 1);
    st->request_code = hoa_napi_get_i32(env, info_arg, "requestCode", 0);

    if (napi_get_named_property(env, info_arg, "wants", &wants) == napi_ok &&
        napi_is_array(env, wants, &is_arr) == napi_ok && is_arr &&
        napi_get_array_length(env, wants, &arr_len) == napi_ok && arr_len > 0 &&
        napi_get_element(env, wants, 0, &first_want) == napi_ok) {
        extract_str_prop(env, first_want, "bundleName", st->bundle_name, sizeof(st->bundle_name));
        extract_str_prop(env, first_want, "abilityName", st->ability_name, sizeof(st->ability_name));
        extract_str_prop(env, first_want, "action", st->action, sizeof(st->action));
        extract_str_prop(env, first_want, "uri", st->uri, sizeof(st->uri));
    } else if (napi_get_named_property(env, info_arg, "want", &first_want) == napi_ok &&
               hoa_napi_is_object(env, first_want)) {
        extract_str_prop(env, first_want, "bundleName", st->bundle_name, sizeof(st->bundle_name));
        extract_str_prop(env, first_want, "abilityName", st->ability_name, sizeof(st->ability_name));
        extract_str_prop(env, first_want, "action", st->action, sizeof(st->action));
        extract_str_prop(env, first_want, "uri", st->uri, sizeof(st->uri));
    }

    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "bundleName", st->bundle_name);
    hoa_napi_set_int(env, obj, "uid", st->uid);
    hoa_napi_set_int(env, obj, "operationType", st->operation_type);
    napi_create_object(env, &want_copy);
    hoa_napi_set_str(env, want_copy, "bundleName", st->bundle_name);
    hoa_napi_set_str(env, want_copy, "abilityName", st->ability_name);
    hoa_napi_set_str(env, want_copy, "action", st->action);
    hoa_napi_set_str(env, want_copy, "uri", st->uri);
    napi_set_named_property(env, obj, "want", want_copy);
    napi_wrap(env, obj, st, DestroyWantAgent, 0, 0);
    return obj;
}

static napi_value WantAgentGet(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgentInfo object expected");
    }
    return hoa_napi_async_return(env, info, build_want_agent_obj(env, argv[0], 0));
}

static napi_value WantAgentCreateLocal(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        napi_throw_business_error(env, 401, "Parameter error: LocalWantAgentInfo object expected");
        return hoa_napi_empty_object(env);
    }
    return build_want_agent_obj(env, argv[0], 1);
}

static napi_value WantAgentIsLocal(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value val = 0;
    HoaWantAgentState *st;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    st = (argc >= 1) ? agent_from_arg(env, argv[0]) : 0;
    napi_get_boolean(env, (st && st->is_local) ? 1 : 0, &val);
    return val;
}

static napi_value WantAgentBundle(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    HoaWantAgentState *st;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent object expected");
    }
    st = agent_from_arg(env, argv[0]);
    napi_create_string_utf8(env, st ? st->bundle_name : "", HOA_NAPI_AUTO_LENGTH, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentUid(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    HoaWantAgentState *st;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent object expected");
    }
    st = agent_from_arg(env, argv[0]);
    napi_create_int32(env, st ? st->uid : (int32_t)getuid(), &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentGetWant(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    HoaWantAgentState *st;
    napi_value w = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent object expected");
    }
    st = agent_from_arg(env, argv[0]);
    napi_create_object(env, &w);
    if (st) {
        hoa_napi_set_str(env, w, "bundleName", st->bundle_name);
        hoa_napi_set_str(env, w, "abilityName", st->ability_name);
        hoa_napi_set_str(env, w, "action", st->action);
        hoa_napi_set_str(env, w, "uri", st->uri);
    }
    return hoa_napi_async_return(env, info, w);
}

static napi_value WantAgentGetOpType(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    HoaWantAgentState *st;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent object expected");
    }
    st = agent_from_arg(env, argv[0]);
    napi_create_int32(env, st ? st->operation_type : 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentCancel(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    HoaWantAgentState *st;
    napi_value undefined = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent object expected");
    }
    st = agent_from_arg(env, argv[0]);
    if (st) {
        st->canceled = 1;
    }
    napi_get_undefined(env, &undefined);
    return hoa_napi_async_return(env, info, undefined);
}

static napi_value WantAgentTrigger(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = {0, 0, 0};
    HoaWantAgentState *st;
    napi_value complete = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 2 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: WantAgent and TriggerInfo expected");
    }
    st = agent_from_arg(env, argv[0]);
    if (st && st->canceled) {
        return hoa_napi_async_error(env, info, 15100001, "WantAgent has been canceled");
    }
    napi_create_object(env, &complete);
    hoa_napi_set_int(env, complete, "resultCode", 0);
    return hoa_napi_async_return(env, info, complete);
}

static napi_value WantAgentEqual(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = {0, 0, 0};
    HoaWantAgentState *a, *b;
    int eq = 0;
    napi_value value = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc < 2 || !hoa_napi_is_object(env, argv[0]) || !hoa_napi_is_object(env, argv[1])) {
        return hoa_napi_async_error(env, info, 401, "Parameter error: two WantAgent objects expected");
    }
    a = agent_from_arg(env, argv[0]);
    b = agent_from_arg(env, argv[1]);
    if (a == b && a != 0) {
        eq = 1;
    } else if (a != 0 && b != 0) {
        eq = (a->operation_type == b->operation_type &&
              strcmp(a->bundle_name, b->bundle_name) == 0 &&
              strcmp(a->ability_name, b->ability_name) == 0 &&
              strcmp(a->action, b->action) == 0 &&
              strcmp(a->uri, b->uri) == 0);
    }
    napi_get_boolean(env, eq, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value WantAgentInit(napi_env env, napi_value exports)
{
    napi_value operation = 0;
    napi_value flags = 0;
    hoa_napi_set_fn(env, exports, "getWantAgent", WantAgentGet);
    hoa_napi_set_fn(env, exports, "createLocalWantAgent", WantAgentCreateLocal);
    hoa_napi_set_fn(env, exports, "isLocalWantAgent", WantAgentIsLocal);
    hoa_napi_set_fn(env, exports, "getBundleName", WantAgentBundle);
    hoa_napi_set_fn(env, exports, "getUid", WantAgentUid);
    hoa_napi_set_fn(env, exports, "getWant", WantAgentGetWant);
    hoa_napi_set_fn(env, exports, "getOperationType", WantAgentGetOpType);
    hoa_napi_set_fn(env, exports, "cancel", WantAgentCancel);
    hoa_napi_set_fn(env, exports, "trigger", WantAgentTrigger);
    hoa_napi_set_fn(env, exports, "triggerAsync", WantAgentTrigger);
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
