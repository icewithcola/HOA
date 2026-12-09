#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "vibrator/hoa_vibrator_internal.h"

static int g_play_calls = 0;
static int32_t g_last_duration = 0;
static int32_t g_last_vibrator_id = 0;
static int32_t g_last_usage = 0;

static int g_custom_calls = 0;
static char g_last_custom_buf[256];
static size_t g_last_custom_len = 0;
static int32_t g_last_custom_usage = 0;

static int g_cancel_calls = 0;

static int32_t mock_play(int32_t duration_ms, int32_t vibrator_id, int32_t usage)
{
    g_play_calls++;
    g_last_duration = duration_ms;
    g_last_vibrator_id = vibrator_id;
    g_last_usage = usage;
    return 0;
}

static int32_t mock_play_custom(
    const char *json_buf, size_t json_len, int32_t vibrator_id, int32_t usage)
{
    g_custom_calls++;
    g_last_custom_len = json_len < sizeof(g_last_custom_buf) - 1
        ? json_len
        : sizeof(g_last_custom_buf) - 1;
    memcpy(g_last_custom_buf, json_buf, g_last_custom_len);
    g_last_custom_buf[g_last_custom_len] = '\0';
    g_last_vibrator_id = vibrator_id;
    g_last_custom_usage = usage;
    return 0;
}

static int32_t mock_cancel(void)
{
    g_cancel_calls++;
    return 0;
}

static void test_play_and_cancel(void)
{
    HoaVibratorPlatformOps ops = {
        .play_vibration = mock_play,
        .play_vibration_custom = mock_play_custom,
        .cancel = mock_cancel,
    };
    hoa_vibrator_set_platform_ops(&ops);

    Vibrator_Attribute attr = { .vibratorId = -1, .usage = VIBRATOR_USAGE_TOUCH };
    assert(OH_Vibrator_PlayVibration(150, attr) == 0);
    assert(g_play_calls == 1);
    assert(g_last_duration == 150);
    assert(g_last_vibrator_id == -1);
    assert(g_last_usage == VIBRATOR_USAGE_TOUCH);

    // Invalid duration / usage must return PARAMETER_ERROR (401)
    assert(OH_Vibrator_PlayVibration(0, attr) == PARAMETER_ERROR);
    assert(OH_Vibrator_PlayVibration(-10, attr) == PARAMETER_ERROR);
    assert(OH_Vibrator_PlayVibration(1800001, attr) == PARAMETER_ERROR);
    Vibrator_Attribute bad_usage = { .vibratorId = 0, .usage = VIBRATOR_USAGE_MAX };
    assert(OH_Vibrator_PlayVibration(100, bad_usage) == PARAMETER_ERROR);
    assert(g_play_calls == 1);

    assert(OH_Vibrator_Cancel() == 0);
    assert(g_cancel_calls == 1);
    printf("[PASS] test_play_and_cancel\n");
}

static void test_play_custom_with_offset(void)
{
    char tmpl[] = "/tmp/hoa_vib_test_XXXXXX";
    int fd = mkstemp(tmpl);
    assert(fd >= 0);

    const char *prefix = "PADDING_BYTES_";
    const char *payload = "{\"Channels\":[{\"Pattern\":[{\"Event\":{\"Type\":\"transient\",\"RelativeTime\":0,\"Duration\":25,\"Parameters\":{\"Intensity\":80}}}]}]}";
    assert(write(fd, prefix, strlen(prefix)) == (ssize_t)strlen(prefix));
    assert(write(fd, payload, strlen(payload)) == (ssize_t)strlen(payload));

    Vibrator_FileDescription fdesc = {
        .fd = fd,
        .offset = (int64_t)strlen(prefix),
        .length = (int64_t)strlen(payload),
    };
    Vibrator_Attribute attr = { .vibratorId = 0, .usage = VIBRATOR_USAGE_NOTIFICATION };
    assert(OH_Vibrator_PlayVibrationCustom(fdesc, attr) == 0);
    assert(g_custom_calls == 1);
    assert(g_last_custom_len == strlen(payload));
    assert(strcmp(g_last_custom_buf, payload) == 0);
    assert(g_last_custom_usage == VIBRATOR_USAGE_NOTIFICATION);

    Vibrator_FileDescription bad_fd = { .fd = -1, .offset = 0, .length = 10 };
    assert(OH_Vibrator_PlayVibrationCustom(bad_fd, attr) == PARAMETER_ERROR);
    Vibrator_FileDescription bad_len = { .fd = fd, .offset = 0, .length = 0 };
    assert(OH_Vibrator_PlayVibrationCustom(bad_len, attr) == PARAMETER_ERROR);

    close(fd);
    unlink(tmpl);
    printf("[PASS] test_play_custom_with_offset\n");
}

int main(void)
{
    test_play_and_cancel();
    test_play_custom_with_offset();
    printf("All vibrator host C tests passed!\n");
    return 0;
}
