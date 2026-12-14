/*
 * avplayer_stub.c -- OHOS libavplayer.so bridge for HOA.
 *
 * Exports all 62 OH_AVPlayer_* symbols per avplayer.h with thread-safe
 * state machine transitions, AMediaExtractor media metadata probing
 * (duration, video dimensions, track count/formats), monotonic playback
 * progression / EOS / looping, Seek/Speed/Volume tracking, and
 * OH_AVPlayerOnInfoCallback / legacy AVPlayerCallback notifications.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-AVPLAYER"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#endif

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define EXPORT __attribute__((visibility("default")))

typedef int32_t OH_AVErrCode;
#define AV_ERR_OK 0
#define AV_ERR_NO_MEMORY 1
#define AV_ERR_INVALID_VAL 3
#define AV_ERR_INVALID_STATE 8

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

typedef enum {
    AV_INFO_TYPE_SEEKDONE = 0,
    AV_INFO_TYPE_SPEEDDONE = 1,
    AV_INFO_TYPE_BITRATEDONE = 2,
    AV_INFO_TYPE_EOS = 3,
    AV_INFO_TYPE_STATE_CHANGE = 4,
    AV_INFO_TYPE_POSITION_UPDATE = 5,
} AVPlayerOnInfoType;

typedef struct {
    void (*onInfo)(void *player, int32_t type, int32_t extra);
    void (*onError)(void *player, int32_t errorCode, const char *errorMsg);
} AVPlayerCallback;

typedef void (*OH_AVPlayerOnInfoCallback)(void *player, int32_t type, void *infoBody, void *userData);
typedef void (*OH_AVPlayerOnErrorCallback)(void *player, int32_t errorCode, const char *errorMsg, void *userData);

/* Dynamic AMediaExtractor & OH_AVFormat bindings */
typedef struct AMediaExtractor AMediaExtractor;
typedef struct AMediaFormat AMediaFormat;

typedef struct {
    bool probed;
    AMediaExtractor *(*exNew)(void);
    int32_t (*exDelete)(AMediaExtractor *);
    int32_t (*exSetUrl)(AMediaExtractor *, const char *);
    int32_t (*exSetFd)(AMediaExtractor *, int, off_t, off_t);
    size_t (*exGetTrackCount)(AMediaExtractor *);
    AMediaFormat *(*exGetTrackFormat)(AMediaExtractor *, size_t);
    int32_t (*exSelectTrack)(AMediaExtractor *, size_t);
    int32_t (*exUnselectTrack)(AMediaExtractor *, size_t);
    int32_t (*exSeekTo)(AMediaExtractor *, int64_t, int);
    int32_t (*fmtDelete)(AMediaFormat *);
    bool (*fmtGetInt32)(AMediaFormat *, const char *, int32_t *);
    bool (*fmtGetInt64)(AMediaFormat *, const char *, int64_t *);
    bool (*fmtGetString)(AMediaFormat *, const char *, const char **);
} HoaExtractorApi;

typedef struct {
    void *(*create)(void);
    void (*destroy)(void *);
    bool (*setInt)(void *, const char *, int32_t);
    bool (*setLong)(void *, const char *, int64_t);
    bool (*setString)(void *, const char *, const char *);
    bool (*copy)(void *, void *);
} HoaAvFmtApi;

static HoaExtractorApi g_ex;
static HoaAvFmtApi g_fmt;
static pthread_once_t g_avp_once = PTHREAD_ONCE_INIT;

