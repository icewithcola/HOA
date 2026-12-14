/*
 * sensor_napi.c -- OpenHarmony @ohos.sensor NAPI module (libsensor_napi.so).
 *
 * Registers NAPI module "sensor" so HAPs importing from '@ohos.sensor' or
 * '@kit.SensorServiceKit' can subscribe to ACCELEROMETER (1), GYROSCOPE (2),
 * and ORIENTATION (256) and query sensor metadata.
 */

#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sensors/hoa_sensor_internal.h"

#ifdef HOA_SENSOR_NAPI_HOST_TEST
#include "mock_napi.h"
#else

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

extern void napi_module_register(napi_module *mod);
extern napi_status napi_get_cb_info(
    napi_env env, napi_callback_info cbinfo, size_t *argc, napi_value *argv,
    napi_value *this_arg, void **data);
extern napi_status napi_get_undefined(napi_env env, napi_value *result);
extern napi_status napi_get_boolean(napi_env env, int value, napi_value *result);
extern napi_status napi_create_int32(napi_env env, int32_t value, napi_value *result);
extern napi_status napi_create_int64(napi_env env, int64_t value, napi_value *result);
extern napi_status napi_create_double(napi_env env, double value, napi_value *result);
extern napi_status napi_create_string_utf8(
    napi_env env, const char *str, size_t length, napi_value *result);
extern napi_status napi_create_object(napi_env env, napi_value *result);
extern napi_status napi_create_array_with_length(
    napi_env env, size_t length, napi_value *result);
extern napi_status napi_set_element(
    napi_env env, napi_value object, uint32_t index, napi_value value);
extern napi_status napi_create_function(
    napi_env env, const char *utf8name, size_t length, napi_callback cb,
    void *data, napi_value *result);
extern napi_status napi_set_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value value);
extern napi_status napi_get_named_property(
    napi_env env, napi_value object, const char *utf8name, napi_value *result);
extern napi_status napi_has_named_property(
    napi_env env, napi_value object, const char *utf8name, int *result);
extern napi_status napi_typeof(napi_env env, napi_value value, napi_valuetype *result);
extern napi_status napi_get_value_int32(napi_env env, napi_value value, int32_t *result);
extern napi_status napi_get_value_int64(napi_env env, napi_value value, int64_t *result);
extern napi_status napi_get_value_string_utf8(
    napi_env env, napi_value value, char *buf, size_t bufsize, size_t *result);
extern napi_status napi_strict_equals(
    napi_env env, napi_value lhs, napi_value rhs, int *result);
extern napi_status napi_call_function(
    napi_env env, napi_value recv, napi_value func, size_t argc,
    const napi_value *argv, napi_value *result);
extern napi_status napi_create_reference(
    napi_env env, napi_value value, uint32_t initial_refcount, napi_ref *result);
extern napi_status napi_delete_reference(napi_env env, napi_ref ref);
extern napi_status napi_get_reference_value(
    napi_env env, napi_ref ref, napi_value *result);
extern napi_status napi_create_promise(
    napi_env env, napi_deferred *deferred, napi_value *promise);
extern napi_status napi_resolve_deferred(
    napi_env env, napi_deferred deferred, napi_value resolution);
extern napi_status napi_reject_deferred(
    napi_env env, napi_deferred deferred, napi_value rejection);
extern napi_status napi_create_error(
    napi_env env, napi_value code, napi_value msg, napi_value *result);
extern napi_status napi_throw(napi_env env, napi_value error);
extern napi_status napi_create_threadsafe_function(
    napi_env env, napi_value func, napi_value async_resource,
    napi_value async_resource_name, size_t max_queue_size,
    size_t initial_thread_count, void *thread_finalize_data,
    napi_finalize thread_finalize_cb, void *context,
    napi_threadsafe_function_call_js call_js_func,
    napi_threadsafe_function *result);
extern napi_status napi_call_threadsafe_function(
    napi_threadsafe_function func, void *data,
    napi_threadsafe_function_call_mode is_blocking);
extern napi_status napi_release_threadsafe_function(
    napi_threadsafe_function func, napi_threadsafe_function_release_mode mode);
