/*
 * @ohos:app.appstartup.startupManager -- NAPI shim.
 *
 * ArkUI-X has no appStartup runtime, so HAP startup tasks never run. HAPs
 * that call MMKV.initialize(rootDir) from a startup task therefore abort on
 * first MMKV use with "You should Call MMKV.initialize() first." (the
 * @tencent/mmkv JS wrapper keeps its own g_rootDir state).
 *
 * This shim takes over the module name and, on init, loads the HAP's own
 * @tencent/mmkv JS module via napi_load_module_with_info() and invokes its
 * initialize(dir) so the JS-side state is set up.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#define LOG_TAG "HOA-SMN"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

extern napi_status napi_load_module_with_info(
    napi_env env, const char *path, const char *module_info, napi_value *result);

static int g_mmkv_tried = 0;

static int is_callable(napi_env env, napi_value v)
{
    if (!v) return 0;
    napi_valuetype t = napi_undefined;
    if (napi_typeof(env, v, &t) != napi_ok) return 0;
    return t == napi_function;
}

/* Returns the callable initialize and sets *receiver to the object it must be
 * called on (static class methods read their state from `this`). */
static napi_value pick_initialize(napi_env env, napi_value ns, napi_value *receiver)
{
    if (receiver) *receiver = ns;
    if (!ns) return NULL;
    napi_value v = NULL;
    if (napi_get_named_property(env, ns, "initialize", &v) == napi_ok && is_callable(env, v)) {
        return v;
    }
    static const char *kHolders[] = { "MMKV", "default" };
    for (size_t i = 0; i < sizeof(kHolders) / sizeof(kHolders[0]); i++) {
        napi_value holder = NULL;
        if (napi_get_named_property(env, ns, kHolders[i], &holder) != napi_ok || !holder) continue;
        if (napi_get_named_property(env, holder, "initialize", &v) == napi_ok && is_callable(env, v)) {
            if (receiver) *receiver = holder;
            return v;
        }
    }
    return NULL;
}

static void try_mmkv_init(napi_env env)
{
    if (g_mmkv_tried) return;
    g_mmkv_tried = 1;

    /* MUST contain a '/': GetModuleNameWithPath() takes the segment after the
     * first slash, and an empty module name aborts the runtime. */
    static const char *kModuleInfo[] = {
        "com.tencent.hm.news/phone",
    };
    static const char *kCandidates[] = {
        "@normalized:N&&&@tencent/mmkv/Index&2.2.4",
        "@normalized:N&&&@tencent/mmkv/src/main/ets/utils/MMKV&2.2.4",
    };
    for (size_t m = 0; m < sizeof(kModuleInfo) / sizeof(kModuleInfo[0]); m++) {
        const char *module_info = kModuleInfo[m];
        for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); i++) {
            napi_value ns = NULL;
            napi_status st = napi_load_module_with_info(env, kCandidates[i], module_info, &ns);
            LOGI("load %s -> st=%d ns=%p", kCandidates[i], (int)st, (void *)ns);
            if (st != napi_ok || !ns) continue;

            napi_value receiver = ns;
            napi_value initialize = pick_initialize(env, ns, &receiver);
            if (!initialize) {
                LOGW("%s: no callable initialize", kCandidates[i]);
                continue;
            }
            /* The JS wrapper takes a context-like object and derives its
             * store directory from `filesDir` (a plain string arg would
             * produce "undefined/mmkv"). */
            napi_value ctx = NULL;
            napi_create_object(env, &ctx);
            napi_value v = NULL;
            static const char *kFields[][2] = {
                { "filesDir", "/data/user/0/app.hackeris.hoa/files" },
                { "cacheDir", "/data/user/0/app.hackeris.hoa/cache" },
                { "tempDir", "/data/user/0/app.hackeris.hoa/cache" },
                { "databaseDir", "/data/user/0/app.hackeris.hoa/database" },
                { "preferencesDir", "/data/user/0/app.hackeris.hoa/preference" },
                { "bundleCodeDir", "/data/user/0/app.hackeris.hoa/files" },
            };
            for (size_t f = 0; f < sizeof(kFields) / sizeof(kFields[0]); f++) {
                if (napi_create_string_utf8(env, kFields[f][1], HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, ctx, kFields[f][0], v);
                }
            }
            napi_value res = NULL;
            napi_status cst = napi_call_function(env, receiver, initialize, 1, &ctx, &res);
            LOGI("call initialize -> st=%d", (int)cst);
            if (cst == napi_ok) return;
        }
    }
}

static napi_value SmRun(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value promise = NULL;
    napi_deferred deferred = NULL;
    if (napi_create_promise(env, &deferred, &promise) == napi_ok && promise) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        napi_resolve_deferred(env, deferred, undefined);
        return promise;
    }
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmGetStartupTaskResult(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmInit(napi_env env, napi_value exports)
{
    try_mmkv_init(env);

    hoa_napi_set_fn(env, exports, "run", SmRun);
    hoa_napi_set_fn(env, exports, "removeAllStartupTaskResults", SmNoop);
    hoa_napi_set_fn(env, exports, "getStartupTaskResult", SmGetStartupTaskResult);
    hoa_napi_set_fn(env, exports, "isStartupTaskInitialized", SmNoop);
    hoa_napi_set_fn(env, exports, "removeStartupTaskResult", SmNoop);
    napi_set_named_property(env, exports, "startupManager", exports);
    napi_set_named_property(env, exports, "default", exports);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.appstartup.startupManager", SmInit)
