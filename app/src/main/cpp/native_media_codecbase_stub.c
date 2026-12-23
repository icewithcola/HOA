/*
 * native_media_codecbase_stub.c -- OHOS libnative_media_codecbase.so bridge for HOA.
 *
 * Exports all OH_AVCODEC_MIMETYPE_*, OH_ED_KEY_*, OH_MD_KEY_*, OH_FEATURE_*
 * string constants from native_avcodec_base.cpp and real capability queries
 * for OH_AVCodec_GetCapability* / OH_AVCapability_*.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-CODECBASE"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGW(...) ((void)0)
#endif

#include <dlfcn.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define EXPORT __attribute__((visibility("default")))

typedef int32_t OH_AVErrCode;
#define AV_ERR_OK 0
#define AV_ERR_INVALID_VAL 3
#define AV_ERR_UNSUPPORT 9

typedef struct OH_AVCapability OH_AVCapability;
typedef struct OH_AVFormat OH_AVFormat;

typedef struct OH_AVRange {
    int32_t minVal;
    int32_t maxVal;
} OH_AVRange;

typedef int32_t OH_AVCodecCategory;
typedef int32_t OH_AVCodecType;
typedef int32_t OH_BitrateMode;
typedef int32_t OH_AVCapabilityFeature;

/* ── CodecBase string constants (from native_avcodec_base.cpp) ───────── */

const char *OH_AVCODEC_MIMETYPE_VIDEO_MSVIDEO1 = "video/msvideo1";
const char *OH_AVCODEC_MIMETYPE_VIDEO_VC1 = "video/vc1";
const char *OH_AVCODEC_MIMETYPE_VIDEO_VP8 = "video/vp8";
const char *OH_AVCODEC_MIMETYPE_VIDEO_VP9 = "video/vp9";
const char *OH_AVCODEC_MIMETYPE_VIDEO_AV1 = "video/av1";
const char *OH_AVCODEC_MIMETYPE_VIDEO_WVC1 = "video/wvc1";
const char *OH_AVCODEC_MIMETYPE_VIDEO_AVC = "video/avc";
const char *OH_AVCODEC_MIMETYPE_VIDEO_MPEG4 = "video/mp4v-es";
const char *OH_AVCODEC_MIMETYPE_VIDEO_MPEG4_PART2 = "video/mp4v-es";
const char *OH_AVCODEC_MIMETYPE_VIDEO_H263 = "video/h263";
const char *OH_AVCODEC_MIMETYPE_VIDEO_HEVC = "video/hevc";
const char *OH_AVCODEC_MIMETYPE_VIDEO_MPEG2 = "video/mpeg2";
const char *OH_AVCODEC_MIMETYPE_VIDEO_MPEG1 = "video/mpeg";
const char *OH_AVCODEC_MIMETYPE_VIDEO_MJPEG = "video/mjpeg";
const char *OH_AVCODEC_MIMETYPE_VIDEO_RV30 = "video/rv30";
const char *OH_AVCODEC_MIMETYPE_VIDEO_RV40 = "video/rv40";
const char *OH_AVCODEC_MIMETYPE_VIDEO_DVVIDEO = "video/dvvideo";
const char *OH_AVCODEC_MIMETYPE_VIDEO_RAWVIDEO = "video/rawvideo";
const char *OH_AVCODEC_MIMETYPE_VIDEO_CINEPAK = "video/cinepak";
const char *OH_AVCODEC_MIMETYPE_AUDIO_AAC = "audio/mp4a-latm";
const char *OH_AVCODEC_MIMETYPE_AUDIO_FLAC = "audio/flac";
const char *OH_AVCODEC_MIMETYPE_AUDIO_VORBIS = "audio/vorbis";
const char *OH_AVCODEC_MIMETYPE_AUDIO_MPEG = "audio/mpeg";
const char *OH_AVCODEC_MIMETYPE_IMAGE_JPG = "image/jpeg";
const char *OH_AVCODEC_MIMETYPE_IMAGE_PNG = "image/png";
const char *OH_AVCODEC_MIMETYPE_IMAGE_BMP = "image/bmp";
const char *OH_AVCODEC_MIMETYPE_AUDIO_VIVID = "audio/av3a";
const char *OH_AVCODEC_MIMETYPE_AUDIO_AMR_NB = "audio/3gpp";
const char *OH_AVCODEC_MIMETYPE_AUDIO_AMR_WB = "audio/amr-wb";
const char *OH_AVCODEC_MIMETYPE_AUDIO_OPUS = "audio/opus";
const char *OH_AVCODEC_MIMETYPE_AUDIO_G711MU = "audio/g711mu";
const char *OH_AVCODEC_MIMETYPE_AUDIO_APE = "audio/x-ape";
const char *OH_AVCODEC_MIMETYPE_VIDEO_VVC = "video/vvc";
const char *OH_AVCODEC_MIMETYPE_SUBTITLE_SRT = "application/x-subrip";
const char *OH_AVCODEC_MIMETYPE_AUDIO_LBVC = "audio/lbvc";
const char *OH_AVCODEC_MIMETYPE_SUBTITLE_WEBVTT = "text/vtt";
const char *OH_AVCODEC_MIMETYPE_AUDIO_RAW = "audio/raw";
const char *OH_AVCODEC_MIMETYPE_AUDIO_G711A = "audio/g711a";
const char *OH_AVCODEC_MIMETYPE_AUDIO_EAC3 = "audio/eac3";
const char *OH_AVCODEC_MIMETYPE_AUDIO_AC3 = "audio/ac3";
const char *OH_AVCODEC_MIMETYPE_AUDIO_ALAC = "audio/alac";
const char *OH_AVCODEC_MIMETYPE_AUDIO_GSM_MS = "audio/gsm_ms";
const char *OH_AVCODEC_MIMETYPE_VIDEO_WMV3 = "video/wmv3";
const char *OH_AVCODEC_MIMETYPE_AUDIO_GSM = "audio/gsm";
const char *OH_AVCODEC_MIMETYPE_AUDIO_WMAV1 = "audio/wmav1";
const char *OH_AVCODEC_MIMETYPE_AUDIO_WMAV2 = "audio/wmav2";
const char *OH_AVCODEC_MIMETYPE_AUDIO_WMAPRO = "audio/wmapro";
const char *OH_AVCODEC_MIMETYPE_AUDIO_ILBC = "audio/ilbc";
const char *OH_AVCODEC_MIMETYPE_AUDIO_TRUEHD = "audio/truehd";
const char *OH_AVCODEC_MIMETYPE_AUDIO_TWINVQ = "audio/twinvq";
const char *OH_AVCODEC_MIMETYPE_AUDIO_DVAUDIO = "audio/dvaudio";
const char *OH_AVCODEC_MIMETYPE_AUDIO_DTS = "audio/dts";
const char *OH_AVCODEC_MIMETYPE_AUDIO_COOK = "audio/cook";

