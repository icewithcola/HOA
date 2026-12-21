/*
 * hoa_ext_state.h -- read-only view of the DeviceInfo control SHM for
 * @ohos NAPI shims (net.connection, bundle.bundleManager, identifier.oaid...).
 *
 * The main-process DeviceInfoControlServer writes overrides set by
 * `deviceinfo_ctl.py` into `filesDir/hoa_deviceinfo_state.shm`; HAP worker
 * processes mmap the same file.  This header is the tiny pread()-based reader
 * (no mmap needed, no mutex, a few hundred bytes per lookup) used by the NAPI
 * stubs so any override applies to the *next* JS call with no restart.
 *
 * Layout comes from hoa_deviceinfo_internal.h (seqlock per-slot).
 */
#ifndef HOA_EXT_STATE_H
#define HOA_EXT_STATE_H

#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "hoa_deviceinfo_internal.h"

#define HOA_EXT_SHM_DEFAULT_PATH "/data/user/0/app.hackeris.hoa/files/hoa_deviceinfo_state.shm"

/* Returns 1 and copies the override when the slot is overridden, else 0. */
static inline int hoa_ext_state_get_str(uint32_t field_id, char *out, size_t out_sz)
{
    if (!out || out_sz == 0) return 0;
    const char *env = getenv("HOA_DEVICEINFO_SHM_PATH");
    const char *path = (env && env[0]) ? env : HOA_EXT_SHM_DEFAULT_PATH;

    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;

    HoaDeviceInfoShmHeader hdr;
    if (pread(fd, &hdr, sizeof(hdr), 0) != (ssize_t)sizeof(hdr) ||
        hdr.magic != HOA_DEVICEINFO_SHM_MAGIC ||
        hdr.version != HOA_DEVICEINFO_SHM_VERSION ||
        field_id >= hdr.slot_count) {
        close(fd);
        return 0;
    }

    off_t off = (off_t)HOA_DEVICEINFO_SHM_HEADER_SIZE +
                (off_t)field_id * (off_t)HOA_DEVICEINFO_SHM_SLOT_SIZE;
    HoaDeviceInfoShmSlot slot;
    int ok = 0;
    for (int attempt = 0; attempt < 8 && !ok; attempt++) {
        if (pread(fd, &slot, sizeof(slot), off) != (ssize_t)sizeof(slot)) break;
        if ((slot.seq & 1u) != 0u) continue;
        if (slot.field_id != field_id) break;
        if (slot.overridden != 1) break;
        if (slot.value_type != HOA_DEVICEINFO_VAL_STRING) break;
        if (out_sz == 0) break;
        {
            size_t copy = out_sz < HOA_DEVICEINFO_STR_MAX ? out_sz : HOA_DEVICEINFO_STR_MAX;
            memcpy(out, slot.str_value, copy - 1);
            out[copy - 1] = '\0';
        }
        ok = 1;
    }
    close(fd);
    return ok;
}

/* Returns 1 and writes *out when overridden, else 0. */
static inline int hoa_ext_state_get_int(uint32_t field_id, int32_t *out)
{
    if (!out) return 0;
    const char *env = getenv("HOA_DEVICEINFO_SHM_PATH");
    const char *path = (env && env[0]) ? env : HOA_EXT_SHM_DEFAULT_PATH;

    int fd = open(path, O_RDONLY);
    if (fd < 0) return 0;

    HoaDeviceInfoShmHeader hdr;
    if (pread(fd, &hdr, sizeof(hdr), 0) != (ssize_t)sizeof(hdr) ||
        hdr.magic != HOA_DEVICEINFO_SHM_MAGIC ||
        hdr.version != HOA_DEVICEINFO_SHM_VERSION ||
        field_id >= hdr.slot_count) {
        close(fd);
        return 0;
    }

    off_t off = (off_t)HOA_DEVICEINFO_SHM_HEADER_SIZE +
                (off_t)field_id * (off_t)HOA_DEVICEINFO_SHM_SLOT_SIZE;
    HoaDeviceInfoShmSlot slot;
    int ok = 0;
    for (int attempt = 0; attempt < 8 && !ok; attempt++) {
        if (pread(fd, &slot, sizeof(slot), off) != (ssize_t)sizeof(slot)) break;
        if ((slot.seq & 1u) != 0u) continue;
        if (slot.field_id != field_id) break;
        if (slot.overridden != 1) break;
        if (slot.value_type != HOA_DEVICEINFO_VAL_INT32) break;
        *out = slot.int_value;
        ok = 1;
    }
    close(fd);
    return ok;
}

/*
 * Deterministic synthetic defaults for the identity extension fields.  Used when
 * the SHM slot is not overridden (or the SHM file does not exist yet), so HAPs
 * that require a non-empty OAID/AAID see a stable fake value out of the box.
 * The HOA control surface can still override / reset them at runtime.
 */
#define HOA_EXT_DEFAULT_OAID  "0d000721-1145-1400-8000-000000114514"
#define HOA_EXT_DEFAULT_AAID  "114514"
/* Synthetic signing identity for HAPs that require a non-empty appId /
 * appIdentifier / fingerprint (Qimei36, Bugly).  Configurable via DeviceInfo on the Ktor control server (port 8711). */
#define HOA_EXT_DEFAULT_BUNDLE_APP_ID        "AB:CD:EF:01:23:45:67:89"
#define HOA_EXT_DEFAULT_BUNDLE_FINGERPRINT   "ab:cd:ef:01:23:45:67:89"
#define HOA_EXT_DEFAULT_BUNDLE_APP_IDENTIFIER "114514"

/* Static default for a string field, or NULL when the field has no default. */
static inline const char *hoa_ext_state_default_str(uint32_t field_id)
{
    switch (field_id) {
        case HOA_DI_OAID: return HOA_EXT_DEFAULT_OAID;
        case HOA_DI_AAID: return HOA_EXT_DEFAULT_AAID;
        case HOA_DI_BUNDLE_APP_ID: return HOA_EXT_DEFAULT_BUNDLE_APP_ID;
        case HOA_DI_BUNDLE_FINGERPRINT: return HOA_EXT_DEFAULT_BUNDLE_FINGERPRINT;
        case HOA_DI_BUNDLE_APP_IDENTIFIER: return HOA_EXT_DEFAULT_BUNDLE_APP_IDENTIFIER;
        default: return NULL;
    }
}

/* Default for an int field, or -1 when the field has no default. */
static inline int32_t hoa_ext_state_default_int(uint32_t field_id, int32_t *has_default)
{
    (void)field_id;
    if (has_default) *has_default = 0;
    return 0;
}

/* Reads the SHM override, else copies the synthetic default (if any). */
static inline int hoa_ext_state_get_str_or_default(uint32_t field_id, char *out, size_t out_sz)
{
    if (hoa_ext_state_get_str(field_id, out, out_sz)) {
        if (out[0] != '\0') return 1;
    }
    const char *def = hoa_ext_state_default_str(field_id);
    if (!def || !out || out_sz == 0) return 0;
    snprintf(out, out_sz, "%s", def);
    return 1;
}

#endif /* HOA_EXT_STATE_H */
