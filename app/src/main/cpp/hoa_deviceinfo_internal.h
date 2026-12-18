/*
 * hoa_deviceinfo_internal.h -- Shared memory protocol & internal bridge APIs
 * between libdeviceinfo_ndk.z.so (deviceinfo_ndk_stub.c / deviceinfo_jni.c),
 * JNI HoaDeviceInfoBridge, and Kotlin DeviceInfoStateStore.
 */

#ifndef HOA_DEVICEINFO_INTERNAL_H
#define HOA_DEVICEINFO_INTERNAL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOA_DEVICEINFO_SHM_MAGIC       0x484F4144u /* "HOAD" */
#define HOA_DEVICEINFO_SHM_VERSION     1u
#define HOA_DEVICEINFO_SHM_MAX_SLOTS   48u
#define HOA_DEVICEINFO_SHM_HEADER_SIZE 64u
#define HOA_DEVICEINFO_SHM_SLOT_SIZE   160u
#define HOA_DEVICEINFO_STR_MAX         128u
#define HOA_DEVICEINFO_SHM_TOTAL_SIZE \
    (HOA_DEVICEINFO_SHM_HEADER_SIZE + HOA_DEVICEINFO_SHM_MAX_SLOTS * HOA_DEVICEINFO_SHM_SLOT_SIZE)

typedef enum {
    HOA_DEVICEINFO_VAL_STRING = 0,
    HOA_DEVICEINFO_VAL_INT32  = 1,
} HoaDeviceInfoValueType;

typedef enum {
    HOA_DI_DEVICE_TYPE = 0,
    HOA_DI_MANUFACTURE = 1,
    HOA_DI_BRAND = 2,
    HOA_DI_MARKET_NAME = 3,
    HOA_DI_PRODUCT_SERIES = 4,
    HOA_DI_PRODUCT_MODEL = 5,
    HOA_DI_SOFTWARE_MODEL = 6,
    HOA_DI_HARDWARE_MODEL = 7,
    HOA_DI_BOOTLOADER_VERSION = 8,
    HOA_DI_ABI_LIST = 9,
    HOA_DI_SECURITY_PATCH_TAG = 10,
    HOA_DI_DISPLAY_VERSION = 11,
    HOA_DI_INCREMENTAL_VERSION = 12,
    HOA_DI_OS_RELEASE_TYPE = 13,
    HOA_DI_OS_FULL_NAME = 14,
    HOA_DI_VERSION_ID = 15,
    HOA_DI_BUILD_TYPE = 16,
    HOA_DI_BUILD_USER = 17,
    HOA_DI_BUILD_HOST = 18,
    HOA_DI_BUILD_TIME = 19,
    HOA_DI_BUILD_ROOT_HASH = 20,
    HOA_DI_DISTRIBUTION_OS_NAME = 21,
    HOA_DI_DISTRIBUTION_OS_VERSION = 22,
    HOA_DI_DISTRIBUTION_OS_RELEASE_TYPE = 23,
    HOA_DI_MAJOR_VERSION = 24,
    HOA_DI_SENIOR_VERSION = 25,
    HOA_DI_FEATURE_VERSION = 26,
    HOA_DI_BUILD_VERSION = 27,
    HOA_DI_SDK_API_VERSION = 28,
    HOA_DI_FIRST_API_VERSION = 29,
    HOA_DI_DISTRIBUTION_OS_API_VERSION = 30,
    /* ── HOA extension fields (31..) not exposed via OH_Get* but read by
     *    the @ohos NAPI shims / JNI bridges: they let the 8713 control
     *    surface drive app identity, network state and bundle signature
     *    without restarting the HAP. ────────────────────────────────── */
    HOA_DI_BUNDLE_APP_ID = 31,            /* bundleInfo.appId / signatureInfo.appId */
    HOA_DI_BUNDLE_FINGERPRINT = 32,       /* signatureInfo.fingerprint / appInfo.fingerprint */
    HOA_DI_BUNDLE_APP_IDENTIFIER = 33,    /* bundleInfo.appIdentifier */
    HOA_DI_OAID = 34,                     /* @ohos.identifier.oaid getOAID() */
    HOA_DI_AAID = 35,                     /* qimei AAID */
    HOA_DI_NET_HAS_DEFAULT = 36,          /* @ohos.net.connection hasDefaultNetSync() (0/1) */
    HOA_DI_NET_TYPE = 37,                 /* wifi | 4g | 5g | ethernet | none */
    HOA_DI_NET_METERED = 38,              /* isDefaultNetMeteredSync() (0/1) */
    HOA_DI_FIELD_COUNT = 39
} HoaDeviceInfoFieldId;

