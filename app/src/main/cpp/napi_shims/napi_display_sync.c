/*
 * @ohos.graphics.displaySync
 * Delivers vsync frames from OH_DisplaySoloist to the JS callback as
 * { timestamp, targetTimestamp }.
 */
#include "hoa_napi_shim.h"

#include <stdlib.h>

typedef struct OH_DisplaySoloist OH_DisplaySoloist;
typedef void (*OH_DisplaySoloist_FrameCallback)(long long timestamp, long long targetTimestamp, void *data);
typedef struct {
    int32_t min;
    int32_t max;
    int32_t expected;
} HoaSoloistRateRange;

extern OH_DisplaySoloist *OH_DisplaySoloist_Create(int use_exclusive_thread);
extern int32_t OH_DisplaySoloist_Destroy(OH_DisplaySoloist *soloist);
extern int32_t OH_DisplaySoloist_Start(
    OH_DisplaySoloist *soloist, OH_DisplaySoloist_FrameCallback callback, void *data);
extern int32_t OH_DisplaySoloist_Stop(OH_DisplaySoloist *soloist);
extern int32_t OH_DisplaySoloist_SetExpectedFrameRateRange(
    OH_DisplaySoloist *soloist, HoaSoloistRateRange *range);

typedef struct {
    long long timestamp;
    long long target_timestamp;
} HoaFrameData;

typedef struct {
    OH_DisplaySoloist *soloist;
    napi_threadsafe_function tsfn;
    int started;
} HoaDisplaySync;

static void CallFrameJs(napi_env env, napi_value js_callback, void *context, void *data)
{
    HoaFrameData *frame = (HoaFrameData *)data;
    napi_value recv = 0;
    napi_value obj = 0;
    napi_value result = 0;
    (void)context;
    if (env != 0 && js_callback != 0 && frame != 0) {
        napi_get_undefined(env, &recv);
        napi_create_object(env, &obj);
        hoa_napi_set_i64(env, obj, "timestamp", frame->timestamp);
        hoa_napi_set_i64(env, obj, "targetTimestamp", frame->target_timestamp);
        napi_call_function(env, recv, js_callback, 1, &obj, &result);
    }
    free(frame);
}

static void OnSoloistFrame(long long timestamp, long long target_timestamp, void *data)
{
    HoaDisplaySync *sync = (HoaDisplaySync *)data;
    HoaFrameData *frame;
    if (sync == 0 || sync->tsfn == 0) {
        return;
    }
    frame = (HoaFrameData *)malloc(sizeof(*frame));
    if (frame == 0) {
        return;
    }
    frame->timestamp = timestamp;
    frame->target_timestamp = target_timestamp;
    if (napi_call_threadsafe_function(sync->tsfn, frame, napi_tsfn_nonblocking) != napi_ok) {
        free(frame);
    }
}

static void DestroySync(napi_env env, void *data, void *hint)
{
    HoaDisplaySync *sync = (HoaDisplaySync *)data;
    (void)env;
    (void)hint;
    if (sync == 0) {
        return;
    }
    if (sync->soloist != 0) {
        OH_DisplaySoloist_Stop(sync->soloist);
        OH_DisplaySoloist_Destroy(sync->soloist);
        sync->soloist = 0;
    }
    if (sync->tsfn != 0) {
        napi_release_threadsafe_function(sync->tsfn, napi_tsfn_abort);
        sync->tsfn = 0;
    }
    free(sync);
}

static HoaDisplaySync *SyncFromThis(napi_env env, napi_callback_info info)
{
    napi_value self = 0;
    HoaDisplaySync *sync = 0;
    napi_get_cb_info(env, info, 0, 0, &self, 0);
    if (self == 0 || napi_unwrap(env, self, (void **)&sync) != napi_ok) {
        return 0;
    }
    return sync;
}

static napi_value SyncSetRate(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    HoaSoloistRateRange range;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (sync == 0 || sync->soloist == 0 || argc < 1) {
        return undefined;
    }
    range.min = hoa_napi_get_i32(env, argv[0], "min", 0);
    range.max = hoa_napi_get_i32(env, argv[0], "max", 120);
    range.expected = hoa_napi_get_i32(env, argv[0], "expected", 60);
    OH_DisplaySoloist_SetExpectedFrameRateRange(sync->soloist, &range);
    return undefined;
}

static napi_value SyncOn(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    napi_value self = 0;
    napi_value undefined = 0;
    napi_value resource_name = 0;
    HoaDisplaySync *sync = 0;
    napi_get_cb_info(env, info, &argc, argv, &self, 0);
    napi_get_undefined(env, &undefined);
    napi_unwrap(env, self, (void **)&sync);
    if (sync == 0 || argc < 2 || !hoa_napi_string_eq(env, argv[0], "frame") ||
        !hoa_napi_is_function(env, argv[1])) {
        return undefined;
    }
    if (sync->tsfn != 0) {
        napi_release_threadsafe_function(sync->tsfn, napi_tsfn_abort);
        sync->tsfn = 0;
    }
    napi_create_string_utf8(env, "displaySync", HOA_NAPI_AUTO_LENGTH, &resource_name);
    napi_create_threadsafe_function(
        env, argv[1], 0, resource_name, 0, 1, 0, 0, 0, CallFrameJs, &sync->tsfn);
    return undefined;
}

static napi_value SyncOff(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    napi_get_undefined(env, &undefined);
    if (sync != 0 && sync->tsfn != 0) {
        napi_release_threadsafe_function(sync->tsfn, napi_tsfn_abort);
        sync->tsfn = 0;
    }
    return undefined;
}

static napi_value SyncStart(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    napi_get_undefined(env, &undefined);
    if (sync == 0 || sync->soloist == 0 || sync->started) {
        return undefined;
    }
    if (OH_DisplaySoloist_Start(sync->soloist, OnSoloistFrame, sync) == 0) {
        sync->started = 1;
    }
    return undefined;
}

static napi_value SyncStop(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    napi_get_undefined(env, &undefined);
    if (sync != 0 && sync->soloist != 0 && sync->started) {
        OH_DisplaySoloist_Stop(sync->soloist);
        sync->started = 0;
    }
    return undefined;
}

static napi_value DisplaySyncCreate(napi_env env, napi_callback_info info)
{
    HoaDisplaySync *sync;
    napi_value obj = 0;
    (void)info;
    sync = (HoaDisplaySync *)calloc(1, sizeof(*sync));
    if (sync == 0) {
        napi_get_undefined(env, &obj);
        return obj;
    }
    sync->soloist = OH_DisplaySoloist_Create(0);
    napi_create_object(env, &obj);
    hoa_napi_set_fn(env, obj, "setExpectedFrameRateRange", SyncSetRate);
    hoa_napi_set_fn(env, obj, "on", SyncOn);
    hoa_napi_set_fn(env, obj, "off", SyncOff);
    hoa_napi_set_fn(env, obj, "start", SyncStart);
    hoa_napi_set_fn(env, obj, "stop", SyncStop);
    napi_wrap(env, obj, sync, DestroySync, 0, 0);
    return obj;
}

static napi_value DisplaySyncModuleInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "create", DisplaySyncCreate);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("graphics.displaySync", DisplaySyncModuleInit)
