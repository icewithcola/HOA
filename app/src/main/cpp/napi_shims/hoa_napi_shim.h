/*
 * Minimal NAPI declarations and helpers for HOA @ohos / @hms shims.
 * Symbols resolve from libarkui_android.so at runtime.
 */
#ifndef HOA_NAPI_SHIM_H
#define HOA_NAPI_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOA_NAPI_AUTO_LENGTH ((size_t)-1)

typedef struct napi_env__ *napi_env;
typedef struct napi_value__ *napi_value;
typedef struct napi_ref__ *napi_ref;
typedef struct napi_deferred__ *napi_deferred;
typedef struct napi_callback_info__ *napi_callback_info;
typedef struct napi_threadsafe_function__ *napi_threadsafe_function;

typedef napi_value (*napi_callback)(napi_env, napi_callback_info);
typedef napi_value (*napi_addon_register_func)(napi_env, napi_value);
typedef void (*napi_finalize)(napi_env env, void *finalize_data, void *finalize_hint);
typedef void (*napi_threadsafe_function_call_js)(
    napi_env env, napi_value js_callback, void *context, void *data);

typedef enum {
    napi_ok = 0,
    napi_invalid_arg,
    napi_object_expected,
    napi_string_expected,
    napi_number_expected,
    napi_function_expected,
    napi_boolean_expected,
    napi_generic_failure,
    napi_pending_exception
} napi_status;

typedef enum {
    napi_undefined = 0,
    napi_null,
    napi_boolean,
    napi_number,
    napi_string,
    napi_symbol,
    napi_object,
    napi_function,
    napi_external,
    napi_bigint
} napi_valuetype;

typedef enum {
    napi_tsfn_release = 0,
    napi_tsfn_abort = 1
} napi_threadsafe_function_release_mode;

typedef enum {
    napi_tsfn_nonblocking = 0,
    napi_tsfn_blocking = 1
} napi_threadsafe_function_call_mode;

typedef struct napi_module {
    int nm_version;
    unsigned int nm_flags;
    const char *nm_filename;
    napi_addon_register_func nm_register_func;
    const char *nm_modname;
    void *nm_priv;
    void *reserved[4];
} napi_module;

extern void napi_module_register(napi_module *mod);
extern napi_status napi_get_cb_info(
    napi_env env, napi_callback_info cbinfo, size_t *argc, napi_value *argv,
    napi_value *this_arg, void **data);
extern napi_status napi_get_undefined(napi_env env, napi_value *result);
extern napi_status napi_get_null(napi_env env, napi_value *result);
extern napi_status napi_get_boolean(napi_env env, int value, napi_value *result);
extern napi_status napi_create_int32(napi_env env, int32_t value, napi_value *result);
extern napi_status napi_create_int64(napi_env env, int64_t value, napi_value *result);
extern napi_status napi_create_double(napi_env env, double value, napi_value *result);
extern napi_status napi_create_string_utf8(
    napi_env env, const char *str, size_t length, napi_value *result);
extern napi_status napi_create_object(napi_env env, napi_value *result);
extern napi_status napi_create_array(napi_env env, napi_value *result);
extern napi_status napi_create_array_with_length(
    napi_env env, size_t length, napi_value *result);
extern napi_status napi_create_function(
    napi_env env, const char *utf8name, size_t length, napi_callback cb,
    void *data, napi_value *result);
extern napi_status napi_create_promise(
    napi_env env, napi_deferred *deferred, napi_value *promise);
extern napi_status napi_resolve_deferred(
    napi_env env, napi_deferred deferred, napi_value resolution);
extern napi_status napi_set_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value value);
extern napi_status napi_get_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value *result);
extern napi_status napi_typeof(napi_env env, napi_value value, napi_valuetype *result);
extern napi_status napi_get_value_int32(napi_env env, napi_value value, int32_t *result);
extern napi_status napi_get_value_string_utf8(
    napi_env env, napi_value value, char *buf, size_t bufsize, size_t *result);
extern napi_status napi_call_function(
    napi_env env, napi_value recv, napi_value func, size_t argc,
    const napi_value *argv, napi_value *result);
extern napi_status napi_wrap(
    napi_env env, napi_value js_object, void *native_object,
    napi_finalize finalize_cb, void *finalize_hint, napi_ref *result);
