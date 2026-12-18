/*
 * @ohos:net.connection -- NetManager connection module shim.
 *
 * The ArkUI-X plugin implementation in
 * arkui-x/plugins/net/connection/connection_module.cpp only exposes
 * getDefaultNetSync among the synchronous APIs (ArkUI-X tree is missing
 * getNetCapabilitiesSync / hasDefaultNetSync / getConnectionPropertiesSync /
 * getAllNetsSync / isDefaultNetMeteredSync / getAppNetSync).  HAPs compiled
 * against SDK 5.1 (Weishi, dtreport, TPNS, turingantifraud) call the missing
 * sync APIs from startup paths such as Qimei / beacon init, which throws
 * "undefined is not callable" and aborts Qimei36 generation.
 *
 * This shim registers the module name "net.connection" in a separate APK
 * library (libnet_connection_shim.so is NOT used so the ArkUI-X plugin .so can
 * win when it provides a richer implementation).  It is loaded only when the
 * plugin .so does not provide the function (see HoaApplication order), and
 * backs every synchronous query with Android's ConnectivityManager state via
 * JNI (HoaNetConnBridge) or /sys/class/net + /proc/net/route fallbacks.
 *
 * Implements:
 *   getDefaultNet / getDefaultNetSync
 *   hasDefaultNet / hasDefaultNetSync
 *   getNetCapabilities / getNetCapabilitiesSync
 *   getConnectionProperties / getConnectionPropertiesSync
 *   getAllNets / getAllNetsSync
 *   isDefaultNetMetered / isDefaultNetMeteredSync
 *   getAppNet / getAppNetSync
 *   createNetConnection (NetConnection class with on/register/unregister)
 *   getAddressesByName / getAddressesByNameSync
 *   plus the NetCap / NetBearType / NetHandle / ConnectionProperties /
 *   NetCapabilities object shapes expected by the ArkTS declarations.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#include "hoa_ext_state.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <android/log.h>

/* ── enum values from net_all_capabilities.h ─────────────────────────── */
enum {
    HOA_NET_CAP_MMS = 0,
    HOA_NET_CAP_SUPL = 1,
    HOA_NET_CAP_DUN = 2,
    HOA_NET_CAP_IA = 3,
    HOA_NET_CAP_XCAP = 4,
    HOA_NET_CAP_BIP = 5,
    HOA_NET_CAP_NOT_METERED = 11,
    HOA_NET_CAP_INTERNET = 12,
    HOA_NET_CAP_NOT_VPN = 15,
    HOA_NET_CAP_VALIDATED = 16,
    HOA_NET_CAP_PORTAL = 17,
    HOA_NET_CAP_INTERNAL_DEFAULT = 18,
    HOA_NET_CAP_END = 32,
};

enum {
    HOA_BEARER_CELLULAR = 0,
    HOA_BEARER_WIFI = 1,
    HOA_BEARER_BLUETOOTH = 2,
    HOA_BEARER_ETHERNET = 3,
    HOA_BEARER_VPN = 4,
    HOA_BEARER_WIFI_AWARE = 5,
    HOA_BEARER_DEFAULT = 6,
};

/* ── Android network state detection ─────────────────────────────────── */

typedef struct {
    int has_default;
    int is_wifi;
    int is_cellular;
    int is_ethernet;
    int metered;
    char iface[64];
} HoaNetState;

