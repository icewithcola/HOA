/*
 * ohaudio_types.h -- OpenHarmony OHAudio C NDK ABI types & declarations for HOA.
 *
 * Mirrors the public C headers in OpenHarmony audio_framework
 * (native_audiostream_base.h, native_audiostreambuilder.h,
 *  native_audiorenderer.h, native_audiocapturer.h, native_audio_common.h,
 *  native_audio_device_base.h, native_audio_session_base.h,
 *  native_audio_manager.h, native_audio_session_manager.h,
 *  native_audio_routing_manager.h, native_audio_stream_manager.h,
 *  native_audio_volume_manager.h, native_audio_resource_manager.h,
 *  native_audio_device_enhance_manager.h, native_audio_debug_manager.h).
 */

#ifndef HOA_OHAUDIO_TYPES_H
#define HOA_OHAUDIO_TYPES_H

#include <stdbool.h>
#include <stdint.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef OHAUDIO_EXPORT
#define OHAUDIO_EXPORT __attribute__((visibility("default")))
#endif

/* ── Common & Stream Result Codes ──────────────────────────────────────── */

typedef enum {
    AUDIOSTREAM_SUCCESS = 0,
    AUDIOSTREAM_ERROR_INVALID_PARAM = 1,
    AUDIOSTREAM_ERROR_ILLEGAL_STATE = 2,
    AUDIOSTREAM_ERROR_SYSTEM = 3,
    AUDIOSTREAM_ERROR_UNSUPPORTED_FORMAT = 4
} OH_AudioStream_Result;

typedef enum {
    AUDIOCOMMON_RESULT_SUCCESS = 0,
    AUDIOCOMMON_RESULT_ERROR_INVALID_PARAM = 6800101,
    AUDIOCOMMON_RESULT_ERROR_NO_MEMORY = 6800102,
    AUDIOCOMMON_RESULT_ERROR_ILLEGAL_STATE = 6800103,
    AUDIOCOMMON_RESULT_ERROR_UNSUPPORTED = 6800104,
    AUDIOCOMMON_RESULT_ERROR_TIMEOUT = 6800105,
    AUDIOCOMMON_RESULT_ERROR_STREAM_LIMIT = 6800201,
    AUDIOCOMMON_RESULT_ERROR_SYSTEM = 6800301
} OH_AudioCommon_Result;

/* ── Channel Layout ────────────────────────────────────────────────────── */

typedef uint64_t OH_AudioChannelLayout;

#define CH_SET_FRONT_LEFT            (1ULL << 0U)
#define CH_SET_FRONT_RIGHT           (1ULL << 1U)
#define CH_SET_FRONT_CENTER          (1ULL << 2U)
#define CH_SET_LOW_FREQUENCY         (1ULL << 3U)
#define CH_SET_BACK_LEFT             (1ULL << 4U)
#define CH_SET_BACK_RIGHT            (1ULL << 5U)
#define CH_SET_FRONT_LEFT_OF_CENTER  (1ULL << 6U)
#define CH_SET_FRONT_RIGHT_OF_CENTER (1ULL << 7U)
#define CH_SET_BACK_CENTER           (1ULL << 8U)
#define CH_SET_SIDE_LEFT             (1ULL << 9U)
#define CH_SET_SIDE_RIGHT            (1ULL << 10U)
#define CH_SET_TOP_CENTER            (1ULL << 11U)
#define CH_SET_TOP_FRONT_LEFT        (1ULL << 12U)
#define CH_SET_TOP_FRONT_CENTER      (1ULL << 13U)
#define CH_SET_TOP_FRONT_RIGHT       (1ULL << 14U)
#define CH_SET_TOP_BACK_LEFT         (1ULL << 15U)
#define CH_SET_TOP_BACK_CENTER       (1ULL << 16U)
#define CH_SET_TOP_BACK_RIGHT        (1ULL << 17U)

#define CH_LAYOUT_UNKNOWN            0ULL
#define CH_LAYOUT_MONO               CH_SET_FRONT_CENTER
#define CH_LAYOUT_STEREO             (CH_SET_FRONT_LEFT | CH_SET_FRONT_RIGHT)
#define CH_LAYOUT_2POINT1            (CH_LAYOUT_STEREO | CH_SET_LOW_FREQUENCY)
#define CH_LAYOUT_SURROUND           (CH_LAYOUT_STEREO | CH_SET_FRONT_CENTER)
#define CH_LAYOUT_3POINT1            (CH_LAYOUT_SURROUND | CH_SET_LOW_FREQUENCY)
#define CH_LAYOUT_4POINT0            (CH_LAYOUT_SURROUND | CH_SET_BACK_CENTER)
#define CH_LAYOUT_QUAD               (CH_LAYOUT_STEREO | CH_SET_BACK_LEFT | CH_SET_BACK_RIGHT)
#define CH_LAYOUT_QUAD_SIDE          (CH_LAYOUT_STEREO | CH_SET_SIDE_LEFT | CH_SET_SIDE_RIGHT)
#define CH_LAYOUT_5POINT0            (CH_LAYOUT_SURROUND | CH_SET_SIDE_LEFT | CH_SET_SIDE_RIGHT)
#define CH_LAYOUT_5POINT1            (CH_LAYOUT_5POINT0 | CH_SET_LOW_FREQUENCY)
#define CH_LAYOUT_7POINT1            (CH_LAYOUT_5POINT1 | CH_SET_BACK_LEFT | CH_SET_BACK_RIGHT)

/* ── Stream Enums & Structs ────────────────────────────────────────────── */

typedef enum {
    AUDIOSTREAM_TYPE_RENDERER = 1,
    AUDIOSTREAM_TYPE_CAPTURER = 2
} OH_AudioStream_Type;

