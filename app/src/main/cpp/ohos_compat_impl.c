/*
 * ohos_compat_impl.c -- Real Android/POSIX-backed implementations for OHOS NDK
 * APIs in libohos_compat.so.
 *
 * Covers:
 *   - libqos:                  setpriority()-based thread QoS
 *   - libhitrace_ndk.z:        Android ATrace (Systrace/Perfetto)
 *   - libohhidebug:            /proc/self/statm & smaps_rollup memory info
 *   - libohfileuri:            file:// URI <-> local path conversion
 *   - libability_runtime:      bundleName lookup from HAP module.json
 *   - libnative_vsync:         Android AChoreographer + monotonic fallback VSync
 *   - libnative_display_soloist: VSync-paced DisplaySoloist with safe teardown
 *   - libnative_window_manager: KeepScreenOn via JNI
 *   - libimage_source:         OH_DecodingOptions_*, OH_ImageSourceInfo_*,
 *                              OH_ImageSourceNative_* (AImageDecoder + BMP/PNG/GIF/JPEG/WebP)
 *   - libimage_packer_ndk.z:   OH_ImagePacker_*, OH_ImagePackerNative_* (PNG/BMP + JNI JPEG/WebP)
 *   - librcp_c:                HMS_Rcp_* headers, request, session, HTTP Fetch/FetchSync
 */

#ifdef __ANDROID__
#include <android/choreographer.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/trace.h>
#include <jni.h>
#define LOG_TAG "HOA-COMPAT"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#endif

#include <arpa/inet.h>
#include <dirent.h>
#include <dlfcn.h>
#include <sys/syscall.h>
#include <sys/uio.h>
#include <errno.h>
#include <netdb.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#define EXPORT __attribute__((visibility("default")))

/* ── External PixelMap NDK symbols (from libpixelmap_ndk.z.so) ──────────── */

typedef struct OH_PixelmapNative OH_PixelmapNative;
typedef struct OH_Pixelmap_InitializationOptions OH_Pixelmap_InitializationOptions;
typedef struct OH_Pixelmap_ImageInfo OH_Pixelmap_ImageInfo;

typedef struct {
    uint32_t width;
    uint32_t height;
} Image_Size;

typedef struct {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
} Image_Region;

extern int32_t OH_PixelmapInitializationOptions_Create(OH_Pixelmap_InitializationOptions **options);
extern int32_t OH_PixelmapInitializationOptions_Release(OH_Pixelmap_InitializationOptions *options);
extern int32_t OH_PixelmapInitializationOptions_SetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t width);
extern int32_t OH_PixelmapInitializationOptions_SetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t height);
extern int32_t OH_PixelmapInitializationOptions_SetRowStride(OH_Pixelmap_InitializationOptions *options, uint32_t rowStride);
extern int32_t OH_PixelmapInitializationOptions_SetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t pixelFormat);
extern int32_t OH_PixelmapInitializationOptions_SetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t srcPixelFormat);
extern int32_t OH_PixelmapInitializationOptions_SetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t alphaType);

extern int32_t OH_PixelmapImageInfo_Create(OH_Pixelmap_ImageInfo **info);
extern int32_t OH_PixelmapImageInfo_Release(OH_Pixelmap_ImageInfo *info);
extern int32_t OH_PixelmapImageInfo_GetWidth(OH_Pixelmap_ImageInfo *info, uint32_t *width);
extern int32_t OH_PixelmapImageInfo_GetHeight(OH_Pixelmap_ImageInfo *info, uint32_t *height);
extern int32_t OH_PixelmapImageInfo_GetRowStride(OH_Pixelmap_ImageInfo *info, uint32_t *rowStride);
extern int32_t OH_PixelmapImageInfo_GetPixelFormat(OH_Pixelmap_ImageInfo *info, int32_t *pixelFormat);

extern int32_t OH_PixelmapNative_CreatePixelmap(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, OH_PixelmapNative **pixelmap);
extern int32_t OH_PixelmapNative_ReadPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize);
extern int32_t OH_PixelmapNative_GetImageInfo(OH_PixelmapNative *pixelmap, OH_Pixelmap_ImageInfo *imageInfo);
extern int32_t OH_PixelmapNative_ApplyCrop(OH_PixelmapNative *pixelmap, Image_Region *region);
extern int32_t OH_PixelmapNative_ApplyScale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY);
extern int32_t OH_PixelmapNative_ApplyRotate(OH_PixelmapNative *pixelmap, float angle);
extern int32_t OH_PixelmapNative_Release(OH_PixelmapNative *pixelmap);
extern int32_t OH_PixelmapNative_Clone(OH_PixelmapNative *srcPixelmap, OH_PixelmapNative **dstPixelmap);
extern int32_t OH_PixelMapNative_ConvertPixelFormat(OH_PixelmapNative *srcPixelMap,
    OH_PixelmapNative **destPixelMap, int32_t destPixelFormat);

/* ── 1. libqos ──────────────────────────────────────────────────────────── */

typedef enum {
    QOS_BACKGROUND = 0,
    QOS_UTILITY = 1,
    QOS_DEFAULT = 2,
    QOS_USER_INITIATED = 3,
    QOS_DEADLINE_REQUEST = 4,
    QOS_USER_INTERACTIVE = 5,
} QoS_Level;

static int qos_to_nice(QoS_Level level)
{
    switch (level) {
        case QOS_BACKGROUND:       return 10;
        case QOS_UTILITY:          return 4;
        case QOS_DEFAULT:          return 0;
        case QOS_USER_INITIATED:   return -4;
        case QOS_DEADLINE_REQUEST: return -8;
        case QOS_USER_INTERACTIVE: return -10;
        default:                   return 0;
    }
}

EXPORT int OH_QoS_SetThreadQoS(QoS_Level level)
{
    if (level < QOS_BACKGROUND || level > QOS_USER_INTERACTIVE) {
        return -1;
    }
    if (setpriority(PRIO_PROCESS, 0, qos_to_nice(level)) != 0 && errno != EACCES && errno != EPERM) {
        return -1;
    }
    return 0;
}

EXPORT int OH_QoS_ResetThreadQoS(void)
{
    setpriority(PRIO_PROCESS, 0, 0);
    return 0;
}

EXPORT int OH_QoS_GetThreadQoS(QoS_Level *level)
{
    if (!level) return -1;
    errno = 0;
    int prio = getpriority(PRIO_PROCESS, 0);
    if (prio == -1 && errno != 0) return -1;
    if (prio >= 8)       *level = QOS_BACKGROUND;
    else if (prio >= 2)  *level = QOS_UTILITY;
    else if (prio >= -2) *level = QOS_DEFAULT;
    else if (prio >= -6) *level = QOS_USER_INITIATED;
    else if (prio >= -9) *level = QOS_DEADLINE_REQUEST;
    else                 *level = QOS_USER_INTERACTIVE;
    return 0;
}

/* ── 2. libhitrace_ndk.z ────────────────────────────────────────────────── */

EXPORT void OH_HiTrace_StartTrace(const char *name)
{
#ifdef __ANDROID__
    if (name) ATrace_beginSection(name);
#else
    (void)name;
#endif
}

EXPORT void OH_HiTrace_FinishTrace(void)
{
#ifdef __ANDROID__
    ATrace_endSection();
#endif
}

EXPORT void OH_HiTrace_StartAsyncTrace(const char *name, int32_t taskId)
{
#ifdef __ANDROID__
    if (name) ATrace_beginAsyncSection(name, taskId);
#else
    (void)name; (void)taskId;
#endif
}

EXPORT void OH_HiTrace_FinishAsyncTrace(const char *name, int32_t taskId)
{
#ifdef __ANDROID__
    if (name) ATrace_endAsyncSection(name, taskId);
#else
    (void)name; (void)taskId;
#endif
}

EXPORT void OH_HiTrace_CountTrace(const char *name, int64_t count)
{
#ifdef __ANDROID__
    if (name) ATrace_setCounter(name, count);
#else
    (void)name; (void)count;
#endif
}

/* ── 3. libohhidebug ────────────────────────────────────────────────────── */

typedef struct {
    uint32_t pss;
    uint32_t vss;
    uint32_t rss;
    uint32_t privateDirty;
    uint32_t sharedDirty;
    uint32_t privateClean;
    uint32_t sharedClean;
} HiDebug_NativeMemInfo;

static uint32_t parse_kb_line(const char *line)
{
    const char *p = strchr(line, ':');
    if (!p) return 0;
    return (uint32_t)strtoull(p + 1, NULL, 10);
}

EXPORT int OH_HiDebug_GetAppNativeMemInfo(HiDebug_NativeMemInfo *memoryInfo)
{
    if (!memoryInfo) return -1;
    memset(memoryInfo, 0, sizeof(*memoryInfo));

    long page_kb = sysconf(_SC_PAGESIZE) / 1024;
    if (page_kb <= 0) page_kb = 4;

    FILE *f = fopen("/proc/self/statm", "r");
    if (f) {
        unsigned long size_pages = 0, rss_pages = 0, shared_pages = 0;
        if (fscanf(f, "%lu %lu %lu", &size_pages, &rss_pages, &shared_pages) >= 2) {
            memoryInfo->vss = (uint32_t)(size_pages * (unsigned long)page_kb);
            memoryInfo->rss = (uint32_t)(rss_pages * (unsigned long)page_kb);
        }
        fclose(f);
    }

    FILE *rollup = fopen("/proc/self/smaps_rollup", "r");
    if (rollup) {
        char buf[256];
        while (fgets(buf, sizeof(buf), rollup)) {
            if (strncmp(buf, "Pss:", 4) == 0) {
                memoryInfo->pss = parse_kb_line(buf);
            } else if (strncmp(buf, "Shared_Clean:", 13) == 0) {
                memoryInfo->sharedClean = parse_kb_line(buf);
            } else if (strncmp(buf, "Shared_Dirty:", 13) == 0) {
                memoryInfo->sharedDirty = parse_kb_line(buf);
            } else if (strncmp(buf, "Private_Clean:", 14) == 0) {
                memoryInfo->privateClean = parse_kb_line(buf);
            } else if (strncmp(buf, "Private_Dirty:", 14) == 0) {
                memoryInfo->privateDirty = parse_kb_line(buf);
            }
        }
        fclose(rollup);
    } else {
        memoryInfo->pss = memoryInfo->rss;
    }
    return 0;
}

/* ── 4. libohfileuri ────────────────────────────────────────────────────── */

EXPORT int OH_FileUri_GetUriFromPath(const char *path, unsigned int length, char **result)
{
    if (!path || !result) return 401;
    size_t len = length ? (size_t)length : strlen(path);
    const char *prefix = "file://";
    size_t plen = strlen(prefix);
    if (len >= plen && strncmp(path, prefix, plen) == 0) {
        char *out = (char *)malloc(len + 1);
        if (!out) return 13900011;
        memcpy(out, path, len);
        out[len] = '\0';
        *result = out;
        return 0;
    }
    char *out = (char *)malloc(plen + len + 2);
    if (!out) return 13900011;
    memcpy(out, prefix, plen);
    if (len > 0 && path[0] != '/') {
        out[plen] = '/';
        memcpy(out + plen + 1, path, len);
        out[plen + 1 + len] = '\0';
    } else {
        memcpy(out + plen, path, len);
        out[plen + len] = '\0';
    }
    *result = out;
    return 0;
}

EXPORT int OH_FileUri_GetPathFromUri(const char *uri, unsigned int length, char **result)
{
    if (!uri || !result) return 401;
    size_t len = length ? (size_t)length : strlen(uri);
    const char *prefix = "file://";
    size_t plen = strlen(prefix);
    const char *start = uri;
    size_t out_len = len;
    if (len >= plen && strncmp(uri, prefix, plen) == 0) {
        start = uri + plen;
        out_len = len - plen;
        if (out_len > 0 && start[0] != '/') {
            const char *slash = (const char *)memchr(start, '/', out_len);
            if (slash) {
                out_len -= (size_t)(slash - start);
                start = slash;
            }
        }
    }
    char *out = (char *)malloc(out_len + 1);
    if (!out) return 13900011;
    memcpy(out, start, out_len);
    out[out_len] = '\0';
    *result = out;
    return 0;
}

EXPORT bool OH_FileUri_IsValidUri(const char *uri, unsigned int length)
{
    if (!uri) return false;
    size_t len = length ? (size_t)length : strlen(uri);
    return len >= 7 && strncmp(uri, "file://", 7) == 0;
}

EXPORT int OH_FileUri_GetFullDirectoryUri(const char *uri, unsigned int length, char **result)
{
    if (!uri || !result) return 401;
    size_t len = length ? (size_t)length : strlen(uri);
    while (len > 0 && uri[len - 1] == '/') len--;
    const char *slash = NULL;
    for (size_t i = len; i > 0; i--) {
        if (uri[i - 1] == '/') {
            slash = uri + (i - 1);
            break;
        }
    }
    size_t dir_len = slash ? (size_t)(slash - uri) : 0;
    char *out = (char *)malloc(dir_len + 1);
    if (!out) return 13900011;
    if (dir_len > 0) memcpy(out, uri, dir_len);
    out[dir_len] = '\0';
    *result = out;
    return 0;
}

EXPORT int OH_FileUri_GetFileName(const char *uri, unsigned int length, char **result)
{
    if (!uri || !result) return 401;
    size_t len = length ? (size_t)length : strlen(uri);
    while (len > 0 && uri[len - 1] == '/') len--;
    size_t start = 0;
    for (size_t i = len; i > 0; i--) {
        if (uri[i - 1] == '/') {
            start = i;
            break;
        }
    }
    size_t name_len = len - start;
    char *out = (char *)malloc(name_len + 1);
    if (!out) return 13900011;
    if (name_len > 0) memcpy(out, uri + start, name_len);
    out[name_len] = '\0';
    *result = out;
    return 0;
}

/* ── 5. libability_runtime ──────────────────────────────────────────────── */

static char g_cached_bundle[256] = {0};
static pthread_mutex_t g_bundle_mu = PTHREAD_MUTEX_INITIALIZER;

static void detect_bundle_name_locked(void)
{
    const char *env_base = getenv("HOA_HAP_DIR");
    const char *base = (env_base && env_base[0]) ? env_base : "/data/user/0/app.hackeris.hoa/files/hap";
    DIR *d = opendir(base);
    if (!d) return;

    time_t newest = 0;
    char best_module[512] = {0};
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char mod_path[512];
        snprintf(mod_path, sizeof(mod_path), "%s/%s/module.json", base, ent->d_name);
        struct stat st;
        if (stat(mod_path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime >= newest) {
            newest = st.st_mtime;
            snprintf(best_module, sizeof(best_module), "%s", mod_path);
        }
    }
    closedir(d);

    if (!best_module[0]) return;
    FILE *f = fopen(best_module, "rb");
    if (!f) return;
    char *buf = (char *)malloc(65536);
    if (buf) {
        size_t n = fread(buf, 1, 65535, f);
        buf[n] = '\0';
        const char *p = strstr(buf, "\"bundleName\"");
        if (p) {
            p += strlen("\"bundleName\"");
            while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
            if (*p == ':') {
                p++;
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                if (*p == '"') {
                    p++;
                    size_t i = 0;
                    while (*p && *p != '"' && i < sizeof(g_cached_bundle) - 1) {
                        g_cached_bundle[i++] = *p++;
                    }
                    g_cached_bundle[i] = '\0';
                }
            }
        }
        free(buf);
    }
    fclose(f);
}

EXPORT int32_t OH_AbilityRuntime_ApplicationContextGetBundleName(
    char *buffer, int32_t bufferSize, int32_t *writeLength)
{
    if (!buffer || !writeLength || bufferSize <= 0) return 401;
    pthread_mutex_lock(&g_bundle_mu);
    if (!g_cached_bundle[0]) {
        detect_bundle_name_locked();
    }
    if (!g_cached_bundle[0]) {
        pthread_mutex_unlock(&g_bundle_mu);
        return 16000011; /* ABILITY_RUNTIME_ERROR_CODE_CONTEXT_NOT_EXIST */
    }
    int32_t len = (int32_t)strlen(g_cached_bundle);
    if (bufferSize <= len) {
        pthread_mutex_unlock(&g_bundle_mu);
        return 401;
    }
    memcpy(buffer, g_cached_bundle, (size_t)len + 1);
    *writeLength = len;
    pthread_mutex_unlock(&g_bundle_mu);
    return 0;
}

/* ── 6. libnative_vsync ─────────────────────────────────────────────────── */

typedef void (*OH_NativeVSync_FrameCallback)(long long timestamp, void *data);

typedef struct {
    int32_t min;
    int32_t max;
    int32_t expected;
} OH_NativeVSync_ExpectedRateRange;

struct vsync_cb_node {
    OH_NativeVSync_FrameCallback cb;
    void *data;
    struct vsync_cb_node *next;
};

typedef struct OH_NativeVSync OH_NativeVSync;
struct OH_NativeVSync {
    pthread_mutex_t mu;
    OH_NativeVSync_FrameCallback single_cb;
    void *single_data;
    struct vsync_cb_node *multi_head;
    bool pending;
    bool destroyed;
    bool dvsync_enabled;
    int ref_count;
    long long last_ts;
    long long period_ns;
    OH_NativeVSync_ExpectedRateRange rate_range;
};

static pthread_mutex_t g_vsync_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_vsync_cond = PTHREAD_COND_INITIALIZER;
static bool g_vsync_started = false;
static bool g_vsync_ready = false;
static bool g_vsync_use_timer = false;
#ifdef __ANDROID__
static ALooper *g_vsync_looper = NULL;
static AChoreographer *g_choreographer = NULL;
static int g_wake_fds[2] = {-1, -1};
#endif

struct vsync_post_item {
    struct OH_NativeVSync *vsync;
    struct vsync_post_item *next;
};
static struct vsync_post_item *g_post_head = NULL;

// ── Preallocated post pool ──
//
// schedule_vsync used to malloc() a post item (and vsync_retain()'s mutex
// pair) on every frame; free-list them instead.  Also coalesce the wake-pipe
// write: if a wake is already pending, no need to write another byte.
#define VSYNC_POST_POOL_SIZE 64
static struct vsync_post_item g_post_pool[VSYNC_POST_POOL_SIZE];
static struct vsync_post_item *g_post_free = NULL;
static int g_post_pool_init = 0;
static int g_wake_pending = 0;

// Both helpers must be called with g_vsync_mu held.
// The pool is fixed-size; when exhausted we fall back to malloc/free so the
// frame path never fails just because more than 64 vsyncs are queued.
static struct vsync_post_item *vsync_post_alloc_locked(void)
{
    if (!g_post_pool_init) {
        for (int i = 0; i < VSYNC_POST_POOL_SIZE - 1; i++)
            g_post_pool[i].next = &g_post_pool[i + 1];
        g_post_pool[VSYNC_POST_POOL_SIZE - 1].next = NULL;
        g_post_free = &g_post_pool[0];
        g_post_pool_init = 1;
    }
    struct vsync_post_item *it = g_post_free;
    if (it) {
        g_post_free = it->next;
        return it;
    }
    return (struct vsync_post_item *)malloc(sizeof(*it));
}

static void vsync_post_free_locked(struct vsync_post_item *it)
{
    if (it >= &g_post_pool[0] && it < &g_post_pool[VSYNC_POST_POOL_SIZE]) {
        it->next = g_post_free;
        g_post_free = it;
    } else {
        free(it);
    }
}

static void vsync_retain(struct OH_NativeVSync *v)
{
    pthread_mutex_lock(&v->mu);
    v->ref_count++;
    pthread_mutex_unlock(&v->mu);
}

static void vsync_release(struct OH_NativeVSync *v)
{
    pthread_mutex_lock(&v->mu);
    int rem = --v->ref_count;
    pthread_mutex_unlock(&v->mu);
    if (rem <= 0) {
        pthread_mutex_destroy(&v->mu);
        free(v);
    }
}

static void dispatch_vsync_frame(int64_t frame_time_ns, struct OH_NativeVSync *v)
{
    if (!v) return;

    pthread_mutex_lock(&v->mu);
    if (v->destroyed) {
        v->pending = false;
        v->single_cb = NULL;
        while (v->multi_head) {
            struct vsync_cb_node *nx = v->multi_head->next;
            free(v->multi_head);
            v->multi_head = nx;
        }
        pthread_mutex_unlock(&v->mu);
        vsync_release(v);
        return;
    }

    if (v->last_ts > 0 && frame_time_ns > v->last_ts) {
        long long delta = (long long)(frame_time_ns - v->last_ts);
        if (delta > 1000000LL && delta < 100000000LL) {
            v->period_ns = delta;
        }
    }
    v->last_ts = (long long)frame_time_ns;
    v->pending = false;

    OH_NativeVSync_FrameCallback single = v->single_cb;
    void *single_data = v->single_data;
    v->single_cb = NULL;
    v->single_data = NULL;

    /* Reverse list so callbacks fire in FIFO submission order */
    struct vsync_cb_node *rev = NULL;
    struct vsync_cb_node *cur = v->multi_head;
    v->multi_head = NULL;
    while (cur) {
        struct vsync_cb_node *nx = cur->next;
        cur->next = rev;
        rev = cur;
        cur = nx;
    }
    pthread_mutex_unlock(&v->mu);

    if (single) {
        single((long long)frame_time_ns, single_data);
    }
    while (rev) {
        struct vsync_cb_node *next = rev->next;
        if (rev->cb) {
            rev->cb((long long)frame_time_ns, rev->data);
        }
        free(rev);
        rev = next;
    }
    vsync_release(v);
}

#ifdef __ANDROID__
static void on_choreographer_frame(int64_t frame_time_ns, void *user_data)
{
    dispatch_vsync_frame(frame_time_ns, (struct OH_NativeVSync *)user_data);
}

