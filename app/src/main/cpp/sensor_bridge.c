/*
 * sensor_bridge.c -- OpenHarmony libohsensor.so implementation for HOA.
 *
 * Implements the OHOS Sensor C NDK API (oh_sensor.h / oh_sensor_type.h)
 * and internal bridge hooks used by sensor_napi.c and sensor_jni.c.
 *
 * Data sources per sensor:
 *   - MODE_MOCK (SHM): values written via the external control port
 *     into filesDir/hoa_sensor_state.shm (seqlock-protected mmap).
 *   - MODE_HARDWARE: live samples pushed from Android SensorManager via JNI,
 *     falling back to resting defaults when the host/device lacks hardware.
 */

#define _POSIX_C_SOURCE 200809L

#include "sensors/hoa_sensor_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define SENSOR_LOGI(fmt, ...) \
    __android_log_print(ANDROID_LOG_INFO, "HOA.Sensor", fmt, ##__VA_ARGS__)
#define SENSOR_LOGW(fmt, ...) \
    __android_log_print(ANDROID_LOG_WARN, "HOA.Sensor", fmt, ##__VA_ARGS__)
#else
#define SENSOR_LOGI(fmt, ...) ((void)0)
#define SENSOR_LOGW(fmt, ...) ((void)0)
#endif

#define DEFAULT_SHM_PATH      "/data/user/0/app.hackeris.hoa/files/hoa_sensor_state.shm"
#define DEFAULT_INTERVAL_NS   200000000LL /* 200 ms */
#define MIN_DISPATCH_NS       1000000LL   /* 1 ms */
#define MAX_POLL_SLEEP_NS     5000000LL   /* 5 ms */
#define MAX_SUBSCRIPTIONS     64
#define MAX_SENSORS           8

/* ── Opaque NDK structs ──────────────────────────────────────────────── */

struct Sensor_Info {
    Sensor_Type type;
    char        name[128];
    char        vendor[128];
    float       resolution;
    int64_t     min_sampling_ns;
    int64_t     max_sampling_ns;
};

struct Sensor_Event {
    Sensor_Type     type;
    int64_t         timestamp_ns;
    Sensor_Accuracy accuracy;
    uint32_t        data_len;
    float           data[HOA_SENSOR_MAX_DATA_LEN];
};

struct Sensor_SubscriptionId {
    Sensor_Type type;
};

struct Sensor_SubscriptionAttribute {
    int64_t sampling_interval_ns;
};

struct Sensor_Subscriber {
    Sensor_EventCallback callback;
};

/* ── Registry & subscription state ───────────────────────────────────── */

typedef struct {
    HoaSensorMetaInfo meta;
    float             default_data[HOA_SENSOR_MAX_DATA_LEN];
    int               hw_available;
    int               hw_has_data;
    float             hw_data[HOA_SENSOR_MAX_DATA_LEN];
    int32_t           hw_accuracy;
    int64_t           hw_timestamp_ns;
    uint64_t          hw_update_count;
    int               hw_active;
    int32_t           hw_period_us;
} SensorEntry;

typedef struct {
    int                  active;
    uint64_t             sub_id;
    Sensor_Type          type;
    int64_t              interval_ns;
    int                  once;
    int                  is_c_ndk;
    Sensor_EventCallback c_cb;
    HoaSensorExtCallback ext_cb;
    void                *user_data;
    int64_t              last_deliver_ns;
    uint64_t             last_shm_update;
    uint64_t             last_hw_update;
    int                  has_delivered;
} SubscriptionEntry;

typedef struct {
    int                  is_c_ndk;
    Sensor_EventCallback c_cb;
    HoaSensorExtCallback ext_cb;
    void                *user_data;
    struct Sensor_Event  event;
} PendingDispatch;

typedef struct {
    int     changed;
    int32_t sensor_type;
    int     active;
    int32_t sampling_period_us;
} HwListenerUpdate;

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  g_cond = PTHREAD_COND_INITIALIZER;
static pthread_cond_t  g_dispatch_done_cond = PTHREAD_COND_INITIALIZER;
static int             g_cond_initialized = 0;
static int             g_cond_use_monotonic = 0;

static pthread_t       g_dispatch_thread;
static int             g_thread_started = 0;
static int             g_shutdown = 0;
static int             g_dispatching = 0;

static SensorEntry       g_sensors[MAX_SENSORS];
static uint32_t          g_sensor_count = 0;
static int               g_registry_initialized = 0;
static SubscriptionEntry g_subs[MAX_SUBSCRIPTIONS];
static uint64_t          g_next_sub_id = 1;

static HoaSensorHwListenerCb g_hw_listener_cb = NULL;

static char  g_shm_path[PATH_MAX] = {0};
static int   g_shm_fd = -1;
static void *g_shm_map = NULL;

/* ── Time & SHM helpers ──────────────────────────────────────────────── */

static int64_t now_boottime_ns(void)
{
    struct timespec ts;
#ifdef CLOCK_BOOTTIME
    if (clock_gettime(CLOCK_BOOTTIME, &ts) == 0) {
        return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
    }
#endif
    if (clock_gettime(CLOCK_MONOTONIC, &ts) == 0) {
        return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
    }
    return 0;
}

static void ensure_cond_initialized_locked(void)
{
    if (g_cond_initialized) return;
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr) == 0) {
        if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) == 0) {
            if (pthread_cond_init(&g_cond, &attr) == 0) {
                g_cond_use_monotonic = 1;
            }
        }
        pthread_condattr_destroy(&attr);
    }
    if (!g_cond_use_monotonic) {
        pthread_cond_init(&g_cond, NULL);
    }
    g_cond_initialized = 1;
}

