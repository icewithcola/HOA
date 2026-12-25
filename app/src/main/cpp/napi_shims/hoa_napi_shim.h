/*
 * Minimal NAPI declarations and helpers for HOA @ohos / @hms shims.
 * Symbols resolve from libarkui_android.so at runtime (or mock_napi.h in host tests).
 */
#ifndef HOA_NAPI_SHIM_H
#define HOA_NAPI_SHIM_H

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef HOA_MOCK_NAPI_H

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
    napi_pending_exception,
    napi_cancelled,
    napi_escape_called_twice,
    napi_handle_scope_mismatch,
    napi_callback_scope_mismatch,
    napi_queue_full,
    napi_closing,
    napi_bigint_expected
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
    napi_default = 0,
    napi_writable = 1 << 0,
    napi_enumerable = 1 << 1,
    napi_configurable = 1 << 2,
    napi_static = 1 << 10,
    napi_default_method = napi_writable | napi_configurable,
    napi_default_jsproperty = napi_writable | napi_enumerable | napi_configurable
} napi_property_attributes;

typedef struct {
    const char *utf8name;
    napi_value name;
    napi_callback method;
    napi_callback getter;
    napi_callback setter;
    napi_value value;
    napi_property_attributes attributes;
    void *data;
} napi_property_descriptor;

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
extern napi_status napi_create_uint32(napi_env env, uint32_t value, napi_value *result);
extern napi_status napi_create_int64(napi_env env, int64_t value, napi_value *result);
extern napi_status napi_create_double(napi_env env, double value, napi_value *result);
extern napi_status napi_create_bigint_int64(napi_env env, int64_t value, napi_value *result);
extern napi_status napi_create_bigint_uint64(napi_env env, uint64_t value, napi_value *result);
extern napi_status napi_create_string_utf8(
    napi_env env, const char *str, size_t length, napi_value *result);
extern napi_status napi_create_object(napi_env env, napi_value *result);
extern napi_status napi_create_array(napi_env env, napi_value *result);
extern napi_status napi_create_array_with_length(
    napi_env env, size_t length, napi_value *result);
extern napi_status napi_set_element(
    napi_env env, napi_value object, uint32_t index, napi_value value);
extern napi_status napi_get_element(
    napi_env env, napi_value object, uint32_t index, napi_value *result);
extern napi_status napi_get_array_length(
    napi_env env, napi_value value, uint32_t *result);
extern napi_status napi_is_array(napi_env env, napi_value value, int *result);
extern napi_status napi_create_function(
    napi_env env, const char *utf8name, size_t length, napi_callback cb,
    void *data, napi_value *result);
extern napi_status napi_define_properties(
    napi_env env, napi_value object, size_t property_count,
    const napi_property_descriptor *properties);
extern napi_status napi_create_promise(
    napi_env env, napi_deferred *deferred, napi_value *promise);
extern napi_status napi_resolve_deferred(
    napi_env env, napi_deferred deferred, napi_value resolution);
extern napi_status napi_reject_deferred(
    napi_env env, napi_deferred deferred, napi_value rejection);
extern napi_status napi_create_error(
    napi_env env, napi_value code, napi_value msg, napi_value *result);
extern napi_status napi_create_type_error(
    napi_env env, napi_value code, napi_value msg, napi_value *result);
extern napi_status napi_throw(napi_env env, napi_value error);
extern napi_status napi_throw_error(napi_env env, const char *code, const char *msg);
extern napi_status napi_throw_type_error(napi_env env, const char *code, const char *msg);
extern napi_status napi_throw_business_error(napi_env env, int32_t error_code, const char *msg);
extern napi_status napi_set_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value value);
extern napi_status napi_get_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value *result);
extern napi_status napi_has_named_property(
    napi_env env, napi_value object, const char *utf8name, int *result);