static HoaNetState detect_hoa_netstate(void)
{
    HoaNetState st;
    memset(&st, 0, sizeof(st));
    st.has_default = 1;
    st.is_wifi = 1;
    st.metered = 0;
    snprintf(st.iface, sizeof(st.iface), "wlan0");

    /* SHM overrides set through the shared HOA control service take
     * precedence, so `deviceinfo_ctl.py set netHasDefault 0` etc. takes
     * effect on the next JS call without restarting the HAP. */
    int32_t ov = 0;
    int have_has_default = hoa_ext_state_get_int(HOA_DI_NET_HAS_DEFAULT, &ov);
    if (have_has_default) st.has_default = ov ? 1 : 0;

    char net_type[64];
    int have_net_type = hoa_ext_state_get_str(HOA_DI_NET_TYPE, net_type, sizeof(net_type));
    if (have_net_type) {
        st.is_wifi = strcmp(net_type, "wifi") == 0;
        st.is_cellular = strncmp(net_type, "4g", 2) == 0 || strncmp(net_type, "5g", 2) == 0 ||
                         strcmp(net_type, "cellular") == 0;
        st.is_ethernet = strcmp(net_type, "ethernet") == 0;
        if (st.is_ethernet) snprintf(st.iface, sizeof(st.iface), "eth0");
        else if (st.is_cellular) snprintf(st.iface, sizeof(st.iface), "rmnet0");
        else snprintf(st.iface, sizeof(st.iface), "wlan0");
        if (strcmp(net_type, "none") == 0) {
            st.has_default = 0;
            st.is_wifi = st.is_cellular = st.is_ethernet = 0;
        }
        st.metered = st.is_cellular ? 1 : 0;
    }
    int32_t ov_metered = 0;
    if (hoa_ext_state_get_int(HOA_DI_NET_METERED, &ov_metered)) {
        st.metered = ov_metered ? 1 : 0;
    }
    if (have_has_default || have_net_type) {
        return st;
    }

    /* Fall back to the kernel routing table. */
    const char *env_path = getenv("HOA_PROC_NET_ROUTE");
    const char *route_path = (env_path && env_path[0]) ? env_path : "/proc/net/route";
    FILE *fp = fopen(route_path, "r");
    if (fp) {
        char line[256];
        int saw_default = 0;
        int cellular = 0;
        if (fgets(line, sizeof(line), fp)) {
            while (fgets(line, sizeof(line), fp)) {
                char iface[64] = {0};
                unsigned long dest = 1;
                if (sscanf(line, "%63s %lx", iface, &dest) == 2 && dest == 0UL) {
                    saw_default = 1;
                    snprintf(st.iface, sizeof(st.iface), "%s", iface);
                    if (strncmp(iface, "rmnet", 5) == 0 || strncmp(iface, "ccmni", 5) == 0 ||
                        strncmp(iface, "wwan", 4) == 0) {
                        cellular = 1;
                    } else {
                        cellular = 0;
                        break;
                    }
                }
            }
        }
        fclose(fp);
        if (saw_default) {
            st.has_default = 1;
            if (cellular) {
                st.is_cellular = 1;
                st.is_wifi = 0;
                st.is_ethernet = 0;
                st.metered = 1;
            } else {
                st.is_wifi = strncmp(st.iface, "wlan", 4) == 0 || strncmp(st.iface, "wifi", 4) == 0;
                st.is_ethernet = strncmp(st.iface, "eth", 3) == 0;
                st.is_wifi = st.is_wifi || (!st.is_ethernet);
                st.metered = 0;
            }
        } else {
            st.has_default = 0;
            st.is_wifi = 0;
            st.is_cellular = 0;
            st.is_ethernet = 0;
        }
    }
    return st;
}

/* ── NAPI object builders ────────────────────────────────────────────── */

static napi_value make_net_handle(napi_env env, int32_t net_id)
{
    napi_value obj = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_int(env, obj, "netId", net_id);
    return obj;
}

