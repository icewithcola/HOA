/*
 * vibrator_bridge.c -- OpenHarmony C NDK libohvibrator.z.so implementation.
 *
 * Implements OH_Vibrator_PlayVibration, OH_Vibrator_PlayVibrationCustom, and
 * OH_Vibrator_Cancel, forwarding valid requests to registered platform ops
 * (Android HoaVibratorBridge via vibrator_jni.c, or mock ops in host tests).
 */

#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vibrator/hoa_vibrator_internal.h"

#ifdef __ANDROID__
#include <android/log.h>
#define VLOGI(...) __android_log_print(ANDROID_LOG_INFO, "HOA.VibratorNdk", __VA_ARGS__)
#define VLOGW(...) __android_log_print(ANDROID_LOG_WARN, "HOA.VibratorNdk", __VA_ARGS__)
#define VLOGE(...) __android_log_print(ANDROID_LOG_ERROR, "HOA.VibratorNdk", __VA_ARGS__)
#else
#define VLOGI(...) ((void)0)
#define VLOGW(...) ((void)0)
#define VLOGE(...) ((void)0)
#endif

#define HOA_VIBRATOR_SUCCESS           0
#define HOA_VIBRATOR_MAX_DURATION_MS   1800000
#define HOA_VIBRATOR_MAX_CUSTOM_BYTES  262144L

#if defined(__STDC_VERSION__) && __STDC_VERSION__ >= 201112L
_Static_assert(sizeof(Vibrator_Usage) == 4, "Vibrator_Usage must be 4 bytes");
_Static_assert(sizeof(Vibrator_Attribute) == 8, "Vibrator_Attribute must be 8 bytes");
_Static_assert(sizeof(Vibrator_FileDescription) == 24, "Vibrator_FileDescription must be 24 bytes");
#endif

static pthread_mutex_t g_ops_lock = PTHREAD_MUTEX_INITIALIZER;
static HoaVibratorPlatformOps g_ops = {0};

void hoa_vibrator_set_platform_ops(const HoaVibratorPlatformOps *ops)
{
    pthread_mutex_lock(&g_ops_lock);
    if (ops != NULL) {
        g_ops = *ops;
    } else {
        memset(&g_ops, 0, sizeof(g_ops));
    }
    pthread_mutex_unlock(&g_ops_lock);
}

static void get_ops(HoaVibratorPlatformOps *out)
{
    pthread_mutex_lock(&g_ops_lock);
    *out = g_ops;
    pthread_mutex_unlock(&g_ops_lock);
}

static int is_valid_usage(Vibrator_Usage usage)
{
    return (int32_t)usage >= (int32_t)VIBRATOR_USAGE_UNKNOWN &&
           (int32_t)usage < (int32_t)VIBRATOR_USAGE_MAX;
}

int32_t OH_Vibrator_PlayVibration(int32_t duration, Vibrator_Attribute attribute)
{
    if (duration <= 0 || duration > HOA_VIBRATOR_MAX_DURATION_MS || !is_valid_usage(attribute.usage)) {
        VLOGW("PlayVibration invalid param: duration=%d usage=%d", duration, (int)attribute.usage);
        return PARAMETER_ERROR;
    }

    HoaVibratorPlatformOps ops;
    get_ops(&ops);
    if (ops.play_vibration == NULL) {
        VLOGI("PlayVibration (no platform ops): duration=%d usage=%d", duration, (int)attribute.usage);
        return HOA_VIBRATOR_SUCCESS;
    }
    return ops.play_vibration(duration, attribute.vibratorId, (int32_t)attribute.usage);
}

int32_t OH_Vibrator_PlayVibrationCustom(
    Vibrator_FileDescription fileDescription,
    Vibrator_Attribute vibrateAttribute)
{
    if (fileDescription.fd < 0 ||
        fileDescription.offset < 0 ||
        fileDescription.length <= 0 ||
        fileDescription.length > HOA_VIBRATOR_MAX_CUSTOM_BYTES ||
        !is_valid_usage(vibrateAttribute.usage)) {
        VLOGW("PlayVibrationCustom invalid param: fd=%d offset=%lld length=%lld usage=%d",
              fileDescription.fd,
              (long long)fileDescription.offset,
              (long long)fileDescription.length,
              (int)vibrateAttribute.usage);
        return PARAMETER_ERROR;
    }

    size_t target_len = (size_t)fileDescription.length;
    char *buf = (char *)malloc(target_len + 1u);
    if (buf == NULL) {
        return DEVICE_OPERATION_FAILED;
    }

    size_t total_read = 0;
    while (total_read < target_len) {
        ssize_t n = pread(
            fileDescription.fd,
            buf + total_read,
            target_len - total_read,
            (off_t)(fileDescription.offset + (int64_t)total_read));
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            VLOGE("PlayVibrationCustom pread failed: errno=%d", errno);
            free(buf);
            return DEVICE_OPERATION_FAILED;
        }
        if (n == 0) {
            break;
        }
        total_read += (size_t)n;
    }

    if (total_read == 0) {
        free(buf);
        return PARAMETER_ERROR;
    }
    buf[total_read] = '\0';

    HoaVibratorPlatformOps ops;
    get_ops(&ops);
    int32_t ret = HOA_VIBRATOR_SUCCESS;
    if (ops.play_vibration_custom != NULL) {
        ret = ops.play_vibration_custom(
            buf,
            total_read,
            vibrateAttribute.vibratorId,
            (int32_t)vibrateAttribute.usage);
    }
    free(buf);
    return ret;
}

int32_t OH_Vibrator_Cancel(void)
{
    HoaVibratorPlatformOps ops;
    get_ops(&ops);
    if (ops.cancel == NULL) {
        return HOA_VIBRATOR_SUCCESS;
    }
    return ops.cancel();
}