const char *OH_ED_KEY_TIME_STAMP = "timeStamp";
const char *OH_ED_KEY_EOS = "endOfStream";
const char *OH_MD_KEY_TRACK_TYPE = "track_type";
const char *OH_MD_KEY_CODEC_MIME = "codec_mime";
const char *OH_MD_KEY_DURATION = "duration";
const char *OH_MD_KEY_BITRATE = "bitrate";
const char *OH_MD_KEY_MAX_BITRATE = "max_bitrate";
const char *OH_MD_KEY_MAX_INPUT_SIZE = "max_input_size";
const char *OH_MD_KEY_WIDTH = "width";
const char *OH_MD_KEY_HEIGHT = "height";
const char *OH_MD_KEY_PIXEL_FORMAT = "pixel_format";
const char *OH_MD_KEY_AUDIO_SAMPLE_FORMAT = "audio_sample_format";
const char *OH_MD_KEY_FRAME_RATE = "frame_rate";
const char *OH_MD_KEY_VIDEO_ENCODE_BITRATE_MODE = "video_encode_bitrate_mode";
const char *OH_MD_KEY_PROFILE = "codec_profile";
const char *OH_MD_KEY_AUD_CHANNEL_COUNT = "channel_count";
const char *OH_MD_KEY_AUD_SAMPLE_RATE = "sample_rate";
const char *OH_MD_KEY_I_FRAME_INTERVAL = "i_frame_interval";
const char *OH_MD_KEY_ROTATION = "rotation_angle";
const char *OH_MD_KEY_VIDEO_TRANSFORM_TYPE = "video_orientation_type";
const char *OH_MD_KEY_CODEC_CONFIG = "codec_config";
const char *OH_MD_KEY_REQUEST_I_FRAME = "req_i_frame";
const char *OH_MD_KEY_RANGE_FLAG = "range_flag";
const char *OH_MD_KEY_COLOR_PRIMARIES = "color_primaries";
const char *OH_MD_KEY_TRANSFER_CHARACTERISTICS = "transfer_characteristics";
const char *OH_MD_KEY_MATRIX_COEFFICIENTS = "matrix_coefficients";
const char *OH_MD_KEY_HDR_TYPE = "video_hdr_type";
const char *OH_MD_KEY_QUALITY = "quality";
const char *OH_MD_KEY_SQR_FACTOR = "sqr_factor";
const char *OH_MD_KEY_CHANNEL_LAYOUT = "channel_layout";
const char *OH_MD_KEY_BITS_PER_CODED_SAMPLE = "bits_per_coded_sample";
const char *OH_MD_KEY_AAC_IS_ADTS = "aac_is_adts";
const char *OH_MD_KEY_SBR = "sbr";
const char *OH_MD_KEY_COMPLIANCE_LEVEL = "compliance_level";
const char *OH_MD_KEY_IDENTIFICATION_HEADER = "identification_header";
const char *OH_MD_KEY_SETUP_HEADER = "setup_header";
const char *OH_MD_KEY_SCALING_MODE = "scale_type";
const char *OH_MD_MAX_INPUT_BUFFER_COUNT = "max_input_buffer_count";
const char *OH_MD_MAX_OUTPUT_BUFFER_COUNT = "max_output_buffer_count";
const char *OH_MD_KEY_VIDEO_IS_HDR_VIVID = "video_is_hdr_vivid";
const char *OH_MD_KEY_BLOCK_ALIGN = "audio_block_align";
const char *OH_MD_KEY_BUFFER_SKIP_SAMPLES_INFO = "buffer_skip_samples_info";
const char *OH_MD_KEY_ENABLE_BUFFER_SKIP_SAMPLES = "enable_buffer_skip_samples";

const char *OH_MD_KEY_TITLE = "title";
const char *OH_MD_KEY_ARTIST = "artist";
const char *OH_MD_KEY_ALBUM = "album";
const char *OH_MD_KEY_ALBUM_ARTIST = "album_artist";
const char *OH_MD_KEY_DATE = "date";
const char *OH_MD_KEY_COMMENT = "comment";
const char *OH_MD_KEY_GENRE = "genre";
const char *OH_MD_KEY_COPYRIGHT = "copyright";
const char *OH_MD_KEY_LANGUAGE = "language";
const char *OH_MD_KEY_DESCRIPTION = "description";
const char *OH_MD_KEY_LYRICS = "lyrics";
const char *OH_MD_KEY_TRACK_COUNT = "track_count";
const char *OH_MD_KEY_REFERENCE_TRACK_IDS = "reference_track_ids";
const char *OH_MD_KEY_TRACK_REFERENCE_TYPE = "track_reference_type";
const char *OH_MD_KEY_TRACK_DESCRIPTION = "track_description";

const char *OH_MD_KEY_AUDIO_COMPRESSION_LEVEL = "audio_compression_level";
const char *OH_MD_KEY_AUDIO_OBJECT_NUMBER = "audio_object_number_key";
const char *OH_MD_KEY_AUDIO_VIVID_METADATA = "audio_vivid_metadata_key";

const char *OH_FEATURE_VIDEO_ENCODER_TEMPORAL_SCALABILITY = "feature_video_encoder_temporal_scalability";
const char *OH_FEATURE_VIDEO_ENCODER_LONG_TERM_REFERENCE = "feature_video_encoder_long_term_reference";
const char *OH_FEATURE_VIDEO_LOW_LATENCY = "feature_video_low_latency";

const char *OH_FEATURE_PROPERTY_KEY_VIDEO_ENCODER_MAX_LTR_FRAME_COUNT =
    "feature_property_video_encoder_max_ltr_frame_count";