static void init_avp_apis(void)
{
    void *mh = dlopen("libmediandk.so", RTLD_LAZY);
    if (mh) {
        g_ex.exNew = (AMediaExtractor *(*)(void))dlsym(mh, "AMediaExtractor_new");
        g_ex.exDelete = (int32_t (*)(AMediaExtractor *))dlsym(mh, "AMediaExtractor_delete");
        g_ex.exSetUrl = (int32_t (*)(AMediaExtractor *, const char *))dlsym(mh, "AMediaExtractor_setDataSource");
        g_ex.exSetFd = (int32_t (*)(AMediaExtractor *, int, off_t, off_t))dlsym(mh, "AMediaExtractor_setDataSourceFd");
        g_ex.exGetTrackCount = (size_t (*)(AMediaExtractor *))dlsym(mh, "AMediaExtractor_getTrackCount");
        g_ex.exGetTrackFormat = (AMediaFormat *(*)(AMediaExtractor *, size_t))dlsym(mh, "AMediaExtractor_getTrackFormat");
        g_ex.exSelectTrack = (int32_t (*)(AMediaExtractor *, size_t))dlsym(mh, "AMediaExtractor_selectTrack");
        g_ex.exUnselectTrack = (int32_t (*)(AMediaExtractor *, size_t))dlsym(mh, "AMediaExtractor_unselectTrack");
        g_ex.exSeekTo = (int32_t (*)(AMediaExtractor *, int64_t, int))dlsym(mh, "AMediaExtractor_seekTo");
        g_ex.fmtDelete = (int32_t (*)(AMediaFormat *))dlsym(mh, "AMediaFormat_delete");
        g_ex.fmtGetInt32 = (bool (*)(AMediaFormat *, const char *, int32_t *))dlsym(mh, "AMediaFormat_getInt32");
        g_ex.fmtGetInt64 = (bool (*)(AMediaFormat *, const char *, int64_t *))dlsym(mh, "AMediaFormat_getInt64");
        g_ex.fmtGetString = (bool (*)(AMediaFormat *, const char *, const char **))dlsym(mh, "AMediaFormat_getString");
        g_ex.probed = (g_ex.exNew && g_ex.exDelete && g_ex.exGetTrackCount && g_ex.exGetTrackFormat);
    }

    void *ch = dlopen("libohos_compat.so", RTLD_LAZY);
    g_fmt.create = (void *(*)(void))dlsym(RTLD_DEFAULT, "OH_AVFormat_Create");
    if (!g_fmt.create && ch) g_fmt.create = (void *(*)(void))dlsym(ch, "OH_AVFormat_Create");
    g_fmt.destroy = (void (*)(void *))dlsym(RTLD_DEFAULT, "OH_AVFormat_Destroy");
    if (!g_fmt.destroy && ch) g_fmt.destroy = (void (*)(void *))dlsym(ch, "OH_AVFormat_Destroy");
    g_fmt.setInt = (bool (*)(void *, const char *, int32_t))dlsym(RTLD_DEFAULT, "OH_AVFormat_SetIntValue");
    if (!g_fmt.setInt && ch) g_fmt.setInt = (bool (*)(void *, const char *, int32_t))dlsym(ch, "OH_AVFormat_SetIntValue");
    g_fmt.setLong = (bool (*)(void *, const char *, int64_t))dlsym(RTLD_DEFAULT, "OH_AVFormat_SetLongValue");
    if (!g_fmt.setLong && ch) g_fmt.setLong = (bool (*)(void *, const char *, int64_t))dlsym(ch, "OH_AVFormat_SetLongValue");
    g_fmt.setString = (bool (*)(void *, const char *, const char *))dlsym(RTLD_DEFAULT, "OH_AVFormat_SetStringValue");
    if (!g_fmt.setString && ch) g_fmt.setString = (bool (*)(void *, const char *, const char *))dlsym(ch, "OH_AVFormat_SetStringValue");
    g_fmt.copy = (bool (*)(void *, void *))dlsym(RTLD_DEFAULT, "OH_AVFormat_Copy");
    if (!g_fmt.copy && ch) g_fmt.copy = (bool (*)(void *, void *))dlsym(ch, "OH_AVFormat_Copy");
}

#define HOA_AVP_MAGIC 0x4156504Cu /* 'AVPL' */
#define HOA_MAX_TRACKS 16

typedef struct {
    int32_t trackType; /* 0 = audio, 1 = video, 2 = subtitle */
    int32_t width;
    int32_t height;
    int32_t sampleRate;
    int32_t channels;
    int64_t durationUs;
    char mime[64];
} AvpTrackInfo;

typedef struct OH_AVPlayer {
    uint32_t magic;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    AVPlayerState state;

    char *url;
    int32_t fd;
    int64_t fdOffset;
    int64_t fdSize;
    void *videoWindow;

    float leftVolume;
    float rightVolume;
    float rate;
    int32_t speed;
    int32_t currentTime;
    int32_t duration;
    int32_t videoWidth;
    int32_t videoHeight;
    bool looping;
    bool muted[4];

    uint32_t trackCount;
    AvpTrackInfo tracks[HOA_MAX_TRACKS];
    int32_t activeAudioTrack;
    int32_t activeVideoTrack;
    int32_t activeSubTrack;

    AMediaExtractor *extractor;

    OH_AVPlayerOnInfoCallback onInfoCb;
    void *onInfoUserData;
    OH_AVPlayerOnErrorCallback onErrorCb;
    void *onErrorUserData;
    AVPlayerCallback legacyCb;

    bool tickRunning;
    bool tickStop;
    pthread_t tickThread;
    int ref_count;
} OH_AVPlayer;