typedef enum {
    AUDIOSTREAM_SAMPLE_U8 = 0,
    AUDIOSTREAM_SAMPLE_S16LE = 1,
    AUDIOSTREAM_SAMPLE_S24LE = 2,
    AUDIOSTREAM_SAMPLE_S32LE = 3,
    AUDIOSTREAM_SAMPLE_F32LE = 4
} OH_AudioStream_SampleFormat;

typedef enum {
    AUDIOSTREAM_ENCODING_TYPE_RAW = 0,
    AUDIOSTREAM_ENCODING_TYPE_AUDIOVIVID = 1,
    AUDIOSTREAM_ENCODING_TYPE_E_AC3 = 2
} OH_AudioStream_EncodingType;

typedef struct OH_AudioStreamInfo {
    int32_t samplingRate;
    OH_AudioChannelLayout channelLayout;
    OH_AudioStream_EncodingType encodingType;
    OH_AudioStream_SampleFormat sampleFormat;
} OH_AudioStreamInfo;

typedef enum {
    AUDIOSTREAM_USAGE_UNKNOWN = 0,
    AUDIOSTREAM_USAGE_MUSIC = 1,
    AUDIOSTREAM_USAGE_VOICE_COMMUNICATION = 2,
    AUDIOSTREAM_USAGE_VOICE_ASSISTANT = 3,
    AUDIOSTREAM_USAGE_ALARM = 4,
    AUDIOSTREAM_USAGE_VOICE_MESSAGE = 5,
    AUDIOSTREAM_USAGE_RINGTONE = 6,
    AUDIOSTREAM_USAGE_NOTIFICATION = 7,
    AUDIOSTREAM_USAGE_ACCESSIBILITY = 8,
    AUDIOSTREAM_USAGE_MOVIE = 10,
    AUDIOSTREAM_USAGE_GAME = 11,
    AUDIOSTREAM_USAGE_AUDIOBOOK = 12,
    AUDIOSTREAM_USAGE_NAVIGATION = 13,
    AUDIOSTREAM_USAGE_VIDEO_COMMUNICATION = 17
} OH_AudioStream_Usage;

typedef enum {
    AUDIOSTREAM_LATENCY_MODE_NORMAL = 0,
    AUDIOSTREAM_LATENCY_MODE_FAST = 1,
    AUDIOSTREAM_LATENCY_MODE_ULTRA_FAST = 11
} OH_AudioStream_LatencyMode;

typedef enum {
    AUDIOSTREAM_DIRECT_PLAYBACK_NOT_SUPPORTED = 0,
    AUDIOSTREAM_DIRECT_PLAYBACK_BITSTREAM_SUPPORTED = 1,
    AUDIOSTREAM_DIRECT_PLAYBACK_PCM_SUPPORTED = 2
} OH_AudioStream_DirectPlaybackMode;

typedef enum {
    AUDIOSTREAM_VOLUMEMODE_SYSTEM_GLOBAL = 0,
    AUDIOSTREAM_VOLUMEMODE_APP_INDIVIDUAL = 1
} OH_AudioStream_VolumeMode;

typedef enum {
    AUDIOSTREAM_EVENT_ROUTING_CHANGED = 0
} OH_AudioStream_Event;

typedef enum {
    AUDIOSTREAM_STATE_INVALID = -1,
    AUDIOSTREAM_STATE_NEW = 0,
    AUDIOSTREAM_STATE_PREPARED = 1,
    AUDIOSTREAM_STATE_RUNNING = 2,
    AUDIOSTREAM_STATE_STOPPED = 3,
    AUDIOSTREAM_STATE_RELEASED = 4,
    AUDIOSTREAM_STATE_PAUSED = 5
} OH_AudioStream_State;

typedef enum {
    AUDIOSTREAM_INTERRUPT_FORCE = 0,
    AUDIOSTREAM_INTERRUPT_SHARE = 1
} OH_AudioInterrupt_ForceType;

typedef enum {
    AUDIOSTREAM_INTERRUPT_HINT_NONE = 0,
    AUDIOSTREAM_INTERRUPT_HINT_RESUME = 1,
    AUDIOSTREAM_INTERRUPT_HINT_PAUSE = 2,
    AUDIOSTREAM_INTERRUPT_HINT_STOP = 3,
    AUDIOSTREAM_INTERRUPT_HINT_DUCK = 4,
    AUDIOSTREAM_INTERRUPT_HINT_UNDUCK = 5,
    AUDIOSTREAM_INTERRUPT_HINT_MUTE = 6,
    AUDIOSTREAM_INTERRUPT_HINT_UNMUTE = 7
} OH_AudioInterrupt_Hint;

typedef enum {
    AUDIOSTREAM_SOURCE_TYPE_INVALID = -1,
    AUDIOSTREAM_SOURCE_TYPE_MIC = 0,
    AUDIOSTREAM_SOURCE_TYPE_VOICE_RECOGNITION = 1,
    AUDIOSTREAM_SOURCE_TYPE_PLAYBACK_CAPTURE = 2,
    AUDIOSTREAM_SOURCE_TYPE_VOICE_CALL = 4,
    AUDIOSTREAM_SOURCE_TYPE_VOICE_COMMUNICATION = 7,
    AUDIOSTREAM_SOURCE_TYPE_VOICE_MESSAGE = 10,
    AUDIOSTREAM_SOURCE_TYPE_CAMCORDER = 13,
    AUDIOSTREAM_SOURCE_TYPE_UNPROCESSED = 14,
    AUDIOSTREAM_SOURCE_TYPE_LIVE = 17
} OH_AudioStream_SourceType;

typedef enum {
    AUDIOSTREAM_INTERRUPT_MODE_SHARE = 0,
    AUDIOSTREAM_INTERRUPT_MODE_INDEPENDENT = 1
} OH_AudioInterrupt_Mode;