extern napi_status napi_typeof(napi_env env, napi_value value, napi_valuetype *result);
extern napi_status napi_coerce_to_string(napi_env env, napi_value value, napi_value *result);
extern napi_status napi_get_value_bool(napi_env env, napi_value value, int *result);
extern napi_status napi_get_value_int32(napi_env env, napi_value value, int32_t *result);
extern napi_status napi_get_value_uint32(napi_env env, napi_value value, uint32_t *result);
extern napi_status napi_get_value_int64(napi_env env, napi_value value, int64_t *result);
extern napi_status napi_get_value_double(napi_env env, napi_value value, double *result);
extern napi_status napi_get_value_string_utf8(
    napi_env env, napi_value value, char *buf, size_t bufsize, size_t *result);
extern napi_status napi_strict_equals(
    napi_env env, napi_value lhs, napi_value rhs, int *result);
extern napi_status napi_create_reference(
    napi_env env, napi_value value, uint32_t initial_refcount, napi_ref *result);
extern napi_status napi_delete_reference(napi_env env, napi_ref ref);
extern napi_status napi_get_reference_value(
    napi_env env, napi_ref ref, napi_value *result);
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
extern napi_status napi_ref_threadsafe_function(napi_env env, napi_threadsafe_function func);
extern napi_status napi_unref_threadsafe_function(napi_env env, napi_threadsafe_function func);

typedef enum {
    napi_int8_array = 0,
    napi_uint8_array,
    napi_uint8_clamped_array,
    napi_int16_array,
    napi_uint16_array,
    napi_int32_array,
    napi_uint32_array,
    napi_float32_array,
    napi_float64_array,
    napi_bigint64_array,
    napi_biguint64_array
} napi_typedarray_type;

extern napi_status napi_get_global(napi_env env, napi_value *result);
extern napi_status napi_create_arraybuffer(
    napi_env env, size_t byte_length, void **data, napi_value *result);
extern napi_status napi_get_arraybuffer_info(
    napi_env env, napi_value arraybuffer, void **data, size_t *byte_length);
extern napi_status napi_create_typedarray(
    napi_env env, napi_typedarray_type type, size_t length, napi_value arraybuffer,
    size_t byte_offset, napi_value *result);
extern napi_status napi_is_typedarray(napi_env env, napi_value value, int *result);
extern napi_status napi_get_typedarray_info(
    napi_env env, napi_value typedarray, napi_typedarray_type *type, size_t *length,
    void **data, napi_value *arraybuffer, size_t *byte_offset);
extern napi_status napi_define_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value *result);
extern napi_status napi_new_instance(
    napi_env env, napi_value cons, size_t argc, const napi_value *argv, napi_value *result);
extern napi_status napi_get_property_names(napi_env env, napi_value object, napi_value *result);
extern napi_status napi_get_new_target(napi_env env, napi_callback_info cbinfo, napi_value *result);
typedef struct napi_async_work__ *napi_async_work;
typedef void (*napi_async_execute_callback)(napi_env env, void *data);
typedef void (*napi_async_complete_callback)(napi_env env, napi_status status, void *data);
extern napi_status napi_create_async_work(
    napi_env env, napi_value async_resource, napi_value async_resource_name,
    napi_async_execute_callback execute, napi_async_complete_callback complete,
    void *data, napi_async_work *result);
extern napi_status napi_delete_async_work(napi_env env, napi_async_work work);
extern napi_status napi_queue_async_work(napi_env env, napi_async_work work);

#else
#define HOA_NAPI_AUTO_LENGTH NAPI_AUTO_LENGTH
#ifdef HOA_ENABLE_EXTRA_NAPI_DECLS
typedef enum {
    napi_int8_array = 0,
    napi_uint8_array,
    napi_uint8_clamped_array,
    napi_int16_array,
    napi_uint16_array,
    napi_int32_array,
    napi_uint32_array,
    napi_float32_array,
    napi_float64_array,
    napi_bigint64_array,
    napi_biguint64_array
} napi_typedarray_type;

extern napi_status napi_ref_threadsafe_function(napi_env env, napi_threadsafe_function func);
extern napi_status napi_unref_threadsafe_function(napi_env env, napi_threadsafe_function func);
extern napi_status napi_get_global(napi_env env, napi_value *result);
extern napi_status napi_create_arraybuffer(
    napi_env env, size_t byte_length, void **data, napi_value *result);
