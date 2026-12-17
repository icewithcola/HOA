/*
 * hoa_bridge_napi.h -- Shared NAPI <-> Kotlin JSON RPC & EventHub helpers.
 */
#ifndef HOA_BRIDGE_NAPI_H
#define HOA_BRIDGE_NAPI_H

#include "hoa_napi_shim.h"
#include "hoa_platform_bridge.h"
#include "hoa_json.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static inline char *hoa_napi_dup_str(napi_env env, napi_value value, size_t *out_len)
{
    napi_valuetype t = napi_undefined;
    size_t len = 0;
    if (!value || napi_typeof(env, value, &t) != napi_ok || t != napi_string) {
        return NULL;
    }
    if (napi_get_value_string_utf8(env, value, NULL, 0, &len) != napi_ok) {
        return NULL;
    }
    char *buf = (char *)malloc(len + 1);
    if (!buf) {
        return NULL;
    }
    size_t actual = 0;
    if (napi_get_value_string_utf8(env, value, buf, len + 1, &actual) != napi_ok) {
        free(buf);
        return NULL;
    }
    buf[actual] = '\0';
    if (out_len) *out_len = actual;
    return buf;
}

static inline void hoa_napi_get_opt_str_prop(
    napi_env env, napi_value obj, const char *key, char *out, size_t out_sz)
{
    napi_value prop = NULL;
    if (!out || out_sz == 0) return;
    out[0] = '\0';
    if (!hoa_napi_is_object(env, obj) || !key) return;
    if (napi_get_named_property(env, obj, key, &prop) == napi_ok && prop) {
        hoa_napi_get_str(env, prop, out, out_sz, NULL);
    }
}

static inline int hoa_napi_get_opt_i64_prop(
    napi_env env, napi_value obj, const char *key, int64_t *out)
{
    napi_value prop = NULL;
    napi_valuetype t = napi_undefined;
    if (!hoa_napi_is_object(env, obj) || !key || !out) return 0;
    if (napi_get_named_property(env, obj, key, &prop) != napi_ok || !prop) return 0;
    if (napi_typeof(env, prop, &t) != napi_ok || t != napi_number) return 0;
    return napi_get_value_int64(env, prop, out) == napi_ok;
}

static inline int hoa_napi_get_opt_double_prop(
    napi_env env, napi_value obj, const char *key, double *out)
{
    napi_value prop = NULL;
    napi_valuetype t = napi_undefined;
    if (!hoa_napi_is_object(env, obj) || !key || !out) return 0;
    if (napi_get_named_property(env, obj, key, &prop) != napi_ok || !prop) return 0;
    if (napi_typeof(env, prop, &t) != napi_ok || t != napi_number) return 0;
    return napi_get_value_double(env, prop, out) == napi_ok;
}

static inline int hoa_napi_get_opt_bool_prop(
    napi_env env, napi_value obj, const char *key, int *out)
{
    napi_value prop = NULL;
    if (!hoa_napi_is_object(env, obj) || !key || !out) return 0;
    if (napi_get_named_property(env, obj, key, &prop) != napi_ok || !prop) return 0;
    return hoa_napi_get_arg_bool(env, prop, out);
}

/*
 * Calls Kotlin HoaPlatformBridge and parses the {"ok":..., "value":...} envelope.
 * Returns 1 on ok=true (caller must hoa_json_free(*out_root) when *out_root != NULL).
 * Returns 0 on failure (or bridge unavailable) and populates out_code / out_msg.
 */
static inline int hoa_bridge_rpc(
    const char *module, const char *method, const char *args_json,
    HoaJsonVal **out_root, const HoaJsonVal **out_value,
    int32_t *out_code, char *out_msg, size_t out_msg_sz)
{
    if (out_root) *out_root = NULL;
    if (out_value) *out_value = NULL;
    if (out_code) *out_code = -1;
    if (out_msg && out_msg_sz > 0) snprintf(out_msg, out_msg_sz, "Bridge unavailable");

    char *raw = hoa_bridge_call(module, method, args_json ? args_json : "[]");
    if (!raw) {
        return 0;
    }
    HoaJsonVal *root = hoa_json_parse(raw);
    hoa_bridge_free(raw);
    if (!root) {
        if (out_msg && out_msg_sz > 0) snprintf(out_msg, out_msg_sz, "Invalid bridge JSON");
        return 0;
    }
    int ok = hoa_json_bool(hoa_json_get(root, "ok"), 0);
    if (!ok) {
        if (out_code) *out_code = (int32_t)hoa_json_i64(hoa_json_get(root, "code"), -1);
        if (out_msg && out_msg_sz > 0) {
            const char *m = hoa_json_str(hoa_json_get(root, "message"), "Platform call failed");
            snprintf(out_msg, out_msg_sz, "%s", m);
        }
        hoa_json_free(root);
        return 0;
    }
    if (out_value) *out_value = hoa_json_get(root, "value");
    if (out_root) *out_root = root;
    else hoa_json_free(root);
    return 1;
}