const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_TEMPORAL_SCALABILITY = "video_encoder_enable_temporal_scalability";
const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_SIZE = "video_encoder_temporal_gop_size";
const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_REFERENCE_MODE = "video_encoder_temporal_gop_reference_mode";
const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_LAYER_ID = "video_encoder_frame_temporal_id";
const char *OH_MD_KEY_VIDEO_ENCODER_LTR_FRAME_COUNT = "video_encoder_ltr_frame_count";
const char *OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_MARK_LTR = "video_encoder_per_frame_mark_ltr";
const char *OH_MD_KEY_VIDEO_PER_FRAME_IS_LTR = "video_per_frame_is_ltr";
const char *OH_MD_KEY_VIDEO_PER_FRAME_POC = "video_per_frame_poc";
const char *OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_USE_LTR = "video_encoder_per_frame_use_ltr";
const char *OH_MD_KEY_VIDEO_CROP_TOP = "video_crop_top";
const char *OH_MD_KEY_VIDEO_CROP_BOTTOM = "video_crop_bottom";
const char *OH_MD_KEY_VIDEO_CROP_LEFT = "video_crop_left";
const char *OH_MD_KEY_VIDEO_CROP_RIGHT = "video_crop_right";
const char *OH_MD_KEY_VIDEO_STRIDE = "stride";
const char *OH_MD_KEY_VIDEO_SLICE_HEIGHT = "video_slice_height";
const char *OH_MD_KEY_VIDEO_PIC_WIDTH = "video_picture_width";
const char *OH_MD_KEY_VIDEO_PIC_HEIGHT = "video_picture_height";
const char *OH_MD_KEY_VIDEO_ENABLE_LOW_LATENCY = "video_enable_low_latency";
const char *OH_MD_KEY_VIDEO_ENCODER_QP_MAX = "video_encoder_qp_max";
const char *OH_MD_KEY_VIDEO_ENCODER_QP_MIN = "video_encoder_qp_min";
const char *OH_MD_KEY_VIDEO_ENCODER_QP_AVERAGE = "video_encoder_qp_average";
const char *OH_MD_KEY_VIDEO_ENCODER_MSE = "video_encoder_mse";
const char *OH_MD_KEY_DECODING_TIMESTAMP = "decoding_timestamp";
const char *OH_MD_KEY_BUFFER_DURATION = "buffer_duration";
const char *OH_MD_KEY_VIDEO_SAR = "video_sar";
const char *OH_MD_KEY_START_TIME = "start_time";
const char *OH_MD_KEY_TRACK_START_TIME = "track_start_time";
const char *OH_MD_KEY_VIDEO_DECODER_OUTPUT_COLOR_SPACE = "video_decoder_output_colorspace";
const char *OH_MD_KEY_VIDEO_DECODER_OUTPUT_ENABLE_VRR = "video_decoder_output_enable_vrr";
const char *OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_FRAME_AFTER = "video_encoder_repeat_previous_frame_after";
const char *OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_MAX_COUNT = "video_encoder_repeat_previous_max_count";
const char *OH_MD_KEY_CREATION_TIME = "creation_time";
const char *OH_MD_KEY_VIDEO_ENCODER_ROI_PARAMS = "video_encoder_roi_params";
const char *OH_MD_KEY_ENABLE_MOOV_FRONT = "fast_start";
const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_PTS_BASED_RATECONTROL = "video_encoder_enable_pts_based_ratecontrol";
const char *OH_MD_KEY_ENABLE_SYNC_MODE = "enable_sync_mode";
const char *OH_MD_KEY_VIDEO_ENCODER_MAX_B_FRAMES = "video_encoder_max_b_frame";
const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_B_FRAME = "video_encoder_enable_b_frame";
const char *OH_MD_KEY_VIDEO_DECODER_BLANK_FRAME_ON_SHUTDOWN = "video_decoder_blank_frame_on_shutdown";
const char *OH_MD_KEY_VIDEO_NATIVE_BUFFER_FORMAT = "video_graphic_pixel_format";
const char *OH_MD_KEY_LATITUDE = "latitude";
const char *OH_MD_KEY_LONGITUDE = "longitude";
const char *OH_MD_KEY_ALTITUDE = "altitude";
const char *OH_MD_KEY_AUDIO_VIVID_SIGNAL_FORMAT = "audio_vivid_signal_format";
const char *OH_MD_KEY_AUDIO_SOUNDBED_LAYOUT = "audio_soundbed_layout";
const char *OH_MD_KEY_AUDIO_SOUNDBED_BITRATE = "audio_soundbed_bitrate";
const char *OH_MD_KEY_AUDIO_OBJECT_BITRATE = "audio_object_bitrate";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_LEFT = "video_encoder_preproc_crop_left";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_RIGHT = "video_encoder_preproc_crop_right";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_TOP = "video_encoder_preproc_crop_top";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_BOTTOM = "video_encoder_preproc_crop_bottom";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_WIDTH = "video_encoder_preproc_downsampling_width";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_HEIGHT = "video_encoder_preproc_downsampling_height";
const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DROP_TO_FRAME_RATE = "video_encoder_preproc_drop_to_frame_rate";
const char *OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_MODE = "video_decoder_frame_retention_mode";
const char *OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_RATIO = "video_decoder_frame_retention_ratio";
const char *OH_MD_KEY_VIDEO_DECODER_SPEED = "video_decoder_speed";

/* ── OH_AVCapability implementation (from native_avcapability.h) ───────── */

/* OH_AVCodecCategory: HARDWARE = 0, SOFTWARE = 1 */
/* OH_AVCodecType: AUDIO_DECODER = 0, AUDIO_ENCODER = 1, VIDEO_DECODER = 2, VIDEO_ENCODER = 3 */

static const int32_t kVideoPixFmts[] = { 1 /* I420 */, 2 /* NV12 */, 3 /* NV21 */, 5 /* RGBA */ };
static const int32_t kVideoNativeBufFmts[] = { 12 /* YCBCR_420_SP */, 24 /* RGBA_8888 */ };
static const int32_t kAudioSampleRates[] = { 8000, 11025, 16000, 22050, 32000, 44100, 48000, 96000 };
static const OH_AVRange kAudioSampleRateRanges[] = { { 8000, 96000 } };
static const int32_t kAvcProfiles[] = { 0 /* BASELINE */, 2 /* MAIN */, 8 /* HIGH */ };
static const int32_t kHevcProfiles[] = { 0 /* MAIN */, 1 /* MAIN_10 */ };
static const int32_t kAacProfiles[] = { 0 /* LC */, 1 /* HE */, 2 /* HE_V2 */ };
static const int32_t kDefaultLevels[] = { 1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 2048, 4096 };

struct OH_AVCapability {
    const char *name;
    const char *mime;
    bool isVideo;
    bool isEncoder;
    bool isHardware;
    int32_t maxInstances;
    int32_t minWidth;
    int32_t maxWidth;
    int32_t minHeight;
    int32_t maxHeight;
    int32_t widthAlign;
    int32_t heightAlign;
    int32_t minFps;
    int32_t maxFps;
    int32_t minBitrate;
    int32_t maxBitrate;
    int32_t minChannels;
    int32_t maxChannels;
    const int32_t *profiles;
    uint32_t profileCount;
};

