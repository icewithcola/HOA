/*
 * hoa_sensor_internal.h -- Shared memory protocol & internal bridge APIs
 * between libohsensor.so, libsensor_napi.so, JNI HoaSensorBridge, and
 * Kotlin SensorStateStore.
 */

#ifndef HOA_SENSOR_INTERNAL_H
#define HOA_SENSOR_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include "oh_sensor.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HOA_SENSOR_SHM_MAGIC       0x484F4153u /* "HOAS" */
#define HOA_SENSOR_SHM_VERSION     1u
#define HOA_SENSOR_SHM_MAX_SLOTS   32u
#define HOA_SENSOR_MAX_DATA_LEN    16u
#define HOA_SENSOR_SHM_HEADER_SIZE 64u
#define HOA_SENSOR_SHM_SLOT_SIZE   128u
#define HOA_SENSOR_SHM_TOTAL_SIZE  (HOA_SENSOR_SHM_HEADER_SIZE + HOA_SENSOR_SHM_MAX_SLOTS * HOA_SENSOR_SHM_SLOT_SIZE)

typedef enum {
    HOA_SENSOR_MODE_HARDWARE = 0,
    HOA_SENSOR_MODE_MOCK     = 1,
} HoaSensorMode;

/*
 * 64-byte SHM header (little-endian).
 * Matches Kotlin SensorStateStore layout byte-for-byte.
 */
typedef struct {
    uint32_t magic;        /* 0x00: HOA_SENSOR_SHM_MAGIC */
    uint32_t version;      /* 0x04: HOA_SENSOR_SHM_VERSION */
    uint32_t slot_count;   /* 0x08: HOA_SENSOR_SHM_MAX_SLOTS */
    uint32_t slot_size;    /* 0x0C: HOA_SENSOR_SHM_SLOT_SIZE */
    uint64_t global_seq;   /* 0x10: incremented on any update */
    uint64_t reserved[5];  /* 0x18..0x3F: zero-initialized (40 bytes) */
} HoaSensorShmHeader;

/*
 * 128-byte per-sensor SHM slot (little-endian).
 * Seqlock: odd seq means write in progress; even seq means consistent snapshot.
 */
typedef struct {
    uint32_t seq;                          /* 0x00: seqlock sequence */
    int32_t  sensor_type;                  /* 0x04: Sensor_Type */
    int32_t  mode;                         /* 0x08: HoaSensorMode */
    uint32_t data_len;                     /* 0x0C: number of valid floats */
    int32_t  accuracy;                     /* 0x10: Sensor_Accuracy */
    int32_t  reserved0;                    /* 0x14 */
    uint64_t update_count;                 /* 0x18: monotonically increasing on write */
    int64_t  timestamp_ns;                 /* 0x20: 0 => auto CLOCK_BOOTTIME */
    float    data[HOA_SENSOR_MAX_DATA_LEN]; /* 0x28..0x67: 64 bytes */
    uint32_t reserved1[6];                 /* 0x68..0x7F: 24 bytes */
} HoaSensorShmSlot;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(HoaSensorShmHeader) == HOA_SENSOR_SHM_HEADER_SIZE,
               "HoaSensorShmHeader must be 64 bytes");
_Static_assert(sizeof(HoaSensorShmSlot) == HOA_SENSOR_SHM_SLOT_SIZE,
               "HoaSensorShmSlot must be 128 bytes");
_Static_assert(HOA_SENSOR_SHM_TOTAL_SIZE == 4160u,
               "Total SHM size must be 4160 bytes");

_Static_assert(offsetof(HoaSensorShmHeader, magic) == 0x00, "header.magic offset");
_Static_assert(offsetof(HoaSensorShmHeader, version) == 0x04, "header.version offset");
_Static_assert(offsetof(HoaSensorShmHeader, slot_count) == 0x08, "header.slot_count offset");
_Static_assert(offsetof(HoaSensorShmHeader, slot_size) == 0x0C, "header.slot_size offset");
_Static_assert(offsetof(HoaSensorShmHeader, global_seq) == 0x10, "header.global_seq offset");
_Static_assert(offsetof(HoaSensorShmHeader, reserved) == 0x18, "header.reserved offset");

_Static_assert(offsetof(HoaSensorShmSlot, seq) == 0x00, "slot.seq offset");
_Static_assert(offsetof(HoaSensorShmSlot, sensor_type) == 0x04, "slot.sensor_type offset");
_Static_assert(offsetof(HoaSensorShmSlot, mode) == 0x08, "slot.mode offset");
_Static_assert(offsetof(HoaSensorShmSlot, data_len) == 0x0C, "slot.data_len offset");
_Static_assert(offsetof(HoaSensorShmSlot, accuracy) == 0x10, "slot.accuracy offset");
_Static_assert(offsetof(HoaSensorShmSlot, reserved0) == 0x14, "slot.reserved0 offset");
_Static_assert(offsetof(HoaSensorShmSlot, update_count) == 0x18, "slot.update_count offset");
_Static_assert(offsetof(HoaSensorShmSlot, timestamp_ns) == 0x20, "slot.timestamp_ns offset");
_Static_assert(offsetof(HoaSensorShmSlot, data) == 0x28, "slot.data offset");
_Static_assert(offsetof(HoaSensorShmSlot, reserved1) == 0x68, "slot.reserved1 offset");
#endif

typedef struct {
    Sensor_Type type;
    uint32_t    shm_slot;
    uint32_t    data_len;
    char        name[128];
    char        vendor[128];
    char        firmware_version[64];
    char        hardware_version[64];
    float       max_range;
    float       resolution;
    float       power;
    int64_t     min_sampling_ns;
    int64_t     max_sampling_ns;
} HoaSensorMetaInfo;

typedef void (*HoaSensorExtCallback)(Sensor_Event *event, void *user_data);
typedef void (*HoaSensorHwListenerCb)(int32_t sensor_type, int active, int32_t sampling_period_us);

void hoa_sensor_set_shm_path(const char *path);
void hoa_sensor_set_hw_listener_cb(HoaSensorHwListenerCb cb);
void hoa_sensor_update_meta(
    int32_t sensor_type,
    const char *name,
    const char *vendor,
    float max_range,
    float resolution,
    float power,
    int64_t min_sampling_ns,
    int64_t max_sampling_ns,
    int hw_available);
void hoa_sensor_push_hardware_data(
    int32_t sensor_type,
    const float *data,
    uint32_t data_len,
    int32_t accuracy,
    int64_t timestamp_ns);

int32_t hoa_sensor_get_meta(Sensor_Type type, HoaSensorMetaInfo *out);
int32_t hoa_sensor_get_meta_list(HoaSensorMetaInfo *out, uint32_t *count);

int32_t hoa_sensor_subscribe_ext(
    Sensor_Type type,
    int64_t interval_ns,
    int once,
    HoaSensorExtCallback cb,
    void *user_data,
    uint64_t *out_sub_id);
int32_t hoa_sensor_unsubscribe_ext(uint64_t sub_id);

void hoa_sensor_reset_for_test(void);

#ifdef __cplusplus
}
#endif

#endif /* HOA_SENSOR_INTERNAL_H */
