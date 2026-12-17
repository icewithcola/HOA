#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mock_napi.h"
#include "hoa_napi_shim.h"
#include "hoa_json.h"
#include "hoa_platform_bridge.h"

static napi_value g_mock_global = NULL;

napi_status napi_ref_threadsafe_function(napi_env env, napi_threadsafe_function func)
{
    (void)env; (void)func;
    return napi_ok;
}

napi_status napi_unref_threadsafe_function(napi_env env, napi_threadsafe_function func)
{
    (void)env; (void)func;
    return napi_ok;
}

napi_status napi_get_global(napi_env env, napi_value *result)
{
    if (!g_mock_global) {
        g_mock_global = mock_alloc_val(env, napi_object);
    }
    *result = g_mock_global;
    return napi_ok;
}

typedef struct {
    void *buf;
    size_t len;
} MockBuf;

napi_status napi_create_arraybuffer(
    napi_env env, size_t byte_length, void **data, napi_value *result)
{
    MockBuf *mb = (MockBuf *)calloc(1, sizeof(*mb));
    mb->buf = calloc(1, byte_length ? byte_length : 1);
    mb->len = byte_length;
    napi_value v = mock_alloc_val(env, napi_object);
    v->wrapped = mb;
    if (data) *data = mb->buf;
    *result = v;
    return napi_ok;
}

napi_status napi_get_arraybuffer_info(
    napi_env env, napi_value arraybuffer, void **data, size_t *byte_length)
{
    (void)env;
    if (!arraybuffer || !arraybuffer->wrapped) return napi_invalid_arg;
    MockBuf *mb = (MockBuf *)arraybuffer->wrapped;
    if (data) *data = mb->buf;
    if (byte_length) *byte_length = mb->len;
    return napi_ok;
}

napi_status napi_create_typedarray(
    napi_env env, napi_typedarray_type type, size_t length, napi_value arraybuffer,
    size_t byte_offset, napi_value *result)
{
    (void)type; (void)length; (void)byte_offset;
    napi_value v = mock_alloc_val(env, napi_object);
    v->wrapped = arraybuffer ? arraybuffer->wrapped : NULL;
    v->num_val = 777; /* tag as typedarray */
    *result = v;
    return napi_ok;
}

napi_status napi_is_typedarray(napi_env env, napi_value value, int *result)
{
    (void)env;
    *result = (value && value->num_val == 777 && value->wrapped != NULL) ? 1 : 0;
    return napi_ok;
}

napi_status napi_get_typedarray_info(
    napi_env env, napi_value typedarray, napi_typedarray_type *type, size_t *length,
    void **data, napi_value *arraybuffer, size_t *byte_offset)
{
    (void)env; (void)arraybuffer;
    if (!typedarray || !typedarray->wrapped) return napi_invalid_arg;
    MockBuf *mb = (MockBuf *)typedarray->wrapped;
    if (type) *type = napi_uint8_array;
    if (length) *length = mb->len;
    if (data) *data = mb->buf;
    if (byte_offset) *byte_offset = 0;
    return napi_ok;
}

napi_status napi_define_class(
    napi_env env, const char *utf8name, size_t length, napi_callback constructor,
    void *data, size_t property_count, const napi_property_descriptor *properties,
    napi_value *result)
{
    (void)length;
    napi_value fn = NULL;
    napi_create_function(env, utf8name, NAPI_AUTO_LENGTH, constructor, data, &fn);
    napi_value proto = mock_alloc_val(env, napi_object);
    napi_set_named_property(env, fn, "prototype", proto);
    for (size_t i = 0; i < property_count; ++i) {
        if (properties[i].value) {
            napi_set_named_property(env, fn, properties[i].utf8name, properties[i].value);
        }
    }
    *result = fn;
    return napi_ok;
}

napi_status napi_new_instance(
    napi_env env, napi_value cons, size_t argc, const napi_value *argv, napi_value *result)
{
    napi_value inst = mock_alloc_val(env, napi_object);
    if (cons && cons->fn) {
        struct napi_callback_info__ info = { argc, (napi_value *)argv, inst, cons->fn_data };
        napi_value ret = cons->fn(env, &info);
        if (ret) inst = ret;
    }
    *result = inst;
    return napi_ok;
}