extern napi_status napi_add_env_cleanup_hook(
    napi_env env, void (*fun)(void *arg), void *arg);
extern napi_status napi_remove_env_cleanup_hook(
    napi_env env, void (*fun)(void *arg), void *arg);

#endif /* HOA_SENSOR_NAPI_HOST_TEST */

#define ERR_INVALID_PARAM        401
#define ERR_SENSOR_UNSUPPORTED   14500102
#define DEFAULT_NAPI_INTERVAL_NS 200000000LL

typedef struct {
    Sensor_Type     type;
    int64_t         timestamp_ns;
    Sensor_Accuracy accuracy;
    uint32_t        data_len;
    float           data[HOA_SENSOR_MAX_DATA_LEN];
} NapiEventPayload;

typedef struct NapiSensorSub {
    napi_env                 env;
    Sensor_Type              type;
    uint64_t                 bridge_sub_id;
    napi_ref                 cb_ref;
    napi_threadsafe_function tsfn;
    int                      once;
    int                      cancelled;
    struct NapiSensorSub    *next;
} NapiSensorSub;

static pthread_mutex_t g_napi_mutex = PTHREAD_MUTEX_INITIALIZER;
static NapiSensorSub  *g_napi_subs = NULL;

/* ── Helpers ─────────────────────────────────────────────────────────── */

static napi_value create_business_error(napi_env env, int32_t code, const char *message)
{
    napi_value code_num = NULL;
    napi_value msg_val = NULL;
    napi_value err = NULL;
    napi_create_int32(env, code, &code_num);
    napi_create_string_utf8(env, message ? message : "Sensor error", NAPI_AUTO_LENGTH, &msg_val);
    napi_create_error(env, NULL, msg_val, &err);
    if (err && code_num) {
        napi_set_named_property(env, err, "code", code_num);
    }
    return err;
}

static void throw_business_error(napi_env env, int32_t code, const char *message)
{
    napi_value err = create_business_error(env, code, message);
    if (err) napi_throw(env, err);
}

static napi_value build_sensor_js_object(napi_env env, const HoaSensorMetaInfo *meta)
{
    napi_value obj = NULL;
    napi_value val = NULL;
    napi_create_object(env, &obj);

    napi_create_string_utf8(env, meta->name, NAPI_AUTO_LENGTH, &val);
    napi_set_named_property(env, obj, "sensorName", val);

    napi_create_string_utf8(env, meta->vendor, NAPI_AUTO_LENGTH, &val);
    napi_set_named_property(env, obj, "vendorName", val);

    napi_create_string_utf8(env, meta->firmware_version, NAPI_AUTO_LENGTH, &val);
    napi_set_named_property(env, obj, "firmwareVersion", val);

    napi_create_string_utf8(env, meta->hardware_version, NAPI_AUTO_LENGTH, &val);
    napi_set_named_property(env, obj, "hardwareVersion", val);

    napi_create_int32(env, (int32_t)meta->type, &val);
    napi_set_named_property(env, obj, "sensorId", val);

    napi_create_double(env, (double)meta->max_range, &val);
    napi_set_named_property(env, obj, "maxRange", val);

    napi_create_int64(env, meta->min_sampling_ns, &val);
    napi_set_named_property(env, obj, "minSamplePeriod", val);

    napi_create_int64(env, meta->max_sampling_ns, &val);
    napi_set_named_property(env, obj, "maxSamplePeriod", val);

    napi_create_double(env, (double)meta->resolution, &val);
    napi_set_named_property(env, obj, "precision", val);

    napi_create_double(env, (double)meta->power, &val);
    napi_set_named_property(env, obj, "power", val);

    return obj;
}

