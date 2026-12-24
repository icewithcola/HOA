/*
 * @ohos:data.sendablePreferences -- NAPI shim.
 *
 * ARKTS shared-memory type checking rejects plain objects/Proxies assigned to
 * sendable class fields ("Sendable obj Match field type fail ... actual type:
 * [Proxy]"), so the stub must hand back a real sendable object.  Build the
 * API with napi_define_sendable_class and back it with an in-memory map.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#define LOG_TAG "HOA-SPREF"
#include <android/log.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Declarations for the sendable NAPI extensions exported by arkui_android. */
extern napi_status napi_define_sendable_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value parent, napi_value *result);

typedef struct PrefStore PrefStore;

struct PrefStore {
    char *key;
    char *value;
    PrefStore *next;
};

typedef struct {
    PrefStore *head;
    char name[128];
} PrefInstance;

static PrefInstance *g_store = NULL;
static napi_ref g_ctor_ref = NULL;

static PrefInstance *pref_get_or_create(const char *name)
{
    if (g_store) return g_store;
    g_store = (PrefInstance *)calloc(1, sizeof(*g_store));
    if (g_store && name) snprintf(g_store->name, sizeof(g_store->name), "%s", name);
    return g_store;
}

static const char *pref_find(PrefInstance *p, const char *key)
{
    if (!p || !key) return NULL;
    for (PrefStore *n = p->head; n; n = n->next) {
        if (strcmp(n->key, key) == 0) return n->value;
    }
    return NULL;
}

static void pref_set(PrefInstance *p, const char *key, const char *value)
{
    if (!p || !key || !value) return;
    for (PrefStore *n = p->head; n; n = n->next) {
        if (strcmp(n->key, key) == 0) {
            free(n->value);
            n->value = hoa_strdup(value);
            return;
        }
    }
    PrefStore *n = (PrefStore *)calloc(1, sizeof(*n));
    if (!n) return;
    n->key = hoa_strdup(key);
    n->value = hoa_strdup(value);
    n->next = p->head;
    p->head = n;
}

static void pref_delete(PrefInstance *p, const char *key)
{
    if (!p || !key) return;
    PrefStore **pp = &p->head;
    while (*pp && strcmp((*pp)->key, key) != 0) pp = &(*pp)->next;
    if (*pp) {
        PrefStore *dead = *pp;
        *pp = dead->next;
        free(dead->key);
        free(dead->value);
        free(dead);
    }
}

static napi_value PrefCtor(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    return js_this;
}