typedef enum {
    EFFECT_NONE = 0,
    EFFECT_DEFAULT = 1
} OH_AudioStream_AudioEffectMode;

typedef enum {
    AUDIOSTREAM_FASTSTATUS_NORMAL = 0,
    AUDIOSTREAM_FASTSTATUS_FAST = 1
} OH_AudioStream_FastStatus;

typedef enum {
    REASON_UNKNOWN = 0,
    REASON_NEW_DEVICE_AVAILABLE = 1,
    REASON_OLD_DEVICE_UNAVAILABLE = 2,
    REASON_OVERRODE = 3,
    REASON_SESSION_ACTIVATED = 4,
    REASON_STREAM_PRIORITY_CHANGED = 5
} OH_AudioStream_DeviceChangeReason;

typedef enum {
    AUDIO_STREAM_PRIVACY_TYPE_PUBLIC = 0,
    AUDIO_STREAM_PRIVACY_TYPE_PRIVATE = 1,
    AUDIO_STREAM_PRIVACY_TYPE_SHARED = 2
} OH_AudioStream_PrivacyType;

typedef enum {
    AUDIO_DATA_CALLBACK_RESULT_INVALID = -1,
    AUDIO_DATA_CALLBACK_RESULT_VALID = 0
} OH_AudioData_Callback_Result;

typedef enum {
    AUDIOSTREAM_LATENCY_TYPE_ALL = 0,
    AUDIOSTREAM_LATENCY_TYPE_SOFTWARE = 1,
    AUDIOSTREAM_LATENCY_TYPE_HARDWARE = 2
} OH_AudioStream_LatencyType;

typedef enum {
    AUDIOSTREAM_PLAYBACKCAPTURE_MODE_DEFAULT = 0x0,
    AUDIOSTREAM_PLAYBACKCAPTURE_MODE_MEDIA = 0x1,
    AUDIOSTREAM_PLAYBACKCAPTURE_MODE_EXCLUDING_SELF = 0x8000
} OH_AudioStream_PlaybackCaptureMode;

typedef enum {
    AUDIOSTREAM_PLAYBACKCAPTURE_START_STATE_SUCCESS = 0,
    AUDIOSTREAM_PLAYBACKCAPTURE_START_STATE_FAILED = 1,
    AUDIOSTREAM_PLAYBACKCAPTURE_START_STATE_NOT_AUTHORIZED = 2
} OH_AudioStream_PlaybackCaptureStartState;

/* ── Device / Scene / Session Enums & Structs ──────────────────────────── */

typedef enum {
    AUDIO_SCENE_DEFAULT = 0,
    AUDIO_SCENE_RINGING = 1,
    AUDIO_SCENE_PHONE_CALL = 2,
    AUDIO_SCENE_VOICE_CHAT = 3
} OH_AudioScene;

typedef enum {
    AUDIO_RINGER_MODE_SILENT = 0,
    AUDIO_RINGER_MODE_VIBRATE = 1,
    AUDIO_RINGER_MODE_NORMAL = 2
} OH_AudioRingerMode;

typedef enum {
    AUDIO_DEVICE_CHANGE_TYPE_CONNECT = 0,
    AUDIO_DEVICE_CHANGE_TYPE_DISCONNECT = 1
} OH_AudioDevice_ChangeType;

typedef enum {
    AUDIO_DEVICE_ROLE_INPUT = 1,
    AUDIO_DEVICE_ROLE_OUTPUT = 2
} OH_AudioDevice_Role;

typedef enum {
    AUDIO_DEVICE_TYPE_INVALID = 0,
    AUDIO_DEVICE_TYPE_EARPIECE = 1,
    AUDIO_DEVICE_TYPE_SPEAKER = 2,
    AUDIO_DEVICE_TYPE_WIRED_HEADSET = 3,
    AUDIO_DEVICE_TYPE_WIRED_HEADPHONES = 4,
    AUDIO_DEVICE_TYPE_BLUETOOTH_SCO = 7,
    AUDIO_DEVICE_TYPE_BLUETOOTH_A2DP = 8,
    AUDIO_DEVICE_TYPE_MIC = 15,
    AUDIO_DEVICE_TYPE_USB_HEADSET = 22,
    AUDIO_DEVICE_TYPE_DISPLAY_PORT = 23,
    AUDIO_DEVICE_TYPE_REMOTE_CAST = 24,
    AUDIO_DEVICE_TYPE_USB_DEVICE = 25,
    AUDIO_DEVICE_TYPE_ACCESSORY = 26,
    AUDIO_DEVICE_TYPE_HDMI = 27,
    AUDIO_DEVICE_TYPE_LINE_DIGITAL = 28,
    AUDIO_DEVICE_TYPE_REMOTE_DAUDIO = 29,
    AUDIO_DEVICE_TYPE_HEARING_AID = 30,
    AUDIO_DEVICE_TYPE_NEARLINK = 31,
    AUDIO_DEVICE_TYPE_WIRED_MICIN = 1002,
    AUDIO_DEVICE_TYPE_DEFAULT = 1000
} OH_AudioDevice_Type;

typedef enum {
    AUDIO_DEVICE_FLAG_NONE = 0,
    AUDIO_DEVICE_FLAG_OUTPUT = 1,
    AUDIO_DEVICE_FLAG_INPUT = 2,
    AUDIO_DEVICE_FLAG_ALL = 3
} OH_AudioDevice_Flag;