static void init_registry_locked(void)
{
    if (g_registry_initialized) return;
    memset(g_sensors, 0, sizeof(g_sensors));

    /* Slot 0: Accelerometer */
    SensorEntry *acc = &g_sensors[0];
    acc->meta.type = SENSOR_TYPE_ACCELEROMETER;
    acc->meta.shm_slot = 0;
    acc->meta.data_len = 3;
    snprintf(acc->meta.name, sizeof(acc->meta.name), "HOA Accelerometer");
    snprintf(acc->meta.vendor, sizeof(acc->meta.vendor), "HOA");
    snprintf(acc->meta.firmware_version, sizeof(acc->meta.firmware_version), "1.0.0");
    snprintf(acc->meta.hardware_version, sizeof(acc->meta.hardware_version), "1.0.0");
    acc->meta.max_range = 78.4532f;
    acc->meta.resolution = 0.00239f;
    acc->meta.power = 0.2f;
    acc->meta.min_sampling_ns = 5000000LL;
    acc->meta.max_sampling_ns = 1000000000LL;
    acc->default_data[0] = 0.0f;
    acc->default_data[1] = 0.0f;
    acc->default_data[2] = 9.80665f;
    acc->hw_accuracy = SENSOR_ACCURACY_HIGH;

    /* Slot 1: Gyroscope */
    SensorEntry *gyro = &g_sensors[1];
    gyro->meta.type = SENSOR_TYPE_GYROSCOPE;
    gyro->meta.shm_slot = 1;
    gyro->meta.data_len = 3;
    snprintf(gyro->meta.name, sizeof(gyro->meta.name), "HOA Gyroscope");
    snprintf(gyro->meta.vendor, sizeof(gyro->meta.vendor), "HOA");
    snprintf(gyro->meta.firmware_version, sizeof(gyro->meta.firmware_version), "1.0.0");
    snprintf(gyro->meta.hardware_version, sizeof(gyro->meta.hardware_version), "1.0.0");
    gyro->meta.max_range = 34.9066f;
    gyro->meta.resolution = 0.001065f;
    gyro->meta.power = 0.5f;
    gyro->meta.min_sampling_ns = 5000000LL;
    gyro->meta.max_sampling_ns = 1000000000LL;
    gyro->default_data[0] = 0.0f;
    gyro->default_data[1] = 0.0f;
    gyro->default_data[2] = 0.0f;
    gyro->hw_accuracy = SENSOR_ACCURACY_HIGH;

    /* Slot 2: Orientation (alpha around Z, beta around X, gamma around Y, in degrees) */
    SensorEntry *orient = &g_sensors[2];
    orient->meta.type = SENSOR_TYPE_ORIENTATION;
    orient->meta.shm_slot = 2;
    orient->meta.data_len = 3;
    snprintf(orient->meta.name, sizeof(orient->meta.name), "HOA Orientation");
    snprintf(orient->meta.vendor, sizeof(orient->meta.vendor), "HOA");
    snprintf(orient->meta.firmware_version, sizeof(orient->meta.firmware_version), "1.0.0");
    snprintf(orient->meta.hardware_version, sizeof(orient->meta.hardware_version), "1.0.0");
    orient->meta.max_range = 360.0f;
    orient->meta.resolution = 0.01f;
    orient->meta.power = 0.5f;
    orient->meta.min_sampling_ns = 5000000LL;
    orient->meta.max_sampling_ns = 1000000000LL;
    orient->default_data[0] = 0.0f;
    orient->default_data[1] = 0.0f;
    orient->default_data[2] = 0.0f;
    orient->hw_accuracy = SENSOR_ACCURACY_HIGH;

    g_sensor_count = 3;
    g_registry_initialized = 1;
}

static SensorEntry *find_sensor_locked(Sensor_Type type)
{
    init_registry_locked();
    for (uint32_t i = 0; i < g_sensor_count; i++) {
        if (g_sensors[i].meta.type == type) {
            return &g_sensors[i];
        }
    }
    return NULL;
}

static const char *resolve_shm_path_locked(void)
{
    if (g_shm_path[0] != '\0') return g_shm_path;
    const char *env = getenv("HOA_SENSOR_SHM_PATH");
    if (env && env[0] != '\0') return env;
    return DEFAULT_SHM_PATH;
}

static void close_shm_locked(void)
{
    if (g_shm_map != NULL && g_shm_map != MAP_FAILED) {
        munmap(g_shm_map, HOA_SENSOR_SHM_TOTAL_SIZE);
    }
    g_shm_map = NULL;
    if (g_shm_fd >= 0) {
        close(g_shm_fd);
    }
    g_shm_fd = -1;
}

static void init_shm_slot_defaults(HoaSensorShmSlot *slot, const SensorEntry *s)
{
    memset(slot, 0, sizeof(*slot));
    slot->sensor_type = (int32_t)s->meta.type;
    slot->mode = HOA_SENSOR_MODE_HARDWARE;
    slot->data_len = s->meta.data_len;
    slot->accuracy = SENSOR_ACCURACY_HIGH;
    for (uint32_t j = 0; j < s->meta.data_len && j < HOA_SENSOR_MAX_DATA_LEN; j++) {
        slot->data[j] = s->default_data[j];
    }
}

