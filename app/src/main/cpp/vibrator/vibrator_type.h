/*
 * vibrator_type.h -- OpenHarmony Vibrator NDK types (C11/C++ ABI-compatible).
 */

#ifndef HOA_VIBRATOR_TYPE_H
#define HOA_VIBRATOR_TYPE_H

#ifdef __cplusplus
#include <cstdint>
#else
#include <stdint.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef enum Vibrator_ErrorCode {
    PERMISSION_DENIED = 201,
    PARAMETER_ERROR = 401,
    UNSUPPORTED = 801,
    DEVICE_OPERATION_FAILED = 14600101,
} Vibrator_ErrorCode;

typedef enum Vibrator_Usage {
    VIBRATOR_USAGE_UNKNOWN = 0,
    VIBRATOR_USAGE_ALARM = 1,
    VIBRATOR_USAGE_RING = 2,
    VIBRATOR_USAGE_NOTIFICATION = 3,
    VIBRATOR_USAGE_COMMUNICATION = 4,
    VIBRATOR_USAGE_TOUCH = 5,
    VIBRATOR_USAGE_MEDIA = 6,
    VIBRATOR_USAGE_PHYSICAL_FEEDBACK = 7,
    VIBRATOR_USAGE_SIMULATED_REALITY = 8,
    VIBRATOR_USAGE_MAX = 9,
} Vibrator_Usage;

typedef struct Vibrator_Attribute {
    int32_t vibratorId;
    Vibrator_Usage usage;
} Vibrator_Attribute;

typedef struct Vibrator_FileDescription {
    int32_t fd;
    int64_t offset;
    int64_t length;
} Vibrator_FileDescription;

#ifdef __cplusplus
}
#endif

#endif /* HOA_VIBRATOR_TYPE_H */
