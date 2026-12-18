/*
 * libdeviceinfo_ndk.z.so bridge for HOA.
 *
 * OHOS HAP native .so files link against libdeviceinfo_ndk.z.so via DT_NEEDED
 * (the OHOS NDK toolchain adds -ldeviceinfo_ndk.z by default).
 * Provides standard OHOS <deviceinfo.h> C NDK functions backed by:
 *   1) Cross-process SHM overrides (filesDir/hoa_deviceinfo_state.shm, seqlock-protected)
 *   2) Android system properties (__system_property_get) and OHOS API 12 defaults.
 *
 * Build:
 *   SONAME "libdeviceinfo_ndk.z.so" (shared library, links libc + liblog).
 */

#define _POSIX_C_SOURCE 200809L

#include "hoa_deviceinfo_internal.h"

#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#ifdef __ANDROID__
#include <sys/system_properties.h>
#else
#ifndef PROP_VALUE_MAX
#define PROP_VALUE_MAX 92
#endif
#endif
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define DI_LOGI(fmt, ...) \
    __android_log_print(ANDROID_LOG_INFO, "HOA.DeviceInfo", fmt, ##__VA_ARGS__)
#define DI_LOGW(fmt, ...) \
    __android_log_print(ANDROID_LOG_WARN, "HOA.DeviceInfo", fmt, ##__VA_ARGS__)
#else
#define DI_LOGI(fmt, ...) ((void)0)
#define DI_LOGW(fmt, ...) ((void)0)
#endif

#define DEFAULT_SHM_PATH "/data/user/0/app.hackeris.hoa/files/hoa_deviceinfo_state.shm"

static pthread_mutex_t g_mutex = PTHREAD_MUTEX_INITIALIZER;
static int             g_defaults_initialized = 0;

static char g_default_str[HOA_DI_FIELD_COUNT][HOA_DEVICEINFO_STR_MAX];
static char g_active_str[HOA_DI_FIELD_COUNT][HOA_DEVICEINFO_STR_MAX];

static char  g_shm_path[PATH_MAX] = {0};
static int   g_shm_fd = -1;
static void *g_shm_map = NULL;

static void read_sys_prop(const char *prop, char *buf, size_t buf_size, const char *fallback)
{
#ifdef __ANDROID__
    char tmp[PROP_VALUE_MAX];
    memset(tmp, 0, sizeof(tmp));
    int len = __system_property_get(prop, tmp);
    if (len > 0) {
        snprintf(buf, buf_size, "%s", tmp);
    } else {
        snprintf(buf, buf_size, "%s", fallback);
    }
#else
    (void)prop;
    snprintf(buf, buf_size, "%s", fallback);
#endif
}

static void init_defaults_locked(void)
{
    if (g_defaults_initialized) return;
    memset(g_default_str, 0, sizeof(g_default_str));

    snprintf(g_default_str[HOA_DI_DEVICE_TYPE], HOA_DEVICEINFO_STR_MAX, "%s", "phone");
    snprintf(g_default_str[HOA_DI_MANUFACTURE], HOA_DEVICEINFO_STR_MAX, "%s", "Kagura");
    snprintf(g_default_str[HOA_DI_BRAND], HOA_DEVICEINFO_STR_MAX, "%s", "Kagura");
    read_sys_prop("ro.product.model", g_default_str[HOA_DI_MARKET_NAME], HOA_DEVICEINFO_STR_MAX, "0D000721");
    read_sys_prop("ro.product.device", g_default_str[HOA_DI_PRODUCT_SERIES], HOA_DEVICEINFO_STR_MAX, "NoSeries");
    read_sys_prop("ro.product.model", g_default_str[HOA_DI_PRODUCT_MODEL], HOA_DEVICEINFO_STR_MAX, "NotAProduct");
    read_sys_prop("ro.product.model", g_default_str[HOA_DI_SOFTWARE_MODEL], HOA_DEVICEINFO_STR_MAX, "unknown");
    read_sys_prop("ro.hardware", g_default_str[HOA_DI_HARDWARE_MODEL], HOA_DEVICEINFO_STR_MAX, "NotAModel");
    read_sys_prop("ro.bootloader", g_default_str[HOA_DI_BOOTLOADER_VERSION], HOA_DEVICEINFO_STR_MAX, "unknown");
    read_sys_prop("ro.product.cpu.abilist", g_default_str[HOA_DI_ABI_LIST], HOA_DEVICEINFO_STR_MAX, "arm64-v8a");
    read_sys_prop("ro.build.version.security_patch", g_default_str[HOA_DI_SECURITY_PATCH_TAG], HOA_DEVICEINFO_STR_MAX, "2024-01-01");
    read_sys_prop("ro.build.display.id", g_default_str[HOA_DI_DISPLAY_VERSION], HOA_DEVICEINFO_STR_MAX, "5.0.0.71");
    read_sys_prop("ro.build.version.incremental", g_default_str[HOA_DI_INCREMENTAL_VERSION], HOA_DEVICEINFO_STR_MAX, "1");
    snprintf(g_default_str[HOA_DI_OS_RELEASE_TYPE], HOA_DEVICEINFO_STR_MAX, "%s", "Release");
    snprintf(g_default_str[HOA_DI_OS_FULL_NAME], HOA_DEVICEINFO_STR_MAX, "%s", "OpenHarmony-5.0.0.71");
    snprintf(g_default_str[HOA_DI_VERSION_ID], HOA_DEVICEINFO_STR_MAX, "%s", "phone/OpenHarmony/5.0.0.71/12");
    read_sys_prop("ro.build.type", g_default_str[HOA_DI_BUILD_TYPE], HOA_DEVICEINFO_STR_MAX, "user");
    read_sys_prop("ro.build.user", g_default_str[HOA_DI_BUILD_USER], HOA_DEVICEINFO_STR_MAX, "kagura");
    read_sys_prop("ro.build.host", g_default_str[HOA_DI_BUILD_HOST], HOA_DEVICEINFO_STR_MAX, "kagruach.uk");
    read_sys_prop("ro.build.date", g_default_str[HOA_DI_BUILD_TIME], HOA_DEVICEINFO_STR_MAX, "1970-01-01");
    g_default_str[HOA_DI_BUILD_ROOT_HASH][0] = '\0';
    snprintf(g_default_str[HOA_DI_DISTRIBUTION_OS_NAME], HOA_DEVICEINFO_STR_MAX, "%s", "OpenHarmony");
    snprintf(g_default_str[HOA_DI_DISTRIBUTION_OS_VERSION], HOA_DEVICEINFO_STR_MAX, "%s", "5.0.0");
    snprintf(g_default_str[HOA_DI_DISTRIBUTION_OS_RELEASE_TYPE], HOA_DEVICEINFO_STR_MAX, "%s", "Release");

    g_defaults_initialized = 1;
}

static const char *resolve_shm_path_locked(void)
{
    if (g_shm_path[0] != '\0') return g_shm_path;
    const char *env = getenv("HOA_DEVICEINFO_SHM_PATH");
    if (env && env[0] != '\0') return env;
    return DEFAULT_SHM_PATH;
}

static void close_shm_locked(void)
{
    if (g_shm_map != NULL && g_shm_map != MAP_FAILED) {
        munmap(g_shm_map, HOA_DEVICEINFO_SHM_TOTAL_SIZE);
    }
    g_shm_map = NULL;
    if (g_shm_fd >= 0) {
        close(g_shm_fd);
    }
    g_shm_fd = -1;
}

static int is_int_field(uint32_t field_id)
{
    if (field_id >= HOA_DI_MAJOR_VERSION && field_id <= HOA_DI_DISTRIBUTION_OS_API_VERSION) {
        return 1;
    }
    /* HOA extension fields stored as int32: default-net / metered switches. */
    if (field_id == HOA_DI_NET_HAS_DEFAULT || field_id == HOA_DI_NET_METERED) {
        return 1;
    }
    return 0;
}

static void init_shm_contents(void *base)
{
    HoaDeviceInfoShmHeader *hdr = (HoaDeviceInfoShmHeader *)base;
    if (__atomic_load_n(&hdr->magic, __ATOMIC_ACQUIRE) == HOA_DEVICEINFO_SHM_MAGIC &&
        hdr->version == HOA_DEVICEINFO_SHM_VERSION &&
        hdr->slot_size == HOA_DEVICEINFO_SHM_SLOT_SIZE) {
        return;
    }

    memset(base, 0, HOA_DEVICEINFO_SHM_TOTAL_SIZE);
    hdr->version = HOA_DEVICEINFO_SHM_VERSION;
    hdr->slot_count = HOA_DEVICEINFO_SHM_MAX_SLOTS;
    hdr->slot_size = HOA_DEVICEINFO_SHM_SLOT_SIZE;

    for (uint32_t i = 0; i < (uint32_t)HOA_DI_FIELD_COUNT; i++) {
        HoaDeviceInfoShmSlot *slot = (HoaDeviceInfoShmSlot *)((uint8_t *)base +
            HOA_DEVICEINFO_SHM_HEADER_SIZE + (size_t)i * HOA_DEVICEINFO_SHM_SLOT_SIZE);
        slot->field_id = i;
        slot->overridden = 0;
        slot->value_type = is_int_field(i) ? HOA_DEVICEINFO_VAL_INT32 : HOA_DEVICEINFO_VAL_STRING;
    }

    __atomic_store_n(&hdr->magic, HOA_DEVICEINFO_SHM_MAGIC, __ATOMIC_RELEASE);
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
    if (fstat(fd, &st) != 0 || st.st_size < (off_t)HOA_DEVICEINFO_SHM_TOTAL_SIZE) {
        if (ftruncate(fd, (off_t)HOA_DEVICEINFO_SHM_TOTAL_SIZE) != 0) {
            close(fd);
            return NULL;
        }
    }

    void *mapped = mmap(NULL, HOA_DEVICEINFO_SHM_TOTAL_SIZE,
                        PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (mapped == MAP_FAILED) {
        close(fd);
        return NULL;
    }

    g_shm_fd = fd;
    g_shm_map = mapped;
    init_shm_contents(mapped);
    DI_LOGI("Mapped deviceinfo SHM at %s", path);
    return g_shm_map;
}

static int read_shm_slot(const void *base, uint32_t slot_idx, HoaDeviceInfoShmSlot *out)
{
    if (!base || slot_idx >= HOA_DEVICEINFO_SHM_MAX_SLOTS) return 0;

    const HoaDeviceInfoShmHeader *hdr = (const HoaDeviceInfoShmHeader *)base;
    if (__atomic_load_n(&hdr->magic, __ATOMIC_ACQUIRE) != HOA_DEVICEINFO_SHM_MAGIC) {
        return 0;
    }

    const HoaDeviceInfoShmSlot *slot = (const HoaDeviceInfoShmSlot *)((const uint8_t *)base +
        HOA_DEVICEINFO_SHM_HEADER_SIZE + (size_t)slot_idx * HOA_DEVICEINFO_SHM_SLOT_SIZE);

    for (int attempt = 0; attempt < 16; attempt++) {
        uint32_t s1 = __atomic_load_n(&slot->seq, __ATOMIC_ACQUIRE);
        if ((s1 & 1u) != 0u) continue;

        HoaDeviceInfoShmSlot tmp;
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

void hoa_deviceinfo_set_shm_path(const char *path)
{
    pthread_mutex_lock(&g_mutex);
    init_defaults_locked();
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
    pthread_mutex_unlock(&g_mutex);
}

static const char *get_str_field(HoaDeviceInfoFieldId id)
{
    pthread_mutex_lock(&g_mutex);
    init_defaults_locked();
    void *shm_base = ensure_shm_locked();
    HoaDeviceInfoShmSlot slot;
    if (read_shm_slot(shm_base, (uint32_t)id, &slot) &&
        slot.field_id == (uint32_t)id &&
        slot.value_type == HOA_DEVICEINFO_VAL_STRING &&
        slot.overridden == 1) {
        memcpy(g_active_str[id], slot.str_value, HOA_DEVICEINFO_STR_MAX);
        g_active_str[id][HOA_DEVICEINFO_STR_MAX - 1] = '\0';
        pthread_mutex_unlock(&g_mutex);
        return g_active_str[id];
    }
    pthread_mutex_unlock(&g_mutex);
    return g_default_str[id];
}

static int get_int_field(HoaDeviceInfoFieldId id, int default_val)
{
    pthread_mutex_lock(&g_mutex);
    init_defaults_locked();
    void *shm_base = ensure_shm_locked();
    HoaDeviceInfoShmSlot slot;
    if (read_shm_slot(shm_base, (uint32_t)id, &slot) &&
        slot.field_id == (uint32_t)id &&
        slot.value_type == HOA_DEVICEINFO_VAL_INT32 &&
        slot.overridden == 1) {
        int val = (int)slot.int_value;
        pthread_mutex_unlock(&g_mutex);
        return val;
    }
    pthread_mutex_unlock(&g_mutex);
    return default_val;
}

/* ── Public OHOS <deviceinfo.h> C NDK API (31 functions) ─────────────── */

const char *OH_GetDeviceType(void)              { return get_str_field(HOA_DI_DEVICE_TYPE); }
const char *OH_GetManufacture(void)             { return get_str_field(HOA_DI_MANUFACTURE); }
const char *OH_GetBrand(void)                   { return get_str_field(HOA_DI_BRAND); }
const char *OH_GetMarketName(void)              { return get_str_field(HOA_DI_MARKET_NAME); }
const char *OH_GetProductSeries(void)           { return get_str_field(HOA_DI_PRODUCT_SERIES); }
const char *OH_GetProductModel(void)            { return get_str_field(HOA_DI_PRODUCT_MODEL); }
const char *OH_GetSoftwareModel(void)           { return get_str_field(HOA_DI_SOFTWARE_MODEL); }
const char *OH_GetHardwareModel(void)           { return get_str_field(HOA_DI_HARDWARE_MODEL); }
const char *OH_GetBootloaderVersion(void)       { return get_str_field(HOA_DI_BOOTLOADER_VERSION); }
const char *OH_GetAbiList(void)                 { return get_str_field(HOA_DI_ABI_LIST); }
const char *OH_GetSecurityPatchTag(void)        { return get_str_field(HOA_DI_SECURITY_PATCH_TAG); }
const char *OH_GetDisplayVersion(void)          { return get_str_field(HOA_DI_DISPLAY_VERSION); }
const char *OH_GetIncrementalVersion(void)      { return get_str_field(HOA_DI_INCREMENTAL_VERSION); }
const char *OH_GetOsReleaseType(void)           { return get_str_field(HOA_DI_OS_RELEASE_TYPE); }
const char *OH_GetOSFullName(void)              { return get_str_field(HOA_DI_OS_FULL_NAME); }
const char *OH_GetVersionId(void)               { return get_str_field(HOA_DI_VERSION_ID); }
const char *OH_GetBuildType(void)               { return get_str_field(HOA_DI_BUILD_TYPE); }
const char *OH_GetBuildUser(void)               { return get_str_field(HOA_DI_BUILD_USER); }
const char *OH_GetBuildHost(void)               { return get_str_field(HOA_DI_BUILD_HOST); }
const char *OH_GetBuildTime(void)               { return get_str_field(HOA_DI_BUILD_TIME); }
const char *OH_GetBuildRootHash(void)           { return get_str_field(HOA_DI_BUILD_ROOT_HASH); }
const char *OH_GetDistributionOSName(void)      { return get_str_field(HOA_DI_DISTRIBUTION_OS_NAME); }
const char *OH_GetDistributionOSVersion(void)   { return get_str_field(HOA_DI_DISTRIBUTION_OS_VERSION); }
const char *OH_GetDistributionOSReleaseType(void) { return get_str_field(HOA_DI_DISTRIBUTION_OS_RELEASE_TYPE); }

int OH_GetMajorVersion(void)                  { return get_int_field(HOA_DI_MAJOR_VERSION, 5); }
int OH_GetSeniorVersion(void)                 { return get_int_field(HOA_DI_SENIOR_VERSION, 0); }
int OH_GetFeatureVersion(void)                { return get_int_field(HOA_DI_FEATURE_VERSION, 0); }
int OH_GetBuildVersion(void)                  { return get_int_field(HOA_DI_BUILD_VERSION, 71); }
int OH_GetSdkApiVersion(void)                 { return get_int_field(HOA_DI_SDK_API_VERSION, 12); }
int OH_GetFirstApiVersion(void)               { return get_int_field(HOA_DI_FIRST_API_VERSION, 12); }
int OH_GetDistributionOSApiVersion(void)      { return get_int_field(HOA_DI_DISTRIBUTION_OS_API_VERSION, 50000); }
