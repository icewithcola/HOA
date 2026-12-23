/*
 * window_napi_shim.c -- add missing JsWindow methods for HAP fullscreen routes.
 *
 * a HAP's ArkTS fullscreen route (OhosLandscapePageRoute / OhosWindowRotation)
 * calls window.getPreferredOrientation() and window.getEnabledSystemBars() to
 * save the current orientation / system bars before switching to landscape and
 * to restore them on exit.  HOA's libarkui_android.so JsWindow property table
 * (js_window.cpp g_props) does not expose these two methods, so both are
 * undefined in ArkTS -> the fullscreen route throws / rejects immediately and
 * logs `鸿蒙横屏窗口展示结果 shown=false` (route failed).
 *
 * This shim intercepts napi_wrap() inside libarkui_android.so (via GOT
 * redirect from patchGot).  Every JsWindow JS object is napi_wrap()ed right
 * after CreateObject(env, "JsWindow", g_props, ...).  When the wrapped object
 * has `setPreferredOrientation` (i.e. it is a JsWindow) we attach the two
 * missing methods using the already-exported napi functions.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#ifdef __ANDROID__
#include <android/log.h>
#define WNS_LOG(...) __android_log_print(ANDROID_LOG_INFO, "HOA-WIN", __VA_ARGS__)
#else
#define WNS_LOG(...) ((void)0)
#endif

typedef void *napi_env;
typedef void *napi_value;
typedef void *napi_callback_info;
typedef void *napi_ref;
typedef void (*napi_finalize)(napi_env, void *, void *);
typedef napi_value (*napi_callback)(napi_env, napi_callback_info);
typedef int napi_status;

#define NAPI_AUTO_LENGTH ((size_t)-1)
#define NAPI_OK 0

typedef napi_status (*fn_get_cb_info)(napi_env, napi_callback_info, size_t *,
                                      napi_value *, napi_value *, void **);
typedef napi_status (*fn_create_int32)(napi_env, int32_t, napi_value *);
typedef napi_status (*fn_create_string_utf8)(napi_env, const char *, size_t,
                                             napi_value *);
typedef napi_status (*fn_create_array_with_length)(napi_env, size_t, napi_value *);
typedef napi_status (*fn_set_element)(napi_env, napi_value, uint32_t, napi_value);
typedef napi_status (*fn_create_function)(napi_env, const char *, size_t,
                                          napi_callback, void *, napi_value *);
typedef napi_status (*fn_set_named_property)(napi_env, napi_value, const char *,
                                             napi_value);
typedef napi_status (*fn_has_named_property)(napi_env, napi_value, const char *, bool *);
typedef napi_status (*fn_wrap)(napi_env, napi_value, void *, napi_finalize,
                               void *, napi_ref *);
typedef napi_status (*fn_get_named_property)(napi_env, napi_value, const char *, napi_value *);
typedef napi_status (*fn_get_value_string_utf8)(napi_env, napi_value, char *, size_t, size_t *);
typedef napi_status (*fn_get_value_uint32)(napi_env, napi_value, uint32_t *);
typedef napi_status (*fn_create_object)(napi_env, napi_value *);
typedef napi_status (*fn_call_function)(napi_env, napi_value, napi_value, size_t,
                                        const napi_value *, napi_value *);
typedef napi_status (*fn_create_reference)(napi_env, napi_value, uint32_t, napi_ref *);
typedef napi_status (*fn_get_reference_value)(napi_env, napi_ref, napi_value *);
typedef napi_status (*fn_create_double)(napi_env, double, napi_value *);
typedef napi_status (*fn_get_undefined)(napi_env, napi_value *);
typedef napi_status (*fn_strlen_utf8)(napi_env, napi_value, size_t *);

struct napi_api {
    fn_get_cb_info get_cb_info;
    fn_create_int32 create_int32;
    fn_create_string_utf8 create_string_utf8;
    fn_create_array_with_length create_array_with_length;
    fn_set_element set_element;
    fn_create_function create_function;
    fn_set_named_property set_named_property;
    fn_has_named_property has_named_property;
    fn_wrap real_wrap;
    fn_get_named_property get_named_property;
    fn_get_named_property real_get_named_property;
    fn_set_named_property real_set_named_property;
    fn_get_value_string_utf8 get_value_string_utf8;
    fn_get_value_uint32 get_value_uint32;
    fn_create_object create_object;
    fn_call_function call_function;
    fn_create_reference create_reference;
    fn_get_reference_value get_reference_value;
    fn_create_double create_double;
    fn_get_undefined get_undefined;
    fn_strlen_utf8 strlen_utf8;
    int tried;
    int ok;
};

static struct napi_api g_api;

static void resolve_api(void)
{
    if (g_api.tried) return;
    g_api.tried = 1;
    void *h = dlopen("libarkui_android.so", RTLD_NOW | RTLD_NOLOAD);
    if (!h) h = dlopen("libarkui_android.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) return;
    g_api.get_cb_info = (fn_get_cb_info)dlsym(h, "napi_get_cb_info");
    g_api.create_int32 = (fn_create_int32)dlsym(h, "napi_create_int32");
    g_api.create_string_utf8 = (fn_create_string_utf8)dlsym(h, "napi_create_string_utf8");
    g_api.create_array_with_length =
        (fn_create_array_with_length)dlsym(h, "napi_create_array_with_length");
    g_api.set_element = (fn_set_element)dlsym(h, "napi_set_element");
    g_api.create_function = (fn_create_function)dlsym(h, "napi_create_function");
    g_api.set_named_property =
        (fn_set_named_property)dlsym(h, "napi_set_named_property");
    g_api.has_named_property =
        (fn_has_named_property)dlsym(h, "napi_has_named_property");
    g_api.real_wrap = (fn_wrap)dlsym(h, "napi_wrap");
    g_api.real_get_named_property =
        (fn_get_named_property)dlsym(h, "napi_get_named_property");
    g_api.real_set_named_property =
        (fn_set_named_property)dlsym(h, "napi_set_named_property");
    g_api.get_named_property = (fn_get_named_property)dlsym(h, "napi_get_named_property");
    g_api.get_value_string_utf8 = (fn_get_value_string_utf8)dlsym(h, "napi_get_value_string_utf8");
    g_api.get_value_uint32 = (fn_get_value_uint32)dlsym(h, "napi_get_value_uint32");
    g_api.create_object = (fn_create_object)dlsym(h, "napi_create_object");
    g_api.call_function = (fn_call_function)dlsym(h, "napi_call_function");
    g_api.create_reference = (fn_create_reference)dlsym(h, "napi_create_reference");
    g_api.get_reference_value = (fn_get_reference_value)dlsym(h, "napi_get_reference_value");
    g_api.create_double = (fn_create_double)dlsym(h, "napi_create_double");
    g_api.get_undefined = (fn_get_undefined)dlsym(h, "napi_get_undefined");
    g_api.strlen_utf8 = (fn_strlen_utf8)dlsym(h, "napi_create_string_utf8") ? NULL : NULL;
    g_api.ok = g_api.get_cb_info && g_api.create_int32 &&
               g_api.create_string_utf8 && g_api.create_array_with_length &&
               g_api.set_element && g_api.create_function &&
               g_api.set_named_property && g_api.has_named_property &&
               g_api.real_wrap && g_api.get_named_property &&
               g_api.get_value_string_utf8 && g_api.get_value_uint32 &&
               g_api.create_object && g_api.call_function &&
               g_api.create_reference && g_api.get_reference_value &&
               g_api.create_double && g_api.get_undefined;
    WNS_LOG("window_napi_shim api resolved ok=%d", g_api.ok);
}

/* Current preferred orientation state, stored in OHOS Orientation enum values
 * (UNSPECIFIED=0, PORTRAIT=1, LANDSCAPE=2, ...).  HAPs typically use it to save
 * the previous value and restore it on exit. */
