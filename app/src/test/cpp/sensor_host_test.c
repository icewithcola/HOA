#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include "sensors/hoa_sensor_internal.h"
#include "mock_napi.h"

extern napi_value HoaTest_SensorModuleInit(napi_env env, napi_value exports);

/* ── Shared memory writer helper for C tests ─────────────────────────── */

static void write_shm_slot_mock(
    const char *path, uint32_t slot_idx, int32_t sensor_type,
    int32_t mode, float x, float y, float z, int32_t accuracy)
{
    int fd = open(path, O_RDWR);
    assert(fd >= 0);
    void *base = mmap(NULL, HOA_SENSOR_SHM_TOTAL_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    assert(base != MAP_FAILED);

    HoaSensorShmHeader *hdr = (HoaSensorShmHeader *)base;
    assert(hdr->magic == HOA_SENSOR_SHM_MAGIC);

    HoaSensorShmSlot *slot = (HoaSensorShmSlot *)((uint8_t *)base +
        HOA_SENSOR_SHM_HEADER_SIZE + (size_t)slot_idx * HOA_SENSOR_SHM_SLOT_SIZE);

    uint32_t s = __atomic_load_n(&slot->seq, __ATOMIC_RELAXED);
    if (s & 1u) s++;
    __atomic_store_n(&slot->seq, s + 1u, __ATOMIC_RELEASE);
    slot->sensor_type = sensor_type;
    slot->mode = mode;
    slot->data_len = 3;
    slot->accuracy = accuracy;
    slot->update_count += 1;
    slot->timestamp_ns = 0;
    slot->data[0] = x;
    slot->data[1] = y;
    slot->data[2] = z;
    __atomic_store_n(&slot->seq, s + 2u, __ATOMIC_RELEASE);
    hdr->global_seq += 1;

    munmap(base, HOA_SENSOR_SHM_TOTAL_SIZE);
    close(fd);
}

/* ── Test 1: C NDK Sensor_Info & getters ─────────────────────────────── */

static void test_ndk_infos_and_getters(void)
{
    uint32_t count = 0;
    assert(OH_Sensor_GetInfos(NULL, &count) == SENSOR_SUCCESS);
    assert(count == 3);

    uint32_t too_small = 1;
    Sensor_Info **small_arr = OH_Sensor_CreateInfos(1);
    assert(small_arr != NULL);
    assert(OH_Sensor_GetInfos(small_arr, &too_small) == SENSOR_PARAMETER_ERROR);
    assert(too_small == 3);
    assert(OH_Sensor_DestroyInfos(small_arr, 1) == SENSOR_SUCCESS);

    Sensor_Info **infos = OH_Sensor_CreateInfos(count);
    assert(infos != NULL);
    assert(OH_Sensor_GetInfos(infos, &count) == SENSOR_SUCCESS);
    assert(count == 3);

    int saw_accel = 0, saw_gyro = 0, saw_orient = 0;
    for (uint32_t i = 0; i < count; i++) {
        Sensor_Type type = 0;
        assert(OH_SensorInfo_GetType(infos[i], &type) == SENSOR_SUCCESS);

        uint32_t name_len = 0;
        assert(OH_SensorInfo_GetName(infos[i], NULL, &name_len) == SENSOR_SUCCESS);
        assert(name_len > 1);
        char *name = (char *)calloc(name_len, 1);
        assert(OH_SensorInfo_GetName(infos[i], name, &name_len) == SENSOR_SUCCESS);

        char vendor[64] = {0};
        uint32_t vlen = sizeof(vendor);
        assert(OH_SensorInfo_GetVendorName(infos[i], vendor, &vlen) == SENSOR_SUCCESS);
        assert(strcmp(vendor, "HOA") == 0);

        float res = 0.0f;
        int64_t min_iv = 0, max_iv = 0;
        assert(OH_SensorInfo_GetResolution(infos[i], &res) == SENSOR_SUCCESS);
        assert(res > 0.0f);
        assert(OH_SensorInfo_GetMinSamplingInterval(infos[i], &min_iv) == SENSOR_SUCCESS);
        assert(OH_SensorInfo_GetMaxSamplingInterval(infos[i], &max_iv) == SENSOR_SUCCESS);
        assert(min_iv > 0 && max_iv >= min_iv);

        if (type == SENSOR_TYPE_ACCELEROMETER) saw_accel = 1;
        if (type == SENSOR_TYPE_GYROSCOPE) saw_gyro = 1;
        if (type == SENSOR_TYPE_ORIENTATION) saw_orient = 1;
        free(name);
    }
    assert(saw_accel && saw_gyro && saw_orient);
    assert(OH_Sensor_DestroyInfos(infos, count) == SENSOR_SUCCESS);
    printf("[PASS] test_ndk_infos_and_getters\n");
}

/* ── Test 2: C NDK Subscribe + HW push + SHM mock override ───────────── */

static pthread_mutex_t g_test_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_test_cv = PTHREAD_COND_INITIALIZER;
static float           g_last_acc[3] = {0};
static int             g_acc_count = 0;
static float           g_last_gyro[3] = {0};
static int             g_gyro_count = 0;
static float           g_last_orient[3] = {0};
static int             g_orient_count = 0;

static void on_acc_ndk(Sensor_Event *ev)
{
    Sensor_Type t = 0;
    int64_t ts = 0;
    Sensor_Accuracy acc = 0;
    float *data = NULL;
    uint32_t len = 0;
    assert(OH_SensorEvent_GetType(ev, &t) == SENSOR_SUCCESS);
    assert(OH_SensorEvent_GetTimestamp(ev, &ts) == SENSOR_SUCCESS);
    assert(OH_SensorEvent_GetAccuracy(ev, &acc) == SENSOR_SUCCESS);
    assert(OH_SensorEvent_GetData(ev, &data, &len) == SENSOR_SUCCESS);
    assert(t == SENSOR_TYPE_ACCELEROMETER);
    assert(len == 3);
    assert(ts > 0);

    pthread_mutex_lock(&g_test_mu);
    g_last_acc[0] = data[0];
    g_last_acc[1] = data[1];
    g_last_acc[2] = data[2];
    g_acc_count++;
    pthread_cond_broadcast(&g_test_cv);
    pthread_mutex_unlock(&g_test_mu);
}

static void on_gyro_ndk(Sensor_Event *ev)
{
    float *data = NULL;
    uint32_t len = 0;
    assert(OH_SensorEvent_GetData(ev, &data, &len) == SENSOR_SUCCESS);
    assert(len == 3);

    pthread_mutex_lock(&g_test_mu);
    g_last_gyro[0] = data[0];
    g_last_gyro[1] = data[1];
    g_last_gyro[2] = data[2];
    g_gyro_count++;
    pthread_cond_broadcast(&g_test_cv);
    pthread_mutex_unlock(&g_test_mu);
}

static void on_orient_ndk(Sensor_Event *ev)
{
    Sensor_Type t = 0;
    float *data = NULL;
    uint32_t len = 0;
    assert(OH_SensorEvent_GetType(ev, &t) == SENSOR_SUCCESS);
    assert(OH_SensorEvent_GetData(ev, &data, &len) == SENSOR_SUCCESS);
    assert(t == SENSOR_TYPE_ORIENTATION);
    assert(len == 3);

    pthread_mutex_lock(&g_test_mu);
    g_last_orient[0] = data[0];
    g_last_orient[1] = data[1];
    g_last_orient[2] = data[2];
    g_orient_count++;
    pthread_cond_broadcast(&g_test_cv);
    pthread_mutex_unlock(&g_test_mu);
}

static void wait_for_acc(float ex, float ey, float ez)
{
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 2;
    pthread_mutex_lock(&g_test_mu);
    while (fabsf(g_last_acc[0] - ex) > 1e-3f ||
           fabsf(g_last_acc[1] - ey) > 1e-3f ||
           fabsf(g_last_acc[2] - ez) > 1e-3f) {
        if (pthread_cond_timedwait(&g_test_cv, &g_test_mu, &dl) != 0) {
            fprintf(stderr, "Timeout waiting for accel=(%.3f,%.3f,%.3f), got=(%.3f,%.3f,%.3f)\n",
                    ex, ey, ez, g_last_acc[0], g_last_acc[1], g_last_acc[2]);
            abort();
        }
    }
    pthread_mutex_unlock(&g_test_mu);
}

static void wait_for_gyro(float ex, float ey, float ez)
{
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 2;
    pthread_mutex_lock(&g_test_mu);
    while (fabsf(g_last_gyro[0] - ex) > 1e-3f ||
           fabsf(g_last_gyro[1] - ey) > 1e-3f ||
           fabsf(g_last_gyro[2] - ez) > 1e-3f) {
        if (pthread_cond_timedwait(&g_test_cv, &g_test_mu, &dl) != 0) {
            fprintf(stderr, "Timeout waiting for gyro=(%.3f,%.3f,%.3f), got=(%.3f,%.3f,%.3f)\n",
                    ex, ey, ez, g_last_gyro[0], g_last_gyro[1], g_last_gyro[2]);
            abort();
        }
    }
    pthread_mutex_unlock(&g_test_mu);
}

static void wait_for_orient(float ea, float eb, float eg)
{
    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 2;
    pthread_mutex_lock(&g_test_mu);
    while (fabsf(g_last_orient[0] - ea) > 1e-3f ||
           fabsf(g_last_orient[1] - eb) > 1e-3f ||
           fabsf(g_last_orient[2] - eg) > 1e-3f) {
        if (pthread_cond_timedwait(&g_test_cv, &g_test_mu, &dl) != 0) {
            fprintf(stderr, "Timeout waiting for orient=(%.3f,%.3f,%.3f), got=(%.3f,%.3f,%.3f)\n",
                    ea, eb, eg, g_last_orient[0], g_last_orient[1], g_last_orient[2]);
            abort();
        }
    }
    pthread_mutex_unlock(&g_test_mu);
}

static int g_hw_cb_calls = 0;
static void test_hw_cb(int32_t type, int active, int32_t period_us)
{
    (void)type;
    (void)active;
    (void)period_us;
    g_hw_cb_calls++;
}

static void test_ndk_subscribe_hw_and_mock_shm(void)
{
    hoa_sensor_reset_for_test();
    char shm_path[] = "/tmp/hoa_c_test_XXXXXX";
    int tmpfd = mkstemp(shm_path);
    assert(tmpfd >= 0);
    close(tmpfd);

    hoa_sensor_set_shm_path(shm_path);
    hoa_sensor_set_hw_listener_cb(test_hw_cb);

    Sensor_SubscriptionId *acc_id = OH_Sensor_CreateSubscriptionId();
    OH_SensorSubscriptionId_SetType(acc_id, SENSOR_TYPE_ACCELEROMETER);
    Sensor_SubscriptionId *gyro_id = OH_Sensor_CreateSubscriptionId();
    OH_SensorSubscriptionId_SetType(gyro_id, SENSOR_TYPE_GYROSCOPE);
    Sensor_SubscriptionId *orient_id = OH_Sensor_CreateSubscriptionId();
    OH_SensorSubscriptionId_SetType(orient_id, SENSOR_TYPE_ORIENTATION);

    Sensor_SubscriptionAttribute *attr = OH_Sensor_CreateSubscriptionAttribute();
    OH_SensorSubscriptionAttribute_SetSamplingInterval(attr, 10000000LL);

    Sensor_Subscriber *acc_sub = OH_Sensor_CreateSubscriber();
    OH_SensorSubscriber_SetCallback(acc_sub, on_acc_ndk);
    Sensor_Subscriber *gyro_sub = OH_Sensor_CreateSubscriber();
    OH_SensorSubscriber_SetCallback(gyro_sub, on_gyro_ndk);
    Sensor_Subscriber *orient_sub = OH_Sensor_CreateSubscriber();
    OH_SensorSubscriber_SetCallback(orient_sub, on_orient_ndk);

    g_acc_count = 0;
    g_gyro_count = 0;
    g_orient_count = 0;
    float hw_acc[3] = {0.1f, 0.2f, 9.7f};
    hoa_sensor_push_hardware_data(SENSOR_TYPE_ACCELEROMETER, hw_acc, 3, SENSOR_ACCURACY_HIGH, 100000);

    assert(OH_Sensor_Subscribe(acc_id, attr, acc_sub) == SENSOR_SUCCESS);
    assert(OH_Sensor_Subscribe(gyro_id, attr, gyro_sub) == SENSOR_SUCCESS);
    assert(OH_Sensor_Subscribe(orient_id, attr, orient_sub) == SENSOR_SUCCESS);
    assert(g_hw_cb_calls >= 3);

    wait_for_acc(0.1f, 0.2f, 9.7f);
    wait_for_gyro(0.0f, 0.0f, 0.0f);
    wait_for_orient(0.0f, 0.0f, 0.0f);

    /* Inject mock values via SHM */
    write_shm_slot_mock(shm_path, 0, SENSOR_TYPE_ACCELEROMETER, HOA_SENSOR_MODE_MOCK, 4.5f, -1.5f, 8.2f, 3);
    write_shm_slot_mock(shm_path, 1, SENSOR_TYPE_GYROSCOPE, HOA_SENSOR_MODE_MOCK, 0.7f, -0.8f, 0.9f, 2);
    write_shm_slot_mock(shm_path, 2, SENSOR_TYPE_ORIENTATION, HOA_SENSOR_MODE_MOCK, 135.0f, 30.0f, -15.0f, 3);
    wait_for_acc(4.5f, -1.5f, 8.2f);
    wait_for_gyro(0.7f, -0.8f, 0.9f);
    wait_for_orient(135.0f, 30.0f, -15.0f);

    /* Reset back to hardware mode */
    write_shm_slot_mock(shm_path, 0, SENSOR_TYPE_ACCELEROMETER, HOA_SENSOR_MODE_HARDWARE, 0.0f, 0.0f, 9.8f, 3);
    float hw_acc2[3] = {-0.3f, 0.4f, 9.81f};
    hoa_sensor_push_hardware_data(SENSOR_TYPE_ACCELEROMETER, hw_acc2, 3, SENSOR_ACCURACY_HIGH, 200000);
    wait_for_acc(-0.3f, 0.4f, 9.81f);

    assert(OH_Sensor_Unsubscribe(acc_id, acc_sub) == SENSOR_SUCCESS);
    assert(OH_Sensor_Unsubscribe(gyro_id, gyro_sub) == SENSOR_SUCCESS);
    assert(OH_Sensor_Unsubscribe(orient_id, orient_sub) == SENSOR_SUCCESS);

    OH_Sensor_DestroySubscriber(acc_sub);
    OH_Sensor_DestroySubscriber(gyro_sub);
    OH_Sensor_DestroySubscriber(orient_sub);
    OH_Sensor_DestroySubscriptionAttribute(attr);
    OH_Sensor_DestroySubscriptionId(acc_id);
    OH_Sensor_DestroySubscriptionId(gyro_id);
    OH_Sensor_DestroySubscriptionId(orient_id);
    hoa_sensor_reset_for_test();
    unlink(shm_path);
    printf("[PASS] test_ndk_subscribe_hw_and_mock_shm\n");
}

/* ── Test 3: Re-entrant unsubscribe & once ───────────────────────────── */

typedef struct {
    uint64_t sub_id;
    int calls;
    pthread_mutex_t mu;
    pthread_cond_t cv;
} ReentrantCtx;

static void on_reentrant_cb(Sensor_Event *ev, void *user_data)
{
    (void)ev;
    ReentrantCtx *ctx = (ReentrantCtx *)user_data;
    pthread_mutex_lock(&ctx->mu);
    ctx->calls++;
    uint64_t sid = ctx->sub_id;
    pthread_cond_broadcast(&ctx->cv);
    pthread_mutex_unlock(&ctx->mu);

    hoa_sensor_unsubscribe_ext(sid);
}

static void test_ext_reentrant_unsubscribe_and_once(void)
{
    hoa_sensor_reset_for_test();
    ReentrantCtx ctx = {0, 0, PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER};
    assert(hoa_sensor_subscribe_ext(
               SENSOR_TYPE_ACCELEROMETER, 10000000LL, 0,
               on_reentrant_cb, &ctx, &ctx.sub_id) == SENSOR_SUCCESS);

    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 2;
    pthread_mutex_lock(&ctx.mu);
    while (ctx.calls == 0) {
        assert(pthread_cond_timedwait(&ctx.cv, &ctx.mu, &dl) == 0);
    }
    pthread_mutex_unlock(&ctx.mu);

    struct timespec sl = {0, 40000000L};
    nanosleep(&sl, NULL);
    assert(ctx.calls == 1);

    hoa_sensor_reset_for_test();
    printf("[PASS] test_ext_reentrant_unsubscribe_and_once\n");
}

/* ── Test 4: NAPI module test ────────────────────────────────────────── */

static int g_napi_on_calls = 0;
static double g_napi_last_x = 0.0;
static double g_napi_last_z = 0.0;
static int g_napi_once_calls = 0;
static int g_napi_orient_calls = 0;
static double g_napi_last_alpha = 0.0;
static double g_napi_last_beta = 0.0;
static double g_napi_last_gamma = 0.0;

static napi_value js_on_cb(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value arg = NULL;
    napi_get_cb_info(env, info, &argc, &arg, NULL, NULL);
    assert(argc == 1);

    napi_value vx = NULL, vz = NULL;
    napi_get_named_property(env, arg, "x", &vx);
    napi_get_named_property(env, arg, "z", &vz);
    g_napi_last_x = vx->num_val;
    g_napi_last_z = vz->num_val;
    g_napi_on_calls++;
    return env->undef_val;
}

static napi_value js_once_cb(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value arg = NULL;
    napi_get_cb_info(env, info, &argc, &arg, NULL, NULL);
    assert(argc == 1);
    g_napi_once_calls++;
    return env->undef_val;
}

static napi_value js_orient_cb(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value arg = NULL;
    napi_get_cb_info(env, info, &argc, &arg, NULL, NULL);
    assert(argc == 1);

    napi_value va = NULL, vb = NULL, vg = NULL;
    napi_get_named_property(env, arg, "alpha", &va);
    napi_get_named_property(env, arg, "beta", &vb);
    napi_get_named_property(env, arg, "gamma", &vg);
    assert(va != NULL && vb != NULL && vg != NULL);
    g_napi_last_alpha = va->num_val;
    g_napi_last_beta = vb->num_val;
    g_napi_last_gamma = vg->num_val;
    g_napi_orient_calls++;
    return env->undef_val;
}

static void test_napi_module(void)
{
    hoa_sensor_reset_for_test();
    char shm_path[] = "/tmp/hoa_napi_test_XXXXXX";
    int tmpfd = mkstemp(shm_path);
    assert(tmpfd >= 0);
    close(tmpfd);
    hoa_sensor_set_shm_path(shm_path);

    napi_env env = mock_napi_create_env();
    napi_value exports = NULL;
    napi_create_object(env, &exports);
    HoaTest_SensorModuleInit(env, exports);

    /* Verify SensorId & SensorAccuracy constants */
    napi_value sensor_id_obj = NULL, acc_id_val = NULL, gyro_id_val = NULL, orient_id_val = NULL;
    napi_get_named_property(env, exports, "SensorId", &sensor_id_obj);
    napi_get_named_property(env, sensor_id_obj, "ACCELEROMETER", &acc_id_val);
    napi_get_named_property(env, sensor_id_obj, "GYROSCOPE", &gyro_id_val);
    napi_get_named_property(env, sensor_id_obj, "ORIENTATION", &orient_id_val);
    assert((int)acc_id_val->num_val == SENSOR_TYPE_ACCELEROMETER);
    assert((int)gyro_id_val->num_val == SENSOR_TYPE_GYROSCOPE);
    assert((int)orient_id_val->num_val == SENSOR_TYPE_ORIENTATION);

    /* getSensorListSync */
    napi_value fn_list_sync = NULL, list_res = NULL;
    napi_get_named_property(env, exports, "getSensorListSync", &fn_list_sync);
    napi_call_function(env, exports, fn_list_sync, 0, NULL, &list_res);
    assert(list_res->elem_len == 3);

    /* getSingleSensor (Promise) */
    napi_value fn_single = NULL, p_ok = NULL, p_orient = NULL, p_bad = NULL;
    napi_get_named_property(env, exports, "getSingleSensor", &fn_single);
    napi_value id1 = NULL, id_orient = NULL, id999 = NULL;
    napi_create_int32(env, SENSOR_TYPE_GYROSCOPE, &id1);
    napi_create_int32(env, SENSOR_TYPE_ORIENTATION, &id_orient);
    napi_create_int32(env, 999, &id999);
    napi_call_function(env, exports, fn_single, 1, &id1, &p_ok);
    assert(p_ok->promise_resolved == 1);
    napi_call_function(env, exports, fn_single, 1, &id_orient, &p_orient);
    assert(p_orient->promise_resolved == 1);
    napi_call_function(env, exports, fn_single, 1, &id999, &p_bad);
    assert(p_bad->promise_rejected == 1);

    /* on + SHM mock injection */
    napi_value fn_on = NULL, fn_once = NULL, fn_off = NULL;
    napi_get_named_property(env, exports, "on", &fn_on);
    napi_get_named_property(env, exports, "once", &fn_once);
    napi_get_named_property(env, exports, "off", &fn_off);

    napi_value cb_on = NULL, cb_once = NULL, opts = NULL, iv = NULL;
    napi_create_function(env, "onCb", NAPI_AUTO_LENGTH, js_on_cb, NULL, &cb_on);
    napi_create_function(env, "onceCb", NAPI_AUTO_LENGTH, js_once_cb, NULL, &cb_once);
    napi_create_object(env, &opts);
    napi_create_string_utf8(env, "game", NAPI_AUTO_LENGTH, &iv);
    napi_set_named_property(env, opts, "interval", iv);

    napi_value acc_arg = NULL;
    napi_create_int32(env, SENSOR_TYPE_ACCELEROMETER, &acc_arg);
    napi_value on_args[3] = {acc_arg, cb_on, opts};
    napi_call_function(env, exports, fn_on, 3, on_args, NULL);

    napi_value once_args[2] = {acc_arg, cb_once};
    napi_call_function(env, exports, fn_once, 2, once_args, NULL);

    struct timespec sl = {0, 40000000L};
    nanosleep(&sl, NULL);
    mock_napi_pump(env);
    assert(g_napi_on_calls >= 1);
    assert(g_napi_once_calls == 1);

    write_shm_slot_mock(shm_path, 0, SENSOR_TYPE_ACCELEROMETER, HOA_SENSOR_MODE_MOCK, 7.25f, 0.0f, -3.5f, 3);
    nanosleep(&sl, NULL);
    mock_napi_pump(env);
    assert(fabs(g_napi_last_x - 7.25) < 1e-3);
    assert(fabs(g_napi_last_z - (-3.5)) < 1e-3);
    assert(g_napi_once_calls == 1);

    napi_value off_args[2] = {acc_arg, cb_on};
    napi_call_function(env, exports, fn_off, 2, off_args, NULL);

    /* Orientation NAPI subscription yields alpha, beta, gamma */
    napi_value orient_arg = NULL, cb_orient = NULL;
    napi_create_int32(env, SENSOR_TYPE_ORIENTATION, &orient_arg);
    napi_create_function(env, "orientCb", NAPI_AUTO_LENGTH, js_orient_cb, NULL, &cb_orient);
    napi_value orient_on_args[3] = {orient_arg, cb_orient, opts};
    napi_call_function(env, exports, fn_on, 3, orient_on_args, NULL);

    write_shm_slot_mock(shm_path, 2, SENSOR_TYPE_ORIENTATION, HOA_SENSOR_MODE_MOCK, 123.5f, 45.0f, -30.0f, 3);
    nanosleep(&sl, NULL);
    mock_napi_pump(env);
    assert(g_napi_orient_calls >= 1);
    assert(fabs(g_napi_last_alpha - 123.5) < 1e-3);
    assert(fabs(g_napi_last_beta - 45.0) < 1e-3);
    assert(fabs(g_napi_last_gamma - (-30.0)) < 1e-3);

    napi_value orient_off_args[2] = {orient_arg, cb_orient};
    napi_call_function(env, exports, fn_off, 2, orient_off_args, NULL);

    mock_napi_destroy_env(env);
    hoa_sensor_reset_for_test();
    unlink(shm_path);
    printf("[PASS] test_napi_module\n");
}

/* ── Live SHM watch mode for cross-process E2E verification ──────────── */

static float g_watch_target[3] = {0};
static int   g_watch_matched = 0;

static void on_watch_cb(Sensor_Event *ev)
{
    float *data = NULL;
    uint32_t len = 0;
    if (OH_SensorEvent_GetData(ev, &data, &len) == SENSOR_SUCCESS && len >= 3) {
        pthread_mutex_lock(&g_test_mu);
        if (fabsf(data[0] - g_watch_target[0]) < 1e-3f &&
            fabsf(data[1] - g_watch_target[1]) < 1e-3f &&
            fabsf(data[2] - g_watch_target[2]) < 1e-3f) {
            g_watch_matched = 1;
            pthread_cond_broadcast(&g_test_cv);
        }
        pthread_mutex_unlock(&g_test_mu);
    }
}

static int run_watch_shm(const char *shm_path, const char *sensor_name, float x, float y, float z)
{
    Sensor_Type type = SENSOR_TYPE_ACCELEROMETER;
    if (strcmp(sensor_name, "gyro") == 0 || strcmp(sensor_name, "gyroscope") == 0) {
        type = SENSOR_TYPE_GYROSCOPE;
    } else if (strcmp(sensor_name, "orientation") == 0 ||
               strcmp(sensor_name, "orient") == 0 ||
               strcmp(sensor_name, "ori") == 0) {
        type = SENSOR_TYPE_ORIENTATION;
    }

    g_watch_target[0] = x;
    g_watch_target[1] = y;
    g_watch_target[2] = z;
    g_watch_matched = 0;

    hoa_sensor_set_shm_path(shm_path);
    Sensor_SubscriptionId *id = OH_Sensor_CreateSubscriptionId();
    OH_SensorSubscriptionId_SetType(id, type);
    Sensor_SubscriptionAttribute *attr = OH_Sensor_CreateSubscriptionAttribute();
    OH_SensorSubscriptionAttribute_SetSamplingInterval(attr, 10000000LL);
    Sensor_Subscriber *sub = OH_Sensor_CreateSubscriber();
    OH_SensorSubscriber_SetCallback(sub, on_watch_cb);

    assert(OH_Sensor_Subscribe(id, attr, sub) == SENSOR_SUCCESS);

    struct timespec dl;
    clock_gettime(CLOCK_REALTIME, &dl);
    dl.tv_sec += 5;
    pthread_mutex_lock(&g_test_mu);
    while (!g_watch_matched) {
        if (pthread_cond_timedwait(&g_test_cv, &g_test_mu, &dl) != 0) break;
    }
    int ok = g_watch_matched;
    pthread_mutex_unlock(&g_test_mu);

    OH_Sensor_Unsubscribe(id, sub);
    OH_Sensor_DestroySubscriber(sub);
    OH_Sensor_DestroySubscriptionAttribute(attr);
    OH_Sensor_DestroySubscriptionId(id);
    hoa_sensor_reset_for_test();

    if (ok) {
        printf("WATCH_OK %s (%.4f, %.4f, %.4f)\n", sensor_name, x, y, z);
        return 0;
    }
    fprintf(stderr, "WATCH_TIMEOUT waiting for %s=(%.4f, %.4f, %.4f)\n", sensor_name, x, y, z);
    return 1;
}

int main(int argc, char **argv)
{
    if (argc == 7 && strcmp(argv[1], "--watch-shm") == 0) {
        return run_watch_shm(
            argv[2], argv[3],
            (float)atof(argv[4]), (float)atof(argv[5]), (float)atof(argv[6]));
    }

    test_ndk_infos_and_getters();
    test_ndk_subscribe_hw_and_mock_shm();
    test_ext_reentrant_unsubscribe_and_once();
    test_napi_module();
    printf("All C NDK & NAPI sensor host tests PASSED.\n");
    return 0;
}
