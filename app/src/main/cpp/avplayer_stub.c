/*
 * avplayer_stub.c -- OHOS libavplayer.so stub for HOA.
 *
 * Exports all 62 OH_AVPlayer_* symbols per avplayer.h with stateful
 * lifecycle tracking and safe defaults + logging so dependent .so files
 * load and execute cleanly.
 */

#include <android/log.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "HOA-AVPLAYER"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

typedef int32_t OH_AVErrCode;
#define AV_ERR_OK 0
#define AV_ERR_INVALID_VAL 3

typedef enum {
    AV_IDLE = 0,
    AV_INITIALIZED = 1,
    AV_PREPARED = 2,
    AV_PLAYING = 3,
    AV_PAUSED = 4,
    AV_STOPPED = 5,
    AV_COMPLETED = 6,
    AV_RELEASED = 7,
    AV_ERROR = 8,
} AVPlayerState;

typedef struct {
    void (*onInfo)(void *player, int32_t type, int32_t extra);
    void (*onError)(void *player, int32_t errorCode, const char *errorMsg);
} AVPlayerCallback;

typedef struct OH_AVPlayer {
    AVPlayerState state;
    float leftVolume;
    float rightVolume;
    float rate;
    int32_t speed;
    int32_t currentTime;
    int32_t duration;
    bool looping;
    void *onInfoCb;
    void *onInfoUserData;
    void *onErrorCb;
    void *onErrorUserData;
    AVPlayerCallback legacyCb;
} OH_AVPlayer;

OH_AVPlayer *OH_AVPlayer_Create(void)
{
    OH_AVPlayer *p = (OH_AVPlayer *)calloc(1, sizeof(*p));
    if (p) {
        p->state = AV_IDLE;
        p->leftVolume = 1.0f;
        p->rightVolume = 1.0f;
        p->rate = 1.0f;
        p->speed = 1; /* AV_SPEED_FORWARD_1_00_X */
    }
    LOGD("OH_AVPlayer_Create() -> %p", (void *)p);
    return p;
}

