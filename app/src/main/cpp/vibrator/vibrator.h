/*
 * vibrator.h -- OpenHarmony Vibrator NDK public API (libohvibrator.z.so).
 */

#ifndef HOA_VIBRATOR_H
#define HOA_VIBRATOR_H

#include "vibrator_type.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t OH_Vibrator_PlayVibration(int32_t duration, Vibrator_Attribute attribute);

int32_t OH_Vibrator_PlayVibrationCustom(Vibrator_FileDescription fileDescription,
    Vibrator_Attribute vibrateAttribute);

int32_t OH_Vibrator_Cancel(void);

#ifdef __cplusplus
}
#endif

#endif /* HOA_VIBRATOR_H */
