/*
 * ohaudio_bridge.c -- OpenHarmony libohaudio.so implementation for HOA.
 *
 * Implements the OpenHarmony OHAudio C NDK API backed by miniaudio:
 *   - On Android (__ANDROID__): AAudio with automatic OpenSL ES fallback.
 *   - On host (unit tests): miniaudio null backend.
 *
 * All miniaudio symbols are compiled with static linkage (MA_API static) so
 * libohaudio.so only exports OH_Audio* / OH_GetAudio* public NDK symbols.
 */

#define _POSIX_C_SOURCE 200809L

#include "ohaudio/ohaudio_types.h"

#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#define OHA_LOGI(fmt, ...) \
    __android_log_print(ANDROID_LOG_INFO, "HOA.OHAudio", fmt, ##__VA_ARGS__)
#define OHA_LOGW(fmt, ...) \
    __android_log_print(ANDROID_LOG_WARN, "HOA.OHAudio", fmt, ##__VA_ARGS__)
#define OHA_LOGE(fmt, ...) \
    __android_log_print(ANDROID_LOG_ERROR, "HOA.OHAudio", fmt, ##__VA_ARGS__)
#else
#define OHA_LOGI(fmt, ...) ((void)0)
#define OHA_LOGW(fmt, ...) ((void)0)
#define OHA_LOGE(fmt, ...) ((void)0)
#endif

/* ── Vendored miniaudio (isolated static linkage) ──────────────────────── */

#define MA_API static
#define MINIAUDIO_IMPLEMENTATION
#define MA_NO_DECODING
#define MA_NO_ENCODING
#define MA_NO_WAV
#define MA_NO_FLAC
#define MA_NO_MP3
#define MA_NO_GENERATION
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_NODE_GRAPH
#define MA_NO_ENGINE
#define MA_ENABLE_ONLY_SPECIFIC_BACKENDS
#ifdef __ANDROID__
#define MA_ENABLE_AAUDIO
#define MA_ENABLE_OPENSL
#else
#define MA_ENABLE_NULL
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
#pragma GCC diagnostic ignored "-Wunused-variable"
#pragma GCC diagnostic ignored "-Wtype-limits"
#if defined(__clang__)
#pragma GCC diagnostic ignored "-Wunused-but-set-variable"
#endif
#include "miniaudio.h"
#pragma GCC diagnostic pop

/* ── Constants & Helpers ───────────────────────────────────────────────── */

#define OHA_DEFAULT_SAMPLING_RATE   48000
#define OHA_DEFAULT_CHANNEL_COUNT   2
#define OHA_MIN_SAMPLING_RATE       8000
#define OHA_MAX_SAMPLING_RATE       384000
#define OHA_MAX_CHANNELS            16
#define OHA_MIN_CB_FRAMES           128
#define OHA_MAX_CB_FRAMES           4096
#define OHA_MIN_SPEED               0.25f
#define OHA_MAX_SPEED               4.0f
#define OHA_MIN_LOUDNESS_DB         (-90.0f)
#define OHA_MAX_LOUDNESS_DB         24.0f

static pthread_mutex_t g_ctx_mutex = PTHREAD_MUTEX_INITIALIZER;
static ma_context g_ctx;
static int g_ctx_initialized = 0;
static atomic_uint_fast32_t g_next_stream_id = 1;

static ma_context *get_audio_context(void)
{
    pthread_mutex_lock(&g_ctx_mutex);
    if (!g_ctx_initialized) {
#ifdef __ANDROID__
        const ma_backend backends[] = { ma_backend_aaudio, ma_backend_opensl };
#else
        const ma_backend backends[] = { ma_backend_null };
#endif
        ma_context_config ctx_cfg = ma_context_config_init();
        ma_result res = ma_context_init(backends, sizeof(backends) / sizeof(backends[0]), &ctx_cfg, &g_ctx);
        if (res != MA_SUCCESS) {
            OHA_LOGE("ma_context_init failed: %d", (int)res);
            pthread_mutex_unlock(&g_ctx_mutex);
            return NULL;
        }
        g_ctx_initialized = 1;
        OHA_LOGI("miniaudio context initialized (backend=%s)", ma_get_backend_name(g_ctx.backend));
    }
    pthread_mutex_unlock(&g_ctx_mutex);
    return &g_ctx;
}

static int64_t now_monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (int64_t)ts.tv_sec * 1000000000LL + (int64_t)ts.tv_nsec;
}

static size_t sample_format_bytes(OH_AudioStream_SampleFormat fmt)
{
    switch (fmt) {
        case AUDIOSTREAM_SAMPLE_U8:    return 1;
        case AUDIOSTREAM_SAMPLE_S16LE: return 2;
        case AUDIOSTREAM_SAMPLE_S24LE: return 3;
        case AUDIOSTREAM_SAMPLE_S32LE: return 4;
        case AUDIOSTREAM_SAMPLE_F32LE: return 4;
        default:                       return 0;
    }
}

static ma_format sample_format_to_ma(OH_AudioStream_SampleFormat fmt)
{
    switch (fmt) {
        case AUDIOSTREAM_SAMPLE_U8:    return ma_format_u8;
        case AUDIOSTREAM_SAMPLE_S16LE: return ma_format_s16;
        case AUDIOSTREAM_SAMPLE_S24LE: return ma_format_s24;
        case AUDIOSTREAM_SAMPLE_S32LE: return ma_format_s32;
        case AUDIOSTREAM_SAMPLE_F32LE: return ma_format_f32;
        default:                       return ma_format_unknown;
    }
}

static int is_valid_sample_rate(int32_t rate)
{
    return rate >= OHA_MIN_SAMPLING_RATE && rate <= OHA_MAX_SAMPLING_RATE;
}

static int is_valid_channel_count(int32_t ch)
{
    return ch >= 1 && ch <= OHA_MAX_CHANNELS;
}

static OH_AudioChannelLayout default_channel_layout(int32_t ch)
{
    switch (ch) {
        case 1:  return CH_LAYOUT_MONO;
        case 2:  return CH_LAYOUT_STEREO;
        case 3:  return CH_LAYOUT_SURROUND;
        case 4:  return CH_LAYOUT_QUAD;
        case 5:  return CH_LAYOUT_5POINT0;
        case 6:  return CH_LAYOUT_5POINT1;
        case 8:  return CH_LAYOUT_7POINT1;
        default: return CH_LAYOUT_UNKNOWN;
    }
}

static void fill_silence(void *buf, size_t bytes, OH_AudioStream_SampleFormat fmt)
{
    if (!buf || bytes == 0) {
        return;
    }
    memset(buf, (fmt == AUDIOSTREAM_SAMPLE_U8) ? 0x80 : 0x00, bytes);
}

static void map_usage_to_aaudio(OH_AudioStream_Usage usage,
                                ma_aaudio_usage *out_usage,
                                ma_aaudio_content_type *out_content)
{
    ma_aaudio_usage u = ma_aaudio_usage_media;
    ma_aaudio_content_type c = ma_aaudio_content_type_music;

    switch (usage) {
        case AUDIOSTREAM_USAGE_VOICE_COMMUNICATION:
        case AUDIOSTREAM_USAGE_VIDEO_COMMUNICATION:
            u = ma_aaudio_usage_voice_communication;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_VOICE_ASSISTANT:
            u = ma_aaudio_usage_assitant;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_ALARM:
            u = ma_aaudio_usage_alarm;
            c = ma_aaudio_content_type_sonification;
            break;
        case AUDIOSTREAM_USAGE_VOICE_MESSAGE:
            u = ma_aaudio_usage_voice_communication;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_RINGTONE:
            u = ma_aaudio_usage_notification_ringtone;
            c = ma_aaudio_content_type_sonification;
            break;
        case AUDIOSTREAM_USAGE_NOTIFICATION:
            u = ma_aaudio_usage_notification;
            c = ma_aaudio_content_type_sonification;
            break;
        case AUDIOSTREAM_USAGE_ACCESSIBILITY:
            u = ma_aaudio_usage_assistance_accessibility;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_MOVIE:
            u = ma_aaudio_usage_media;
            c = ma_aaudio_content_type_movie;
            break;
        case AUDIOSTREAM_USAGE_GAME:
            u = ma_aaudio_usage_game;
            c = ma_aaudio_content_type_sonification;
            break;
        case AUDIOSTREAM_USAGE_AUDIOBOOK:
            u = ma_aaudio_usage_media;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_NAVIGATION:
            u = ma_aaudio_usage_assistance_navigation_guidance;
            c = ma_aaudio_content_type_speech;
            break;
        case AUDIOSTREAM_USAGE_UNKNOWN:
        case AUDIOSTREAM_USAGE_MUSIC:
        default:
            u = ma_aaudio_usage_media;
            c = ma_aaudio_content_type_music;
            break;
    }
    *out_usage = u;
    *out_content = c;
}

static ma_aaudio_input_preset map_source_to_aaudio_preset(OH_AudioStream_SourceType src)
{
    switch (src) {
        case AUDIOSTREAM_SOURCE_TYPE_VOICE_RECOGNITION:
            return ma_aaudio_input_preset_voice_recognition;
        case AUDIOSTREAM_SOURCE_TYPE_VOICE_CALL:
        case AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION:
        case AUDIOSTREAM_SOURCE_TYPE_VOICE_MESSAGE:
            return ma_aaudio_input_preset_voice_communication;
        case AUDIOSTREAM_SOURCE_TYPE_CAMCORDER:
            return ma_aaudio_input_preset_camcorder;
        case AUDIOSTREAM_SOURCE_TYPE_UNPROCESSED:
            return ma_aaudio_input_preset_unprocessed;
        case AUDIOSTREAM_SOURCE_TYPE_LIVE:
            return ma_aaudio_input_preset_voice_performance;
        case AUDIOSTREAM_SOURCE_TYPE_MIC:
        default:
            return ma_aaudio_input_preset_generic;
    }
}

static int32_t clamp_cb_frames(int32_t frames, int32_t rate)
{
    if (frames <= 0) {
        frames = rate / 50; /* ~20 ms */
    }
    if (frames < OHA_MIN_CB_FRAMES) {
        frames = OHA_MIN_CB_FRAMES;
    }
    if (frames > OHA_MAX_CB_FRAMES) {
        frames = OHA_MAX_CB_FRAMES;
    }
    return frames;
}

/* ── Builder Struct ────────────────────────────────────────────────────── */

typedef enum {
    WRITE_CB_NONE = 0,
    WRITE_CB_LEGACY,
    WRITE_CB_WITH_RESULT,
    WRITE_CB_ADVANCED,
    WRITE_CB_METADATA
} WriteCallbackKind;

typedef enum {
    READ_CB_NONE = 0,
    READ_CB_LEGACY,
    READ_CB_NEW
} ReadCallbackKind;

struct OH_AudioStreamBuilderStruct {
    OH_AudioStream_Type type;
    int32_t sampling_rate;
    int32_t channel_count;
    OH_AudioChannelLayout channel_layout;
    OH_AudioStream_SampleFormat sample_format;
    OH_AudioStream_EncodingType encoding_type;
    OH_AudioStream_LatencyMode latency_mode;
    OH_AudioStream_Usage usage;
    OH_AudioStream_VolumeMode volume_mode;
    OH_AudioStream_SourceType source_type;
    int32_t frame_size_in_cb;
    OH_AudioStream_PrivacyType privacy;
    OH_AudioInterrupt_Mode interrupt_mode;
    bool mute_when_interrupted;
    bool keep_running;
    bool loopback_effect_enabled;
    uint32_t playback_capture_mode;

    WriteCallbackKind write_cb_kind;
    OH_AudioRenderer_Callbacks legacy_renderer_cb;
    OH_AudioRenderer_OnWriteDataCallback write_cb;
    OH_AudioRenderer_OnWriteDataCallbackAdvanced write_adv_cb;
    OH_AudioRenderer_WriteDataWithMetadataCallback write_meta_cb;
    void *renderer_user_data;
    void *meta_user_data;

    OH_AudioRenderer_OutputDeviceChangeCallback renderer_dev_cb;
    void *renderer_dev_user_data;
    OH_AudioRenderer_OnInterruptCallback renderer_interrupt_cb;
    void *renderer_interrupt_user_data;
    OH_AudioRenderer_OnErrorCallback renderer_error_cb;
    void *renderer_error_user_data;
    OH_AudioRenderer_OnFastStatusChange renderer_fast_cb;
    void *renderer_fast_user_data;

    ReadCallbackKind read_cb_kind;
    OH_AudioCapturer_Callbacks legacy_capturer_cb;
    OH_AudioCapturer_OnReadDataCallback read_cb;
    void *capturer_user_data;

    OH_AudioCapturer_OnDeviceChangeCallback capturer_dev_cb;
    void *capturer_dev_user_data;
    OH_AudioCapturer_OnInterruptCallback capturer_interrupt_cb;
    void *capturer_interrupt_user_data;
    OH_AudioCapturer_OnErrorCallback capturer_error_cb;
    void *capturer_error_user_data;
    OH_AudioCapturer_OnFastStatusChange capturer_fast_cb;
    void *capturer_fast_user_data;
};

/* ── Renderer Struct ───────────────────────────────────────────────────── */

struct OH_AudioRendererStruct {
    pthread_mutex_t mutex;      /* Serializes control operations; NEVER taken in audio cb */
    pthread_mutex_t mark_mutex; /* Leaf lock for mark position; safe in audio cb */

    ma_device device;
    int device_inited;

    uint32_t stream_id;
    int32_t sampling_rate;
    int32_t channel_count;
    OH_AudioChannelLayout channel_layout;
    OH_AudioStream_SampleFormat sample_format;
    OH_AudioStream_EncodingType encoding_type;
    OH_AudioStream_LatencyMode latency_mode;
    OH_AudioStream_Usage usage;
    OH_AudioStream_PrivacyType privacy;
    OH_AudioStream_VolumeMode volume_mode;
    OH_AudioInterrupt_Mode interrupt_mode;
    bool keep_running;

    size_t bytes_per_frame;
    int32_t cb_frames;
    size_t cb_bytes;

    WriteCallbackKind write_cb_kind;
    OH_AudioRenderer_Callbacks legacy_cb;
    OH_AudioRenderer_OnWriteDataCallback write_cb;
    OH_AudioRenderer_OnWriteDataCallbackAdvanced adv_cb;
    OH_AudioRenderer_WriteDataWithMetadataCallback meta_cb;
    void *user_data;
    void *meta_user_data;

    OH_AudioRenderer_OnErrorCallback error_cb;
    void *error_user_data;

    /* Audio-thread-only staging buffer (reset only when stopped or via flush_requested) */
    uint8_t *staging;
    size_t staging_pos;
    size_t staging_len;

    atomic_int state;
    atomic_int flush_requested;
    atomic_int silent_mode;
    atomic_int_fast64_t frames_written;
    atomic_int_fast64_t timestamp_frames;
    atomic_int_fast64_t last_timestamp_ns;
    atomic_uint_fast32_t underflow_count;

    int mark_armed;
    uint32_t mark_pos;
    OH_AudioRenderer_OnMarkReachedCallback mark_cb;
    void *mark_user_data;

    float volume;
    float loudness_gain_db;
    float speed;
    OH_AudioStream_AudioEffectMode effect_mode;
};

/* ── Capturer Struct ───────────────────────────────────────────────────── */

struct OH_AudioCapturerStruct {
    pthread_mutex_t mutex;

    ma_device device;
    int device_inited;

    uint32_t stream_id;
    int32_t sampling_rate;
    int32_t channel_count;
    OH_AudioChannelLayout channel_layout;
    OH_AudioStream_SampleFormat sample_format;
    OH_AudioStream_EncodingType encoding_type;
    OH_AudioStream_LatencyMode latency_mode;
    OH_AudioStream_SourceType source_type;

    size_t bytes_per_frame;
    int32_t cb_frames;
    size_t cb_bytes;

    ReadCallbackKind read_cb_kind;
    OH_AudioCapturer_Callbacks legacy_cb;
    OH_AudioCapturer_OnReadDataCallback read_cb;
    void *user_data;

    OH_AudioCapturer_OnErrorCallback error_cb;
    void *error_user_data;

    uint8_t *staging;
    size_t staging_len;

    atomic_int state;
    atomic_int flush_requested;
    atomic_int mute_hint;
    atomic_int_fast64_t frames_read;
    atomic_int_fast64_t timestamp_frames;
    atomic_int_fast64_t last_timestamp_ns;
    atomic_uint_fast32_t overflow_count;
};

/* ── Audio Data Callbacks (Lock-free w.r.t. lifecycle mutex) ───────────── */

static void renderer_data_callback(ma_device *pDevice, void *pOutput,
                                   const void *pInput, ma_uint32 frameCount)
{
    (void)pInput;
    OH_AudioRenderer *r = (OH_AudioRenderer *)pDevice->pUserData;
    if (!r || !pOutput || frameCount == 0) {
        return;
    }

    size_t out_bytes = (size_t)frameCount * r->bytes_per_frame;

    if (atomic_exchange_explicit(&r->flush_requested, 0, memory_order_acq_rel) != 0) {
        r->staging_pos = 0;
        r->staging_len = 0;
    }

    size_t written = 0;
    while (written < out_bytes) {
        if (r->staging_pos >= r->staging_len) {
            fill_silence(r->staging, r->cb_bytes, r->sample_format);

            if (r->write_cb_kind == WRITE_CB_LEGACY &&
                r->legacy_cb.OH_AudioRenderer_OnWriteData != NULL) {
                r->legacy_cb.OH_AudioRenderer_OnWriteData(
                    r, r->user_data, r->staging, (int32_t)r->cb_bytes);
                r->staging_pos = 0;
                r->staging_len = r->cb_bytes;
            } else if (r->write_cb_kind == WRITE_CB_WITH_RESULT && r->write_cb != NULL) {
                OH_AudioData_Callback_Result res = r->write_cb(
                    r, r->user_data, r->staging, (int32_t)r->cb_bytes);
                if (res == AUDIO_DATA_CALLBACK_RESULT_INVALID) {
                    atomic_fetch_add_explicit(&r->underflow_count, 1, memory_order_relaxed);
                    fill_silence((uint8_t *)pOutput + written, out_bytes - written, r->sample_format);
                    break;
                }
                r->staging_pos = 0;
                r->staging_len = r->cb_bytes;
            } else if (r->write_cb_kind == WRITE_CB_ADVANCED && r->adv_cb != NULL) {
                int32_t ret_bytes = r->adv_cb(
                    r, r->user_data, r->staging, (int32_t)r->cb_bytes);
                if (ret_bytes < 0) {
                    ret_bytes = 0;
                } else if ((size_t)ret_bytes > r->cb_bytes) {
                    ret_bytes = (int32_t)r->cb_bytes;
                }
                size_t valid_bytes = ((size_t)ret_bytes / r->bytes_per_frame) * r->bytes_per_frame;
                if (valid_bytes == 0) {
                    atomic_fetch_add_explicit(&r->underflow_count, 1, memory_order_relaxed);
                    fill_silence((uint8_t *)pOutput + written, out_bytes - written, r->sample_format);
                    break;
                }
                r->staging_pos = 0;
                r->staging_len = valid_bytes;
            } else if (r->write_cb_kind == WRITE_CB_METADATA && r->meta_cb != NULL) {
                r->meta_cb(r, r->meta_user_data, r->staging, (int32_t)r->cb_bytes, NULL, 0);
                r->staging_pos = 0;
                r->staging_len = r->cb_bytes;
            } else {
                fill_silence((uint8_t *)pOutput + written, out_bytes - written, r->sample_format);
                break;
            }
        }

        size_t avail = r->staging_len - r->staging_pos;
        size_t need = out_bytes - written;
        size_t chunk = (avail < need) ? avail : need;
        memcpy((uint8_t *)pOutput + written, r->staging + r->staging_pos, chunk);
        r->staging_pos += chunk;
        written += chunk;
    }

    if (atomic_load_explicit(&r->silent_mode, memory_order_acquire)) {
        fill_silence(pOutput, out_bytes, r->sample_format);
    }

    int64_t total_written =
        atomic_fetch_add_explicit(&r->frames_written, (int64_t)frameCount, memory_order_acq_rel) +
        (int64_t)frameCount;
    atomic_fetch_add_explicit(&r->timestamp_frames, (int64_t)frameCount, memory_order_acq_rel);
    atomic_store_explicit(&r->last_timestamp_ns, now_monotonic_ns(), memory_order_release);

    OH_AudioRenderer_OnMarkReachedCallback mcb = NULL;
    uint32_t mpos = 0;
    void *muser = NULL;
    pthread_mutex_lock(&r->mark_mutex);
    if (r->mark_armed && total_written >= (int64_t)r->mark_pos) {
        r->mark_armed = 0;
        mcb = r->mark_cb;
        mpos = r->mark_pos;
        muser = r->mark_user_data;
    }
    pthread_mutex_unlock(&r->mark_mutex);
    if (mcb != NULL) {
        mcb(r, mpos, muser);
    }
}

static void capturer_data_callback(ma_device *pDevice, void *pOutput,
                                   const void *pInput, ma_uint32 frameCount)
{
    (void)pOutput;
    OH_AudioCapturer *c = (OH_AudioCapturer *)pDevice->pUserData;
    if (!c || frameCount == 0) {
        return;
    }

    size_t in_bytes = (size_t)frameCount * c->bytes_per_frame;
    const uint8_t *src = (const uint8_t *)pInput;

    if (atomic_exchange_explicit(&c->flush_requested, 0, memory_order_acq_rel) != 0) {
        c->staging_len = 0;
    }

    size_t offset = 0;
    while (offset < in_bytes) {
        size_t space = c->cb_bytes - c->staging_len;
        size_t remain = in_bytes - offset;
        size_t chunk = (space < remain) ? space : remain;

        if (src != NULL && !atomic_load_explicit(&c->mute_hint, memory_order_acquire)) {
            memcpy(c->staging + c->staging_len, src + offset, chunk);
        } else {
            fill_silence(c->staging + c->staging_len, chunk, c->sample_format);
        }
        c->staging_len += chunk;
        offset += chunk;

        if (c->staging_len == c->cb_bytes) {
            if (c->read_cb_kind == READ_CB_LEGACY &&
                c->legacy_cb.OH_AudioCapturer_OnReadData != NULL) {
                c->legacy_cb.OH_AudioCapturer_OnReadData(
                    c, c->user_data, c->staging, (int32_t)c->cb_bytes);
            } else if (c->read_cb_kind == READ_CB_NEW && c->read_cb != NULL) {
                c->read_cb(c, c->user_data, c->staging, (int32_t)c->cb_bytes);
            }
            c->staging_len = 0;
        }
    }

    atomic_fetch_add_explicit(&c->frames_read, (int64_t)frameCount, memory_order_acq_rel);
    atomic_fetch_add_explicit(&c->timestamp_frames, (int64_t)frameCount, memory_order_acq_rel);
    atomic_store_explicit(&c->last_timestamp_ns, now_monotonic_ns(), memory_order_release);
}

static void apply_renderer_gain_locked(OH_AudioRenderer *r)
{
    if (!r->device_inited) {
        return;
    }
    float gain = r->volume * powf(10.0f, r->loudness_gain_db / 20.0f);
    if (gain < 0.0f) {
        gain = 0.0f;
    }
    ma_device_set_master_volume(&r->device, gain);
}

/* ── StreamBuilder API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_Create(
    OH_AudioStreamBuilder **builder, OH_AudioStream_Type type)
{
    if (!builder || (type != AUDIOSTREAM_TYPE_RENDERER && type != AUDIOSTREAM_TYPE_CAPTURER)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }

    OH_AudioStreamBuilder *b = (OH_AudioStreamBuilder *)calloc(1, sizeof(OH_AudioStreamBuilder));
    if (!b) {
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    b->type = type;
    b->sampling_rate = OHA_DEFAULT_SAMPLING_RATE;
    b->channel_count = OHA_DEFAULT_CHANNEL_COUNT;
    b->channel_layout = CH_LAYOUT_UNKNOWN;
    b->sample_format = AUDIOSTREAM_SAMPLE_S16LE;
    b->encoding_type = AUDIOSTREAM_ENCODING_TYPE_RAW;
    b->latency_mode = AUDIOSTREAM_LATENCY_MODE_NORMAL;
    b->usage = AUDIOSTREAM_USAGE_UNKNOWN;
    b->volume_mode = AUDIOSTREAM_VOLUMEMODE_SYSTEM_GLOBAL;
    b->source_type = AUDIOSTREAM_SOURCE_TYPE_MIC;
    b->frame_size_in_cb = 0;
    b->privacy = AUDIO_STREAM_PRIVACY_TYPE_PUBLIC;
    b->interrupt_mode = AUDIOSTREAM_INTERRUPT_MODE_SHARE;

    *builder = b;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_Destroy(OH_AudioStreamBuilder *builder)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    free(builder);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetSamplingRate(
    OH_AudioStreamBuilder *builder, int32_t rate)
{
    if (!builder || !is_valid_sample_rate(rate)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->sampling_rate = rate;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetChannelCount(
    OH_AudioStreamBuilder *builder, int32_t channelCount)
{
    if (!builder || !is_valid_channel_count(channelCount)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->channel_count = channelCount;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetSampleFormat(
    OH_AudioStreamBuilder *builder, OH_AudioStream_SampleFormat format)
{
    if (!builder || sample_format_to_ma(format) == ma_format_unknown) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->sample_format = format;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetEncodingType(
    OH_AudioStreamBuilder *builder, OH_AudioStream_EncodingType encodingType)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (encodingType != AUDIOSTREAM_ENCODING_TYPE_RAW &&
        encodingType != AUDIOSTREAM_ENCODING_TYPE_AUDIOVIVID &&
        encodingType != AUDIOSTREAM_ENCODING_TYPE_E_AC3) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->encoding_type = encodingType;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetLatencyMode(
    OH_AudioStreamBuilder *builder, OH_AudioStream_LatencyMode latencyMode)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (latencyMode != AUDIOSTREAM_LATENCY_MODE_NORMAL &&
        latencyMode != AUDIOSTREAM_LATENCY_MODE_FAST &&
        latencyMode != AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->latency_mode = latencyMode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetChannelLayout(
    OH_AudioStreamBuilder *builder, OH_AudioChannelLayout channelLayout)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->channel_layout = channelLayout;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInfo(
    OH_AudioStreamBuilder *builder, OH_AudioStream_Usage usage)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->usage = usage;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetVolumeMode(
    OH_AudioStreamBuilder *builder, OH_AudioStream_VolumeMode volumeMode)
{
    if (!builder || (volumeMode != AUDIOSTREAM_VOLUMEMODE_SYSTEM_GLOBAL &&
                     volumeMode != AUDIOSTREAM_VOLUMEMODE_APP_INDIVIDUAL)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->volume_mode = volumeMode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerInfo(
    OH_AudioStreamBuilder *builder, OH_AudioStream_SourceType sourceType)
{
    if (!builder || sourceType == AUDIOSTREAM_SOURCE_TYPE_INVALID) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->source_type = sourceType;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetFrameSizeInCallback(
    OH_AudioStreamBuilder *builder, int32_t frameSize)
{
    if (!builder || frameSize <= 0) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->frame_size_in_cb = frameSize;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererPrivacy(
    OH_AudioStreamBuilder *builder, OH_AudioStream_PrivacyType privacy)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (privacy != AUDIO_STREAM_PRIVACY_TYPE_PUBLIC &&
        privacy != AUDIO_STREAM_PRIVACY_TYPE_PRIVATE &&
        privacy != AUDIO_STREAM_PRIVACY_TYPE_SHARED) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->privacy = privacy;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInterruptMode(
    OH_AudioStreamBuilder *builder, OH_AudioInterrupt_Mode mode)
{
    if (!builder || (mode != AUDIOSTREAM_INTERRUPT_MODE_SHARE &&
                     mode != AUDIOSTREAM_INTERRUPT_MODE_INDEPENDENT)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->interrupt_mode = mode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_Callbacks callbacks, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->legacy_renderer_cb = callbacks;
    builder->renderer_user_data = userData;
    builder->write_cb_kind = callbacks.OH_AudioRenderer_OnWriteData ? WRITE_CB_LEGACY : WRITE_CB_NONE;
    builder->renderer_error_cb = NULL;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererOutputDeviceChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OutputDeviceChangeCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->renderer_dev_cb = callback;
    builder->renderer_dev_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetWriteDataWithMetadataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_WriteDataWithMetadataCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->write_meta_cb = callback;
    builder->meta_user_data = userData;
    builder->write_cb_kind = WRITE_CB_METADATA;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererWriteDataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnWriteDataCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->write_cb = callback;
    builder->renderer_user_data = userData;
    builder->write_cb_kind = WRITE_CB_WITH_RESULT;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererWriteDataCallbackAdvanced(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnWriteDataCallbackAdvanced callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->write_adv_cb = callback;
    builder->renderer_user_data = userData;
    builder->write_cb_kind = WRITE_CB_ADVANCED;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInterruptCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnInterruptCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->renderer_interrupt_cb = callback;
    builder->renderer_interrupt_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererErrorCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnErrorCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->renderer_error_cb = callback;
    builder->renderer_error_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererFastStatusChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnFastStatusChange callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->renderer_fast_cb = callback;
    builder->renderer_fast_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererKeepRunning(
    OH_AudioStreamBuilder *builder, bool keepRunning)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->keep_running = keepRunning;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_Callbacks callbacks, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->legacy_capturer_cb = callbacks;
    builder->capturer_user_data = userData;
    builder->read_cb_kind = callbacks.OH_AudioCapturer_OnReadData ? READ_CB_LEGACY : READ_CB_NONE;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerReadDataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnReadDataCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->read_cb = callback;
    builder->capturer_user_data = userData;
    builder->read_cb_kind = READ_CB_NEW;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerDeviceChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnDeviceChangeCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->capturer_dev_cb = callback;
    builder->capturer_dev_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerInterruptCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnInterruptCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->capturer_interrupt_cb = callback;
    builder->capturer_interrupt_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerErrorCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnErrorCallback callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->capturer_error_cb = callback;
    builder->capturer_error_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerWillMuteWhenInterrupted(
    OH_AudioStreamBuilder *builder, bool muteWhenInterrupted)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->mute_when_interrupted = muteWhenInterrupted;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerFastStatusChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnFastStatusChange callback, void *userData)
{
    if (!builder || builder->type != AUDIOSTREAM_TYPE_CAPTURER || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->capturer_fast_cb = callback;
    builder->capturer_fast_user_data = userData;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerLoopbackEffectEnabled(
    OH_AudioStreamBuilder *builder, bool enabled)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->loopback_effect_enabled = enabled;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetPlaybackCaptureMode(
    OH_AudioStreamBuilder *builder, uint32_t mode)
{
    if (!builder) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (mode != AUDIOSTREAM_PLAYBACKCAPTURE_MODE_DEFAULT &&
        mode != AUDIOSTREAM_PLAYBACKCAPTURE_MODE_MEDIA &&
        mode != AUDIOSTREAM_PLAYBACKCAPTURE_MODE_EXCLUDING_SELF &&
        mode != (AUDIOSTREAM_PLAYBACKCAPTURE_MODE_EXCLUDING_SELF | AUDIOSTREAM_PLAYBACKCAPTURE_MODE_MEDIA)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    builder->playback_capture_mode = mode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_GenerateRenderer(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer **audioRenderer)
{
    if (!builder || !audioRenderer || builder->type != AUDIOSTREAM_TYPE_RENDERER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (builder->encoding_type != AUDIOSTREAM_ENCODING_TYPE_RAW) {
        return AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT;
    }
    ma_format ma_fmt = sample_format_to_ma(builder->sample_format);
    size_t bpf_sample = sample_format_bytes(builder->sample_format);
    if (ma_fmt == ma_format_unknown || bpf_sample == 0) {
        return AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT;
    }

    ma_context *ctx = get_audio_context();
    if (!ctx) {
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    OH_AudioRenderer *r = (OH_AudioRenderer *)calloc(1, sizeof(OH_AudioRenderer));
    if (!r) {
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    pthread_mutex_init(&r->mutex, NULL);
    pthread_mutex_init(&r->mark_mutex, NULL);

    r->stream_id = atomic_fetch_add_explicit(&g_next_stream_id, 1, memory_order_relaxed);
    r->sampling_rate = builder->sampling_rate;
    r->channel_count = builder->channel_count;
    r->channel_layout = (builder->channel_layout != CH_LAYOUT_UNKNOWN)
                            ? builder->channel_layout
                            : default_channel_layout(builder->channel_count);
    r->sample_format = builder->sample_format;
    r->encoding_type = builder->encoding_type;
    r->latency_mode = builder->latency_mode;
    r->usage = builder->usage;
    r->privacy = builder->privacy;
    r->volume_mode = builder->volume_mode;
    r->interrupt_mode = builder->interrupt_mode;
    r->keep_running = builder->keep_running;
    r->bytes_per_frame = bpf_sample * (size_t)r->channel_count;

    r->write_cb_kind = builder->write_cb_kind;
    r->legacy_cb = builder->legacy_renderer_cb;
    r->write_cb = builder->write_cb;
    r->adv_cb = builder->write_adv_cb;
    r->meta_cb = builder->write_meta_cb;
    r->user_data = builder->renderer_user_data;
    r->meta_user_data = builder->meta_user_data;
    r->error_cb = builder->renderer_error_cb;
    r->error_user_data = builder->renderer_error_user_data;

    r->volume = 1.0f;
    r->loudness_gain_db = 0.0f;
    r->speed = 1.0f;
    r->effect_mode = EFFECT_DEFAULT;

    ma_device_config dev_cfg = ma_device_config_init(ma_device_type_playback);
    dev_cfg.sampleRate = (ma_uint32)r->sampling_rate;
    dev_cfg.playback.format = ma_fmt;
    dev_cfg.playback.channels = (ma_uint32)r->channel_count;
    dev_cfg.performanceProfile =
        (r->latency_mode == AUDIOSTREAM_LATENCY_MODE_FAST ||
         r->latency_mode == AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST)
            ? ma_performance_profile_low_latency
            : ma_performance_profile_conservative;
    if (builder->frame_size_in_cb > 0) {
        dev_cfg.periodSizeInFrames = (ma_uint32)builder->frame_size_in_cb;
    }
    map_usage_to_aaudio(r->usage, &dev_cfg.aaudio.usage, &dev_cfg.aaudio.contentType);
    dev_cfg.dataCallback = renderer_data_callback;
    dev_cfg.pUserData = r;

    ma_result res = ma_device_init(ctx, &dev_cfg, &r->device);
    if (res != MA_SUCCESS) {
        OHA_LOGE("GenerateRenderer ma_device_init failed: %d (rate=%d ch=%d fmt=%d)",
                 (int)res, r->sampling_rate, r->channel_count, (int)r->sample_format);
        pthread_mutex_destroy(&r->mark_mutex);
        pthread_mutex_destroy(&r->mutex);
        free(r);
        return AUDIOSTREAM_ERROR_SYSTEM;
    }
    r->device_inited = 1;

    int32_t detected_period = (int32_t)r->device.playback.internalPeriodSizeInFrames;
    r->cb_frames = (builder->frame_size_in_cb > 0)
                       ? builder->frame_size_in_cb
                       : clamp_cb_frames(detected_period, r->sampling_rate);
    r->cb_bytes = (size_t)r->cb_frames * r->bytes_per_frame;
    r->staging = (uint8_t *)calloc(1, r->cb_bytes);
    if (!r->staging) {
        ma_device_uninit(&r->device);
        pthread_mutex_destroy(&r->mark_mutex);
        pthread_mutex_destroy(&r->mutex);
        free(r);
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    atomic_init(&r->state, AUDIOSTREAM_STATE_PREPARED);
    atomic_init(&r->flush_requested, 0);
    atomic_init(&r->silent_mode, 0);
    atomic_init(&r->frames_written, 0);
    atomic_init(&r->timestamp_frames, 0);
    atomic_init(&r->last_timestamp_ns, 0);
    atomic_init(&r->underflow_count, 0);

    OHA_LOGI("Renderer created id=%u rate=%d ch=%d fmt=%d cb_frames=%d backend=%s",
             r->stream_id, r->sampling_rate, r->channel_count, (int)r->sample_format,
             r->cb_frames, ma_get_backend_name(ctx->backend));

    *audioRenderer = r;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_GenerateCapturer(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer **audioCapturer)
{
    if (!builder || !audioCapturer || builder->type != AUDIOSTREAM_TYPE_CAPTURER) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (builder->encoding_type != AUDIOSTREAM_ENCODING_TYPE_RAW) {
        return AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT;
    }
    ma_format ma_fmt = sample_format_to_ma(builder->sample_format);
    size_t bpf_sample = sample_format_bytes(builder->sample_format);
    if (ma_fmt == ma_format_unknown || bpf_sample == 0) {
        return AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT;
    }

    ma_context *ctx = get_audio_context();
    if (!ctx) {
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    OH_AudioCapturer *c = (OH_AudioCapturer *)calloc(1, sizeof(OH_AudioCapturer));
    if (!c) {
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    pthread_mutex_init(&c->mutex, NULL);

    c->stream_id = atomic_fetch_add_explicit(&g_next_stream_id, 1, memory_order_relaxed);
    c->sampling_rate = builder->sampling_rate;
    c->channel_count = builder->channel_count;
    c->channel_layout = (builder->channel_layout != CH_LAYOUT_UNKNOWN)
                            ? builder->channel_layout
                            : default_channel_layout(builder->channel_count);
    c->sample_format = builder->sample_format;
    c->encoding_type = builder->encoding_type;
    c->latency_mode = builder->latency_mode;
    c->source_type = builder->source_type;
    c->bytes_per_frame = bpf_sample * (size_t)c->channel_count;

    c->read_cb_kind = builder->read_cb_kind;
    c->legacy_cb = builder->legacy_capturer_cb;
    c->read_cb = builder->read_cb;
    c->user_data = builder->capturer_user_data;
    c->error_cb = builder->capturer_error_cb;
    c->error_user_data = builder->capturer_error_user_data;

    ma_device_config dev_cfg = ma_device_config_init(ma_device_type_capture);
    dev_cfg.sampleRate = (ma_uint32)c->sampling_rate;
    dev_cfg.capture.format = ma_fmt;
    dev_cfg.capture.channels = (ma_uint32)c->channel_count;
    dev_cfg.performanceProfile =
        (c->latency_mode == AUDIOSTREAM_LATENCY_MODE_FAST ||
         c->latency_mode == AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST)
            ? ma_performance_profile_low_latency
            : ma_performance_profile_conservative;
    if (builder->frame_size_in_cb > 0) {
        dev_cfg.periodSizeInFrames = (ma_uint32)builder->frame_size_in_cb;
    }
    dev_cfg.aaudio.inputPreset = map_source_to_aaudio_preset(c->source_type);
    dev_cfg.dataCallback = capturer_data_callback;
    dev_cfg.pUserData = c;

    ma_result res = ma_device_init(ctx, &dev_cfg, &c->device);
    if (res != MA_SUCCESS) {
        OHA_LOGE("GenerateCapturer ma_device_init failed: %d", (int)res);
        pthread_mutex_destroy(&c->mutex);
        free(c);
        return AUDIOSTREAM_ERROR_SYSTEM;
    }
    c->device_inited = 1;

    int32_t detected_period = (int32_t)c->device.capture.internalPeriodSizeInFrames;
    c->cb_frames = (builder->frame_size_in_cb > 0)
                       ? builder->frame_size_in_cb
                       : clamp_cb_frames(detected_period, c->sampling_rate);
    c->cb_bytes = (size_t)c->cb_frames * c->bytes_per_frame;
    c->staging = (uint8_t *)calloc(1, c->cb_bytes);
    if (!c->staging) {
        ma_device_uninit(&c->device);
        pthread_mutex_destroy(&c->mutex);
        free(c);
        return AUDIOSTREAM_ERROR_SYSTEM;
    }

    atomic_init(&c->state, AUDIOSTREAM_STATE_PREPARED);
    atomic_init(&c->flush_requested, 0);
    atomic_init(&c->mute_hint, 0);
    atomic_init(&c->frames_read, 0);
    atomic_init(&c->timestamp_frames, 0);
    atomic_init(&c->last_timestamp_ns, 0);
    atomic_init(&c->overflow_count, 0);

    *audioCapturer = c;
    return AUDIOSTREAM_SUCCESS;
}

/* ── AudioRenderer API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Start(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&renderer->state);
    if (st != AUDIOSTREAM_STATE_PREPARED &&
        st != AUDIOSTREAM_STATE_PAUSED &&
        st != AUDIOSTREAM_STATE_STOPPED) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (!ma_device_is_started(&renderer->device)) {
        ma_result res = ma_device_start(&renderer->device);
        if (res != MA_SUCCESS) {
            OHA_LOGE("ma_device_start failed: %d", (int)res);
            pthread_mutex_unlock(&renderer->mutex);
            return AUDIOSTREAM_ERROR_SYSTEM;
        }
    }
    atomic_store_explicit(&renderer->state, AUDIOSTREAM_STATE_RUNNING, memory_order_release);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Pause(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&renderer->state);
    if (st != AUDIOSTREAM_STATE_RUNNING) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (ma_device_is_started(&renderer->device)) {
        ma_result res = ma_device_stop(&renderer->device);
        if (res != MA_SUCCESS) {
            OHA_LOGW("ma_device_stop in Pause returned %d", (int)res);
        }
    }
    atomic_store_explicit(&renderer->state, AUDIOSTREAM_STATE_PAUSED, memory_order_release);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Stop(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&renderer->state);
    if (st != AUDIOSTREAM_STATE_RUNNING && st != AUDIOSTREAM_STATE_PAUSED) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (ma_device_is_started(&renderer->device)) {
        ma_result res = ma_device_stop(&renderer->device);
        if (res != MA_SUCCESS) {
            OHA_LOGW("ma_device_stop in Stop returned %d", (int)res);
        }
    }
    renderer->staging_pos = 0;
    renderer->staging_len = 0;
    atomic_store_explicit(&renderer->timestamp_frames, 0, memory_order_release);
    atomic_store_explicit(&renderer->state, AUDIOSTREAM_STATE_STOPPED, memory_order_release);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Flush(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&renderer->state);
    if (st != AUDIOSTREAM_STATE_PREPARED &&
        st != AUDIOSTREAM_STATE_PAUSED &&
        st != AUDIOSTREAM_STATE_STOPPED) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    atomic_store_explicit(&renderer->flush_requested, 1, memory_order_release);
    renderer->staging_pos = 0;
    renderer->staging_len = 0;
    atomic_store_explicit(&renderer->timestamp_frames, 0, memory_order_release);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Release(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&renderer->state);
    if (st == AUDIOSTREAM_STATE_RELEASED) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    atomic_store_explicit(&renderer->state, AUDIOSTREAM_STATE_RELEASED, memory_order_release);
    if (renderer->device_inited) {
        if (ma_device_is_started(&renderer->device)) {
            ma_device_stop(&renderer->device);
        }
        ma_device_uninit(&renderer->device);
        renderer->device_inited = 0;
    }
    pthread_mutex_unlock(&renderer->mutex);

    pthread_mutex_destroy(&renderer->mark_mutex);
    pthread_mutex_destroy(&renderer->mutex);
    free(renderer->staging);
    free(renderer);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetCurrentState(
    OH_AudioRenderer *renderer, OH_AudioStream_State *state)
{
    if (!renderer || !state) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *state = (OH_AudioStream_State)atomic_load_explicit(&renderer->state, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSamplingRate(
    OH_AudioRenderer *renderer, int32_t *rate)
{
    if (!renderer || !rate) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *rate = renderer->sampling_rate;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetStreamId(
    OH_AudioRenderer *renderer, uint32_t *streamId)
{
    if (!renderer || !streamId) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *streamId = renderer->stream_id;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetChannelCount(
    OH_AudioRenderer *renderer, int32_t *channelCount)
{
    if (!renderer || !channelCount) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *channelCount = renderer->channel_count;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSampleFormat(
    OH_AudioRenderer *renderer, OH_AudioStream_SampleFormat *sampleFormat)
{
    if (!renderer || !sampleFormat) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *sampleFormat = renderer->sample_format;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLatencyMode(
    OH_AudioRenderer *renderer, OH_AudioStream_LatencyMode *latencyMode)
{
    if (!renderer || !latencyMode) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *latencyMode = renderer->latency_mode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetRendererInfo(
    OH_AudioRenderer *renderer, OH_AudioStream_Usage *usage)
{
    if (!renderer || !usage) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *usage = renderer->usage;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetEncodingType(
    OH_AudioRenderer *renderer, OH_AudioStream_EncodingType *encodingType)
{
    if (!renderer || !encodingType) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *encodingType = renderer->encoding_type;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFramesWritten(
    OH_AudioRenderer *renderer, int64_t *frames)
{
    if (!renderer || !frames) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *frames = (int64_t)atomic_load_explicit(&renderer->frames_written, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetTimestamp(
    OH_AudioRenderer *renderer, clockid_t clockId, int64_t *framePosition, int64_t *timestamp)
{
    if (!renderer || clockId != CLOCK_MONOTONIC || !framePosition || !timestamp) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&renderer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RELEASED || st == AUDIOSTREAM_STATE_INVALID) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    *framePosition = (int64_t)atomic_load_explicit(&renderer->timestamp_frames, memory_order_acquire);
    int64_t ts = (int64_t)atomic_load_explicit(&renderer->last_timestamp_ns, memory_order_acquire);
    *timestamp = (ts > 0) ? ts : now_monotonic_ns();
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetAudioTimestampInfo(
    OH_AudioRenderer *renderer, int64_t *framePosition, int64_t *timestamp)
{
    if (!renderer || !framePosition || !timestamp) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&renderer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_STOPPED || st == AUDIOSTREAM_STATE_RELEASED || st == AUDIOSTREAM_STATE_INVALID) {
        pthread_mutex_unlock(&renderer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    float speed = renderer->speed;
    pthread_mutex_unlock(&renderer->mutex);

    int64_t pos = (int64_t)atomic_load_explicit(&renderer->timestamp_frames, memory_order_acquire);
    int64_t ts = (int64_t)atomic_load_explicit(&renderer->last_timestamp_ns, memory_order_acquire);
    *framePosition = (int64_t)((double)pos * (double)speed);
    *timestamp = (ts > 0) ? ts : now_monotonic_ns();
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFrameSizeInCallback(
    OH_AudioRenderer *renderer, int32_t *frameSize)
{
    if (!renderer || !frameSize) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *frameSize = renderer->cb_frames;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSpeed(
    OH_AudioRenderer *renderer, float *speed)
{
    if (!renderer || !speed) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    *speed = renderer->speed;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetSpeed(
    OH_AudioRenderer *renderer, float speed)
{
    if (!renderer || speed < OHA_MIN_SPEED || speed > OHA_MAX_SPEED) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    renderer->speed = speed;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetUnderflowCount(
    OH_AudioRenderer *renderer, uint32_t *count)
{
    if (!renderer || !count) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *count = (uint32_t)atomic_load_explicit(&renderer->underflow_count, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetMarkPosition(
    OH_AudioRenderer *renderer, uint32_t samplePos,
    OH_AudioRenderer_OnMarkReachedCallback callback, void *userData)
{
    if (!renderer || samplePos == 0 || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mark_mutex);
    renderer->mark_pos = samplePos;
    renderer->mark_cb = callback;
    renderer->mark_user_data = userData;
    renderer->mark_armed = 1;
    pthread_mutex_unlock(&renderer->mark_mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_CancelMark(OH_AudioRenderer *renderer)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mark_mutex);
    renderer->mark_armed = 0;
    renderer->mark_cb = NULL;
    renderer->mark_user_data = NULL;
    pthread_mutex_unlock(&renderer->mark_mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetVolume(
    OH_AudioRenderer *renderer, float volume)
{
    if (!renderer || volume < 0.0f || volume > 1.0f) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    renderer->volume = volume;
    apply_renderer_gain_locked(renderer);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetVolumeWithRamp(
    OH_AudioRenderer *renderer, float volume, int32_t durationMs)
{
    (void)durationMs;
    if (!renderer || volume < 0.0f || volume > 1.0f || durationMs < 0) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    renderer->volume = volume;
    apply_renderer_gain_locked(renderer);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetVolume(
    OH_AudioRenderer *renderer, float *volume)
{
    if (!renderer || !volume) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    *volume = renderer->volume;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetLoudnessGain(
    OH_AudioRenderer *renderer, float loudnessGain)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (renderer->usage != AUDIOSTREAM_USAGE_MUSIC &&
        renderer->usage != AUDIOSTREAM_USAGE_MOVIE &&
        renderer->usage != AUDIOSTREAM_USAGE_AUDIOBOOK) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (loudnessGain < OHA_MIN_LOUDNESS_DB || loudnessGain > OHA_MAX_LOUDNESS_DB) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    renderer->loudness_gain_db = loudnessGain;
    apply_renderer_gain_locked(renderer);
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLoudnessGain(
    OH_AudioRenderer *renderer, float *loudnessGain)
{
    if (!renderer || !loudnessGain) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    *loudnessGain = (renderer->usage == AUDIOSTREAM_USAGE_UNKNOWN) ? 0.0f : renderer->loudness_gain_db;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetChannelLayout(
    OH_AudioRenderer *renderer, OH_AudioChannelLayout *channelLayout)
{
    if (!renderer || !channelLayout) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *channelLayout = renderer->channel_layout;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetEffectMode(
    OH_AudioRenderer *renderer, OH_AudioStream_AudioEffectMode *effectMode)
{
    if (!renderer || !effectMode) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    *effectMode = renderer->effect_mode;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetEffectMode(
    OH_AudioRenderer *renderer, OH_AudioStream_AudioEffectMode effectMode)
{
    if (!renderer || (effectMode != EFFECT_NONE && effectMode != EFFECT_DEFAULT)) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&renderer->mutex);
    renderer->effect_mode = effectMode;
    pthread_mutex_unlock(&renderer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetRendererPrivacy(
    OH_AudioRenderer *renderer, OH_AudioStream_PrivacyType *privacy)
{
    if (!renderer || !privacy) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *privacy = renderer->privacy;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetSilentModeAndMixWithOthers(
    OH_AudioRenderer *renderer, bool on)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    atomic_store_explicit(&renderer->silent_mode, on ? 1 : 0, memory_order_release);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSilentModeAndMixWithOthers(
    OH_AudioRenderer *renderer, bool *on)
{
    if (!renderer || !on) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *on = atomic_load_explicit(&renderer->silent_mode, memory_order_acquire) != 0;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetDefaultOutputDevice(
    OH_AudioRenderer *renderer, OH_AudioDevice_Type deviceType)
{
    if (!renderer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (deviceType != AUDIO_DEVICE_TYPE_EARPIECE &&
        deviceType != AUDIO_DEVICE_TYPE_SPEAKER &&
        deviceType != AUDIO_DEVICE_TYPE_DEFAULT) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFastStatus(
    OH_AudioRenderer *renderer, OH_AudioStream_FastStatus *status)
{
    if (!renderer || !status) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&renderer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RELEASED || st == AUDIOSTREAM_STATE_INVALID) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    *status = (renderer->latency_mode == AUDIOSTREAM_LATENCY_MODE_FAST ||
               renderer->latency_mode == AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST)
                  ? AUDIOSTREAM_FASTSTATUS_FAST
                  : AUDIOSTREAM_FASTSTATUS_NORMAL;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetKeepRunning(
    OH_AudioRenderer *renderer, bool *keepRunning)
{
    if (!renderer || !keepRunning) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *keepRunning = renderer->keep_running &&
                   (renderer->latency_mode == AUDIOSTREAM_LATENCY_MODE_FAST ||
                    renderer->latency_mode == AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLatency(
    OH_AudioRenderer *renderer, OH_AudioStream_LatencyType type, int32_t *latencyMs)
{
    if (!renderer || !latencyMs) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    if (type != AUDIOSTREAM_LATENCY_TYPE_ALL &&
        type != AUDIOSTREAM_LATENCY_TYPE_SOFTWARE &&
        type != AUDIOSTREAM_LATENCY_TYPE_HARDWARE) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    int32_t ms = (renderer->cb_frames * 1000) / renderer->sampling_rate;
    if (ms < 1) {
        ms = 1;
    }
    *latencyMs = ms;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetIndependentAudioSessionStrategy(
    OH_AudioRenderer *renderer, const OH_AudioSession_Strategy *strategy, uint32_t behavior)
{
    (void)behavior;
    if (!renderer || !strategy) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&renderer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RUNNING || st == AUDIOSTREAM_STATE_RELEASED) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    return AUDIOSTREAM_SUCCESS;
}

/* ── AudioCapturer API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Start(OH_AudioCapturer *capturer)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&capturer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&capturer->state);
    if (st != AUDIOSTREAM_STATE_PREPARED &&
        st != AUDIOSTREAM_STATE_PAUSED &&
        st != AUDIOSTREAM_STATE_STOPPED) {
        pthread_mutex_unlock(&capturer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (!ma_device_is_started(&capturer->device)) {
        ma_result res = ma_device_start(&capturer->device);
        if (res != MA_SUCCESS) {
            OHA_LOGE("capturer ma_device_start failed: %d", (int)res);
            pthread_mutex_unlock(&capturer->mutex);
            return AUDIOSTREAM_ERROR_SYSTEM;
        }
    }
    atomic_store_explicit(&capturer->state, AUDIOSTREAM_STATE_RUNNING, memory_order_release);
    pthread_mutex_unlock(&capturer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Pause(OH_AudioCapturer *capturer)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&capturer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&capturer->state);
    if (st != AUDIOSTREAM_STATE_RUNNING) {
        pthread_mutex_unlock(&capturer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (ma_device_is_started(&capturer->device)) {
        ma_device_stop(&capturer->device);
    }
    atomic_store_explicit(&capturer->state, AUDIOSTREAM_STATE_PAUSED, memory_order_release);
    pthread_mutex_unlock(&capturer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Stop(OH_AudioCapturer *capturer)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&capturer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&capturer->state);
    if (st != AUDIOSTREAM_STATE_RUNNING && st != AUDIOSTREAM_STATE_PAUSED) {
        pthread_mutex_unlock(&capturer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    if (ma_device_is_started(&capturer->device)) {
        ma_device_stop(&capturer->device);
    }
    capturer->staging_len = 0;
    atomic_store_explicit(&capturer->timestamp_frames, 0, memory_order_release);
    atomic_store_explicit(&capturer->state, AUDIOSTREAM_STATE_STOPPED, memory_order_release);
    pthread_mutex_unlock(&capturer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Flush(OH_AudioCapturer *capturer)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&capturer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&capturer->state);
    if (st != AUDIOSTREAM_STATE_PREPARED &&
        st != AUDIOSTREAM_STATE_PAUSED &&
        st != AUDIOSTREAM_STATE_STOPPED) {
        pthread_mutex_unlock(&capturer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    atomic_store_explicit(&capturer->flush_requested, 1, memory_order_release);
    capturer->staging_len = 0;
    atomic_store_explicit(&capturer->timestamp_frames, 0, memory_order_release);
    pthread_mutex_unlock(&capturer->mutex);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Release(OH_AudioCapturer *capturer)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&capturer->mutex);
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load(&capturer->state);
    if (st == AUDIOSTREAM_STATE_RELEASED) {
        pthread_mutex_unlock(&capturer->mutex);
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    atomic_store_explicit(&capturer->state, AUDIOSTREAM_STATE_RELEASED, memory_order_release);
    if (capturer->device_inited) {
        if (ma_device_is_started(&capturer->device)) {
            ma_device_stop(&capturer->device);
        }
        ma_device_uninit(&capturer->device);
        capturer->device_inited = 0;
    }
    pthread_mutex_unlock(&capturer->mutex);

    pthread_mutex_destroy(&capturer->mutex);
    free(capturer->staging);
    free(capturer);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetCurrentState(
    OH_AudioCapturer *capturer, OH_AudioStream_State *state)
{
    if (!capturer || !state) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *state = (OH_AudioStream_State)atomic_load_explicit(&capturer->state, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetLatencyMode(
    OH_AudioCapturer *capturer, OH_AudioStream_LatencyMode *latencyMode)
{
    if (!capturer || !latencyMode) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *latencyMode = capturer->latency_mode;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetStreamId(
    OH_AudioCapturer *capturer, uint32_t *streamId)
{
    if (!capturer || !streamId) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *streamId = capturer->stream_id;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetSamplingRate(
    OH_AudioCapturer *capturer, int32_t *rate)
{
    if (!capturer || !rate) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *rate = capturer->sampling_rate;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetChannelCount(
    OH_AudioCapturer *capturer, int32_t *channelCount)
{
    if (!capturer || !channelCount) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *channelCount = capturer->channel_count;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetSampleFormat(
    OH_AudioCapturer *capturer, OH_AudioStream_SampleFormat *sampleFormat)
{
    if (!capturer || !sampleFormat) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *sampleFormat = capturer->sample_format;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetEncodingType(
    OH_AudioCapturer *capturer, OH_AudioStream_EncodingType *encodingType)
{
    if (!capturer || !encodingType) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *encodingType = capturer->encoding_type;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetCapturerInfo(
    OH_AudioCapturer *capturer, OH_AudioStream_SourceType *sourceType)
{
    if (!capturer || !sourceType) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *sourceType = capturer->source_type;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFrameSizeInCallback(
    OH_AudioCapturer *capturer, int32_t *frameSize)
{
    if (!capturer || !frameSize) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *frameSize = capturer->cb_frames;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetTimestamp(
    OH_AudioCapturer *capturer, clockid_t clockId, int64_t *framePosition, int64_t *timestamp)
{
    if (!capturer || clockId != CLOCK_MONOTONIC || !framePosition || !timestamp) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&capturer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RELEASED || st == AUDIOSTREAM_STATE_INVALID) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    *framePosition = (int64_t)atomic_load_explicit(&capturer->timestamp_frames, memory_order_acquire);
    int64_t ts = (int64_t)atomic_load_explicit(&capturer->last_timestamp_ns, memory_order_acquire);
    *timestamp = (ts > 0) ? ts : now_monotonic_ns();
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFramesRead(
    OH_AudioCapturer *capturer, int64_t *frames)
{
    if (!capturer || !frames) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *frames = (int64_t)atomic_load_explicit(&capturer->frames_read, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetInputDevice(
    OH_AudioCapturer *capturer, OH_AudioDevice_Type deviceType)
{
    (void)deviceType;
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetMuteHint(
    OH_AudioCapturer *capturer, bool mute)
{
    if (!capturer) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&capturer->state, memory_order_acquire);
    if (st != AUDIOSTREAM_STATE_RUNNING) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    atomic_store_explicit(&capturer->mute_hint, mute ? 1 : 0, memory_order_release);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetOverflowCount(
    OH_AudioCapturer *capturer, uint32_t *count)
{
    if (!capturer || !count) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    *count = (uint32_t)atomic_load_explicit(&capturer->overflow_count, memory_order_acquire);
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFastStatus(
    OH_AudioCapturer *capturer, OH_AudioStream_FastStatus *status)
{
    if (!capturer || !status) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&capturer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RELEASED || st == AUDIOSTREAM_STATE_INVALID) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    *status = (capturer->latency_mode == AUDIOSTREAM_LATENCY_MODE_FAST ||
               capturer->latency_mode == AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST)
                  ? AUDIOSTREAM_FASTSTATUS_FAST
                  : AUDIOSTREAM_FASTSTATUS_NORMAL;
    return AUDIOSTREAM_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_RequestPlaybackCaptureStart(
    OH_AudioCapturer *capturer, OH_AudioCapturer_OnPlaybackCaptureStartCallback callback, void *userData)
{
    if (!capturer || !callback) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_Result res = OH_AudioCapturer_Start(capturer);
    if (res == AUDIOSTREAM_SUCCESS) {
        callback(capturer, userData, AUDIOSTREAM_PLAYBACKCAPTURE_START_STATE_SUCCESS);
    } else {
        callback(capturer, userData, AUDIOSTREAM_PLAYBACKCAPTURE_START_STATE_FAILED);
    }
    return res;
}

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetIndependentAudioSessionStrategy(
    OH_AudioCapturer *capturer, const OH_AudioSession_Strategy *strategy, uint32_t behavior)
{
    (void)behavior;
    if (!capturer || !strategy) {
        return AUDIOSTREAM_ERROR_INVALID_PARAM;
    }
    OH_AudioStream_State st = (OH_AudioStream_State)atomic_load_explicit(&capturer->state, memory_order_acquire);
    if (st == AUDIOSTREAM_STATE_RUNNING || st == AUDIOSTREAM_STATE_RELEASED) {
        return AUDIOSTREAM_ERROR_ILLEGAL_STATE;
    }
    return AUDIOSTREAM_SUCCESS;
}

/* ── Device Descriptors ────────────────────────────────────────────────── */

struct OH_AudioDeviceDescriptor {
    OH_AudioDevice_Role role;
    OH_AudioDevice_Type type;
    uint32_t id;
    char name[64];
    char address[64];
    char display_name[64];
    uint32_t sample_rates[4];
    uint32_t sample_rate_count;
    uint32_t channel_counts[2];
    uint32_t channel_count_size;
    OH_AudioStream_EncodingType encoding_types[1];
    uint32_t encoding_type_count;
};

static OH_AudioDeviceDescriptor *alloc_default_descriptor(OH_AudioDevice_Role role)
{
    OH_AudioDeviceDescriptor *d = (OH_AudioDeviceDescriptor *)calloc(1, sizeof(OH_AudioDeviceDescriptor));
    if (!d) {
        return NULL;
    }
    d->role = role;
    d->type = (role == AUDIO_DEVICE_ROLE_OUTPUT) ? AUDIO_DEVICE_TYPE_SPEAKER : AUDIO_DEVICE_TYPE_MIC;
    d->id = (role == AUDIO_DEVICE_ROLE_OUTPUT) ? 1u : 2u;
    snprintf(d->name, sizeof(d->name), "%s",
             (role == AUDIO_DEVICE_ROLE_OUTPUT) ? "Speaker" : "Microphone");
    snprintf(d->address, sizeof(d->address), "local");
    snprintf(d->display_name, sizeof(d->display_name), "%s", d->name);
    d->sample_rates[0] = 44100;
    d->sample_rates[1] = 48000;
    d->sample_rates[2] = 96000;
    d->sample_rate_count = 3;
    d->channel_counts[0] = 1;
    d->channel_counts[1] = 2;
    d->channel_count_size = 2;
    d->encoding_types[0] = AUDIOSTREAM_ENCODING_TYPE_RAW;
    d->encoding_type_count = 1;
    return d;
}

static OH_AudioCommon_Result alloc_device_array(bool include_out, bool include_in,
                                                OH_AudioDeviceDescriptorArray **out)
{
    uint32_t count = (include_out ? 1u : 0u) + (include_in ? 1u : 0u);
    OH_AudioDeviceDescriptorArray *arr =
        (OH_AudioDeviceDescriptorArray *)calloc(1, sizeof(OH_AudioDeviceDescriptorArray));
    if (!arr) {
        return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
    }
    if (count > 0) {
        arr->descriptors =
            (OH_AudioDeviceDescriptor **)calloc(count, sizeof(OH_AudioDeviceDescriptor *));
        if (!arr->descriptors) {
            free(arr);
            return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
        }
        uint32_t idx = 0;
        if (include_out) {
            arr->descriptors[idx] = alloc_default_descriptor(AUDIO_DEVICE_ROLE_OUTPUT);
            if (!arr->descriptors[idx]) {
                free(arr->descriptors);
                free(arr);
                return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
            }
            idx++;
        }
        if (include_in) {
            arr->descriptors[idx] = alloc_default_descriptor(AUDIO_DEVICE_ROLE_INPUT);
            if (!arr->descriptors[idx]) {
                for (uint32_t j = 0; j < idx; j++) {
                    free(arr->descriptors[j]);
                }
                free(arr->descriptors);
                free(arr);
                return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
            }
            idx++;
        }
        arr->size = idx;
    }
    *out = arr;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

static void free_device_array(OH_AudioDeviceDescriptorArray *arr)
{
    if (!arr) {
        return;
    }
    if (arr->descriptors) {
        for (uint32_t i = 0; i < arr->size; i++) {
            free(arr->descriptors[i]);
        }
        free(arr->descriptors);
    }
    free(arr);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceRole(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, OH_AudioDevice_Role *deviceRole)
{
    if (!audioDeviceDescriptor || !deviceRole) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *deviceRole = audioDeviceDescriptor->role;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceType(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, OH_AudioDevice_Type *deviceType)
{
    if (!audioDeviceDescriptor || !deviceType) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *deviceType = audioDeviceDescriptor->type;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceId(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t *id)
{
    if (!audioDeviceDescriptor || !id) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *id = audioDeviceDescriptor->id;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceName(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **name)
{
    if (!audioDeviceDescriptor || !name) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *name = audioDeviceDescriptor->name;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceAddress(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **address)
{
    if (!audioDeviceDescriptor || !address) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *address = audioDeviceDescriptor->address;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceSampleRates(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t **sampleRates, uint32_t *size)
{
    if (!audioDeviceDescriptor || !sampleRates || !size) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *sampleRates = audioDeviceDescriptor->sample_rates;
    *size = audioDeviceDescriptor->sample_rate_count;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceChannelCounts(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t **channelCounts, uint32_t *size)
{
    if (!audioDeviceDescriptor || !channelCounts || !size) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *channelCounts = audioDeviceDescriptor->channel_counts;
    *size = audioDeviceDescriptor->channel_count_size;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceDisplayName(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **displayName)
{
    if (!audioDeviceDescriptor || !displayName) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *displayName = audioDeviceDescriptor->display_name;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceEncodingTypes(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor,
    OH_AudioStream_EncodingType **encodingTypes, uint32_t *size)
{
    if (!audioDeviceDescriptor || !encodingTypes || !size) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *encodingTypes = audioDeviceDescriptor->encoding_types;
    *size = audioDeviceDescriptor->encoding_type_count;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* ── Singleton Managers (Session, Routing, Stream, Volume, Resource) ──── */

struct OH_AudioManager { int dummy; };
struct OH_AudioSessionManager { int dummy; };
struct OH_AudioRoutingManager { int dummy; };
struct OH_AudioStreamManager { int dummy; };
struct OH_AudioVolumeManager { int dummy; };
struct OH_AudioResourceManager { int dummy; };
struct OH_AudioWorkgroup { int next_token; };
struct OH_AudioDeviceEnhanceManager { int dummy; };
struct OH_AudioDebugManager { int dummy; };

static struct OH_AudioManager g_audio_manager = {0};
static struct OH_AudioSessionManager g_session_manager = {0};
static struct OH_AudioRoutingManager g_routing_manager = {0};
static struct OH_AudioStreamManager g_stream_manager = {0};
static struct OH_AudioVolumeManager g_volume_manager = {0};
static struct OH_AudioResourceManager g_resource_manager = {0};
static struct OH_AudioDeviceEnhanceManager g_enhance_manager = {0};
static struct OH_AudioDebugManager g_debug_manager = {0};

static pthread_mutex_t g_mgr_mutex = PTHREAD_MUTEX_INITIALIZER;
static int g_session_active = 0;
static int g_session_scene_set = 0;
static OH_AudioSession_Scene g_session_scene = AUDIO_SESSION_SCENE_MEDIA;
static OH_AudioDevice_Type g_default_output_dev = AUDIO_DEVICE_TYPE_DEFAULT;
static OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory g_bt_record_cat = PREFERRED_NONE;

OHAUDIO_EXPORT OH_AudioCommon_Result OH_GetAudioManager(OH_AudioManager **audioManager)
{
    if (!audioManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *audioManager = &g_audio_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_GetAudioScene(
    OH_AudioManager *manager, OH_AudioScene *scene)
{
    if (!manager || !scene) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *scene = AUDIO_SCENE_DEFAULT;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_RegisterAudioSceneChangeCallback(
    OH_AudioManager *manager, OH_AudioManager_OnAudioSceneChangeCallback callback, void *userData)
{
    (void)userData;
    if (!manager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_UnregisterAudioSceneChangeCallback(
    OH_AudioManager *manager, OH_AudioManager_OnAudioSceneChangeCallback callback)
{
    if (!manager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* Session Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioSessionManager(
    OH_AudioSessionManager **audioSessionManager)
{
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *audioSessionManager = &g_session_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ActivateAudioSession(
    OH_AudioSessionManager *audioSessionManager, const OH_AudioSession_Strategy *strategy)
{
    if (!audioSessionManager || !strategy) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    g_session_active = 1;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_DeactivateAudioSession(
    OH_AudioSessionManager *audioSessionManager)
{
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    g_session_active = 0;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT bool OH_AudioSessionManager_IsAudioSessionActivated(
    OH_AudioSessionManager *audioSessionManager)
{
    if (!audioSessionManager) {
        return false;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    bool active = g_session_active != 0;
    pthread_mutex_unlock(&g_mgr_mutex);
    return active;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterSessionDeactivatedCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_DeactivatedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterSessionDeactivatedCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_DeactivatedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetScene(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_Scene scene)
{
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    g_session_scene = scene;
    g_session_scene_set = 1;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterStateChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_StateChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterStateChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_StateChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetDefaultOutputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Type deviceType)
{
    if (!audioSessionManager ||
        (deviceType != AUDIO_DEVICE_TYPE_EARPIECE &&
         deviceType != AUDIO_DEVICE_TYPE_SPEAKER &&
         deviceType != AUDIO_DEVICE_TYPE_DEFAULT)) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    g_default_output_dev = deviceType;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetDefaultOutputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Type *deviceType)
{
    if (!audioSessionManager || !deviceType) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    *deviceType = g_default_output_dev;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ReleaseDevices(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray)
{
    if (!audioSessionManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    free_device_array(audioDeviceDescriptorArray);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ReleaseDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDeviceDescriptor *audioDeviceDescriptor)
{
    if (!audioSessionManager || !audioDeviceDescriptor) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    free(audioDeviceDescriptor);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterCurrentOutputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentOutputDeviceChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterCurrentOutputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentOutputDeviceChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetAvailableDevices(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray)
{
    if (!audioSessionManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    bool out = (deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_OUTPUT ||
                deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_ALL ||
                deviceUsage == AUDIO_DEVICE_USAGE_CALL_OUTPUT ||
                deviceUsage == AUDIO_DEVICE_USAGE_CALL_ALL);
    bool in = (deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_INPUT ||
               deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_ALL ||
               deviceUsage == AUDIO_DEVICE_USAGE_CALL_INPUT ||
               deviceUsage == AUDIO_DEVICE_USAGE_CALL_ALL);
    if (!out && !in) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return alloc_device_array(out, in, audioDeviceDescriptorArray);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterAvailableDevicesChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioSession_AvailableDeviceChangedCallback callback)
{
    (void)deviceUsage;
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterAvailableDevicesChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_AvailableDeviceChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SelectMediaInputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDeviceDescriptor *deviceDescriptor)
{
    (void)deviceDescriptor;
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetSelectedMediaInputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDeviceDescriptor **audioDeviceDescriptor)
{
    if (!audioSessionManager || !audioDeviceDescriptor) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    OH_AudioDeviceDescriptor *d = alloc_default_descriptor(AUDIO_DEVICE_ROLE_INPUT);
    if (!d) {
        return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
    }
    *audioDeviceDescriptor = d;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetBluetoothAndNearlinkPreferredRecordCategory(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory category)
{
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    g_bt_record_cat = category;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetBluetoothAndNearlinkPreferredRecordCategory(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory *category)
{
    if (!audioSessionManager || !category) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    *category = g_bt_record_cat;
    pthread_mutex_unlock(&g_mgr_mutex);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterCurrentInputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentInputDeviceChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterCurrentInputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentInputDeviceChangedCallback callback)
{
    if (!audioSessionManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_EnableMuteSuggestionWhenMixWithOthers(
    OH_AudioSessionManager *audioSessionManager, bool enable)
{
    (void)enable;
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetCaptureMuteHint(
    OH_AudioSessionManager *audioSessionManager, bool mute)
{
    (void)mute;
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT bool OH_AudioSessionManager_IsOtherMediaPlaying(
    OH_AudioSessionManager *audioSessionManager)
{
    (void)audioSessionManager;
    return false;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetBehavior(
    OH_AudioSessionManager *audioSessionManager, uint32_t behavior)
{
    (void)behavior;
    if (!audioSessionManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&g_mgr_mutex);
    int scene_set = g_session_scene_set;
    pthread_mutex_unlock(&g_mgr_mutex);
    if (!scene_set) {
        return AUDIOCOMMON_RESULT_ERROR_ILLEGAL_STATE;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* Routing Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioRoutingManager(
    OH_AudioRoutingManager **audioRoutingManager)
{
    if (!audioRoutingManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *audioRoutingManager = &g_routing_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_IsMicBlockDetectionSupported(
    OH_AudioRoutingManager *audioRoutingManager, bool *supported)
{
    if (!audioRoutingManager || !supported) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *supported = false;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetDevices(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Flag deviceFlag,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray)
{
    if (!audioRoutingManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    if (deviceFlag != AUDIO_DEVICE_FLAG_OUTPUT &&
        deviceFlag != AUDIO_DEVICE_FLAG_INPUT &&
        deviceFlag != AUDIO_DEVICE_FLAG_ALL) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    bool out = (deviceFlag & AUDIO_DEVICE_FLAG_OUTPUT) != 0;
    bool in = (deviceFlag & AUDIO_DEVICE_FLAG_INPUT) != 0;
    return alloc_device_array(out, in, audioDeviceDescriptorArray);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetAvailableDevices(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray)
{
    if (!audioRoutingManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    bool out = (deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_OUTPUT ||
                deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_ALL ||
                deviceUsage == AUDIO_DEVICE_USAGE_CALL_OUTPUT ||
                deviceUsage == AUDIO_DEVICE_USAGE_CALL_ALL);
    bool in = (deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_INPUT ||
               deviceUsage == AUDIO_DEVICE_USAGE_MEDIA_ALL ||
               deviceUsage == AUDIO_DEVICE_USAGE_CALL_INPUT ||
               deviceUsage == AUDIO_DEVICE_USAGE_CALL_ALL);
    if (!out && !in) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return alloc_device_array(out, in, audioDeviceDescriptorArray);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetPreferredOutputDevice(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_Usage streamUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray)
{
    (void)streamUsage;
    if (!audioRoutingManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return alloc_device_array(true, false, audioDeviceDescriptorArray);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetPreferredInputDevice(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_SourceType sourceType,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray)
{
    (void)sourceType;
    if (!audioRoutingManager || !audioDeviceDescriptorArray ||
        sourceType == AUDIOSTREAM_SOURCE_TYPE_INVALID) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return alloc_device_array(false, true, audioDeviceDescriptorArray);
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterDeviceChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Flag deviceFlag,
    OH_AudioRoutingManager_OnDeviceChangedCallback callback)
{
    (void)deviceFlag;
    if (!audioRoutingManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterDeviceChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnDeviceChangedCallback callback)
{
    if (!audioRoutingManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterPreferredOutputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_Usage streamUsage,
    OH_AudioRoutingManager_OnPreferredOutputDeviceChangedCallback callback)
{
    (void)streamUsage;
    if (!audioRoutingManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterPreferredOutputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnPreferredOutputDeviceChangedCallback callback)
{
    (void)callback;
    if (!audioRoutingManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterPreferredInputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_SourceType sourceType,
    OH_AudioRoutingManager_OnPreferredInputDeviceChangedCallback callback)
{
    (void)sourceType;
    if (!audioRoutingManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterPreferredInputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnPreferredInputDeviceChangedCallback callback)
{
    (void)callback;
    if (!audioRoutingManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_SetMicBlockStatusCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnDeviceBlockStatusCallback callback, void *userData)
{
    (void)userData;
    if (!audioRoutingManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_ReleaseDevices(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray)
{
    if (!audioRoutingManager || !audioDeviceDescriptorArray) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    free_device_array(audioDeviceDescriptorArray);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* Stream Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioStreamManager(
    OH_AudioStreamManager **streamManager)
{
    if (!streamManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *streamManager = &g_stream_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioStreamManager_GetDirectPlaybackSupport(
    OH_AudioStreamManager *audioStreamManager, OH_AudioStreamInfo *streamInfo,
    OH_AudioStream_Usage usage, OH_AudioStream_DirectPlaybackMode *directPlaybackMode)
{
    (void)usage;
    if (!audioStreamManager || !streamInfo || !directPlaybackMode) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *directPlaybackMode = AUDIOSTREAM_DIRECT_PLAYBACK_NOT_SUPPORTED;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioStreamManager_IsAcousticEchoCancelerSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStream_SourceType sourceType, bool *supported)
{
    (void)sourceType;
    if (!streamManager || !supported) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *supported = false;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsFastPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage)
{
    (void)usage;
    return (streamManager != NULL && streamInfo != NULL &&
            streamInfo->encodingType == AUDIOSTREAM_ENCODING_TYPE_RAW);
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsFastRecordingSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_SourceType source)
{
    (void)source;
    return (streamManager != NULL && streamInfo != NULL &&
            streamInfo->encodingType == AUDIOSTREAM_ENCODING_TYPE_RAW);
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsIntelligentNoiseReductionEnabledForCurrentDevice(
    OH_AudioStreamManager *streamManager, OH_AudioStream_SourceType source)
{
    (void)streamManager;
    (void)source;
    return false;
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsMultichannelPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage)
{
    (void)streamManager;
    (void)streamInfo;
    (void)usage;
    return false;
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsDirectPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage)
{
    (void)streamManager;
    (void)streamInfo;
    (void)usage;
    return false;
}

OHAUDIO_EXPORT bool OH_AudioStreamManager_IsOffloadPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage)
{
    (void)streamManager;
    (void)streamInfo;
    (void)usage;
    return false;
}

/* Volume Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioVolumeManager(
    OH_AudioVolumeManager **volumeManager)
{
    if (!volumeManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *volumeManager = &g_volume_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetMaxVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *maxVolumeLevel)
{
    (void)usage;
    if (!volumeManager || !maxVolumeLevel) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *maxVolumeLevel = 15;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetMinVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *minVolumeLevel)
{
    (void)usage;
    if (!volumeManager || !minVolumeLevel) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *minVolumeLevel = 0;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *volumeLevel)
{
    (void)usage;
    if (!volumeManager || !volumeLevel) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *volumeLevel = 10;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_IsMuteByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, bool *muted)
{
    (void)usage;
    if (!volumeManager || !muted) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *muted = false;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_RegisterStreamVolumeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage,
    OH_AudioVolumeManager_OnStreamVolumeChangeCallback callback, void *userData)
{
    (void)usage;
    (void)userData;
    if (!volumeManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_UnregisterStreamVolumeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnStreamVolumeChangeCallback callback)
{
    if (!volumeManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetRingerMode(
    OH_AudioVolumeManager *volumeManager, OH_AudioRingerMode *ringerMode)
{
    if (!volumeManager || !ringerMode) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *ringerMode = AUDIO_RINGER_MODE_NORMAL;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_RegisterRingerModeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnRingerModeChangeCallback callback,
    void *userData)
{
    (void)userData;
    if (!volumeManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_UnregisterRingerModeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnRingerModeChangeCallback callback)
{
    if (!volumeManager || !callback) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* Resource Manager & Workgroup */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioResourceManager(
    OH_AudioResourceManager **resourceManager)
{
    if (!resourceManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *resourceManager = &g_resource_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioResourceManager_CreateWorkgroup(
    OH_AudioResourceManager *resourceManager, const char *name, OH_AudioWorkgroup **group)
{
    (void)name;
    if (!resourceManager || !group) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    OH_AudioWorkgroup *wg = (OH_AudioWorkgroup *)calloc(1, sizeof(OH_AudioWorkgroup));
    if (!wg) {
        return AUDIOCOMMON_RESULT_ERROR_NO_MEMORY;
    }
    wg->next_token = 1;
    *group = wg;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioResourceManager_ReleaseWorkgroup(
    OH_AudioResourceManager *resourceManager, OH_AudioWorkgroup *group)
{
    if (!resourceManager || !group) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    free(group);
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_AddCurrentThread(
    OH_AudioWorkgroup *group, int32_t *tokenId)
{
    if (!group || !tokenId) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *tokenId = group->next_token++;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_RemoveThread(
    OH_AudioWorkgroup *group, int32_t tokenId)
{
    if (!group || tokenId <= 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_Start(
    OH_AudioWorkgroup *group, uint64_t startTime, uint64_t deadlineTime)
{
    (void)startTime;
    (void)deadlineTime;
    if (!group) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_Stop(OH_AudioWorkgroup *group)
{
    if (!group) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

/* Device Enhance Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioDeviceEnhanceManager(
    OH_AudioDeviceEnhanceManager **audioDeviceEnhanceManager)
{
    if (!audioDeviceEnhanceManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *audioDeviceEnhanceManager = &g_enhance_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_IsEnhancedRoutingSupported(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, bool *supported)
{
    if (!audioDeviceEnhanceManager || !supported) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *supported = false;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectOutputDevice(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager,
    OH_AudioDeviceDescriptor *deviceDescriptor)
{
    (void)deviceDescriptor;
    if (!audioDeviceEnhanceManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_ERROR_UNSUPPORTED;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectInputDevice(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager,
    OH_AudioDeviceDescriptor *deviceDescriptor)
{
    (void)deviceDescriptor;
    if (!audioDeviceEnhanceManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_ERROR_UNSUPPORTED;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectOutputDeviceForAudioRenderer(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, OH_AudioRenderer *renderer,
    OH_AudioDeviceDescriptor *deviceDescriptor)
{
    (void)deviceDescriptor;
    if (!audioDeviceEnhanceManager || !renderer) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_ERROR_UNSUPPORTED;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectInputDeviceForAudioCapturer(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, OH_AudioCapturer *capturer,
    OH_AudioDeviceDescriptor *deviceDescriptor)
{
    (void)deviceDescriptor;
    if (!audioDeviceEnhanceManager || !capturer) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_ERROR_UNSUPPORTED;
}

/* Debug Manager */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioDebugManager(
    OH_AudioDebugManager **debugManager)
{
    if (!debugManager) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    *debugManager = &g_debug_manager;
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintAppInfo(
    OH_AudioDebugManager *debugManager, int32_t fd)
{
    if (!debugManager || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintRendererInfo(
    OH_AudioDebugManager *debugManager, OH_AudioRenderer *renderer, int32_t fd)
{
    if (!debugManager || !renderer || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintCapturerInfo(
    OH_AudioDebugManager *debugManager, OH_AudioCapturer *capturer, int32_t fd)
{
    if (!debugManager || !capturer || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintLoopbackInfo(
    OH_AudioDebugManager *debugManager, OH_AudioLoopback *loopback, int32_t fd)
{
    if (!debugManager || !loopback || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintSessionInfo(
    OH_AudioDebugManager *debugManager, OH_AudioSession *session, int32_t fd)
{
    if (!debugManager || !session || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintSuiteInfo(
    OH_AudioDebugManager *debugManager, OH_AudioSuiteEngine *audioSuiteEngine, int32_t fd)
{
    if (!debugManager || !audioSuiteEngine || fd < 0) {
        return AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM;
    }
    return AUDIOCOMMON_RESULT_SUCCESS;
}