typedef enum {
    AUDIO_DEVICE_USAGE_MEDIA_OUTPUT = 1,
    AUDIO_DEVICE_USAGE_MEDIA_INPUT = 2,
    AUDIO_DEVICE_USAGE_MEDIA_ALL = 3,
    AUDIO_DEVICE_USAGE_CALL_OUTPUT = 4,
    AUDIO_DEVICE_USAGE_CALL_INPUT = 8,
    AUDIO_DEVICE_USAGE_CALL_ALL = 12
} OH_AudioDevice_Usage;

typedef enum {
    AUDIO_DEVICE_UNBLOCKED = 0,
    AUDIO_DEVICE_BLOCKED = 1
} OH_AudioDevice_BlockStatus;

typedef enum {
    DEFAULT = 0x00000000,
    MUTE_WHEN_INTERRUPTED = 0x00000002
} OH_AudioSession_BehaviorFlags;

typedef enum {
    CONCURRENCY_DEFAULT = 0,
    CONCURRENCY_MIX_WITH_OTHERS = 1,
    CONCURRENCY_DUCK_OTHERS = 2,
    CONCURRENCY_PAUSE_OTHERS = 3
} OH_AudioSession_ConcurrencyMode;

typedef struct OH_AudioSession_Strategy {
    OH_AudioSession_ConcurrencyMode concurrencyMode;
} OH_AudioSession_Strategy;

typedef enum {
    AUDIO_SESSION_SCENE_MEDIA = 0,
    AUDIO_SESSION_SCENE_GAME = 1,
    AUDIO_SESSION_SCENE_VOICE_COMMUNICATION = 2
} OH_AudioSession_Scene;

typedef enum {
    AUDIO_SESSION_STATE_CHANGE_HINT_RESUME = 0,
    AUDIO_SESSION_STATE_CHANGE_HINT_PAUSE = 1,
    AUDIO_SESSION_STATE_CHANGE_HINT_STOP = 2,
    AUDIO_SESSION_STATE_CHANGE_HINT_TIME_OUT_STOP = 3,
    AUDIO_SESSION_STATE_CHANGE_HINT_DUCK = 4,
    AUDIO_SESSION_STATE_CHANGE_HINT_UNDUCK = 5,
    AUDIO_SESSION_STATE_CHANGE_HINT_MUTE_SUGGESTION = 6,
    AUDIO_SESSION_STATE_CHANGE_HINT_UNMUTE_SUGGESTION = 7,
    AUDIO_SESSION_STATE_CHANGE_HINT_MUTE = 8,
    AUDIO_SESSION_STATE_CHANGE_HINT_UNMUTE = 9
} OH_AudioSession_StateChangeHint;

typedef enum {
    DEVICE_CHANGE_RECOMMEND_TO_CONTINUE = 0,
    DEVICE_CHANGE_RECOMMEND_TO_STOP = 1
} OH_AudioSession_OutputDeviceChangeRecommendedAction;

typedef enum {
    DEACTIVATED_LOWER_PRIORITY = 0,
    DEACTIVATED_TIMEOUT = 1
} OH_AudioSession_DeactivatedReason;

typedef enum {
    PREFERRED_NONE = 0,
    PREFERRED_DEFAULT = 1,
    PREFERRED_LOW_LATENCY = 2,
    PREFERRED_HIGH_QUALITY = 3
} OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory;

typedef struct OH_AudioSession_DeactivatedEvent {
    OH_AudioSession_DeactivatedReason reason;
} OH_AudioSession_DeactivatedEvent;

typedef struct OH_AudioSession_StateChangedEvent {
    OH_AudioSession_StateChangeHint stateChangeHint;
} OH_AudioSession_StateChangedEvent;

/* ── Opaque Handle Typedefs ────────────────────────────────────────────── */

typedef struct OH_AudioStreamBuilderStruct OH_AudioStreamBuilder;
typedef struct OH_AudioRendererStruct OH_AudioRenderer;
typedef struct OH_AudioCapturerStruct OH_AudioCapturer;
typedef struct OH_AudioDeviceDescriptor OH_AudioDeviceDescriptor;
typedef struct OH_AudioManager OH_AudioManager;
typedef struct OH_AudioSessionManager OH_AudioSessionManager;
typedef struct OH_AudioRoutingManager OH_AudioRoutingManager;
typedef struct OH_AudioStreamManager OH_AudioStreamManager;
typedef struct OH_AudioVolumeManager OH_AudioVolumeManager;
typedef struct OH_AudioResourceManager OH_AudioResourceManager;
typedef struct OH_AudioWorkgroup OH_AudioWorkgroup;
typedef struct OH_AudioDeviceEnhanceManager OH_AudioDeviceEnhanceManager;
typedef struct OH_AudioDebugManager OH_AudioDebugManager;
typedef struct OH_AudioLoopbackStruct OH_AudioLoopback;
typedef struct OH_AudioSessionStruct OH_AudioSession;
typedef struct OH_AudioSuiteEngineStruct OH_AudioSuiteEngine;

typedef struct OH_AudioDeviceDescriptorArray {
    uint32_t size;
    OH_AudioDeviceDescriptor **descriptors;
} OH_AudioDeviceDescriptorArray;

/* ── Callback Typedefs ─────────────────────────────────────────────────── */

typedef struct OH_AudioRenderer_Callbacks_Struct {
    int32_t (*OH_AudioRenderer_OnWriteData)(
        OH_AudioRenderer *renderer, void *userData, void *buffer, int32_t length);
    int32_t (*OH_AudioRenderer_OnStreamEvent)(
        OH_AudioRenderer *renderer, void *userData, OH_AudioStream_Event event);
    int32_t (*OH_AudioRenderer_OnInterruptEvent)(
        OH_AudioRenderer *renderer, void *userData,
        OH_AudioInterrupt_ForceType type, OH_AudioInterrupt_Hint hint);
    int32_t (*OH_AudioRenderer_OnError)(
        OH_AudioRenderer *renderer, void *userData, OH_AudioStream_Result error);
} OH_AudioRenderer_Callbacks;

