/*
 * global_resmgr_stub.cpp -- libglobal_resmgr.so for HOA.
 *
 * Fixes RequireNapi("global.resmgr") failure (called by jsPreload.js):
 *   1. Registers NAPI module "global.resmgr" via napi_module_with_js_register.
 *   2. Exports NAPI_global_resmgr_GetABCCode returning the compiled resmgr.abc
 *      bytecode (from resmgr.js, defining globalThis.__resourceIdHar__).
 *   3. Provides SONAME "libglobal_resmgr.so" in nativeLibraryDir for
 *      NativeModuleManager filesystem lookup ("global.resmgr" -> "global_resmgr").
 */

#include <android/log.h>
#include <cstddef>

#include "resmgr_abc_data.h"

#define LOG_TAG "HOA-RESMGR"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

typedef struct napi_env__ *napi_env;
typedef struct napi_value__ *napi_value;
typedef napi_value (*napi_addon_register_func)(napi_env, napi_value);
typedef void (*NAPIGetJSCode)(const char **buf, int *bufLen);

struct napi_module_with_js {
    int nm_version = 0;
    unsigned int nm_flags = 0;
    const char *nm_filename = nullptr;
    napi_addon_register_func nm_register_func = nullptr;
    const char *nm_modname = nullptr;
    void *nm_priv = nullptr;
    NAPIGetJSCode nm_get_abc_code = nullptr;
    NAPIGetJSCode nm_get_js_code = nullptr;
};

/* Declared as C++ linkage in arkui-x native_node_api.h */
void napi_module_with_js_register(napi_module_with_js *mod);

extern "C" __attribute__((visibility("default")))
void NAPI_global_resmgr_GetABCCode(const char **buf, int *buflen)
{
    if (buf) {
        *buf = reinterpret_cast<const char *>(resmgr_abc_data);
    }
    if (buflen) {
        *buflen = static_cast<int>(sizeof(resmgr_abc_data));
    }
}

static napi_value InitGlobalResmgr(napi_env env, napi_value exports)
{
    (void)env;
    LOGI("InitGlobalResmgr: initialized global.resmgr");
    return exports;
}

static napi_module_with_js g_globalResmgrModule = {
    1,
    0,
    nullptr,
    InitGlobalResmgr,
    "global.resmgr",
    nullptr,
    NAPI_global_resmgr_GetABCCode,
    nullptr,
};

__attribute__((constructor))
static void RegisterGlobalResmgr(void)
{
    LOGI("RegisterGlobalResmgr: registering global.resmgr (abc=%zu bytes)",
         sizeof(resmgr_abc_data));
    napi_module_with_js_register(&g_globalResmgrModule);
}