/* Fallback table used when the device's codec list cannot be enumerated. */
static OH_AVCapability g_caps[] = {
    /* Video Decoders */
    { "c2.android.avc.decoder",   "video/avc",     true, false, true,  16, 64, 4096, 64, 4096, 2, 2, 1, 120, 1000, 120000000, 0, 0, kAvcProfiles, 3 },
    { "c2.android.hevc.decoder",  "video/hevc",    true, false, true,  16, 64, 4096, 64, 4096, 2, 2, 1, 120, 1000, 120000000, 0, 0, kHevcProfiles, 2 },
    { "c2.android.vp9.decoder",   "video/vp9",     true, false, false, 16, 64, 4096, 64, 4096, 2, 2, 1, 60,  1000, 80000000,  0, 0, kDefaultLevels, 2 },
    { "c2.android.vp8.decoder",   "video/vp8",     true, false, false, 16, 64, 2048, 64, 2048, 2, 2, 1, 60,  1000, 40000000,  0, 0, kDefaultLevels, 1 },
    { "c2.android.av1.decoder",   "video/av1",     true, false, false,  8, 64, 4096, 64, 4096, 2, 2, 1, 60,  1000, 80000000,  0, 0, kDefaultLevels, 2 },
    { "c2.android.mpeg4.decoder", "video/mp4v-es", true, false, false, 16, 64, 1920, 64, 1088, 2, 2, 1, 60,  1000, 20000000,  0, 0, kDefaultLevels, 1 },
    { "c2.android.h263.decoder",  "video/h263",    true, false, false, 16, 64, 1408, 64, 1152, 2, 2, 1, 30,  1000, 10000000,  0, 0, kDefaultLevels, 1 },
    /* Video Encoders */
    { "c2.android.avc.encoder",   "video/avc",     true, true,  true,  16, 64, 4096, 64, 4096, 2, 2, 1, 120, 1000, 100000000, 0, 0, kAvcProfiles, 3 },
    { "c2.android.hevc.encoder",  "video/hevc",    true, true,  true,  16, 64, 4096, 64, 4096, 2, 2, 1, 120, 1000, 100000000, 0, 0, kHevcProfiles, 2 },
    { "c2.android.vp8.encoder",   "video/vp8",     true, true,  false, 16, 64, 1920, 64, 1088, 2, 2, 1, 60,  1000, 20000000,  0, 0, kDefaultLevels, 1 },
    { "c2.android.vp9.encoder",   "video/vp9",     true, true,  false,  8, 64, 3840, 64, 2160, 2, 2, 1, 60,  1000, 40000000,  0, 0, kDefaultLevels, 1 },
    /* Audio Decoders */
    { "c2.android.aac.decoder",   "audio/mp4a-latm", false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 8000, 512000,  1, 8, kAacProfiles, 3 },
    { "c2.android.mp3.decoder",   "audio/mpeg",      false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 8000, 320000,  1, 2, kDefaultLevels, 1 },
    { "c2.android.flac.decoder",  "audio/flac",      false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 1000, 1500000, 1, 8, kDefaultLevels, 1 },
    { "c2.android.vorbis.decoder","audio/vorbis",    false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 8000, 500000,  1, 8, kDefaultLevels, 1 },
    { "c2.android.opus.decoder",  "audio/opus",      false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 6000, 510000,  1, 8, kDefaultLevels, 1 },
    { "c2.android.amrnb.decoder", "audio/3gpp",      false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 4750, 12200,   1, 1, kDefaultLevels, 1 },
    { "c2.android.amrwb.decoder", "audio/amr-wb",    false, false, false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 6600, 23850,   1, 1, kDefaultLevels, 1 },
    /* Audio Encoders */
    { "c2.android.aac.encoder",   "audio/mp4a-latm", false, true,  false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 8000, 512000,  1, 8, kAacProfiles, 3 },
    { "c2.android.flac.encoder",  "audio/flac",      false, true,  false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 1000, 1500000, 1, 8, kDefaultLevels, 1 },
    { "c2.android.opus.encoder",  "audio/opus",      false, true,  false, 32, 0, 0, 0, 0, 1, 1, 0, 0, 6000, 510000,  1, 8, kDefaultLevels, 1 },
};

static const size_t kNumStaticCaps = sizeof(g_caps) / sizeof(g_caps[0]);

/*
 * Device codec table, built once from Android's MediaCodecStore NDK API
 * (API 36+) so OH_AVCodec_GetCapability* reports the *real* hardware
 * component names (e.g. c2.qti.hevc.decoder) instead of a hardcoded guess.
 *
 * This matters: HAP players ask
 *   OH_AVCodec_GetCapabilityByCategory(mime, false, HARDWARE)
 * and then OH_VideoDecoder_CreateByName(capability_name).  If we return a
 * software component (c2.android.hevc.decoder) or a name that does not exist
 * on the device, the decoder falls back to software / fails and playback
 * crawls.  Enumerating the device list also works for vendor decoders
 * (c2.qti.*, c2.mtk.* ...) and gives real width/height/fps/alignment
 * limits so player capability checks are accurate.
 */

#define HOA_MAX_DYN_CAPS 128
#define HOA_MAX_CODEC_NAME 128
#define HOA_MAX_MIME_LEN 64

typedef struct {
    char name[HOA_MAX_CODEC_NAME];
    char mime[HOA_MAX_MIME_LEN];
} HoaDynCodecName;

static OH_AVCapability g_dyn_caps[HOA_MAX_DYN_CAPS];
static HoaDynCodecName g_dyn_names[HOA_MAX_DYN_CAPS];
static size_t g_dyn_cap_count;

/* Android MediaCodecStore NDK symbols (API 36+); resolved dynamically so the
 * stub still loads on older devices and host tests. */
typedef struct AMediaCodecInfo AMediaCodecInfo;
typedef struct ACodecVideoCapabilities ACodecVideoCapabilities;
typedef struct ACodecAudioCapabilities ACodecAudioCapabilities;

typedef struct {
    int32_t mLower;
    int32_t mUpper;
} HoaAIntRange;

typedef struct {
    bool loaded;
    void *handle;
    int32_t (*store_findNextDecoderForFormat)(const void *format, const AMediaCodecInfo **outInfo);
    int32_t (*store_findNextEncoderForFormat)(const void *format, const AMediaCodecInfo **outInfo);
    const char *(*info_getCanonicalName)(const AMediaCodecInfo *info);
    int32_t (*info_getMediaCodecInfoType)(const AMediaCodecInfo *info);
    const char *(*info_getMediaType)(const AMediaCodecInfo *info);
    int32_t (*info_getMaxSupportedInstances)(const AMediaCodecInfo *info);
    int32_t (*info_getVideoCapabilities)(const AMediaCodecInfo *info, const ACodecVideoCapabilities **out);
    int32_t (*info_getAudioCapabilities)(const AMediaCodecInfo *info, const ACodecAudioCapabilities **out);
    int32_t (*video_getSupportedWidths)(const ACodecVideoCapabilities *caps, HoaAIntRange *out);
    int32_t (*video_getSupportedHeights)(const ACodecVideoCapabilities *caps, HoaAIntRange *out);
    int32_t (*video_getWidthAlignment)(const ACodecVideoCapabilities *caps);
    int32_t (*video_getHeightAlignment)(const ACodecVideoCapabilities *caps);
    int32_t (*video_getSupportedFrameRates)(const ACodecVideoCapabilities *caps, HoaAIntRange *out);
    int32_t (*audio_getMaxInputChannelCount)(const ACodecAudioCapabilities *caps);
    int32_t (*audio_getMinInputChannelCount)(const ACodecAudioCapabilities *caps);
    void *(*format_new)(void);
    int32_t (*format_delete)(void *fmt);
    void (*format_setString)(void *fmt, const char *name, const char *value);
} HoaCodecStoreApi;