typedef struct OH_AudioCapturer_Callbacks_Struct {
    int32_t (*OH_AudioCapturer_OnReadData)(
        OH_AudioCapturer *capturer, void *userData, void *buffer, int32_t length);
    int32_t (*OH_AudioCapturer_OnStreamEvent)(
        OH_AudioCapturer *capturer, void *userData, OH_AudioStream_Event event);
    int32_t (*OH_AudioCapturer_OnInterruptEvent)(
        OH_AudioCapturer *capturer, void *userData,
        OH_AudioInterrupt_ForceType type, OH_AudioInterrupt_Hint hint);
    int32_t (*OH_AudioCapturer_OnError)(
        OH_AudioCapturer *capturer, void *userData, OH_AudioStream_Result error);
} OH_AudioCapturer_Callbacks;

typedef void (*OH_AudioRenderer_OutputDeviceChangeCallback)(
    OH_AudioRenderer *renderer, void *userData, OH_AudioStream_DeviceChangeReason reason);
typedef void (*OH_AudioRenderer_OnMarkReachedCallback)(
    OH_AudioRenderer *renderer, uint32_t samplePos, void *userData);
typedef int32_t (*OH_AudioRenderer_WriteDataWithMetadataCallback)(
    OH_AudioRenderer *renderer, void *userData,
    void *audioData, int32_t audioDataSize, void *metadata, int32_t metadataSize);
typedef OH_AudioData_Callback_Result (*OH_AudioRenderer_OnWriteDataCallback)(
    OH_AudioRenderer *renderer, void *userData, void *audioData, int32_t audioDataSize);
typedef int32_t (*OH_AudioRenderer_OnWriteDataCallbackAdvanced)(
    OH_AudioRenderer *renderer, void *userData, void *audioData, int32_t audioDataSize);
typedef void (*OH_AudioRenderer_OnInterruptCallback)(
    OH_AudioRenderer *renderer, void *userData,
    OH_AudioInterrupt_ForceType type, OH_AudioInterrupt_Hint hint);
typedef void (*OH_AudioRenderer_OnErrorCallback)(
    OH_AudioRenderer *renderer, void *userData, OH_AudioStream_Result error);
typedef void (*OH_AudioRenderer_OnFastStatusChange)(
    OH_AudioRenderer *renderer, void *userData, OH_AudioStream_FastStatus status);

typedef void (*OH_AudioCapturer_OnReadDataCallback)(
    OH_AudioCapturer *capturer, void *userData, void *audioData, int32_t audioDataSize);
typedef void (*OH_AudioCapturer_OnDeviceChangeCallback)(
    OH_AudioCapturer *capturer, void *userData, OH_AudioDeviceDescriptorArray *deviceArray);
typedef void (*OH_AudioCapturer_OnInterruptCallback)(
    OH_AudioCapturer *capturer, void *userData,
    OH_AudioInterrupt_ForceType type, OH_AudioInterrupt_Hint hint);
typedef void (*OH_AudioCapturer_OnErrorCallback)(
    OH_AudioCapturer *capturer, void *userData, OH_AudioStream_Result error);
typedef void (*OH_AudioCapturer_OnFastStatusChange)(
    OH_AudioCapturer *capturer, void *userData, OH_AudioStream_FastStatus status);
typedef void (*OH_AudioCapturer_OnPlaybackCaptureStartCallback)(
    OH_AudioCapturer *capturer, void *userData, OH_AudioStream_PlaybackCaptureStartState stateCode);

typedef void (*OH_AudioManager_OnAudioSceneChangeCallback)(void *userData, OH_AudioScene scene);
typedef void (*OH_AudioSession_StateChangedCallback)(OH_AudioSession_StateChangedEvent event);
typedef void (*OH_AudioSession_AvailableDeviceChangedCallback)(
    OH_AudioDevice_ChangeType type, OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);
typedef void (*OH_AudioSession_CurrentInputDeviceChangedCallback)(
    OH_AudioDeviceDescriptorArray *devices, OH_AudioStream_DeviceChangeReason changeReason);
typedef void (*OH_AudioSession_CurrentOutputDeviceChangedCallback)(
    OH_AudioDeviceDescriptorArray *devices, OH_AudioStream_DeviceChangeReason changeReason,
    OH_AudioSession_OutputDeviceChangeRecommendedAction recommendedAction);
typedef int32_t (*OH_AudioSession_DeactivatedCallback)(OH_AudioSession_DeactivatedEvent event);

typedef int32_t (*OH_AudioRoutingManager_OnDeviceChangedCallback)(
    OH_AudioDevice_ChangeType type, OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);
typedef int32_t (*OH_AudioRoutingManager_OnPreferredOutputDeviceChangedCallback)(
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);
typedef int32_t (*OH_AudioRoutingManager_OnPreferredInputDeviceChangedCallback)(
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);
typedef void (*OH_AudioRoutingManager_OnDeviceBlockStatusCallback)(
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray,
    OH_AudioDevice_BlockStatus status, void *userData);

typedef void (*OH_AudioVolumeManager_OnStreamVolumeChangeCallback)(
    void *userData, OH_AudioStream_Usage usage, int32_t volumeLevel, bool updateUi);
typedef void (*OH_AudioVolumeManager_OnRingerModeChangeCallback)(
    void *userData, OH_AudioRingerMode ringerMode);