static int32_t g_preferred_orientation = 1; /* PORTRAIT */

/* static wrap: remember orientation by wrapping setPreferredOrientation?  We
 * can't easily observe its argument here, so just report the current Android
 * Activity orientation through getPreferredOrientation's callback: */
static napi_value cb_get_preferred_orientation(napi_env env, napi_callback_info info)
{
    (void)info;
    resolve_api();
    if (!g_api.ok) {
        static napi_value dummy;
        return dummy;
    }
    napi_value out = 0;
    g_api.create_int32(env, g_preferred_orientation, &out);
    WNS_LOG("getPreferredOrientation -> %d", g_preferred_orientation);
    return out;
}

static napi_value cb_get_enabled_system_bars(napi_env env, napi_callback_info info)
{
    (void)info;
    resolve_api();
    if (!g_api.ok) {
        static napi_value dummy;
        return dummy;
    }
    napi_value arr = 0;
    g_api.create_array_with_length(env, 2, &arr);
    napi_value s1 = 0, s2 = 0;
    g_api.create_string_utf8(env, "status", NAPI_AUTO_LENGTH, &s1);
    g_api.create_string_utf8(env, "navigation", NAPI_AUTO_LENGTH, &s2);
    g_api.set_element(env, arr, 0, s1);
    g_api.set_element(env, arr, 1, s2);
    WNS_LOG("getEnabledSystemBars -> [status, navigation]");
    return arr;
}