static napi_value PrefGetSync(napi_env env, napi_callback_info info)
{
    LOGI("PrefGetSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    char def[256] = { 0 };
    if (argc >= 2) hoa_napi_get_str(env, argv[1], def, sizeof(def), NULL);
    const char *v = pref_find(pref_get_or_create(NULL), key);
    napi_value out = NULL;
    napi_create_string_utf8(env, v ? v : def, HOA_NAPI_AUTO_LENGTH, &out);
    return out;
}

static napi_value PrefPutSync(napi_env env, napi_callback_info info)
{
    LOGI("PrefPutSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    char val[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    if (argc >= 2) hoa_napi_get_str(env, argv[1], val, sizeof(val), NULL);
    pref_set(pref_get_or_create(NULL), key, val);
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value PrefHasSync(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    napi_value out = NULL;
    napi_get_boolean(env, pref_find(pref_get_or_create(NULL), key) != NULL, &out);
    return out;
}

static napi_value PrefDeleteSync(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    pref_delete(pref_get_or_create(NULL), key);
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value PrefGetStringSync(napi_env env, napi_callback_info info)
{
    LOGI("PrefGetStringSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    char def[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    if (argc >= 2) hoa_napi_get_str(env, argv[1], def, sizeof(def), NULL);
    const char *v = pref_find(pref_get_or_create(NULL), key);
    napi_value out = NULL;
    napi_create_string_utf8(env, v ? v : def, HOA_NAPI_AUTO_LENGTH, &out);
    return out;
}

static napi_value PrefGetNumberSync(napi_env env, napi_callback_info info)
{
    LOGI("PrefGetNumberSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    double def = 0;
    if (argc >= 2) napi_get_value_double(env, argv[1], &def);
    const char *v = pref_find(pref_get_or_create(NULL), key);
    double num = v ? strtod(v, NULL) : def;
    napi_value out = NULL;
    napi_create_double(env, num, &out);
    return out;
}

static napi_value PrefGetBooleanSync(napi_env env, napi_callback_info info)
{
    LOGI("PrefGetBooleanSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char key[256] = { 0 };
    if (argc >= 1) hoa_napi_get_str(env, argv[0], key, sizeof(key), NULL);
    int def = 0;
    if (argc >= 2) napi_get_value_bool(env, argv[1], &def);
    const char *v = pref_find(pref_get_or_create(NULL), key);
    int val = v ? (strcmp(v, "true") == 0 || strcmp(v, "1") == 0) : def;
    napi_value out = NULL;
    napi_get_boolean(env, val, &out);
    return out;
}

static napi_value PrefNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value PrefGetAllSync(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value obj = NULL;
    napi_create_object(env, &obj);
    PrefInstance *p = pref_get_or_create(NULL);
    if (p) {
        for (PrefStore *n = p->head; n; n = n->next) {
            napi_value v = NULL;
            if (napi_create_string_utf8(env, n->value, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                napi_set_named_property(env, obj, n->key, v);
            }
        }
    }
    return obj;
}

static napi_value pref_make_instance(napi_env env)
{
    LOGI("pref_make_instance ref=%p", (void*)g_ctor_ref);
    napi_value cons = NULL;
    if (!g_ctor_ref || napi_get_reference_value(env, g_ctor_ref, &cons) != napi_ok || !cons) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        return undefined;
    }
    napi_value inst = NULL;
    napi_status st = napi_new_instance(env, cons, 0, NULL, &inst);
    LOGI("napi_new_instance st=%d inst=%p", (int)st, (void*)inst);
    if (st != napi_ok || !inst) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        return undefined;
    }
    return inst;
}

static napi_value GetPreferencesSync(napi_env env, napi_callback_info info)
{
    LOGI("GetPreferencesSync called");
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc >= 2 && argv[1]) {
        napi_value namev = NULL;
        if (napi_get_named_property(env, argv[1], "name", &namev) == napi_ok && namev) {
            char name[128] = { 0 };
            hoa_napi_get_str(env, namev, name, sizeof(name), NULL);
            if (name[0]) pref_get_or_create(name);
        }
    }
    return pref_make_instance(env);
}

static napi_value GetPreferencesAsync(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    napi_deferred deferred = NULL;
    napi_value promise = NULL;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok || !promise) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        return undefined;
    }
    napi_value inst = pref_make_instance(env);
    napi_resolve_deferred(env, deferred, inst);
    return promise;
}

static napi_value SendablePrefInit(napi_env env, napi_value exports)
{
    napi_property_descriptor methods[] = {
        { "put", NULL, PrefPutSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "putSync", NULL, PrefPutSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "get", NULL, PrefGetSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getSync", NULL, PrefGetSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getAll", NULL, PrefGetAllSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getAllSync", NULL, PrefGetAllSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "has", NULL, PrefHasSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "hasSync", NULL, PrefHasSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "delete", NULL, PrefDeleteSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "deleteSync", NULL, PrefDeleteSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "clear", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "clearSync", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "flush", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "flushSync", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "on", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "off", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onChange", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "offChange", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "onDataChange", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "offDataChange", NULL, PrefNoop, NULL, NULL, NULL, napi_default_method, NULL },
        { "getStringSync", NULL, PrefGetStringSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getNumberSync", NULL, PrefGetNumberSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getBooleanSync", NULL, PrefGetBooleanSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getString", NULL, PrefGetStringSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getNumber", NULL, PrefGetNumberSync, NULL, NULL, NULL, napi_default_method, NULL },
        { "getBoolean", NULL, PrefGetBooleanSync, NULL, NULL, NULL, napi_default_method, NULL },
    };

    napi_value ctor = NULL;
    if (napi_define_sendable_class(env, "Preferences", HOA_NAPI_AUTO_LENGTH, PrefCtor,
            NULL, sizeof(methods) / sizeof(methods[0]), methods, NULL, &ctor) == napi_ok
            && ctor != NULL) {
        napi_create_reference(env, ctor, 1, &g_ctor_ref);
    }

    LOGI("SendablePrefInit defining class, ctor=%p ref=%p", (void*)ctor, (void*)g_ctor_ref);
    hoa_napi_set_fn(env, exports, "getPreferencesSync", GetPreferencesSync);
    hoa_napi_set_fn(env, exports, "getPreferences", GetPreferencesAsync);
    hoa_napi_set_fn(env, exports, "deletePreferencesSync", PrefNoop);
    hoa_napi_set_fn(env, exports, "deletePreferences", PrefNoop);
    hoa_napi_set_fn(env, exports, "removePreferencesFromCacheSync", PrefNoop);
    hoa_napi_set_fn(env, exports, "removePreferencesFromCache", PrefNoop);
    /* Module-level helpers some consumers call directly. */
    hoa_napi_set_fn(env, exports, "getStringSync", PrefGetStringSync);
    hoa_napi_set_fn(env, exports, "getNumberSync", PrefGetNumberSync);
    hoa_napi_set_fn(env, exports, "getBooleanSync", PrefGetBooleanSync);
    hoa_napi_set_fn(env, exports, "getString", PrefGetStringSync);
    hoa_napi_set_fn(env, exports, "getNumber", PrefGetNumberSync);
    hoa_napi_set_fn(env, exports, "getBoolean", PrefGetBooleanSync);
    hoa_napi_set_fn(env, exports, "hasSync", PrefHasSync);
    hoa_napi_set_fn(env, exports, "putSync", PrefPutSync);
    hoa_napi_set_fn(env, exports, "put", PrefPutSync);
    hoa_napi_set_fn(env, exports, "deleteSync", PrefDeleteSync);
    hoa_napi_set_fn(env, exports, "delete", PrefDeleteSync);
    hoa_napi_set_fn(env, exports, "getAllSync", PrefGetAllSync);
    hoa_napi_set_fn(env, exports, "clearSync", PrefNoop);
    hoa_napi_set_fn(env, exports, "flushSync", PrefNoop);
    hoa_napi_set_fn(env, exports, "onChange", PrefNoop);
    hoa_napi_set_fn(env, exports, "offChange", PrefNoop);
    hoa_napi_set_fn(env, exports, "onDataChange", PrefNoop);
    hoa_napi_set_fn(env, exports, "offDataChange", PrefNoop);
    /* Consumers may import the module namespace by its own name or as the
     * default export; NAPI exports object has no "default" property by
     * default, so `import x from ...` would yield undefined. */
    napi_set_named_property(env, exports, "sendablePreferences", exports);
    napi_set_named_property(env, exports, "default", exports);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("data.sendablePreferences", SendablePrefInit)