static void init_shm_contents(void *base)
{
    HoaSensorShmHeader *hdr = (HoaSensorShmHeader *)base;
    if (__atomic_load_n(&hdr->magic, __ATOMIC_ACQUIRE) == HOA_SENSOR_SHM_MAGIC &&
        hdr->version == HOA_SENSOR_SHM_VERSION &&
        hdr->slot_size == HOA_SENSOR_SHM_SLOT_SIZE) {
        for (uint32_t i = 0; i < g_sensor_count; i++) {
            SensorEntry *s = &g_sensors[i];
            HoaSensorShmSlot *slot = (HoaSensorShmSlot *)((uint8_t *)base +
                HOA_SENSOR_SHM_HEADER_SIZE + (size_t)s->meta.shm_slot * HOA_SENSOR_SHM_SLOT_SIZE);
            if (slot->sensor_type != (int32_t)s->meta.type || slot->data_len == 0) {
                init_shm_slot_defaults(slot, s);
            }
        }
        return;
    }

    memset(base, 0, HOA_SENSOR_SHM_TOTAL_SIZE);
    hdr->version = HOA_SENSOR_SHM_VERSION;
    hdr->slot_count = HOA_SENSOR_SHM_MAX_SLOTS;
    hdr->slot_size = HOA_SENSOR_SHM_SLOT_SIZE;

    for (uint32_t i = 0; i < g_sensor_count; i++) {
        SensorEntry *s = &g_sensors[i];
        HoaSensorShmSlot *slot = (HoaSensorShmSlot *)((uint8_t *)base +
            HOA_SENSOR_SHM_HEADER_SIZE + (size_t)s->meta.shm_slot * HOA_SENSOR_SHM_SLOT_SIZE);
        init_shm_slot_defaults(slot, s);
    }

    __atomic_store_n(&hdr->magic, HOA_SENSOR_SHM_MAGIC, __ATOMIC_RELEASE);
}

static void *ensure_shm_locked(void)
{
    if (g_shm_map != NULL) {
        init_shm_contents(g_shm_map);
        return g_shm_map;
    }

    const char *path = resolve_shm_path_locked();
    int fd = open(path, O_RDWR | O_CREAT, 0600);
    if (fd < 0) {
        return NULL;
    }

    struct stat st;
    if (fstat(fd, &st) != 0 || st.st_size < (off_t)HOA_SENSOR_SHM_TOTAL_SIZE) {
        if (ftruncate(fd, (off_t)HOA_SENSOR_SHM_TOTAL_SIZE) != 0) {
            close(fd);
            return NULL;
        }
    }

    void *mapped = mmap(NULL, HOA_SENSOR_SHM_TOTAL_SIZE,
                        PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        close(fd);
        return NULL;
    }

    g_shm_fd = fd;
    g_shm_map = mapped;
    init_shm_contents(mapped);
    return g_shm_map;
}

static int read_shm_slot(const void *base, uint32_t slot_idx, HoaSensorShmSlot *out)
{
    if (!base || slot_idx >= HOA_SENSOR_SHM_MAX_SLOTS) return 0;

    const HoaSensorShmHeader *hdr = (const HoaSensorShmHeader *)base;
    if (__atomic_load_n(&hdr->magic, __ATOMIC_ACQUIRE) != HOA_SENSOR_SHM_MAGIC) {
        return 0;
    }

    const HoaSensorShmSlot *slot = (const HoaSensorShmSlot *)((const uint8_t *)base +
        HOA_SENSOR_SHM_HEADER_SIZE + (size_t)slot_idx * HOA_SENSOR_SHM_SLOT_SIZE);

    for (int attempt = 0; attempt < 16; attempt++) {
        uint32_t s1 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;

        HoaSensorShmSlot tmp;
        memcpy(&tmp, slot, sizeof(tmp));
        __atomic_thread_fence(__ATOMIC_ACQUIRE);

        uint32_t s2 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
        if (s1 == s2) {
            *out = tmp;
            return 1;
        }
    }
    return 0;
}

static int64_t clamp_interval_ns(const SensorEntry *sensor, int64_t interval_ns)
{
    if (interval_ns <= 0) interval_ns = DEFAULT_INTERVAL_NS;
    if (interval_ns < MIN_DISPATCH_NS) interval_ns = MIN_DISPATCH_NS;
    int64_t max_ns = sensor->meta.max_sampling_ns > 0 ? sensor->meta.max_sampling_ns : 1000000000LL;
    if (interval_ns > max_ns) interval_ns = max_ns;
    return interval_ns;
}

static void compute_hw_listener_update_locked(SensorEntry *sensor, HwListenerUpdate *upd)
{
    int active = 0;
    int64_t min_ns = 0;
    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        if (g_subs[i].active && g_subs[i].type == sensor->meta.type) {
            active = 1;
            if (min_ns == 0 || g_subs[i].interval_ns < min_ns) {
                min_ns = g_subs[i].interval_ns;
            }
        }
    }

    int32_t period_us = 0;
    if (active) {
        int64_t us = min_ns / 1000LL;
        if (us < 1000) us = 1000;
        if (us > INT32_MAX) us = INT32_MAX;
        period_us = (int32_t)us;
    }

    if (sensor->hw_active != active || (active && sensor->hw_period_us != period_us)) {
        sensor->hw_active = active;
        sensor->hw_period_us = period_us;
        upd->changed = 1;
        upd->sensor_type = (int32_t)sensor->meta.type;
        upd->active = active;
        upd->sampling_period_us = period_us;
    } else {
        upd->changed = 0;
    }
}

