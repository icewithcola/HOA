/*
 * @ohos:app.ability.AbilityLifecycleCallback -- NAPI shim.
 *
 * Some HAPs extend AbilityLifecycleCallback (e.g. payment SDKs that observe
 * ability lifecycle).  ArkUI-X does not ship a native module for it, so the
 * import resolves to `undefined` and subclassing throws
 * "parent class is not constructor" at module evaluation time, aborting the
 * whole entry ability script.
 *
 * Export a plain class with the documented lifecycle methods so subclassing
 * succeeds and lifecycle calls become safe no-ops.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#include <stddef.h>

static napi_value LifecycleCtor(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    return js_this;
}

static napi_value LifecycleNoop(napi_env env, napi_callback_info info)
{
    napi_value undefined = NULL;
    (void)info;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value AbilityLifecycleCallbackInit(napi_env env, napi_value exports)
{
    napi_property_descriptor methods[] = {
        { "onAbilityWillCreate", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageWillCreate", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageCreate", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageWillDestroy", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageDestroy", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageWillRestore", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onWindowStageRestore", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityWillDestroy", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityDestroy", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityWillForeground", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityForeground", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityWillBackground", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityBackground", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityWillContinue", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityContinue", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityWillSaveState", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilitySaveState", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onNewWant", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onAbilityNewWant", NULL, LifecycleNoop, NULL, NULL, NULL, napi_default_method, NULL },
    };

    napi_value ctor = NULL;
    if (napi_define_class(env, "AbilityLifecycleCallback", HOA_NAPI_AUTO_LENGTH,
            LifecycleCtor, NULL,
            sizeof(methods) / sizeof(methods[0]), methods, &ctor) == napi_ok && ctor != NULL) {
        /* Module is imported as `import x from '@ohos.app.ability.AbilityLifecycleCallback'`. */
        napi_set_named_property(env, exports, "default", ctor);
        napi_set_named_property(env, exports, "AbilityLifecycleCallback", ctor);
    }
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.ability.AbilityLifecycleCallback", AbilityLifecycleCallbackInit)