static napi_value build_response_js_object(napi_env env, const NapiEventPayload *ev)
{
    napi_value obj = NULL;
    napi_value val = NULL;
    napi_create_object(env, &obj);

    double v0 = ev->data_len > 0 ? (double)ev->data[0] : 0.0;
    double v1 = ev->data_len > 1 ? (double)ev->data[1] : 0.0;
    double v2 = ev->data_len > 2 ? (double)ev->data[2] : 0.0;

    if (ev->type == SENSOR_TYPE_ORIENTATION) {
        napi_create_double(env, v0, &val);
        napi_set_named_property(env, obj, "alpha", val);

        napi_create_double(env, v1, &val);
        napi_set_named_property(env, obj, "beta", val);

        napi_create_double(env, v2, &val);
        napi_set_named_property(env, obj, "gamma", val);
    } else {
        napi_create_double(env, v0, &val);
        napi_set_named_property(env, obj, "x", val);

        napi_create_double(env, v1, &val);
        napi_set_named_property(env, obj, "y", val);

        napi_create_double(env, v2, &val);
        napi_set_named_property(env, obj, "z", val);
    }

    napi_create_int64(env, ev->timestamp_ns, &val);
    napi_set_named_property(env, obj, "timestamp", val);

    napi_create_int32(env, (int32_t)ev->accuracy, &val);
    napi_set_named_property(env, obj, "accuracy", val);

    return obj;
}

static int64_t parse_interval_option(napi_env env, napi_value options)
{
    if (!options) return DEFAULT_NAPI_INTERVAL_NS;
    napi_valuetype t = napi_undefined;
    if (napi_typeof(env, options, &t) != napi_ok || t != napi_object) {
        return DEFAULT_NAPI_INTERVAL_NS;
    }

    int has_interval = 0;
    if (napi_has_named_property(env, options, "interval", &has_interval) != napi_ok || !has_interval) {
        return DEFAULT_NAPI_INTERVAL_NS;
    }

    napi_value iv = NULL;
    if (napi_get_named_property(env, options, "interval", &iv) != napi_ok || !iv) {
        return DEFAULT_NAPI_INTERVAL_NS;
    }

    napi_valuetype iv_type = napi_undefined;
    if (napi_typeof(env, iv, &iv_type) != napi_ok) {
        return DEFAULT_NAPI_INTERVAL_NS;
    }
    if (iv_type == napi_number) {
        int64_t v = DEFAULT_NAPI_INTERVAL_NS;
        if (napi_get_value_int64(env, iv, &v) == napi_ok && v > 0) {
            return v;
        }
    } else if (iv_type == napi_string) {
        char buf[32] = {0};
        size_t len = 0;
        if (napi_get_value_string_utf8(env, iv, buf, sizeof(buf), &len) == napi_ok) {
            if (strcmp(buf, "game") == 0) return 20000000LL;
            if (strcmp(buf, "ui") == 0) return 60000000LL;
            if (strcmp(buf, "normal") == 0) return 200000000LL;
        }
    }
    return DEFAULT_NAPI_INTERVAL_NS;
}

static void remove_sub_from_list_locked(NapiSensorSub *target)
{
    NapiSensorSub **pp = &g_napi_subs;
    while (*pp) {
        if (*pp == target) {
            *pp = target->next;
            target->next = NULL;
            return;
        }
        pp = &(*pp)->next;
    }
}

/* ── Thread-safe function callbacks ──────────────────────────────────── */

static void tsfn_finalize(napi_env env, void *finalize_data, void *finalize_hint)
{
    (void)finalize_hint;
    NapiSensorSub *sub = (NapiSensorSub *)finalize_data;
    if (!sub) return;
    if (env && sub->cb_ref) {
        napi_delete_reference(env, sub->cb_ref);
        sub->cb_ref = NULL;
    }
    free(sub);
}