static void notify_hw_listener(const HwListenerUpdate *upd, HoaSensorHwListenerCb cb)
{
    if (upd->changed && cb != NULL) {
        cb(upd->sensor_type, upd->active, upd->sampling_period_us);
    }
}

static Sensor_Accuracy clamp_accuracy(int32_t acc)
{
    if (acc < SENSOR_ACCURACY_UNRELIABLE) return SENSOR_ACCURACY_UNRELIABLE;
    if (acc > SENSOR_ACCURACY_HIGH) return SENSOR_ACCURACY_HIGH;
    return (Sensor_Accuracy)acc;
}

/* ── Dispatch thread ─────────────────────────────────────────────────── */

static void *dispatch_thread_main(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&g_mutex);
    ensure_cond_initialized_locked();

    while (!g_shutdown) {
        int active_count = 0;
        int64_t min_wait_ns = MAX_POLL_SLEEP_NS;
        int64_t now_ns = now_boottime_ns();

        void *shm_base = ensure_shm_locked();

        PendingDispatch batch[MAX_SUBSCRIPTIONS];
        int batch_count = 0;
        HwListenerUpdate hw_updates[MAX_SENSORS];
        int hw_update_count = 0;

        for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
            SubscriptionEntry *sub = &g_subs[i];
            if (!sub->active) continue;
            active_count++;

            SensorEntry *sensor = find_sensor_locked(sub->type);
            if (!sensor) continue;

            HoaSensorShmSlot shm_slot;
            int has_shm = read_shm_slot(shm_base, sensor->meta.shm_slot, &shm_slot);
            int use_mock = (has_shm &&
                            shm_slot.sensor_type == (int32_t)sensor->meta.type &&
                            shm_slot.mode == HOA_SENSOR_MODE_MOCK);

            int due = 0;
            struct Sensor_Event ev;
            memset(&ev, 0, sizeof(ev));
            ev.type = sensor->meta.type;

            if (use_mock) {
                int new_write = (!sub->has_delivered || shm_slot.update_count != sub->last_shm_update);
                int timer_due = (!sub->has_delivered || (now_ns - sub->last_deliver_ns) >= sub->interval_ns);
                if (new_write || timer_due) {
                    due = 1;
                    ev.timestamp_ns = shm_slot.timestamp_ns > 0 ? shm_slot.timestamp_ns : now_ns;
                    ev.accuracy = clamp_accuracy(shm_slot.accuracy);
                    uint32_t len = shm_slot.data_len;
                    if (len == 0 || len > HOA_SENSOR_MAX_DATA_LEN) {
                        len = sensor->meta.data_len;
                    }
                    ev.data_len = len;
                    for (uint32_t j = 0; j < len; j++) {
                        ev.data[j] = shm_slot.data[j];
                    }
                    sub->last_shm_update = shm_slot.update_count;
                }
            } else if (sensor->hw_available && sensor->hw_has_data) {
                int timer_due = (!sub->has_delivered || (now_ns - sub->last_deliver_ns) >= sub->interval_ns);
                int changed = (!sub->has_delivered || sensor->hw_update_count != sub->last_hw_update);
                if (timer_due && changed) {
                    due = 1;
                    ev.timestamp_ns = sensor->hw_timestamp_ns > 0 ? sensor->hw_timestamp_ns : now_ns;
                    ev.accuracy = clamp_accuracy(sensor->hw_accuracy);
                    ev.data_len = sensor->meta.data_len;
                    for (uint32_t j = 0; j < ev.data_len; j++) {
                        ev.data[j] = sensor->hw_data[j];
                    }
                    sub->last_hw_update = sensor->hw_update_count;
                }
            } else if (!sensor->hw_available) {
                int timer_due = (!sub->has_delivered || (now_ns - sub->last_deliver_ns) >= sub->interval_ns);
                if (timer_due) {
                    due = 1;
                    ev.timestamp_ns = now_ns;
                    ev.accuracy = SENSOR_ACCURACY_HIGH;
                    ev.data_len = sensor->meta.data_len;
                    for (uint32_t j = 0; j < ev.data_len; j++) {
                        ev.data[j] = sensor->default_data[j];
                    }
                }
            }

            if (due && batch_count < MAX_SUBSCRIPTIONS) {
                sub->last_deliver_ns = now_ns;
                sub->has_delivered = 1;

                PendingDispatch *pd = &batch[batch_count++];
                pd->is_c_ndk = sub->is_c_ndk;
                pd->c_cb = sub->c_cb;
                pd->ext_cb = sub->ext_cb;
                pd->user_data = sub->user_data;
                pd->event = ev;

                if (sub->once) {
                    sub->active = 0;
                    if (hw_update_count < MAX_SENSORS) {
                        HwListenerUpdate u;
                        compute_hw_listener_update_locked(sensor, &u);
                        if (u.changed) hw_updates[hw_update_count++] = u;
                    }
                }
            }

            if (sub->active) {
                int64_t remaining = sub->interval_ns - (now_ns - sub->last_deliver_ns);
                if (remaining < MIN_DISPATCH_NS) remaining = MIN_DISPATCH_NS;
                if (remaining < min_wait_ns) min_wait_ns = remaining;
            }
        }

        if (batch_count > 0 || hw_update_count > 0) {
            HoaSensorHwListenerCb hw_cb = g_hw_listener_cb;
            g_dispatching = 1;
            pthread_mutex_unlock(&g_mutex);

            for (int i = 0; i < hw_update_count; i++) {
                notify_hw_listener(&hw_updates[i], hw_cb);
            }
            for (int i = 0; i < batch_count; i++) {
                PendingDispatch *pd = &batch[i];
                if (pd->is_c_ndk) {
                    if (pd->c_cb) pd->c_cb(&pd->event);
                } else {
                    if (pd->ext_cb) pd->ext_cb(&pd->event, pd->user_data);
                }
            }

            pthread_mutex_lock(&g_mutex);
            g_dispatching = 0;
            pthread_cond_broadcast(&g_dispatch_done_cond);
            continue;
        }

        if (active_count == 0) {
            pthread_cond_wait(&g_cond, &g_mutex);
        } else {
            struct timespec ts;
            clock_gettime(g_cond_use_monotonic ? CLOCK_MONOTONIC : CLOCK_REALTIME, &ts);
            int64_t nsec = (int64_t)ts.tv_nsec + min_wait_ns;
            ts.tv_sec += nsec / 1000000000LL;
            ts.tv_nsec = nsec % 1000000000LL;
            pthread_cond_timedwait(&g_cond, &g_mutex, &ts);
        }
    }

    pthread_mutex_unlock(&g_mutex);
    return NULL;
}