extern napi_status napi_get_arraybuffer_info(
    napi_env env, napi_value arraybuffer, void **data, size_t *byte_length);
extern napi_status napi_create_typedarray(
    napi_env env, napi_typedarray_type type, size_t length, napi_value arraybuffer,
    size_t byte_offset, napi_value *result);
extern napi_status napi_is_typedarray(napi_env env, napi_value value, int *result);
extern napi_status napi_get_typedarray_info(
    napi_env env, napi_value typedarray, napi_typedarray_type *type, size_t *length,
    void **data, napi_value *arraybuffer, size_t *byte_offset);
extern napi_status napi_define_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value *result);
extern napi_status napi_new_instance(
    napi_env env, napi_value cons, size_t argc, const napi_value *argv, napi_value *result);
extern napi_status napi_get_property_names(napi_env env, napi_value object, napi_value *result);
extern napi_status napi_get_new_target(napi_env env, napi_callback_info cbinfo, napi_value *result);
#endif
#endif /* HOA_MOCK_NAPI_H */

static inline char *hoa_strdup(const char *s)
{
    size_t len = s ? strlen(s) : 0;
    char *copy = (char *)malloc(len + 1);
    if (copy) {
        if (len > 0) memcpy(copy, s, len);
        copy[len] = '\0';
    }
    return copy;
}

static inline void hoa_napi_set_fn(napi_env env, napi_value exports, const char *name, napi_callback cb)
{
    napi_value fn = 0;
    if (napi_create_function(env, name, HOA_NAPI_AUTO_LENGTH, cb, 0, &fn) == napi_ok && fn != 0) {
        napi_set_named_property(env, exports, name, fn);
    }
}