static void on_sensor_bridge_event(Sensor_Event *event, void *user_data)
{
    NapiSensorSub *sub = (NapiSensorSub *)user_data;
    if (!sub || !event) return;
    if (__atomic_load_n(&sub->cancelled, __ATOMIC_ACQUIRE)) return;

    NapiEventPayload *payload = (NapiEventPayload *)calloc(1, sizeof(NapiEventPayload));
    if (!payload) return;

    OH_SensorEvent_GetType(event, &payload->type);
    OH_SensorEvent_GetTimestamp(event, &payload->timestamp_ns);
    OH_SensorEvent_GetAccuracy(event, &payload->accuracy);

    float *data = NULL;
    uint32_t data_len = 0;
    if (OH_SensorEvent_GetData(event, &data, &data_len) == SENSOR_SUCCESS && data) {
        uint32_t copy_len = data_len < HOA_SENSOR_MAX_DATA_LEN ? data_len : HOA_SENSOR_MAX_DATA_LEN;
        payload->data_len = copy_len;
        for (uint32_t i = 0; i < copy_len; i++) {
            payload->data[i] = data[i];
        }
    }

    if (__atomic_load_n(&sub->cancelled, __ATOMIC_ACQUIRE)) {
        free(payload);
        return;
    }

    if (napi_call_threadsafe_function(sub->tsfn, payload, napi_tsfn_nonblocking) != napi_ok) {
        free(payload);
    }
}

static void call_js_sensor_event(napi_env env, napi_value js_cb, void *context, void *data)
{
    NapiSensorSub *sub = (NapiSensorSub *)context;
    NapiEventPayload *payload = (NapiEventPayload *)data;
    if (!payload) return;

    if (env && sub && !__atomic_load_n(&sub->cancelled, __ATOMIC_ACQUIRE)) {
        napi_value cb = js_cb;
        if (!cb && sub->cb_ref) {
            napi_get_reference_value(env, sub->cb_ref, &cb);
        }
        if (cb) {
            napi_value undef = NULL;
            napi_value resp = build_response_js_object(env, payload);
            napi_value rval = NULL;
            napi_get_undefined(env, &undef);
            napi_call_function(env, undef, cb, 1, &resp, &rval);
        }

        if (sub->once) {
            pthread_mutex_lock(&g_napi_mutex);
            remove_sub_from_list_locked(sub);
            __atomic_store_n(&sub->cancelled, 1, __ATOMIC_RELEASE);
            pthread_mutex_unlock(&g_napi_mutex);

            napi_release_threadsafe_function(sub->tsfn, napi_tsfn_release);
        }
    }

    free(payload);
}

static void on_env_cleanup(void *arg)
{
    napi_env env = (napi_env)arg;
    NapiSensorSub *to_cancel = NULL;

    pthread_mutex_lock(&g_napi_mutex);
    NapiSensorSub **pp = &g_napi_subs;
    while (*pp) {
        if ((*pp)->env == env) {
            NapiSensorSub *cur = *pp;
            *pp = cur->next;
            __atomic_store_n(&cur->cancelled, 1, __ATOMIC_RELEASE);
            cur->next = to_cancel;
            to_cancel = cur;
        } else {
            pp = &(*pp)->next;
        }
    }
    pthread_mutex_unlock(&g_napi_mutex);

    while (to_cancel) {
        NapiSensorSub *next = to_cancel->next;
        to_cancel->next = NULL;
        hoa_sensor_unsubscribe_ext(to_cancel->bridge_sub_id);
        napi_release_threadsafe_function(to_cancel->tsfn, napi_tsfn_abort);
        to_cancel = next;
    }
}

/* ── NAPI methods ────────────────────────────────────────────────────── */

