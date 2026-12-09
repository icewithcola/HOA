#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "ohaudio/ohaudio_types.h"

static void sleep_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

/* ── Test 1: Builder validation & defaults ─────────────────────────────── */

static void test_builder_validation_and_defaults(void)
{
    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(NULL, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioStreamBuilder_Create(&b, (OH_AudioStream_Type)99) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioStreamBuilder_Destroy(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);

    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(b != NULL);

    assert(OH_AudioStreamBuilder_SetSamplingRate(b, 0) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioStreamBuilder_SetSamplingRate(b, 48000) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetChannelCount(b, 0) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioStreamBuilder_SetChannelCount(b, 2) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSampleFormat(b, (OH_AudioStream_SampleFormat)99) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioStreamBuilder_SetSampleFormat(b, AUDIOSTREAM_SAMPLE_S16LE) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetFrameSizeInCallback(b, 0) == AUDIOSTREAM_ERROR_INVALID_PARAM);

    /* Reject capturer generation from renderer builder */
    OH_AudioCapturer *cap = NULL;
    assert(OH_AudioStreamBuilder_GenerateCapturer(b, &cap) == AUDIOSTREAM_ERROR_INVALID_PARAM);

    /* Non-RAW encoding rejected on generate */
    assert(OH_AudioStreamBuilder_SetEncodingType(b, AUDIOSTREAM_ENCODING_TYPE_AUDIOVIVID) == AUDIOSTREAM_SUCCESS);
    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT);
    assert(r == NULL);

    /* Reset back to RAW and verify defaults */
    OH_AudioStreamBuilder *def_b = NULL;
    assert(OH_AudioStreamBuilder_Create(&def_b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_GenerateRenderer(def_b, &r) == AUDIOSTREAM_SUCCESS);
    assert(r != NULL);

    int32_t rate = 0, ch = 0, cb_frames = 0;
    OH_AudioStream_SampleFormat fmt = AUDIOSTREAM_SAMPLE_U8;
    OH_AudioStream_EncodingType enc = AUDIOSTREAM_ENCODING_TYPE_E_AC3;
    OH_AudioStream_LatencyMode lat = AUDIOSTREAM_LATENCY_MODE_FAST;
    OH_AudioStream_Usage usage = AUDIOSTREAM_USAGE_GAME;
    OH_AudioChannelLayout layout = CH_LAYOUT_UNKNOWN;
    OH_AudioStream_PrivacyType priv = AUDIO_STREAM_PRIVACY_TYPE_PRIVATE;
    uint32_t sid = 0;

    assert(OH_AudioRenderer_GetSamplingRate(r, &rate) == AUDIOSTREAM_SUCCESS && rate == 48000);
    assert(OH_AudioRenderer_GetChannelCount(r, &ch) == AUDIOSTREAM_SUCCESS && ch == 2);
    assert(OH_AudioRenderer_GetSampleFormat(r, &fmt) == AUDIOSTREAM_SUCCESS && fmt == AUDIOSTREAM_SAMPLE_S16LE);
    assert(OH_AudioRenderer_GetEncodingType(r, &enc) == AUDIOSTREAM_SUCCESS && enc == AUDIOSTREAM_ENCODING_TYPE_RAW);
    assert(OH_AudioRenderer_GetLatencyMode(r, &lat) == AUDIOSTREAM_SUCCESS && lat == AUDIOSTREAM_LATENCY_MODE_NORMAL);
    assert(OH_AudioRenderer_GetRendererInfo(r, &usage) == AUDIOSTREAM_SUCCESS && usage == AUDIOSTREAM_USAGE_UNKNOWN);
    assert(OH_AudioRenderer_GetChannelLayout(r, &layout) == AUDIOSTREAM_SUCCESS && layout == CH_LAYOUT_STEREO);
    assert(OH_AudioRenderer_GetRendererPrivacy(r, &priv) == AUDIOSTREAM_SUCCESS && priv == AUDIO_STREAM_PRIVACY_TYPE_PUBLIC);
    assert(OH_AudioRenderer_GetFrameSizeInCallback(r, &cb_frames) == AUDIOSTREAM_SUCCESS && cb_frames > 0);
    assert(OH_AudioRenderer_GetStreamId(r, &sid) == AUDIOSTREAM_SUCCESS && sid > 0);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(def_b) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_builder_validation_and_defaults\n");
}

/* ── Test 2: Renderer lifecycle & invalid transitions ──────────────────── */

static void test_renderer_lifecycle(void)
{
    OH_AudioStreamBuilder *b = NULL;
    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);

    OH_AudioStream_State st = AUDIOSTREAM_STATE_INVALID;
    assert(OH_AudioRenderer_GetCurrentState(r, &st) == AUDIOSTREAM_SUCCESS && st == AUDIOSTREAM_STATE_PREPARED);

    /* Pause/Stop invalid in PREPARED */
    assert(OH_AudioRenderer_Pause(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);
    assert(OH_AudioRenderer_Stop(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    /* PREPARED -> RUNNING */
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetCurrentState(r, &st) == AUDIOSTREAM_SUCCESS && st == AUDIOSTREAM_STATE_RUNNING);
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);
    assert(OH_AudioRenderer_Flush(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    /* RUNNING -> PAUSED */
    assert(OH_AudioRenderer_Pause(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetCurrentState(r, &st) == AUDIOSTREAM_SUCCESS && st == AUDIOSTREAM_STATE_PAUSED);
    assert(OH_AudioRenderer_Pause(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    /* PAUSED -> RUNNING -> STOPPED */
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Stop(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetCurrentState(r, &st) == AUDIOSTREAM_SUCCESS && st == AUDIOSTREAM_STATE_STOPPED);
    assert(OH_AudioRenderer_Stop(r) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    /* GetAudioTimestampInfo illegal in STOPPED */
    int64_t fpos = 0, ts = 0;
    assert(OH_AudioRenderer_GetAudioTimestampInfo(r, &fpos, &ts) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    /* STOPPED -> RUNNING */
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);

    /* Null checks */
    assert(OH_AudioRenderer_Start(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_Pause(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_Stop(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_Flush(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_Release(NULL) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    printf("PASS: test_renderer_lifecycle\n");
}

/* ── Test 3: Legacy OnWriteData + timestamps + mark position ───────────── */

typedef struct {
    atomic_int cb_count;
    atomic_int last_len;
    atomic_int mark_count;
    atomic_uint mark_pos;
} LegacyCtx;

static int32_t on_legacy_write(OH_AudioRenderer *renderer, void *userData, void *buffer, int32_t length)
{
    (void)renderer;
    LegacyCtx *ctx = (LegacyCtx *)userData;
    memset(buffer, 0x11, (size_t)length);
    atomic_store(&ctx->last_len, length);
    atomic_fetch_add(&ctx->cb_count, 1);
    return 0;
}

static void on_mark_reached(OH_AudioRenderer *renderer, uint32_t samplePos, void *userData)
{
    (void)renderer;
    LegacyCtx *ctx = (LegacyCtx *)userData;
    atomic_store(&ctx->mark_pos, samplePos);
    atomic_fetch_add(&ctx->mark_count, 1);
}

static void test_legacy_callback_timestamps_and_mark(void)
{
    LegacyCtx ctx;
    atomic_init(&ctx.cb_count, 0);
    atomic_init(&ctx.last_len, 0);
    atomic_init(&ctx.mark_count, 0);
    atomic_init(&ctx.mark_pos, 0);

    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSamplingRate(b, 48000) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetChannelCount(b, 2) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSampleFormat(b, AUDIOSTREAM_SAMPLE_S16LE) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer_Callbacks cbs = {0};
    cbs.OH_AudioRenderer_OnWriteData = on_legacy_write;
    assert(OH_AudioStreamBuilder_SetRendererCallback(b, cbs, &ctx) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_SetMarkPosition(r, 480, on_mark_reached, &ctx) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);

    for (int i = 0; i < 60 && (atomic_load(&ctx.cb_count) < 3 || atomic_load(&ctx.mark_count) < 1); i++) {
        sleep_ms(10);
    }

    assert(atomic_load(&ctx.cb_count) >= 3);
    assert(atomic_load(&ctx.mark_count) == 1);
    assert(atomic_load(&ctx.mark_pos) == 480);

    int64_t written = 0, pos1 = 0, ts1 = 0, pos2 = 0, ts2 = 0;
    assert(OH_AudioRenderer_GetFramesWritten(r, &written) == AUDIOSTREAM_SUCCESS);
    assert(written >= 480);
    assert(OH_AudioRenderer_GetTimestamp(r, CLOCK_MONOTONIC, &pos1, &ts1) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetAudioTimestampInfo(r, &pos2, &ts2) == AUDIOSTREAM_SUCCESS);
    assert(pos1 > 0 && ts1 > 0);
    assert(pos2 == pos1 && ts2 == ts1);

    assert(OH_AudioRenderer_Pause(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Flush(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetTimestamp(r, CLOCK_MONOTONIC, &pos1, &ts1) == AUDIOSTREAM_SUCCESS);
    assert(pos1 == 0);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_legacy_callback_timestamps_and_mark\n");
}

/* ── Test 4: API 12 OnWriteDataCallback VALID vs INVALID ─────────────── */

typedef struct {
    atomic_int count;
    atomic_int return_invalid;
} Api12Ctx;

static OH_AudioData_Callback_Result on_write_api12(
    OH_AudioRenderer *renderer, void *userData, void *audioData, int32_t audioDataSize)
{
    (void)renderer;
    Api12Ctx *ctx = (Api12Ctx *)userData;
    int n = atomic_fetch_add(&ctx->count, 1);
    if (atomic_load(&ctx->return_invalid) && (n % 2 == 0)) {
        return AUDIO_DATA_CALLBACK_RESULT_INVALID;
    }
    memset(audioData, 0x22, (size_t)audioDataSize);
    return AUDIO_DATA_CALLBACK_RESULT_VALID;
}

static void test_api12_write_data_callback(void)
{
    Api12Ctx ctx;
    atomic_init(&ctx.count, 0);
    atomic_init(&ctx.return_invalid, 1);

    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetRendererWriteDataCallback(b, on_write_api12, &ctx) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);

    for (int i = 0; i < 60 && atomic_load(&ctx.count) < 4; i++) {
        sleep_ms(10);
    }
    assert(atomic_load(&ctx.count) >= 4);

    uint32_t underflows = 0;
    assert(OH_AudioRenderer_GetUnderflowCount(r, &underflows) == AUDIOSTREAM_SUCCESS);
    assert(underflows >= 1);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_api12_write_data_callback\n");
}

/* ── Test 5: API 20 OnWriteDataCallbackAdvanced ────────────────────────── */

typedef struct {
    atomic_int count;
} AdvCtx;

static int32_t on_write_advanced(
    OH_AudioRenderer *renderer, void *userData, void *audioData, int32_t audioDataSize)
{
    (void)renderer;
    AdvCtx *ctx = (AdvCtx *)userData;
    int n = atomic_fetch_add(&ctx->count, 1);
    if (n == 0) {
        return 0; /* triggers underflow increment */
    }
    int32_t half = (audioDataSize / 2) & ~3;
    memset(audioData, 0x33, (size_t)half);
    return half;
}

static void test_api20_advanced_callback(void)
{
    AdvCtx ctx;
    atomic_init(&ctx.count, 0);

    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetRendererWriteDataCallbackAdvanced(b, on_write_advanced, &ctx) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);

    for (int i = 0; i < 60 && atomic_load(&ctx.count) < 4; i++) {
        sleep_ms(10);
    }
    assert(atomic_load(&ctx.count) >= 4);

    uint32_t underflows = 0;
    assert(OH_AudioRenderer_GetUnderflowCount(r, &underflows) == AUDIOSTREAM_SUCCESS);
    assert(underflows >= 1);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_api20_advanced_callback\n");
}

/* ── Test 6: Custom FrameSizeInCallback exact byte length ──────────────── */

typedef struct {
    atomic_int calls;
    atomic_int bad_len;
    int32_t expected_bytes;
} FrameSizeCtx;

static OH_AudioData_Callback_Result on_exact_size_write(
    OH_AudioRenderer *renderer, void *userData, void *audioData, int32_t audioDataSize)
{
    (void)renderer;
    (void)audioData;
    FrameSizeCtx *ctx = (FrameSizeCtx *)userData;
    if (audioDataSize != ctx->expected_bytes) {
        atomic_store(&ctx->bad_len, audioDataSize);
    }
    atomic_fetch_add(&ctx->calls, 1);
    return AUDIO_DATA_CALLBACK_RESULT_VALID;
}

static void test_custom_frame_size_in_callback(void)
{
    FrameSizeCtx ctx;
    atomic_init(&ctx.calls, 0);
    atomic_init(&ctx.bad_len, 0);
    ctx.expected_bytes = 320 * 2 * 2; /* 320 frames * stereo * S16LE */

    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSamplingRate(b, 48000) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetChannelCount(b, 2) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSampleFormat(b, AUDIOSTREAM_SAMPLE_S16LE) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetFrameSizeInCallback(b, 320) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetRendererWriteDataCallback(b, on_exact_size_write, &ctx) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);

    int32_t got_frames = 0;
    assert(OH_AudioRenderer_GetFrameSizeInCallback(r, &got_frames) == AUDIOSTREAM_SUCCESS && got_frames == 320);
    assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);

    for (int i = 0; i < 60 && atomic_load(&ctx.calls) < 4; i++) {
        sleep_ms(10);
    }
    assert(atomic_load(&ctx.calls) >= 4);
    assert(atomic_load(&ctx.bad_len) == 0);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_custom_frame_size_in_callback\n");
}

/* ── Test 7: All 5 PCM sample formats ──────────────────────────────────── */

static void test_all_sample_formats(void)
{
    const OH_AudioStream_SampleFormat fmts[5] = {
        AUDIOSTREAM_SAMPLE_U8,
        AUDIOSTREAM_SAMPLE_S16LE,
        AUDIOSTREAM_SAMPLE_S24LE,
        AUDIOSTREAM_SAMPLE_S32LE,
        AUDIOSTREAM_SAMPLE_F32LE
    };
    const int32_t sample_bytes[5] = { 1, 2, 3, 4, 4 };

    for (int i = 0; i < 5; i++) {
        FrameSizeCtx ctx;
        atomic_init(&ctx.calls, 0);
        atomic_init(&ctx.bad_len, 0);
        ctx.expected_bytes = 256 * 2 * sample_bytes[i];

        OH_AudioStreamBuilder *b = NULL;
        assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
        assert(OH_AudioStreamBuilder_SetSampleFormat(b, fmts[i]) == AUDIOSTREAM_SUCCESS);
        assert(OH_AudioStreamBuilder_SetFrameSizeInCallback(b, 256) == AUDIOSTREAM_SUCCESS);
        assert(OH_AudioStreamBuilder_SetRendererWriteDataCallback(b, on_exact_size_write, &ctx) == AUDIOSTREAM_SUCCESS);

        OH_AudioRenderer *r = NULL;
        assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);
        assert(OH_AudioRenderer_Start(r) == AUDIOSTREAM_SUCCESS);

        for (int k = 0; k < 50 && atomic_load(&ctx.calls) < 2; k++) {
            sleep_ms(10);
        }
        assert(atomic_load(&ctx.calls) >= 2);
        assert(atomic_load(&ctx.bad_len) == 0);

        assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
        assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    }
    printf("PASS: test_all_sample_formats\n");
}

/* ── Test 8: Volume, loudness gain, silent mode, speed, latency ────────── */

static void test_volume_gain_silent_speed(void)
{
    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_RENDERER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetRendererInfo(b, AUDIOSTREAM_USAGE_MUSIC) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetLatencyMode(b, AUDIOSTREAM_LATENCY_MODE_FAST) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetRendererKeepRunning(b, true) == AUDIOSTREAM_SUCCESS);

    OH_AudioRenderer *r = NULL;
    assert(OH_AudioStreamBuilder_GenerateRenderer(b, &r) == AUDIOSTREAM_SUCCESS);

    float vol = 0.0f;
    assert(OH_AudioRenderer_SetVolume(r, 1.5f) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_SetVolume(r, 0.45f) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetVolume(r, &vol) == AUDIOSTREAM_SUCCESS && fabsf(vol - 0.45f) < 1e-5f);
    assert(OH_AudioRenderer_SetVolumeWithRamp(r, 0.8f, 100) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetVolume(r, &vol) == AUDIOSTREAM_SUCCESS && fabsf(vol - 0.8f) < 1e-5f);

    float gain = 0.0f;
    assert(OH_AudioRenderer_SetLoudnessGain(r, 30.0f) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_SetLoudnessGain(r, -6.0f) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetLoudnessGain(r, &gain) == AUDIOSTREAM_SUCCESS && fabsf(gain - (-6.0f)) < 1e-5f);

    bool silent = false;
    assert(OH_AudioRenderer_SetSilentModeAndMixWithOthers(r, true) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetSilentModeAndMixWithOthers(r, &silent) == AUDIOSTREAM_SUCCESS && silent);

    float spd = 0.0f;
    assert(OH_AudioRenderer_SetSpeed(r, 5.0f) == AUDIOSTREAM_ERROR_INVALID_PARAM);
    assert(OH_AudioRenderer_SetSpeed(r, 2.0f) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioRenderer_GetSpeed(r, &spd) == AUDIOSTREAM_SUCCESS && fabsf(spd - 2.0f) < 1e-5f);

    OH_AudioStream_FastStatus fs = AUDIOSTREAM_FASTSTATUS_NORMAL;
    bool kr = false;
    int32_t lat_ms = 0;
    assert(OH_AudioRenderer_GetFastStatus(r, &fs) == AUDIOSTREAM_SUCCESS && fs == AUDIOSTREAM_FASTSTATUS_FAST);
    assert(OH_AudioRenderer_GetKeepRunning(r, &kr) == AUDIOSTREAM_SUCCESS && kr);
    assert(OH_AudioRenderer_GetLatency(r, AUDIOSTREAM_LATENCY_TYPE_ALL, &lat_ms) == AUDIOSTREAM_SUCCESS && lat_ms >= 1);

    assert(OH_AudioRenderer_Release(r) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_volume_gain_silent_speed\n");
}

/* ── Test 9: Capturer lifecycle, callbacks, GetFramesRead, SetMuteHint ─── */

typedef struct {
    atomic_int calls;
    atomic_int last_len;
    atomic_int non_zero_bytes;
} CapCtx;

static void on_capturer_read(
    OH_AudioCapturer *capturer, void *userData, void *audioData, int32_t audioDataSize)
{
    (void)capturer;
    CapCtx *ctx = (CapCtx *)userData;
    atomic_store(&ctx->last_len, audioDataSize);
    const uint8_t *p = (const uint8_t *)audioData;
    int nz = 0;
    for (int32_t i = 0; i < audioDataSize; i++) {
        if (p[i] != 0) {
            nz++;
        }
    }
    atomic_store(&ctx->non_zero_bytes, nz);
    atomic_fetch_add(&ctx->calls, 1);
}

static void test_capturer_lifecycle_and_callbacks(void)
{
    CapCtx ctx;
    atomic_init(&ctx.calls, 0);
    atomic_init(&ctx.last_len, 0);
    atomic_init(&ctx.non_zero_bytes, 0);

    OH_AudioStreamBuilder *b = NULL;
    assert(OH_AudioStreamBuilder_Create(&b, AUDIOSTREAM_TYPE_CAPTURER) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSamplingRate(b, 16000) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetChannelCount(b, 1) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetSampleFormat(b, AUDIOSTREAM_SAMPLE_S16LE) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetFrameSizeInCallback(b, 160) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetCapturerInfo(b, AUDIOSTREAM_SOURCE_TYPE_MIC) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_SetCapturerReadDataCallback(b, on_capturer_read, &ctx) == AUDIOSTREAM_SUCCESS);

    OH_AudioCapturer *c = NULL;
    assert(OH_AudioStreamBuilder_GenerateCapturer(b, &c) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioCapturer_SetMuteHint(c, true) == AUDIOSTREAM_ERROR_ILLEGAL_STATE);

    assert(OH_AudioCapturer_Start(c) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioCapturer_SetMuteHint(c, true) == AUDIOSTREAM_SUCCESS);

    for (int i = 0; i < 60 && atomic_load(&ctx.calls) < 3; i++) {
        sleep_ms(10);
    }
    assert(atomic_load(&ctx.calls) >= 3);
    assert(atomic_load(&ctx.last_len) == 160 * 2);
    assert(atomic_load(&ctx.non_zero_bytes) == 0);

    int64_t frames_read = 0;
    assert(OH_AudioCapturer_GetFramesRead(c, &frames_read) == AUDIOSTREAM_SUCCESS && frames_read > 0);
    assert(OH_AudioCapturer_Stop(c) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioCapturer_Release(c) == AUDIOSTREAM_SUCCESS);
    assert(OH_AudioStreamBuilder_Destroy(b) == AUDIOSTREAM_SUCCESS);
    printf("PASS: test_capturer_lifecycle_and_callbacks\n");
}

/* ── Test 10: Manager / Session / Routing / DeviceDescriptor / Workgroup ─ */

static void test_managers_and_descriptors(void)
{
    OH_AudioManager *am = NULL;
    OH_AudioScene scene = AUDIO_SCENE_RINGING;
    assert(OH_GetAudioManager(&am) == AUDIOCOMMON_RESULT_SUCCESS && am != NULL);
    assert(OH_GetAudioScene(am, &scene) == AUDIOCOMMON_RESULT_SUCCESS && scene == AUDIO_SCENE_DEFAULT);

    OH_AudioSessionManager *sm = NULL;
    OH_AudioSession_Strategy strat = { CONCURRENCY_MIX_WITH_OTHERS };
    assert(OH_AudioManager_GetAudioSessionManager(&sm) == AUDIOCOMMON_RESULT_SUCCESS && sm != NULL);
    assert(!OH_AudioSessionManager_IsAudioSessionActivated(sm));
    assert(OH_AudioSessionManager_ActivateAudioSession(sm, &strat) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioSessionManager_IsAudioSessionActivated(sm));
    assert(OH_AudioSessionManager_DeactivateAudioSession(sm) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(!OH_AudioSessionManager_IsAudioSessionActivated(sm));

    OH_AudioRoutingManager *rm = NULL;
    OH_AudioDeviceDescriptorArray *devs = NULL;
    assert(OH_AudioManager_GetAudioRoutingManager(&rm) == AUDIOCOMMON_RESULT_SUCCESS && rm != NULL);
    assert(OH_AudioRoutingManager_GetDevices(rm, AUDIO_DEVICE_FLAG_ALL, &devs) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(devs != NULL && devs->size == 2);

    OH_AudioDevice_Role role = 0;
    OH_AudioDevice_Type dtype = AUDIO_DEVICE_TYPE_INVALID;
    char *name = NULL;
    uint32_t *rates = NULL, rate_cnt = 0;
    assert(OH_AudioDeviceDescriptor_GetDeviceRole(devs->descriptors[0], &role) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(role == AUDIO_DEVICE_ROLE_OUTPUT);
    assert(OH_AudioDeviceDescriptor_GetDeviceType(devs->descriptors[0], &dtype) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(dtype == AUDIO_DEVICE_TYPE_SPEAKER);
    assert(OH_AudioDeviceDescriptor_GetDeviceName(devs->descriptors[0], &name) == AUDIOCOMMON_RESULT_SUCCESS && name != NULL);
    assert(OH_AudioDeviceDescriptor_GetDeviceSampleRates(devs->descriptors[0], &rates, &rate_cnt) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(rate_cnt > 0 && rates != NULL);
    assert(OH_AudioRoutingManager_ReleaseDevices(rm, devs) == AUDIOCOMMON_RESULT_SUCCESS);

    OH_AudioStreamManager *stm = NULL;
    OH_AudioStreamInfo sinfo = { 48000, CH_LAYOUT_STEREO, AUDIOSTREAM_ENCODING_TYPE_RAW, AUDIOSTREAM_SAMPLE_S16LE };
    assert(OH_AudioManager_GetAudioStreamManager(&stm) == AUDIOCOMMON_RESULT_SUCCESS && stm != NULL);
    assert(OH_AudioStreamManager_IsFastPlaybackSupported(stm, &sinfo, AUDIOSTREAM_USAGE_MUSIC));
    assert(!OH_AudioStreamManager_IsOffloadPlaybackSupported(stm, &sinfo, AUDIOSTREAM_USAGE_MUSIC));

    OH_AudioVolumeManager *vm = NULL;
    int32_t vmin = -1, vmax = -1, vcur = -1;
    assert(OH_AudioManager_GetAudioVolumeManager(&vm) == AUDIOCOMMON_RESULT_SUCCESS && vm != NULL);
    assert(OH_AudioVolumeManager_GetMinVolumeByUsage(vm, AUDIOSTREAM_USAGE_MUSIC, &vmin) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioVolumeManager_GetMaxVolumeByUsage(vm, AUDIOSTREAM_USAGE_MUSIC, &vmax) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioVolumeManager_GetVolumeByUsage(vm, AUDIOSTREAM_USAGE_MUSIC, &vcur) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(vmin <= vcur && vcur <= vmax);

    OH_AudioResourceManager *resm = NULL;
    OH_AudioWorkgroup *wg = NULL;
    int32_t tok = 0;
    assert(OH_AudioManager_GetAudioResourceManager(&resm) == AUDIOCOMMON_RESULT_SUCCESS && resm != NULL);
    assert(OH_AudioResourceManager_CreateWorkgroup(resm, "audio_worker", &wg) == AUDIOCOMMON_RESULT_SUCCESS && wg != NULL);
    assert(OH_AudioWorkgroup_AddCurrentThread(wg, &tok) == AUDIOCOMMON_RESULT_SUCCESS && tok > 0);
    assert(OH_AudioWorkgroup_Start(wg, 0, 1000) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioWorkgroup_Stop(wg) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioWorkgroup_RemoveThread(wg, tok) == AUDIOCOMMON_RESULT_SUCCESS);
    assert(OH_AudioResourceManager_ReleaseWorkgroup(resm, wg) == AUDIOCOMMON_RESULT_SUCCESS);

    printf("PASS: test_managers_and_descriptors\n");
}

int main(void)
{
    test_builder_validation_and_defaults();
    test_renderer_lifecycle();
    test_legacy_callback_timestamps_and_mark();
    test_api12_write_data_callback();
    test_api20_advanced_callback();
    test_custom_frame_size_in_callback();
    test_all_sample_formats();
    test_volume_gain_silent_speed();
    test_capturer_lifecycle_and_callbacks();
    test_managers_and_descriptors();
    printf("ALL OHAUDIO HOST TESTS PASSED\n");
    return 0;
}