/* ── rotationChange event support ───────────────────────────────────────
 * ArkUI-X's JsWindowRegisterManager does not list "rotationChange", so
 * window.on('rotationChange', cb) throws "Type rotationChange is not
 * supported" and a HAP VideoRotation component aborts ("no rotation event: Error").
 * We trap on/off on the JsWindow object, remember the callback, and after
 * setPreferredOrientation() dispatch synthetic WILL_ROTATE(0) + DID_ROTATE(1)
 * events carrying the requested orientation. */

#define WNS_MAX_ROT_CB 8
static napi_ref g_rot_cb[WNS_MAX_ROT_CB];
static int g_rot_cb_count = 0;
/* Originals must be held via napi_ref (a raw napi_value is only valid inside
 * its handle scope). */
static napi_ref g_orig_on_ref = 0, g_orig_off_ref = 0, g_orig_set_pref_ref = 0;
static napi_ref g_window_ref = 0;

static napi_value load_ref(napi_env env, napi_ref ref)
{
    if (!ref) return 0;
    napi_value v = 0;
    if (g_api.get_reference_value(env, ref, &v) != NAPI_OK) return 0;
    return v;
}

static int cb_arg_is_string(napi_env env, napi_value v, const char *want)
{
    size_t len = 0;
    if (g_api.get_value_string_utf8(env, v, NULL, 0, &len) != NAPI_OK) return 0;
    if (len != strlen(want)) return 0;
    char buf[64];
    if (len >= sizeof(buf)) return 0;
    if (g_api.get_value_string_utf8(env, v, buf, sizeof(buf), &len) != NAPI_OK) return 0;
    return strcmp(buf, want) == 0;
}

static napi_value make_rotation_info(napi_env env, int32_t type, int32_t orientation)
{
    napi_value obj = 0;
    if (g_api.create_object(env, &obj) != NAPI_OK) return 0;
    napi_value v = 0;
    if (g_api.create_int32(env, type, &v) == NAPI_OK)
        g_api.set_named_property(env, obj, "type", v);
    if (g_api.create_int32(env, orientation, &v) == NAPI_OK)
        g_api.set_named_property(env, obj, "orientation", v);
    if (g_api.create_double(env, 0.0, &v) == NAPI_OK)
        g_api.set_named_property(env, obj, "displayId", v);
    napi_value rect = 0;
    if (g_api.create_object(env, &rect) == NAPI_OK) {
        napi_value r = 0;
        if (g_api.create_int32(env, 0, &r) == NAPI_OK) g_api.set_named_property(env, rect, "left", r);
        if (g_api.create_int32(env, 0, &r) == NAPI_OK) g_api.set_named_property(env, rect, "top", r);
        if (g_api.create_int32(env, 1080, &r) == NAPI_OK) g_api.set_named_property(env, rect, "width", r);
        if (g_api.create_int32(env, 2520, &r) == NAPI_OK) g_api.set_named_property(env, rect, "height", r);
        g_api.set_named_property(env, obj, "displayRect", rect);
    }
    return obj;
}