static napi_value subscribe_common(napi_env env, napi_callback_info info, int once)
{
    size_t argc = 3;
    napi_value args[3] = {NULL, NULL, NULL};
    napi_get_cb_info(env, info, &argc, args, NULL, NULL);

    napi_value undef = NULL;
    napi_get_undefined(env, &undef);

    if (argc < 2) {
        throw_business_error(env, ERR_INVALID_PARAM, "Expected sensorId and callback");
        return undef;
    }

    napi_valuetype t0 = napi_undefined;
    napi_valuetype t1 = napi_undefined;
    napi_typeof(env, args[0], &t0);
    napi_typeof(env, args[1], &t1);
    if (t0 != napi_number || t1 != napi_function) {
        throw_business_error(env, ERR_INVALID_PARAM, "Invalid sensorId or callback type");
        return undef;
    }

    int32_t sensor_id = 0;
    if (napi_get_value_int32(env, args[0], &sensor_id) != napi_ok) {
        throw_business_error(env, ERR_INVALID_PARAM, "Invalid sensorId value");
        return undef;
    }

    HoaSensorMetaInfo meta;
    if (hoa_sensor_get_meta((Sensor_Type)sensor_id, &meta) != SENSOR_SUCCESS) {
        throw_business_error(env, ERR_SENSOR_UNSUPPORTED, "The sensor is not supported");
        return undef;
    }

    int64_t interval_ns = once ? 10000000LL : parse_interval_option(env, argc >= 3 ? args[2] : NULL);

    /* Deduplicate persistent subscriptions for the same (env, sensorId, callback) */
    if (!once) {
        NapiSensorSub *dup = NULL;
        pthread_mutex_lock(&g_napi_mutex);
        for (NapiSensorSub *cur = g_napi_subs; cur != NULL; cur = cur->next) {
            if (cur->env == env &&
                cur->type == (Sensor_Type)sensor_id &&
                !cur->once &&
                !__atomic_load_n(&cur->cancelled, __ATOMIC_ACQUIRE) &&
                cur->cb_ref != NULL) {
                napi_value existing_cb = NULL;
                int equal = 0;
                if (napi_get_reference_value(env, cur->cb_ref, &existing_cb) == napi_ok &&
                    existing_cb &&
                    napi_strict_equals(env, existing_cb, args[1], &equal) == napi_ok &&
                    equal) {
                    dup = cur;
                    break;
                }
            }
        }
        if (dup) {
            remove_sub_from_list_locked(dup);
            __atomic_store_n(&dup->cancelled, 1, __ATOMIC_RELEASE);
        }
        pthread_mutex_unlock(&g_napi_mutex);

        if (dup) {
            hoa_sensor_unsubscribe_ext(dup->bridge_sub_id);
            napi_release_threadsafe_function(dup->tsfn, napi_tsfn_release);
        }
    }

    NapiSensorSub *sub = (NapiSensorSub *)calloc(1, sizeof(NapiSensorSub));
    if (!sub) {
        throw_business_error(env, SENSOR_SERVICE_EXCEPTION, "Out of memory");
        return undef;
    }
    sub->env = env;
    sub->type = (Sensor_Type)sensor_id;
    sub->once = once ? 1 : 0;

    if (napi_create_reference(env, args[1], 1, &sub->cb_ref) != napi_ok) {
        free(sub);
        throw_business_error(env, SENSOR_SERVICE_EXCEPTION, "Failed to reference callback");
        return undef;
    }

    napi_value res_name = NULL;
    napi_create_string_utf8(env, "HOA_Sensor_TSFN", NAPI_AUTO_LENGTH, &res_name);
    if (napi_create_threadsafe_function(
            env, args[1], NULL, res_name,
            0, 1, sub, tsfn_finalize, sub, call_js_sensor_event, &sub->tsfn) != napi_ok) {
        napi_delete_reference(env, sub->cb_ref);
        free(sub);
        throw_business_error(env, SENSOR_SERVICE_EXCEPTION, "Failed to create threadsafe function");
        return undef;
    }

    pthread_mutex_lock(&g_napi_mutex);
    sub->next = g_napi_subs;
    g_napi_subs = sub;
    pthread_mutex_unlock(&g_napi_mutex);

    if (hoa_sensor_subscribe_ext(
            (Sensor_Type)sensor_id, interval_ns, once,
            on_sensor_bridge_event, sub, &sub->bridge_sub_id) != SENSOR_SUCCESS) {
        pthread_mutex_lock(&g_napi_mutex);
        remove_sub_from_list_locked(sub);
        __atomic_store_n(&sub->cancelled, 1, __ATOMIC_RELEASE);
        pthread_mutex_unlock(&g_napi_mutex);

        napi_release_threadsafe_function(sub->tsfn, napi_tsfn_abort);
        throw_business_error(env, SENSOR_SERVICE_EXCEPTION, "Failed to subscribe sensor");
        return undef;
    }

    return undef;
}

static napi_value JsSensorOn(napi_env env, napi_callback_info info)
{
    return subscribe_common(env, info, 0);
}