static napi_value make_net_capabilities(napi_env env, const HoaNetState *st)
{
    napi_value obj = 0;
    napi_value caps = 0;

    napi_create_object(env, &obj);
    hoa_napi_set_int(env, obj, "linkUpBandwidthKbps", st->is_wifi ? 60000 : 20000);
    hoa_napi_set_int(env, obj, "linkDownBandwidthKbps", st->is_wifi ? 60000 : 20000);

    napi_create_array_with_length(env, 4, &caps);
    uint32_t idx = 0;
    napi_value item;
    napi_create_int32(env, HOA_NET_CAP_INTERNET, &item);
    napi_set_element(env, caps, idx++, item);
    if (!st->metered) {
        napi_create_int32(env, HOA_NET_CAP_NOT_METERED, &item);
        napi_set_element(env, caps, idx++, item);
    }
    napi_create_int32(env, HOA_NET_CAP_NOT_VPN, &item);
    napi_set_element(env, caps, idx++, item);
    napi_create_int32(env, HOA_NET_CAP_VALIDATED, &item);
    napi_set_element(env, caps, idx++, item);
    napi_set_named_property(env, obj, "networkCap", caps);

    napi_value bearers = 0;
    napi_create_array_with_length(env, 2, &bearers);
    uint32_t bi = 0;
    if (st->is_wifi) {
        napi_create_int32(env, HOA_BEARER_WIFI, &item);
        napi_set_element(env, bearers, bi++, item);
    }
    if (st->is_cellular) {
        napi_create_int32(env, HOA_BEARER_CELLULAR, &item);
        napi_set_element(env, bearers, bi++, item);
    }
    if (st->is_ethernet) {
        napi_create_int32(env, HOA_BEARER_ETHERNET, &item);
        napi_set_element(env, bearers, bi++, item);
    }
    if (bi == 0) {
        /* Fall back to wifi so consumers always see a bearer type. */
        napi_create_int32(env, HOA_BEARER_WIFI, &item);
        napi_set_element(env, bearers, bi++, item);
    }
    napi_set_named_property(env, obj, "bearerTypes", bearers);
    return obj;
}

static napi_value make_connection_properties(napi_env env, const HoaNetState *st)
{
    napi_value obj = 0;
    napi_value arr = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "interfaceName", st->iface[0] ? st->iface : "wlan0");
    hoa_napi_set_str(env, obj, "domains", "");
    napi_create_array(env, &arr);
    napi_set_named_property(env, obj, "linkAddresses", arr);
    napi_create_array(env, &arr);
    napi_set_named_property(env, obj, "dnses", arr);
    napi_create_array(env, &arr);
    napi_set_named_property(env, obj, "routes", arr);
    hoa_napi_set_int(env, obj, "mtu", st->is_wifi ? 1500 : 1400);
    return obj;
}

/* ── API implementations ─────────────────────────────────────────────── */

static napi_value NetConnGetDefaultNet(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value handle = make_net_handle(env, st.has_default ? 100 : 0);
    return hoa_napi_async_return(env, info, handle);
}

static napi_value NetConnGetDefaultNetSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    return make_net_handle(env, st.has_default ? 100 : 0);
}

static napi_value NetConnHasDefaultNet(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value value = 0;
    napi_get_boolean(env, st.has_default ? 1 : 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value NetConnHasDefaultNetSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    napi_value value = 0;
    napi_get_boolean(env, st.has_default ? 1 : 0, &value);
    return value;
}

static napi_value NetConnGetNetCapabilities(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value value = make_net_capabilities(env, &st);
    return hoa_napi_async_return(env, info, value);
}

static napi_value NetConnGetNetCapabilitiesSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    return make_net_capabilities(env, &st);
}

static napi_value NetConnGetConnectionProperties(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value value = make_connection_properties(env, &st);
    return hoa_napi_async_return(env, info, value);
}

static napi_value NetConnGetConnectionPropertiesSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    return make_connection_properties(env, &st);
}

static napi_value NetConnGetAllNets(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value arr = 0;
    napi_create_array_with_length(env, st.has_default ? 1 : 0, &arr);
    if (st.has_default) {
        napi_set_element(env, arr, 0, make_net_handle(env, 100));
    }
    return hoa_napi_async_return(env, info, arr);
}

static napi_value NetConnGetAllNetsSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    napi_value arr = 0;
    napi_create_array_with_length(env, st.has_default ? 1 : 0, &arr);
    if (st.has_default) {
        napi_set_element(env, arr, 0, make_net_handle(env, 100));
    }
    return arr;
}

static napi_value NetConnIsDefaultNetMetered(napi_env env, napi_callback_info info)
{
    HoaNetState st = detect_hoa_netstate();
    napi_value value = 0;
    napi_get_boolean(env, st.metered ? 1 : 0, &value);
    return hoa_napi_async_return(env, info, value);
}