static HoaCodecStoreApi g_cstore;
static pthread_once_t g_cstore_once = PTHREAD_ONCE_INIT;

#define HOA_MC_TYPE_SOFTWARE_ONLY 1
#define HOA_MC_TYPE_HARDWARE_ACCELERATED 2
#define HOA_MC_TYPE_SOFTWARE_WITH_DEVICE_ACCESS 3

static void init_codec_store(void)
{
    void *h = dlopen("libmediandk.so", RTLD_LAZY);
    if (!h) return;
    g_cstore.handle = h;
    g_cstore.store_findNextDecoderForFormat = dlsym(h, "AMediaCodecStore_findNextDecoderForFormat");
    g_cstore.store_findNextEncoderForFormat = dlsym(h, "AMediaCodecStore_findNextEncoderForFormat");
    g_cstore.info_getCanonicalName = dlsym(h, "AMediaCodecInfo_getCanonicalName");
    g_cstore.info_getMediaCodecInfoType = dlsym(h, "AMediaCodecInfo_getMediaCodecInfoType");
    g_cstore.info_getMediaType = dlsym(h, "AMediaCodecInfo_getMediaType");
    g_cstore.info_getMaxSupportedInstances = dlsym(h, "AMediaCodecInfo_getMaxSupportedInstances");
    g_cstore.info_getVideoCapabilities = dlsym(h, "AMediaCodecInfo_getVideoCapabilities");
    g_cstore.info_getAudioCapabilities = dlsym(h, "AMediaCodecInfo_getAudioCapabilities");
    g_cstore.video_getSupportedWidths = dlsym(h, "ACodecVideoCapabilities_getSupportedWidths");
    g_cstore.video_getSupportedHeights = dlsym(h, "ACodecVideoCapabilities_getSupportedHeights");
    g_cstore.video_getWidthAlignment = dlsym(h, "ACodecVideoCapabilities_getWidthAlignment");
    g_cstore.video_getHeightAlignment = dlsym(h, "ACodecVideoCapabilities_getHeightAlignment");
    g_cstore.video_getSupportedFrameRates = dlsym(h, "ACodecVideoCapabilities_getSupportedFrameRates");
    g_cstore.audio_getMaxInputChannelCount = dlsym(h, "ACodecAudioCapabilities_getMaxInputChannelCount");
    g_cstore.audio_getMinInputChannelCount = dlsym(h, "ACodecAudioCapabilities_getMinInputChannelCount");
    g_cstore.format_new = dlsym(h, "AMediaFormat_new");
    g_cstore.format_delete = dlsym(h, "AMediaFormat_delete");
    g_cstore.format_setString = dlsym(h, "AMediaFormat_setString");

    if (g_cstore.store_findNextDecoderForFormat &&
        g_cstore.info_getCanonicalName && g_cstore.info_getMediaCodecInfoType &&
        g_cstore.info_getMediaType && g_cstore.format_new &&
        g_cstore.format_delete && g_cstore.format_setString) {
        g_cstore.loaded = true;
    } else {
        LOGW("MediaCodecStore API unavailable; using static capability table");
    }
}

static int32_t hoa_codec_info_kind_to_hardware(const AMediaCodecInfo *info)
{
    int32_t t = g_cstore.info_getMediaCodecInfoType(info);
    /* HARDWARE_ACCELERATED (2) counts as hardware; SOFTWARE_WITH_DEVICE_ACCESS (3)
     * is a vendor software codec with device access -- treat as software for
     * capability purposes because it still burns CPU to decode. */
    return (t == HOA_MC_TYPE_HARDWARE_ACCELERATED) ? 1 : 0;
}

static void hoa_append_dyn_cap(const char *name, const char *mime, bool isVideo,
                               bool isEncoder, bool isHardware, const AMediaCodecInfo *info)
{
    if (!name || !name[0] || !mime || !mime[0]) return;
    if (g_dyn_cap_count >= HOA_MAX_DYN_CAPS) return;

    HoaDynCodecName *slot_name = &g_dyn_names[g_dyn_cap_count];
    snprintf(slot_name->name, sizeof(slot_name->name), "%s", name);
    snprintf(slot_name->mime, sizeof(slot_name->mime), "%s", mime);

    OH_AVCapability *cap = &g_dyn_caps[g_dyn_cap_count];
    memset(cap, 0, sizeof(*cap));
    cap->name = slot_name->name;
    cap->mime = slot_name->mime;
    cap->isVideo = isVideo;
    cap->isEncoder = isEncoder;
    cap->isHardware = isHardware;
    cap->maxInstances = 1;
    cap->widthAlign = 2;
    cap->heightAlign = 2;
    cap->minFps = 1;
    cap->maxFps = isVideo ? 120 : 0;
    cap->minBitrate = 1;
    cap->maxBitrate = isVideo ? 120000000 : 512000;
    cap->minChannels = isVideo ? 0 : 1;
    cap->maxChannels = isVideo ? 0 : 8;
    if (isVideo) {
        cap->minWidth = 64; cap->maxWidth = 4096;
        cap->minHeight = 64; cap->maxHeight = 4096;
        if (strcasecmp(mime, "video/avc") == 0 || strcasecmp(mime, "video/hevc") == 0) {
            cap->profiles = (strcasecmp(mime, "video/avc") == 0) ? kAvcProfiles : kHevcProfiles;
            cap->profileCount = (strcasecmp(mime, "video/avc") == 0) ? 3 : 2;
        } else {
            cap->profiles = kDefaultLevels;
            cap->profileCount = 2;
        }
    } else {
        cap->profiles = kAacProfiles;
        cap->profileCount = 3;
    }

    if (info) {
        if (g_cstore.info_getMaxSupportedInstances) {
            int32_t n = g_cstore.info_getMaxSupportedInstances(info);
            if (n > 0) cap->maxInstances = n;
        }
        if (isVideo && g_cstore.info_getVideoCapabilities) {
            const ACodecVideoCapabilities *vc = NULL;
            if (g_cstore.info_getVideoCapabilities(info, &vc) == 0 && vc) {
                HoaAIntRange r;
                if (g_cstore.video_getSupportedWidths &&
                    g_cstore.video_getSupportedWidths(vc, &r) == 0 && r.mUpper > 0) {
                    cap->minWidth = r.mLower > 0 ? r.mLower : 64;
                    cap->maxWidth = r.mUpper;
                }
                if (g_cstore.video_getSupportedHeights &&
                    g_cstore.video_getSupportedHeights(vc, &r) == 0 && r.mUpper > 0) {
                    cap->minHeight = r.mLower > 0 ? r.mLower : 64;
                    cap->maxHeight = r.mUpper;
                }
                if (g_cstore.video_getWidthAlignment) {
                    int32_t a = g_cstore.video_getWidthAlignment(vc);
                    if (a > 0) cap->widthAlign = a;
                }
                if (g_cstore.video_getHeightAlignment) {
                    int32_t a = g_cstore.video_getHeightAlignment(vc);
                    if (a > 0) cap->heightAlign = a;
                }
                if (g_cstore.video_getSupportedFrameRates &&
                    g_cstore.video_getSupportedFrameRates(vc, &r) == 0 && r.mUpper > 0) {
                    cap->minFps = r.mLower > 0 ? r.mLower : 1;
                    cap->maxFps = r.mUpper;
                }
            }
        }
        if (!isVideo && g_cstore.info_getAudioCapabilities) {
            const ACodecAudioCapabilities *ac = NULL;
            if (g_cstore.info_getAudioCapabilities(info, &ac) == 0 && ac) {
                if (g_cstore.audio_getMinInputChannelCount) {
                    int32_t n = g_cstore.audio_getMinInputChannelCount(ac);
                    if (n > 0) cap->minChannels = n;
                }
                if (g_cstore.audio_getMaxInputChannelCount) {
                    int32_t n = g_cstore.audio_getMaxInputChannelCount(ac);
                    if (n > 0) cap->maxChannels = n;
                }
            }
        }
    }
    g_dyn_cap_count++;
}