static void fire_rotation_events(napi_env env, int32_t orientation)
{
    napi_value undef = 0;
    g_api.get_undefined(env, &undef);
    for (int i = 0; i < g_rot_cb_count; i++) {
        napi_value fn = 0;
        if (!g_rot_cb[i]) continue;
        if (g_api.get_reference_value(env, g_rot_cb[i], &fn) != NAPI_OK || !fn) continue;
        for (int t = 0; t <= 1; t++) {
            napi_value info = make_rotation_info(env, t, orientation);
            napi_value argv[1] = { info };
            napi_value ret = 0;
            g_api.call_function(env, undef, fn, 1, argv, &ret);
            WNS_LOG("rotationChange dispatched type=%d orientation=%d", t, orientation);
        }
    }
}

static napi_value cb_on(napi_env env, napi_callback_info info)
{
    resolve_api();
    size_t argc = 4;
    napi_value argv[4] = {0};
    g_api.get_cb_info(env, info, &argc, argv, 0, 0);
    /* on('rotationChange', cb) */
    if (argc >= 2 && cb_arg_is_string(env, argv[0], "rotationChange")) {
        if (g_rot_cb_count < WNS_MAX_ROT_CB) {
            napi_ref ref = 0;
            if (g_api.create_reference(env, argv[1], 1, &ref) == NAPI_OK) {
                g_rot_cb[g_rot_cb_count++] = ref;
                WNS_LOG("rotationChange listener stored (count=%d)", g_rot_cb_count);
            }
        }
        napi_value u = 0; g_api.get_undefined(env, &u); return u;
    }
    /* Not rotationChange -> delegate to the original on() with proper `this`. */
    napi_value orig = load_ref(env, g_orig_on_ref);
    napi_value self = load_ref(env, g_window_ref);
    if (orig) {
        napi_value undef = 0, ret = 0;
        g_api.get_undefined(env, &undef);
        g_api.call_function(env, self ? self : undef, orig, argc, argv, &ret);
        return ret;
    }
    napi_value u = 0; g_api.get_undefined(env, &u); return u;
}

static napi_value cb_off(napi_env env, napi_callback_info info)
{
    resolve_api();
    size_t argc = 4;
    napi_value argv[4] = {0};
    g_api.get_cb_info(env, info, &argc, argv, 0, 0);
    if ((argc >= 1 && cb_arg_is_string(env, argv[0], "rotationChange")) || argc == 1) {
        if (argc == 1 && cb_arg_is_string(env, argv[0], "rotationChange")) {
            g_rot_cb_count = 0;
            WNS_LOG("rotationChange listeners cleared");
            napi_value u = 0; g_api.get_undefined(env, &u); return u;
        }
        if (argc >= 2) {
            /* remove the matching ref (or all if callback omitted) */
            if (!argv[1]) { g_rot_cb_count = 0; }
            else {
                for (int i = 0; i < g_rot_cb_count; i++) {
                    napi_value fn = 0;
                    g_api.get_reference_value(env, g_rot_cb[i], &fn);
                    int eq = 0;
                    /* shallow identity compare: reference pointers differ; just drop all on off */
                    (void)eq;
                }
                g_rot_cb_count = 0;
            }
            WNS_LOG("rotationChange listeners cleared");
            napi_value u = 0; g_api.get_undefined(env, &u); return u;
        }
    }
    napi_value orig = load_ref(env, g_orig_off_ref);
    napi_value self = load_ref(env, g_window_ref);
    if (orig) {
        napi_value undef = 0, ret = 0;
        g_api.get_undefined(env, &undef);
        g_api.call_function(env, self ? self : undef, orig, argc, argv, &ret);
        return ret;
    }
    napi_value u = 0; g_api.get_undefined(env, &u); return u;
}