static napi_value JsSensorOnce(napi_env env, napi_callback_info info)
{
    return subscribe_common(env, info, 1);
}

static napi_value JsSensorOff(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value args[2] = {NULL, NULL};
    napi_get_cb_info(env, info, &argc, args, NULL, NULL);

    napi_value undef = NULL;
    napi_get_undefined(env, &undef);

    if (argc < 1) {
        throw_business_error(env, ERR_INVALID_PARAM, "Expected sensorId");
        return undef;
    }

    napi_valuetype t0 = napi_undefined;
    napi_typeof(env, args[0], &t0);
    if (t0 != napi_number) {
        throw_business_error(env, ERR_INVALID_PARAM, "sensorId must be a number");
        return undef;
    }

    int32_t sensor_id = 0;
    if (napi_get_value_int32(env, args[0], &sensor_id) != napi_ok) {
        throw_business_error(env, ERR_INVALID_PARAM, "Invalid sensorId");
        return undef;
    }

    int has_cb = 0;
    if (argc >= 2 && args[1]) {
        napi_valuetype t1 = napi_undefined;
        napi_typeof(env, args[1], &t1);
        if (t1 == napi_function) {
            has_cb = 1;
        } else if (t1 != napi_undefined && t1 != napi_null) {
            throw_business_error(env, ERR_INVALID_PARAM, "callback must be a function");
            return undef;
        }
    }

    NapiSensorSub *removed = NULL;

    pthread_mutex_lock(&g_napi_mutex);
    NapiSensorSub **pp = &g_napi_subs;
    while (*pp) {
        NapiSensorSub *cur = *pp;
        int match = (cur->env == env && cur->type == (Sensor_Type)sensor_id);
        if (match && has_cb) {
            int eq = 0;
            napi_value existing_cb = NULL;
            if (cur->cb_ref &&
                napi_get_reference_value(env, cur->cb_ref, &existing_cb) == napi_ok &&
                existing_cb) {
                napi_strict_equals(env, existing_cb, args[1], &eq);
            }
            match = eq;
        }
        if (match) {
            *pp = cur->next;
            __atomic_store_n(&cur->cancelled, 1, __ATOMIC_RELEASE);
            cur->next = removed;
            removed = cur;
        } else {
            pp = &cur->next;
        }
    }
    pthread_mutex_unlock(&g_napi_mutex);

    while (removed) {
        NapiSensorSub *next = removed->next;
        removed->next = NULL;
        hoa_sensor_unsubscribe_ext(removed->bridge_sub_id);
        napi_release_threadsafe_function(removed->tsfn, napi_tsfn_release);
        removed = next;
    }

    return undef;
}

static napi_value build_sensor_list_js(napi_env env)
{
    HoaSensorMetaInfo metas[8];
    uint32_t count = 8;
    if (hoa_sensor_get_meta_list(metas, &count) != SENSOR_SUCCESS) {
        count = 0;
    }
    napi_value arr = NULL;
    napi_create_array_with_length(env, count, &arr);
    for (uint32_t i = 0; i < count; i++) {
        napi_set_element(env, arr, i, build_sensor_js_object(env, &metas[i]));
    }
    return arr;
}

static napi_value JsGetSensorListSync(napi_env env, napi_callback_info info)
{
    (void)info;
    return build_sensor_list_js(env);
}

static napi_value JsGetSensorList(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value args[1] = {NULL};
    napi_get_cb_info(env, info, &argc, args, NULL, NULL);

    napi_value list = build_sensor_list_js(env);

    if (argc >= 1 && args[0]) {
        napi_valuetype t0 = napi_undefined;
        napi_typeof(env, args[0], &t0);
        if (t0 == napi_function) {
            napi_value undef = NULL;
            napi_value cb_args[2] = {NULL, list};
            napi_value rval = NULL;
            napi_get_undefined(env, &undef);
            cb_args[0] = undef;
            napi_call_function(env, undef, args[0], 2, cb_args, &rval);
            return undef;
        }
    }

    napi_deferred deferred = NULL;
    napi_value promise = NULL;
    napi_create_promise(env, &deferred, &promise);
    napi_resolve_deferred(env, deferred, list);
    return promise;
}