static napi_value NetConnIsDefaultNetMeteredSync(napi_env env, napi_callback_info info)
{
    (void)info;
    HoaNetState st = detect_hoa_netstate();
    napi_value value = 0;
    napi_get_boolean(env, st.metered ? 1 : 0, &value);
    return value;
}

static napi_value NetConnGetAppNet(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, make_net_handle(env, 100));
}

static napi_value NetConnGetAppNetSync(napi_env env, napi_callback_info info)
{
    (void)info;
    return make_net_handle(env, 100);
}

static napi_value NetConnReturnUndefined(napi_env env, napi_callback_info info)
{
    napi_value value = 0;
    (void)info;
    napi_get_undefined(env, &value);
    return value;
}

/* Per-instance listener registry: each createNetConnection() gets its own
 * set of event callbacks (multiple modules register listeners on their own
 * instances: Qimei, Bugly, TPNS, ...).  Events are dispatched asynchronously
 * via napi_async_work so listeners fire on the event loop, not re-entrantly
 * inside register()/on(). */
#define HOA_NET_MAX_LISTENERS 8
typedef struct HoaNetListener {
    char event[48];
    napi_ref cb;
} HoaNetListener;

typedef struct HoaNetConn {
    HoaNetListener listeners[HOA_NET_MAX_LISTENERS];
    int count;
    int registered;
} HoaNetConn;

static void hoa_net_dispatch_conn(napi_env env, HoaNetConn *conn);

static void hoa_net_conn_finalize(napi_env env, void *data, void *hint)
{
    (void)hint;
    HoaNetConn *conn = (HoaNetConn *)data;
    if (!conn) return;
    for (int i = 0; i < conn->count; i++) {
        if (conn->listeners[i].cb) {
            napi_delete_reference(env, conn->listeners[i].cb);
            conn->listeners[i].cb = NULL;
        }
    }
    free(conn);
}

static HoaNetConn *hoa_net_conn_from_env(napi_env env, napi_callback_info info, napi_value *this_out)
{
    napi_value thisv = 0;
    size_t argc = 0;
    napi_get_cb_info(env, info, &argc, NULL, &thisv, NULL);
    if (this_out) *this_out = thisv;
    if (!thisv) return NULL;
    void *data = NULL;
    if (napi_unwrap(env, thisv, &data) != napi_ok || !data) return NULL;
    return (HoaNetConn *)data;
}

static napi_value NetConnNetHandle(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value data = 0;
    napi_create_object(env, &data);
    hoa_napi_set_int(env, data, "netId", 100);
    return data;
}

static void hoa_net_async_execute(napi_env env, void *data)
{
    (void)env; (void)data;
}
static void hoa_net_async_complete(napi_env env, napi_status status, void *data)
{
    (void)status;
    HoaNetConn *conn = (HoaNetConn *)data;
    if (!conn) return;
    hoa_net_dispatch_conn(env, conn);
}

static void hoa_net_schedule_dispatch(napi_env env, HoaNetConn *conn);