static void ensure_thread_started_locked(void)
{
    if (g_thread_started) return;
    g_shutdown = 0;
    ensure_cond_initialized_locked();
    if (pthread_create(&g_dispatch_thread, NULL, dispatch_thread_main, NULL) == 0) {
        g_thread_started = 1;
    }
}

/* ── Internal bridge API ─────────────────────────────────────────────── */

void hoa_sensor_set_shm_path(const char *path)
{
    pthread_mutex_lock(&g_mutex);
    init_registry_locked();
    if (path && path[0] != '\0') {
        if (strncmp(g_shm_path, path, sizeof(g_shm_path)) != 0) {
            close_shm_locked();
            snprintf(g_shm_path, sizeof(g_shm_path), "%s", path);
        }
    } else {
        close_shm_locked();
        g_shm_path[0] = '\0';
    }
    ensure_shm_locked();
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_mutex);
}

void hoa_sensor_set_hw_listener_cb(HoaSensorHwListenerCb cb)
{
    HwListenerUpdate updates[MAX_SENSORS];
    int n = 0;

    pthread_mutex_lock(&g_mutex);
    init_registry_locked();
    g_hw_listener_cb = cb;
    if (cb != NULL) {
        for (uint32_t i = 0; i < g_sensor_count; i++) {
            if (g_sensors[i].hw_active && n < MAX_SENSORS) {
                updates[n].changed = 1;
                updates[n].sensor_type = (int32_t)g_sensors[i].meta.type;
                updates[n].active = 1;
                updates[n].sampling_period_us = g_sensors[i].hw_period_us;
                n++;
            }
        }
    }
    pthread_mutex_unlock(&g_mutex);

    for (int i = 0; i < n; i++) {
        notify_hw_listener(&updates[i], cb);
    }
}

void hoa_sensor_update_meta(
    int32_t sensor_type,
    const char *name,
    const char *vendor,
    float max_range,
    float resolution,
    float power,
    int64_t min_sampling_ns,
    int64_t max_sampling_ns,
    int hw_available)
{
    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked((Sensor_Type)sensor_type);
    if (s) {
        s->hw_available = hw_available ? 1 : 0;
        if (name && name[0] != '\0') {
            snprintf(s->meta.name, sizeof(s->meta.name), "%s", name);
        }
        if (vendor && vendor[0] != '\0') {
            snprintf(s->meta.vendor, sizeof(s->meta.vendor), "%s", vendor);
        }
        if (max_range > 0.0f) s->meta.max_range = max_range;
        if (resolution > 0.0f) s->meta.resolution = resolution;
        if (power >= 0.0f) s->meta.power = power;
        if (min_sampling_ns > 0) s->meta.min_sampling_ns = min_sampling_ns;
        if (max_sampling_ns > 0) s->meta.max_sampling_ns = max_sampling_ns;
    }
    pthread_mutex_unlock(&g_mutex);
}

void hoa_sensor_push_hardware_data(
    int32_t sensor_type,
    const float *data,
    uint32_t data_len,
    int32_t accuracy,
    int64_t timestamp_ns)
{
    if (!data || data_len == 0) return;

    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked((Sensor_Type)sensor_type);
    if (s) {
        s->hw_available = 1;
        s->hw_has_data = 1;
        s->hw_accuracy = accuracy;
        s->hw_timestamp_ns = timestamp_ns;
        uint32_t copy_len = data_len < HOA_SENSOR_MAX_DATA_LEN ? data_len : HOA_SENSOR_MAX_DATA_LEN;
        for (uint32_t i = 0; i < copy_len; i++) {
            s->hw_data[i] = data[i];
        }
        s->hw_update_count++;
        pthread_cond_broadcast(&g_cond);
    }
    pthread_mutex_unlock(&g_mutex);
}

int32_t hoa_sensor_get_meta(Sensor_Type type, HoaSensorMetaInfo *out)
{
    if (!out) return SENSOR_PARAMETER_ERROR;
    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked(type);
    int32_t rc = SENSOR_PARAMETER_ERROR;
    if (s) {
        *out = s->meta;
        rc = SENSOR_SUCCESS;
    }
    pthread_mutex_unlock(&g_mutex);
    return rc;
}

