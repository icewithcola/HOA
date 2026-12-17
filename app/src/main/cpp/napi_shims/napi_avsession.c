/*
 * @ohos:multimedia.avsession NAPI shim backed by Android MediaSession + MediaStyle notification.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdlib.h>
#include <string.h>

typedef struct {
    char session_id[64];
    int destroyed;
    HoaEventHub hub;
} HoaAvSession;

static void avs_call_js(
    napi_env env, napi_value js_cb, const char *event, const char *payload_json, void *user)
{
    HoaAvSession *s = (HoaAvSession *)user;
    if (!s || s->destroyed || !env || !js_cb || !event) return;

    HoaJsonVal *root = hoa_json_parse(payload_json);
    if (!root) return;
    const char *sid = hoa_json_str(hoa_json_get(root, "sessionId"), "");
    if (strcmp(sid, s->session_id) != 0) {
        hoa_json_free(root);
        return;
    }

    const HoaJsonVal *arg_v = hoa_json_get(root, "arg");
    napi_value recv = NULL;
    napi_value argv[1] = { NULL };
    size_t argc = 0;
    napi_get_undefined(env, &recv);

    if (strcmp(event, "seek") == 0) {
        napi_create_int64(env, hoa_json_i64(arg_v, 0), &argv[0]);
        argc = 1;
    } else if (strcmp(event, "setSpeed") == 0) {
        napi_create_double(env, hoa_json_double(arg_v, 1.0), &argv[0]);
        argc = 1;
    } else if (strcmp(event, "setLoopMode") == 0) {
        napi_create_int32(env, (int32_t)hoa_json_i64(arg_v, 0), &argv[0]);
        argc = 1;
    } else if (strcmp(event, "toggleFavorite") == 0) {
        napi_create_string_utf8(env, hoa_json_str(arg_v, ""), HOA_NAPI_AUTO_LENGTH, &argv[0]);
        argc = 1;
    }

    napi_value ignored = NULL;
    napi_call_function(env, recv, js_cb, argc, argc ? argv : NULL, &ignored);
    hoa_json_free(root);
}

static void AvsFinalize(napi_env env, void *data, void *hint)
{
    HoaAvSession *s = (HoaAvSession *)data;
    (void)env;
    (void)hint;
    if (!s) return;
    if (!s->destroyed) {
        s->destroyed = 1;
        HoaJsonBuf jb;
        hoa_jbuf_init(&jb);
        hoa_jbuf_cstr(&jb, "[");
        hoa_jbuf_str(&jb, s->session_id);
        hoa_jbuf_cstr(&jb, "]");
        if (!jb.error && jb.data) {
            HoaJsonVal *r = NULL;
            hoa_bridge_rpc("multimedia.avsession", "destroy", jb.data, &r, NULL, NULL, NULL, 0);
            hoa_json_free(r);
        }
        hoa_jbuf_free(&jb);
    }
    hoa_hub_destroy(&s->hub);
    free(s);
}

static HoaAvSession *AvsFromThis(napi_env env, napi_callback_info info)
{
    napi_value self = NULL;
    HoaAvSession *s = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &self, NULL);
    if (!self || napi_unwrap(env, self, (void **)&s) != napi_ok) return NULL;
    return s;
}

static napi_value AvsSimpleSessionCall(napi_env env, napi_callback_info info, const char *method, int mark_destroyed)
{
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }
    if (mark_destroyed) {
        s->destroyed = 1;
        hoa_hub_destroy(&s->hub);
    }
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, s->session_id);
    hoa_jbuf_cstr(&jb, "]");
    napi_value ret = hoa_bridge_async_call(
        env, info, "multimedia.avsession", method, jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AvsActivate(napi_env env, napi_callback_info info)
{
    return AvsSimpleSessionCall(env, info, "activate", 0);
}

static napi_value AvsDeactivate(napi_env env, napi_callback_info info)
{
    return AvsSimpleSessionCall(env, info, "deactivate", 0);
}

static napi_value AvsDestroy(napi_env env, napi_callback_info info)
{
    return AvsSimpleSessionCall(env, info, "destroy", 1);
}

static void jbuf_append_opt_str(
    napi_env env, napi_value obj, const char *prop, const char *json_key, HoaJsonBuf *jb, int *first)
{
    napi_value v = NULL;
    if (!hoa_napi_is_object(env, obj)) return;
    if (napi_get_named_property(env, obj, prop, &v) != napi_ok || !v) return;
    char *s = hoa_napi_dup_str(env, v, NULL);
    if (s) {
        hoa_jbuf_key(jb, json_key, first);
        hoa_jbuf_str(jb, s);
        free(s);
    }
}

static napi_value AvsSetMetadata(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "AVMetadata object expected");
    }

    napi_value meta = argv[0];
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, s->session_id);
    hoa_jbuf_cstr(&jb, ",{");
    int first = 1;
    jbuf_append_opt_str(env, meta, "assetId", "assetId", &jb, &first);
    jbuf_append_opt_str(env, meta, "title", "title", &jb, &first);
    jbuf_append_opt_str(env, meta, "artist", "artist", &jb, &first);
    jbuf_append_opt_str(env, meta, "album", "album", &jb, &first);
    jbuf_append_opt_str(env, meta, "lyric", "lyric", &jb, &first);
    jbuf_append_opt_str(env, meta, "singleLyricText", "singleLyricText", &jb, &first);

    int64_t duration = 0;
    if (hoa_napi_get_opt_i64_prop(env, meta, "duration", &duration)) {
        hoa_jbuf_key(&jb, "duration", &first);
        hoa_jbuf_i64(&jb, duration);
    }

    napi_value img_val = NULL;
    if (napi_get_named_property(env, meta, "mediaImage", &img_val) == napi_ok && img_val) {
        char *img_s = hoa_napi_dup_str(env, img_val, NULL);
        if (!img_s && hoa_napi_is_object(env, img_val)) {
            napi_value u = NULL;
            if (napi_get_named_property(env, img_val, "uri", &u) == napi_ok && u) {
                img_s = hoa_napi_dup_str(env, u, NULL);
            }
        }
        if (img_s) {
            hoa_jbuf_key(&jb, "mediaImage", &first);
            hoa_jbuf_str(&jb, img_s);
            free(img_s);
        }
    }
    hoa_jbuf_cstr(&jb, "}]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "multimedia.avsession", "setAVMetadata", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AvsSetPlaybackState(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        return hoa_napi_async_error(env, info, 401, "AVPlaybackState object expected");
    }

    napi_value st = argv[0];
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, s->session_id);
    hoa_jbuf_cstr(&jb, ",{");
    int first = 1;

    int64_t val_i64 = 0;
    double val_d = 1.0;
    int val_b = 0;

    if (hoa_napi_get_opt_i64_prop(env, st, "state", &val_i64)) {
        hoa_jbuf_key(&jb, "state", &first);
        hoa_jbuf_i64(&jb, val_i64);
    }
    if (hoa_napi_get_opt_double_prop(env, st, "speed", &val_d)) {
        hoa_jbuf_key(&jb, "speed", &first);
        hoa_jbuf_double(&jb, val_d);
    }
    if (hoa_napi_get_opt_i64_prop(env, st, "duration", &val_i64)) {
        hoa_jbuf_key(&jb, "duration", &first);
        hoa_jbuf_i64(&jb, val_i64);
    }
    if (hoa_napi_get_opt_i64_prop(env, st, "loopMode", &val_i64)) {
        hoa_jbuf_key(&jb, "loopMode", &first);
        hoa_jbuf_i64(&jb, val_i64);
    }
    if (hoa_napi_get_opt_bool_prop(env, st, "isFavorite", &val_b)) {
        hoa_jbuf_key(&jb, "isFavorite", &first);
        hoa_jbuf_bool(&jb, val_b);
    }

    napi_value pos = NULL;
    if (napi_get_named_property(env, st, "position", &pos) == napi_ok && hoa_napi_is_object(env, pos)) {
        int64_t elapsed = 0, updated = 0;
        int pfirst = 1;
        hoa_jbuf_key(&jb, "position", &first);
        hoa_jbuf_cstr(&jb, "{");
        if (hoa_napi_get_opt_i64_prop(env, pos, "elapsedTime", &elapsed)) {
            hoa_jbuf_key(&jb, "elapsedTime", &pfirst);
            hoa_jbuf_i64(&jb, elapsed);
        }
        if (hoa_napi_get_opt_i64_prop(env, pos, "updateTime", &updated)) {
            hoa_jbuf_key(&jb, "updateTime", &pfirst);
            hoa_jbuf_i64(&jb, updated);
        }
        hoa_jbuf_cstr(&jb, "}");
    }
    hoa_jbuf_cstr(&jb, "}]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "multimedia.avsession", "setAVPlaybackState", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AvsSetLaunchAbility(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }

    char bundle[128] = { 0 };
    char ability[128] = { 0 };
    if (argc >= 1 && hoa_napi_is_object(env, argv[0])) {
        hoa_napi_get_opt_str_prop(env, argv[0], "bundleName", bundle, sizeof(bundle));
        napi_value w = NULL;
        if (napi_get_named_property(env, argv[0], "want", &w) == napi_ok && hoa_napi_is_object(env, w)) {
            if (!bundle[0]) hoa_napi_get_opt_str_prop(env, w, "bundleName", bundle, sizeof(bundle));
            hoa_napi_get_opt_str_prop(env, w, "abilityName", ability, sizeof(ability));
        }
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, s->session_id);
    hoa_jbuf_cstr(&jb, ",{\"bundleName\":");
    hoa_jbuf_str(&jb, bundle);
    hoa_jbuf_cstr(&jb, ",\"abilityName\":");
    hoa_jbuf_str(&jb, ability);
    hoa_jbuf_cstr(&jb, "}]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "multimedia.avsession", "setLaunchAbility", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AvsSetControlType(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, s->session_id);
    hoa_jbuf_cstr(&jb, ",[");

    int is_arr = 0;
    uint32_t len = 0;
    if (argc >= 1 && argv[0] && napi_is_array(env, argv[0], &is_arr) == napi_ok && is_arr &&
        napi_get_array_length(env, argv[0], &len) == napi_ok) {
        int first = 1;
        for (uint32_t i = 0; i < len; ++i) {
            napi_value elem = NULL;
            if (napi_get_element(env, argv[0], i, &elem) == napi_ok && elem) {
                char *str = hoa_napi_dup_str(env, elem, NULL);
                if (str) {
                    if (!first) hoa_jbuf_cstr(&jb, ",");
                    first = 0;
                    hoa_jbuf_str(&jb, str);
                    free(str);
                }
            }
        }
    }
    hoa_jbuf_cstr(&jb, "]]");

    napi_value ret = hoa_bridge_async_call(
        env, info, "multimedia.avsession", "setMediaCenterControlType", jb.data, NULL, NULL);
    hoa_jbuf_free(&jb);
    return ret;
}

static napi_value AvsGetController(napi_env env, napi_callback_info info)
{
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed) {
        return hoa_napi_async_error(env, info, 6600101, "Session does not exist");
    }
    napi_value ctrl = hoa_napi_empty_object(env);
    hoa_napi_set_str(env, ctrl, "sessionId", s->session_id);
    return hoa_napi_async_return(env, info, ctrl);
}

static napi_value AvsOn(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed || argc < 2 || !hoa_napi_is_function(env, argv[1])) {
        return undef;
    }
    char ev[HOA_EVENT_NAME_MAX];
    if (hoa_napi_get_str(env, argv[0], ev, sizeof(ev), NULL)) {
        hoa_hub_on(&s->hub, env, ev, argv[1]);
    }
    return undef;
}

static napi_value AvsOff(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_value undef = NULL;
    napi_get_undefined(env, &undef);
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    HoaAvSession *s = AvsFromThis(env, info);
    if (!s || s->destroyed || argc < 1) {
        return undef;
    }
    char ev[HOA_EVENT_NAME_MAX];
    if (hoa_napi_get_str(env, argv[0], ev, sizeof(ev), NULL)) {
        hoa_hub_off(&s->hub, env, ev, argc >= 2 ? argv[1] : NULL);
    }
    return undef;
}

static napi_value AvsCreateSession(napi_env env, napi_callback_info info)
{
    size_t argc = 4;
    napi_value argv[4] = { NULL, NULL, NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc < 3) {
        return hoa_napi_async_error(env, info, 401, "createAVSession requires context, tag, type");
    }
    char tag[128];
    char type[32];
    if (!hoa_napi_get_str(env, argv[1], tag, sizeof(tag), NULL) ||
        !hoa_napi_get_str(env, argv[2], type, sizeof(type), NULL)) {
        return hoa_napi_async_error(env, info, 401, "tag and type must be strings");
    }
    if (strcmp(type, "audio") != 0 && strcmp(type, "video") != 0) {
        return hoa_napi_async_error(env, info, 401, "type must be 'audio' or 'video'");
    }

    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "[");
    hoa_jbuf_str(&jb, tag);
    hoa_jbuf_cstr(&jb, ",");
    hoa_jbuf_str(&jb, type);
    hoa_jbuf_cstr(&jb, "]");

    HoaJsonVal *root = NULL;
    const HoaJsonVal *val = NULL;
    int32_t code = -1;
    char err[256];
    int ok = hoa_bridge_rpc("multimedia.avsession", "create", jb.data, &root, &val, &code, err, sizeof(err));
    hoa_jbuf_free(&jb);
    if (!ok) {
        return hoa_napi_async_error(env, info, code, err);
    }

    const char *sid = hoa_json_str(val, "hoa_avs_local");
    HoaAvSession *s = (HoaAvSession *)calloc(1, sizeof(*s));
    if (!s) {
        hoa_json_free(root);
        return hoa_napi_async_error(env, info, -1, "Out of memory");
    }
    snprintf(s->session_id, sizeof(s->session_id), "%s", sid);
    hoa_json_free(root);
    hoa_hub_init(&s->hub, "multimedia.avsession", avs_call_js, s);

    napi_value obj = NULL;
    napi_create_object(env, &obj);
    hoa_napi_set_str(env, obj, "sessionId", s->session_id);
    hoa_napi_set_str(env, obj, "sessionType", type);
    hoa_napi_set_str(env, obj, "sessionTag", tag);
    hoa_napi_set_fn(env, obj, "activate", AvsActivate);
    hoa_napi_set_fn(env, obj, "deactivate", AvsDeactivate);
    hoa_napi_set_fn(env, obj, "destroy", AvsDestroy);
    hoa_napi_set_fn(env, obj, "setAVMetadata", AvsSetMetadata);
    hoa_napi_set_fn(env, obj, "setAVPlaybackState", AvsSetPlaybackState);
    hoa_napi_set_fn(env, obj, "setLaunchAbility", AvsSetLaunchAbility);
    hoa_napi_set_fn(env, obj, "setMediaCenterControlType", AvsSetControlType);
    hoa_napi_set_fn(env, obj, "getController", AvsGetController);
    hoa_napi_set_fn(env, obj, "on", AvsOn);
    hoa_napi_set_fn(env, obj, "off", AvsOff);
    napi_wrap(env, obj, s, AvsFinalize, NULL, NULL);

    return hoa_napi_async_return(env, info, obj);
}

static napi_value AvSessionInit(napi_env env, napi_value exports)
{
    napi_value ps = NULL, lm = NULL, cc = NULL;

    hoa_napi_set_fn(env, exports, "createAVSession", AvsCreateSession);

    napi_create_object(env, &ps);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_INITIAL", 0);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_PREPARE", 1);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_PLAY", 2);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_PAUSE", 3);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_STOP", 4);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_COMPLETED", 5);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_BUFFERING", 6);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_FAST_FORWARD", 7);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_ERROR", 8);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_REWIND", 9);
    hoa_napi_set_int(env, ps, "PLAYBACK_STATE_RELEASE", 10);
    napi_set_named_property(env, exports, "PlaybackState", ps);

    napi_create_object(env, &lm);
    hoa_napi_set_int(env, lm, "LOOP_MODE_SEQUENCE", 0);
    hoa_napi_set_int(env, lm, "LOOP_MODE_SINGLE", 1);
    hoa_napi_set_int(env, lm, "LOOP_MODE_LIST", 2);
    hoa_napi_set_int(env, lm, "LOOP_MODE_SHUFFLE", 3);
    napi_set_named_property(env, exports, "LoopMode", lm);

    napi_create_object(env, &cc);
    hoa_napi_set_int(env, cc, "CATEGORY_LOCAL", 0);
    hoa_napi_set_int(env, cc, "CATEGORY_REMOTE", 1);
    napi_set_named_property(env, exports, "AVCastCategory", cc);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("multimedia.avsession", AvSessionInit)