OH_AVErrCode OH_AVPlayer_SetURLSource(OH_AVPlayer *player, const char *url)
{
    if (!player || !url) return AV_ERR_INVALID_VAL;
    player->state = AV_INITIALIZED;
    LOGD("OH_AVPlayer_SetURLSource(%s)", url);
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetFDSource(OH_AVPlayer *player, int32_t fd, int64_t offset, int64_t size)
{
    (void)offset; (void)size;
    if (!player || fd < 0) return AV_ERR_INVALID_VAL;
    player->state = AV_INITIALIZED;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Prepare(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->state = AV_PREPARED;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Play(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->state = AV_PLAYING;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Pause(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->state = AV_PAUSED;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Stop(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->state = AV_STOPPED;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Reset(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->state = AV_IDLE;
    player->currentTime = 0;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Release(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_OK;
    player->state = AV_RELEASED;
    free(player);
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_ReleaseSync(OH_AVPlayer *player)
{
    return OH_AVPlayer_Release(player);
}

OH_AVErrCode OH_AVPlayer_SetVolume(OH_AVPlayer *player, float leftVolume, float rightVolume)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->leftVolume = leftVolume;
    player->rightVolume = rightVolume;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_Seek(OH_AVPlayer *player, int32_t mSeconds, int32_t mode)
{
    (void)mode;
    if (!player) return AV_ERR_INVALID_VAL;
    player->currentTime = mSeconds;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetCurrentTime(OH_AVPlayer *player, int32_t *currentTime)
{
    if (!player || !currentTime) return AV_ERR_INVALID_VAL;
    *currentTime = player->currentTime;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetVideoWidth(OH_AVPlayer *player, int32_t *videoWidth)
{
    if (!player || !videoWidth) return AV_ERR_INVALID_VAL;
    *videoWidth = 0;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetVideoHeight(OH_AVPlayer *player, int32_t *videoHeight)
{
    if (!player || !videoHeight) return AV_ERR_INVALID_VAL;
    *videoHeight = 0;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetPlaybackSpeed(OH_AVPlayer *player, int32_t speed)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->speed = speed;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetPlaybackRate(OH_AVPlayer *player, float rate)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->rate = rate;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetPlaybackSpeed(OH_AVPlayer *player, int32_t *speed)
{
    if (!player || !speed) return AV_ERR_INVALID_VAL;
    *speed = player->speed;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetPlaybackRate(OH_AVPlayer *player, float *rate)
{
    if (!player || !rate) return AV_ERR_INVALID_VAL;
    *rate = player->rate;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetAudioRendererInfo(OH_AVPlayer *player, int32_t streamUsage) { (void)streamUsage; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetVolumeMode(OH_AVPlayer *player, int32_t mode) { (void)mode; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetAudioInterruptMode(OH_AVPlayer *player, int32_t interruptMode) { (void)interruptMode; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetAudioEffectMode(OH_AVPlayer *player, int32_t effectMode) { (void)effectMode; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SelectBitRate(OH_AVPlayer *player, uint32_t bitRate) { (void)bitRate; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetVideoSurface(OH_AVPlayer *player, void *window) { (void)window; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

OH_AVErrCode OH_AVPlayer_GetDuration(OH_AVPlayer *player, int32_t *duration)
{
    if (!player || !duration) return AV_ERR_INVALID_VAL;
    *duration = player->duration;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_GetState(OH_AVPlayer *player, AVPlayerState *state)
{
    if (!player || !state) return AV_ERR_INVALID_VAL;
    *state = player->state;
    return AV_ERR_OK;
}

bool OH_AVPlayer_IsPlaying(OH_AVPlayer *player) { return player && player->state == AV_PLAYING; }
bool OH_AVPlayer_IsLooping(OH_AVPlayer *player) { return player && player->looping; }

OH_AVErrCode OH_AVPlayer_SetLooping(OH_AVPlayer *player, bool loop)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->looping = loop;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetPlayerCallback(OH_AVPlayer *player, AVPlayerCallback callback)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->legacyCb = callback;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SelectTrack(OH_AVPlayer *player, int32_t index) { (void)index; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_DeselectTrack(OH_AVPlayer *player, int32_t index) { (void)index; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_GetCurrentTrack(OH_AVPlayer *player, int32_t trackType, int32_t *index) { (void)trackType; if (index) *index = -1; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetMediaKeySystemInfoCallback(OH_AVPlayer *player, void *callback) { (void)callback; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_GetMediaKeySystemInfo(OH_AVPlayer *player, void *info) { (void)info; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetDecryptionConfig(OH_AVPlayer *player, void *session, bool secureVideoPath) { (void)session; (void)secureVideoPath; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

OH_AVErrCode OH_AVPlayer_SetOnInfoCallback(OH_AVPlayer *player, void *callback, void *userData)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->onInfoCb = callback;
    player->onInfoUserData = userData;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetOnErrorCallback(OH_AVPlayer *player, void *callback, void *userData)
{
    if (!player) return AV_ERR_INVALID_VAL;
    player->onErrorCb = callback;
    player->onErrorUserData = userData;
    return AV_ERR_OK;
}

OH_AVErrCode OH_AVPlayer_SetDataSource(OH_AVPlayer *player, void *datasrc, void *userData) { (void)datasrc; (void)userData; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetLoudnessGain(OH_AVPlayer *player, float loudnessGain) { (void)loudnessGain; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
void *OH_AVPlayer_GetMediaDescription(OH_AVPlayer *player) { (void)player; return NULL; }
void *OH_AVPlayer_GetTrackDescription(OH_AVPlayer *player, uint32_t index) { (void)player; (void)index; return NULL; }
void *OH_AVPlayer_GetPlaybackStatisticMetrics(OH_AVPlayer *player) { (void)player; return NULL; }
OH_AVErrCode OH_AVPlayer_AddFdSubtitleSource(OH_AVPlayer *player, int32_t fd, int64_t offset, int64_t size) { (void)fd; (void)offset; (void)size; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_AddUrlSubtitleSource(OH_AVPlayer *player, const char *url) { (void)url; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetPlaybackRange(OH_AVPlayer *player, int32_t mSecondsStart, int32_t mSecondsEnd, bool closestRange) { (void)mSecondsStart; (void)mSecondsEnd; (void)closestRange; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetMediaMuted(OH_AVPlayer *player, int32_t mediaType, bool muted) { (void)mediaType; (void)muted; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
int32_t OH_AVPlayer_GetPlaybackPosition(OH_AVPlayer *player) { return player ? player->currentTime : -1; }
bool OH_AVPlayer_IsSeekContinuousSupported(OH_AVPlayer *player) { (void)player; return false; }
OH_AVErrCode OH_AVPlayer_SelectTrackWithMode(OH_AVPlayer *player, int32_t index, int32_t mode) { (void)index; (void)mode; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetAmplitudeUpdateCallback(OH_AVPlayer *player, void *callback, void *userData) { (void)callback; (void)userData; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetSeiReceivedCallback(OH_AVPlayer *player, const int32_t *payloadTypes, uint32_t typeNum, void *callback, void *userData) { (void)payloadTypes; (void)typeNum; (void)callback; (void)userData; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetTargetVideoWindowSize(OH_AVPlayer *player, int32_t width, int32_t height) { (void)width; (void)height; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetVideoSuperResolutionEnable(OH_AVPlayer *player, bool enabled) { (void)enabled; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
OH_AVErrCode OH_AVPlayer_SetPlaybackStrategy(OH_AVPlayer *player, void *strategy) { (void)strategy; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
void *OH_AVPlayer_GetPlaybackInfo(OH_AVPlayer *player) { (void)player; return NULL; }
OH_AVErrCode OH_AVPlayer_SetMediaSource(OH_AVPlayer *player, void *source) { (void)source; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
uint32_t OH_AVPlayer_GetTrackCount(OH_AVPlayer *player) { (void)player; return 0; }
void *OH_AVPlayer_GetTrackFormat(OH_AVPlayer *player, uint32_t trackIndex) { (void)player; (void)trackIndex; return NULL; }
OH_AVErrCode OH_AVPlayer_SetPCMOutputCallback(OH_AVPlayer *player, void *callback, void *userData) { (void)callback; (void)userData; return player ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
void *OH_AVPlayer_SetVideoSideOutput(OH_AVPlayer *player, void *window) { (void)player; (void)window; return NULL; }