static int on_wake_pipe(int fd, int events, void *data)
{
    (void)events;
    (void)data;
    char buf[64];
    while (read(fd, buf, sizeof(buf)) > 0) {}

    pthread_mutex_lock(&g_vsync_mu);
    struct vsync_post_item *list = g_post_head;
    g_post_head = NULL;
    g_wake_pending = 0;
    AChoreographer *ch = g_choreographer;
    pthread_mutex_unlock(&g_vsync_mu);

    while (list) {
        struct vsync_post_item *next = list->next;
        if (ch && list->vsync) {
            AChoreographer_postFrameCallback64(ch, on_choreographer_frame, list->vsync);
        } else if (list->vsync) {
            struct timespec ts;
            clock_gettime(CLOCK_MONOTONIC, &ts);
            int64_t ns = (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
            dispatch_vsync_frame(ns, list->vsync);
        }
        pthread_mutex_lock(&g_vsync_mu);
        vsync_post_free_locked(list);
        pthread_mutex_unlock(&g_vsync_mu);
        list = next;
    }
    return 1;
}
#endif

static void *vsync_timer_thread(void *arg)
{
    (void)arg;
    while (1) {
        pthread_mutex_lock(&g_vsync_mu);
        while (!g_post_head) {
            pthread_cond_wait(&g_vsync_cond, &g_vsync_mu);
        }
        struct vsync_post_item *list = g_post_head;
        g_post_head = NULL;
        pthread_mutex_unlock(&g_vsync_mu);

        long long sleep_ns = 16666666LL;
        if (list && list->vsync) {
            pthread_mutex_lock(&list->vsync->mu);
            if (list->vsync->period_ns > 0 && list->vsync->period_ns <= 100000000LL) {
                sleep_ns = list->vsync->period_ns;
            }
            pthread_mutex_unlock(&list->vsync->mu);
        }
        struct timespec req;
        req.tv_sec = (time_t)(sleep_ns / 1000000000LL);
        req.tv_nsec = (long)(sleep_ns % 1000000000LL);
        nanosleep(&req, NULL);

        struct timespec now;
        clock_gettime(CLOCK_MONOTONIC, &now);
        int64_t now_ns = (int64_t)now.tv_sec * 1000000000LL + now.tv_nsec;

        while (list) {
            struct vsync_post_item *next = list->next;
            if (list->vsync) {
                dispatch_vsync_frame(now_ns, list->vsync);
            }
            pthread_mutex_lock(&g_vsync_mu);
            vsync_post_free_locked(list);
            pthread_mutex_unlock(&g_vsync_mu);
            list = next;
        }
    }
    return NULL;
}

#ifdef __ANDROID__
static void *vsync_looper_thread(void *arg)
{
    (void)arg;
    ALooper *looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    AChoreographer *ch = AChoreographer_getInstance();

    if (!looper || !ch || g_wake_fds[0] < 0) {
        if (g_wake_fds[0] >= 0) { close(g_wake_fds[0]); g_wake_fds[0] = -1; }
        if (g_wake_fds[1] >= 0) { close(g_wake_fds[1]); g_wake_fds[1] = -1; }
        pthread_mutex_lock(&g_vsync_mu);
        g_vsync_use_timer = true;
        g_vsync_ready = true;
        pthread_cond_broadcast(&g_vsync_cond);
        pthread_mutex_unlock(&g_vsync_mu);
        return vsync_timer_thread(NULL);
    }

    ALooper_addFd(looper, g_wake_fds[0], ALOOPER_POLL_CALLBACK,
                  ALOOPER_EVENT_INPUT, on_wake_pipe, NULL);

    pthread_mutex_lock(&g_vsync_mu);
    g_vsync_looper = looper;
    g_choreographer = ch;
    g_vsync_use_timer = false;
    g_vsync_ready = true;
    pthread_cond_broadcast(&g_vsync_cond);
    pthread_mutex_unlock(&g_vsync_mu);

    while (1) {
        ALooper_pollOnce(-1, NULL, NULL, NULL);
    }
    return NULL;
}
#endif

static void ensure_vsync_thread(void)
{
    pthread_mutex_lock(&g_vsync_mu);
    if (!g_vsync_started) {
        g_vsync_started = true;
        pthread_t tid;
#ifdef __ANDROID__
        if (pipe(g_wake_fds) == 0 &&
            pthread_create(&tid, NULL, vsync_looper_thread, NULL) == 0) {
            pthread_detach(tid);
        } else {
            if (g_wake_fds[0] >= 0) { close(g_wake_fds[0]); g_wake_fds[0] = -1; }
            if (g_wake_fds[1] >= 0) { close(g_wake_fds[1]); g_wake_fds[1] = -1; }
            g_vsync_use_timer = true;
            if (pthread_create(&tid, NULL, vsync_timer_thread, NULL) == 0) {
                pthread_detach(tid);
            }
            g_vsync_ready = true;
        }
#else
        g_vsync_use_timer = true;
        if (pthread_create(&tid, NULL, vsync_timer_thread, NULL) == 0) {
            pthread_detach(tid);
        }
        g_vsync_ready = true;
#endif
    }
    while (!g_vsync_ready) {
        pthread_cond_wait(&g_vsync_cond, &g_vsync_mu);
    }
    pthread_mutex_unlock(&g_vsync_mu);
}

static bool schedule_vsync(struct OH_NativeVSync *v)
{
    ensure_vsync_thread();
    vsync_retain(v);

    pthread_mutex_lock(&g_vsync_mu);
    struct vsync_post_item *item = vsync_post_alloc_locked();
    if (!item) {
        pthread_mutex_unlock(&g_vsync_mu);
        vsync_release(v);
        return false;
    }
    item->vsync = v;
    item->next = g_post_head;
    g_post_head = item;
    bool use_timer = g_vsync_use_timer;
    if (use_timer) {
        pthread_cond_broadcast(&g_vsync_cond);
    }
    int need_wake = 0;
#ifdef __ANDROID__
    if (!use_timer && g_wake_fds[1] >= 0 && !g_wake_pending) {
        g_wake_pending = 1;
        need_wake = 1;
    }
#endif
    pthread_mutex_unlock(&g_vsync_mu);

#ifdef __ANDROID__
    if (need_wake) {
        char c = 1;
        ssize_t wr = write(g_wake_fds[1], &c, 1);
        (void)wr;
    }
#endif
    return true;
}

EXPORT OH_NativeVSync *OH_NativeVSync_Create(const char *name, unsigned int length)
{
    (void)name;
    (void)length;
    struct OH_NativeVSync *v = (struct OH_NativeVSync *)calloc(1, sizeof(*v));
    if (!v) return NULL;
    pthread_mutex_init(&v->mu, NULL);
    v->ref_count = 1;
    v->period_ns = 16666666LL;
    v->rate_range.min = 30;
    v->rate_range.max = 120;
    v->rate_range.expected = 60;
    return v;
}

EXPORT OH_NativeVSync *OH_NativeVSync_Create_ForAssociatedWindow(
    uint64_t windowID, const char *name, unsigned int length)
{
    (void)windowID;
    return OH_NativeVSync_Create(name, length);
}

EXPORT void OH_NativeVSync_Destroy(OH_NativeVSync *nativeVsync)
{
    if (!nativeVsync) return;
    pthread_mutex_lock(&nativeVsync->mu);
    nativeVsync->destroyed = true;
    nativeVsync->single_cb = NULL;
    nativeVsync->single_data = NULL;
    while (nativeVsync->multi_head) {
        struct vsync_cb_node *next = nativeVsync->multi_head->next;
        free(nativeVsync->multi_head);
        nativeVsync->multi_head = next;
    }
    pthread_mutex_unlock(&nativeVsync->mu);
    vsync_release(nativeVsync);
}

EXPORT int OH_NativeVSync_RequestFrame(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data)
{
    if (!nativeVsync || !callback) return 40001000;
    pthread_mutex_lock(&nativeVsync->mu);
    if (nativeVsync->destroyed) {
        pthread_mutex_unlock(&nativeVsync->mu);
        return 40001000;
    }
    nativeVsync->single_cb = callback;
    nativeVsync->single_data = data;
    bool need_post = !nativeVsync->pending;
    nativeVsync->pending = true;
    pthread_mutex_unlock(&nativeVsync->mu);
    if (need_post && !schedule_vsync(nativeVsync)) {
        pthread_mutex_lock(&nativeVsync->mu);
        nativeVsync->pending = false;
        pthread_mutex_unlock(&nativeVsync->mu);
        return 40001000;
    }
    return 0;
}

EXPORT int OH_NativeVSync_RequestFrameWithMultiCallback(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data)
{
    if (!nativeVsync || !callback) return 40001000;
    struct vsync_cb_node *node = (struct vsync_cb_node *)malloc(sizeof(*node));
    if (!node) return 40001000;
    node->cb = callback;
    node->data = data;

    pthread_mutex_lock(&nativeVsync->mu);
    if (nativeVsync->destroyed) {
        pthread_mutex_unlock(&nativeVsync->mu);
        free(node);
        return 40001000;
    }
    node->next = nativeVsync->multi_head;
    nativeVsync->multi_head = node;
    bool need_post = !nativeVsync->pending;
    nativeVsync->pending = true;
    pthread_mutex_unlock(&nativeVsync->mu);
    if (need_post && !schedule_vsync(nativeVsync)) {
        pthread_mutex_lock(&nativeVsync->mu);
        nativeVsync->pending = false;
        pthread_mutex_unlock(&nativeVsync->mu);
        return 40001000;
    }
    return 0;
}

EXPORT int OH_NativeVSync_GetPeriod(OH_NativeVSync *nativeVsync, long long *period)
{
    if (!nativeVsync || !period) return 40001000;
    pthread_mutex_lock(&nativeVsync->mu);
    *period = nativeVsync->period_ns;
    pthread_mutex_unlock(&nativeVsync->mu);
    return 0;
}

EXPORT int OH_NativeVSync_DVSyncSwitch(OH_NativeVSync *nativeVsync, bool enable)
{
    if (!nativeVsync) return 40001000;
    pthread_mutex_lock(&nativeVsync->mu);
    nativeVsync->dvsync_enabled = enable;
    pthread_mutex_unlock(&nativeVsync->mu);
    return 0;
}

EXPORT int OH_NativeVSync_SetExpectedFrameRateRange(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_ExpectedRateRange *range)
{
    if (!nativeVsync || !range) return 40001000;
    if (range->expected <= 0 || range->min < 0 || range->max < range->min ||
        range->expected < range->min || range->expected > range->max) {
        return 40001000;
    }
    pthread_mutex_lock(&nativeVsync->mu);
    nativeVsync->rate_range = *range;
    nativeVsync->period_ns = 1000000000LL / (long long)range->expected;
    pthread_mutex_unlock(&nativeVsync->mu);
    return 0;
}

/* ── 7. libimage_source (OH_DecodingOptions_* & OH_ImageSourceInfo_*) ───── */

typedef struct OH_DecodingOptions {
    int32_t pixelFormat;
    int32_t cropAndScaleStrategy;
    uint32_t index;
    float rotate;
    Image_Size desiredSize;
    Image_Region desiredRegion;
    int32_t desiredDynamicRange;
    Image_Region cropRegion;
    int32_t desiredColorSpace;
} OH_DecodingOptions;

EXPORT int32_t OH_DecodingOptions_Create(OH_DecodingOptions **options)
{
    if (!options) return 401;
    OH_DecodingOptions *opt = (OH_DecodingOptions *)calloc(1, sizeof(OH_DecodingOptions));
    if (!opt) return 62980104;
    *options = opt;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_Release(OH_DecodingOptions *options)
{
    if (!options) return 401;
    free(options);
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetPixelFormat(OH_DecodingOptions *options, int32_t *pixelFormat)
{
    if (!options || !pixelFormat) return 401;
    *pixelFormat = options->pixelFormat;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetPixelFormat(OH_DecodingOptions *options, int32_t pixelFormat)
{
    if (!options) return 401;
    options->pixelFormat = pixelFormat;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetCropAndScaleStrategy(OH_DecodingOptions *options, int32_t *strategy)
{
    if (!options || !strategy) return 401;
    *strategy = options->cropAndScaleStrategy;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetCropAndScaleStrategy(OH_DecodingOptions *options, int32_t strategy)
{
    if (!options) return 401;
    options->cropAndScaleStrategy = strategy;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetIndex(OH_DecodingOptions *options, uint32_t *index)
{
    if (!options || !index) return 401;
    *index = options->index;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetIndex(OH_DecodingOptions *options, uint32_t index)
{
    if (!options) return 401;
    options->index = index;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetRotate(OH_DecodingOptions *options, float *rotate)
{
    if (!options || !rotate) return 401;
    *rotate = options->rotate;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetRotate(OH_DecodingOptions *options, float rotate)
{
    if (!options) return 401;
    options->rotate = rotate;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredSize(OH_DecodingOptions *options, Image_Size *desiredSize)
{
    if (!options || !desiredSize) return 401;
    *desiredSize = options->desiredSize;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredSize(OH_DecodingOptions *options, Image_Size *desiredSize)
{
    if (!options || !desiredSize) return 401;
    options->desiredSize = *desiredSize;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredRegion(OH_DecodingOptions *options, Image_Region *desiredRegion)
{
    if (!options || !desiredRegion) return 401;
    *desiredRegion = options->desiredRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredRegion(OH_DecodingOptions *options, Image_Region *desiredRegion)
{
    if (!options || !desiredRegion) return 401;
    options->desiredRegion = *desiredRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredDynamicRange(OH_DecodingOptions *options, int32_t *desiredDynamicRange)
{
    if (!options || !desiredDynamicRange) return 401;
    *desiredDynamicRange = options->desiredDynamicRange;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredDynamicRange(OH_DecodingOptions *options, int32_t desiredDynamicRange)
{
    if (!options) return 401;
    options->desiredDynamicRange = desiredDynamicRange;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetCropRegion(OH_DecodingOptions *options, Image_Region *cropRegion)
{
    if (!options || !cropRegion) return 401;
    *cropRegion = options->cropRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetCropRegion(OH_DecodingOptions *options, Image_Region *cropRegion)
{
    if (!options || !cropRegion) return 401;
    options->cropRegion = *cropRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredColorSpace(OH_DecodingOptions *options, int32_t *colorSpace)
{
    if (!options || !colorSpace) return 401;
    *colorSpace = options->desiredColorSpace;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredColorSpace(OH_DecodingOptions *options, int32_t colorSpace)
{
    if (!options) return 401;
    options->desiredColorSpace = colorSpace;
    return 0;
}

typedef struct OH_ImageSource_Info {
    uint32_t width;
    uint32_t height;
    bool isHdr;
    char mimeType[64];
} OH_ImageSource_Info;

EXPORT int32_t OH_ImageSourceInfo_Create(OH_ImageSource_Info **info)
{
    if (!info) return 401;
    OH_ImageSource_Info *created = (OH_ImageSource_Info *)calloc(1, sizeof(*created));
    if (!created) return 62980104;
    *info = created;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetWidth(OH_ImageSource_Info *info, uint32_t *width)
{
    if (!info || !width) return 401;
    *width = info->width;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetHeight(OH_ImageSource_Info *info, uint32_t *height)
{
    if (!info || !height) return 401;
    *height = info->height;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetDynamicRange(OH_ImageSource_Info *info, bool *isHdr)
{
    if (!info || !isHdr) return 401;
    *isHdr = info->isHdr;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetMimeType(OH_ImageSource_Info *info, void *mimeType)
{
    typedef struct { char *data; size_t size; } Image_String_Local;
    Image_String_Local *out = (Image_String_Local *)mimeType;
    if (!info || !out) return 401;
    size_t len = strlen(info->mimeType);
    out->data = (char *)malloc(len + 1);
    if (!out->data) return 62980104;
    memcpy(out->data, info->mimeType, len + 1);
    out->size = len;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_Release(OH_ImageSource_Info *info)
{
    if (!info) return 401;
    free(info);
    return 0;
}

/* ── 8. libnative_window_manager (KeepScreenOn via JNI) ─────────────────── */

#ifdef __ANDROID__
static JavaVM *g_compat_jvm = NULL;
static jclass g_activity_cls = NULL;
static jmethodID g_keep_screen_mid = NULL;

EXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    g_compat_jvm = vm;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK && env) {
        jclass cls = (*env)->FindClass(env, "app/hackeris/hoa/HoaAbilityActivity");
        if (cls) {
            g_activity_cls = (jclass)(*env)->NewGlobalRef(env, cls);
            g_keep_screen_mid = (*env)->GetStaticMethodID(env, g_activity_cls, "setKeepScreenOn", "(Z)V");
            (*env)->DeleteLocalRef(env, cls);
        }
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
    }
    return JNI_VERSION_1_6;
}

EXPORT int32_t OH_WindowManager_SetWindowKeepScreenOn(int32_t windowId, bool isKeepScreenOn)
{
    (void)windowId;
    if (!g_compat_jvm || !g_activity_cls || !g_keep_screen_mid) return 0;

    JNIEnv *env = NULL;
    int attached = 0;
    jint res = (*g_compat_jvm)->GetEnv(g_compat_jvm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
        if ((*g_compat_jvm)->AttachCurrentThread(g_compat_jvm, &env, NULL) != JNI_OK) {
            return 0;
        }
        attached = 1;
    } else if (res != JNI_OK || !env) {
        return 0;
    }

    (*env)->CallStaticVoidMethod(env, g_activity_cls, g_keep_screen_mid, (jboolean)isKeepScreenOn);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }
    if (attached) {
        (*g_compat_jvm)->DetachCurrentThread(g_compat_jvm);
    }
    return 0;
}
#else
EXPORT int32_t OH_WindowManager_SetWindowKeepScreenOn(int32_t windowId, bool isKeepScreenOn)
{
    (void)windowId; (void)isKeepScreenOn;
    return 0;
}
#endif

/* ── 9. OH_DisplaySoloist_* backed by OH_NativeVSync_* ─────────────────── */

typedef void (*OH_DisplaySoloist_FrameCallback)(long long timestamp, long long targetTimestamp, void *data);

typedef struct {
    int32_t min;
    int32_t max;
    int32_t expected;
} DisplaySoloist_ExpectedRateRange;

typedef struct OH_DisplaySoloist OH_DisplaySoloist;

struct OH_DisplaySoloist {
    OH_NativeVSync *vsync;
    pthread_mutex_t mu;
    OH_DisplaySoloist_FrameCallback cb;
    void *data;
    bool running;
    bool frame_pending;
    bool destroyed;
    int ref_count;
    DisplaySoloist_ExpectedRateRange range;
};

static void soloist_release(struct OH_DisplaySoloist *s)
{
    pthread_mutex_lock(&s->mu);
    int rem = --s->ref_count;
    OH_NativeVSync *vsync = (rem <= 0) ? s->vsync : NULL;
    if (rem <= 0) s->vsync = NULL;
    pthread_mutex_unlock(&s->mu);
    if (rem <= 0) {
        if (vsync) OH_NativeVSync_Destroy(vsync);
        pthread_mutex_destroy(&s->mu);
        free(s);
    }
}

static void soloist_on_vsync(long long timestamp, void *data)
{
    struct OH_DisplaySoloist *soloist = (struct OH_DisplaySoloist *)data;
    if (!soloist) return;

    OH_DisplaySoloist_FrameCallback cb = NULL;
    void *user = NULL;
    bool again = false;
    long long period_ns = 16666667LL;
    OH_NativeVSync *vsync = NULL;

    pthread_mutex_lock(&soloist->mu);
    soloist->frame_pending = false;
    if (!soloist->destroyed && soloist->running && soloist->cb) {
        cb = soloist->cb;
        user = soloist->data;
        if (soloist->range.expected > 0) {
            period_ns = 1000000000LL / (long long)soloist->range.expected;
        }
    }
    pthread_mutex_unlock(&soloist->mu);

    if (cb) {
        cb(timestamp, timestamp + period_ns, user);
    }

    pthread_mutex_lock(&soloist->mu);
    again = (!soloist->destroyed && soloist->running && soloist->vsync != NULL && !soloist->frame_pending);
    vsync = soloist->vsync;
    if (again) {
        soloist->frame_pending = true;
        soloist->ref_count++;
    }
    pthread_mutex_unlock(&soloist->mu);

    if (again) {
        if (OH_NativeVSync_RequestFrame(vsync, soloist_on_vsync, soloist) != 0) {
            pthread_mutex_lock(&soloist->mu);
            soloist->frame_pending = false;
            pthread_mutex_unlock(&soloist->mu);
            soloist_release(soloist);
        }
    }
    soloist_release(soloist);
}

EXPORT OH_DisplaySoloist *OH_DisplaySoloist_Create(bool useExclusiveThread)
{
    (void)useExclusiveThread;
    struct OH_DisplaySoloist *soloist = (struct OH_DisplaySoloist *)calloc(1, sizeof(*soloist));
    if (!soloist) return NULL;
    pthread_mutex_init(&soloist->mu, NULL);
    soloist->ref_count = 1;
    soloist->vsync = OH_NativeVSync_Create("displaySoloist", 14);
    soloist->range.min = 30;
    soloist->range.expected = 60;
    soloist->range.max = 120;
    if (!soloist->vsync) {
        pthread_mutex_destroy(&soloist->mu);
        free(soloist);
        return NULL;
    }
    return soloist;
}

EXPORT int32_t OH_DisplaySoloist_Destroy(OH_DisplaySoloist *displaySoloist)
{
    if (!displaySoloist) return -1;
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->destroyed = true;
    displaySoloist->running = false;
    displaySoloist->cb = NULL;
    pthread_mutex_unlock(&displaySoloist->mu);
    soloist_release(displaySoloist);
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_Start(OH_DisplaySoloist *displaySoloist,
    OH_DisplaySoloist_FrameCallback callback, void *data)
{
    if (!displaySoloist || !callback) return -1;
    pthread_mutex_lock(&displaySoloist->mu);
    if (displaySoloist->destroyed || !displaySoloist->vsync) {
        pthread_mutex_unlock(&displaySoloist->mu);
        return -1;
    }
    displaySoloist->cb = callback;
    displaySoloist->data = data;
    displaySoloist->running = true;
    bool need_post = !displaySoloist->frame_pending;
    OH_NativeVSync *vsync = displaySoloist->vsync;
    if (need_post) {
        displaySoloist->frame_pending = true;
        displaySoloist->ref_count++;
    }
    pthread_mutex_unlock(&displaySoloist->mu);

    if (need_post) {
        int rc = OH_NativeVSync_RequestFrame(vsync, soloist_on_vsync, displaySoloist);
        if (rc != 0) {
            pthread_mutex_lock(&displaySoloist->mu);
            displaySoloist->frame_pending = false;
            pthread_mutex_unlock(&displaySoloist->mu);
            soloist_release(displaySoloist);
            return -1;
        }
    }
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_Stop(OH_DisplaySoloist *displaySoloist)
{
    if (!displaySoloist) return -1;
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->running = false;
    pthread_mutex_unlock(&displaySoloist->mu);
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_SetExpectedFrameRateRange(OH_DisplaySoloist *displaySoloist,
    DisplaySoloist_ExpectedRateRange *range)
{
    if (!displaySoloist || !range || range->expected <= 0) return -1;
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->range = *range;
    OH_NativeVSync *vsync = displaySoloist->vsync;
    pthread_mutex_unlock(&displaySoloist->mu);
    if (vsync) {
        OH_NativeVSync_ExpectedRateRange vr = { range->min, range->max, range->expected };
        OH_NativeVSync_SetExpectedFrameRateRange(vsync, &vr);
    }
    return 0;
}

/* ── 10. libimage_source (OH_ImageSourceNative_*) ───────────────────────── */

typedef struct {
    char *data;
    size_t size;
} Image_String;

typedef Image_String Image_MimeType;

typedef struct {
    int fd;
    int64_t start;
    int64_t length;
} HoaRawFileDescriptor;

typedef struct OH_ImageSourceNative OH_ImageSourceNative;
typedef struct OH_PictureNative OH_PictureNative;
typedef struct OH_DecodingOptionsForPicture OH_DecodingOptionsForPicture;

typedef struct OH_ImageRawData {
    uint8_t *data;
    size_t size;
    uint8_t bitsPerPixel;
} OH_ImageRawData;

#define IMAGE_PROP_MAX 32
typedef struct {
    char *key;
    char *value;
} ImagePropEntry;

#define HOA_IMGSRC_MAGIC 0x494D4753u /* 'IMGS' */
struct OH_ImageSourceNative {
    uint32_t magic;
    pthread_mutex_t mu;
    uint8_t *encoded;
    size_t encodedSize;
    bool ownsEncoded;
    uint32_t width;
    uint32_t height;
    uint32_t frameCount;
    int32_t *delaysMs;
    char mimeType[64];
    bool isHdr;
    ImagePropEntry props[IMAGE_PROP_MAX];
    uint32_t propCount;
};

/* Dynamic Android AImageDecoder bindings (API 30+ in libjnigraphics.so) */
typedef struct AImageDecoder AImageDecoder;
typedef struct AImageDecoderHeaderInfo AImageDecoderHeaderInfo;
typedef struct AImageDecoderFrameInfo AImageDecoderFrameInfo;

typedef struct {
    bool loaded;
    int (*createFromBuffer)(const void *buf, size_t len, AImageDecoder **out);
    void (*deleteDec)(AImageDecoder *dec);
    int (*setFormat)(AImageDecoder *dec, int32_t fmt);
    int (*setUnpremul)(AImageDecoder *dec, bool unpremul);
    int (*setTargetSize)(AImageDecoder *dec, int32_t w, int32_t h);
    int (*setCrop)(AImageDecoder *dec, int32_t l, int32_t t, int32_t r, int32_t b);
    const AImageDecoderHeaderInfo *(*getHeaderInfo)(const AImageDecoder *dec);
    int32_t (*headerGetWidth)(const AImageDecoderHeaderInfo *info);
    int32_t (*headerGetHeight)(const AImageDecoderHeaderInfo *info);
    const char *(*headerGetMimeType)(const AImageDecoderHeaderInfo *info);
    size_t (*getMinStride)(AImageDecoder *dec);
    int (*decodeImage)(AImageDecoder *dec, void *pixels, size_t stride, size_t size);
    bool (*isAnimated)(AImageDecoder *dec);
    int (*advanceFrame)(AImageDecoder *dec);
    int (*rewindDec)(AImageDecoder *dec);
    AImageDecoderFrameInfo *(*frameInfoCreate)(void);
    void (*frameInfoDelete)(AImageDecoderFrameInfo *info);
    int (*getFrameInfo)(AImageDecoder *dec, AImageDecoderFrameInfo *info);
    int64_t (*frameGetDuration)(const AImageDecoderFrameInfo *info);
} HoaImageDecoderApi;

static HoaImageDecoderApi g_aidec;
static pthread_once_t g_aidec_once = PTHREAD_ONCE_INIT;

static void init_aimagedecoder(void)
{
#ifdef __ANDROID__
    void *h = dlopen("libjnigraphics.so", RTLD_LAZY);
    if (!h) return;
    g_aidec.createFromBuffer = (int (*)(const void *, size_t, AImageDecoder **))dlsym(h, "AImageDecoder_createFromBuffer");
    g_aidec.deleteDec = (void (*)(AImageDecoder *))dlsym(h, "AImageDecoder_delete");
    g_aidec.setFormat = (int (*)(AImageDecoder *, int32_t))dlsym(h, "AImageDecoder_setAndroidBitmapFormat");
    g_aidec.setUnpremul = (int (*)(AImageDecoder *, bool))dlsym(h, "AImageDecoder_setUnpremultipliedRequired");
    g_aidec.setTargetSize = (int (*)(AImageDecoder *, int32_t, int32_t))dlsym(h, "AImageDecoder_setTargetSize");
    g_aidec.setCrop = (int (*)(AImageDecoder *, int32_t, int32_t, int32_t, int32_t))dlsym(h, "AImageDecoder_setCrop");
    g_aidec.getHeaderInfo = (const AImageDecoderHeaderInfo *(*)(const AImageDecoder *))dlsym(h, "AImageDecoder_getHeaderInfo");
    g_aidec.headerGetWidth = (int32_t (*)(const AImageDecoderHeaderInfo *))dlsym(h, "AImageDecoderHeaderInfo_getWidth");
    g_aidec.headerGetHeight = (int32_t (*)(const AImageDecoderHeaderInfo *))dlsym(h, "AImageDecoderHeaderInfo_getHeight");
    g_aidec.headerGetMimeType = (const char *(*)(const AImageDecoderHeaderInfo *))dlsym(h, "AImageDecoderHeaderInfo_getMimeType");
    g_aidec.getMinStride = (size_t (*)(AImageDecoder *))dlsym(h, "AImageDecoder_getMinimumStride");
    g_aidec.decodeImage = (int (*)(AImageDecoder *, void *, size_t, size_t))dlsym(h, "AImageDecoder_decodeImage");
    g_aidec.isAnimated = (bool (*)(AImageDecoder *))dlsym(h, "AImageDecoder_isAnimated");
    g_aidec.advanceFrame = (int (*)(AImageDecoder *))dlsym(h, "AImageDecoder_advanceFrame");
    g_aidec.rewindDec = (int (*)(AImageDecoder *))dlsym(h, "AImageDecoder_rewind");
    g_aidec.frameInfoCreate = (AImageDecoderFrameInfo *(*)(void))dlsym(h, "AImageDecoderFrameInfo_create");
    g_aidec.frameInfoDelete = (void (*)(AImageDecoderFrameInfo *))dlsym(h, "AImageDecoderFrameInfo_delete");
    g_aidec.getFrameInfo = (int (*)(AImageDecoder *, AImageDecoderFrameInfo *))dlsym(h, "AImageDecoder_getFrameInfo");
    g_aidec.frameGetDuration = (int64_t (*)(const AImageDecoderFrameInfo *))dlsym(h, "AImageDecoderFrameInfo_getDuration");

    g_aidec.loaded = (g_aidec.createFromBuffer && g_aidec.deleteDec && g_aidec.getHeaderInfo &&
                      g_aidec.headerGetWidth && g_aidec.headerGetHeight &&
                      g_aidec.getMinStride && g_aidec.decodeImage);
#endif
}

static uint16_t read_le16(const uint8_t *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }
static uint32_t read_le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static uint16_t read_be16(const uint8_t *p) { return ((uint16_t)p[0] << 8) | (uint16_t)p[1]; }
static uint32_t read_be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3]; }

static void parse_gif_frames(const uint8_t *d, size_t n, uint32_t *outCount, int32_t **outDelays)
{
    size_t pos = 13;
    if (pos > n) return;
    uint8_t packed = d[10];
    if (packed & 0x80) {
        size_t gctSize = (size_t)3u * (1u << ((packed & 0x07u) + 1u));
        if (pos + gctSize > n) return;
        pos += gctSize;
    }

    uint32_t count = 0;
    uint32_t cap = 8;
    int32_t *delays = (int32_t *)malloc(cap * sizeof(int32_t));
    if (!delays) return;
    int32_t nextDelay = 100;

    while (pos < n) {
        uint8_t block = d[pos++];
        if (block == 0x3B) { /* Trailer */
            break;
        } else if (block == 0x21) { /* Extension */
            if (pos >= n) break;
            uint8_t label = d[pos++];
            if (label == 0xF9 && pos < n) {
                uint8_t sz = d[pos++];
                if (sz >= 4 && pos + sz <= n) {
                    uint16_t cs = read_le16(d + pos + 1);
                    nextDelay = (cs > 0) ? (int32_t)cs * 10 : 100;
                }
                pos += sz;
            }
            while (pos < n) {
                uint8_t sub = d[pos++];
                if (sub == 0) break;
                if (pos + sub > n) { pos = n; break; }
                pos += sub;
            }
        } else if (block == 0x2C) { /* Image Descriptor */
            if (pos + 9 > n) break;
            uint8_t lpacked = d[pos + 8];
            pos += 9;
            if (lpacked & 0x80) {
                size_t lctSize = (size_t)3u * (1u << ((lpacked & 0x07u) + 1u));
                if (pos + lctSize > n) break;
                pos += lctSize;
            }
            if (pos >= n) break;
            pos++; /* LZW minimum code size */
            while (pos < n) {
                uint8_t sub = d[pos++];
                if (sub == 0) break;
                if (pos + sub > n) { pos = n; break; }
                pos += sub;
            }
            if (count >= cap) {
                cap *= 2;
                int32_t *nd = (int32_t *)realloc(delays, cap * sizeof(int32_t));
                if (!nd) break;
                delays = nd;
            }
            delays[count++] = nextDelay;
            nextDelay = 100;
        } else {
            break;
        }
    }

    if (count > 0) {
        *outCount = count;
        *outDelays = delays;
    } else {
        free(delays);
    }
}

static bool inspect_image_header(OH_ImageSourceNative *src)
{
    const uint8_t *d = src->encoded;
    size_t n = src->encodedSize;
    src->frameCount = 1;

    /* 1. Try Android AImageDecoder header info first if available */
    pthread_once(&g_aidec_once, init_aimagedecoder);
    if (g_aidec.loaded && d && n > 0) {
        AImageDecoder *dec = NULL;
        if (g_aidec.createFromBuffer(d, n, &dec) == 0 && dec) {
            const AImageDecoderHeaderInfo *hi = g_aidec.getHeaderInfo(dec);
            if (hi) {
                int32_t w = g_aidec.headerGetWidth(hi);
                int32_t h = g_aidec.headerGetHeight(hi);
                const char *mime = g_aidec.headerGetMimeType ? g_aidec.headerGetMimeType(hi) : NULL;
                if (w > 0 && h > 0) {
                    src->width = (uint32_t)w;
                    src->height = (uint32_t)h;
                    if (mime) snprintf(src->mimeType, sizeof(src->mimeType), "%s", mime);
                }
            }
            if (g_aidec.isAnimated && g_aidec.isAnimated(dec) &&
                g_aidec.advanceFrame && g_aidec.frameInfoCreate && g_aidec.getFrameInfo && g_aidec.frameGetDuration) {
                uint32_t cap = 16, cnt = 0;
                int32_t *delays = (int32_t *)malloc(cap * sizeof(int32_t));
                AImageDecoderFrameInfo *fi = g_aidec.frameInfoCreate();
                if (delays && fi) {
                    do {
                        if (g_aidec.getFrameInfo(dec, fi) != 0) break;
                        int64_t ns = g_aidec.frameGetDuration(fi);
                        int32_t ms = (ns > 0) ? (int32_t)(ns / 1000000LL) : 100;
                        if (cnt >= cap) {
                            cap *= 2;
                            int32_t *nd = (int32_t *)realloc(delays, cap * sizeof(int32_t));
                            if (!nd) break;
                            delays = nd;
                        }
                        delays[cnt++] = ms;
                    } while (g_aidec.advanceFrame(dec) == 0 && cnt < 4096);
                    if (cnt > 0) {
                        src->frameCount = cnt;
                        src->delaysMs = delays;
                    } else {
                        free(delays);
                    }
                } else {
                    free(delays);
                }
                if (fi) g_aidec.frameInfoDelete(fi);
            }
            g_aidec.deleteDec(dec);
            if (src->width > 0 && src->height > 0) return true;
        }
    }

    if (!d || n < 8) return false;

    /* PNG: 89 50 4E 47 0D 0A 1A 0A + IHDR */
    if (n >= 24 && memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(d + 12, "IHDR", 4) == 0) {
        src->width = read_be32(d + 16);
        src->height = read_be32(d + 20);
        snprintf(src->mimeType, sizeof(src->mimeType), "image/png");
        return src->width > 0 && src->height > 0;
    }

    /* BMP: 'B' 'M' */
    if (n >= 26 && d[0] == 'B' && d[1] == 'M') {
        int32_t w = (int32_t)read_le32(d + 18);
        int32_t h = (int32_t)read_le32(d + 22);
        if (h < 0) h = -h;
        if (w > 0 && h > 0) {
            src->width = (uint32_t)w;
            src->height = (uint32_t)h;
            snprintf(src->mimeType, sizeof(src->mimeType), "image/bmp");
            return true;
        }
    }

    /* GIF: GIF87a / GIF89a */
    if (n >= 13 && (memcmp(d, "GIF87a", 6) == 0 || memcmp(d, "GIF89a", 6) == 0)) {
        src->width = read_le16(d + 6);
        src->height = read_le16(d + 8);
        snprintf(src->mimeType, sizeof(src->mimeType), "image/gif");
        parse_gif_frames(d, n, &src->frameCount, &src->delaysMs);
        return src->width > 0 && src->height > 0;
    }

    /* JPEG: FF D8 ... SOFn */
    if (n >= 4 && d[0] == 0xFF && d[1] == 0xD8) {
        snprintf(src->mimeType, sizeof(src->mimeType), "image/jpeg");
        size_t pos = 2;
        while (pos + 4 <= n) {
            if (d[pos] != 0xFF) { pos++; continue; }
            while (pos < n && d[pos] == 0xFF) pos++;
            if (pos >= n) break;
            uint8_t marker = d[pos++];
            if (marker == 0xD9 || marker == 0xDA) break; /* EOI / SOS */
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
            if (pos + 2 > n) break;
            uint16_t segLen = read_be16(d + pos);
            if (segLen < 2 || pos + segLen > n) break;
            if ((marker >= 0xC0 && marker <= 0xC3) ||
                (marker >= 0xC5 && marker <= 0xC7) ||
                (marker >= 0xC9 && marker <= 0xCB) ||
                (marker >= 0xCD && marker <= 0xCF)) {
                if (segLen >= 7) {
                    src->height = read_be16(d + pos + 3);
                    src->width = read_be16(d + pos + 5);
                    return src->width > 0 && src->height > 0;
                }
            }
            pos += segLen;
        }
    }

    /* WebP: RIFF....WEBP */
    if (n >= 30 && memcmp(d, "RIFF", 4) == 0 && memcmp(d + 8, "WEBP", 4) == 0) {
        snprintf(src->mimeType, sizeof(src->mimeType), "image/webp");
        if (memcmp(d + 12, "VP8X", 4) == 0 && n >= 30) {
            src->width = 1u + ((uint32_t)d[24] | ((uint32_t)d[25] << 8) | ((uint32_t)d[26] << 16));
            src->height = 1u + ((uint32_t)d[27] | ((uint32_t)d[28] << 8) | ((uint32_t)d[29] << 16));
            return true;
        } else if (memcmp(d + 12, "VP8 ", 4) == 0 && n >= 30) {
            src->width = read_le16(d + 26) & 0x3FFFu;
            src->height = read_le16(d + 28) & 0x3FFFu;
            return src->width > 0 && src->height > 0;
        } else if (memcmp(d + 12, "VP8L", 4) == 0 && n >= 25) {
            uint32_t bits = read_le32(d + 21);
            src->width = (bits & 0x3FFFu) + 1u;
            src->height = ((bits >> 14) & 0x3FFFu) + 1u;
            return true;
        }
    }

    return false;
}

static uint8_t paeth_predictor(uint8_t a, uint8_t b, uint8_t c)
{
    int32_t p = (int32_t)a + (int32_t)b - (int32_t)c;
    int32_t pa = p > a ? (p - a) : (a - p);
    int32_t pb = p > b ? (p - b) : (b - p);
    int32_t pc = p > c ? (p - c) : (c - p);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

/* Pure-C decoder for uncompressed 24/32-bit BMP and stored-deflate 8-bit PNG (RGBA/RGB/Gray). */
static bool pure_c_decode_rgba(const uint8_t *d, size_t n, uint8_t **outPixels,
                               uint32_t *outW, uint32_t *outH, uint32_t *outStride)
{
    if (!d || n < 26) return false;

    /* 1. Uncompressed 24/32-bit BMP */
    if (d[0] == 'B' && d[1] == 'M' && n >= 54) {
        uint32_t dataOff = read_le32(d + 10);
        int32_t w = (int32_t)read_le32(d + 18);
        int32_t hSigned = (int32_t)read_le32(d + 22);
        uint16_t bpp = read_le16(d + 28);
        uint32_t comp = read_le32(d + 30);
        bool topDown = hSigned < 0;
        uint32_t h = (uint32_t)(topDown ? -hSigned : hSigned);
        if (w <= 0 || h == 0 || (bpp != 24 && bpp != 32) || (comp != 0 && comp != 3)) return false;
        if ((uint64_t)w * (uint64_t)h > 64ull * 1024ull * 1024ull) return false;

        uint32_t srcRowBytes = ((((uint32_t)w * bpp) + 31u) / 32u) * 4u;
        if (dataOff > n || (size_t)srcRowBytes * h > n - dataOff) return false;

        uint32_t dstStride = (uint32_t)w * 4u;
        uint8_t *rgba = (uint8_t *)malloc((size_t)dstStride * h);
        if (!rgba) return false;

        for (uint32_t y = 0; y < h; y++) {
            uint32_t sy = topDown ? y : (h - 1u - y);
            const uint8_t *srow = d + dataOff + (size_t)sy * srcRowBytes;
            uint8_t *drow = rgba + (size_t)y * dstStride;
            for (uint32_t x = 0; x < (uint32_t)w; x++) {
                if (bpp == 32) {
                    drow[x * 4 + 0] = srow[x * 4 + 2];
                    drow[x * 4 + 1] = srow[x * 4 + 1];
                    drow[x * 4 + 2] = srow[x * 4 + 0];
                    drow[x * 4 + 3] = srow[x * 4 + 3];
                } else {
                    drow[x * 4 + 0] = srow[x * 3 + 2];
                    drow[x * 4 + 1] = srow[x * 3 + 1];
                    drow[x * 4 + 2] = srow[x * 3 + 0];
                    drow[x * 4 + 3] = 255;
                }
            }
        }
        *outPixels = rgba;
        *outW = (uint32_t)w;
        *outH = h;
        *outStride = dstStride;
        return true;
    }

    /* 2. Stored-deflate (uncompressed) PNG */
    if (n >= 45 && memcmp(d, "\x89PNG\r\n\x1a\n", 8) == 0 && memcmp(d + 12, "IHDR", 4) == 0) {
        uint32_t w = read_be32(d + 16);
        uint32_t h = read_be32(d + 20);
        uint8_t bitDepth = d[24];
        uint8_t colorType = d[25];
        uint8_t interlace = d[28];
        if (w == 0 || h == 0 || bitDepth != 8 || interlace != 0) return false;
        uint32_t spp = 0;
        if (colorType == 6) spp = 4;      /* RGBA */
        else if (colorType == 2) spp = 3; /* RGB */
        else if (colorType == 0) spp = 1; /* Gray */
        else return false;
        if ((uint64_t)w * (uint64_t)h > 64ull * 1024ull * 1024ull) return false;

        /* Collect all IDAT payloads */
        size_t idatCap = 0, idatLen = 0;
        uint8_t *idat = NULL;
        size_t pos = 8;
        while (pos + 12 <= n) {
            uint32_t clen = read_be32(d + pos);
            if (pos + 12 + clen > n) { free(idat); return false; }
            if (memcmp(d + pos + 4, "IDAT", 4) == 0) {
                if (idatLen + clen > idatCap) {
                    idatCap = (idatLen + clen) * 2;
                    uint8_t *ni = (uint8_t *)realloc(idat, idatCap);
                    if (!ni) { free(idat); return false; }
                    idat = ni;
                }
                memcpy(idat + idatLen, d + pos + 8, clen);
                idatLen += clen;
            } else if (memcmp(d + pos + 4, "IEND", 4) == 0) {
                break;
            }
            pos += 12 + clen;
        }
        if (!idat || idatLen < 7) { free(idat); return false; }

        /* Parse zlib header + stored deflate blocks (BTYPE == 0) */
        size_t zpos = 2;
        if (idat[1] & 0x20) zpos += 4;
        size_t scanStride = (size_t)w * spp + 1;
        size_t expectedRaw = scanStride * h;
        uint8_t *raw = (uint8_t *)malloc(expectedRaw);
        if (!raw) { free(idat); return false; }
        size_t rawPos = 0;
        bool ok = true;
        while (zpos + 5 <= idatLen && rawPos < expectedRaw) {
            uint8_t bhdr = idat[zpos++];
            uint8_t btype = (bhdr >> 1) & 0x3u;
            if (btype != 0) { ok = false; break; }
            uint16_t blen = read_le16(idat + zpos); zpos += 2;
            uint16_t bnlen = read_le16(idat + zpos); zpos += 2;
            if ((uint16_t)(blen ^ 0xFFFFu) != bnlen || zpos + blen > idatLen || rawPos + blen > expectedRaw) {
                ok = false; break;
            }
            memcpy(raw + rawPos, idat + zpos, blen);
            rawPos += blen;
            zpos += blen;
            if (bhdr & 0x01) break;
        }
        free(idat);
        if (!ok || rawPos != expectedRaw) { free(raw); return false; }

        /* Unfilter PNG scanlines */
        size_t rowBytes = (size_t)w * spp;
        uint8_t *unfiltered = (uint8_t *)calloc(1, rowBytes * h);
        uint8_t *rgba = (uint8_t *)malloc((size_t)w * 4u * h);
        if (!unfiltered || !rgba) { free(raw); free(unfiltered); free(rgba); return false; }

        for (uint32_t y = 0; y < h; y++) {
            const uint8_t *srcRow = raw + (size_t)y * scanStride;
            uint8_t ftype = srcRow[0];
            const uint8_t *fbytes = srcRow + 1;
            uint8_t *cur = unfiltered + (size_t)y * rowBytes;
            const uint8_t *prev = (y > 0) ? (unfiltered + (size_t)(y - 1) * rowBytes) : NULL;
            for (size_t i = 0; i < rowBytes; i++) {
                uint8_t a = (i >= spp) ? cur[i - spp] : 0;
                uint8_t b = prev ? prev[i] : 0;
                uint8_t c = (prev && i >= spp) ? prev[i - spp] : 0;
                switch (ftype) {
                    case 0: cur[i] = fbytes[i]; break;
                    case 1: cur[i] = (uint8_t)(fbytes[i] + a); break;
                    case 2: cur[i] = (uint8_t)(fbytes[i] + b); break;
                    case 3: cur[i] = (uint8_t)(fbytes[i] + ((uint32_t)a + (uint32_t)b) / 2u); break;
                    case 4: cur[i] = (uint8_t)(fbytes[i] + paeth_predictor(a, b, c)); break;
                    default: cur[i] = fbytes[i]; break;
                }
            }
            uint8_t *drow = rgba + (size_t)y * w * 4u;
            for (uint32_t x = 0; x < w; x++) {
                const uint8_t *p = cur + (size_t)x * spp;
                if (spp == 4) {
                    drow[x * 4 + 0] = p[0]; drow[x * 4 + 1] = p[1];
                    drow[x * 4 + 2] = p[2]; drow[x * 4 + 3] = p[3];
                } else if (spp == 3) {
                    drow[x * 4 + 0] = p[0]; drow[x * 4 + 1] = p[1];
                    drow[x * 4 + 2] = p[2]; drow[x * 4 + 3] = 255;
                } else {
                    drow[x * 4 + 0] = p[0]; drow[x * 4 + 1] = p[0];
                    drow[x * 4 + 2] = p[0]; drow[x * 4 + 3] = 255;
                }
            }
        }
        free(unfiltered);
        free(raw);
        *outPixels = rgba;
        *outW = w;
        *outH = h;
        *outStride = w * 4u;
        return true;
    }
    return false;
}

static OH_ImageSourceNative *create_image_source_from_buffer(const uint8_t *data, size_t size, bool takeOwnership)
{
    if (!data || size == 0) return NULL;
    OH_ImageSourceNative *src = (OH_ImageSourceNative *)calloc(1, sizeof(*src));
    if (!src) return NULL;
    src->magic = HOA_IMGSRC_MAGIC;
    pthread_mutex_init(&src->mu, NULL);
    if (takeOwnership) {
        src->encoded = (uint8_t *)data;
        src->ownsEncoded = true;
    } else {
        src->encoded = (uint8_t *)malloc(size);
        if (!src->encoded) {
            pthread_mutex_destroy(&src->mu);
            free(src);
            return NULL;
        }
        memcpy(src->encoded, data, size);
        src->ownsEncoded = true;
    }
    src->encodedSize = size;
    if (!inspect_image_header(src)) {
        free(src->delaysMs);
        free(src->encoded);
        pthread_mutex_destroy(&src->mu);
        free(src);
        return NULL;
    }
    return src;
}

static uint8_t *read_fd_all(int fd, int64_t start, int64_t length, size_t *outSize)
{
    if (fd < 0) return NULL;
    off_t saved = lseek(fd, 0, SEEK_CUR);
    off_t fsize = lseek(fd, 0, SEEK_END);
    if (fsize < 0) return NULL;

    off_t begin = (start >= 0) ? (off_t)start : 0;
    if (begin > fsize) return NULL;
    size_t toRead = (length > 0 && (off_t)length <= (fsize - begin))
                        ? (size_t)length
                        : (size_t)(fsize - begin);
    if (toRead == 0 || toRead > 128u * 1024u * 1024u) return NULL;
    if (lseek(fd, begin, SEEK_SET) < 0) return NULL;

    uint8_t *buf = (uint8_t *)malloc(toRead);
    if (!buf) return NULL;
    size_t got = 0;
    while (got < toRead) {
        ssize_t r = read(fd, buf + got, toRead - got);
        if (r < 0) {
            if (errno == EINTR) continue;
            free(buf);
            if (saved >= 0) lseek(fd, saved, SEEK_SET);
            return NULL;
        }
        if (r == 0) break;
        got += (size_t)r;
    }
    if (saved >= 0) lseek(fd, saved, SEEK_SET);
    if (got == 0) { free(buf); return NULL; }
    *outSize = got;
    return buf;
}

static bool valid_imgsrc(const OH_ImageSourceNative *s)
{
    return s != NULL && s->magic == HOA_IMGSRC_MAGIC;
}

EXPORT int32_t OH_ImageSourceNative_CreateFromData(uint8_t *data, size_t dataSize, OH_ImageSourceNative **res)
{
    if (!data || dataSize == 0 || !res) return 401;
    OH_ImageSourceNative *src = create_image_source_from_buffer(data, dataSize, false);
    if (!src) {
        *res = NULL;
        return 7600102;
    }
    *res = src;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreateFromDataWithUserBuffer(uint8_t *data, size_t dataSize, OH_ImageSourceNative **res)
{
    if (!data || dataSize == 0 || !res) return 401;
    OH_ImageSourceNative *src = create_image_source_from_buffer(data, dataSize, false);
    if (!src) {
        *res = NULL;
        return 7600102;
    }
    *res = src;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreateFromFd(int32_t fd, OH_ImageSourceNative **res)
{
    if (fd < 0 || !res) return 401;
    size_t sz = 0;
    uint8_t *buf = read_fd_all(fd, 0, -1, &sz);
    if (!buf) { *res = NULL; return 7600102; }
    OH_ImageSourceNative *src = create_image_source_from_buffer(buf, sz, true);
    if (!src) { free(buf); *res = NULL; return 7600102; }
    *res = src;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreateFromRawFile(HoaRawFileDescriptor *rawFile, OH_ImageSourceNative **res)
{
    if (!rawFile || rawFile->fd < 0 || !res) return 401;
    size_t sz = 0;
    uint8_t *buf = read_fd_all(rawFile->fd, rawFile->start, rawFile->length, &sz);
    if (!buf) { *res = NULL; return 7600102; }
    OH_ImageSourceNative *src = create_image_source_from_buffer(buf, sz, true);
    if (!src) { free(buf); *res = NULL; return 7600102; }
    *res = src;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreateFromUri(char *uri, size_t uriSize, OH_ImageSourceNative **res)
{
    if (!uri || uriSize == 0 || !res) return 401;
    char *path = NULL;
    if (OH_FileUri_GetPathFromUri(uri, (unsigned int)uriSize, &path) != 0 || !path) {
        *res = NULL;
        return 401;
    }
    FILE *f = fopen(path, "rb");
    free(path);
    if (!f) { *res = NULL; return 7600102; }
    int32_t rc = OH_ImageSourceNative_CreateFromFd(fileno(f), res);
    fclose(f);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_Release(OH_ImageSourceNative *source)
{
    if (!source) return 0;
    if (source->magic != HOA_IMGSRC_MAGIC) return 401;
    pthread_mutex_lock(&source->mu);
    source->magic = 0;
    if (source->ownsEncoded) free(source->encoded);
    source->encoded = NULL;
    free(source->delaysMs);
    source->delaysMs = NULL;
    for (uint32_t i = 0; i < source->propCount; i++) {
        free(source->props[i].key);
        free(source->props[i].value);
    }
    pthread_mutex_unlock(&source->mu);
    pthread_mutex_destroy(&source->mu);
    free(source);
    return 0;
}

static const char *g_src_mimes[] = {
    "image/jpeg", "image/png", "image/gif", "image/webp", "image/bmp"
};
static Image_MimeType g_src_mime_structs[5] = {
    { (char *)"image/jpeg", 10 },
    { (char *)"image/png", 9 },
    { (char *)"image/gif", 9 },
    { (char *)"image/webp", 10 },
    { (char *)"image/bmp", 9 },
};

EXPORT int32_t OH_ImageSourceNative_GetSupportedFormats(Image_MimeType **supportedFormats, size_t *length)
{
    if (!supportedFormats || !length) return 401;
    (void)g_src_mimes;
    *supportedFormats = g_src_mime_structs;
    *length = 5;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImageInfo(OH_ImageSourceNative *source, int32_t index, OH_ImageSource_Info *info)
{
    if (!valid_imgsrc(source) || !info || index < 0) return 401;
    pthread_mutex_lock(&source->mu);
    if ((uint32_t)index >= source->frameCount) {
        pthread_mutex_unlock(&source->mu);
        return 401;
    }
    info->width = source->width;
    info->height = source->height;
    info->isHdr = source->isHdr;
    snprintf(info->mimeType, sizeof(info->mimeType), "%s", source->mimeType);
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetFrameCount(OH_ImageSourceNative *source, uint32_t *frameCount)
{
    if (!valid_imgsrc(source) || !frameCount) return 401;
    pthread_mutex_lock(&source->mu);
    *frameCount = source->frameCount;
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetDelayTimeList(OH_ImageSourceNative *source, int32_t *delayTimeList, size_t size)
{
    if (!valid_imgsrc(source) || !delayTimeList || size == 0) return 401;
    pthread_mutex_lock(&source->mu);
    size_t n = size < source->frameCount ? size : source->frameCount;
    for (size_t i = 0; i < n; i++) {
        delayTimeList[i] = source->delaysMs ? source->delaysMs[i] : 100;
    }
    pthread_mutex_unlock(&source->mu);
    return 0;
}

static int32_t decode_source_frame(OH_ImageSourceNative *source, uint32_t index,
                                   OH_DecodingOptions *options, OH_PixelmapNative **pixelmap)
{
    uint32_t w = source->width;
    uint32_t h = source->height;
    uint32_t stride = w * 4u;
    uint8_t *rgba = NULL;
    bool decoded = false;

    pthread_once(&g_aidec_once, init_aimagedecoder);
    if (g_aidec.loaded && source->encoded && source->encodedSize > 0) {
        AImageDecoder *dec = NULL;
        if (g_aidec.createFromBuffer(source->encoded, source->encodedSize, &dec) == 0 && dec) {
            if (g_aidec.setFormat) g_aidec.setFormat(dec, 1); /* ANDROID_BITMAP_FORMAT_RGBA_8888 */
            if (g_aidec.setUnpremul) g_aidec.setUnpremul(dec, true);
            for (uint32_t f = 0; f < index; f++) {
                if (!g_aidec.advanceFrame || g_aidec.advanceFrame(dec) != 0) break;
            }
            stride = (uint32_t)g_aidec.getMinStride(dec);
            if (stride >= w * 4u && h > 0) {
                size_t bufSz = (size_t)stride * h;
                rgba = (uint8_t *)calloc(1, bufSz);
                if (rgba && g_aidec.decodeImage(dec, rgba, stride, bufSz) == 0) {
                    decoded = true;
                } else {
                    free(rgba);
                    rgba = NULL;
                }
            }
            g_aidec.deleteDec(dec);
        }
    }

    if (!decoded) {
        uint32_t pw = 0, ph = 0, pstride = 0;
        if (pure_c_decode_rgba(source->encoded, source->encodedSize, &rgba, &pw, &ph, &pstride)) {
            w = pw; h = ph; stride = pstride;
            decoded = true;
        }
    }

    if (!decoded) {
        return 7600901;
    }

    OH_Pixelmap_InitializationOptions *pmOpt = NULL;
    if (OH_PixelmapInitializationOptions_Create(&pmOpt) != 0) {
        free(rgba);
        return 7600301;
    }
    OH_PixelmapInitializationOptions_SetWidth(pmOpt, w);
    OH_PixelmapInitializationOptions_SetHeight(pmOpt, h);
    OH_PixelmapInitializationOptions_SetRowStride(pmOpt, stride);
    OH_PixelmapInitializationOptions_SetPixelFormat(pmOpt, 3); /* RGBA_8888 */
    OH_PixelmapInitializationOptions_SetSrcPixelFormat(pmOpt, 3);
    OH_PixelmapInitializationOptions_SetAlphaType(pmOpt, 3); /* UNPREMULTIPLIED */

    OH_PixelmapNative *pm = NULL;
    int32_t rc = OH_PixelmapNative_CreatePixelmap(rgba, (size_t)stride * h, pmOpt, &pm);
    OH_PixelmapInitializationOptions_Release(pmOpt);
    free(rgba);
    if (rc != 0 || !pm) return rc ? rc : 7600301;

    if (options) {
        Image_Region crop = (options->cropRegion.width > 0 && options->cropRegion.height > 0)
                                ? options->cropRegion
                                : options->desiredRegion;
        if (crop.width > 0 && crop.height > 0) {
            OH_PixelmapNative_ApplyCrop(pm, &crop);
        }
        if (options->desiredSize.width > 0 && options->desiredSize.height > 0) {
            OH_Pixelmap_ImageInfo *ii = NULL;
            if (OH_PixelmapImageInfo_Create(&ii) == 0) {
                uint32_t cw = w, ch = h;
                OH_PixelmapNative_GetImageInfo(pm, ii);
                OH_PixelmapImageInfo_GetWidth(ii, &cw);
                OH_PixelmapImageInfo_GetHeight(ii, &ch);
                OH_PixelmapImageInfo_Release(ii);
                if (cw > 0 && ch > 0) {
                    OH_PixelmapNative_ApplyScale(pm,
                        (float)options->desiredSize.width / (float)cw,
                        (float)options->desiredSize.height / (float)ch);
                }
            }
        }
        if (options->rotate != 0.0f) {
            OH_PixelmapNative_ApplyRotate(pm, options->rotate);
        }
        if (options->pixelFormat != 0 && options->pixelFormat != 3) {
            OH_PixelmapNative *conv = NULL;
            if (OH_PixelMapNative_ConvertPixelFormat(pm, &conv, options->pixelFormat) == 0 && conv) {
                OH_PixelmapNative_Release(pm);
                pm = conv;
            }
        }
    }

    *pixelmap = pm;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreatePixelmap(OH_ImageSourceNative *source,
    OH_DecodingOptions *options, OH_PixelmapNative **pixelmap)
{
    if (!valid_imgsrc(source) || !pixelmap) return 401;
    uint32_t idx = options ? options->index : 0;
    pthread_mutex_lock(&source->mu);
    if (idx >= source->frameCount) idx = 0;
    int32_t rc = decode_source_frame(source, idx, options, pixelmap);
    pthread_mutex_unlock(&source->mu);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_CreatePixelmapUsingAllocator(OH_ImageSourceNative *source,
    OH_DecodingOptions *options, int32_t allocator, OH_PixelmapNative **pixelmap)
{
    (void)allocator;
    return OH_ImageSourceNative_CreatePixelmap(source, options, pixelmap);
}

EXPORT int32_t OH_ImageSourceNative_CreatePixelmapList(OH_ImageSourceNative *source,
    OH_DecodingOptions *options, OH_PixelmapNative *resVecPixMap[], size_t size)
{
    if (!valid_imgsrc(source) || !resVecPixMap || size == 0) return 401;
    pthread_mutex_lock(&source->mu);
    size_t count = size < source->frameCount ? size : source->frameCount;
    for (size_t i = 0; i < count; i++) {
        resVecPixMap[i] = NULL;
        int32_t rc = decode_source_frame(source, (uint32_t)i, options, &resVecPixMap[i]);
        if (rc != 0) {
            for (size_t j = 0; j < i; j++) {
                OH_PixelmapNative_Release(resVecPixMap[j]);
                resVecPixMap[j] = NULL;
            }
            pthread_mutex_unlock(&source->mu);
            return rc;
        }
    }
    pthread_mutex_unlock(&source->mu);
    return 0;
}

typedef struct OH_PictureNative {
    OH_PixelmapNative *mainPixelmap;
} OH_PictureNative;

EXPORT int32_t OH_ImageSourceNative_CreatePicture(OH_ImageSourceNative *source,
    OH_DecodingOptionsForPicture *options, OH_PictureNative **picture)
{
    (void)options;
    if (!valid_imgsrc(source) || !picture) return 401;
    OH_PixelmapNative *pm = NULL;
    int32_t rc = OH_ImageSourceNative_CreatePixelmap(source, NULL, &pm);
    if (rc != 0) return rc;
    OH_PictureNative *pic = (OH_PictureNative *)calloc(1, sizeof(*pic));
    if (!pic) {
        OH_PixelmapNative_Release(pm);
        return 7600301;
    }
    pic->mainPixelmap = pm;
    *picture = pic;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_CreatePictureAtIndex(OH_ImageSourceNative *source,
    uint32_t index, OH_PictureNative **picture)
{
    if (!valid_imgsrc(source) || !picture) return 401;
    pthread_mutex_lock(&source->mu);
    if (index >= source->frameCount) {
        pthread_mutex_unlock(&source->mu);
        return 401;
    }
    OH_PixelmapNative *pm = NULL;
    int32_t rc = decode_source_frame(source, index, NULL, &pm);
    pthread_mutex_unlock(&source->mu);
    if (rc != 0) return rc;
    OH_PictureNative *pic = (OH_PictureNative *)calloc(1, sizeof(*pic));
    if (!pic) { OH_PixelmapNative_Release(pm); return 7600301; }
    pic->mainPixelmap = pm;
    *picture = pic;
    return 0;
}

static const char *lookup_prop_locked(OH_ImageSourceNative *s, const char *key, char *tmpBuf, size_t tmpSz)
{
    for (uint32_t i = 0; i < s->propCount; i++) {
        if (strcmp(s->props[i].key, key) == 0) return s->props[i].value;
    }
    if (strcmp(key, "ImageWidth") == 0 || strcmp(key, "PixelXDimension") == 0) {
        snprintf(tmpBuf, tmpSz, "%u", s->width);
        return tmpBuf;
    }
    if (strcmp(key, "ImageLength") == 0 || strcmp(key, "PixelYDimension") == 0) {
        snprintf(tmpBuf, tmpSz, "%u", s->height);
        return tmpBuf;
    }
    if (strcmp(key, "Orientation") == 0) {
        return "Top-left";
    }
    return NULL;
}

static int32_t set_prop_locked(OH_ImageSourceNative *s, const char *key, const char *val)
{
    for (uint32_t i = 0; i < s->propCount; i++) {
        if (strcmp(s->props[i].key, key) == 0) {
            char *nv = strdup(val);
            if (!nv) return 7600301;
            free(s->props[i].value);
            s->props[i].value = nv;
            return 0;
        }
    }
    if (s->propCount >= IMAGE_PROP_MAX) return 7600301;
    char *nk = strdup(key);
    char *nv = strdup(val);
    if (!nk || !nv) { free(nk); free(nv); return 7600301; }
    s->props[s->propCount].key = nk;
    s->props[s->propCount].value = nv;
    s->propCount++;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImageProperty(OH_ImageSourceNative *source,
    Image_String *key, Image_String *value)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value) return 401;
    pthread_mutex_lock(&source->mu);
    char tmp[64];
    const char *found = lookup_prop_locked(source, key->data, tmp, sizeof(tmp));
    if (!found) {
        pthread_mutex_unlock(&source->mu);
        return 7600202;
    }
    size_t len = strlen(found);
    value->data = (char *)malloc(len + 1);
    if (!value->data) {
        pthread_mutex_unlock(&source->mu);
        return 7600301;
    }
    memcpy(value->data, found, len + 1);
    value->size = len;
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyWithNull(OH_ImageSourceNative *source,
    Image_String *key, Image_String *value)
{
    return OH_ImageSourceNative_GetImageProperty(source, key, value);
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyString(OH_ImageSourceNative *source,
    Image_String *key, char *value, size_t size)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value || size == 0) return 401;
    pthread_mutex_lock(&source->mu);
    char tmp[64];
    const char *found = lookup_prop_locked(source, key->data, tmp, sizeof(tmp));
    if (!found) {
        pthread_mutex_unlock(&source->mu);
        return 7600202;
    }
    snprintf(value, size, "%s", found);
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyLong(OH_ImageSourceNative *source,
    Image_String *key, uint32_t *value)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value) return 401;
    pthread_mutex_lock(&source->mu);
    char tmp[64];
    const char *found = lookup_prop_locked(source, key->data, tmp, sizeof(tmp));
    if (!found) {
        pthread_mutex_unlock(&source->mu);
        return 7600202;
    }
    *value = (uint32_t)strtoul(found, NULL, 10);
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyShort(OH_ImageSourceNative *source,
    Image_String *key, uint16_t *value)
{
    if (!value) return 401;
    uint32_t tmp = 0;
    int32_t rc = OH_ImageSourceNative_GetImagePropertyLong(source, key, &tmp);
    if (rc == 0) *value = (uint16_t)tmp;
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyDouble(OH_ImageSourceNative *source,
    Image_String *key, double *value)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value) return 401;
    pthread_mutex_lock(&source->mu);
    char tmp[64];
    const char *found = lookup_prop_locked(source, key->data, tmp, sizeof(tmp));
    if (!found) {
        pthread_mutex_unlock(&source->mu);
        return 7600202;
    }
    *value = strtod(found, NULL);
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyArraySize(OH_ImageSourceNative *source,
    Image_String *key, size_t *size)
{
    if (!valid_imgsrc(source) || !key || !key->data || !size) return 401;
    pthread_mutex_lock(&source->mu);
    char tmp[64];
    const char *found = lookup_prop_locked(source, key->data, tmp, sizeof(tmp));
    if (!found) {
        pthread_mutex_unlock(&source->mu);
        return 7600202;
    }
    *size = strlen(found) + 1;
    pthread_mutex_unlock(&source->mu);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyBlob(OH_ImageSourceNative *source,
    Image_String *key, void *value, size_t size)
{
    return OH_ImageSourceNative_GetImagePropertyString(source, key, (char *)value, size);
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyIntArray(OH_ImageSourceNative *source,
    Image_String *key, int32_t *value, size_t size)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value || size == 0) return 401;
    uint32_t v = 0;
    int32_t rc = OH_ImageSourceNative_GetImagePropertyLong(source, key, &v);
    if (rc == 0) value[0] = (int32_t)v;
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_GetImagePropertyDoubleArray(OH_ImageSourceNative *source,
    Image_String *key, double *value, size_t size)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value || size == 0) return 401;
    double v = 0.0;
    int32_t rc = OH_ImageSourceNative_GetImagePropertyDouble(source, key, &v);
    if (rc == 0) value[0] = v;
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_ModifyImageProperty(OH_ImageSourceNative *source,
    Image_String *key, Image_String *value)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value || !value->data) return 401;
    pthread_mutex_lock(&source->mu);
    int32_t rc = set_prop_locked(source, key->data, value->data);
    pthread_mutex_unlock(&source->mu);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyLong(OH_ImageSourceNative *source,
    Image_String *key, uint32_t value)
{
    if (!valid_imgsrc(source) || !key || !key->data) return 401;
    char buf[32];
    snprintf(buf, sizeof(buf), "%u", value);
    pthread_mutex_lock(&source->mu);
    int32_t rc = set_prop_locked(source, key->data, buf);
    pthread_mutex_unlock(&source->mu);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyShort(OH_ImageSourceNative *source,
    Image_String *key, uint16_t value)
{
    return OH_ImageSourceNative_ModifyImagePropertyLong(source, key, value);
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyDouble(OH_ImageSourceNative *source,
    Image_String *key, double value)
{
    if (!valid_imgsrc(source) || !key || !key->data) return 401;
    char buf[64];
    snprintf(buf, sizeof(buf), "%g", value);
    pthread_mutex_lock(&source->mu);
    int32_t rc = set_prop_locked(source, key->data, buf);
    pthread_mutex_unlock(&source->mu);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyBlob(OH_ImageSourceNative *source,
    Image_String *key, void *value, size_t size)
{
    if (!valid_imgsrc(source) || !key || !key->data || !value) return 401;
    char *s = (char *)malloc(size + 1);
    if (!s) return 7600301;
    memcpy(s, value, size);
    s[size] = '\0';
    pthread_mutex_lock(&source->mu);
    int32_t rc = set_prop_locked(source, key->data, s);
    pthread_mutex_unlock(&source->mu);
    free(s);
    return rc;
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyIntArray(OH_ImageSourceNative *source,
    Image_String *key, int32_t *value, size_t size)
{
    if (!value || size == 0) return 401;
    return OH_ImageSourceNative_ModifyImagePropertyLong(source, key, (uint32_t)value[0]);
}

EXPORT int32_t OH_ImageSourceNative_ModifyImagePropertyDoubleArray(OH_ImageSourceNative *source,
    Image_String *key, double *value, size_t size)
{
    if (!value || size == 0) return 401;
    return OH_ImageSourceNative_ModifyImagePropertyDouble(source, key, value[0]);
}

EXPORT int32_t OH_ImageSourceNative_ReadImageMetadataByType(OH_ImageSourceNative *source,
    uint32_t index, int32_t *metadataTypes, size_t typeCount,
    void **metadatas, size_t *metadataCount)
{
    if (!valid_imgsrc(source) || !metadatas || !metadataCount) return 401;
    if (metadataTypes && typeCount == 0) return 401;
    pthread_mutex_lock(&source->mu);
    bool badIndex = (index >= source->frameCount);
    pthread_mutex_unlock(&source->mu);
    if (badIndex) return 7600201;
    *metadatas = NULL;
    *metadataCount = 0;
    return 7600202;
}

EXPORT int32_t OH_ImageSourceNative_CreateImageRawData(OH_ImageSourceNative *source, OH_ImageRawData **rawData)
{
    if (!valid_imgsrc(source) || !rawData) return 401;
    OH_PixelmapNative *pm = NULL;
    int32_t rc = OH_ImageSourceNative_CreatePixelmap(source, NULL, &pm);
    if (rc != 0) return rc;
    OH_Pixelmap_ImageInfo *ii = NULL;
    OH_PixelmapImageInfo_Create(&ii);
    uint32_t w = 0, h = 0, stride = 0;
    if (ii) {
        OH_PixelmapNative_GetImageInfo(pm, ii);
        OH_PixelmapImageInfo_GetWidth(ii, &w);
        OH_PixelmapImageInfo_GetHeight(ii, &h);
        OH_PixelmapImageInfo_GetRowStride(ii, &stride);
        OH_PixelmapImageInfo_Release(ii);
    }
    if (stride < w * 4u) stride = w * 4u;
    size_t sz = (size_t)stride * (size_t)h;
    if (sz == 0) sz = 4;
    uint8_t *buf = (uint8_t *)calloc(1, sz);
    if (!buf) { OH_PixelmapNative_Release(pm); return 7600301; }
    size_t readSz = sz;
    if (OH_PixelmapNative_ReadPixels(pm, buf, &readSz) != 0) {
        free(buf);
        OH_PixelmapNative_Release(pm);
        return 7600901;
    }
    OH_PixelmapNative_Release(pm);

    OH_ImageRawData *rd = (OH_ImageRawData *)calloc(1, sizeof(*rd));
    if (!rd) { free(buf); return 7600301; }
    rd->data = buf;
    rd->size = readSz;
    rd->bitsPerPixel = 32;
    *rawData = rd;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_DestroyImageRawData(OH_ImageRawData *rawData)
{
    if (!rawData) return 0;
    free(rawData->data);
    free(rawData);
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetBufferFromRawData(const OH_ImageRawData *rawData, uint8_t **data, size_t *length)
{
    if (!rawData || !data || !length) return 401;
    *data = rawData->data;
    *length = rawData->size;
    return 0;
}

EXPORT int32_t OH_ImageSourceNative_GetBitsPerPixelFromRawData(const OH_ImageRawData *rawData, uint8_t *bitsPerPixel)
{
    if (!rawData || !bitsPerPixel) return 401;
    *bitsPerPixel = rawData->bitsPerPixel;
    return 0;
}

/* ── 11. libimage_packer_ndk.z (OH_ImagePacker_* & OH_ImagePackerNative_*) ─ */

typedef struct OH_ImagePackerNative {
    int reserved;
} OH_ImagePackerNative;

typedef struct OH_PackingOptions {
    char mimeType[64];
    uint32_t quality;
    int32_t desiredDynamicRange;
    bool needsPackProperties;
} OH_PackingOptions;

typedef struct OH_PackingOptionsForSequence {
    uint32_t frameCount;
    int32_t *delayTimeList;
    size_t delayTimeListLength;
    uint32_t disposalTypes;
    uint32_t loopCount;
} OH_PackingOptionsForSequence;

static void write_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static void write_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void write_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t crc32_ieee(const uint8_t *data, size_t len)
{
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc & 1u) ? ((crc >> 1) ^ 0xEDB88320u) : (crc >> 1);
        }
    }
    return crc ^ 0xFFFFFFFFu;
}

static uint32_t adler32_sum(const uint8_t *data, size_t len)
{
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < len; i++) {
        a = (a + data[i]) % 65521u;
        b = (b + a) % 65521u;
    }
    return (b << 16) | a;
}

/* Encode RGBA8888 pixels as a valid standard PNG using stored deflate blocks. */
static bool encode_rgba_to_png(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride,
                               uint8_t **outBuf, size_t *outSize)
{
    if (!rgba || w == 0 || h == 0) return false;
    size_t scanRow = 1u + (size_t)w * 4u;
    size_t rawLen = scanRow * h;
    size_t numBlocks = (rawLen + 65534u) / 65535u;
    if (numBlocks == 0) numBlocks = 1;
    size_t idatLen = 2u + rawLen + numBlocks * 5u + 4u;
    size_t totalSize = 8u + (12u + 13u) + (12u + idatLen) + 12u;

    uint8_t *out = (uint8_t *)malloc(totalSize);
    if (!out) return false;
    size_t pos = 0;

    /* PNG Signature */
    memcpy(out + pos, "\x89PNG\r\n\x1a\n", 8); pos += 8;

    /* IHDR */
    write_be32(out + pos, 13); pos += 4;
    size_t ihdrCrcStart = pos;
    memcpy(out + pos, "IHDR", 4); pos += 4;
    write_be32(out + pos, w); pos += 4;
    write_be32(out + pos, h); pos += 4;
    out[pos++] = 8; /* bit depth */
    out[pos++] = 6; /* RGBA */
    out[pos++] = 0; /* compression */
    out[pos++] = 0; /* filter */
    out[pos++] = 0; /* interlace */
    write_be32(out + pos, crc32_ieee(out + ihdrCrcStart, 17)); pos += 4;

    /* Build raw filtered scanlines transiently for Adler32 */
    uint8_t *raw = (uint8_t *)malloc(rawLen);
    if (!raw) { free(out); return false; }
    for (uint32_t y = 0; y < h; y++) {
        uint8_t *dst = raw + (size_t)y * scanRow;
        dst[0] = 0; /* Filter None */
        memcpy(dst + 1, rgba + (size_t)y * stride, (size_t)w * 4u);
    }

    /* IDAT */
    write_be32(out + pos, (uint32_t)idatLen); pos += 4;
    size_t idatCrcStart = pos;
    memcpy(out + pos, "IDAT", 4); pos += 4;
    out[pos++] = 0x78; /* zlib CMF */
    out[pos++] = 0x01; /* zlib FLG */
    size_t rem = rawLen;
    size_t off = 0;
    do {
        uint16_t chunk = (rem > 65535u) ? 65535u : (uint16_t)rem;
        bool last = (rem == chunk);
        out[pos++] = last ? 0x01 : 0x00;
        write_le16(out + pos, chunk); pos += 2;
        write_le16(out + pos, (uint16_t)(~chunk)); pos += 2;
        if (chunk > 0) {
            memcpy(out + pos, raw + off, chunk);
            pos += chunk;
            off += chunk;
            rem -= chunk;
        }
    } while (rem > 0);
    write_be32(out + pos, adler32_sum(raw, rawLen)); pos += 4;
    free(raw);
    write_be32(out + pos, crc32_ieee(out + idatCrcStart, 4u + idatLen)); pos += 4;

    /* IEND */
    write_be32(out + pos, 0); pos += 4;
    memcpy(out + pos, "IEND", 4); pos += 4;
    write_be32(out + pos, 0xAE426082u); pos += 4;

    *outBuf = out;
    *outSize = pos;
    return true;
}

static bool encode_rgba_to_bmp(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride,
                               uint8_t **outBuf, size_t *outSize)
{
    if (!rgba || w == 0 || h == 0) return false;
    size_t pixBytes = (size_t)w * 4u * h;
    size_t total = 54u + pixBytes;
    uint8_t *out = (uint8_t *)calloc(1, total);
    if (!out) return false;

    out[0] = 'B'; out[1] = 'M';
    write_le32(out + 2, (uint32_t)total);
    write_le32(out + 10, 54u);
    write_le32(out + 14, 40u);
    write_le32(out + 18, w);
    write_le32(out + 22, (uint32_t)(-(int32_t)h)); /* top-down */
    write_le16(out + 26, 1u);
    write_le16(out + 28, 32u);
    write_le32(out + 34, (uint32_t)pixBytes);

    for (uint32_t y = 0; y < h; y++) {
        const uint8_t *srow = rgba + (size_t)y * stride;
        uint8_t *drow = out + 54u + (size_t)y * w * 4u;
        for (uint32_t x = 0; x < w; x++) {
            drow[x * 4 + 0] = srow[x * 4 + 2];
            drow[x * 4 + 1] = srow[x * 4 + 1];
            drow[x * 4 + 2] = srow[x * 4 + 0];
            drow[x * 4 + 3] = srow[x * 4 + 3];
        }
    }
    *outBuf = out;
    *outSize = total;
    return true;
}

#ifdef __ANDROID__
static bool jni_compress_rgba(const uint8_t *rgba, uint32_t w, uint32_t h, uint32_t stride,
                              const char *mime, int quality, uint8_t **outBuf, size_t *outSize)
{
    if (!g_compat_jvm || !rgba || w == 0 || h == 0 || !mime) return false;
    const char *fmtName = NULL;
    if (strcasecmp(mime, "image/jpeg") == 0 || strcasecmp(mime, "image/jpg") == 0) fmtName = "JPEG";
    else if (strcasecmp(mime, "image/webp") == 0) fmtName = "WEBP";
    else if (strcasecmp(mime, "image/png") == 0) fmtName = "PNG";
    if (!fmtName) return false;

    JNIEnv *env = NULL;
    int attached = 0;
    jint res = (*g_compat_jvm)->GetEnv(g_compat_jvm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
        if ((*g_compat_jvm)->AttachCurrentThread(g_compat_jvm, &env, NULL) != JNI_OK) return false;
        attached = 1;
    } else if (res != JNI_OK || !env) {
        return false;
    }

    bool ok = false;
    jclass bmpCls = (*env)->FindClass(env, "android/graphics/Bitmap");
    jclass cfgCls = (*env)->FindClass(env, "android/graphics/Bitmap$Config");
    jclass cfCls = (*env)->FindClass(env, "android/graphics/Bitmap$CompressFormat");
    jclass baosCls = (*env)->FindClass(env, "java/io/ByteArrayOutputStream");
    if (bmpCls && cfgCls && cfCls && baosCls) {
        jfieldID argbField = (*env)->GetStaticFieldID(env, cfgCls, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
        jfieldID fmtField = (*env)->GetStaticFieldID(env, cfCls, fmtName, "Landroid/graphics/Bitmap$CompressFormat;");
        jmethodID createMid = (*env)->GetStaticMethodID(env, bmpCls, "createBitmap",
            "([IIILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
        jmethodID compressMid = (*env)->GetMethodID(env, bmpCls, "compress",
            "(Landroid/graphics/Bitmap$CompressFormat;ILjava/io/OutputStream;)Z");
        jmethodID recycleMid = (*env)->GetMethodID(env, bmpCls, "recycle", "()V");
        jmethodID baosInit = (*env)->GetMethodID(env, baosCls, "<init>", "()V");
        jmethodID baosBytes = (*env)->GetMethodID(env, baosCls, "toByteArray", "()[B");

        if (argbField && fmtField && createMid && compressMid && baosInit && baosBytes) {
            jobject cfgObj = (*env)->GetStaticObjectField(env, cfgCls, argbField);
            jobject cfObj = (*env)->GetStaticObjectField(env, cfCls, fmtField);
            jintArray pixelsArr = (*env)->NewIntArray(env, (jsize)(w * h));
            if (cfgObj && cfObj && pixelsArr) {
                jint *argb = (jint *)malloc((size_t)w * h * sizeof(jint));
                if (argb) {
                    for (uint32_t y = 0; y < h; y++) {
                        const uint8_t *srow = rgba + (size_t)y * stride;
                        for (uint32_t x = 0; x < w; x++) {
                            argb[y * w + x] = (jint)(((uint32_t)srow[x * 4 + 3] << 24) |
                                                     ((uint32_t)srow[x * 4 + 0] << 16) |
                                                     ((uint32_t)srow[x * 4 + 1] << 8) |
                                                     ((uint32_t)srow[x * 4 + 2]));
                        }
                    }
                    (*env)->SetIntArrayRegion(env, pixelsArr, 0, (jsize)(w * h), argb);
                    free(argb);
                    jobject bmp = (*env)->CallStaticObjectMethod(env, bmpCls, createMid, pixelsArr, (jint)w, (jint)h, cfgObj);
                    jobject baos = (*env)->NewObject(env, baosCls, baosInit);
                    if (bmp && baos) {
                        jboolean compOk = (*env)->CallBooleanMethod(env, bmp, compressMid, cfObj, (jint)quality, baos);
                        if (compOk) {
                            jbyteArray arr = (jbyteArray)(*env)->CallObjectMethod(env, baos, baosBytes);
                            if (arr) {
                                jsize len = (*env)->GetArrayLength(env, arr);
                                uint8_t *buf = (uint8_t *)malloc((size_t)len);
                                if (buf) {
                                    (*env)->GetByteArrayRegion(env, arr, 0, len, (jbyte *)buf);
                                    *outBuf = buf;
                                    *outSize = (size_t)len;
                                    ok = true;
                                }
                                (*env)->DeleteLocalRef(env, arr);
                            }
                        }
                        if (recycleMid) (*env)->CallVoidMethod(env, bmp, recycleMid);
                        (*env)->DeleteLocalRef(env, bmp);
                        (*env)->DeleteLocalRef(env, baos);
                    }
                }
                (*env)->DeleteLocalRef(env, pixelsArr);
            }
            if (cfgObj) (*env)->DeleteLocalRef(env, cfgObj);
            if (cfObj) (*env)->DeleteLocalRef(env, cfObj);
        }
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (bmpCls) (*env)->DeleteLocalRef(env, bmpCls);
    if (cfgCls) (*env)->DeleteLocalRef(env, cfgCls);
    if (cfCls) (*env)->DeleteLocalRef(env, cfCls);
    if (baosCls) (*env)->DeleteLocalRef(env, baosCls);
    if (attached) (*g_compat_jvm)->DetachCurrentThread(g_compat_jvm);
    return ok;
}
#endif

static int32_t pack_pixelmap_internal(OH_PixelmapNative *pixelmap, const char *mime, uint32_t quality,
                                      uint8_t **outBuf, size_t *outSize)
{
    if (!pixelmap || !outBuf || !outSize) return 401;
    const char *targetMime = (mime && mime[0]) ? mime : "image/png";

    /* Ensure RGBA8888 copy for uniform encoding */
    OH_PixelmapNative *rgbaPm = NULL;
    if (OH_PixelmapNative_Clone(pixelmap, &rgbaPm) != 0 || !rgbaPm) return 7600301;
    OH_Pixelmap_ImageInfo *ii = NULL;
    if (OH_PixelmapImageInfo_Create(&ii) != 0) {
        OH_PixelmapNative_Release(rgbaPm);
        return 7600301;
    }
    OH_PixelmapNative_GetImageInfo(rgbaPm, ii);
    uint32_t w = 0, h = 0, stride = 0;
    int32_t fmt = 0;
    OH_PixelmapImageInfo_GetWidth(ii, &w);
    OH_PixelmapImageInfo_GetHeight(ii, &h);
    OH_PixelmapImageInfo_GetRowStride(ii, &stride);
    OH_PixelmapImageInfo_GetPixelFormat(ii, &fmt);
    OH_PixelmapImageInfo_Release(ii);

    if (fmt != 3) {
        OH_PixelmapNative *conv = NULL;
        if (OH_PixelMapNative_ConvertPixelFormat(rgbaPm, &conv, 3) != 0 || !conv) {
            OH_PixelmapNative_Release(rgbaPm);
            return 7600901;
        }
        OH_PixelmapNative_Release(rgbaPm);
        rgbaPm = conv;
        stride = w * 4u;
    }

    size_t pixLen = (size_t)stride * h;
    uint8_t *pix = (uint8_t *)malloc(pixLen ? pixLen : 4);
    if (!pix) { OH_PixelmapNative_Release(rgbaPm); return 7600301; }
    if (OH_PixelmapNative_ReadPixels(rgbaPm, pix, &pixLen) != 0) {
        free(pix);
        OH_PixelmapNative_Release(rgbaPm);
        return 7600901;
    }
    OH_PixelmapNative_Release(rgbaPm);

    bool ok = false;
    if (strcasecmp(targetMime, "image/bmp") == 0) {
        ok = encode_rgba_to_bmp(pix, w, h, stride, outBuf, outSize);
    } else if (strcasecmp(targetMime, "image/png") == 0) {
        ok = encode_rgba_to_png(pix, w, h, stride, outBuf, outSize);
#ifdef __ANDROID__
    } else if (strcasecmp(targetMime, "image/jpeg") == 0 || strcasecmp(targetMime, "image/jpg") == 0 ||
               strcasecmp(targetMime, "image/webp") == 0) {
        ok = jni_compress_rgba(pix, w, h, stride, targetMime, (int)quality, outBuf, outSize);
#else
    } else {
        (void)quality;
#endif
    }
    free(pix);
    return ok ? 0 : 7600101;
}

static int32_t write_all_fd(int32_t fd, const uint8_t *buf, size_t len)
{
    if (fd < 0 || !buf) return 401;
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = write(fd, buf + sent, len - sent);
        if (w < 0) {
            if (errno == EINTR) continue;
            return 7600901;
        }
        sent += (size_t)w;
    }
    return 0;
}

EXPORT int32_t OH_PackingOptions_Create(OH_PackingOptions **options)
{
    if (!options) return 401;
    OH_PackingOptions *o = (OH_PackingOptions *)calloc(1, sizeof(*o));
    if (!o) return 7600301;
    snprintf(o->mimeType, sizeof(o->mimeType), "image/jpeg");
    o->quality = 90;
    *options = o;
    return 0;
}

EXPORT int32_t OH_PackingOptions_Release(OH_PackingOptions *options)
{
    free(options);
    return 0;
}

EXPORT int32_t OH_PackingOptions_SetMimeType(OH_PackingOptions *options, Image_MimeType *mimeType)
{
    if (!options || !mimeType || !mimeType->data) return 401;
    size_t n = mimeType->size ? mimeType->size : strlen(mimeType->data);
    if (n >= sizeof(options->mimeType)) n = sizeof(options->mimeType) - 1;
    memcpy(options->mimeType, mimeType->data, n);
    options->mimeType[n] = '\0';
    return 0;
}

EXPORT int32_t OH_PackingOptions_GetMimeType(OH_PackingOptions *options, Image_MimeType *mimeType)
{
    if (!options || !mimeType) return 401;
    size_t n = strlen(options->mimeType);
    mimeType->data = (char *)malloc(n + 1);
    if (!mimeType->data) return 7600301;
    memcpy(mimeType->data, options->mimeType, n + 1);
    mimeType->size = n;
    return 0;
}

EXPORT int32_t OH_PackingOptions_SetQuality(OH_PackingOptions *options, uint32_t quality)
{
    if (!options || quality > 100) return 401;
    options->quality = quality;
    return 0;
}

EXPORT int32_t OH_PackingOptions_GetQuality(OH_PackingOptions *options, uint32_t *quality)
{
    if (!options || !quality) return 401;
    *quality = options->quality;
    return 0;
}

EXPORT int32_t OH_ImagePackerNative_Create(OH_ImagePackerNative **imagePacker)
{
    if (!imagePacker) return 401;
    OH_ImagePackerNative *p = (OH_ImagePackerNative *)calloc(1, sizeof(*p));
    if (!p) return 7600301;
    *imagePacker = p;
    return 0;
}

EXPORT int32_t OH_ImagePackerNative_Release(OH_ImagePackerNative *imagePacker)
{
    free(imagePacker);
    return 0;
}

static Image_MimeType g_packer_mimes[4] = {
    { (char *)"image/jpeg", 10 },
    { (char *)"image/png", 9 },
    { (char *)"image/webp", 10 },
    { (char *)"image/bmp", 9 },
};

EXPORT int32_t OH_ImagePackerNative_GetSupportedFormats(Image_MimeType **supportedFormats, size_t *length)
{
    if (!supportedFormats || !length) return 401;
    *supportedFormats = g_packer_mimes;
    *length = 4;
    return 0;
}

EXPORT int32_t OH_ImagePackerNative_PackToDataFromPixelmap(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PixelmapNative *pixelmap, uint8_t *outData, size_t *size)
{
    if (!imagePacker || !pixelmap || !outData || !size) return 401;
    uint8_t *enc = NULL;
    size_t encLen = 0;
    const char *mime = options ? options->mimeType : "image/png";
    uint32_t q = options ? options->quality : 90;
    int32_t rc = pack_pixelmap_internal(pixelmap, mime, q, &enc, &encLen);
    if (rc != 0) return rc;
    if (*size < encLen) {
        *size = encLen;
        free(enc);
        return 7600302;
    }
    memcpy(outData, enc, encLen);
    *size = encLen;
    free(enc);
    return 0;
}

EXPORT int32_t OH_ImagePackerNative_PackToFileFromPixelmap(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PixelmapNative *pixelmap, int32_t fd)
{
    if (!imagePacker || !pixelmap || fd < 0) return 401;
    uint8_t *enc = NULL;
    size_t encLen = 0;
    const char *mime = options ? options->mimeType : "image/png";
    uint32_t q = options ? options->quality : 90;
    int32_t rc = pack_pixelmap_internal(pixelmap, mime, q, &enc, &encLen);
    if (rc != 0) return rc;
    rc = write_all_fd(fd, enc, encLen);
    free(enc);
    return rc;
}

EXPORT int32_t OH_ImagePackerNative_PackToDataFromImageSource(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_ImageSourceNative *imageSource, uint8_t *outData, size_t *size)
{
    if (!imagePacker || !imageSource || !outData || !size) return 401;
    OH_PixelmapNative *pm = NULL;
    int32_t rc = OH_ImageSourceNative_CreatePixelmap(imageSource, NULL, &pm);
    if (rc != 0) return rc;
    rc = OH_ImagePackerNative_PackToDataFromPixelmap(imagePacker, options, pm, outData, size);
    OH_PixelmapNative_Release(pm);
    return rc;
}

EXPORT int32_t OH_ImagePackerNative_PackToFileFromImageSource(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_ImageSourceNative *imageSource, int32_t fd)
{
    if (!imagePacker || !imageSource || fd < 0) return 401;
    OH_PixelmapNative *pm = NULL;
    int32_t rc = OH_ImageSourceNative_CreatePixelmap(imageSource, NULL, &pm);
    if (rc != 0) return rc;
    rc = OH_ImagePackerNative_PackToFileFromPixelmap(imagePacker, options, pm, fd);
    OH_PixelmapNative_Release(pm);
    return rc;
}

EXPORT int32_t OH_ImagePackerNative_PackToDataFromPicture(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PictureNative *picture, uint8_t *outData, size_t *size)
{
    if (!imagePacker || !picture || !picture->mainPixelmap) return 401;
    return OH_ImagePackerNative_PackToDataFromPixelmap(imagePacker, options, picture->mainPixelmap, outData, size);
}

EXPORT int32_t OH_ImagePackerNative_PackToFileFromPicture(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PictureNative *picture, int32_t fd)
{
    if (!imagePacker || !picture || !picture->mainPixelmap) return 401;
    return OH_ImagePackerNative_PackToFileFromPixelmap(imagePacker, options, picture->mainPixelmap, fd);
}

EXPORT int32_t OH_ImagePackerNative_PackToDataFromPixelmapSequence(OH_ImagePackerNative *imagePacker,
    OH_PackingOptionsForSequence *options, OH_PixelmapNative **pixelmapSequence, size_t sequenceLength,
    uint8_t *outData, size_t *size)
{
    (void)options;
    if (!imagePacker || !pixelmapSequence || sequenceLength == 0 || !pixelmapSequence[0]) return 401;
    return OH_ImagePackerNative_PackToDataFromPixelmap(imagePacker, NULL, pixelmapSequence[0], outData, size);
}

EXPORT int32_t OH_ImagePackerNative_PackToFileFromPixelmapSequence(OH_ImagePackerNative *imagePacker,
    OH_PackingOptionsForSequence *options, OH_PixelmapNative **pixelmapSequence, size_t sequenceLength,
    int32_t fd)
{
    (void)options;
    if (!imagePacker || !pixelmapSequence || sequenceLength == 0 || !pixelmapSequence[0]) return 401;
    return OH_ImagePackerNative_PackToFileFromPixelmap(imagePacker, NULL, pixelmapSequence[0], fd);
}

/* Legacy API-11 MDK (OH_ImagePacker_*) */
typedef struct ImagePacker_Native_ {
    int reserved;
} ImagePacker_Native;

typedef struct ImagePacker_Opts_ {
    const char *format;
    int quality;
} ImagePacker_Opts;

EXPORT int32_t OH_ImagePacker_Create(void *env, void **res)
{
    (void)env;
    if (!res) return -1;
    *res = calloc(1, sizeof(ImagePacker_Native));
    return *res ? 0 : -1;
}

EXPORT ImagePacker_Native *OH_ImagePacker_InitNative(void *env, void *packer)
{
    (void)env;
    return packer ? (ImagePacker_Native *)packer : (ImagePacker_Native *)calloc(1, sizeof(ImagePacker_Native));
}

EXPORT int32_t OH_ImagePacker_PackToData(ImagePacker_Native *native, void *source,
    ImagePacker_Opts *opts, uint8_t *outData, size_t *size)
{
    if (!native || !source || !outData || !size) return -1;
    uint8_t *enc = NULL;
    size_t encLen = 0;
    const char *mime = (opts && opts->format) ? opts->format : "image/png";
    uint32_t q = (opts && opts->quality >= 0 && opts->quality <= 100) ? (uint32_t)opts->quality : 90u;
    int32_t rc = pack_pixelmap_internal((OH_PixelmapNative *)source, mime, q, &enc, &encLen);
    if (rc != 0) return -1;
    if (*size < encLen) { *size = encLen; free(enc); return -1; }
    memcpy(outData, enc, encLen);
    *size = encLen;
    free(enc);
    return 0;
}

EXPORT int32_t OH_ImagePacker_PackToFile(ImagePacker_Native *native, void *source,
    ImagePacker_Opts *opts, int fd)
{
    if (!native || !source || fd < 0) return -1;
    uint8_t *enc = NULL;
    size_t encLen = 0;
    const char *mime = (opts && opts->format) ? opts->format : "image/png";
    uint32_t q = (opts && opts->quality >= 0 && opts->quality <= 100) ? (uint32_t)opts->quality : 90u;
    int32_t rc = pack_pixelmap_internal((OH_PixelmapNative *)source, mime, q, &enc, &encLen);
    if (rc != 0) return -1;
    rc = write_all_fd(fd, enc, encLen);
    free(enc);
    return rc == 0 ? 0 : -1;
}

EXPORT int32_t OH_ImagePacker_Release(ImagePacker_Native *native)
{
    free(native);
    return 0;
}

/* ── 12. librcp_c (HMS_Rcp_*) ───────────────────────────────────────────── */

typedef struct Rcp_HeaderValue {
    char *value;
    struct Rcp_HeaderValue *next;
} Rcp_HeaderValue;

typedef struct Rcp_HeaderEntry {
    char *key;
    Rcp_HeaderValue *value;
    struct Rcp_HeaderEntry *next;
} Rcp_HeaderEntry;

/* ktor's cinterop reads Rcp_Headers as a two-pointer struct: +0 is the head
 * entry, +8 is a tail/count.  Keep the layout, and guard mutations with a
 * process-wide mutex instead of an embedded one. */
typedef struct Rcp_Headers {
    Rcp_HeaderEntry *head;
    void *aux;
} Rcp_Headers;

static pthread_mutex_t g_rcp_headers_mu = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    const char *buffer;
    uint32_t length;
} Rcp_Buffer;

typedef struct Rcp_RequestContent {
    int type;
    Rcp_Buffer data;
} Rcp_RequestContent;

#define RCP_MAX_REQUEST_ID_LEN 64
typedef struct Rcp_Request {
    char id[RCP_MAX_REQUEST_ID_LEN];
    char *url;
    const char *method;
    Rcp_Headers *headers;
    Rcp_RequestContent *content;
    void *configuration;
    void *transferRange;
    void *cookies;
    void *requestPrivate;
    atomic_bool cancelled;
    void (*onBinaryDataRecv)(void *usrCtx, const char *data, uint32_t len);
    void *onBinaryDataUserCtx;
    void (*onStatusCodeRecv)(void *usrCtx, uint32_t statusCode);
    void *onStatusCodeUserCtx;
} Rcp_Request;

/* Layout must match the official OHOS Rcp_Response (hms native rcp.h):
 *   +0x00 request, +0x08 effectiveUrl, +0x10 statusCode, +0x18 headers,
 *   +0x20 body, +0x30 debugInfo, +0x38 timeInfo, +0x40 cookies,
 *   +0x48 responseCallback, +0x50 destroyResponse, +0x58 responsePrivate
 * A HAP's ktor cinterop calls resp->destroyResponse(resp) at +0x50; putting
 * it at +0x40 made that load read zero and jump to pc=0. */
typedef struct Rcp_Response {
    const void *request;           /* 0x00 */
    char *effectiveUrl;            /* 0x08 */
    int32_t statusCode;            /* 0x10 */
    int32_t pad_14;
    Rcp_Headers *headers;          /* 0x18 */
    Rcp_Buffer body;               /* 0x20 (buffer), 0x28 (length) */
    void *debugInfo;               /* 0x30 */
    void *timeInfo;                /* 0x38 */
    void *cookies;                 /* 0x40 */
    const void *responseCallback;  /* 0x48 */
    void (*destroyResponse)(struct Rcp_Response *response);  /* 0x50 */
    void *responsePrivate;         /* 0x58 */
    void *reserved[8];             /* 0x60..0xa0 */
} Rcp_Response;

typedef struct {
    void (*responseCallback)(void *usrCtx, Rcp_Response *response, uint32_t errCode);
    void *usrCtx;
} Rcp_ResponseCallbackObject;

typedef struct Rcp_Session {
    pthread_mutex_t mu;
    bool closed;
    atomic_bool cancelled;
    void *configuration;
} Rcp_Session;

static atomic_uint g_rcp_req_seq = 1;

static void rcp_free_values(Rcp_HeaderValue *v)
{
    while (v) {
        Rcp_HeaderValue *nx = v->next;
        free(v->value);
        free(v);
        v = nx;
    }
}

EXPORT Rcp_Headers *HMS_Rcp_CreateHeaders(void)
{
    Rcp_Headers *h = (Rcp_Headers *)calloc(1, sizeof(*h));
    
    return h;
}

EXPORT void HMS_Rcp_DestroyHeaders(Rcp_Headers *headers)
{
    if (!headers) return;
    pthread_mutex_lock(&g_rcp_headers_mu);
    Rcp_HeaderEntry *e = headers->head;
    headers->head = NULL;
    pthread_mutex_unlock(&g_rcp_headers_mu);
    while (e) {
        Rcp_HeaderEntry *nx = e->next;
        free(e->key);
        rcp_free_values(e->value);
        free(e);
        e = nx;
    }
    free(headers);
}

EXPORT uint32_t HMS_Rcp_SetHeaderValue(Rcp_Headers *headers, const char *name, const char *value)
{
    if (!headers || !name || !value) return 401;
    pthread_mutex_lock(&g_rcp_headers_mu);
    for (Rcp_HeaderEntry *e = headers->head; e; e = e->next) {
        if (strcasecmp(e->key, name) == 0) {
            Rcp_HeaderValue *nv = (Rcp_HeaderValue *)calloc(1, sizeof(*nv));
            if (!nv) { pthread_mutex_unlock(&g_rcp_headers_mu); return 1007900001u; }
            nv->value = strdup(value);
            if (!nv->value) { free(nv); pthread_mutex_unlock(&g_rcp_headers_mu); return 1007900001u; }
            rcp_free_values(e->value);
            e->value = nv;
            pthread_mutex_unlock(&g_rcp_headers_mu);
            return 0;
        }
    }
    Rcp_HeaderEntry *ne = (Rcp_HeaderEntry *)calloc(1, sizeof(*ne));
    Rcp_HeaderValue *nv = (Rcp_HeaderValue *)calloc(1, sizeof(*nv));
    if (!ne || !nv) {
        free(ne); free(nv);
        pthread_mutex_unlock(&g_rcp_headers_mu);
        return 1007900001u;
    }
    ne->key = strdup(name);
    nv->value = strdup(value);
    if (!ne->key || !nv->value) {
        free(ne->key); free(nv->value); free(ne); free(nv);
        pthread_mutex_unlock(&g_rcp_headers_mu);
        return 1007900001u;
    }
    ne->value = nv;
    ne->next = headers->head;
    headers->head = ne;
    pthread_mutex_unlock(&g_rcp_headers_mu);
    return 0;
}

EXPORT Rcp_HeaderValue *HMS_Rcp_GetHeaderValue(Rcp_Headers *headers, const char *name)
{
    if (!headers || !name) return NULL;
    pthread_mutex_lock(&g_rcp_headers_mu);
    Rcp_HeaderValue *res = NULL;
    for (Rcp_HeaderEntry *e = headers->head; e; e = e->next) {
        if (strcasecmp(e->key, name) == 0) {
            res = e->value;
            break;
        }
    }
    pthread_mutex_unlock(&g_rcp_headers_mu);
    return res;
}

/* A plausible heap pointer: above the mmap floor and 8-byte aligned. */
static inline int rcp_ptr_ok(const void *p)
{
    uintptr_t v = (uintptr_t)p;
    return v >= 0x10000 && (v & 7) == 0;
}

/* ktor's getHeaders reads the list returned by HMS_Rcp_GetHeaderEntries with
 * the nested shape: [entry+0] is the key char*, [entry+8] is a pointer to a
 * Rcp_HeaderValue, whose [value+0] is the value char* (disassembly at
 * 0x33f64cc then 0x33f6524 -> 0x33f65d4 dereferences twice). [entry+0x10] is
 * the next entry pointer. */
EXPORT Rcp_HeaderEntry *HMS_Rcp_GetHeaderEntries(Rcp_Headers *headers)
{
    if (!headers) return NULL;
    pthread_mutex_lock(&g_rcp_headers_mu);
    Rcp_HeaderEntry *copyHead = NULL, *copyTail = NULL;
    int guard = 0;
    for (Rcp_HeaderEntry *e = headers->head; e && guard++ < 512; ) {
        if (!rcp_ptr_ok(e)) break;
        Rcp_HeaderEntry *enext = e->next;
        Rcp_HeaderEntry *ne = (Rcp_HeaderEntry *)calloc(1, sizeof(*ne));
        if (!ne) break;
        ne->key = (e->key && rcp_ptr_ok(e->key)) ? strdup(e->key) : NULL;
        /* ktor's response Headers wrapper is case-insensitive but keys it
         * stores from getHeaders are used verbatim; its lookups (e.g.
         * "content-type") are lowercase.  OHOS rcp yields lowercase header
         * names, so normalize here. */
        if (ne->key) {
            for (char *q = ne->key; *q; q++)
                if (*q >= 'A' && *q <= 'Z') *q = (char)(*q - 'A' + 'a');
        }
        Rcp_HeaderValue *vtail = NULL;
        int vguard = 0;
        for (Rcp_HeaderValue *v = e->value; v && vguard++ < 256; ) {
            if (!rcp_ptr_ok(v)) break;
            Rcp_HeaderValue *vnext = v->next;
            Rcp_HeaderValue *nv = (Rcp_HeaderValue *)calloc(1, sizeof(*nv));
            if (!nv) break;
            nv->value = (v->value && rcp_ptr_ok(v->value)) ? strdup(v->value) : NULL;
            if (!ne->value) ne->value = nv;
            else vtail->next = nv;
            vtail = nv;
            v = vnext;
        }
        if (!copyHead) copyHead = ne;
        else copyTail->next = ne;
        copyTail = ne;
        e = enext;
    }
    pthread_mutex_unlock(&g_rcp_headers_mu);
    return copyHead;
}

EXPORT void HMS_Rcp_DestroyHeaderEntries(Rcp_HeaderEntry *headerEntry)
{
    while (headerEntry) {
        Rcp_HeaderEntry *nx = headerEntry->next;
        free(headerEntry->key);
        rcp_free_values(headerEntry->value);
        free(headerEntry);
        headerEntry = nx;
    }
}

EXPORT char **HMS_Rcp_GetHeaderNames(Rcp_Headers *headers, uint32_t *count)
{
    if (count) *count = 0;
    if (!headers || !count) return NULL;
    pthread_mutex_lock(&g_rcp_headers_mu);
    uint32_t n = 0;
    for (Rcp_HeaderEntry *e = headers->head; e; e = e->next) n++;
    if (n == 0) { pthread_mutex_unlock(&g_rcp_headers_mu); return NULL; }
    char **arr = (char **)calloc(n, sizeof(char *));
    if (!arr) { pthread_mutex_unlock(&g_rcp_headers_mu); return NULL; }
    uint32_t i = 0;
    for (Rcp_HeaderEntry *e = headers->head; e && i < n; e = e->next) {
        arr[i++] = strdup(e->key);
    }
    *count = i;
    pthread_mutex_unlock(&g_rcp_headers_mu);
    return arr;
}

EXPORT Rcp_Headers *HMS_Rcp_GetHeaders(Rcp_Request *request)
{
    return request ? request->headers : NULL;
}

EXPORT uint32_t HMS_Rcp_SetHeaders(Rcp_Request *request, Rcp_Headers *headers)
{
    if (!request) return 401;
    request->headers = headers;
    return 0;
}

/*
 * Requests are allocated by this stub in HMS_Rcp_CreateRequest, but apps
 * can also write fields (url/method/...) into the struct directly through
 * cinterop, and may hand a request to DestroyRequest whose url points into
 * caller-managed memory (not a libb
 * malloc buffer).  Unconditionally free()ing url therefore aborts inside
 * scudo ("misaligned pointer when deallocating").  Track which requests this
 * file allocated and only release those, plus the strdup'ed url when it is
 * one of our own allocations.
 */
typedef struct Rcp_RequestOwnership {
    Rcp_Request *req;
    char *owned_url;
    /* callbacks registered through HMS_Rcp_SetRequestOn*Callback; kept here
     * because the caller's Rcp_Request layout differs from ours. */
    void (*onBinary)(void *usrCtx, const char *data, uint32_t len);
    void *onBinaryCtx;
    void (*onStatus)(void *usrCtx, uint32_t statusCode);
    void *onStatusCtx;
    /* The caller (Kotlin cinterop) rewrites the Rcp_Request header words in
     * place, which clobbers our `url` field offset.  Keep an immutable copy
     * of the URL here and resolve it by request pointer. */
    char *url_copy;
    struct Rcp_RequestOwnership *next;
} Rcp_RequestOwnership;

static Rcp_RequestOwnership *g_rcp_owned;
static pthread_mutex_t g_rcp_owned_mu = PTHREAD_MUTEX_INITIALIZER;

static void rcp_owned_add(Rcp_Request *req, char *url)
{
    Rcp_RequestOwnership *o =
        (Rcp_RequestOwnership *)calloc(1, sizeof(*o));
    if (!o) return;
    o->req = req;
    o->owned_url = url;
    o->url_copy = url ? strdup(url) : NULL;
    pthread_mutex_lock(&g_rcp_owned_mu);
    o->next = g_rcp_owned;
    g_rcp_owned = o;
    pthread_mutex_unlock(&g_rcp_owned_mu);
}

/* Look up the callbacks registered for a request (side table, layout-safe). */
static void rcp_owned_callbacks(Rcp_Request *req,
    void (**onBin)(void *, const char *, uint32_t), void **binCtx,
    void (**onStat)(void *, uint32_t), void **statCtx)
{
    *onBin = NULL; *binCtx = NULL; *onStat = NULL; *statCtx = NULL;
    pthread_mutex_lock(&g_rcp_owned_mu);
    for (Rcp_RequestOwnership *o = g_rcp_owned; o; o = o->next) {
        if (o->req == req) {
            *onBin = o->onBinary; *binCtx = o->onBinaryCtx;
            *onStat = o->onStatus; *statCtx = o->onStatusCtx;
            break;
        }
    }
    pthread_mutex_unlock(&g_rcp_owned_mu);
}

/* Resolve the URL recorded at HMS_Rcp_CreateRequest time for a request. */
static const char *rcp_owned_url(Rcp_Request *req)
{
    const char *res = NULL;
    pthread_mutex_lock(&g_rcp_owned_mu);
    for (Rcp_RequestOwnership *o = g_rcp_owned; o; o = o->next) {
        if (o->req == req) { res = o->url_copy; break; }
    }
    pthread_mutex_unlock(&g_rcp_owned_mu);
    return res;
}

static int rcp_owned_take(Rcp_Request *req, char **url_out)
{
    int found = 0;
    pthread_mutex_lock(&g_rcp_owned_mu);
    Rcp_RequestOwnership **pp = &g_rcp_owned;
    while (*pp) {
        Rcp_RequestOwnership *o = *pp;
        if (o->req == req) {
            *pp = o->next;
            if (url_out) *url_out = o->owned_url;
            free(o->url_copy);
            free(o);
            found = 1;
            break;
        }
        pp = &o->next;
    }
    pthread_mutex_unlock(&g_rcp_owned_mu);
    return found;
}

EXPORT Rcp_Request *HMS_Rcp_CreateRequest(const char *url)
{
    if (!url) return NULL;
    /* (register) */
    Rcp_Request *req = (Rcp_Request *)calloc(1, sizeof(*req));
    if (!req) return NULL;
    uint32_t seq = atomic_fetch_add(&g_rcp_req_seq, 1);
    snprintf(req->id, sizeof(req->id), "rcp-req-%u", seq);
    req->url = strdup(url);
    if (!req->url) { free(req); return NULL; }
    req->method = "GET";
    atomic_init(&req->cancelled, false);
    rcp_owned_add(req, req->url);
    return req;
}

EXPORT void HMS_Rcp_DestroyRequest(Rcp_Request *request)
{
    if (!request) return;
    char *owned_url = NULL;
    int ours = rcp_owned_take(request, &owned_url);
    if (!ours) {
        /* Not allocated by this stub (cinterop-constructed request): the
         * caller owns the memory, so do not free() anything here. */
        return;
    }
    free(owned_url);
    free(request);
}

EXPORT uint32_t HMS_Rcp_SetRequestOnBinaryDataRecvCallback(Rcp_Request *request,
    void (*cb)(void *, const char *, uint32_t), void *usrCtx)
{
    if (!request) return 401;
    request->onBinaryDataRecv = cb;
    request->onBinaryDataUserCtx = usrCtx;
    pthread_mutex_lock(&g_rcp_owned_mu);
    int found = 0;
    for (Rcp_RequestOwnership *o = g_rcp_owned; o; o = o->next) {
        if (o->req == request) { o->onBinary = cb; o->onBinaryCtx = usrCtx; found = 1; break; }
    }
    pthread_mutex_unlock(&g_rcp_owned_mu);
    return 0;
}

EXPORT uint32_t HMS_Rcp_SetRequestOnStatusCodeReceiveCallback(Rcp_Request *request,
    void (*cb)(void *, uint32_t), void *usrCtx)
{
    if (!request) return 401;
    request->onStatusCodeRecv = cb;
    request->onStatusCodeUserCtx = usrCtx;
    pthread_mutex_lock(&g_rcp_owned_mu);
    for (Rcp_RequestOwnership *o = g_rcp_owned; o; o = o->next) {
        if (o->req == request) { o->onStatus = cb; o->onStatusCtx = usrCtx; break; }
    }
    pthread_mutex_unlock(&g_rcp_owned_mu);
    return 0;
}

EXPORT Rcp_Session *HMS_Rcp_CreateSession(void *config, uint32_t *errCode)
{
    Rcp_Session *s = (Rcp_Session *)calloc(1, sizeof(*s));
    if (!s) {
        if (errCode) *errCode = 1007900001u;
        return NULL;
    }
    pthread_mutex_init(&s->mu, NULL);
    s->configuration = config;
    atomic_init(&s->cancelled, false);
    if (errCode) *errCode = 0;
    return s;
}

EXPORT uint32_t HMS_Rcp_CloseSession(Rcp_Session **session)
{
    if (!session || !*session) return 401;
    Rcp_Session *s = *session;
    *session = NULL;
    pthread_mutex_lock(&s->mu);
    s->closed = true;
    pthread_mutex_unlock(&s->mu);
    pthread_mutex_destroy(&s->mu);
    free(s);
    return 0;
}

EXPORT uint32_t HMS_Rcp_CancelSession(Rcp_Session *session)
{
    if (!session) return 401;
    atomic_store(&session->cancelled, true);
    return 0;
}

EXPORT uint32_t HMS_Rcp_CancelRequest(Rcp_Session *session, Rcp_Request *request)
{
    (void)session;
    if (!request) return 401;
    atomic_store(&request->cancelled, true);
    return 0;
}

EXPORT Rcp_Session *HMS_Rcp_GetSession(Rcp_Session *session)
{
    return session;
}

static void rcp_destroy_response_impl(Rcp_Response *resp)
{
    if (!resp) return;
    if (resp->headers) HMS_Rcp_DestroyHeaders(resp->headers);
    free((void *)resp->body.buffer);
    free(resp);
}

EXPORT void HMS_Rcp_DestroyResponse(Rcp_Response *response)
{
    rcp_destroy_response_impl(response);
}

/* ── TLS (HTTPS) support via the bundled OpenSSL ─────────────────────────
 *
 * HAP networking (RCP / Ktor) is HTTPS-only in practice, so the RCP bridge
 * must speak TLS.  libssl_openssl.so ships with HOA; resolve it lazily so a
 * missing library degrades to plain HTTP instead of crashing.
 */
typedef struct ssl_ctx_st SSL_CTX;
typedef struct ssl_st SSL;
static struct {
    int inited;
    void *ssl_handle;
    SSL_CTX *(*TLS_client_method)(void);
    SSL_CTX *(*SSL_CTX_new)(const void *method);
    void (*SSL_CTX_free)(SSL_CTX *ctx);
    SSL *(*SSL_new)(SSL_CTX *ctx);
    void (*SSL_free)(SSL *ssl);
    int (*SSL_set_fd)(SSL *ssl, int fd);
    int (*SSL_connect)(SSL *ssl);
    int (*SSL_read)(SSL *ssl, void *buf, int num);
    int (*SSL_write)(SSL *ssl, const void *buf, int num);
    int (*SSL_get_error)(const SSL *ssl, int ret);
    int (*SSL_ctrl)(SSL *ssl, int cmd, long larg, void *parg);
    int (*SSL_shutdown)(SSL *ssl);
    SSL_CTX *ctx;
} g_tls;

#define HOA_SSL_CTRL_SET_TLSEXT_HOSTNAME 55
#define HOA_SSL_CTRL_SET_SNI 1

static void hoa_tls_init(void)
{
    if (g_tls.inited) return;
    g_tls.inited = 1;
    g_tls.ssl_handle = dlopen("libssl_openssl.so", RTLD_LAZY);
    if (!g_tls.ssl_handle) {
        LOGW("dlopen(libssl_openssl.so) failed: %s", dlerror());
        return;
    }
#define LOAD_TLS(name) g_tls.name = (typeof(g_tls.name))dlsym(g_tls.ssl_handle, #name)
    LOAD_TLS(TLS_client_method);
    LOAD_TLS(SSL_CTX_new);
    LOAD_TLS(SSL_CTX_free);
    LOAD_TLS(SSL_new);
    LOAD_TLS(SSL_free);
    LOAD_TLS(SSL_set_fd);
    LOAD_TLS(SSL_connect);
    LOAD_TLS(SSL_read);
    LOAD_TLS(SSL_write);
    LOAD_TLS(SSL_get_error);
    LOAD_TLS(SSL_ctrl);
    LOAD_TLS(SSL_shutdown);
#undef LOAD_TLS
    if (!g_tls.TLS_client_method || !g_tls.SSL_CTX_new) {
        LOGW("libssl_openssl.so missing TLS entry points");
        return;
    }
    /* TLS_client_method() returns the static method pointer directly in
     * OpenSSL 3.x; some builds expose it as function returning const. */
    void *method = (void *)g_tls.TLS_client_method();
    g_tls.ctx = g_tls.SSL_CTX_new(method);
    LOGD("OpenSSL TLS ready (ctx=%p)", (void *)g_tls.ctx);
}

/* Read/write helpers that transparently use TLS when enabled. */
typedef struct {
    int fd;
    SSL *ssl;
} RcpStream;

static ssize_t rcp_stream_write(RcpStream *st, const void *buf, size_t len)
{
    if (st->ssl) return (ssize_t)g_tls.SSL_write(st->ssl, buf, (int)len);
    return send(st->fd, buf, len, 0);
}

static ssize_t rcp_stream_read(RcpStream *st, void *buf, size_t len)
{
    if (st->ssl) return (ssize_t)g_tls.SSL_read(st->ssl, buf, (int)len);
    return recv(st->fd, buf, len, 0);
}

static bool parse_http_url(const char *url, char *host, size_t hostSz,
                           char *port, size_t portSz, const char **outPath,
                           int *outHttps)
{
    if (!url) return false;
    int is_https = 0;
    if (strncasecmp(url, "http://", 7) == 0) {
        url += 7;
    } else if (strncasecmp(url, "https://", 8) == 0) {
        url += 8;
        is_https = 1;
    } else {
        return false;
    }
    const char *p = url;
    const char *slash = strchr(p, '/');
    const char *hostEnd = slash ? slash : (p + strlen(p));
    const char *colon = (const char *)memchr(p, ':', (size_t)(hostEnd - p));
    if (outHttps) *outHttps = is_https;
    if (colon) {
        size_t hlen = (size_t)(colon - p);
        size_t plen = (size_t)(hostEnd - (colon + 1));
        if (hlen == 0 || hlen >= hostSz || plen == 0 || plen >= portSz) return false;
        memcpy(host, p, hlen); host[hlen] = '\0';
        memcpy(port, colon + 1, plen); port[plen] = '\0';
    } else {
        size_t hlen = (size_t)(hostEnd - p);
        if (hlen == 0 || hlen >= hostSz) return false;
        memcpy(host, p, hlen); host[hlen] = '\0';
        snprintf(port, portSz, "%d", is_https ? 443 : 80);
    }
    *outPath = slash ? slash : "/";
    return true;
}

static bool append_hdr(char *buf, size_t cap, size_t *pos, const char *fmt, ...)
{
    if (!buf || !pos || *pos >= cap) return false;
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf + *pos, cap - *pos, fmt, ap);
    va_end(ap);
    if (n < 0 || (size_t)n >= cap - *pos) {
        *pos = cap - 1;
        buf[*pos] = '\0';
        return false;
    }
    *pos += (size_t)n;
    return true;
}

static bool send_all_fd(int fd, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = send(fd, p + sent, len - sent, 0);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        sent += (size_t)w;
    }
    return true;
}

static bool send_all_stream(RcpStream *st, const void *buf, size_t len)
{
    const uint8_t *p = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
        ssize_t w = rcp_stream_write(st, p + sent, len - sent);
        if (w < 0) {
            if (errno == EINTR) continue;
            return false;
        }
        if (w == 0) return false;
        sent += (size_t)w;
    }
    return true;
}


/* ── HTTP transfer decoding (chunked) + gzip body decompression ─────────
 *
 * Real HTTP/1.1 servers (e.g. api.example.com) answer with
 *   Transfer-Encoding: chunked
 * and/or
 *   Content-Encoding: gzip
 * OHOS's Rcp stack hands the *decoded* payload to the caller, so we must do
 * the transfer decoding ourselves before invoking onBinaryDataReceive.
 *
 * gzip is inflated through Android's system libz.so (dlopen) so we don't
 * have to compile zlib into libohos_compat.so.
 */
typedef struct {
    int (*inflateInit2_)(void *strm, int windowBits, const char *version, int stream_size);
    int (*inflate)(void *strm, int flush);
    int (*inflateEnd)(void *strm);
    int (*inflateReset)(void *strm);
    int inited;
} HoaZlib;

static HoaZlib g_zl;
static pthread_mutex_t g_zl_mu = PTHREAD_MUTEX_INITIALIZER;

/* z_stream layout is stable ABI across zlib versions (aarch64): */
typedef struct {
    const unsigned char *next_in;
    unsigned int avail_in;
    unsigned long total_in;
    unsigned char *next_out;
    unsigned int avail_out;
    unsigned long total_out;
    const char *msg;
    void *state;
    void *(*zalloc)(void *, unsigned int, unsigned int);
    void (*zfree)(void *, void *);
    void *opaque;
    int data_type;
    unsigned long adler;
    unsigned long reserved;
} HoaZStream;

static void hoa_zlib_init(void)
{
    if (g_zl.inited) return;
    pthread_mutex_lock(&g_zl_mu);
    if (!g_zl.inited) {
        void *h = dlopen("libz.so", RTLD_NOW | RTLD_GLOBAL);
        if (h) {
            g_zl.inflateInit2_ = (int (*)(void *, int, const char *, int))dlsym(h, "inflateInit2_");
            g_zl.inflate = (int (*)(void *, int))dlsym(h, "inflate");
            g_zl.inflateEnd = (int (*)(void *))dlsym(h, "inflateEnd");
            g_zl.inflateReset = (int (*)(void *))dlsym(h, "inflateReset");
        }
        g_zl.inited = 1;
    }
    pthread_mutex_unlock(&g_zl_mu);
}

/* gunzip len bytes at in; returns malloc'ed buffer and sets *outLen, or NULL. */
static char *hoa_gunzip(const char *in, size_t len, size_t *outLen)
{
    if (outLen) *outLen = 0;
    hoa_zlib_init();
    if (!g_zl.inflateInit2_ || !g_zl.inflate || !g_zl.inflateEnd) return NULL;
    HoaZStream zs;
    memset(&zs, 0, sizeof(zs));
    /* 16 + MAX_WBITS = 15 -> gzip only (windowBits 47 accepts gzip+zlib) */
    if (g_zl.inflateInit2_(&zs, 47, "1.2.11", (int)sizeof(HoaZStream)) != 0) return NULL;
    size_t cap = len * 4 + 4096;
    if (cap < 8192) cap = 8192;
    char *out = (char *)malloc(cap + 1);
    if (!out) { g_zl.inflateEnd(&zs); return NULL; }
    zs.next_in = (const unsigned char *)in;
    zs.avail_in = (unsigned int)len;
    size_t total = 0;
    for (;;) {
        if (total == cap) {
            if (cap > 64u * 1024u * 1024u) { free(out); g_zl.inflateEnd(&zs); return NULL; }
            cap *= 2;
            char *no = (char *)realloc(out, cap + 1);
            if (!no) { free(out); g_zl.inflateEnd(&zs); return NULL; }
            out = no;
        }
        zs.next_out = (unsigned char *)out + total;
        zs.avail_out = (unsigned int)(cap - total);
        int rc = g_zl.inflate(&zs, 0 /* Z_NO_FLUSH */);
        total = (size_t)zs.total_out;
        if (rc == 1 /* Z_STREAM_END */) break;
        if (rc == 0 /* Z_OK */) continue;
        if (rc == -5 /* Z_BUF_ERROR */ && zs.avail_in == 0) break;
        free(out); g_zl.inflateEnd(&zs); return NULL;
    }
    g_zl.inflateEnd(&zs);
    out[total] = '\0';
    if (outLen) *outLen = total;
    return out;
}

/* Decode HTTP/1.1 chunked body.  Returns malloc'ed buffer, sets *outLen. */
static char *hoa_dechunk(const char *in, size_t len, size_t *outLen)
{
    if (outLen) *outLen = 0;
    char *out = (char *)malloc(len + 1);
    if (!out) return NULL;
    size_t o = 0, p = 0;
    while (p + 1 < len) {
        /* chunk size line (hex, optional ;ext) */
        size_t lineEnd = p;
        while (lineEnd < len && in[lineEnd] != '\r' && in[lineEnd] != '\n') lineEnd++;
        if (lineEnd == p) break;
        size_t chunkSize = 0;
        for (size_t i = p; i < lineEnd; i++) {
            char c = in[i];
            int v;
            if (c >= '0' && c <= '9') v = c - '0';
            else if (c >= 'a' && c <= 'f') v = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v = c - 'A' + 10;
            else break; /* ';' or garbage */
            chunkSize = chunkSize * 16 + (size_t)v;
        }
        p = lineEnd;
        if (p + 1 < len && in[p] == '\r' && in[p + 1] == '\n') p += 2;
        else if (p < len && in[p] == '\n') p += 1;
        if (chunkSize == 0) break; /* last chunk */
        if (p + chunkSize > len) chunkSize = len - p;
        memcpy(out + o, in + p, chunkSize);
        o += chunkSize;
        p += chunkSize;
        if (p + 1 < len && in[p] == '\r' && in[p + 1] == '\n') p += 2;
        else if (p < len && in[p] == '\n') p += 1;
    }
    if (o == 0) { free(out); return NULL; }
    out[o] = '\0';
    if (outLen) *outLen = o;
    return out;
}

/*
 * Snapshot of everything HMS_Rcp_FetchSync needs from the caller's
 * Rcp_Session / Rcp_Request (plus its headers, body and callback side table).
 *
 * The ktor OHOS engine builds its native Rcp_Request inside a
 * kotlinx.cinterop.AutofreeScope that is released as soon as executeAsync
 * returns, while HMS_Rcp_Fetch() hands the transfer to a detached worker
 * thread.  Reading request->headers / request->content / the body buffer from
 * that worker was a use-after-free: navigating back (page close) freed the
 * pinned body buffer and the worker then passed heap garbage (ASCII leftovers
 * like "sRegiste" / "Texture") as the SSL_write buffer to OpenSSL, crashing in
 * WPACKET_memcpy -> __memcpy_aarch64_simd.  Copy everything while the caller
 * still owns it, and never dereference the caller's request from the worker.
 */
typedef struct {
    char *url;
    char host[256];
    char port[16];
    char *path;
    int is_https;
    char *reqHdr;
    size_t hlen;
    char *body;
    uint32_t bodyLen;
    void (*onBin)(void *, const char *, uint32_t);
    void *binCtx;
    void (*onStat)(void *, uint32_t);
    void *statCtx;
} RcpFetchArgs;

static void rcp_fetch_args_free(RcpFetchArgs *a)
{
    if (!a) return;
    free(a->url);
    free(a->path);
    free(a->reqHdr);
    free(a->body);
    memset(a, 0, sizeof(*a));
}

static bool rcp_method_is(const char *m, const char *want)
{
    return m && strncmp(m, want, strlen(want)) == 0;
}

/* Build a fully self-contained snapshot of the request.  Runs on the calling
 * thread, while session/request (and its headers/body) are still alive. */
static bool rcp_fetch_args_build(Rcp_Session *session, Rcp_Request *request,
                                 RcpFetchArgs *a, uint32_t *errOut)
{
    memset(a, 0, sizeof(*a));
    if (errOut) *errOut = 0;

    /* Prefer the URL recorded at CreateRequest time: the Kotlin side writes
     * the Rcp_Request header directly through cinterop and its layout does
     * not match our struct, which clobbers the `url` member. */
    const char *req_url = rcp_owned_url(request);
    if (!req_url || !req_url[0]) req_url = request->url;
    if (!req_url || !req_url[0]) {
        if (errOut) *errOut = 1007900003u;
        return false;
    }
    if (atomic_load(&session->cancelled) || atomic_load(&request->cancelled)) {
        if (errOut) *errOut = 1007900992u;
        return false;
    }
    a->url = strdup(req_url);
    if (!a->url) {
        if (errOut) *errOut = 1007900001u;
        return false;
    }

    const char *path = "/";
    int is_https = 0;
    if (!parse_http_url(a->url, a->host, sizeof(a->host), a->port,
                        sizeof(a->port), &path, &is_https)) {
        LOGW("Rcp fetch: bad URL '%s' req=%p", a->url, (void *)request);
        rcp_fetch_args_free(a);
        if (errOut) *errOut = 1007900003u;
        return false;
    }
    a->is_https = is_https;
    a->path = strdup(path);
    if (!a->path) {
        rcp_fetch_args_free(a);
        if (errOut) *errOut = 1007900001u;
        return false;
    }

    /* The Kotlin cinterop side writes Rcp_Request using the OHOS NDK header
     * layout, which differs from our struct: method/headers/content live at
     * +0x28/+0x30/+0x38 (id occupies the first 0x20 bytes + url at 0x20).
     * Prefer those offsets when they hold plausible pointers and fall back to
     * our own struct fields otherwise. */
    const char *method = NULL;
    Rcp_Headers *headers = NULL;
    Rcp_RequestContent *content = NULL;
    {
        unsigned char *raw = (unsigned char *)request;
        uintptr_t p_m = 0, p_h = 0, p_c = 0;
        memcpy(&p_m, raw + 0x28, 8);
        memcpy(&p_h, raw + 0x30, 8);
        memcpy(&p_c, raw + 0x38, 8);
        if (rcp_ptr_ok((void *)p_m) && p_m) method = (const char *)p_m;
        if (rcp_ptr_ok((void *)p_h) && p_h) headers = (Rcp_Headers *)p_h;
        if (rcp_ptr_ok((void *)p_c) && p_c) content = (Rcp_RequestContent *)p_c;
    }
    if (!headers) headers = request->headers;
    if (!content) content = request->content;
    if (!method || !(rcp_method_is(method, "GET") || rcp_method_is(method, "POST") ||
                     rcp_method_is(method, "PUT") || rcp_method_is(method, "DELETE") ||
                     rcp_method_is(method, "HEAD") || rcp_method_is(method, "PATCH"))) {
        method = "GET";
    }

    uint32_t bodyLen = 0;
    const char *bodySrc = NULL;
    if (content && content->data.buffer && content->data.length > 0 &&
        content->data.length <= 64u * 1024u * 1024u) {
        bodySrc = content->data.buffer;
        bodyLen = content->data.length;
    }

    char reqHdr[4096];
    size_t hlen = 0;
    bool hdrOk = append_hdr(reqHdr, sizeof(reqHdr), &hlen,
                            "%s %s HTTP/1.1\r\nHost: %s:%s\r\nConnection: close\r\n",
                            method, a->path, a->host, a->port);
    if (hdrOk && headers) {
        pthread_mutex_lock(&g_rcp_headers_mu);
        for (Rcp_HeaderEntry *e = headers->head; e; e = e->next) {
            if (e->key && e->value && e->value->value) {
                if (!append_hdr(reqHdr, sizeof(reqHdr), &hlen, "%s: %s\r\n",
                                e->key, e->value->value)) {
                    hdrOk = false;
                    break;
                }
            }
        }
        pthread_mutex_unlock(&g_rcp_headers_mu);
    }
    if (hdrOk && bodyLen > 0) {
        hdrOk = append_hdr(reqHdr, sizeof(reqHdr), &hlen, "Content-Length: %u\r\n", bodyLen);
    }
    if (hdrOk) {
        hdrOk = append_hdr(reqHdr, sizeof(reqHdr), &hlen, "\r\n");
    }
    if (!hdrOk) {
        rcp_fetch_args_free(a);
        if (errOut) *errOut = 1007900001u;
        return false;
    }
    a->reqHdr = (char *)malloc(hlen + 1);
    if (!a->reqHdr) {
        rcp_fetch_args_free(a);
        if (errOut) *errOut = 1007900001u;
        return false;
    }
    memcpy(a->reqHdr, reqHdr, hlen);
    a->reqHdr[hlen] = '\0';
    a->hlen = hlen;

    if (bodyLen > 0) {
        a->body = (char *)malloc(bodyLen);
        if (!a->body) {
            rcp_fetch_args_free(a);
            if (errOut) *errOut = 1007900001u;
            return false;
        }
        memcpy(a->body, bodySrc, bodyLen);
        a->bodyLen = bodyLen;
    }

    rcp_owned_callbacks(request, &a->onBin, &a->binCtx, &a->onStat, &a->statCtx);
    return true;
}

/* Perform the HTTP/TLS transfer using only the snapshot.  May run on the
 * caller's thread (FetchSync) or on the detached async worker. */
static Rcp_Response *rcp_fetch_with_args(RcpFetchArgs *a, uint32_t *errCode)
{
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    struct addrinfo *res = NULL;
    if (getaddrinfo(a->host, a->port, &hints, &res) != 0 || !res) {
        if (errCode) *errCode = 1007900006u;
        return NULL;
    }

    int fd = -1;
    for (struct addrinfo *rp = res; rp; rp = rp->ai_next) {
        fd = socket(rp->ai_family, rp->ai_socktype, rp->ai_protocol);
        if (fd < 0) continue;
        struct timeval tv = { 10, 0 };
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
        if (connect(fd, rp->ai_addr, rp->ai_addrlen) == 0) break;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(res);

    if (fd < 0) {
        if (errCode) *errCode = 1007900007u;
        return NULL;
    }

    /* Establish TLS for https:// requests (all HAP traffic is HTTPS). */
    RcpStream stream = { .fd = fd, .ssl = NULL };
    if (a->is_https) {
        hoa_tls_init();
        if (!g_tls.ctx) {
            LOGW("Rcp fetch: no TLS context for %s", a->url);
            close(fd);
            if (errCode) *errCode = 1007900003u;
            return NULL;
        }
        SSL *ssl = g_tls.SSL_new(g_tls.ctx);
        if (!ssl) {
            close(fd);
            if (errCode) *errCode = 1007900001u;
            return NULL;
        }
        g_tls.SSL_set_fd(ssl, fd);
        /* SNI: libssl_openssl's SSL_ctrl(SSL_CTRL_SET_TLSEXT_HOSTNAME). */
        if (g_tls.SSL_ctrl)
            g_tls.SSL_ctrl(ssl, HOA_SSL_CTRL_SET_TLSEXT_HOSTNAME,
                           0 /* TLSEXT_NAMETYPE_host_name */, a->host);
        if (g_tls.SSL_connect(ssl) != 1) {
            int e = g_tls.SSL_get_error(ssl, 0);
            LOGW("TLS handshake failed for %s:%s (ssl err %d)", a->host, a->port, e);
            g_tls.SSL_free(ssl);
            close(fd);
            if (errCode) *errCode = 1007900003u;
            return NULL;
        }
        stream.ssl = ssl;
    }

    if (!send_all_stream(&stream, a->reqHdr, a->hlen) ||
        (a->bodyLen > 0 && !send_all_stream(&stream, a->body, a->bodyLen))) {
        if (stream.ssl) { g_tls.SSL_shutdown(stream.ssl); g_tls.SSL_free(stream.ssl); }
        close(fd);
        if (errCode) *errCode = 1007900055u;
        return NULL;
    }

    size_t rawCap = 8192, rawLen = 0;
    char *raw = (char *)malloc(rawCap);
    if (!raw) { close(fd); if (errCode) *errCode = 1007900001u; return NULL; }
    while (1) {
        if (rawLen + 4096 > rawCap) {
            if (rawCap >= 16u * 1024u * 1024u) break;
            rawCap *= 2;
            char *nr = (char *)realloc(raw, rawCap);
            if (!nr) break;
            raw = nr;
        }
        ssize_t r = rcp_stream_read(&stream, raw + rawLen, rawCap - rawLen - 1);
        if (r <= 0) break;
        rawLen += (size_t)r;
    }
    if (stream.ssl) { g_tls.SSL_shutdown(stream.ssl); g_tls.SSL_free(stream.ssl); }
    close(fd);
    raw[rawLen] = '\0';

    /* Parse HTTP status & headers */
    const char *hdrEnd = strstr(raw, "\r\n\r\n");
    size_t bodyOff = hdrEnd ? (size_t)(hdrEnd - raw + 4) : rawLen;
    int statusCode = 0;
    if (strncmp(raw, "HTTP/", 5) == 0) {
        const char *sp = strchr(raw, ' ');
        if (sp) statusCode = atoi(sp + 1);
    }
    if (a->onStat && statusCode > 0)
        a->onStat(a->statCtx, (uint32_t)statusCode);

    Rcp_Response *resp = (Rcp_Response *)calloc(1, sizeof(*resp));
    if (!resp) { free(raw); if (errCode) *errCode = 1007900001u; return NULL; }
    resp->statusCode = statusCode;
    resp->headers = HMS_Rcp_CreateHeaders();
    resp->destroyResponse = rcp_destroy_response_impl;

    if (hdrEnd && resp->headers) {
        char *lineStart = strstr(raw, "\r\n");
        if (lineStart) {
            lineStart += 2;
            while (lineStart < hdrEnd) {
                char *lineEnd = strstr(lineStart, "\r\n");
                if (!lineEnd || lineEnd > hdrEnd) break;
                char *colon = (char *)memchr(lineStart, ':', (size_t)(lineEnd - lineStart));
                if (colon) {
                    *colon = '\0';
                    char *val = colon + 1;
                    while (val < lineEnd && (*val == ' ' || *val == '\t')) val++;
                    *lineEnd = '\0';
                    HMS_Rcp_SetHeaderValue(resp->headers, lineStart, val);
                }
                lineStart = lineEnd + 2;
            }
        }
    }

    size_t respBodyLen = rawLen > bodyOff ? (rawLen - bodyOff) : 0;
    char *bodyRaw = (char *)malloc(respBodyLen + 1);
    if (bodyRaw) {
        if (respBodyLen > 0) memcpy(bodyRaw, raw + bodyOff, respBodyLen);
        bodyRaw[respBodyLen] = '\0';
    }
    /* transfer decoding: chunked */
    if (bodyRaw && resp->headers) {
        Rcp_HeaderValue *te = HMS_Rcp_GetHeaderValue(resp->headers, "Transfer-Encoding");
        if (te && te->value && strcasestr(te->value, "chunked")) {
            size_t decLen = 0;
            char *dec = hoa_dechunk(bodyRaw, respBodyLen, &decLen);
            if (dec) {
                free(bodyRaw);
                bodyRaw = dec;
                respBodyLen = decLen;
            }
        }
    }
    /* content decoding: gzip */
    if (bodyRaw && respBodyLen > 2 && resp->headers) {
        Rcp_HeaderValue *ce = HMS_Rcp_GetHeaderValue(resp->headers, "Content-Encoding");
        if (ce && ce->value && strcasestr(ce->value, "gzip")) {
            size_t gunLen = 0;
            char *gun = hoa_gunzip(bodyRaw, respBodyLen, &gunLen);
            if (gun) {
                free(bodyRaw);
                bodyRaw = gun;
                respBodyLen = gunLen;
            }
        }
    }
    char *bodyCopy = bodyRaw;
    if (bodyCopy) {
        resp->body.buffer = bodyCopy;
        resp->body.length = (uint32_t)respBodyLen;
        if (a->onBin && respBodyLen > 0) {
            /* OHOS Rcp_OnBinaryReceiveCallback is
             *   size_t (*)(void *usrCtx, Rcp_Buffer *buffer)
             * i.e. x1 is a pointer to {const char *buffer; uint32_t length}
             * (the ktor lambda reads [x1+8] for the length and [x1] for
             * the data pointer).  Passing (data, len) directly made the
             * lambda read arbitrary bytes as the length. */
            Rcp_Buffer rb = { bodyCopy, (uint32_t)respBodyLen };
            a->onBin(a->binCtx, (const char *)&rb, (uint32_t)respBodyLen);
        }
    }
    free(raw);
    if (errCode) *errCode = 0;
    return resp;
}

EXPORT Rcp_Response *HMS_Rcp_FetchSync(Rcp_Session *session, Rcp_Request *request, uint32_t *errCode)
{
    if (!session || !request) {
        if (errCode) *errCode = 401;
        return NULL;
    }
    RcpFetchArgs args;
    uint32_t err = 0;
    if (!rcp_fetch_args_build(session, request, &args, &err)) {
        if (errCode) *errCode = err;
        return NULL;
    }
    Rcp_Response *resp = rcp_fetch_with_args(&args, &err);
    rcp_fetch_args_free(&args);
    if (errCode) *errCode = err;
    return resp;
}

typedef struct {
    RcpFetchArgs args;
    Rcp_ResponseCallbackObject cb;
} RcpAsyncTask;

static void *rcp_async_thread(void *arg)
{
    RcpAsyncTask *task = (RcpAsyncTask *)arg;
    uint32_t err = 0;
    Rcp_Response *resp = rcp_fetch_with_args(&task->args, &err);
    if (task->cb.responseCallback) {
        task->cb.responseCallback(task->cb.usrCtx, resp, err);
    } else if (resp) {
        rcp_destroy_response_impl(resp);
    }
    rcp_fetch_args_free(&task->args);
    free(task);
    return NULL;
}

EXPORT uint32_t HMS_Rcp_Fetch(Rcp_Session *session, Rcp_Request *request,
    const Rcp_ResponseCallbackObject *responseCallback)
{
    if (!session || !request || !responseCallback) return 401;
    RcpAsyncTask *task = (RcpAsyncTask *)calloc(1, sizeof(*task));
    if (!task) return 1007900001u;
    task->cb = *responseCallback;
    /* Snapshot request state NOW, on the caller's thread: ktor may release the
     * native request/headers/body as soon as HMS_Rcp_Fetch returns. */
    uint32_t err = 0;
    if (!rcp_fetch_args_build(session, request, &task->args, &err)) {
        free(task);
        return err ? err : 1007900003u;
    }
    pthread_t th;
    if (pthread_create(&th, NULL, rcp_async_thread, task) != 0) {
        rcp_fetch_args_free(&task->args);
        free(task);
        return 1007900001u;
    }
    pthread_detach(th);
    return 0;
}

/* ── 13. libdevice_security_mode.z (HMS_DSM_*) ───────────────────────────── */

EXPORT int32_t HMS_DSM_GetDeviceSecurityMode(void)
{
    /* DSM_NORMAL_MODE = 0 */
    return 0;
}

/* ── 14. Assorted OHOS NDK compat (resource values, prefs, udmf, common event,
 *        AV source/demuxer/cenc, DRM, effect filter, system mem, cache dir) ── */

/* 14.1 libohresmgr value APIs ------------------------------------------------ */

typedef struct { int dummy; } ResourceManager_Configuration_Stub;

EXPORT int32_t OH_ResourceManager_GetColor(const void *mgr, uint32_t resId, uint32_t *resultValue)
{
    (void)mgr; (void)resId;
    if (resultValue) *resultValue = 0;
    return 9001002; /* ERROR_CODE_RES_NOT_FOUND_BY_ID */
}

EXPORT int32_t OH_ResourceManager_GetInt(const void *mgr, uint32_t resId, int *resultValue)
{
    (void)mgr; (void)resId;
    if (resultValue) *resultValue = 0;
    return 9001002;
}

EXPORT int32_t OH_ResourceManager_GetFloat(const void *mgr, uint32_t resId, float *resultValue)
{
    (void)mgr; (void)resId;
    if (resultValue) *resultValue = 0.0f;
    return 9001002;
}

EXPORT int32_t OH_ResourceManager_GetString(const void *mgr, uint32_t resId, char **resultValue, ...)
{
    (void)mgr; (void)resId;
    if (resultValue) *resultValue = NULL;
    return 9001002;
}

EXPORT int32_t OH_ResourceManager_GetStringByName(const void *mgr, const char *resName, char **resultValue, ...)
{
    (void)mgr; (void)resName;
    if (resultValue) *resultValue = NULL;
    return 9001004; /* ERROR_CODE_RES_NOT_FOUND_BY_NAME */
}

EXPORT int32_t OH_ResourceManager_GetMedia(const void *mgr, uint32_t resId,
    uint8_t **resultValue, uint64_t *resultLen, uint32_t density)
{
    (void)mgr; (void)resId; (void)density;
    if (resultValue) *resultValue = NULL;
    if (resultLen) *resultLen = 0;
    return 9001002;
}

EXPORT int32_t OH_ResourceManager_GetMediaByName(const void *mgr, const char *resName,
    uint8_t **resultValue, uint64_t *resultLen, uint32_t density)
{
    (void)mgr; (void)resName; (void)density;
    if (resultValue) *resultValue = NULL;
    if (resultLen) *resultLen = 0;
    return 9001004;
}

EXPORT int32_t OH_ResourceManager_GetConfiguration(const void *mgr, void *configuration)
{
    (void)mgr;
    if (!configuration) return 401;
    memset(configuration, 0, sizeof(ResourceManager_Configuration_Stub) > 0 ? 256 : 256);
    return 0;
}

EXPORT int32_t OH_ResourceManager_ReleaseConfiguration(void *configuration)
{
    (void)configuration;
    return 0;
}

/* 14.2 libohpreferences ------------------------------------------------------ */

typedef struct PrefNode {
    char *key;
    char *value;
    struct PrefNode *next;
} PrefNode;

typedef struct OH_Preferences {
    char name[256];
    PrefNode *head;
    struct OH_Preferences *next;
} OH_Preferences;

typedef struct {
    char fileName[128];
    char bundleName[128];
    char dataGroupId[128];
} OH_PreferencesOption;

static OH_Preferences *g_prefs_list = NULL;
static OH_PreferencesOption g_pref_opt_tmpl;
static pthread_mutex_t g_prefs_mu = PTHREAD_MUTEX_INITIALIZER;

EXPORT OH_PreferencesOption *OH_PreferencesOption_Create(void)
{
    OH_PreferencesOption *opt = (OH_PreferencesOption *)calloc(1, sizeof(*opt));
    if (opt) *opt = g_pref_opt_tmpl;
    return opt;
}

EXPORT int OH_PreferencesOption_Destroy(OH_PreferencesOption *option)
{
    free(option);
    return 0;
}

EXPORT int OH_PreferencesOption_SetFileName(OH_PreferencesOption *option, const char *fileName)
{
    if (!option) return 401;
    if (fileName) snprintf(option->fileName, sizeof(option->fileName), "%s", fileName);
    return 0;
}

EXPORT int OH_PreferencesOption_SetBundleName(OH_PreferencesOption *option, const char *bundleName)
{
    if (!option) return 401;
    if (bundleName) snprintf(option->bundleName, sizeof(option->bundleName), "%s", bundleName);
    return 0;
}

EXPORT int OH_PreferencesOption_SetDataGroupId(OH_PreferencesOption *option, const char *dataGroupId)
{
    if (!option) return 401;
    if (dataGroupId) snprintf(option->dataGroupId, sizeof(option->dataGroupId), "%s", dataGroupId);
    return 0;
}

EXPORT OH_Preferences *OH_Preferences_Open(OH_PreferencesOption *option, int *errCode)
{
    if (errCode) *errCode = 0;
    if (!option) {
        if (errCode) *errCode = 401;
        return NULL;
    }
    pthread_mutex_lock(&g_prefs_mu);
    OH_Preferences *p = g_prefs_list;
    while (p) {
        if (strcmp(p->name, option->fileName) == 0) break;
        p = p->next;
    }
    if (!p) {
        p = (OH_Preferences *)calloc(1, sizeof(*p));
        if (p) {
            snprintf(p->name, sizeof(p->name), "%s", option->fileName);
            p->next = g_prefs_list;
            g_prefs_list = p;
        }
    }
    pthread_mutex_unlock(&g_prefs_mu);
    if (!p && errCode) *errCode = 15500012;
    return p;
}

EXPORT int OH_Preferences_Close(OH_Preferences *preference)
{
    (void)preference;
    return 0;
}

EXPORT void OH_Preferences_FreeString(char *string)
{
    free(string);
}

EXPORT int OH_Preferences_GetString(OH_Preferences *preference, const char *key,
    char **value, uint32_t *valueLen)
{
    if (value) *value = NULL;
    if (valueLen) *valueLen = 0;
    if (!preference || !key || !value) return 401;
    pthread_mutex_lock(&g_prefs_mu);
    PrefNode *n = preference->head;
    while (n && strcmp(n->key, key) != 0) n = n->next;
    int ret = 15500013; /* KEY_NOT_FOUND */
    if (n) {
        size_t len = strlen(n->value);
        char *copy = (char *)malloc(len + 1);
        if (copy) {
            memcpy(copy, n->value, len + 1);
            *value = copy;
            if (valueLen) *valueLen = (uint32_t)len;
            ret = 0;
        } else {
            ret = 15500012;
        }
    }
    pthread_mutex_unlock(&g_prefs_mu);
    return ret;
}

EXPORT int OH_Preferences_SetString(OH_Preferences *preference, const char *key, const char *value)
{
    if (!preference || !key || !value) return 401;
    pthread_mutex_lock(&g_prefs_mu);
    PrefNode *n = preference->head;
    while (n && strcmp(n->key, key) != 0) n = n->next;
    if (!n) {
        n = (PrefNode *)calloc(1, sizeof(*n));
        if (!n) { pthread_mutex_unlock(&g_prefs_mu); return 15500012; }
        n->key = strdup(key);
        n->next = preference->head;
        preference->head = n;
    } else {
        free(n->value);
    }
    n->value = strdup(value);
    pthread_mutex_unlock(&g_prefs_mu);
    return 0;
}

EXPORT int OH_Preferences_Delete(OH_Preferences *preference, const char *key)
{
    if (!preference || !key) return 401;
    pthread_mutex_lock(&g_prefs_mu);
    PrefNode **pp = &preference->head;
    while (*pp && strcmp((*pp)->key, key) != 0) pp = &(*pp)->next;
    if (*pp) {
        PrefNode *dead = *pp;
        *pp = dead->next;
        free(dead->key);
        free(dead->value);
        free(dead);
    }
    pthread_mutex_unlock(&g_prefs_mu);
    return 0;
}

/* 14.3 libudmf --------------------------------------------------------------- */

EXPORT void *OH_UdmfData_Create(void)
{
    return calloc(1, 8);
}

EXPORT void OH_UdmfData_Destroy(void *pThis)
{
    free(pThis);
}

EXPORT int OH_UdmfData_AddRecord(void *pThis, void *record)
{
    (void)pThis; (void)record;
    return 0;
}

EXPORT void *OH_UdmfRecord_Create(void)
{
    return calloc(1, 8);
}

EXPORT void OH_UdmfRecord_Destroy(void *pThis)
{
    free(pThis);
}

/* 14.4 libohcommonevent ------------------------------------------------------ */

EXPORT void *OH_CommonEvent_CreateSubscribeInfo(void *events, int32_t num)
{
    (void)events; (void)num;
    return calloc(1, 16);
}

EXPORT void OH_CommonEvent_DestroySubscribeInfo(void *info)
{
    free(info);
}

EXPORT void *OH_CommonEvent_CreateSubscriber(void *info, void *callback)
{
    (void)info; (void)callback;
    return calloc(1, 16);
}

EXPORT void OH_CommonEvent_DestroySubscriber(void *subscriber)
{
    free(subscriber);
}

EXPORT int32_t OH_CommonEvent_Subscribe(void *subscriber)
{
    (void)subscriber;
    return 0;
}

EXPORT int32_t OH_CommonEvent_UnSubscribe(void *subscriber)
{
    (void)subscriber;
    return 0;
}

EXPORT int32_t OH_CommonEvent_GetEventFromRcvData(void *rcvData, void **event)
{
    (void)rcvData;
    if (event) *event = NULL;
    return 0;
}

/* 14.5 libnative_media_avsource / avdemuxer / avcencinfo --------------------- */

EXPORT void *OH_AVSource_CreateWithFD(int32_t fd, int64_t offset, int64_t size)
{
    (void)fd; (void)offset; (void)size;
    return NULL;
}

EXPORT int32_t OH_AVSource_Destroy(void *source)
{
    (void)source;
    return 0;
}

EXPORT void *OH_AVSource_GetSourceFormat(void *source)
{
    (void)source;
    return NULL;
}

EXPORT void *OH_AVSource_GetTrackFormat(void *source, uint32_t trackIndex)
{
    (void)source; (void)trackIndex;
    return NULL;
}

EXPORT void *OH_AVDemuxer_CreateWithSource(void *source)
{
    (void)source;
    return NULL;
}

EXPORT int32_t OH_AVDemuxer_Destroy(void *demuxer)
{
    (void)demuxer;
    return 0;
}

EXPORT int32_t OH_AVDemuxer_SelectTrackByID(void *demuxer, uint32_t trackIndex)
{
    (void)demuxer; (void)trackIndex;
    return 3; /* AV_ERR_INVALID_VAL */
}

EXPORT int32_t OH_AVDemuxer_ReadSampleBuffer(void *demuxer, uint32_t trackIndex, void *sample)
{
    (void)demuxer; (void)trackIndex; (void)sample;
    return 6; /* AV_ERR_UNKNOWN */
}

EXPORT void *OH_AVCencInfo_Create(void)
{
    return calloc(1, 8);
}

EXPORT int32_t OH_AVCencInfo_Destroy(void *cencInfo)
{
    free(cencInfo);
    return 0;
}

EXPORT int32_t OH_AVCencInfo_SetAlgorithm(void *cencInfo, int32_t algo)
{
    (void)cencInfo; (void)algo;
    return 0;
}

EXPORT int32_t OH_AVCencInfo_SetKeyIdAndIv(void *cencInfo, uint8_t *keyId, uint32_t keyIdLen,
    uint8_t *iv, uint32_t ivLen)
{
    (void)cencInfo; (void)keyId; (void)keyIdLen; (void)iv; (void)ivLen;
    return 0;
}

EXPORT int32_t OH_AVCencInfo_SetSubsampleInfo(void *cencInfo, uint32_t encryptedBlockCount,
    uint32_t skippedBlockCount, uint32_t firstEncryptedOffset, uint32_t subsampleCount,
    void *subsamples)
{
    (void)cencInfo; (void)encryptedBlockCount; (void)skippedBlockCount;
    (void)firstEncryptedOffset; (void)subsampleCount; (void)subsamples;
    return 0;
}

EXPORT int32_t OH_AVCencInfo_SetMode(void *cencInfo, int32_t mode)
{
    (void)cencInfo; (void)mode;
    return 0;
}

EXPORT int32_t OH_AVCencInfo_SetAVBuffer(void *cencInfo, void *buffer)
{
    (void)cencInfo; (void)buffer;
    return 0;
}

/* 14.6 DRM (libnative_drm) --------------------------------------------------- */

EXPORT bool OH_MediaKeySystem_IsSupported(const char *name)
{
    (void)name;
    return false;
}

EXPORT int32_t OH_MediaKeySystem_Create(const char *name, void **mediaKeySystem)
{
    (void)name;
    if (mediaKeySystem) *mediaKeySystem = NULL;
    return 24700500 + 9; /* DRM_ERR_UNSUPPORTED */
}

EXPORT int32_t OH_MediaKeySystem_SetConfigurationString(void *mediaKeySystem, const char *key, const char *value)
{
    (void)mediaKeySystem; (void)key; (void)value;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_GetConfigurationString(void *mediaKeySystem, const char *key, char *value, int32_t valueLen)
{
    (void)mediaKeySystem; (void)key; (void)value; (void)valueLen;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_GetMaxContentProtectionLevel(void *mediaKeySystem, uint32_t *level)
{
    (void)mediaKeySystem;
    if (level) *level = 0;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_CreateMediaKeySession(void *mediaKeySystem, void *request, void **session)
{
    (void)mediaKeySystem; (void)request;
    if (session) *session = NULL;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_GenerateKeySystemRequest(void *mediaKeySystem, uint8_t *request,
    int32_t requestLen, int32_t *requestClientId)
{
    (void)mediaKeySystem; (void)request; (void)requestLen; (void)requestClientId;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_ProcessKeySystemResponse(void *mediaKeySystem,
    const uint8_t *response, int32_t responseLen)
{
    (void)mediaKeySystem; (void)response; (void)responseLen;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySystem_Destroy(void *mediaKeySystem)
{
    (void)mediaKeySystem;
    return 0;
}

EXPORT int32_t OH_MediaKeySession_GenerateMediaKeyRequest(void *mediaKeySession, void *request,
    int32_t *requestLen)
{
    (void)mediaKeySession; (void)request;
    if (requestLen) *requestLen = 0;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySession_ProcessMediaKeyResponse(void *mediaKeySession,
    const uint8_t *response, int32_t responseLen, uint8_t *offlineId, int32_t *offlineIdLen)
{
    (void)mediaKeySession; (void)response; (void)responseLen;
    (void)offlineId; (void)offlineIdLen;
    return 24700500 + 9;
}

EXPORT int32_t OH_MediaKeySession_RequireSecureDecoderModule(void *mediaKeySession,
    const char *mimeType, bool *status)
{
    (void)mediaKeySession; (void)mimeType;
    if (status) *status = false;
    return 0;
}

EXPORT int32_t OH_MediaKeySession_Destroy(void *mediaKeySession)
{
    (void)mediaKeySession;
    return 0;
}

/* 14.7 libnative_effect (OH_Filter_*) ---------------------------------------- */

EXPORT int32_t OH_Filter_CreateEffect(void *pixelmap, void **filter)
{
    (void)pixelmap;
    if (filter) *filter = calloc(1, 16);
    return (filter && *filter) ? 0 : 7600901;
}

EXPORT int32_t OH_Filter_Release(void *filter)
{
    free(filter);
    return 0;
}

EXPORT int32_t OH_Filter_Blur(void *filter, float radius)
{
    (void)filter; (void)radius;
    return 0;
}

EXPORT int32_t OH_Filter_GetEffectPixelMap(void *filter, void **pixelmap)
{
    (void)filter;
    if (pixelmap) *pixelmap = NULL;
    return 7600201; /* EFFECT_UNSUPPORTED_OPERATION */
}

/* 14.8 libohhidebug system memory info --------------------------------------- */

typedef struct {
    uint32_t totalMem;
    uint32_t freeMem;
    uint32_t availableMem;
    uint32_t totalSwap;
    uint32_t freeSwap;
} HiDebug_SystemMemInfo;

EXPORT int32_t OH_HiDebug_GetSystemMemInfo(HiDebug_SystemMemInfo *memoryInfo)
{
    if (!memoryInfo) return -1;
    memset(memoryInfo, 0, sizeof(*memoryInfo));
    FILE *f = fopen("/proc/meminfo", "r");
    if (f) {
        char buf[256];
        while (fgets(buf, sizeof(buf), f)) {
            if (strncmp(buf, "MemTotal:", 9) == 0) memoryInfo->totalMem = parse_kb_line(buf);
            else if (strncmp(buf, "MemFree:", 8) == 0) memoryInfo->freeMem = parse_kb_line(buf);
            else if (strncmp(buf, "MemAvailable:", 13) == 0) memoryInfo->availableMem = parse_kb_line(buf);
            else if (strncmp(buf, "SwapTotal:", 10) == 0) memoryInfo->totalSwap = parse_kb_line(buf);
            else if (strncmp(buf, "SwapFree:", 9) == 0) memoryInfo->freeSwap = parse_kb_line(buf);
        }
        fclose(f);
    }
    return 0;
}

/* 14.9 libability_runtime cache dir ------------------------------------------ */

EXPORT int32_t OH_AbilityRuntime_ApplicationContextGetCacheDir(char *buffer, int32_t bufferSize,
    int32_t *writeLength)
{
    if (!buffer || !writeLength || bufferSize <= 0) return 401;
    const char *cacheDir = getenv("HOA_CACHE_DIR");
    if (!cacheDir || !cacheDir[0]) cacheDir = "/data/user/0/app.hackeris.hoa/cache";
    int32_t len = (int32_t)strlen(cacheDir);
    if (bufferSize <= len) return 401;
    memcpy(buffer, cacheDir, (size_t)len + 1);
    *writeLength = len;
    return 0;
}

/* 14.10 libnet_connection OH_NetConn_GetAddrInfo ----------------------------- */

EXPORT int32_t OH_NetConn_GetAddrInfo(char *host, char *serv, struct addrinfo *hint,
    struct addrinfo **res, int32_t netId)
{
    (void)netId;
    if (!host || !res) return 401;
    return getaddrinfo(host, serv, hint, res);
}

/* ── 15. libffrt + musl helpers ------------------------------------------------ */

EXPORT void *ffrt_get_main_queue(void)
{
    /* Delegate to libffrt.z.so so the returned handle is the real queue object
     * that ffrt_queue_submit() recognises (its tasks must run on the Android
     * main thread, which is also the ArkUI/JS thread). */
    void *(*token_fn)(void) = (void *(*)(void))dlsym(RTLD_DEFAULT, "hoa_ffrt_main_queue_token");
    if (token_fn) {
        void *q = token_fn();
        if (q) return q;
    }
    static int main_queue_token = 1;
    return &main_queue_token;
}

EXPORT int issetugid(void)
{
    /* Process is never running setuid/setgid on Android. */
    return 0;
}