static void cleanup_source_locked(OH_AVPlayer *p);

static bool valid_player(const OH_AVPlayer *p)
{
    return p != NULL && p->magic == HOA_AVP_MAGIC && p->state != AV_RELEASED;
}

static void player_release_ref(OH_AVPlayer *p)
{
    pthread_mutex_lock(&p->mu);
    int rem = --p->ref_count;
    if (rem <= 0) {
        cleanup_source_locked(p);
    }
    pthread_mutex_unlock(&p->mu);
    if (rem <= 0) {
        pthread_cond_destroy(&p->cv);
        pthread_mutex_destroy(&p->mu);
        free(p);
    }
}

static float speed_enum_to_rate(int32_t speed)
{
    switch (speed) {
        case 0: return 0.75f;
        case 1: return 1.00f;
        case 2: return 1.25f;
        case 3: return 1.75f;
        case 4: return 2.00f;
        case 5: return 0.50f;
        case 6: return 1.50f;
        case 7: return 3.00f;
        case 8: return 0.25f;
        case 9: return 0.125f;
        default: return 1.00f;
    }
}

static void emit_info_unlocked(OH_AVPlayer *p, OH_AVPlayerOnInfoCallback cb, void *ud,
                               AVPlayerCallback legCb, int32_t type, int32_t extra, const char *key)
{
    if (cb) {
        void *body = g_fmt.create ? g_fmt.create() : NULL;
        if (body && g_fmt.setInt && key) {
            g_fmt.setInt(body, key, extra);
            if (type == AV_INFO_TYPE_STATE_CHANGE) {
                g_fmt.setInt(body, "state_changed_reason", 1);
            }
        }
        cb(p, type, body, ud);
        if (body && g_fmt.destroy) g_fmt.destroy(body);
    }
    if (legCb.onInfo) {
        legCb.onInfo(p, type, extra);
    }
}

static void emit_state_change_locked(OH_AVPlayer *p, AVPlayerState newState)
{
    if (p->state == AV_RELEASED) return;
    p->state = newState;
    OH_AVPlayerOnInfoCallback cb = p->onInfoCb;
    void *ud = p->onInfoUserData;
    AVPlayerCallback leg = p->legacyCb;
    p->ref_count++;
    pthread_mutex_unlock(&p->mu);
    emit_info_unlocked(p, cb, ud, leg, AV_INFO_TYPE_STATE_CHANGE, (int32_t)newState, "player_state_change");
    player_release_ref(p);
    pthread_mutex_lock(&p->mu);
}

static void *player_tick_thread(void *arg)
{
    OH_AVPlayer *p = (OH_AVPlayer *)arg;
    struct timespec last;
    clock_gettime(CLOCK_MONOTONIC, &last);

    while (1) {
        pthread_mutex_lock(&p->mu);
        while (!p->tickStop && p->state != AV_PLAYING) {
            pthread_cond_wait(&p->cv, &p->mu);
        }
        if (p->tickStop) {
            pthread_mutex_unlock(&p->mu);
            break;
        }
        float rate = (p->rate > 0.0f) ? p->rate : 1.0f;
        int32_t dur = p->duration;
        bool looping = p->looping;
        pthread_mutex_unlock(&p->mu);

        struct timespec req = { 0, 50000000L }; /* 50ms tick */
        nanosleep(&req, NULL);

        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        int64_t elapsedMs = ((int64_t)(now.tv_sec - last.tv_sec) * 1000LL) +
                            ((now.tv_nsec - last.tv_nsec) / 1000000LL);
        last = now;
        if (elapsedMs < 0) elapsedMs = 0;

        pthread_mutex_lock(&p->mu);
        if (p->tickStop || p->state != AV_PLAYING) {
            pthread_mutex_unlock(&p->mu);
            continue;
        }
        p->currentTime += (int32_t)((double)elapsedMs * (double)rate);
        if (dur > 0 && p->currentTime >= dur) {
            if (looping) {
                p->currentTime = 0;
            } else {
                p->currentTime = dur;
                OH_AVPlayerOnInfoCallback cb = p->onInfoCb;
                void *ud = p->onInfoUserData;
                AVPlayerCallback leg = p->legacyCb;
                p->state = AV_COMPLETED;
                p->ref_count++;
                pthread_mutex_unlock(&p->mu);
                emit_info_unlocked(p, cb, ud, leg, AV_INFO_TYPE_EOS, 0, NULL);
                pthread_mutex_lock(&p->mu);
                bool stillAlive = (!p->tickStop && p->state == AV_COMPLETED);
                cb = p->onInfoCb;
                ud = p->onInfoUserData;
                leg = p->legacyCb;
                pthread_mutex_unlock(&p->mu);
                if (stillAlive) {
                    emit_info_unlocked(p, cb, ud, leg, AV_INFO_TYPE_STATE_CHANGE, AV_COMPLETED, "player_state_change");
                }
                player_release_ref(p);
                continue;
            }
        }
        pthread_mutex_unlock(&p->mu);
    }
    player_release_ref(p);
    return NULL;
}

