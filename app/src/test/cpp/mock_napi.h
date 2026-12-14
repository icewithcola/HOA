/*
 * mock_napi.h -- Minimal in-memory NAPI runtime for host unit testing of sensor_napi.c.
 */

#ifndef HOA_MOCK_NAPI_H
#define HOA_MOCK_NAPI_H

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define NAPI_AUTO_LENGTH ((size_t)-1)

typedef struct napi_env__                    *napi_env;
typedef struct napi_value__                  *napi_value;
typedef struct napi_ref__                    *napi_ref;
typedef struct napi_deferred__               *napi_deferred;
typedef struct napi_callback_info__          *napi_callback_info;
typedef struct napi_threadsafe_function__    *napi_threadsafe_function;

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
    napi_bigint_expected,
    napi_date_expected,
    napi_arraybuffer_expected,
    napi_detachable_arraybuffer_expected,
    napi_would_deadlock,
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
    napi_bigint,
} napi_valuetype;

typedef enum {
    napi_default = 0,
    napi_writable = 1 << 0,
    napi_enumerable = 1 << 1,
    napi_configurable = 1 << 2,
    napi_static = 1 << 10,
    napi_default_method = napi_writable | napi_configurable,
    napi_default_jsproperty = napi_writable | napi_enumerable | napi_configurable,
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
    napi_tsfn_nonblocking = 0,
    napi_tsfn_blocking = 1,
} napi_threadsafe_function_call_mode;

typedef enum {
    napi_tsfn_release = 0,
    napi_tsfn_abort = 1,
} napi_threadsafe_function_release_mode;

typedef struct napi_module {
    int nm_version;
    unsigned int nm_flags;
    const char *nm_filename;
    napi_addon_register_func nm_register_func;
    const char *nm_modname;
    void *nm_priv;
    void *reserved[4];
} napi_module;

typedef struct MockProp {
    char *key;
    napi_value val;
    napi_callback getter;
    void *getter_data;
    struct MockProp *next;
} MockProp;

struct napi_value__ {
    napi_valuetype type;
    double num_val;
    int64_t bigint_val;
    int bool_val;
    char *str_val;
    MockProp *props;
    napi_value *elems;
    size_t elem_len;
    int is_array;
    void *wrapped;
    napi_finalize finalize_cb;
    void *finalize_hint;
    napi_callback fn;
    void *fn_data;
    int is_promise;
    int promise_resolved;
    int promise_rejected;
    napi_value promise_result;
};

struct napi_ref__ {
    napi_value val;
    uint32_t count;
};

struct napi_deferred__ {
    napi_value promise;
};

struct napi_callback_info__ {
    size_t argc;
    napi_value *argv;
    napi_value this_arg;
    void *data;
};

typedef struct MockTsfnItem {
    void *data;
    struct MockTsfnItem *next;
} MockTsfnItem;

struct napi_threadsafe_function__ {
    pthread_mutex_t mu;
    napi_env env;
    napi_value js_cb;
    void *finalize_data;
    napi_finalize finalize_cb;
    void *context;
    napi_threadsafe_function_call_js call_js;
    int released;
    int aborted;
    MockTsfnItem *head;
    MockTsfnItem *tail;
    struct napi_threadsafe_function__ *next;
};

typedef struct MockCleanupHook {
    void (*fun)(void *arg);
    void *arg;
    struct MockCleanupHook *next;
} MockCleanupHook;

typedef struct MockValueNode {
    napi_value val;
    struct MockValueNode *next;
} MockValueNode;

struct napi_env__ {
    napi_value undef_val;
    napi_value null_val;
    napi_value last_exception;
    MockValueNode *all_values;
    napi_threadsafe_function tsfns;
    MockCleanupHook *cleanups;
};

static inline char *mock_strdup(const char *s)
{
    size_t len = strlen(s);
    char *out = (char *)malloc(len + 1);
    if (out) memcpy(out, s, len + 1);
    return out;
}