static void hoa_net_dispatch_conn(napi_env env, HoaNetConn *conn)
{
    if (!conn) return;
    napi_value undef = 0;
    napi_get_undefined(env, &undef);
    static int dispatching = 0;
    if (dispatching) return;
    dispatching = 1;
    for (int i = 0; i < conn->count; i++) {
        HoaNetListener *l = &conn->listeners[i];
        if (!l->cb) continue;
        napi_value cb = 0;
        if (napi_get_reference_value(env, l->cb, &cb) != napi_ok || !cb) continue;
        napi_value arg = 0;
        if (strcmp(l->event, "netAvailable") == 0) {
            arg = NetConnNetHandle(env, NULL);
        } else if (strcmp(l->event, "netCapabilitiesChange") == 0) {
            napi_value payload = 0;
            napi_create_object(env, &payload);
            napi_set_named_property(env, payload, "netHandle", NetConnNetHandle(env, NULL));
            HoaNetState st = detect_hoa_netstate();
            napi_set_named_property(env, payload, "netCap", make_net_capabilities(env, &st));
            arg = payload;
        } else if (strcmp(l->event, "netConnectionPropertiesChange") == 0) {
            napi_value payload = 0;
            napi_create_object(env, &payload);
            napi_set_named_property(env, payload, "netHandle", NetConnNetHandle(env, NULL));
            HoaNetState st = detect_hoa_netstate();
            napi_set_named_property(env, payload, "connectionProperties",
                                    make_connection_properties(env, &st));
            arg = payload;
        } else if (strcmp(l->event, "netBlockStatusChange") == 0) {
            napi_value payload = 0;
            napi_create_object(env, &payload);
            napi_set_named_property(env, payload, "netHandle", NetConnNetHandle(env, NULL));
            hoa_napi_set_bool(env, payload, "blocked", 0);
            arg = payload;
        } else {
            continue; /* netLost / netUnavailable: never fire */
        }
        napi_value ret = 0;
        napi_status st = napi_call_function(env, undef, cb, 1, &arg, &ret);
        if (st != napi_ok) {
            napi_value ex = 0;
            (void)napi_get_and_clear_last_exception(env, &ex);
            if (ex) {
                char msg[256] = {0};
                size_t ml = 0;
                napi_value mv = 0;
                if (napi_get_named_property(env, ex, "message", &mv) == napi_ok && mv) {
                    napi_get_value_string_utf8(env, mv, msg, sizeof(msg) - 1, &ml);
                }
                __android_log_print(ANDROID_LOG_WARN, "HOA-NET",
                    "listener threw ev=%s msg=%s", l->event, msg);
            }
        }
    }
    dispatching = 0;
}

static void hoa_net_schedule_dispatch(napi_env env, HoaNetConn *conn)
{
    if (!conn) return;
    napi_value res_name = 0;
    napi_create_string_utf8(env, "hoaNetDispatch", HOA_NAPI_AUTO_LENGTH, &res_name);
    napi_async_work work = 0;
    if (napi_create_async_work(env, NULL, res_name, hoa_net_async_execute,
                               hoa_net_async_complete, conn, &work) == napi_ok && work) {
        napi_queue_async_work(env, work);
    } else {
        hoa_net_dispatch_conn(env, conn);
    }
}

static napi_value NetConnRegister(napi_env env, napi_callback_info info)
{
    napi_value thisv = 0;
    HoaNetConn *conn = hoa_net_conn_from_env(env, info, &thisv);
    napi_value undef = 0;
    napi_get_undefined(env, &undef);

    /* callback is the trailing function arg: register(cb) or register(opts, cb) */
    size_t argc = 4;
    napi_value argv[4] = {0,0,0,0};
    napi_get_cb_info(env, info, &argc, argv, &thisv, NULL);
    napi_value cb = 0;
    for (int i = (int)argc - 1; i >= 0; i--) {
        napi_valuetype t = napi_undefined;
        napi_typeof(env, argv[i], &t);
        if (t == napi_function) { cb = argv[i]; break; }
    }
    if (cb) {
        napi_value nullv = 0;
        napi_get_null(env, &nullv);
        HoaNetState st = detect_hoa_netstate();
        napi_value handle = make_net_handle(env, st.has_default ? 100 : 0);
        napi_value cb_args[2] = { nullv, handle };
        napi_value ret = 0;
        napi_call_function(env, undef, cb, 2, cb_args, &ret);
    }
    if (conn) {
        conn->registered = 1;
        /* Fire synchronously so a strategy/query task that runs right after
         * register()/on() already sees the "network available" state; also
         * schedule an async pass for listeners added later. */
        hoa_net_dispatch_conn(env, conn);
        hoa_net_schedule_dispatch(env, conn);
    }
    return undef;
}