/*
 * 64-byte SHM header (little-endian).
 * Matches Kotlin DeviceInfoStateStore layout byte-for-byte.
 */
typedef struct {
    uint32_t magic;        /* 0x00: HOA_DEVICEINFO_SHM_MAGIC */
    uint32_t version;      /* 0x04: HOA_DEVICEINFO_SHM_VERSION */
    uint32_t slot_count;   /* 0x08: HOA_DEVICEINFO_SHM_MAX_SLOTS */
    uint32_t slot_size;    /* 0x0C: HOA_DEVICEINFO_SHM_SLOT_SIZE */
    uint64_t global_seq;   /* 0x10: incremented on any update */
    uint64_t reserved[5];  /* 0x18..0x3F: zero-initialized (40 bytes) */
} HoaDeviceInfoShmHeader;

/*
 * 160-byte per-field SHM slot (little-endian).
 * Seqlock: odd seq means write in progress; even seq means consistent snapshot.
 */
typedef struct {
    uint32_t seq;                                  /* 0x00: seqlock sequence */
    uint32_t field_id;                             /* 0x04: HoaDeviceInfoFieldId */
    int32_t  overridden;                           /* 0x08: 0 = default/sysprop, 1 = overridden */
    int32_t  value_type;                           /* 0x0C: HoaDeviceInfoValueType */
    int32_t  int_value;                            /* 0x10: value for INT32 fields */
    int32_t  reserved0;                            /* 0x14 */
    uint64_t update_count;                         /* 0x18: monotonically increasing on write */
    char     str_value[HOA_DEVICEINFO_STR_MAX];    /* 0x20..0x9F: NUL-terminated UTF-8 */
} HoaDeviceInfoShmSlot;

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(HoaDeviceInfoShmHeader) == HOA_DEVICEINFO_SHM_HEADER_SIZE,
               "HoaDeviceInfoShmHeader must be 64 bytes");
_Static_assert(sizeof(HoaDeviceInfoShmSlot) == HOA_DEVICEINFO_SHM_SLOT_SIZE,
               "HoaDeviceInfoShmSlot must be 160 bytes");
_Static_assert(HOA_DEVICEINFO_SHM_TOTAL_SIZE == 7744u,
               "Total SHM size must be 7744 bytes");

_Static_assert(offsetof(HoaDeviceInfoShmHeader, magic) == 0x00, "header.magic offset");
_Static_assert(offsetof(HoaDeviceInfoShmHeader, version) == 0x04, "header.version offset");
_Static_assert(offsetof(HoaDeviceInfoShmHeader, slot_count) == 0x08, "header.slot_count offset");
_Static_assert(offsetof(HoaDeviceInfoShmHeader, slot_size) == 0x0C, "header.slot_size offset");
_Static_assert(offsetof(HoaDeviceInfoShmHeader, global_seq) == 0x10, "header.global_seq offset");
_Static_assert(offsetof(HoaDeviceInfoShmHeader, reserved) == 0x18, "header.reserved offset");

_Static_assert(offsetof(HoaDeviceInfoShmSlot, seq) == 0x00, "slot.seq offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, field_id) == 0x04, "slot.field_id offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, overridden) == 0x08, "slot.overridden offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, value_type) == 0x0C, "slot.value_type offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, int_value) == 0x10, "slot.int_value offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, reserved0) == 0x14, "slot.reserved0 offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, update_count) == 0x18, "slot.update_count offset");
_Static_assert(offsetof(HoaDeviceInfoShmSlot, str_value) == 0x20, "slot.str_value offset");
#endif

void hoa_deviceinfo_set_shm_path(const char *path);

#ifdef __cplusplus
}
#endif

#endif /* HOA_DEVICEINFO_INTERNAL_H */