napi_status napi_get_property_names(napi_env env, napi_value object, napi_value *result)
{
    napi_value arr = NULL;
    napi_create_array(env, &arr);
    uint32_t idx = 0;
    for (MockProp *p = object ? object->props : NULL; p; p = p->next) {
        napi_value k = NULL;
        napi_create_string_utf8(env, p->key, NAPI_AUTO_LENGTH, &k);
        napi_set_element(env, arr, idx++, k);
    }
    *result = arr;
    return napi_ok;
}

/* ── Mock Platform Bridge ───────────────────────────────────────────────── */

static char g_last_mod[64];
static char g_last_method[64];
static char g_last_args[2048];
static char g_next_reply[2048] = "{\"ok\":true,\"value\":null}";
static hoa_bridge_event_cb g_sub_cb = NULL;
static void *g_sub_user = NULL;
static int g_sub_id = 1;

int hoa_bridge_ready(void) { return 1; }
void hoa_bridge_free(char *ptr) { free(ptr); }

char *hoa_bridge_call(const char *module, const char *method, const char *args_json)
{
    snprintf(g_last_mod, sizeof(g_last_mod), "%s", module ? module : "");
    snprintf(g_last_method, sizeof(g_last_method), "%s", method ? method : "");
    snprintf(g_last_args, sizeof(g_last_args), "%s", args_json ? args_json : "");
    return hoa_strdup(g_next_reply);
}

int hoa_bridge_subscribe(const char *module, hoa_bridge_event_cb cb, void *user)
{
    (void)module;
    g_sub_cb = cb;
    g_sub_user = user;
    return g_sub_id++;
}

void hoa_bridge_unsubscribe(int id)
{
    (void)id;
    g_sub_cb = NULL;
    g_sub_user = NULL;
}

/* ── External shim init functions ───────────────────────────────────────── */

extern napi_value HoaTest_AvSessionInit(napi_env env, napi_value exports);
extern napi_value HoaTest_BgTaskInit(napi_env env, napi_value exports);
extern napi_value HoaTest_WorkSchedulerInit(napi_env env, napi_value exports);
extern napi_value HoaTest_FileShareInit(napi_env env, napi_value exports);
extern napi_value HoaTest_UiMaterialInit(napi_env env, napi_value exports);
extern napi_value HoaTest_TextProcessingInit(napi_env env, napi_value exports);
extern napi_value HoaTest_FaultLoggerInit(napi_env env, napi_value exports);
extern napi_value HoaTest_AssetInit(napi_env env, napi_value exports);
extern napi_value HoaTest_FileUriInit(napi_env env, napi_value exports);
extern napi_value HoaTest_FormBindingDataInit(napi_env env, napi_value exports);
extern napi_value HoaTest_FormProviderInit(napi_env env, napi_value exports);

static int32_t get_int_prop(napi_env env, napi_value obj, const char *k)
{
    napi_value v = NULL;
    int32_t out = -99999;
    if (napi_get_named_property(env, obj, k, &v) == napi_ok && v) {
        napi_get_value_int32(env, v, &out);
    }
    return out;
}

static napi_value call_method(napi_env env, napi_value recv, const char *name, size_t argc, napi_value *argv)
{
    napi_value fn = NULL, res = NULL;
    assert(napi_get_named_property(env, recv, name, &fn) == napi_ok && fn);
    assert(napi_call_function(env, recv, fn, argc, argv, &res) == napi_ok);
    return res;
}

static int g_seek_calls = 0;
static int64_t g_last_seek_ms = -1;
static napi_value on_seek_cb(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    if (argc == 1) napi_get_value_int64(env, argv[0], &g_last_seek_ms);
    g_seek_calls++;
    return NULL;
}

static int g_ws_dispatched = 0;
static napi_value on_ws_dispatch(napi_env env, napi_callback_info info)
{
    (void)env; (void)info;
    g_ws_dispatched++;
    return NULL;
}