static napi_value cb_set_preferred_orientation(napi_env env, napi_callback_info info)
{
    resolve_api();
    size_t argc = 4;
    napi_value argv[4] = {0};
    g_api.get_cb_info(env, info, &argc, argv, 0, 0);
    int32_t orient = -1;
    if (argc >= 1) {
        uint32_t v = 0;
        if (g_api.get_value_uint32(env, argv[0], &v) == NAPI_OK) orient = (int32_t)v;
    }
    /* ArkUI-X's Java adapter (ohos.stage.ability.adapter.SubWindowManager
     * .requestOrientation) only understands 0..4 and maps them to Android:
     *   0/1 -> SCREEN_ORIENTATION_PORTRAIT(1)
     *   2   -> SCREEN_ORIENTATION_REVERSE_LANDSCAPE(8)
     *   3   -> SCREEN_ORIENTATION_REVERSE_PORTRAIT(9)
     *   4   -> SCREEN_ORIENTATION_LANDSCAPE(0)
     *   other -> setRequestedOrientation(-1) == SCREEN_ORIENTATION_UNSPECIFIED,
     *            i.e. follow the Android sensor / system auto-rotate setting.
     *
     * The SDK Orientation enum has different values than this legacy 0..4
     * table, so translate only the values that request a fixed direction.
     * AUTO_ROTATION(5) and AUTO_ROTATION_RESTRICTED(8) must NOT become 2:
     * 2 means HORIZONTAL here and forces REVERSE_LANDSCAPE, which made any
     * HAP with `"orientation": "auto_rotation"` (e.g. Mosaic-Demo) open in
     * landscape.  Leaving them untranslated falls through to
     * SCREEN_ORIENTATION_UNSPECIFIED, which is what auto-rotation means. */
    int32_t native_orient = orient;
    switch (orient) {
        case 6: /* AUTO_ROTATION_PORTRAIT */         native_orient = 1; break;
        case 7: /* AUTO_ROTATION_LANDSCAPE */        native_orient = 2; break;
        case 9: /* AUTO_ROTATION_PORTRAIT_RESTRICTED */ native_orient = 1; break;
        case 10: /* AUTO_ROTATION_LANDSCAPE_RESTRICTED */ native_orient = 2; break;
        case 11: /* LOCKED */                        native_orient = 1; break;
        default: break;
    }
    WNS_LOG("setPreferredOrientation(%d) intercepted -> native %d", orient, native_orient);
    /* invoke the original so libarkui requests the Android orientation */
    napi_value ret = 0;
    napi_value orig = load_ref(env, g_orig_set_pref_ref);
    napi_value self = load_ref(env, g_window_ref);
    if (orig) {
        napi_value undef = 0;
        g_api.get_undefined(env, &undef);
        napi_value call_argv[4] = { argv[0], argv[1], argv[2], argv[3] };
        napi_value translated = 0;
        if (native_orient != orient &&
            g_api.create_int32 &&
            g_api.create_int32(env, native_orient, &translated) == NAPI_OK) {
            call_argv[0] = translated;
        }
        g_api.call_function(env, self ? self : undef, orig, argc, call_argv, &ret);
    }
    /* Save orientation state for getPreferredOrientation. */
    if (orient >= 0) g_preferred_orientation = orient;
    /* Dispatch synthetic rotation events carrying the requested orientation. */
    if (orient >= 0) {
        fire_rotation_events(env, orient);
    }
    return ret;
}


/* ── window module exports: add RotationChangeType / RectType ──────────
 * HAP rotation listeners read window.RotationChangeType.WINDOW_WILL_ROTATE
 * (0) / WINDOW_DID_ROTATE (1) and window.RectType (RELATIVE_TO_SCREEN=0,
 * RELATIVE_TO_PARENT_WINDOW=1).  ArkUI-X's JsWindowManagerInit does not
 * export these enums, so the fullscreen route throws
 * "Cannot read property WINDOW_WILL_ROTATE of undefined".
 *
 * The window module's exports object is filled lazily by
 * SetWindowObjectProperties() using napi_set_named_property.  We intercept
 * that call: when the last window-module enum ("AvoidAreaType") is set on the
 * module exports object, we attach the two missing enums to the same object. */


static napi_value make_enum(napi_env env, const char *k0, int32_t v0,
                            const char *k1, int32_t v1)
{
    napi_value o = 0;
    if (g_api.create_object(env, &o) != NAPI_OK) return 0;
    napi_value v = 0;
    if (g_api.create_int32(env, v0, &v) == NAPI_OK)
        g_api.set_named_property(env, o, k0, v);
    if (g_api.create_int32(env, v1, &v) == NAPI_OK)
        g_api.set_named_property(env, o, k1, v);
    return o;
}

