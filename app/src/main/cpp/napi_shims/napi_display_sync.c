/*
 * @ohos.graphics.displaySync
 * Delivers vsync frames from OH_DisplaySoloist to the JS callback as
 * { timestamp, targetTimestamp } with mutex-guarded TSFN lifecycle and
 * frame-rate range validation.
 */
#include "hoa_napi_shim.h"

#include <pthread.h>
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
    pthread_mutex_t mu;
    OH_DisplaySoloist *soloist;
    napi_threadsafe_function tsfn;
    napi_ref cb_ref;
    napi_env env;
    int started;
    int destroyed;
    HoaSoloistRateRange range;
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
    if (sync == 0) {
        return;
    }
    pthread_mutex_lock(&sync->mu);
    if (sync->destroyed || !sync->started || sync->tsfn == 0) {
        pthread_mutex_unlock(&sync->mu);
        return;
    }
    frame = (HoaFrameData *)malloc(sizeof(*frame));
    if (frame == 0) {
        pthread_mutex_unlock(&sync->mu);
        return;
    }
    frame->timestamp = timestamp;
    frame->target_timestamp = target_timestamp;
    if (napi_call_threadsafe_function(sync->tsfn, frame, napi_tsfn_nonblocking) != napi_ok) {
        free(frame);
    }
    pthread_mutex_unlock(&sync->mu);
}

static void DestroySync(napi_env env, void *data, void *hint)
{
    HoaDisplaySync *sync = (HoaDisplaySync *)data;
    OH_DisplaySoloist *soloist = 0;
    napi_threadsafe_function tsfn = 0;
    napi_ref cb_ref = 0;
    (void)hint;
    if (sync == 0) {
        return;
    }
    pthread_mutex_lock(&sync->mu);
    sync->destroyed = 1;
    sync->started = 0;
    soloist = sync->soloist;
    sync->soloist = 0;
    tsfn = sync->tsfn;
    sync->tsfn = 0;
    cb_ref = sync->cb_ref;
    sync->cb_ref = 0;
    pthread_mutex_unlock(&sync->mu);

    if (soloist != 0) {
        OH_DisplaySoloist_Stop(soloist);
        OH_DisplaySoloist_Destroy(soloist);
    }
    if (tsfn != 0) {
        napi_release_threadsafe_function(tsfn, napi_tsfn_abort);
    }
    if (cb_ref != 0 && env != 0) {
        napi_delete_reference(env, cb_ref);
    }
    pthread_mutex_destroy(&sync->mu);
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
    if (argc < 1 || !hoa_napi_is_object(env, argv[0])) {
        napi_throw_business_error(env, 401, "Parameter error: ExpectedFrameRateRange object required");
        return undefined;
    }
    range.min = hoa_napi_get_i32(env, argv[0], "min", 0);
    range.max = hoa_napi_get_i32(env, argv[0], "max", 120);
    range.expected = hoa_napi_get_i32(env, argv[0], "expected", 60);
    if (range.min < 0 || range.max < range.min ||
        range.expected < range.min || range.expected > range.max) {
        napi_throw_business_error(env, 401, "Parameter error: invalid frame rate range");
        return undefined;
    }
    if (sync != 0) {
        pthread_mutex_lock(&sync->mu);
        sync->range = range;
        if (sync->soloist != 0) {
            OH_DisplaySoloist_SetExpectedFrameRateRange(sync->soloist, &range);
        }
        pthread_mutex_unlock(&sync->mu);
    }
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
    napi_threadsafe_function new_tsfn = 0;
    napi_threadsafe_function old_tsfn = 0;
    napi_ref new_ref = 0;
    napi_ref old_ref = 0;
    napi_get_cb_info(env, info, &argc, argv, &self, 0);
    napi_get_undefined(env, &undefined);
    if (self == 0 || napi_unwrap(env, self, (void **)&sync) != napi_ok || sync == 0) {
        return undefined;
    }
    if (argc < 2 || !hoa_napi_string_eq(env, argv[0], "frame") ||
        !hoa_napi_is_function(env, argv[1])) {
        napi_throw_business_error(env, 401, "Parameter error: on('frame', callback) expected");
        return undefined;
    }
    napi_create_string_utf8(env, "displaySync", HOA_NAPI_AUTO_LENGTH, &resource_name);
    if (napi_create_threadsafe_function(
            env, argv[1], 0, resource_name, 0, 1, 0, 0, 0, CallFrameJs, &new_tsfn) != napi_ok) {
        return undefined;
    }
    napi_create_reference(env, argv[1], 1, &new_ref);

    pthread_mutex_lock(&sync->mu);
    old_tsfn = sync->tsfn;
    old_ref = sync->cb_ref;
    sync->tsfn = new_tsfn;
    sync->cb_ref = new_ref;
    pthread_mutex_unlock(&sync->mu);

    if (old_tsfn != 0) {
        napi_release_threadsafe_function(old_tsfn, napi_tsfn_abort);
    }
    if (old_ref != 0) {
        napi_delete_reference(env, old_ref);
    }
    return undefined;
}