static void hoa_enumerate_device_codecs(void)
{
    if (!g_cstore.loaded) return;

    static const char *kVideoMimes[] = {
        "video/avc", "video/hevc", "video/x-vnd.on2.vp9", "video/x-vnd.on2.vp8",
        "video/av01", "video/mp4v-es", "video/mpeg2", "video/h263", "video/vc1",
    };
    static const bool kMimeIsVideo[] = {
        true, true, true, true, true, true, true, true, true,
    };
    static const char *kAudioMimes[] = {
        "audio/mp4a-latm", "audio/mpeg", "audio/flac", "audio/vorbis",
        "audio/opus", "audio/3gpp", "audio/amr-wb", "audio/raw",
        "audio/ac3", "audio/eac3", "audio/alac",
    };

    /* Ask for supported media types once (API 36+), but the per-mime walks below
     * are enough to discover every codec and are available on all API-36 builds. */
    for (size_t i = 0; i < sizeof(kVideoMimes) / sizeof(kVideoMimes[0]); i++) {
        const char *mime = kVideoMimes[i];
        for (int enc = 0; enc < 2; enc++) {
            void *fmt = g_cstore.format_new();
            if (!fmt) continue;
            g_cstore.format_setString(fmt, "mime", mime);
            const AMediaCodecInfo *info = NULL;
            while (true) {
                int32_t rc = enc
                    ? (g_cstore.store_findNextEncoderForFormat
                           ? g_cstore.store_findNextEncoderForFormat(fmt, &info)
                           : -1)
                    : g_cstore.store_findNextDecoderForFormat(fmt, &info);
                if (rc != 0 || info == NULL) break;
                const char *name = g_cstore.info_getCanonicalName(info);
                const char *info_mime = g_cstore.info_getMediaType(info);
                if (!name || !name[0]) continue;
                bool hw = hoa_codec_info_kind_to_hardware(info) != 0;
                hoa_append_dyn_cap(name, (info_mime && info_mime[0]) ? info_mime : mime,
                                   kMimeIsVideo[i], enc == 1, hw, info);
            }
            g_cstore.format_delete(fmt);
        }
    }
    for (size_t i = 0; i < sizeof(kAudioMimes) / sizeof(kAudioMimes[0]); i++) {
        const char *mime = kAudioMimes[i];
        for (int enc = 0; enc < 2; enc++) {
            void *fmt = g_cstore.format_new();
            if (!fmt) continue;
            g_cstore.format_setString(fmt, "mime", mime);
            const AMediaCodecInfo *info = NULL;
            while (true) {
                int32_t rc = enc
                    ? (g_cstore.store_findNextEncoderForFormat
                           ? g_cstore.store_findNextEncoderForFormat(fmt, &info)
                           : -1)
                    : g_cstore.store_findNextDecoderForFormat(fmt, &info);
                if (rc != 0 || info == NULL) break;
                const char *name = g_cstore.info_getCanonicalName(info);
                const char *info_mime = g_cstore.info_getMediaType(info);
                if (!name || !name[0]) continue;
                bool hw = hoa_codec_info_kind_to_hardware(info) != 0;
                hoa_append_dyn_cap(name, (info_mime && info_mime[0]) ? info_mime : mime,
                                   false, enc == 1, hw, info);
            }
            g_cstore.format_delete(fmt);
        }
    }

    if (g_dyn_cap_count > 0) {
        char hwList[256] = {0};
        size_t pos = 0;
        for (size_t i = 0; i < g_dyn_cap_count && pos + 40 < sizeof(hwList); i++) {
            if (g_dyn_caps[i].isVideo && !g_dyn_caps[i].isEncoder && g_dyn_caps[i].isHardware) {
                pos += (size_t)snprintf(hwList + pos, sizeof(hwList) - pos, "%s%s",
                                        pos ? "," : "", g_dyn_caps[i].name);
            }
        }
        LOGW("enumerated %zu device codecs; hw video decoders: %s",
             g_dyn_cap_count, pos ? hwList : "(none)");
    }
}

static void ensure_dyn_caps(void)
{
    pthread_once(&g_cstore_once, init_codec_store);
    static pthread_once_t enum_once = PTHREAD_ONCE_INIT;
    pthread_once(&enum_once, hoa_enumerate_device_codecs);
}

static OH_AVCapability *g_cap_list_cache[4][32];
static pthread_mutex_t g_cap_mu = PTHREAD_MUTEX_INITIALIZER;

static bool valid_cap(const OH_AVCapability *cap)
{
    if (cap >= g_caps && cap < (g_caps + kNumStaticCaps)) return true;
    if (cap >= g_dyn_caps && cap < (g_dyn_caps + g_dyn_cap_count)) return true;
    return false;
}

EXPORT bool OH_AVCapability_IsSecure(OH_AVCapability *capability);

EXPORT OH_AVCapability *OH_AVCodec_GetCapability(const char *mime, bool isEncoder)
{
    if (!mime) return NULL;
    ensure_dyn_caps();
    /* Prefer a non-secure component: callers that did not ask for DRM must not
     * get a secure decoder just because it enumerated first. */
    OH_AVCapability *secure_match = NULL;
    for (size_t i = 0; i < g_dyn_cap_count; i++) {
        if (g_dyn_caps[i].isEncoder == isEncoder && strcasecmp(g_dyn_caps[i].mime, mime) == 0) {
            if (!OH_AVCapability_IsSecure(&g_dyn_caps[i])) return &g_dyn_caps[i];
            if (!secure_match) secure_match = &g_dyn_caps[i];
        }
    }
    if (secure_match) return secure_match;
    for (size_t i = 0; i < kNumStaticCaps; i++) {
        if (g_caps[i].isEncoder == isEncoder && strcasecmp(g_caps[i].mime, mime) == 0) {
            return &g_caps[i];
        }
    }
    return NULL;
}