static int g_window_exports_patched;

/* GOT redirect target: replaces napi_set_named_property in libarkui_android.so. */
napi_status hoa_napi_set_named_property_observer(napi_env env, napi_value object,
                                                 const char *utf8name,
                                                 napi_value value)
{
    resolve_api();
    if (!g_api.real_set_named_property)
        return (g_api.set_named_property ? g_api.set_named_property(env, object, utf8name, value) : 1);
    napi_status st = g_api.real_set_named_property(env, object, utf8name, value);
    if (utf8name && object && st == NAPI_OK &&
        strcmp(utf8name, "AvoidAreaType") == 0 && !g_window_exports_patched) {
        g_window_exports_patched = 1;
        napi_value rct = make_enum(env, "WINDOW_WILL_ROTATE", 0, "WINDOW_DID_ROTATE", 1);
        if (rct) g_api.real_set_named_property(env, object, "RotationChangeType", rct);
        napi_value rt = make_enum(env, "RELATIVE_TO_SCREEN", 0,
                                  "RELATIVE_TO_PARENT_WINDOW", 1);
        if (rt) g_api.real_set_named_property(env, object, "RectType", rt);
        WNS_LOG("window module exports patched: added RotationChangeType/RectType");
    }
    return st;
}

/* GOT redirect target: replaces napi_wrap in libarkui_android.so. */
napi_status hoa_napi_wrap_observer(napi_env env, napi_value js_object,
                                   void *native_object, napi_finalize finalize_cb,
                                   void *finalize_hint, napi_ref *result)
{
    resolve_api();
    if (!g_api.ok) return 1;
    napi_status st = g_api.real_wrap(env, js_object, native_object, finalize_cb,
                                     finalize_hint, result);
    if (js_object) {
        bool is_win = false;
        if (g_api.has_named_property(env, js_object, "setPreferredOrientation", &is_win) == NAPI_OK &&
            is_win) {
            napi_value fn = 0;
            if (g_api.create_function(env, "getPreferredOrientation", NAPI_AUTO_LENGTH,
                                      cb_get_preferred_orientation, 0, &fn) == NAPI_OK) {
                g_api.set_named_property(env, js_object, "getPreferredOrientation", fn);
            }
            if (g_api.create_function(env, "getEnabledSystemBars", NAPI_AUTO_LENGTH,
                                      cb_get_enabled_system_bars, 0, &fn) == NAPI_OK) {
                g_api.set_named_property(env, js_object, "getEnabledSystemBars", fn);
            }
            /* Capture the original on/off/setPreferredOrientation as refs
             * (a raw napi_value is only valid within the current handle scope). */
            napi_value orig = 0;
            if (g_api.create_reference(env, js_object, 1, &g_window_ref) != NAPI_OK)
                g_window_ref = 0;
            if (g_api.get_named_property(env, js_object, "on", &orig) == NAPI_OK)
                g_api.create_reference(env, orig, 1, &g_orig_on_ref);
            if (g_api.get_named_property(env, js_object, "off", &orig) == NAPI_OK)
                g_api.create_reference(env, orig, 1, &g_orig_off_ref);
            if (g_api.get_named_property(env, js_object, "setPreferredOrientation", &orig) == NAPI_OK)
                g_api.create_reference(env, orig, 1, &g_orig_set_pref_ref);
            if (g_api.create_function(env, "on", NAPI_AUTO_LENGTH, cb_on, 0, &fn) == NAPI_OK)
                g_api.set_named_property(env, js_object, "on", fn);
            if (g_api.create_function(env, "off", NAPI_AUTO_LENGTH, cb_off, 0, &fn) == NAPI_OK)
                g_api.set_named_property(env, js_object, "off", fn);
            if (g_api.create_function(env, "setPreferredOrientation", NAPI_AUTO_LENGTH,
                                      cb_set_preferred_orientation, 0, &fn) == NAPI_OK)
                g_api.set_named_property(env, js_object, "setPreferredOrientation", fn);
            WNS_LOG("JsWindow patched: added getPreferredOrientation/getEnabledSystemBars + rotationChange");
        }
    }
    return st;
}