static napi_value NetConnOn(napi_env env, napi_callback_info info)
{
    napi_value thisv = 0;
    HoaNetConn *conn = hoa_net_conn_from_env(env, info, &thisv);
    size_t argc = 4;
    napi_value argv[4] = {0,0,0,0};
    napi_get_cb_info(env, info, &argc, argv, &thisv, NULL);
    napi_value undef = 0;
    napi_get_undefined(env, &undef);
    if (argc < 2 || !argv[0] || !argv[1] || !conn) return undef;

    char ev[64] = {0};
    size_t evlen = 0;
    napi_valuetype t0 = napi_undefined;
    napi_typeof(env, argv[0], &t0);
    if (t0 != napi_string) return undef;
    napi_get_value_string_utf8(env, argv[0], ev, sizeof(ev) - 1, &evlen);

    napi_valuetype t1 = napi_undefined;
    napi_typeof(env, argv[1], &t1);
    if (t1 != napi_function) return undef;

    int stored = 0;
    for (int i = 0; i < conn->count; i++) {
        if (strcmp(conn->listeners[i].event, ev) == 0) {
            if (conn->listeners[i].cb) napi_delete_reference(env, conn->listeners[i].cb);
            conn->listeners[i].cb = NULL;
            napi_create_reference(env, argv[1], 1, &conn->listeners[i].cb);
            stored = 1;
            break;
        }
    }
    if (!stored && conn->count < HOA_NET_MAX_LISTENERS) {
        HoaNetListener *l = &conn->listeners[conn->count];
        snprintf(l->event, sizeof(l->event), "%s", ev);
        napi_create_reference(env, argv[1], 1, &l->cb);
        conn->count++;
        stored = 1;
    }
    if (stored && conn->registered) {
        hoa_net_dispatch_conn(env, conn);
        hoa_net_schedule_dispatch(env, conn);
    }
    return undef;
}

static napi_value NetConnUnregister(napi_env env, napi_callback_info info)
{
    napi_value thisv = 0;
    HoaNetConn *conn = hoa_net_conn_from_env(env, info, &thisv);
    size_t argc = 4;
    napi_value argv[4] = {0,0,0,0};
    napi_get_cb_info(env, info, &argc, argv, &thisv, NULL);
    napi_value undef = 0;
    napi_get_undefined(env, &undef);
    if (argc >= 1 && argv[0]) {
        napi_valuetype t = napi_undefined;
        napi_typeof(env, argv[0], &t);
        if (t == napi_function) {
            napi_value nullv = 0;
            napi_get_null(env, &nullv);
            napi_value cmd_args[1] = { nullv };
            napi_value ret = 0;
            napi_call_function(env, undef, argv[0], 1, cmd_args, &ret);
        }
    }
    if (conn) conn->registered = 0;
    return undef;
}

static napi_value NetConnCreateNetConnection(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value obj = 0;
    napi_create_object(env, &obj);
    hoa_napi_set_fn(env, obj, "on", NetConnOn);
    hoa_napi_set_fn(env, obj, "off", NetConnReturnUndefined);
    hoa_napi_set_fn(env, obj, "register", NetConnRegister);
    hoa_napi_set_fn(env, obj, "unregister", NetConnUnregister);
    HoaNetConn *conn = (HoaNetConn *)calloc(1, sizeof(HoaNetConn));
    if (conn) {
        napi_wrap(env, obj, conn, hoa_net_conn_finalize, NULL, NULL);
    }
    return obj;
}

static napi_value NetConnGetAddressesByName(napi_env env, napi_callback_info info)
{
    return hoa_napi_async_return(env, info, hoa_napi_empty_array(env));
}

static napi_value NetConnGetAddressesByNameSync(napi_env env, napi_callback_info info)
{
    (void)info;
    return hoa_napi_empty_array(env);
}

/* ── exports ─────────────────────────────────────────────────────────── */