EXPORT OH_AVCapability *OH_AVCodec_GetCapabilityByCategory(const char *mime, bool isEncoder, OH_AVCodecCategory category)
{
    if (!mime) return NULL;
    ensure_dyn_caps();
    /* OH_AVCodecCategory: HARDWARE = 0, SOFTWARE = 1 */
    bool wantHardware = (category == 0);
    OH_AVCapability *secure_match = NULL;
    for (size_t i = 0; i < g_dyn_cap_count; i++) {
        if (g_dyn_caps[i].isEncoder == isEncoder &&
            strcasecmp(g_dyn_caps[i].mime, mime) == 0 &&
            g_dyn_caps[i].isHardware == wantHardware) {
            if (!OH_AVCapability_IsSecure(&g_dyn_caps[i])) return &g_dyn_caps[i];
            if (!secure_match) secure_match = &g_dyn_caps[i];
        }
    }
    if (secure_match) return secure_match;
    /* Device list missing this mime/mode: fall back to the static table. */
    for (size_t i = 0; i < kNumStaticCaps; i++) {
        if (g_caps[i].isEncoder == isEncoder && strcasecmp(g_caps[i].mime, mime) == 0) {
            if (wantHardware && g_caps[i].isHardware) return &g_caps[i];
            if (!wantHardware) return &g_caps[i];
        }
    }
    return NULL;
}

EXPORT OH_AVCapability **OH_AVCodec_GetCapabilityList(OH_AVCodecType codecType, uint32_t *count)
{
    if (count) *count = 0;
    if (codecType < 0 || codecType > 3 || !count) return NULL;
    bool wantVideo = (codecType == 2 || codecType == 3);
    bool wantEncoder = (codecType == 1 || codecType == 3);
    ensure_dyn_caps();

    pthread_mutex_lock(&g_cap_mu);
    uint32_t n = 0;
    for (size_t i = 0; i < g_dyn_cap_count && n < 32; i++) {
        if (g_dyn_caps[i].isVideo == wantVideo && g_dyn_caps[i].isEncoder == wantEncoder) {
            g_cap_list_cache[codecType][n++] = &g_dyn_caps[i];
        }
    }
    for (size_t i = 0; i < kNumStaticCaps && n < 32; i++) {
        if (g_caps[i].isVideo == wantVideo && g_caps[i].isEncoder == wantEncoder) {
            g_cap_list_cache[codecType][n++] = &g_caps[i];
        }
    }
    *count = n;
    OH_AVCapability **res = (n > 0) ? g_cap_list_cache[codecType] : NULL;
    pthread_mutex_unlock(&g_cap_mu);
    return res;
}

EXPORT bool OH_AVCapability_IsHardware(OH_AVCapability *capability)
{
    return valid_cap(capability) ? capability->isHardware : false;
}

EXPORT bool OH_AVCapability_IsSecure(OH_AVCapability *capability)
{
    if (!valid_cap(capability)) return false;
    /* Android secure decoders are named "<base>.secure". */
    return capability->name && strstr(capability->name, ".secure") != NULL;
}

EXPORT const char *OH_AVCapability_GetName(OH_AVCapability *capability)
{
    return valid_cap(capability) ? capability->name : "";
}

EXPORT const char *OH_AVCapability_GetMimeType(OH_AVCapability *capability)
{
    return valid_cap(capability) ? capability->mime : "";
}

EXPORT bool OH_AVCapability_CheckMimeType(OH_AVCapability *capability, const char *mimeType)
{
    if (!valid_cap(capability) || !mimeType) return false;
    return strcasecmp(capability->mime, mimeType) == 0;
}

EXPORT int32_t OH_AVCapability_GetMaxSupportedInstances(OH_AVCapability *capability)
{
    return valid_cap(capability) ? capability->maxInstances : 0;
}

EXPORT OH_AVErrCode OH_AVCapability_GetEncoderBitrateRange(OH_AVCapability *capability, OH_AVRange *bitrateRange)
{
    if (!valid_cap(capability) || !bitrateRange) return AV_ERR_INVALID_VAL;
    bitrateRange->minVal = capability->minBitrate;
    bitrateRange->maxVal = capability->maxBitrate;
    return AV_ERR_OK;
}

EXPORT bool OH_AVCapability_IsEncoderBitrateModeSupported(OH_AVCapability *capability, OH_BitrateMode bitrateMode)
{
    if (!valid_cap(capability) || !capability->isEncoder) return false;
    return bitrateMode >= 0 && bitrateMode <= 2; /* CBR, VBR, CQ */
}