static void stop_tick_thread_locked(OH_AVPlayer *p)
{
    if (!p->tickRunning) return;
    p->tickStop = true;
    pthread_cond_broadcast(&p->cv);
    pthread_t th = p->tickThread;
    p->tickRunning = false;
    if (pthread_equal(pthread_self(), th)) {
        pthread_detach(th);
        return;
    }
    p->ref_count++;
    pthread_mutex_unlock(&p->mu);
    pthread_join(th, NULL);
    player_release_ref(p);
    pthread_mutex_lock(&p->mu);
}

static void cleanup_source_locked(OH_AVPlayer *p)
{
    free(p->url);
    p->url = NULL;
    p->fd = -1;
    p->fdOffset = 0;
    p->fdSize = 0;
    p->trackCount = 0;
    p->activeAudioTrack = -1;
    p->activeVideoTrack = -1;
    p->activeSubTrack = -1;
    p->videoWidth = 0;
    p->videoHeight = 0;
    p->duration = 0;
    p->currentTime = 0;
    if (p->extractor && g_ex.probed) {
        g_ex.exDelete(p->extractor);
        p->extractor = NULL;
    }
}

EXPORT OH_AVPlayer *OH_AVPlayer_Create(void)
{
    pthread_once(&g_avp_once, init_avp_apis);
    OH_AVPlayer *p = (OH_AVPlayer *)calloc(1, sizeof(*p));
    if (!p) return NULL;
    p->magic = HOA_AVP_MAGIC;
    p->ref_count = 1;
    pthread_mutex_init(&p->mu, NULL);
    pthread_cond_init(&p->cv, NULL);
    p->state = AV_IDLE;
    p->fd = -1;
    p->leftVolume = 1.0f;
    p->rightVolume = 1.0f;
    p->rate = 1.0f;
    p->speed = 1; /* AV_SPEED_FORWARD_1_00_X */
    p->activeAudioTrack = -1;
    p->activeVideoTrack = -1;
    p->activeSubTrack = -1;
    LOGD("OH_AVPlayer_Create() -> %p", (void *)p);
    return p;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetURLSource(OH_AVPlayer *player, const char *url)
{
    if (!valid_player(player) || !url || !url[0]) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_IDLE) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    cleanup_source_locked(player);
    player->url = strdup(url);
    if (!player->url) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_NO_MEMORY;
    }
    player->ref_count++;
    emit_state_change_locked(player, AV_INITIALIZED);
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetFDSource(OH_AVPlayer *player, int32_t fd, int64_t offset, int64_t size)
{
    if (!valid_player(player) || fd < 0 || offset < 0) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_IDLE) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    cleanup_source_locked(player);
    player->fd = fd;
    player->fdOffset = offset;
    player->fdSize = size;
    player->ref_count++;
    emit_state_change_locked(player, AV_INITIALIZED);
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Prepare(OH_AVPlayer *player)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_INITIALIZED && player->state != AV_STOPPED && player->state != AV_PREPARED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (player->state == AV_PREPARED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_OK;
    }

    if (g_ex.probed && !player->extractor && (player->url || player->fd >= 0)) {
        AMediaExtractor *ex = g_ex.exNew();
        if (ex) {
            int32_t st = -1;
            if (player->url && g_ex.exSetUrl) {
                st = g_ex.exSetUrl(ex, player->url);
            } else if (player->fd >= 0 && g_ex.exSetFd) {
                st = g_ex.exSetFd(ex, player->fd, (off_t)player->fdOffset,
                                   (off_t)(player->fdSize > 0 ? player->fdSize : 0x7FFFFFFFL));
            }
            if (st == 0) {
                size_t tc = g_ex.exGetTrackCount(ex);
                player->trackCount = (uint32_t)(tc > HOA_MAX_TRACKS ? HOA_MAX_TRACKS : tc);
                int64_t maxDurUs = 0;
                for (uint32_t i = 0; i < player->trackCount; i++) {
                    AMediaFormat *af = g_ex.exGetTrackFormat(ex, i);
                    if (!af) continue;
                    AvpTrackInfo *ti = &player->tracks[i];
                    memset(ti, 0, sizeof(*ti));
                    const char *mime = NULL;
                    if (g_ex.fmtGetString && g_ex.fmtGetString(af, "mime", &mime) && mime) {
                        snprintf(ti->mime, sizeof(ti->mime), "%s", mime);
                        if (strncmp(mime, "video/", 6) == 0) {
                            ti->trackType = 1;
                            if (player->activeVideoTrack < 0) player->activeVideoTrack = (int32_t)i;
                        } else if (strncmp(mime, "audio/", 6) == 0) {
                            ti->trackType = 0;
                            if (player->activeAudioTrack < 0) player->activeAudioTrack = (int32_t)i;
                        } else {
                            ti->trackType = 2;
                            if (player->activeSubTrack < 0) player->activeSubTrack = (int32_t)i;
                        }
                    }
                    if (g_ex.fmtGetInt32) {
                        g_ex.fmtGetInt32(af, "width", &ti->width);
                        g_ex.fmtGetInt32(af, "height", &ti->height);
                        g_ex.fmtGetInt32(af, "sample-rate", &ti->sampleRate);
                        g_ex.fmtGetInt32(af, "channel-count", &ti->channels);
                    }
                    if (g_ex.fmtGetInt64) {
                        g_ex.fmtGetInt64(af, "durationUs", &ti->durationUs);
                        if (ti->durationUs > maxDurUs) maxDurUs = ti->durationUs;
                    }
                    if (ti->trackType == 1 && ti->width > 0 && player->videoWidth == 0) {
                        player->videoWidth = ti->width;
                        player->videoHeight = ti->height;
                    }
                    if (g_ex.fmtDelete) g_ex.fmtDelete(af);
                }
                if (maxDurUs > 0) {
                    player->duration = (int32_t)(maxDurUs / 1000LL);
                }
                player->extractor = ex;
            } else {
                g_ex.exDelete(ex);
            }
        }
    }

    player->ref_count++;
    emit_state_change_locked(player, AV_PREPARED);
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Play(OH_AVPlayer *player)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_PREPARED && player->state != AV_PAUSED &&
        player->state != AV_COMPLETED && player->state != AV_PLAYING) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (player->state == AV_COMPLETED) {
        player->currentTime = 0;
    }
    if (!player->tickRunning) {
        player->tickStop = false;
        player->ref_count++;
        if (pthread_create(&player->tickThread, NULL, player_tick_thread, player) == 0) {
            player->tickRunning = true;
        } else {
            player->ref_count--;
        }
    }
    player->ref_count++;
    emit_state_change_locked(player, AV_PLAYING);
    if (player->state != AV_RELEASED) {
        pthread_cond_broadcast(&player->cv);
    }
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Pause(OH_AVPlayer *player)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_PLAYING && player->state != AV_PAUSED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    player->ref_count++;
    emit_state_change_locked(player, AV_PAUSED);
    if (player->state != AV_RELEASED) {
        pthread_cond_broadcast(&player->cv);
    }
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Stop(OH_AVPlayer *player)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state == AV_IDLE || player->state == AV_INITIALIZED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    player->currentTime = 0;
    player->ref_count++;
    emit_state_change_locked(player, AV_STOPPED);
    if (player->state != AV_RELEASED) {
        pthread_cond_broadcast(&player->cv);
    }
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Reset(OH_AVPlayer *player)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    cleanup_source_locked(player);
    player->ref_count++;
    emit_state_change_locked(player, AV_IDLE);
    if (player->state != AV_RELEASED) {
        pthread_cond_broadcast(&player->cv);
    }
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Release(OH_AVPlayer *player)
{
    if (!player) return AV_ERR_OK;
    if (player->magic != HOA_AVP_MAGIC) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state == AV_RELEASED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_OK;
    }
    player->magic = 0;
    player->state = AV_RELEASED;
    stop_tick_thread_locked(player);
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_ReleaseSync(OH_AVPlayer *player)
{
    return OH_AVPlayer_Release(player);
}

