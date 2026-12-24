/*
 * @ohos:app.appstartup.StartupTask -- NAPI shim.
 *
 * HAP startup tasks declare `@Sendable class X extends StartupTask`, so the
 * runtime resolves the base through BeginClass and requires it to be a genuine
 * shared (sendable) class.  A JS/abc stub class is not shared and makes the
 * derivation fail with "Class not derived from a sendable object".
 *
 * Register the module name from this shared library and define the base class
 * with napi_define_sendable_class, mirroring the sendablePreferences shim.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#define LOG_TAG "HOA-STASK"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

extern napi_status napi_define_sendable_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value parent, napi_value *result);

static napi_value TaskCtor(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value TaskInit(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_deferred deferred = NULL;
    napi_value promise = NULL;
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

static napi_value TaskNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value StartupTaskInit(napi_env env, napi_value exports)
{
    napi_property_descriptor methods[] = {
        { "init", NULL, TaskInit, NULL, NULL, NULL, napi_default_method, NULL },
        { "onDependencyCompleted", NULL, TaskNoop, NULL, NULL, NULL, napi_default_method, NULL },
    };
    napi_value ctor = NULL;
    if (napi_define_sendable_class(env, "StartupTask", HOA_NAPI_AUTO_LENGTH, TaskCtor,
            NULL, sizeof(methods) / sizeof(methods[0]), methods, NULL, &ctor) == napi_ok &&
        ctor != NULL) {
        napi_set_named_property(env, exports, "StartupTask", ctor);
        napi_set_named_property(env, exports, "default", ctor);
        LOGI("StartupTask sendable class defined");
    } else {
        LOGI("napi_define_sendable_class failed");
    }
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.appstartup.StartupTask", StartupTaskInit)