static inline void hoa_napi_set_int(napi_env env, napi_value obj, const char *name, int32_t value)
{
    napi_value v = 0;
    if (napi_create_int32(env, value, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline void hoa_napi_set_i64(napi_env env, napi_value obj, const char *name, int64_t value)
{
    napi_value v = 0;
    if (napi_create_int64(env, value, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline void hoa_napi_set_bigint_i64(napi_env env, napi_value obj, const char *name, int64_t value)
{
    napi_value v = 0;
    if (napi_create_bigint_int64(env, value, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline void hoa_napi_set_double(napi_env env, napi_value obj, const char *name, double value)
{
    napi_value v = 0;
    if (napi_create_double(env, value, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline void hoa_napi_set_str(napi_env env, napi_value obj, const char *name, const char *value)
{
    napi_value v = 0;
    if (napi_create_string_utf8(env, value ? value : "", HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline void hoa_napi_set_bool(napi_env env, napi_value obj, const char *name, int value)
{
    napi_value v = 0;
    if (napi_get_boolean(env, value ? 1 : 0, &v) == napi_ok && v != 0) {
        napi_set_named_property(env, obj, name, v);
    }
}

static inline int hoa_napi_is_function(napi_env env, napi_value value)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || napi_typeof(env, value, &type) != napi_ok) {
        return 0;
    }
    return type == napi_function;
}

static inline int hoa_napi_is_object(napi_env env, napi_value value)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || napi_typeof(env, value, &type) != napi_ok) {
        return 0;
    }
    return type == napi_object;
}

static inline int hoa_napi_get_str(napi_env env, napi_value value, char *buf, size_t bufsize, size_t *out_len)
{
    napi_valuetype type = napi_undefined;
    size_t len = 0;
    if (value == 0 || buf == 0 || bufsize == 0) {
        return 0;
    }
    if (napi_typeof(env, value, &type) != napi_ok || type != napi_string) {
        return 0;
    }
    if (napi_get_value_string_utf8(env, value, buf, bufsize, &len) != napi_ok) {
        return 0;
    }
    if (out_len != 0) {
        *out_len = len;
    }
    return 1;
}

static inline int hoa_napi_string_eq(napi_env env, napi_value value, const char *literal)
{
    char buf[128];
    size_t len = 0;
    if (literal == 0 || !hoa_napi_get_str(env, value, buf, sizeof(buf), &len)) {
        return 0;
    }
    return len == strlen(literal) && strcmp(buf, literal) == 0;
}

static inline int hoa_napi_get_arg_i32(napi_env env, napi_value value, int32_t *out)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || out == 0 || napi_typeof(env, value, &type) != napi_ok || type != napi_number) {
        return 0;
    }
    return napi_get_value_int32(env, value, out) == napi_ok;
}

static inline int hoa_napi_get_arg_bool(napi_env env, napi_value value, int *out)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || out == 0 || napi_typeof(env, value, &type) != napi_ok || type != napi_boolean) {
        return 0;
    }
    return napi_get_value_bool(env, value, out) == napi_ok;
}

static inline int32_t hoa_napi_get_i32(napi_env env, napi_value obj, const char *name, int32_t fallback)
{
    napi_value value = 0;
    int32_t out = fallback;
    if (!hoa_napi_is_object(env, obj) || name == 0) {
        return fallback;
    }
    if (napi_get_named_property(env, obj, name, &value) != napi_ok) {
        return fallback;
    }
    if (!hoa_napi_get_arg_i32(env, value, &out)) {
        return fallback;
    }
    return out;
}

static inline napi_value hoa_napi_make_error(napi_env env, int32_t code, const char *msg)
{
    napi_value code_val = 0;
    napi_value msg_val = 0;
    napi_value err = 0;
    napi_create_int32(env, code, &code_val);
    napi_create_string_utf8(env, msg ? msg : "Error", HOA_NAPI_AUTO_LENGTH, &msg_val);
    napi_create_error(env, code_val, msg_val, &err);
    return err;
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
    if (argc > 8) {
        argc = 8;
    }
    napi_get_undefined(env, &undefined);
    if (argc > 0 && hoa_napi_is_function(env, argv[argc - 1])) {
        napi_get_null(env, &null_value);
        napi_value args[2];
        args[0] = null_value;
        args[1] = value ? value : undefined;
        napi_call_function(env, undefined, argv[argc - 1], 2, args, 0);
        return undefined;
    }
    napi_deferred deferred = 0;
    napi_value promise = 0;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok) {
        return undefined;
    }
    napi_resolve_deferred(env, deferred, value ? value : undefined);
    return promise;
}

/* Reject a Promise or invoke trailing callback with an OHOS BusinessError. */
static inline napi_value hoa_napi_async_error(napi_env env, napi_callback_info info, int32_t code, const char *msg)
{
    size_t argc = 8;
    napi_value argv[8];
    napi_value undefined = 0;
    napi_value err = hoa_napi_make_error(env, code, msg);
    memset(argv, 0, sizeof(argv));
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    if (argc > 8) {
        argc = 8;
    }
    napi_get_undefined(env, &undefined);
    if (argc > 0 && hoa_napi_is_function(env, argv[argc - 1])) {
        napi_value args[2];
        args[0] = err;
        args[1] = undefined;
        napi_call_function(env, undefined, argv[argc - 1], 2, args, 0);
        return undefined;
    }
    napi_deferred deferred = 0;
    napi_value promise = 0;
    if (napi_create_promise(env, &deferred, &promise) != napi_ok) {
        return undefined;
    }
    napi_reject_deferred(env, deferred, err);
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

#ifndef HOA_NAPI_DISABLE_AUTOREGISTER
#define HOA_NAPI_REGISTER_MODULE(modname, init_fn)                              \
    static napi_module hoa_napi_module_ = {                                     \
        1, 0, __FILE__, (init_fn), (modname), 0, {0, 0, 0, 0}                   \
    };                                                                          \
    __attribute__((constructor)) static void hoa_napi_autoregister(void)        \
    {                                                                           \
        napi_module_register(&hoa_napi_module_);                                \
    }
#else
#define HOA_NAPI_REGISTER_MODULE(modname, init_fn)                              \
    napi_value HoaTest_##init_fn(napi_env env, napi_value exports)              \
    {                                                                           \
        return (init_fn)(env, exports);                                         \
    }
#endif

#ifdef __cplusplus
}
#endif

#endif