/* ── StreamBuilder API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_Create(
    OH_AudioStreamBuilder **builder, OH_AudioStream_Type type);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_Destroy(
    OH_AudioStreamBuilder *builder);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetSamplingRate(
    OH_AudioStreamBuilder *builder, int32_t rate);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetChannelCount(
    OH_AudioStreamBuilder *builder, int32_t channelCount);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetSampleFormat(
    OH_AudioStreamBuilder *builder, OH_AudioStream_SampleFormat format);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetEncodingType(
    OH_AudioStreamBuilder *builder, OH_AudioStream_EncodingType encodingType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetLatencyMode(
    OH_AudioStreamBuilder *builder, OH_AudioStream_LatencyMode latencyMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetChannelLayout(
    OH_AudioStreamBuilder *builder, OH_AudioChannelLayout channelLayout);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInfo(
    OH_AudioStreamBuilder *builder, OH_AudioStream_Usage usage);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetVolumeMode(
    OH_AudioStreamBuilder *builder, OH_AudioStream_VolumeMode volumeMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerInfo(
    OH_AudioStreamBuilder *builder, OH_AudioStream_SourceType sourceType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_Callbacks callbacks, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererOutputDeviceChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OutputDeviceChangeCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_Callbacks callbacks, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_GenerateRenderer(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer **audioRenderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_GenerateCapturer(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer **audioCapturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetFrameSizeInCallback(
    OH_AudioStreamBuilder *builder, int32_t frameSize);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererPrivacy(
    OH_AudioStreamBuilder *builder, OH_AudioStream_PrivacyType privacy);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInterruptMode(
    OH_AudioStreamBuilder *builder, OH_AudioInterrupt_Mode mode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetWriteDataWithMetadataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_WriteDataWithMetadataCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererWriteDataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnWriteDataCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererWriteDataCallbackAdvanced(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnWriteDataCallbackAdvanced callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererInterruptCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnInterruptCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererErrorCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnErrorCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerReadDataCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnReadDataCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerDeviceChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnDeviceChangeCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerInterruptCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnInterruptCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerErrorCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnErrorCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerWillMuteWhenInterrupted(
    OH_AudioStreamBuilder *builder, bool muteWhenInterrupted);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererFastStatusChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioRenderer_OnFastStatusChange callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerFastStatusChangeCallback(
    OH_AudioStreamBuilder *builder, OH_AudioCapturer_OnFastStatusChange callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetCapturerLoopbackEffectEnabled(
    OH_AudioStreamBuilder *builder, bool enabled);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetRendererKeepRunning(
    OH_AudioStreamBuilder *builder, bool keepRunning);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioStreamBuilder_SetPlaybackCaptureMode(
    OH_AudioStreamBuilder *builder, uint32_t mode);

/* ── AudioRenderer API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Release(OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Start(OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Pause(OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Stop(OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_Flush(OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetCurrentState(
    OH_AudioRenderer *renderer, OH_AudioStream_State *state);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSamplingRate(
    OH_AudioRenderer *renderer, int32_t *rate);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetStreamId(
    OH_AudioRenderer *renderer, uint32_t *streamId);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetChannelCount(
    OH_AudioRenderer *renderer, int32_t *channelCount);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSampleFormat(
    OH_AudioRenderer *renderer, OH_AudioStream_SampleFormat *sampleFormat);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLatencyMode(
    OH_AudioRenderer *renderer, OH_AudioStream_LatencyMode *latencyMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetRendererInfo(
    OH_AudioRenderer *renderer, OH_AudioStream_Usage *usage);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetEncodingType(
    OH_AudioRenderer *renderer, OH_AudioStream_EncodingType *encodingType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFramesWritten(
    OH_AudioRenderer *renderer, int64_t *frames);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetTimestamp(
    OH_AudioRenderer *renderer, clockid_t clockId, int64_t *framePosition, int64_t *timestamp);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetAudioTimestampInfo(
    OH_AudioRenderer *renderer, int64_t *framePosition, int64_t *timestamp);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFrameSizeInCallback(
    OH_AudioRenderer *renderer, int32_t *frameSize);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSpeed(
    OH_AudioRenderer *renderer, float *speed);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetSpeed(
    OH_AudioRenderer *renderer, float speed);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetUnderflowCount(
    OH_AudioRenderer *renderer, uint32_t *count);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetMarkPosition(
    OH_AudioRenderer *renderer, uint32_t samplePos,
    OH_AudioRenderer_OnMarkReachedCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_CancelMark(
    OH_AudioRenderer *renderer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetVolume(
    OH_AudioRenderer *renderer, float volume);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetVolumeWithRamp(
    OH_AudioRenderer *renderer, float volume, int32_t durationMs);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetLoudnessGain(
    OH_AudioRenderer *renderer, float loudnessGain);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLoudnessGain(
    OH_AudioRenderer *renderer, float *loudnessGain);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetVolume(
    OH_AudioRenderer *renderer, float *volume);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetChannelLayout(
    OH_AudioRenderer *renderer, OH_AudioChannelLayout *channelLayout);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetEffectMode(
    OH_AudioRenderer *renderer, OH_AudioStream_AudioEffectMode *effectMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetEffectMode(
    OH_AudioRenderer *renderer, OH_AudioStream_AudioEffectMode effectMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetRendererPrivacy(
    OH_AudioRenderer *renderer, OH_AudioStream_PrivacyType *privacy);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetSilentModeAndMixWithOthers(
    OH_AudioRenderer *renderer, bool on);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetSilentModeAndMixWithOthers(
    OH_AudioRenderer *renderer, bool *on);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetDefaultOutputDevice(
    OH_AudioRenderer *renderer, OH_AudioDevice_Type deviceType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetFastStatus(
    OH_AudioRenderer *renderer, OH_AudioStream_FastStatus *status);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetKeepRunning(
    OH_AudioRenderer *renderer, bool *keepRunning);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_GetLatency(
    OH_AudioRenderer *renderer, OH_AudioStream_LatencyType type, int32_t *latencyMs);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioRenderer_SetIndependentAudioSessionStrategy(
    OH_AudioRenderer *renderer, const OH_AudioSession_Strategy *strategy, uint32_t behavior);

/* ── AudioCapturer API ─────────────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Release(OH_AudioCapturer *capturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Start(OH_AudioCapturer *capturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Pause(OH_AudioCapturer *capturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Stop(OH_AudioCapturer *capturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_Flush(OH_AudioCapturer *capturer);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetCurrentState(
    OH_AudioCapturer *capturer, OH_AudioStream_State *state);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetLatencyMode(
    OH_AudioCapturer *capturer, OH_AudioStream_LatencyMode *latencyMode);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetStreamId(
    OH_AudioCapturer *capturer, uint32_t *streamId);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetSamplingRate(
    OH_AudioCapturer *capturer, int32_t *rate);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetChannelCount(
    OH_AudioCapturer *capturer, int32_t *channelCount);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetSampleFormat(
    OH_AudioCapturer *capturer, OH_AudioStream_SampleFormat *sampleFormat);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetEncodingType(
    OH_AudioCapturer *capturer, OH_AudioStream_EncodingType *encodingType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetCapturerInfo(
    OH_AudioCapturer *capturer, OH_AudioStream_SourceType *sourceType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFrameSizeInCallback(
    OH_AudioCapturer *capturer, int32_t *frameSize);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetTimestamp(
    OH_AudioCapturer *capturer, clockid_t clockId, int64_t *framePosition, int64_t *timestamp);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFramesRead(
    OH_AudioCapturer *capturer, int64_t *frames);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetInputDevice(
    OH_AudioCapturer *capturer, OH_AudioDevice_Type deviceType);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetMuteHint(
    OH_AudioCapturer *capturer, bool mute);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetOverflowCount(
    OH_AudioCapturer *capturer, uint32_t *count);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_GetFastStatus(
    OH_AudioCapturer *capturer, OH_AudioStream_FastStatus *status);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_RequestPlaybackCaptureStart(
    OH_AudioCapturer *capturer, OH_AudioCapturer_OnPlaybackCaptureStartCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioStream_Result OH_AudioCapturer_SetIndependentAudioSessionStrategy(
    OH_AudioCapturer *capturer, const OH_AudioSession_Strategy *strategy, uint32_t behavior);

/* ── AudioDeviceDescriptor API ─────────────────────────────────────────── */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceRole(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, OH_AudioDevice_Role *deviceRole);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceType(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, OH_AudioDevice_Type *deviceType);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceId(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t *id);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceName(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **name);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceAddress(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **address);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceSampleRates(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t **sampleRates, uint32_t *size);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceChannelCounts(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, uint32_t **channelCounts, uint32_t *size);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceDisplayName(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor, char **displayName);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceDescriptor_GetDeviceEncodingTypes(
    OH_AudioDeviceDescriptor *audioDeviceDescriptor,
    OH_AudioStream_EncodingType **encodingTypes, uint32_t *size);