static inline napi_value mock_alloc_val(napi_env env, napi_valuetype type)
{
    napi_value v = (napi_value)calloc(1, sizeof(struct napi_value__));
    v->type = type;
    if (env) {
        MockValueNode *n = (MockValueNode *)calloc(1, sizeof(MockValueNode));
        n->val = v;
        n->next = env->all_values;
        env->all_values = n;
    }
    return v;
}

static inline napi_env mock_napi_create_env(void)
{
    napi_env env = (napi_env)calloc(1, sizeof(struct napi_env__));
    env->undef_val = mock_alloc_val(env, napi_undefined);
    env->null_val = mock_alloc_val(env, napi_null);
    return env;
}

static inline void mock_napi_pump(napi_env env)
{
    int progress = 1;
    while (progress) {
        progress = 0;
        napi_threadsafe_function prev = NULL;
        napi_threadsafe_function cur = env->tsfns;
        while (cur) {
            pthread_mutex_lock(&cur->mu);
            MockTsfnItem *item = cur->head;
            if (item) {
                cur->head = item->next;
                if (!cur->head) cur->tail = NULL;
            }
            int aborted = cur->aborted;
            int released = cur->released;
            int empty = (cur->head == NULL);
            napi_threadsafe_function_call_js call_js = cur->call_js;
            napi_value js_cb = cur->js_cb;
            void *ctx = cur->context;
            pthread_mutex_unlock(&cur->mu);

            if (item) {
                progress = 1;
                if (!aborted && call_js) {
                    call_js(env, js_cb, ctx, item->data);
                } else {
                    free(item->data);
                }
                free(item);
                continue;
            }

            if (released && empty) {
                napi_threadsafe_function next = cur->next;
                if (prev) prev->next = next;
                else env->tsfns = next;

                if (cur->finalize_cb) {
                    cur->finalize_cb(env, cur->finalize_data, NULL);
                }
                pthread_mutex_destroy(&cur->mu);
                free(cur);
                cur = next;
                progress = 1;
                continue;
            }

            prev = cur;
            cur = cur->next;
        }
    }
}

static inline void mock_napi_destroy_env(napi_env env)
{
    MockCleanupHook *ch = env->cleanups;
    while (ch) {
        MockCleanupHook *next = ch->next;
        if (ch->fun) ch->fun(ch->arg);
        free(ch);
        ch = next;
    }
    env->cleanups = NULL;

    mock_napi_pump(env);

    MockValueNode *vn = env->all_values;
    while (vn) {
        MockValueNode *next = vn->next;
        napi_value v = vn->val;
        if (v->wrapped && v->finalize_cb) {
            v->finalize_cb(env, v->wrapped, v->finalize_hint);
        }
        free(v->str_val);
        MockProp *p = v->props;
        while (p) {
            MockProp *pn = p->next;
            free(p->key);
            free(p);
            p = pn;
        }
        free(v->elems);
        free(v);
        free(vn);
        vn = next;
    }
    free(env);
}

static inline napi_status napi_get_cb_info(
    napi_env env, napi_callback_info cbinfo, size_t *argc, napi_value *argv,
    napi_value *this_arg, void **data)
{
    (void)env;
    if (!cbinfo) return napi_invalid_arg;
    if (argc && argv) {
        size_t n = *argc < cbinfo->argc ? *argc : cbinfo->argc;
        for (size_t i = 0; i < n; i++) argv[i] = cbinfo->argv[i];
        *argc = cbinfo->argc;
    } else if (argc) {
        *argc = cbinfo->argc;
    }
    if (this_arg) *this_arg = cbinfo->this_arg;
    if (data) *data = cbinfo->data;
    return napi_ok;
}

static inline napi_status napi_get_undefined(napi_env env, napi_value *result)
{
    *result = env->undef_val;
    return napi_ok;
}

static inline napi_status napi_get_null(napi_env env, napi_value *result)
{
    *result = env->null_val;
    return napi_ok;
}