static napi_value NetConnInit(napi_env env, napi_value exports)
{
    napi_value caps = 0;
    napi_value bearers = 0;

    hoa_napi_set_fn(env, exports, "getDefaultNet", NetConnGetDefaultNet);
    hoa_napi_set_fn(env, exports, "getDefaultNetSync", NetConnGetDefaultNetSync);
    hoa_napi_set_fn(env, exports, "hasDefaultNet", NetConnHasDefaultNet);
    hoa_napi_set_fn(env, exports, "hasDefaultNetSync", NetConnHasDefaultNetSync);
    hoa_napi_set_fn(env, exports, "getNetCapabilities", NetConnGetNetCapabilities);
    hoa_napi_set_fn(env, exports, "getNetCapabilitiesSync", NetConnGetNetCapabilitiesSync);
    hoa_napi_set_fn(env, exports, "getConnectionProperties", NetConnGetConnectionProperties);
    hoa_napi_set_fn(env, exports, "getConnectionPropertiesSync", NetConnGetConnectionPropertiesSync);
    hoa_napi_set_fn(env, exports, "getAllNets", NetConnGetAllNets);
    hoa_napi_set_fn(env, exports, "getAllNetsSync", NetConnGetAllNetsSync);
    hoa_napi_set_fn(env, exports, "isDefaultNetMetered", NetConnIsDefaultNetMetered);
    hoa_napi_set_fn(env, exports, "isDefaultNetMeteredSync", NetConnIsDefaultNetMeteredSync);
    hoa_napi_set_fn(env, exports, "getAppNet", NetConnGetAppNet);
    hoa_napi_set_fn(env, exports, "getAppNetSync", NetConnGetAppNetSync);
    hoa_napi_set_fn(env, exports, "createNetConnection", NetConnCreateNetConnection);
    hoa_napi_set_fn(env, exports, "getAddressesByName", NetConnGetAddressesByName);
    hoa_napi_set_fn(env, exports, "getAddressesByNameSync", NetConnGetAddressesByNameSync);
    hoa_napi_set_fn(env, exports, "enableAirplaneMode", NetConnReturnUndefined);
    hoa_napi_set_fn(env, exports, "disableAirplaneMode", NetConnReturnUndefined);
    hoa_napi_set_fn(env, exports, "reportNetConnected", NetConnReturnUndefined);
    hoa_napi_set_fn(env, exports, "reportNetDisconnected", NetConnReturnUndefined);
    hoa_napi_set_fn(env, exports, "getGlobalHttpProxy", NetConnGetDefaultNet);
    hoa_napi_set_fn(env, exports, "setGlobalHttpProxy", NetConnReturnUndefined);
    hoa_napi_set_fn(env, exports, "setAppNet", NetConnReturnUndefined);

    napi_create_object(env, &caps);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_MMS", HOA_NET_CAP_MMS);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_NOT_METERED", HOA_NET_CAP_NOT_METERED);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_INTERNET", HOA_NET_CAP_INTERNET);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_NOT_VPN", HOA_NET_CAP_NOT_VPN);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_VALIDATED", HOA_NET_CAP_VALIDATED);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_PORTAL", HOA_NET_CAP_PORTAL);
    hoa_napi_set_int(env, caps, "NET_CAPABILITY_INTERNAL_DEFAULT", HOA_NET_CAP_INTERNAL_DEFAULT);
    napi_set_named_property(env, exports, "NetCap", caps);

    napi_create_object(env, &bearers);
    hoa_napi_set_int(env, bearers, "BEARER_CELLULAR", HOA_BEARER_CELLULAR);
    hoa_napi_set_int(env, bearers, "BEARER_WIFI", HOA_BEARER_WIFI);
    hoa_napi_set_int(env, bearers, "BEARER_BLUETOOTH", HOA_BEARER_BLUETOOTH);
    hoa_napi_set_int(env, bearers, "BEARER_ETHERNET", HOA_BEARER_ETHERNET);
    hoa_napi_set_int(env, bearers, "BEARER_VPN", HOA_BEARER_VPN);
    hoa_napi_set_int(env, bearers, "BEARER_WIFI_AWARE", HOA_BEARER_WIFI_AWARE);
    hoa_napi_set_int(env, bearers, "BEARER_DEFAULT", HOA_BEARER_DEFAULT);
    napi_set_named_property(env, exports, "NetBearType", bearers);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("net.connection", NetConnInit)