int32_t hoa_sensor_get_meta_list(HoaSensorMetaInfo *out, uint32_t *count)
{
    if (!count) return SENSOR_PARAMETER_ERROR;
    pthread_mutex_lock(&g_mutex);
    init_registry_locked();
    if (!out) {
        *count = g_sensor_count;
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_SUCCESS;
    }
    if (*count < g_sensor_count) {
        *count = g_sensor_count;
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_PARAMETER_ERROR;
    }
    for (uint32_t i = 0; i < g_sensor_count; i++) {
        out[i] = g_sensors[i].meta;
    }
    *count = g_sensor_count;
    pthread_mutex_unlock(&g_mutex);
    return SENSOR_SUCCESS;
}

int32_t hoa_sensor_subscribe_ext(
    Sensor_Type type,
    int64_t interval_ns,
    int once,
    HoaSensorExtCallback cb,
    void *user_data,
    uint64_t *out_sub_id)
{
    if (!cb || !out_sub_id) return SENSOR_PARAMETER_ERROR;

    HwListenerUpdate upd = {0};
    HoaSensorHwListenerCb hw_cb = NULL;
    int32_t rc = SENSOR_SERVICE_EXCEPTION;

    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked(type);
    if (!s) {
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_PARAMETER_ERROR;
    }

    int slot = -1;
    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        if (!g_subs[i].active) {
            slot = i;
            break;
        }
    }
    if (slot >= 0) {
        uint64_t id = g_next_sub_id++;
        SubscriptionEntry *sub = &g_subs[slot];
        memset(sub, 0, sizeof(*sub));
        sub->active = 1;
        sub->sub_id = id;
        sub->type = type;
        sub->interval_ns = clamp_interval_ns(s, interval_ns);
        sub->once = once ? 1 : 0;
        sub->is_c_ndk = 0;
        sub->ext_cb = cb;
        sub->user_data = user_data;
        *out_sub_id = id;

        compute_hw_listener_update_locked(s, &upd);
        hw_cb = g_hw_listener_cb;
        ensure_thread_started_locked();
        pthread_cond_broadcast(&g_cond);
        rc = SENSOR_SUCCESS;
    }
    pthread_mutex_unlock(&g_mutex);

    notify_hw_listener(&upd, hw_cb);
    return rc;
}

int32_t hoa_sensor_unsubscribe_ext(uint64_t sub_id)
{
    if (sub_id == 0) return SENSOR_PARAMETER_ERROR;

    HwListenerUpdate upd = {0};
    HoaSensorHwListenerCb hw_cb = NULL;
    int found = 0;

    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        if (g_subs[i].active && g_subs[i].sub_id == sub_id) {
            Sensor_Type t = g_subs[i].type;
            g_subs[i].active = 0;
            found = 1;
            SensorEntry *s = find_sensor_locked(t);
            if (s) {
                compute_hw_listener_update_locked(s, &upd);
                hw_cb = g_hw_listener_cb;
            }
            break;
        }
    }

    while (g_dispatching && g_thread_started &&
           !pthread_equal(pthread_self(), g_dispatch_thread)) {
        pthread_cond_wait(&g_dispatch_done_cond, &g_mutex);
    }
    pthread_mutex_unlock(&g_mutex);

    notify_hw_listener(&upd, hw_cb);
    return found ? SENSOR_SUCCESS : SENSOR_PARAMETER_ERROR;
}

void hoa_sensor_reset_for_test(void)
{
    pthread_mutex_lock(&g_mutex);
    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        g_subs[i].active = 0;
    }
    while (g_dispatching && g_thread_started &&
           !pthread_equal(pthread_self(), g_dispatch_thread)) {
        pthread_cond_wait(&g_dispatch_done_cond, &g_mutex);
    }
    if (g_thread_started) {
        g_shutdown = 1;
        pthread_cond_broadcast(&g_cond);
        pthread_t th = g_dispatch_thread;
        g_thread_started = 0;
        pthread_mutex_unlock(&g_mutex);
        pthread_join(th, NULL);
        pthread_mutex_lock(&g_mutex);
    }
    g_hw_listener_cb = NULL;
    g_next_sub_id = 1;
    g_registry_initialized = 0;
    init_registry_locked();
    close_shm_locked();
    g_shm_path[0] = '\0';
    pthread_mutex_unlock(&g_mutex);
}

/* ── Public OpenHarmony Sensor C NDK API ─────────────────────────────── */

static int32_t copy_string_out(const char *src, char *dst, uint32_t *length)
{
    if (!length) return SENSOR_PARAMETER_ERROR;
    uint32_t needed = (uint32_t)(strlen(src) + 1);
    if (!dst) {
        *length = needed;
        return SENSOR_SUCCESS;
    }
    if (*length < needed) {
        *length = needed;
        return SENSOR_PARAMETER_ERROR;
    }
    memcpy(dst, src, needed);
    *length = needed;
    return SENSOR_SUCCESS;
}

Sensor_Info **OH_Sensor_CreateInfos(uint32_t count)
{
    if (count == 0 || count > 1024) return NULL;
    Sensor_Info **arr = (Sensor_Info **)calloc(count, sizeof(Sensor_Info *));
    if (!arr) return NULL;
    for (uint32_t i = 0; i < count; i++) {
        arr[i] = (Sensor_Info *)calloc(1, sizeof(Sensor_Info));
        if (!arr[i]) {
            OH_Sensor_DestroyInfos(arr, count);
            return NULL;
        }
    }
    return arr;
}

int32_t OH_Sensor_DestroyInfos(Sensor_Info **sensors, uint32_t count)
{
    if (!sensors || count == 0) return SENSOR_PARAMETER_ERROR;
    for (uint32_t i = 0; i < count; i++) {
        free(sensors[i]);
    }
    free(sensors);
    return SENSOR_SUCCESS;
}