static inline napi_status napi_get_boolean(napi_env env, int value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_boolean);
    v->bool_val = value ? 1 : 0;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_int32(napi_env env, int32_t value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_number);
    v->num_val = (double)value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_uint32(napi_env env, uint32_t value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_number);
    v->num_val = (double)value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_bigint_int64(napi_env env, int64_t value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_bigint);
    v->bigint_val = value;
    v->num_val = (double)value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_bigint_uint64(napi_env env, uint64_t value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_bigint);
    v->bigint_val = (int64_t)value;
    v->num_val = (double)value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_int64(napi_env env, int64_t value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_number);
    v->num_val = (double)value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_double(napi_env env, double value, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_number);
    v->num_val = value;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_string_utf8(
    napi_env env, const char *str, size_t length, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_string);
    if (!str) {
        v->str_val = mock_strdup("");
    } else if (length == NAPI_AUTO_LENGTH) {
        v->str_val = mock_strdup(str);
    } else {
        v->str_val = (char *)calloc(length + 1, 1);
        memcpy(v->str_val, str, length);
    }
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_object(napi_env env, napi_value *result)
{
    *result = mock_alloc_val(env, napi_object);
    return napi_ok;
}

static inline napi_status napi_create_array(napi_env env, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_object);
    v->is_array = 1;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_create_array_with_length(
    napi_env env, size_t length, napi_value *result)
{
    napi_value v = mock_alloc_val(env, napi_object);
    v->is_array = 1;
    v->elem_len = length;
    v->elems = length > 0 ? (napi_value *)calloc(length, sizeof(napi_value)) : NULL;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_is_array(napi_env env, napi_value value, int *result)
{
    (void)env;
    if (!result) return napi_invalid_arg;
    *result = (value && value->is_array) ? 1 : 0;
    return napi_ok;
}

static inline napi_status napi_get_array_length(napi_env env, napi_value value, uint32_t *result)
{
    (void)env;
    if (!value || !value->is_array || !result) return napi_invalid_arg;
    *result = (uint32_t)value->elem_len;
    return napi_ok;
}

static inline napi_status napi_get_element(
    napi_env env, napi_value object, uint32_t index, napi_value *result)
{
    if (!object || !result) return napi_invalid_arg;
    *result = (index < object->elem_len && object->elems[index]) ? object->elems[index] : env->undef_val;
    return napi_ok;
}

static inline napi_status napi_set_element(
    napi_env env, napi_value object, uint32_t index, napi_value value)
{
    (void)env;
    if (!object) return napi_invalid_arg;
    object->is_array = 1;
    if (index >= object->elem_len) {
        size_t new_len = (size_t)index + 1;
        napi_value *ne = (napi_value *)realloc(object->elems, new_len * sizeof(napi_value));
        if (!ne) return napi_generic_failure;
        for (size_t i = object->elem_len; i < new_len; i++) ne[i] = NULL;
        object->elems = ne;
        object->elem_len = new_len;
    }
    object->elems[index] = value;
    return napi_ok;
}

static inline napi_status napi_create_function(
    napi_env env, const char *utf8name, size_t length, napi_callback cb,
    void *data, napi_value *result)
{
    (void)utf8name;
    (void)length;
    napi_value v = mock_alloc_val(env, napi_function);
    v->fn = cb;
    v->fn_data = data;
    *result = v;
    return napi_ok;
}

static inline napi_status napi_set_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value value)
{
    (void)env;
    if (!object || !utf8name) return napi_invalid_arg;
    for (MockProp *p = object->props; p; p = p->next) {
        if (strcmp(p->key, utf8name) == 0) {
            p->val = value;
            return napi_ok;
        }
    }
    MockProp *np = (MockProp *)calloc(1, sizeof(MockProp));
    np->key = mock_strdup(utf8name);
    np->val = value;
    np->next = object->props;
    object->props = np;
    return napi_ok;
}