static napi_value JsGetSingleSensorSync(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value args[1] = {NULL};
    napi_get_cb_info(env, info, &argc, args, NULL, NULL);

    napi_value undef = NULL;
    napi_get_undefined(env, &undef);

    if (argc < 1) {
        throw_business_error(env, ERR_INVALID_PARAM, "Expected sensorId");
        return undef;
    }

    napi_valuetype t0 = napi_undefined;
    napi_typeof(env, args[0], &t0);
    if (t0 != napi_number) {
        throw_business_error(env, ERR_INVALID_PARAM, "sensorId must be a number");
        return undef;
    }

    int32_t sensor_id = 0;
    napi_get_value_int32(env, args[0], &sensor_id);

    HoaSensorMetaInfo meta;
    if (hoa_sensor_get_meta((Sensor_Type)sensor_id, &meta) != SENSOR_SUCCESS) {
        throw_business_error(env, ERR_SENSOR_UNSUPPORTED, "The sensor is not supported");
        return undef;
    }

    return build_sensor_js_object(env, &meta);
}

static napi_value JsGetSingleSensor(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value args[2] = {NULL, NULL};
    napi_get_cb_info(env, info, &argc, args, NULL, NULL);

    napi_value undef = NULL;
    napi_get_undefined(env, &undef);

    if (argc < 1) {
        throw_business_error(env, ERR_INVALID_PARAM, "Expected sensorId");
        return undef;
    }

    napi_valuetype t0 = napi_undefined;
    napi_typeof(env, args[0], &t0);
    if (t0 != napi_number) {
        throw_business_error(env, ERR_INVALID_PARAM, "sensorId must be a number");
        return undef;
    }

    int32_t sensor_id = 0;
    napi_get_value_int32(env, args[0], &sensor_id);

    HoaSensorMetaInfo meta;
    int ok = (hoa_sensor_get_meta((Sensor_Type)sensor_id, &meta) == SENSOR_SUCCESS);

    if (argc >= 2 && args[1]) {
        napi_valuetype t1 = napi_undefined;
        napi_typeof(env, args[1], &t1);
        if (t1 == napi_function) {
            napi_value rval = NULL;
            if (ok) {
                napi_value cb_args[2] = {undef, build_sensor_js_object(env, &meta)};
                napi_call_function(env, undef, args[1], 2, cb_args, &rval);
            } else {
                napi_value err = create_business_error(
                    env, ERR_SENSOR_UNSUPPORTED, "The sensor is not supported");
                napi_value cb_args[2] = {err, undef};
                napi_call_function(env, undef, args[1], 2, cb_args, &rval);
            }
            return undef;
        }
    }

    napi_deferred deferred = NULL;
    napi_value promise = NULL;
    napi_create_promise(env, &deferred, &promise);
    if (ok) {
        napi_resolve_deferred(env, deferred, build_sensor_js_object(env, &meta));
    } else {
        napi_reject_deferred(
            env, deferred,
            create_business_error(env, ERR_SENSOR_UNSUPPORTED, "The sensor is not supported"));
    }
    return promise;
}

/* ── Module initialization ───────────────────────────────────────────── */

static void set_enum_int(napi_env env, napi_value obj, const char *name, int32_t value)
{
    napi_value v = NULL;
    napi_create_int32(env, value, &v);
    napi_set_named_property(env, obj, name, v);
}

