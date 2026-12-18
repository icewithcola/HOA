/*
 * hoa_ext_state.h -- read-only view of the 8713 DeviceInfo control SHM for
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

#endif /* HOA_EXT_STATE_H */