static inline napi_status napi_get_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value *result)
{
    if (!object || !utf8name) return napi_invalid_arg;
    for (MockProp *p = object->props; p; p = p->next) {
        if (strcmp(p->key, utf8name) == 0) {
            if (p->getter) {
                struct napi_callback_info__ info;
                memset(&info, 0, sizeof(info));
                info.this_arg = object;
                info.data = p->getter_data;
                napi_value gv = p->getter(env, &info);
                *result = gv ? gv : env->undef_val;
            } else {
                *result = p->val;
            }
            return napi_ok;
        }
    }
    *result = env->undef_val;
    return napi_ok;
}

static inline napi_status napi_define_properties(
    napi_env env, napi_value object, size_t property_count,
    const napi_property_descriptor *properties)
{
    if (!object || (!properties && property_count > 0)) return napi_invalid_arg;
    for (size_t i = 0; i < property_count; i++) {
        const napi_property_descriptor *d = &properties[i];
        if (!d->utf8name) continue;
        MockProp *target = NULL;
        for (MockProp *p = object->props; p; p = p->next) {
            if (strcmp(p->key, d->utf8name) == 0) { target = p; break; }
        }
        if (!target) {
            target = (MockProp *)calloc(1, sizeof(MockProp));
            target->key = mock_strdup(d->utf8name);
            target->next = object->props;
            object->props = target;
        }
        if (d->method) {
            napi_value fn = NULL;
            napi_create_function(env, d->utf8name, NAPI_AUTO_LENGTH, d->method, d->data, &fn);
            target->val = fn;
        } else if (d->getter) {
            target->getter = d->getter;
            target->getter_data = d->data;
        } else {
            target->val = d->value ? d->value : env->undef_val;
        }
    }
    return napi_ok;
}

static inline napi_status napi_has_named_property(
    napi_env env, napi_value object, const char *utf8name, int *result)
{
    (void)env;
    *result = 0;
    if (!object || !utf8name) return napi_invalid_arg;
    for (MockProp *p = object->props; p; p = p->next) {
        if (strcmp(p->key, utf8name) == 0) {
            *result = 1;
            return napi_ok;
        }
    }
    return napi_ok;
}

static inline napi_status napi_typeof(napi_env env, napi_value value, napi_valuetype *result)
{
    (void)env;
    *result = value ? value->type : napi_undefined;
    return napi_ok;
}

static inline napi_status napi_get_value_bool(napi_env env, napi_value value, int *result)
{
    (void)env;
    if (!value || value->type != napi_boolean) return napi_boolean_expected;
    *result = value->bool_val ? 1 : 0;
    return napi_ok;
}

static inline napi_status napi_get_value_int32(napi_env env, napi_value value, int32_t *result)
{
    (void)env;
    if (!value || value->type != napi_number) return napi_number_expected;
    *result = (int32_t)value->num_val;
    return napi_ok;
}

static inline napi_status napi_get_value_uint32(napi_env env, napi_value value, uint32_t *result)
{
    (void)env;
    if (!value || value->type != napi_number) return napi_number_expected;
    *result = (uint32_t)value->num_val;
    return napi_ok;
}

static inline napi_status napi_get_value_int64(napi_env env, napi_value value, int64_t *result)
{
    (void)env;
    if (!value || (value->type != napi_number && value->type != napi_bigint)) return napi_number_expected;
    *result = (value->type == napi_bigint) ? value->bigint_val : (int64_t)value->num_val;
    return napi_ok;
}

static inline napi_status napi_get_value_double(napi_env env, napi_value value, double *result)
{
    (void)env;
    if (!value || value->type != napi_number) return napi_number_expected;
    *result = value->num_val;
    return napi_ok;
}

static inline napi_status napi_get_value_string_utf8(
    napi_env env, napi_value value, char *buf, size_t bufsize, size_t *result)
{
    (void)env;
    if (!value || value->type != napi_string) return napi_string_expected;
    const char *s = value->str_val ? value->str_val : "";
    size_t len = strlen(s);
    if (buf && bufsize > 0) {
        size_t copy = len < bufsize - 1 ? len : bufsize - 1;
        memcpy(buf, s, copy);
        buf[copy] = '\0';
        if (result) *result = copy;
    } else if (result) {
        *result = len;
    }
    return napi_ok;
}