static napi_value SensorModuleInit(napi_env env, napi_value exports)
{
    napi_value fn = NULL;

    napi_create_function(env, "on", NAPI_AUTO_LENGTH, JsSensorOn, NULL, &fn);
    napi_set_named_property(env, exports, "on", fn);

    napi_create_function(env, "once", NAPI_AUTO_LENGTH, JsSensorOnce, NULL, &fn);
    napi_set_named_property(env, exports, "once", fn);

    napi_create_function(env, "off", NAPI_AUTO_LENGTH, JsSensorOff, NULL, &fn);
    napi_set_named_property(env, exports, "off", fn);

    napi_create_function(env, "getSensorList", NAPI_AUTO_LENGTH, JsGetSensorList, NULL, &fn);
    napi_set_named_property(env, exports, "getSensorList", fn);

    napi_create_function(env, "getSensorListSync", NAPI_AUTO_LENGTH, JsGetSensorListSync, NULL, &fn);
    napi_set_named_property(env, exports, "getSensorListSync", fn);

    napi_create_function(env, "getSingleSensor", NAPI_AUTO_LENGTH, JsGetSingleSensor, NULL, &fn);
    napi_set_named_property(env, exports, "getSingleSensor", fn);

    napi_create_function(env, "getSingleSensorSync", NAPI_AUTO_LENGTH, JsGetSingleSensorSync, NULL, &fn);
    napi_set_named_property(env, exports, "getSingleSensorSync", fn);

    napi_value sensor_id = NULL;
    napi_create_object(env, &sensor_id);
    set_enum_int(env, sensor_id, "ACCELEROMETER", SENSOR_TYPE_ACCELEROMETER);
    set_enum_int(env, sensor_id, "GYROSCOPE", SENSOR_TYPE_GYROSCOPE);
    set_enum_int(env, sensor_id, "AMBIENT_LIGHT", SENSOR_TYPE_AMBIENT_LIGHT);
    set_enum_int(env, sensor_id, "MAGNETIC_FIELD", SENSOR_TYPE_MAGNETIC_FIELD);
    set_enum_int(env, sensor_id, "BAROMETER", SENSOR_TYPE_BAROMETER);
    set_enum_int(env, sensor_id, "HALL", SENSOR_TYPE_HALL);
    set_enum_int(env, sensor_id, "PROXIMITY", SENSOR_TYPE_PROXIMITY);
    set_enum_int(env, sensor_id, "ORIENTATION", SENSOR_TYPE_ORIENTATION);
    set_enum_int(env, sensor_id, "GRAVITY", SENSOR_TYPE_GRAVITY);
    set_enum_int(env, sensor_id, "ROTATION_VECTOR", SENSOR_TYPE_ROTATION_VECTOR);
    set_enum_int(env, sensor_id, "PEDOMETER_DETECTION", SENSOR_TYPE_PEDOMETER_DETECTION);
    set_enum_int(env, sensor_id, "PEDOMETER", SENSOR_TYPE_PEDOMETER);
    set_enum_int(env, sensor_id, "HEART_RATE", SENSOR_TYPE_HEART_RATE);
    napi_set_named_property(env, exports, "SensorId", sensor_id);

    napi_value accuracy = NULL;
    napi_create_object(env, &accuracy);
    set_enum_int(env, accuracy, "ACCURACY_UNRELIABLE", SENSOR_ACCURACY_UNRELIABLE);
    set_enum_int(env, accuracy, "ACCURACY_LOW", SENSOR_ACCURACY_LOW);
    set_enum_int(env, accuracy, "ACCURACY_MEDIUM", SENSOR_ACCURACY_MEDIUM);
    set_enum_int(env, accuracy, "ACCURACY_HIGH", SENSOR_ACCURACY_HIGH);
    napi_set_named_property(env, exports, "SensorAccuracy", accuracy);

    napi_add_env_cleanup_hook(env, on_env_cleanup, env);
    return exports;
}

#ifdef HOA_SENSOR_NAPI_HOST_TEST
napi_value HoaTest_SensorModuleInit(napi_env env, napi_value exports)
{
    return SensorModuleInit(env, exports);
}
#else
static napi_module _sensor_module = {
    .nm_version       = 1,
    .nm_flags         = 0,
    .nm_filename      = "module/libsensor_napi.so/sensor.js",
    .nm_register_func = SensorModuleInit,
    .nm_modname       = "sensor",
    .nm_priv          = NULL,
    .reserved         = {0},
};

__attribute__((constructor)) static void NAPI_sensor_AutoRegister(void)
{
    napi_module_register(&_sensor_module);
}
#endif