typedef napi_value (*HoaJsonToNapiFn)(napi_env env, const HoaJsonVal *val, void *user);

static inline napi_value hoa_bridge_async_call(
    napi_env env, napi_callback_info info,
    const char *module, const char *method, const char *args_json,
    HoaJsonToNapiFn convert, void *user)
{
    HoaJsonVal *root = NULL;
    const HoaJsonVal *val = NULL;
    int32_t code = -1;
    char err[256];
    if (!hoa_bridge_rpc(module, method, args_json, &root, &val, &code, err, sizeof(err))) {
        return hoa_napi_async_error(env, info, code, err);
    }
    napi_value js_res = NULL;
    if (convert) {
        js_res = convert(env, val, user);
    } else {
        napi_get_undefined(env, &js_res);
    }
    hoa_json_free(root);
    return hoa_napi_async_return(env, info, js_res);
}

/* ── Reusable Event Hub for on/off + TSFN cross-thread dispatch ─────────── */

#define HOA_EVENT_MAX_LISTENERS 64
#define HOA_EVENT_NAME_MAX 64

typedef struct {
    int active;
    char event[HOA_EVENT_NAME_MAX];
    napi_env env;
    napi_ref cb_ref;
    napi_threadsafe_function tsfn;
} HoaEventListener;

typedef void (*HoaEventCallJsFn)(
    napi_env env, napi_value js_cb, const char *event, const char *payload_json, void *hub_user);

typedef struct HoaEventHub HoaEventHub;

typedef struct {
    HoaEventHub *hub;
    char *event;
    char *payload;
} HoaEventDispatchItem;

struct HoaEventHub {
    pthread_mutex_t mu;
    int sub_id;
    char module[64];
    HoaEventCallJsFn call_js;
    void *user;
    HoaEventListener slots[HOA_EVENT_MAX_LISTENERS];
};

static inline void hoa_hub_tsfn_call(
    napi_env env, napi_value js_cb, void *context, void *data)
{
    HoaEventDispatchItem *item = (HoaEventDispatchItem *)data;
    (void)context;
    if (item) {
        if (env && js_cb && item->hub && item->hub->call_js) {
            item->hub->call_js(env, js_cb, item->event, item->payload, item->hub->user);
        }
        free(item->event);
        free(item->payload);
        free(item);
    }
}