static inline napi_status napi_strict_equals(
    napi_env env, napi_value lhs, napi_value rhs, int *result)
{
    (void)env;
    *result = (lhs == rhs) ? 1 : 0;
    return napi_ok;
}

static inline napi_status napi_call_function(
    napi_env env, napi_value recv, napi_value func, size_t argc,
    const napi_value *argv, napi_value *result)
{
    if (!func || func->type != napi_function || !func->fn) return napi_function_expected;
    struct napi_callback_info__ info;
    info.argc = argc;
    info.argv = (napi_value *)argv;
    info.this_arg = recv;
    info.data = func->fn_data;
    napi_value r = func->fn(env, &info);
    if (result) *result = r ? r : env->undef_val;
    return napi_ok;
}

static inline napi_status napi_create_reference(
    napi_env env, napi_value value, uint32_t initial_refcount, napi_ref *result)
{
    (void)env;
    napi_ref r = (napi_ref)calloc(1, sizeof(struct napi_ref__));
    r->val = value;
    r->count = initial_refcount;
    *result = r;
    return napi_ok;
}

static inline napi_status napi_delete_reference(napi_env env, napi_ref ref)
{
    (void)env;
    free(ref);
    return napi_ok;
}

static inline napi_status napi_get_reference_value(
    napi_env env, napi_ref ref, napi_value *result)
{
    (void)env;
    if (!ref) return napi_invalid_arg;
    *result = ref->val;
    return napi_ok;
}

static inline napi_status napi_wrap(
    napi_env env, napi_value js_object, void *native_object,
    napi_finalize finalize_cb, void *finalize_hint, napi_ref *result)
{
    (void)env;
    if (!js_object) return napi_invalid_arg;
    js_object->wrapped = native_object;
    js_object->finalize_cb = finalize_cb;
    js_object->finalize_hint = finalize_hint;
    if (result) {
        napi_create_reference(env, js_object, 1, result);
    }
    return napi_ok;
}

static inline napi_status napi_unwrap(napi_env env, napi_value js_object, void **result)
{
    (void)env;
    if (!js_object || !result) return napi_invalid_arg;
    *result = js_object->wrapped;
    return js_object->wrapped ? napi_ok : napi_invalid_arg;
}

static inline napi_status napi_create_promise(
    napi_env env, napi_deferred *deferred, napi_value *promise)
{
    napi_value p = mock_alloc_val(env, napi_object);
    p->is_promise = 1;
    napi_deferred d = (napi_deferred)calloc(1, sizeof(struct napi_deferred__));
    d->promise = p;
    *deferred = d;
    *promise = p;
    return napi_ok;
}

static inline napi_status napi_resolve_deferred(
    napi_env env, napi_deferred deferred, napi_value resolution)
{
    (void)env;
    if (!deferred) return napi_invalid_arg;
    deferred->promise->promise_resolved = 1;
    deferred->promise->promise_result = resolution;
    free(deferred);
    return napi_ok;
}

static inline napi_status napi_reject_deferred(
    napi_env env, napi_deferred deferred, napi_value rejection)
{
    (void)env;
    if (!deferred) return napi_invalid_arg;
    deferred->promise->promise_rejected = 1;
    deferred->promise->promise_result = rejection;
    free(deferred);
    return napi_ok;
}

static inline napi_status napi_create_error(
    napi_env env, napi_value code, napi_value msg, napi_value *result)
{
    napi_value err = mock_alloc_val(env, napi_object);
    if (code) napi_set_named_property(env, err, "code", code);
    if (msg) napi_set_named_property(env, err, "message", msg);
    *result = err;
    return napi_ok;
}

static inline napi_status napi_create_type_error(
    napi_env env, napi_value code, napi_value msg, napi_value *result)
{
    return napi_create_error(env, code, msg, result);
}

static inline napi_status napi_throw(napi_env env, napi_value error)
{
    env->last_exception = error;
    return napi_ok;
}