static void test_json(void)
{
    HoaJsonBuf jb;
    hoa_jbuf_init(&jb);
    hoa_jbuf_cstr(&jb, "{\"text\":");
    hoa_jbuf_str(&jb, "hello\n\"world\"\\");
    hoa_jbuf_cstr(&jb, ",\"arr\":[1,true,null]}");
    assert(!jb.error);
    HoaJsonVal *v = hoa_json_parse(jb.data);
    assert(v && v->type == HOA_JSON_OBJECT);
    assert(strcmp(hoa_json_str(hoa_json_get(v, "text"), ""), "hello\n\"world\"\\") == 0);
    const HoaJsonVal *arr = hoa_json_get(v, "arr");
    assert(hoa_json_len(arr) == 3);
    assert(hoa_json_i64(hoa_json_at(arr, 0), 0) == 1);
    assert(hoa_json_bool(hoa_json_at(arr, 1), 0) == 1);
    assert(hoa_json_at(arr, 2)->type == HOA_JSON_NULL);
    hoa_json_free(v);
    hoa_jbuf_free(&jb);

    HoaJsonVal *u = hoa_json_parse("{\"s\":\"\\u4e2d\\u6587\\uD83C\\uDFB5\"}");
    assert(u != NULL);
    assert(strcmp(hoa_json_str(hoa_json_get(u, "s"), ""), "中文🎵") == 0);
    hoa_json_free(u);
    assert(hoa_json_parse("{bad") == NULL);
}

static void test_avsession(napi_env env)
{
    napi_value exports = NULL;
    napi_create_object(env, &exports);
    HoaTest_AvSessionInit(env, exports);

    napi_value ps = NULL, lm = NULL;
    napi_get_named_property(env, exports, "PlaybackState", &ps);
    napi_get_named_property(env, exports, "LoopMode", &lm);
    assert(get_int_prop(env, ps, "PLAYBACK_STATE_PLAY") == 2);
    assert(get_int_prop(env, lm, "LOOP_MODE_SHUFFLE") == 3);

    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":\"hoa_avs_1\"}");
    napi_value ctx = NULL, tag = NULL, type = NULL;
    napi_create_object(env, &ctx);
    napi_create_string_utf8(env, "Neri", NAPI_AUTO_LENGTH, &tag);
    napi_create_string_utf8(env, "audio", NAPI_AUTO_LENGTH, &type);
    napi_value args[3] = { ctx, tag, type };
    napi_value p = call_method(env, exports, "createAVSession", 3, args);
    assert(p->is_promise && p->promise_resolved);
    napi_value sess = p->promise_result;

    napi_value seek_str = NULL, seek_fn = NULL;
    napi_create_string_utf8(env, "seek", NAPI_AUTO_LENGTH, &seek_str);
    napi_create_function(env, "onSeek", NAPI_AUTO_LENGTH, on_seek_cb, NULL, &seek_fn);
    napi_value on_args[2] = { seek_str, seek_fn };
    call_method(env, sess, "on", 2, on_args);

    assert(g_sub_cb != NULL);
    g_sub_cb("multimedia.avsession", "seek", "{\"sessionId\":\"hoa_avs_1\",\"arg\":42000}", g_sub_user);
    mock_napi_pump(env);
    assert(g_seek_calls == 1 && g_last_seek_ms == 42000);

    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":null}");
    napi_value dp = call_method(env, sess, "destroy", 0, NULL);
    assert(dp->promise_resolved);
    assert(strcmp(g_last_method, "destroy") == 0);
}