static inline void hoa_hub_on_bridge_event(
    const char *module, const char *event, const char *payload_json, void *user)
{
    HoaEventHub *hub = (HoaEventHub *)user;
    (void)module;
    if (!hub || !event) return;

    napi_threadsafe_function tsfns[HOA_EVENT_MAX_LISTENERS];
    size_t count = 0;

    pthread_mutex_lock(&hub->mu);
    for (int i = 0; i < HOA_EVENT_MAX_LISTENERS; ++i) {
        if (hub->slots[i].active && hub->slots[i].tsfn &&
            strcmp(hub->slots[i].event, event) == 0) {
            tsfns[count++] = hub->slots[i].tsfn;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        HoaEventDispatchItem *item = (HoaEventDispatchItem *)calloc(1, sizeof(*item));
        if (!item) continue;
        item->hub = hub;
        item->event = hoa_strdup(event);
        item->payload = hoa_strdup(payload_json ? payload_json : "null");
        if (!item->event || !item->payload ||
            napi_call_threadsafe_function(tsfns[i], item, napi_tsfn_nonblocking) != napi_ok) {
            free(item->event);
            free(item->payload);
            free(item);
        }
    }
    pthread_mutex_unlock(&hub->mu);
}

static inline void hoa_hub_init(
    HoaEventHub *hub, const char *module, HoaEventCallJsFn call_js, void *user)
{
    memset(hub, 0, sizeof(*hub));
    pthread_mutex_init(&hub->mu, NULL);
    snprintf(hub->module, sizeof(hub->module), "%s", module ? module : "");
    hub->call_js = call_js;
    hub->user = user;
    hub->sub_id = hoa_bridge_subscribe(hub->module, hoa_hub_on_bridge_event, hub);
}

static inline void hoa_hub_destroy(HoaEventHub *hub)
{
    if (!hub) return;
    if (hub->sub_id > 0) {
        hoa_bridge_unsubscribe(hub->sub_id);
        hub->sub_id = 0;
    }
    pthread_mutex_lock(&hub->mu);
    for (int i = 0; i < HOA_EVENT_MAX_LISTENERS; ++i) {
        if (hub->slots[i].active) {
            if (hub->slots[i].tsfn) {
                napi_release_threadsafe_function(hub->slots[i].tsfn, napi_tsfn_abort);
            }
            if (hub->slots[i].cb_ref && hub->slots[i].env) {
                napi_delete_reference(hub->slots[i].env, hub->slots[i].cb_ref);
            }
            memset(&hub->slots[i], 0, sizeof(hub->slots[i]));
        }
    }
    pthread_mutex_unlock(&hub->mu);
    pthread_mutex_destroy(&hub->mu);
}

static inline void hoa_hub_on(
    HoaEventHub *hub, napi_env env, const char *event, napi_value cb)
{
    if (!hub || !event || !hoa_napi_is_function(env, cb)) return;
    pthread_mutex_lock(&hub->mu);
    int free_idx = -1;
    for (int i = 0; i < HOA_EVENT_MAX_LISTENERS; ++i) {
        if (!hub->slots[i].active) {
            if (free_idx < 0) free_idx = i;
            continue;
        }
        if (hub->slots[i].env == env && strcmp(hub->slots[i].event, event) == 0) {
            napi_value existing = NULL;
            int eq = 0;
            if (napi_get_reference_value(env, hub->slots[i].cb_ref, &existing) == napi_ok &&
                existing && napi_strict_equals(env, existing, cb, &eq) == napi_ok && eq) {
                pthread_mutex_unlock(&hub->mu);
                return;
            }
        }
    }
    if (free_idx >= 0) {
        napi_value res_name = NULL;
        napi_ref ref = NULL;
        napi_threadsafe_function tsfn = NULL;
        napi_create_string_utf8(env, event, HOA_NAPI_AUTO_LENGTH, &res_name);
        if (napi_create_reference(env, cb, 1, &ref) == napi_ok && ref &&
            napi_create_threadsafe_function(env, cb, NULL, res_name, 0, 1,
                NULL, NULL, NULL, hoa_hub_tsfn_call, &tsfn) == napi_ok && tsfn) {
            napi_unref_threadsafe_function(env, tsfn);
            hub->slots[free_idx].active = 1;
            snprintf(hub->slots[free_idx].event, HOA_EVENT_NAME_MAX, "%s", event);
            hub->slots[free_idx].env = env;
            hub->slots[free_idx].cb_ref = ref;
            hub->slots[free_idx].tsfn = tsfn;
        } else {
            if (ref) napi_delete_reference(env, ref);
        }
    }
    pthread_mutex_unlock(&hub->mu);
}

static inline void hoa_hub_off(
    HoaEventHub *hub, napi_env env, const char *event, napi_value cb_opt)
{
    if (!hub || !event) return;
    int has_cb = hoa_napi_is_function(env, cb_opt);
    pthread_mutex_lock(&hub->mu);
    for (int i = 0; i < HOA_EVENT_MAX_LISTENERS; ++i) {
        HoaEventListener *s = &hub->slots[i];
        if (!s->active || s->env != env || strcmp(s->event, event) != 0) continue;
        if (has_cb) {
            napi_value existing = NULL;
            int eq = 0;
            if (napi_get_reference_value(env, s->cb_ref, &existing) != napi_ok ||
                !existing || napi_strict_equals(env, existing, cb_opt, &eq) != napi_ok || !eq) {
                continue;
            }
        }
        if (s->tsfn) napi_release_threadsafe_function(s->tsfn, napi_tsfn_abort);
        if (s->cb_ref) napi_delete_reference(env, s->cb_ref);
        memset(s, 0, sizeof(*s));
    }
    pthread_mutex_unlock(&hub->mu);
}

#endif /* HOA_BRIDGE_NAPI_H */