EXPORT OH_AVErrCode OH_AVCapability_GetEncoderQualityRange(OH_AVCapability *capability, OH_AVRange *qualityRange)
{
    if (!valid_cap(capability) || !qualityRange) return AV_ERR_INVALID_VAL;
    if (!capability->isEncoder) return AV_ERR_UNSUPPORT;
    qualityRange->minVal = 0;
    qualityRange->maxVal = 100;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetEncoderComplexityRange(OH_AVCapability *capability, OH_AVRange *complexityRange)
{
    if (!valid_cap(capability) || !complexityRange) return AV_ERR_INVALID_VAL;
    if (!capability->isEncoder) return AV_ERR_UNSUPPORT;
    complexityRange->minVal = 0;
    complexityRange->maxVal = 10;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetAudioSupportedSampleRates(OH_AVCapability *capability,
                                                               const int32_t **sampleRates,
                                                               uint32_t *sampleRateNum)
{
    if (!valid_cap(capability) || !sampleRates || !sampleRateNum) return AV_ERR_INVALID_VAL;
    if (capability->isVideo) { *sampleRates = NULL; *sampleRateNum = 0; return AV_ERR_UNSUPPORT; }
    *sampleRates = kAudioSampleRates;
    *sampleRateNum = (uint32_t)(sizeof(kAudioSampleRates) / sizeof(kAudioSampleRates[0]));
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetAudioSupportedSampleRateRanges(OH_AVCapability *capability,
                                                                    OH_AVRange **sampleRateRanges,
                                                                    uint32_t *rangesNum)
{
    if (!valid_cap(capability) || !sampleRateRanges || !rangesNum) return AV_ERR_INVALID_VAL;
    if (capability->isVideo) { *sampleRateRanges = NULL; *rangesNum = 0; return AV_ERR_UNSUPPORT; }
    *sampleRateRanges = (OH_AVRange *)kAudioSampleRateRanges;
    *rangesNum = 1;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetAudioChannelCountRange(OH_AVCapability *capability, OH_AVRange *channelCountRange)
{
    if (!valid_cap(capability) || !channelCountRange) return AV_ERR_INVALID_VAL;
    if (capability->isVideo) return AV_ERR_UNSUPPORT;
    channelCountRange->minVal = capability->minChannels;
    channelCountRange->maxVal = capability->maxChannels;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoWidthAlignment(OH_AVCapability *capability, int32_t *widthAlignment)
{
    if (!valid_cap(capability) || !widthAlignment) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) return AV_ERR_UNSUPPORT;
    *widthAlignment = capability->widthAlign;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoHeightAlignment(OH_AVCapability *capability, int32_t *heightAlignment)
{
    if (!valid_cap(capability) || !heightAlignment) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) return AV_ERR_UNSUPPORT;
    *heightAlignment = capability->heightAlign;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoWidthRangeForHeight(OH_AVCapability *capability, int32_t height,
                                                              OH_AVRange *widthRange)
{
    if (!valid_cap(capability) || !widthRange || height <= 0) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo || height < capability->minHeight || height > capability->maxHeight) {
        return AV_ERR_UNSUPPORT;
    }
    widthRange->minVal = capability->minWidth;
    widthRange->maxVal = capability->maxWidth;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoHeightRangeForWidth(OH_AVCapability *capability, int32_t width,
                                                              OH_AVRange *heightRange)
{
    if (!valid_cap(capability) || !heightRange || width <= 0) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo || width < capability->minWidth || width > capability->maxWidth) {
        return AV_ERR_UNSUPPORT;
    }
    heightRange->minVal = capability->minHeight;
    heightRange->maxVal = capability->maxHeight;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoWidthRange(OH_AVCapability *capability, OH_AVRange *widthRange)
{
    if (!valid_cap(capability) || !widthRange) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) return AV_ERR_UNSUPPORT;
    widthRange->minVal = capability->minWidth;
    widthRange->maxVal = capability->maxWidth;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoHeightRange(OH_AVCapability *capability, OH_AVRange *heightRange)
{
    if (!valid_cap(capability) || !heightRange) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) return AV_ERR_UNSUPPORT;
    heightRange->minVal = capability->minHeight;
    heightRange->maxVal = capability->maxHeight;
    return AV_ERR_OK;
}

EXPORT bool OH_AVCapability_IsVideoSizeSupported(OH_AVCapability *capability, int32_t width, int32_t height)
{
    if (!valid_cap(capability) || !capability->isVideo) return false;
    return width >= capability->minWidth && width <= capability->maxWidth &&
           height >= capability->minHeight && height <= capability->maxHeight &&
           (width % capability->widthAlign) == 0 && (height % capability->heightAlign) == 0;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoFrameRateRange(OH_AVCapability *capability, OH_AVRange *frameRateRange)
{
    if (!valid_cap(capability) || !frameRateRange) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) return AV_ERR_UNSUPPORT;
    frameRateRange->minVal = capability->minFps;
    frameRateRange->maxVal = capability->maxFps;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoFrameRateRangeForSize(OH_AVCapability *capability, int32_t width, int32_t height,
                                                                OH_AVRange *frameRateRange)
{
    if (!valid_cap(capability) || !frameRateRange) return AV_ERR_INVALID_VAL;
    if (!OH_AVCapability_IsVideoSizeSupported(capability, width, height)) return AV_ERR_UNSUPPORT;
    frameRateRange->minVal = capability->minFps;
    frameRateRange->maxVal = capability->maxFps;
    return AV_ERR_OK;
}

EXPORT bool OH_AVCapability_AreVideoSizeAndFrameRateSupported(OH_AVCapability *capability, int32_t width, int32_t height,
                                                             int32_t frameRate)
{
    if (!OH_AVCapability_IsVideoSizeSupported(capability, width, height)) return false;
    return frameRate >= capability->minFps && frameRate <= capability->maxFps;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoSupportedPixelFormats(OH_AVCapability *capability, const int32_t **pixelFormats,
                                                                uint32_t *pixelFormatNum)
{
    if (!valid_cap(capability) || !pixelFormats || !pixelFormatNum) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) { *pixelFormats = NULL; *pixelFormatNum = 0; return AV_ERR_UNSUPPORT; }
    *pixelFormats = kVideoPixFmts;
    *pixelFormatNum = (uint32_t)(sizeof(kVideoPixFmts) / sizeof(kVideoPixFmts[0]));
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetVideoSupportedNativeBufferFormats(OH_AVCapability *capability,
                                                                       const int32_t **nativeBufferFormats,
                                                                       uint32_t *nativeBufferFormatNum)
{
    if (!valid_cap(capability) || !nativeBufferFormats || !nativeBufferFormatNum) return AV_ERR_INVALID_VAL;
    if (!capability->isVideo) { *nativeBufferFormats = NULL; *nativeBufferFormatNum = 0; return AV_ERR_UNSUPPORT; }
    *nativeBufferFormats = kVideoNativeBufFmts;
    *nativeBufferFormatNum = (uint32_t)(sizeof(kVideoNativeBufFmts) / sizeof(kVideoNativeBufFmts[0]));
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetSupportedProfiles(OH_AVCapability *capability, const int32_t **profiles,
                                                         uint32_t *profileNum)
{
    if (!valid_cap(capability) || !profiles || !profileNum) return AV_ERR_INVALID_VAL;
    *profiles = capability->profiles;
    *profileNum = capability->profileCount;
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVCapability_GetSupportedLevelsForProfile(OH_AVCapability *capability, int32_t profile,
                                                               const int32_t **levels, uint32_t *levelNum)
{
    if (!valid_cap(capability) || !levels || !levelNum) return AV_ERR_INVALID_VAL;
    for (uint32_t i = 0; i < capability->profileCount; i++) {
        if (capability->profiles[i] == profile) {
            *levels = kDefaultLevels;
            *levelNum = (uint32_t)(sizeof(kDefaultLevels) / sizeof(kDefaultLevels[0]));
            return AV_ERR_OK;
        }
    }
    *levels = NULL;
    *levelNum = 0;
    return AV_ERR_INVALID_VAL;
}

EXPORT bool OH_AVCapability_AreProfileAndLevelSupported(OH_AVCapability *capability, int32_t profile, int32_t level)
{
    const int32_t *levels = NULL;
    uint32_t num = 0;
    if (OH_AVCapability_GetSupportedLevelsForProfile(capability, profile, &levels, &num) != AV_ERR_OK) {
        return false;
    }
    for (uint32_t i = 0; i < num; i++) {
        if (levels[i] == level) return true;
    }
    return false;
}

EXPORT bool OH_AVCapability_IsFeatureSupported(OH_AVCapability *capability, OH_AVCapabilityFeature feature)
{
    if (!valid_cap(capability) || !capability->isVideo) return false;
    /* VIDEO_LOW_LATENCY = 2 */
    return (feature == 2 && capability->isHardware);
}

EXPORT OH_AVFormat *OH_AVCapability_GetFeatureProperties(OH_AVCapability *capability, OH_AVCapabilityFeature feature)
{
    if (!OH_AVCapability_IsFeatureSupported(capability, feature)) return NULL;
    typedef OH_AVFormat *(*fn_create_t)(void);
    fn_create_t fn = (fn_create_t)dlsym(RTLD_DEFAULT, "OH_AVFormat_Create");
    return fn ? fn() : NULL;
}