static napi_value SyncOff(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0, 0};
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    napi_threadsafe_function old_tsfn = 0;
    napi_ref old_ref = 0;
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    napi_get_undefined(env, &undefined);
    if (sync == 0) {
        return undefined;
    }
    if (argc < 1 || !hoa_napi_string_eq(env, argv[0], "frame")) {
        return undefined;
    }
    pthread_mutex_lock(&sync->mu);
    if (argc >= 2 && hoa_napi_is_function(env, argv[1]) && sync->cb_ref != 0) {
        napi_value registered = 0;
        int eq = 0;
        if (napi_get_reference_value(env, sync->cb_ref, &registered) == napi_ok &&
            napi_strict_equals(env, registered, argv[1], &eq) == napi_ok && !eq) {
            pthread_mutex_unlock(&sync->mu);
            return undefined;
        }
    }
    old_tsfn = sync->tsfn;
    old_ref = sync->cb_ref;
    sync->tsfn = 0;
    sync->cb_ref = 0;
    pthread_mutex_unlock(&sync->mu);

    if (old_tsfn != 0) {
        napi_release_threadsafe_function(old_tsfn, napi_tsfn_abort);
    }
    if (old_ref != 0) {
        napi_delete_reference(env, old_ref);
    }
    return undefined;
}

static napi_value SyncStart(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    OH_DisplaySoloist *soloist = 0;
    napi_get_undefined(env, &undefined);
    if (sync == 0) {
        return undefined;
    }
    pthread_mutex_lock(&sync->mu);
    if (!sync->destroyed && sync->soloist != 0 && !sync->started) {
        sync->started = 1;
        soloist = sync->soloist;
    }
    pthread_mutex_unlock(&sync->mu);
    if (soloist != 0 && OH_DisplaySoloist_Start(soloist, OnSoloistFrame, sync) != 0) {
        pthread_mutex_lock(&sync->mu);
        sync->started = 0;
        pthread_mutex_unlock(&sync->mu);
    }
    return undefined;
}

static napi_value SyncStop(napi_env env, napi_callback_info info)
{
    napi_value undefined = 0;
    HoaDisplaySync *sync = SyncFromThis(env, info);
    OH_DisplaySoloist *soloist = 0;
    napi_get_undefined(env, &undefined);
    if (sync == 0) {
        return undefined;
    }
    pthread_mutex_lock(&sync->mu);
    if (sync->soloist != 0 && sync->started) {
        sync->started = 0;
        soloist = sync->soloist;
    }
    pthread_mutex_unlock(&sync->mu);
    if (soloist != 0) {
        OH_DisplaySoloist_Stop(soloist);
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
    pthread_mutex_init(&sync->mu, NULL);
    sync->env = env;
    sync->range.min = 0;
    sync->range.max = 120;
    sync->range.expected = 60;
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