/* ── AudioManager / Session / Routing / Stream / Volume / Resource ─────── */

OHAUDIO_EXPORT OH_AudioCommon_Result OH_GetAudioManager(OH_AudioManager **audioManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_GetAudioScene(
    OH_AudioManager *manager, OH_AudioScene *scene);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_RegisterAudioSceneChangeCallback(
    OH_AudioManager *manager, OH_AudioManager_OnAudioSceneChangeCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_UnregisterAudioSceneChangeCallback(
    OH_AudioManager *manager, OH_AudioManager_OnAudioSceneChangeCallback callback);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioSessionManager(
    OH_AudioSessionManager **audioSessionManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ActivateAudioSession(
    OH_AudioSessionManager *audioSessionManager, const OH_AudioSession_Strategy *strategy);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_DeactivateAudioSession(
    OH_AudioSessionManager *audioSessionManager);
OHAUDIO_EXPORT bool OH_AudioSessionManager_IsAudioSessionActivated(
    OH_AudioSessionManager *audioSessionManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterSessionDeactivatedCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_DeactivatedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterSessionDeactivatedCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_DeactivatedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetScene(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_Scene scene);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterStateChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_StateChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterStateChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioSession_StateChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetDefaultOutputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Type deviceType);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetDefaultOutputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Type *deviceType);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ReleaseDevices(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_ReleaseDevice(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioDeviceDescriptor *audioDeviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterCurrentOutputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentOutputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterCurrentOutputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentOutputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetAvailableDevices(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterAvailableDevicesChangeCallback(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioSession_AvailableDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterAvailableDevicesChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_AvailableDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SelectMediaInputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDeviceDescriptor *deviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetSelectedMediaInputDevice(
    OH_AudioSessionManager *audioSessionManager, OH_AudioDeviceDescriptor **audioDeviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetBluetoothAndNearlinkPreferredRecordCategory(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory category);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_GetBluetoothAndNearlinkPreferredRecordCategory(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_BluetoothAndNearlinkPreferredRecordCategory *category);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_RegisterCurrentInputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentInputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_UnregisterCurrentInputDeviceChangeCallback(
    OH_AudioSessionManager *audioSessionManager,
    OH_AudioSession_CurrentInputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_EnableMuteSuggestionWhenMixWithOthers(
    OH_AudioSessionManager *audioSessionManager, bool enable);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetCaptureMuteHint(
    OH_AudioSessionManager *audioSessionManager, bool mute);
OHAUDIO_EXPORT bool OH_AudioSessionManager_IsOtherMediaPlaying(
    OH_AudioSessionManager *audioSessionManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioSessionManager_SetBehavior(
    OH_AudioSessionManager *audioSessionManager, uint32_t behavior);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioRoutingManager(
    OH_AudioRoutingManager **audioRoutingManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_IsMicBlockDetectionSupported(
    OH_AudioRoutingManager *audioRoutingManager, bool *supported);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetDevices(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Flag deviceFlag,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetAvailableDevices(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Usage deviceUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetPreferredOutputDevice(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_Usage streamUsage,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_GetPreferredInputDevice(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_SourceType sourceType,
    OH_AudioDeviceDescriptorArray **audioDeviceDescriptorArray);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterDeviceChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioDevice_Flag deviceFlag,
    OH_AudioRoutingManager_OnDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterDeviceChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterPreferredOutputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_Usage streamUsage,
    OH_AudioRoutingManager_OnPreferredOutputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterPreferredOutputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnPreferredOutputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_RegisterPreferredInputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager, OH_AudioStream_SourceType sourceType,
    OH_AudioRoutingManager_OnPreferredInputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_UnregisterPreferredInputDevicesChangeCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnPreferredInputDeviceChangedCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_SetMicBlockStatusCallback(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioRoutingManager_OnDeviceBlockStatusCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioRoutingManager_ReleaseDevices(
    OH_AudioRoutingManager *audioRoutingManager,
    OH_AudioDeviceDescriptorArray *audioDeviceDescriptorArray);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioStreamManager(
    OH_AudioStreamManager **streamManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioStreamManager_GetDirectPlaybackSupport(
    OH_AudioStreamManager *audioStreamManager, OH_AudioStreamInfo *streamInfo,
    OH_AudioStream_Usage usage, OH_AudioStream_DirectPlaybackMode *directPlaybackMode);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioStreamManager_IsAcousticEchoCancelerSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStream_SourceType sourceType, bool *supported);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsFastPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsFastRecordingSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_SourceType source);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsIntelligentNoiseReductionEnabledForCurrentDevice(
    OH_AudioStreamManager *streamManager, OH_AudioStream_SourceType source);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsMultichannelPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsDirectPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage);
OHAUDIO_EXPORT bool OH_AudioStreamManager_IsOffloadPlaybackSupported(
    OH_AudioStreamManager *streamManager, OH_AudioStreamInfo *streamInfo, OH_AudioStream_Usage usage);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioVolumeManager(
    OH_AudioVolumeManager **volumeManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetMaxVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *maxVolumeLevel);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetMinVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *minVolumeLevel);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetVolumeByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, int32_t *volumeLevel);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_IsMuteByUsage(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage, bool *muted);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_RegisterStreamVolumeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioStream_Usage usage,
    OH_AudioVolumeManager_OnStreamVolumeChangeCallback callback, void *userData);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_UnregisterStreamVolumeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnStreamVolumeChangeCallback callback);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_GetRingerMode(
    OH_AudioVolumeManager *volumeManager, OH_AudioRingerMode *ringerMode);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_RegisterRingerModeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnRingerModeChangeCallback callback,
    void *userData);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioVolumeManager_UnregisterRingerModeChangeCallback(
    OH_AudioVolumeManager *volumeManager, OH_AudioVolumeManager_OnRingerModeChangeCallback callback);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioResourceManager(
    OH_AudioResourceManager **resourceManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioResourceManager_CreateWorkgroup(
    OH_AudioResourceManager *resourceManager, const char *name, OH_AudioWorkgroup **group);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioResourceManager_ReleaseWorkgroup(
    OH_AudioResourceManager *resourceManager, OH_AudioWorkgroup *group);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_AddCurrentThread(
    OH_AudioWorkgroup *group, int32_t *tokenId);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_RemoveThread(
    OH_AudioWorkgroup *group, int32_t tokenId);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_Start(
    OH_AudioWorkgroup *group, uint64_t startTime, uint64_t deadlineTime);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioWorkgroup_Stop(OH_AudioWorkgroup *group);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioDeviceEnhanceManager(
    OH_AudioDeviceEnhanceManager **audioDeviceEnhanceManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_IsEnhancedRoutingSupported(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, bool *supported);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectOutputDevice(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager,
    OH_AudioDeviceDescriptor *deviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectInputDevice(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager,
    OH_AudioDeviceDescriptor *deviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectOutputDeviceForAudioRenderer(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, OH_AudioRenderer *renderer,
    OH_AudioDeviceDescriptor *deviceDescriptor);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDeviceEnhanceManager_SelectInputDeviceForAudioCapturer(
    OH_AudioDeviceEnhanceManager *audioDeviceEnhanceManager, OH_AudioCapturer *capturer,
    OH_AudioDeviceDescriptor *deviceDescriptor);

OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioManager_GetAudioDebugManager(
    OH_AudioDebugManager **debugManager);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintAppInfo(
    OH_AudioDebugManager *debugManager, int32_t fd);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintRendererInfo(
    OH_AudioDebugManager *debugManager, OH_AudioRenderer *renderer, int32_t fd);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintCapturerInfo(
    OH_AudioDebugManager *debugManager, OH_AudioCapturer *capturer, int32_t fd);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintLoopbackInfo(
    OH_AudioDebugManager *debugManager, OH_AudioLoopback *loopback, int32_t fd);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintSessionInfo(
    OH_AudioDebugManager *debugManager, OH_AudioSession *session, int32_t fd);
OHAUDIO_EXPORT OH_AudioCommon_Result OH_AudioDebugManager_PrintSuiteInfo(
    OH_AudioDebugManager *debugManager, OH_AudioSuiteEngine *audioSuiteEngine, int32_t fd);

#ifdef __cplusplus
}
#endif

#endif /* HOA_OHAUDIO_TYPES_H */