EXPORT OH_AVErrCode OH_AVPlayer_SetVolume(OH_AVPlayer *player, float leftVolume, float rightVolume)
{
    if (!valid_player(player) || leftVolume < 0.0f || rightVolume < 0.0f) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->leftVolume = leftVolume;
    player->rightVolume = rightVolume;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_Seek(OH_AVPlayer *player, int32_t mSeconds, int32_t mode)
{
    if (!valid_player(player) || mSeconds < 0) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_PREPARED && player->state != AV_PLAYING &&
        player->state != AV_PAUSED && player->state != AV_COMPLETED) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    if (player->duration > 0 && mSeconds > player->duration) {
        mSeconds = player->duration;
    }
    player->currentTime = mSeconds;
    if (player->extractor && g_ex.exSeekTo) {
        g_ex.exSeekTo(player->extractor, (int64_t)mSeconds * 1000LL, mode);
    }
    OH_AVPlayerOnInfoCallback cb = player->onInfoCb;
    void *ud = player->onInfoUserData;
    AVPlayerCallback leg = player->legacyCb;
    player->ref_count++;
    pthread_mutex_unlock(&player->mu);
    emit_info_unlocked(player, cb, ud, leg, AV_INFO_TYPE_SEEKDONE, mSeconds, "seek_done");
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetCurrentTime(OH_AVPlayer *player, int32_t *currentTime)
{
    if (!valid_player(player) || !currentTime) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *currentTime = player->currentTime;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetVideoWidth(OH_AVPlayer *player, int32_t *videoWidth)
{
    if (!valid_player(player) || !videoWidth) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *videoWidth = player->videoWidth;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetVideoHeight(OH_AVPlayer *player, int32_t *videoHeight)
{
    if (!valid_player(player) || !videoHeight) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *videoHeight = player->videoHeight;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetPlaybackSpeed(OH_AVPlayer *player, int32_t speed)
{
    if (!valid_player(player) || speed < 0 || speed > 9) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->speed = speed;
    player->rate = speed_enum_to_rate(speed);
    OH_AVPlayerOnInfoCallback cb = player->onInfoCb;
    void *ud = player->onInfoUserData;
    AVPlayerCallback leg = player->legacyCb;
    player->ref_count++;
    pthread_mutex_unlock(&player->mu);
    emit_info_unlocked(player, cb, ud, leg, AV_INFO_TYPE_SPEEDDONE, speed, "speed_done");
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetPlaybackRate(OH_AVPlayer *player, float rate)
{
    if (!valid_player(player) || rate <= 0.0f) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->rate = rate;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetPlaybackSpeed(OH_AVPlayer *player, int32_t *speed)
{
    if (!valid_player(player) || !speed) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *speed = player->speed;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetPlaybackRate(OH_AVPlayer *player, float *rate)
{
    if (!valid_player(player) || !rate) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *rate = player->rate;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetAudioRendererInfo(OH_AVPlayer *player, int32_t streamUsage) { (void)streamUsage; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetVolumeMode(OH_AVPlayer *player, int32_t mode) { (void)mode; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetAudioInterruptMode(OH_AVPlayer *player, int32_t interruptMode) { (void)interruptMode; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetAudioEffectMode(OH_AVPlayer *player, int32_t effectMode) { (void)effectMode; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SelectBitRate(OH_AVPlayer *player, uint32_t bitRate) { (void)bitRate; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

EXPORT OH_AVErrCode OH_AVPlayer_SetVideoSurface(OH_AVPlayer *player, void *window)
{
    if (!valid_player(player) || !window) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->videoWindow = window;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetDuration(OH_AVPlayer *player, int32_t *duration)
{
    if (!valid_player(player) || !duration) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *duration = player->duration;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetState(OH_AVPlayer *player, AVPlayerState *state)
{
    if (!valid_player(player) || !state) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    *state = player->state;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT bool OH_AVPlayer_IsPlaying(OH_AVPlayer *player)
{
    if (!valid_player(player)) return false;
    pthread_mutex_lock(&player->mu);
    bool playing = (player->state == AV_PLAYING);
    pthread_mutex_unlock(&player->mu);
    return playing;
}

EXPORT bool OH_AVPlayer_IsLooping(OH_AVPlayer *player)
{
    if (!valid_player(player)) return false;
    pthread_mutex_lock(&player->mu);
    bool loop = player->looping;
    pthread_mutex_unlock(&player->mu);
    return loop;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetLooping(OH_AVPlayer *player, bool loop)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->looping = loop;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetPlayerCallback(OH_AVPlayer *player, AVPlayerCallback callback)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->legacyCb = callback;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SelectTrack(OH_AVPlayer *player, int32_t index)
{
    if (!valid_player(player) || index < 0) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if ((uint32_t)index >= player->trackCount && player->trackCount > 0) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_VAL;
    }
    if (player->extractor && g_ex.exSelectTrack) {
        g_ex.exSelectTrack(player->extractor, (size_t)index);
    }
    if ((uint32_t)index < player->trackCount) {
        int32_t tt = player->tracks[index].trackType;
        if (tt == 0) player->activeAudioTrack = index;
        else if (tt == 1) player->activeVideoTrack = index;
        else player->activeSubTrack = index;
    }
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_DeselectTrack(OH_AVPlayer *player, int32_t index)
{
    if (!valid_player(player) || index < 0) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->extractor && g_ex.exUnselectTrack) {
        g_ex.exUnselectTrack(player->extractor, (size_t)index);
    }
    if (player->activeAudioTrack == index) player->activeAudioTrack = -1;
    if (player->activeVideoTrack == index) player->activeVideoTrack = -1;
    if (player->activeSubTrack == index) player->activeSubTrack = -1;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_GetCurrentTrack(OH_AVPlayer *player, int32_t trackType, int32_t *index)
{
    if (!valid_player(player) || !index) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (trackType == 0) *index = player->activeAudioTrack;
    else if (trackType == 1) *index = player->activeVideoTrack;
    else if (trackType == 2) *index = player->activeSubTrack;
    else *index = -1;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetMediaKeySystemInfoCallback(OH_AVPlayer *player, void *callback) { (void)callback; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_GetMediaKeySystemInfo(OH_AVPlayer *player, void *info) { (void)info; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetDecryptionConfig(OH_AVPlayer *player, void *session, bool secureVideoPath) { (void)session; (void)secureVideoPath; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

EXPORT OH_AVErrCode OH_AVPlayer_SetOnInfoCallback(OH_AVPlayer *player, void *callback, void *userData)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->onInfoCb = (OH_AVPlayerOnInfoCallback)callback;
    player->onInfoUserData = userData;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetOnErrorCallback(OH_AVPlayer *player, void *callback, void *userData)
{
    if (!valid_player(player)) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->onErrorCb = (OH_AVPlayerOnErrorCallback)callback;
    player->onErrorUserData = userData;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetDataSource(OH_AVPlayer *player, void *datasrc, void *userData)
{
    (void)userData;
    if (!valid_player(player) || !datasrc) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    if (player->state != AV_IDLE) {
        pthread_mutex_unlock(&player->mu);
        return AV_ERR_INVALID_STATE;
    }
    player->ref_count++;
    emit_state_change_locked(player, AV_INITIALIZED);
    pthread_mutex_unlock(&player->mu);
    player_release_ref(player);
    return AV_ERR_OK;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetLoudnessGain(OH_AVPlayer *player, float loudnessGain) { (void)loudnessGain; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

EXPORT void *OH_AVPlayer_GetTrackFormat(OH_AVPlayer *player, uint32_t trackIndex)
{
    if (!valid_player(player) || !g_fmt.create) return NULL;
    pthread_mutex_lock(&player->mu);
    if (trackIndex >= player->trackCount) {
        pthread_mutex_unlock(&player->mu);
        return NULL;
    }
    AvpTrackInfo ti = player->tracks[trackIndex];
    pthread_mutex_unlock(&player->mu);

    void *fmt = g_fmt.create();
    if (!fmt) return NULL;
    if (g_fmt.setInt) {
        g_fmt.setInt(fmt, "track_type", ti.trackType);
        if (ti.width > 0) g_fmt.setInt(fmt, "width", ti.width);
        if (ti.height > 0) g_fmt.setInt(fmt, "height", ti.height);
        if (ti.sampleRate > 0) g_fmt.setInt(fmt, "sample_rate", ti.sampleRate);
        if (ti.channels > 0) g_fmt.setInt(fmt, "channel_count", ti.channels);
    }
    if (g_fmt.setLong && ti.durationUs > 0) {
        g_fmt.setLong(fmt, "duration", ti.durationUs);
    }
    if (g_fmt.setString && ti.mime[0]) {
        g_fmt.setString(fmt, "codec_mime", ti.mime);
    }
    return fmt;
}

EXPORT void *OH_AVPlayer_GetMediaDescription(OH_AVPlayer *player)
{
    if (!valid_player(player) || !g_fmt.create) return NULL;
    void *fmt = g_fmt.create();
    if (!fmt) return NULL;
    pthread_mutex_lock(&player->mu);
    if (g_fmt.setInt) {
        g_fmt.setInt(fmt, "track_count", (int32_t)player->trackCount);
        if (player->videoWidth > 0) g_fmt.setInt(fmt, "width", player->videoWidth);
        if (player->videoHeight > 0) g_fmt.setInt(fmt, "height", player->videoHeight);
    }
    if (g_fmt.setLong) {
        g_fmt.setLong(fmt, "duration", (int64_t)player->duration * 1000LL);
    }
    pthread_mutex_unlock(&player->mu);
    return fmt;
}

EXPORT void *OH_AVPlayer_GetTrackDescription(OH_AVPlayer *player, uint32_t index)
{
    return OH_AVPlayer_GetTrackFormat(player, index);
}

EXPORT void *OH_AVPlayer_GetPlaybackStatisticMetrics(OH_AVPlayer *player) { (void)player; return NULL; }
EXPORT OH_AVErrCode OH_AVPlayer_AddFdSubtitleSource(OH_AVPlayer *player, int32_t fd, int64_t offset, int64_t size) { (void)offset; (void)size; return (valid_player(player) && fd >= 0) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_AddUrlSubtitleSource(OH_AVPlayer *player, const char *url) { return (valid_player(player) && url) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetPlaybackRange(OH_AVPlayer *player, int32_t mSecondsStart, int32_t mSecondsEnd, bool closestRange) { (void)closestRange; return (valid_player(player) && mSecondsStart >= 0 && mSecondsEnd >= mSecondsStart) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

EXPORT OH_AVErrCode OH_AVPlayer_SetMediaMuted(OH_AVPlayer *player, int32_t mediaType, bool muted)
{
    if (!valid_player(player) || mediaType < 0 || mediaType >= 4) return AV_ERR_INVALID_VAL;
    pthread_mutex_lock(&player->mu);
    player->muted[mediaType] = muted;
    pthread_mutex_unlock(&player->mu);
    return AV_ERR_OK;
}

EXPORT int32_t OH_AVPlayer_GetPlaybackPosition(OH_AVPlayer *player)
{
    if (!valid_player(player)) return -1;
    pthread_mutex_lock(&player->mu);
    int32_t t = player->currentTime;
    pthread_mutex_unlock(&player->mu);
    return t;
}

EXPORT bool OH_AVPlayer_IsSeekContinuousSupported(OH_AVPlayer *player) { (void)player; return false; }
EXPORT OH_AVErrCode OH_AVPlayer_SelectTrackWithMode(OH_AVPlayer *player, int32_t index, int32_t mode) { (void)mode; return OH_AVPlayer_SelectTrack(player, index); }
EXPORT OH_AVErrCode OH_AVPlayer_SetAmplitudeUpdateCallback(OH_AVPlayer *player, void *callback, void *userData) { (void)callback; (void)userData; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetSeiReceivedCallback(OH_AVPlayer *player, const int32_t *payloadTypes, uint32_t typeNum, void *callback, void *userData) { (void)payloadTypes; (void)typeNum; (void)callback; (void)userData; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetTargetVideoWindowSize(OH_AVPlayer *player, int32_t width, int32_t height) { (void)width; (void)height; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetVideoSuperResolutionEnable(OH_AVPlayer *player, bool enabled) { (void)enabled; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT OH_AVErrCode OH_AVPlayer_SetPlaybackStrategy(OH_AVPlayer *player, void *strategy) { (void)strategy; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT void *OH_AVPlayer_GetPlaybackInfo(OH_AVPlayer *player) { return OH_AVPlayer_GetMediaDescription(player); }
EXPORT OH_AVErrCode OH_AVPlayer_SetMediaSource(OH_AVPlayer *player, void *source) { return (valid_player(player) && source) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }

EXPORT uint32_t OH_AVPlayer_GetTrackCount(OH_AVPlayer *player)
{
    if (!valid_player(player)) return 0;
    pthread_mutex_lock(&player->mu);
    uint32_t tc = player->trackCount;
    pthread_mutex_unlock(&player->mu);
    return tc;
}

EXPORT OH_AVErrCode OH_AVPlayer_SetPCMOutputCallback(OH_AVPlayer *player, void *callback, void *userData) { (void)callback; (void)userData; return valid_player(player) ? AV_ERR_OK : AV_ERR_INVALID_VAL; }
EXPORT void *OH_AVPlayer_SetVideoSideOutput(OH_AVPlayer *player, void *window) { (void)player; (void)window; return NULL; }
