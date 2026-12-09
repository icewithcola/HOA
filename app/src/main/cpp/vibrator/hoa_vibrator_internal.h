/*
 * hoa_vibrator_internal.h -- Internal platform ops interface between
 * vibrator_bridge.c (libohvibrator.z.so), vibrator_jni.c, and host tests.
 */

#ifndef HOA_VIBRATOR_INTERNAL_H
#define HOA_VIBRATOR_INTERNAL_H

#include <stddef.h>
#include <stdint.h>
#include "vibrator.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int32_t (*play_vibration)(int32_t duration_ms, int32_t vibrator_id, int32_t usage);
    int32_t (*play_vibration_custom)(const char *json_buf, size_t json_len, int32_t vibrator_id, int32_t usage);
    int32_t (*cancel)(void);
} HoaVibratorPlatformOps;

void hoa_vibrator_set_platform_ops(const HoaVibratorPlatformOps *ops);

#ifdef __cplusplus
}
#endif

#endif /* HOA_VIBRATOR_INTERNAL_H */