Sensor_Result OH_Sensor_GetInfos(Sensor_Info **sensors, uint32_t *count)
{
    if (!count) return SENSOR_PARAMETER_ERROR;

    pthread_mutex_lock(&g_mutex);
    init_registry_locked();
    uint32_t available = g_sensor_count;

    if (!sensors) {
        *count = available;
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_SUCCESS;
    }

    if (*count < available) {
        *count = available;
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_PARAMETER_ERROR;
    }

    for (uint32_t i = 0; i < available; i++) {
        if (!sensors[i]) {
            pthread_mutex_unlock(&g_mutex);
            return SENSOR_PARAMETER_ERROR;
        }
        SensorEntry *s = &g_sensors[i];
        sensors[i]->type = s->meta.type;
        memcpy(sensors[i]->name, s->meta.name, sizeof(sensors[i]->name));
        memcpy(sensors[i]->vendor, s->meta.vendor, sizeof(sensors[i]->vendor));
        sensors[i]->resolution = s->meta.resolution;
        sensors[i]->min_sampling_ns = s->meta.min_sampling_ns;
        sensors[i]->max_sampling_ns = s->meta.max_sampling_ns;
    }
    *count = available;
    pthread_mutex_unlock(&g_mutex);
    return SENSOR_SUCCESS;
}

int32_t OH_SensorInfo_GetName(Sensor_Info *sensor, char *sensorName, uint32_t *length)
{
    if (!sensor || !length) return SENSOR_PARAMETER_ERROR;
    return copy_string_out(sensor->name, sensorName, length);
}

int32_t OH_SensorInfo_GetVendorName(Sensor_Info *sensor, char *vendorName, uint32_t *length)
{
    if (!sensor || !length) return SENSOR_PARAMETER_ERROR;
    return copy_string_out(sensor->vendor, vendorName, length);
}