static inline napi_status napi_throw_error(napi_env env, const char *code, const char *msg)
{
    napi_value c = NULL, m = NULL, err = NULL;
    if (code) napi_create_string_utf8(env, code, NAPI_AUTO_LENGTH, &c);
    if (msg) napi_create_string_utf8(env, msg, NAPI_AUTO_LENGTH, &m);
    napi_create_error(env, c, m, &err);
    return napi_throw(env, err);
}

static inline napi_status napi_throw_type_error(napi_env env, const char *code, const char *msg)
{
    return napi_throw_error(env, code, msg);
}

static inline napi_status napi_throw_business_error(napi_env env, int32_t error_code, const char *msg)
{
    napi_value c = NULL, m = NULL, err = NULL;
    napi_create_int32(env, error_code, &c);
    if (msg) napi_create_string_utf8(env, msg, NAPI_AUTO_LENGTH, &m);
    napi_create_error(env, c, m, &err);
    return napi_throw(env, err);
}

static inline napi_status napi_create_threadsafe_function(
    napi_env env, napi_value func, napi_value async_resource,
    napi_value async_resource_name, size_t max_queue_size,
    size_t initial_thread_count, void *thread_finalize_data,
    napi_finalize thread_finalize_cb, void *context,
    napi_threadsafe_function_call_js call_js_func,
    napi_threadsafe_function *result)
{
    (void)async_resource;
    (void)async_resource_name;
    (void)max_queue_size;
    (void)initial_thread_count;
    napi_threadsafe_function tsfn =
        (napi_threadsafe_function)calloc(1, sizeof(struct napi_threadsafe_function__));
    pthread_mutex_init(&tsfn->mu, NULL);
    tsfn->env = env;
    tsfn->js_cb = func;
    tsfn->finalize_data = thread_finalize_data;
    tsfn->finalize_cb = thread_finalize_cb;
    tsfn->context = context;
    tsfn->call_js = call_js_func;
    tsfn->next = env->tsfns;
    env->tsfns = tsfn;
    *result = tsfn;
    return napi_ok;
}

static inline napi_status napi_call_threadsafe_function(
    napi_threadsafe_function func, void *data,
    napi_threadsafe_function_call_mode is_blocking)
{
    (void)is_blocking;
    if (!func) return napi_invalid_arg;
    pthread_mutex_lock(&func->mu);
    if (func->released || func->aborted) {
        pthread_mutex_unlock(&func->mu);
        return napi_closing;
    }
    MockTsfnItem *item = (MockTsfnItem *)calloc(1, sizeof(MockTsfnItem));
    item->data = data;
    if (func->tail) func->tail->next = item;
    else func->head = item;
    func->tail = item;
    pthread_mutex_unlock(&func->mu);
    return napi_ok;
}

static inline napi_status napi_release_threadsafe_function(
    napi_threadsafe_function func, napi_threadsafe_function_release_mode mode)
{
    if (!func) return napi_invalid_arg;
    pthread_mutex_lock(&func->mu);
    func->released = 1;
    if (mode == napi_tsfn_abort) func->aborted = 1;
    pthread_mutex_unlock(&func->mu);
    return napi_ok;
}

static inline napi_status napi_add_env_cleanup_hook(
    napi_env env, void (*fun)(void *arg), void *arg)
{
    MockCleanupHook *ch = (MockCleanupHook *)calloc(1, sizeof(MockCleanupHook));
    ch->fun = fun;
    ch->arg = arg;
    ch->next = env->cleanups;
    env->cleanups = ch;
    return napi_ok;
}

static inline napi_status napi_remove_env_cleanup_hook(
    napi_env env, void (*fun)(void *arg), void *arg)
{
    MockCleanupHook **pp = &env->cleanups;
    while (*pp) {
        if ((*pp)->fun == fun && (*pp)->arg == arg) {
            MockCleanupHook *cur = *pp;
            *pp = cur->next;
            free(cur);
            return napi_ok;
        }
        pp = &(*pp)->next;
    }
    return napi_ok;
}

#endif /* HOA_MOCK_NAPI_H */