static void test_work_and_bg_and_fileshare(napi_env env)
{
    napi_value bg_exp = NULL;
    napi_create_object(env, &bg_exp);
    HoaTest_BgTaskInit(env, bg_exp);
    napi_value bg_mode = NULL;
    napi_get_named_property(env, bg_exp, "BackgroundMode", &bg_mode);
    assert(get_int_prop(env, bg_mode, "AUDIO_PLAYBACK") == 2);

    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":{\"continuousTaskId\":1,\"notificationId\":4100}}");
    napi_value ctx = NULL, mode = NULL, wa = NULL;
    napi_create_object(env, &ctx);
    napi_create_int32(env, 2, &mode);
    napi_create_object(env, &wa);
    napi_value bargs[3] = { ctx, mode, wa };
    napi_value bp = call_method(env, bg_exp, "startBackgroundRunning", 3, bargs);
    assert(bp->promise_resolved);
    assert(strcmp(g_last_mod, "resourceschedule.backgroundTaskManager") == 0);

    /* WorkScheduler */
    napi_value ws_exp = NULL;
    napi_create_object(env, &ws_exp);
    HoaTest_WorkSchedulerInit(env, ws_exp);
    napi_value global = NULL, disp_fn = NULL;
    napi_get_global(env, &global);
    napi_create_function(env, "disp", NAPI_AUTO_LENGTH, on_ws_dispatch, NULL, &disp_fn);
    napi_set_named_property(env, global, "__hoaWorkSchedulerDispatch", disp_fn);

    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":null}");
    napi_value wi = NULL;
    napi_create_object(env, &wi);
    hoa_napi_set_int(env, wi, "workId", 101);
    hoa_napi_set_str(env, wi, "bundleName", "com.sc.neriplayer");
    hoa_napi_set_str(env, wi, "abilityName", "SyncWorkSchedulerAbility");
    call_method(env, ws_exp, "startWork", 1, &wi);
    assert(g_sub_cb != NULL);
    g_sub_cb("resourceschedule.workScheduler", "workStart",
             "{\"workId\":101,\"bundleName\":\"com.sc.neriplayer\",\"abilityName\":\"SyncWorkSchedulerAbility\"}",
             g_sub_user);
    mock_napi_pump(env);
    assert(g_ws_dispatched == 1);

    /* FileShare */
    napi_value fs_exp = NULL;
    napi_create_object(env, &fs_exp);
    HoaTest_FileShareInit(env, fs_exp);
    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":[true]}");
    napi_value parr = NULL, pol = NULL;
    napi_create_array(env, &parr);
    napi_create_object(env, &pol);
    hoa_napi_set_str(env, pol, "uri", "file:///data/test.mp3");
    hoa_napi_set_int(env, pol, "operationMode", 1);
    napi_set_element(env, parr, 0, pol);
    napi_value fp = call_method(env, fs_exp, "checkPersistentPermission", 1, &parr);
    assert(fp->promise_resolved && fp->promise_result->is_array && fp->promise_result->elem_len == 1);
}