extern napi_status napi_unwrap(napi_env env, napi_value js_object, void **result);
extern napi_status napi_create_threadsafe_function(
    napi_env env, napi_value func, napi_value async_resource,
    napi_value async_resource_name, size_t max_queue_size,
    size_t initial_thread_count, void *thread_finalize_data,
    napi_finalize thread_finalize_cb, void *context,
    napi_threadsafe_function_call_js call_js_cb,
    napi_threadsafe_function *result);
extern napi_status napi_call_threadsafe_function(
    napi_threadsafe_function func, void *data, napi_threadsafe_function_call_mode mode);
extern napi_status napi_release_threadsafe_function(
    napi_threadsafe_function func, napi_threadsafe_function_release_mode mode);

static inline void hoa_napi_set_fn(napi_env env, napi_value exports, const char *name, napi_callback cb)
{
    napi_value fn = 0;
    napi_create_function(env, name, HOA_NAPI_AUTO_LENGTH, cb, 0, &fn);
    napi_set_named_property(env, exports, name, fn);
}

static inline void hoa_napi_set_int(napi_env env, napi_value obj, const char *name, int32_t value)
{
    napi_value v = 0;
    napi_create_int32(env, value, &v);
    napi_set_named_property(env, obj, name, v);
}

static inline void hoa_napi_set_i64(napi_env env, napi_value obj, const char *name, int64_t value)
{
    napi_value v = 0;
    napi_create_int64(env, value, &v);
    napi_set_named_property(env, obj, name, v);
}

static inline void hoa_napi_set_str(napi_env env, napi_value obj, const char *name, const char *value)
{
    napi_value v = 0;
    napi_create_string_utf8(env, value, HOA_NAPI_AUTO_LENGTH, &v);
    napi_set_named_property(env, obj, name, v);
}

static inline void hoa_napi_set_bool(napi_env env, napi_value obj, const char *name, int value)
{
    napi_value v = 0;
    napi_get_boolean(env, value ? 1 : 0, &v);
    napi_set_named_property(env, obj, name, v);
}

static inline int hoa_napi_is_function(napi_env env, napi_value value)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || napi_typeof(env, value, &type) != napi_ok) {
        return 0;
    }
    return type == napi_function;
}

static inline int hoa_napi_string_eq(napi_env env, napi_value value, const char *literal)
{
    char buf[96];
    size_t len = 0;
    if (napi_get_value_string_utf8(env, value, buf, sizeof(buf), &len) != napi_ok) {
        return 0;
    }
    return strcmp(buf, literal) == 0;
}

static inline int32_t hoa_napi_get_i32(napi_env env, napi_value obj, const char *name, int32_t fallback)
{
    napi_value value = 0;
    napi_valuetype type = napi_undefined;
    int32_t out = fallback;
    if (napi_get_named_property(env, obj, name, &value) != napi_ok) {
        return fallback;
    }
    if (napi_typeof(env, value, &type) != napi_ok || type != napi_number) {
        return fallback;
    }
    napi_get_value_int32(env, value, &out);
    return out;
}

/* Resolve value through a trailing Node-style callback, or a Promise. */
static inline napi_value hoa_napi_async_return(napi_env env, napi_callback_info info, napi_value value)
{
    size_t argc = 8;
    napi_value argv[8];
    napi_value undefined = 0;
    napi_value null_value = 0;
    memset(argv, 0, sizeof(argv));
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (argc > 0 && hoa_napi_is_function(env, argv[argc - 1])) {
        napi_get_null(env, &null_value);
        napi_value args[2];
        args[0] = null_value;
        args[1] = value;
        napi_call_function(env, undefined, argv[argc - 1], 2, args, 0);
        return undefined;
    }
    napi_deferred deferred = 0;
    napi_value promise = 0;
    napi_create_promise(env, &deferred, &promise);
    napi_resolve_deferred(env, deferred, value);
    return promise;
}

static inline napi_value hoa_napi_empty_array(napi_env env)
{
    napi_value array = 0;
    napi_create_array(env, &array);
    return array;
}

static inline napi_value hoa_napi_empty_object(napi_env env)
{
    napi_value obj = 0;
    napi_create_object(env, &obj);
    return obj;
}

#define HOA_NAPI_REGISTER_MODULE(modname, init_fn)                              \
    static napi_module hoa_napi_module_ = {                                     \
        1, 0, __FILE__, (init_fn), (modname), 0, {0, 0, 0, 0}                   \
    };                                                                          \
    __attribute__((constructor)) static void hoa_napi_autoregister(void)        \
    {                                                                           \
        napi_module_register(&hoa_napi_module_);                                \
    }

#ifdef __cplusplus
}
#endif

#endif