int32_t OH_SensorInfo_GetType(Sensor_Info *sensor, Sensor_Type *sensorType)
{
    if (!sensor || !sensorType) return SENSOR_PARAMETER_ERROR;
    *sensorType = sensor->type;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorInfo_GetResolution(Sensor_Info *sensor, float *resolution)
{
    if (!sensor || !resolution) return SENSOR_PARAMETER_ERROR;
    *resolution = sensor->resolution;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorInfo_GetMinSamplingInterval(Sensor_Info *sensor, int64_t *minSamplingInterval)
{
    if (!sensor || !minSamplingInterval) return SENSOR_PARAMETER_ERROR;
    *minSamplingInterval = sensor->min_sampling_ns;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorInfo_GetMaxSamplingInterval(Sensor_Info *sensor, int64_t *maxSamplingInterval)
{
    if (!sensor || !maxSamplingInterval) return SENSOR_PARAMETER_ERROR;
    *maxSamplingInterval = sensor->max_sampling_ns;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorEvent_GetType(Sensor_Event *sensorEvent, Sensor_Type *sensorType)
{
    if (!sensorEvent || !sensorType) return SENSOR_PARAMETER_ERROR;
    *sensorType = sensorEvent->type;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorEvent_GetTimestamp(Sensor_Event *sensorEvent, int64_t *timestamp)
{
    if (!sensorEvent || !timestamp) return SENSOR_PARAMETER_ERROR;
    *timestamp = sensorEvent->timestamp_ns;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorEvent_GetAccuracy(Sensor_Event *sensorEvent, Sensor_Accuracy *accuracy)
{
    if (!sensorEvent || !accuracy) return SENSOR_PARAMETER_ERROR;
    *accuracy = sensorEvent->accuracy;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorEvent_GetData(Sensor_Event *sensorEvent, float **data, uint32_t *length)
{
    if (!sensorEvent || !data || !length) return SENSOR_PARAMETER_ERROR;
    *data = sensorEvent->data;
    *length = sensorEvent->data_len;
    return SENSOR_SUCCESS;
}

Sensor_SubscriptionId *OH_Sensor_CreateSubscriptionId(void)
{
    return (Sensor_SubscriptionId *)calloc(1, sizeof(Sensor_SubscriptionId));
}

int32_t OH_Sensor_DestroySubscriptionId(Sensor_SubscriptionId *id)
{
    if (!id) return SENSOR_PARAMETER_ERROR;
    free(id);
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriptionId_GetType(Sensor_SubscriptionId *id, Sensor_Type *sensorType)
{
    if (!id || !sensorType) return SENSOR_PARAMETER_ERROR;
    *sensorType = id->type;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriptionId_SetType(Sensor_SubscriptionId *id, const Sensor_Type sensorType)
{
    if (!id) return SENSOR_PARAMETER_ERROR;
    id->type = sensorType;
    return SENSOR_SUCCESS;
}

Sensor_SubscriptionAttribute *OH_Sensor_CreateSubscriptionAttribute(void)
{
    Sensor_SubscriptionAttribute *attr =
        (Sensor_SubscriptionAttribute *)calloc(1, sizeof(Sensor_SubscriptionAttribute));
    if (attr) attr->sampling_interval_ns = DEFAULT_INTERVAL_NS;
    return attr;
}

int32_t OH_Sensor_DestroySubscriptionAttribute(Sensor_SubscriptionAttribute *attribute)
{
    if (!attribute) return SENSOR_PARAMETER_ERROR;
    free(attribute);
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriptionAttribute_SetSamplingInterval(
    Sensor_SubscriptionAttribute *attribute, const int64_t samplingInterval)
{
    if (!attribute || samplingInterval < 0) return SENSOR_PARAMETER_ERROR;
    attribute->sampling_interval_ns = samplingInterval;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriptionAttribute_GetSamplingInterval(
    Sensor_SubscriptionAttribute *attribute, int64_t *samplingInterval)
{
    if (!attribute || !samplingInterval) return SENSOR_PARAMETER_ERROR;
    *samplingInterval = attribute->sampling_interval_ns;
    return SENSOR_SUCCESS;
}

Sensor_Subscriber *OH_Sensor_CreateSubscriber(void)
{
    return (Sensor_Subscriber *)calloc(1, sizeof(Sensor_Subscriber));
}

int32_t OH_Sensor_DestroySubscriber(Sensor_Subscriber *subscriber)
{
    if (!subscriber) return SENSOR_PARAMETER_ERROR;
    free(subscriber);
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriber_SetCallback(
    Sensor_Subscriber *subscriber, const Sensor_EventCallback callback)
{
    if (!subscriber || !callback) return SENSOR_PARAMETER_ERROR;
    subscriber->callback = callback;
    return SENSOR_SUCCESS;
}

int32_t OH_SensorSubscriber_GetCallback(
    Sensor_Subscriber *subscriber, Sensor_EventCallback *callback)
{
    if (!subscriber || !callback) return SENSOR_PARAMETER_ERROR;
    *callback = subscriber->callback;
    return SENSOR_SUCCESS;
}

Sensor_Result OH_Sensor_Subscribe(
    const Sensor_SubscriptionId *id,
    const Sensor_SubscriptionAttribute *attribute,
    const Sensor_Subscriber *subscriber)
{
    if (!id || !subscriber || !subscriber->callback) {
        return SENSOR_PARAMETER_ERROR;
    }
    if (attribute && attribute->sampling_interval_ns < 0) {
        return SENSOR_PARAMETER_ERROR;
    }

    HwListenerUpdate upd = {0};
    HoaSensorHwListenerCb hw_cb = NULL;
    Sensor_Result rc = SENSOR_SERVICE_EXCEPTION;

    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked(id->type);
    if (!s) {
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_PARAMETER_ERROR;
    }

    int64_t req_interval = attribute ? attribute->sampling_interval_ns : DEFAULT_INTERVAL_NS;
    int64_t clamped = clamp_interval_ns(s, req_interval);

    /* Deduplicate by (type, c_cb) */
    int existing = -1;
    int free_slot = -1;
    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        if (g_subs[i].active) {
            if (g_subs[i].is_c_ndk &&
                g_subs[i].type == id->type &&
                g_subs[i].c_cb == subscriber->callback) {
                existing = i;
                break;
            }
        } else if (free_slot < 0) {
            free_slot = i;
        }
    }

    if (existing >= 0) {
        g_subs[existing].interval_ns = clamped;
        compute_hw_listener_update_locked(s, &upd);
        hw_cb = g_hw_listener_cb;
        pthread_cond_broadcast(&g_cond);
        rc = SENSOR_SUCCESS;
    } else if (free_slot >= 0) {
        SubscriptionEntry *sub = &g_subs[free_slot];
        memset(sub, 0, sizeof(*sub));
        sub->active = 1;
        sub->sub_id = g_next_sub_id++;
        sub->type = id->type;
        sub->interval_ns = clamped;
        sub->once = 0;
        sub->is_c_ndk = 1;
        sub->c_cb = subscriber->callback;

        compute_hw_listener_update_locked(s, &upd);
        hw_cb = g_hw_listener_cb;
        ensure_thread_started_locked();
        pthread_cond_broadcast(&g_cond);
        rc = SENSOR_SUCCESS;
    }
    pthread_mutex_unlock(&g_mutex);

    notify_hw_listener(&upd, hw_cb);
    SENSOR_LOGI("OH_Sensor_Subscribe type=%d rc=%d", (int)id->type, (int)rc);
    return rc;
}

Sensor_Result OH_Sensor_Unsubscribe(
    const Sensor_SubscriptionId *id,
    const Sensor_Subscriber *subscriber)
{
    if (!id || !subscriber || !subscriber->callback) {
        return SENSOR_PARAMETER_ERROR;
    }

    HwListenerUpdate upd = {0};
    HoaSensorHwListenerCb hw_cb = NULL;
    int found = 0;

    pthread_mutex_lock(&g_mutex);
    SensorEntry *s = find_sensor_locked(id->type);
    if (!s) {
        pthread_mutex_unlock(&g_mutex);
        return SENSOR_PARAMETER_ERROR;
    }

    for (int i = 0; i < MAX_SUBSCRIPTIONS; i++) {
        if (g_subs[i].active &&
            g_subs[i].is_c_ndk &&
            g_subs[i].type == id->type &&
            g_subs[i].c_cb == subscriber->callback) {
            g_subs[i].active = 0;
            found = 1;
            compute_hw_listener_update_locked(s, &upd);
            hw_cb = g_hw_listener_cb;
            break;
        }
    }

    while (g_dispatching && g_thread_started &&
           !pthread_equal(pthread_self(), g_dispatch_thread)) {
        pthread_cond_wait(&g_dispatch_done_cond, &g_mutex);
    }
    pthread_mutex_unlock(&g_mutex);

    notify_hw_listener(&upd, hw_cb);
    SENSOR_LOGI("OH_Sensor_Unsubscribe type=%d found=%d", (int)id->type, found);
    return found ? SENSOR_SUCCESS : SENSOR_PARAMETER_ERROR;
}