static void test_misc_modules(napi_env env)
{
    /* uiMaterial */
    napi_value um_exp = NULL;
    napi_create_object(env, &um_exp);
    HoaTest_UiMaterialInit(env, um_exp);
    snprintf(g_next_reply, sizeof(g_next_reply),
             "{\"ok\":true,\"value\":{\"immersiveSupported\":true,\"level\":0,\"state\":1,\"type\":2}}");
    napi_value sup = call_method(env, um_exp, "isImmersiveMaterialSupported", 0, NULL);
    assert(sup->type == napi_boolean && sup->bool_val == 1);
    napi_value imm_ctor = NULL, imm = NULL;
    napi_get_named_property(env, um_exp, "ImmersiveMaterial", &imm_ctor);
    assert(napi_new_instance(env, imm_ctor, 0, NULL, &imm) == napi_ok);
    assert(get_int_prop(env, imm, "type") == 2);

    /* textProcessing */
    napi_value tp_exp = NULL;
    napi_create_object(env, &tp_exp);
    HoaTest_TextProcessingInit(env, tp_exp);
    napi_value et = NULL;
    napi_get_named_property(env, tp_exp, "EntityType", &et);
    napi_value et_name = NULL;
    napi_get_named_property(env, et, "NAME", &et_name);
    assert(strcmp(et_name->str_val, "name") == 0);
    snprintf(g_next_reply, sizeof(g_next_reply),
             "{\"ok\":true,\"value\":[{\"word\":\"晴天\",\"wordTag\":\"n\"}]}");
    napi_value txt = NULL;
    napi_create_string_utf8(env, "晴天", NAPI_AUTO_LENGTH, &txt);
    napi_value tp_p = call_method(env, tp_exp, "getWordSegment", 1, &txt);
    assert(tp_p->promise_resolved && tp_p->promise_result->elem_len == 1);

    /* faultLogger */
    napi_value fl_exp = NULL;
    napi_create_object(env, &fl_exp);
    HoaTest_FaultLoggerInit(env, fl_exp);
    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":[]}");
    napi_value ft = NULL;
    napi_create_int32(env, 3, &ft);
    napi_value fl_p = call_method(env, fl_exp, "querySelfFaultLog", 1, &ft);
    assert(fl_p->promise_resolved && fl_p->promise_result->is_array);

    /* security.asset */
    napi_value as_exp = NULL;
    napi_create_object(env, &as_exp);
    HoaTest_AssetInit(env, as_exp);
    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":false,\"code\":24000002,\"message\":\"Asset not found\"}");
    napi_value qobj = NULL, ab = NULL, ta = NULL;
    void *ab_ptr = NULL;
    napi_create_object(env, &qobj);
    napi_create_arraybuffer(env, 3, &ab_ptr, &ab);
    memcpy(ab_ptr, "key", 3);
    napi_create_typedarray(env, napi_uint8_array, 3, ab, 0, &ta);
    napi_set_named_property(env, qobj, "536870914", ta); /* ALIAS */
    napi_value ap = call_method(env, as_exp, "query", 1, &qobj);
    assert(ap->promise_rejected);
    assert(get_int_prop(env, ap->promise_result, "code") == 24000002);

    /* file.fileuri */
    napi_value fu_exp = NULL;
    napi_create_object(env, &fu_exp);
    HoaTest_FileUriInit(env, fu_exp);
    napi_value fu_ctor = NULL, fu_arg = NULL, fu_inst = NULL, fu_p = NULL, fu_n = NULL;
    napi_get_named_property(env, fu_exp, "FileUri", &fu_ctor);
    napi_create_string_utf8(env, "file://docs/storage/Users/music/song.flac", NAPI_AUTO_LENGTH, &fu_arg);
    assert(napi_new_instance(env, fu_ctor, 1, &fu_arg, &fu_inst) == napi_ok);
    napi_get_named_property(env, fu_inst, "path", &fu_p);
    napi_get_named_property(env, fu_inst, "name", &fu_n);
    assert(strcmp(fu_p->str_val, "/storage/Users/music/song.flac") == 0);
    assert(strcmp(fu_n->str_val, "song.flac") == 0);

    /* formBindingData & formProvider */
    napi_value fb_exp = NULL, fp_exp = NULL;
    napi_create_object(env, &fb_exp);
    napi_create_object(env, &fp_exp);
    HoaTest_FormBindingDataInit(env, fb_exp);
    HoaTest_FormProviderInit(env, fp_exp);
    napi_value fdata = NULL;
    napi_create_object(env, &fdata);
    hoa_napi_set_str(env, fdata, "title", "Test");
    napi_value fbd = call_method(env, fb_exp, "createFormBindingData", 1, &fdata);
    assert(fbd != NULL);

    snprintf(g_next_reply, sizeof(g_next_reply), "{\"ok\":true,\"value\":null}");
    napi_value fid = NULL;
    napi_create_string_utf8(env, "1001", NAPI_AUTO_LENGTH, &fid);
    napi_value up_args[2] = { fid, fbd };
    napi_value fpp = call_method(env, fp_exp, "updateForm", 2, up_args);
    assert(fpp->promise_resolved);
}

int main(void)
{
    test_json();
    napi_env env = mock_napi_create_env();
    test_avsession(env);
    test_work_and_bg_and_fileshare(env);
    test_misc_modules(env);
    mock_napi_destroy_env(env);
    printf("napi_shims_host_test: ALL PASSED\n");
    return 0;
}
