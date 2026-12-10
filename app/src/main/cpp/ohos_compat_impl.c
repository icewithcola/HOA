/*
 * ohos_compat_impl.c — Real Android-backed implementations for OHOS NDK APIs
 * in libohos_compat.so.
 *
 * Covers:
 *   - libqos:             setpriority()-based thread QoS
 *   - libhitrace_ndk.z:   Android ATrace (Systrace/Perfetto)
 *   - libohhidebug:       /proc/self/statm & smaps_rollup memory info
 *   - libohfileuri:       file:// URI <-> local path conversion
 *   - libability_runtime: bundleName lookup from HAP module.json
 *   - libnative_vsync:    Android AChoreographer-backed VSync callbacks
 */
#include <android/choreographer.h>
#include <android/log.h>
#include <android/looper.h>
#include <android/trace.h>
#include <dirent.h>
#include <errno.h>
#include <jni.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#define EXPORT __attribute__((visibility("default")))

/* ── 1. libqos ──────────────────────────────────────────────────────────── */

typedef enum {
    QOS_BACKGROUND = 0,
    QOS_UTILITY = 1,
    QOS_DEFAULT = 2,
    QOS_USER_INITIATED = 3,
    QOS_DEADLINE_REQUEST = 4,
    QOS_USER_INTERACTIVE = 5,
} QoS_Level;

static int qos_to_nice(QoS_Level level) {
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

EXPORT int OH_QoS_SetThreadQoS(QoS_Level level) {
    if (level < QOS_BACKGROUND || level > QOS_USER_INTERACTIVE) {
        return -1;
    }
    /* Ignore EACCES when lowering nice value without CAP_SYS_NICE. */
    if (setpriority(PRIO_PROCESS, 0, qos_to_nice(level)) != 0 && errno != EACCES) {
        return -1;
    }
    return 0;
}

EXPORT int OH_QoS_ResetThreadQoS(void) {
    setpriority(PRIO_PROCESS, 0, 0);
    return 0;
}

EXPORT int OH_QoS_GetThreadQoS(QoS_Level *level) {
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

EXPORT void OH_HiTrace_StartTrace(const char *name) {
    if (name) ATrace_beginSection(name);
}

EXPORT void OH_HiTrace_FinishTrace(void) {
    ATrace_endSection();
}

EXPORT void OH_HiTrace_StartAsyncTrace(const char *name, int32_t taskId) {
    if (name) ATrace_beginAsyncSection(name, taskId);
}

EXPORT void OH_HiTrace_FinishAsyncTrace(const char *name, int32_t taskId) {
    if (name) ATrace_endAsyncSection(name, taskId);
}

EXPORT void OH_HiTrace_CountTrace(const char *name, int64_t count) {
    if (name) ATrace_setCounter(name, count);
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

static uint32_t parse_kb_line(const char *line) {
    const char *p = strchr(line, ':');
    if (!p) return 0;
    return (uint32_t)strtoull(p + 1, NULL, 10);
}

EXPORT int OH_HiDebug_GetAppNativeMemInfo(HiDebug_NativeMemInfo *memoryInfo) {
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

EXPORT int OH_FileUri_GetUriFromPath(const char *path, unsigned int length, char **result) {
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

EXPORT int OH_FileUri_GetPathFromUri(const char *uri, unsigned int length, char **result) {
    if (!uri || !result) return 401;
    size_t len = length ? (size_t)length : strlen(uri);
    const char *prefix = "file://";
    size_t plen = strlen(prefix);
    const char *start = uri;
    size_t out_len = len;
    if (len >= plen && strncmp(uri, prefix, plen) == 0) {
        start = uri + plen;
        out_len = len - plen;
        /* Strip optional authority before first '/' (e.g. file://com.pkg/data/...) */
        if (out_len > 0 && start[0] != '/') {
            const char *slash = memchr(start, '/', out_len);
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

EXPORT bool OH_FileUri_IsValidUri(const char *uri, unsigned int length) {
    if (!uri) return false;
    size_t len = length ? (size_t)length : strlen(uri);
    return len >= 7 && strncmp(uri, "file://", 7) == 0;
}

/* ── 5. libability_runtime ──────────────────────────────────────────────── */

static char g_cached_bundle[256] = {0};
static pthread_once_t g_bundle_once = PTHREAD_ONCE_INIT;

static void detect_bundle_name(void) {
    const char *base = "/data/user/0/app.hackeris.hoa/files/hap";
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
    char *buffer, int32_t bufferSize, int32_t *writeLength) {
    if (!buffer || !writeLength || bufferSize <= 0) return 401;
    pthread_once(&g_bundle_once, detect_bundle_name);
    if (!g_cached_bundle[0]) {
        return 16000011; /* ABILITY_RUNTIME_ERROR_CODE_CONTEXT_NOT_EXIST */
    }
    int32_t len = (int32_t)strlen(g_cached_bundle);
    if (bufferSize <= len) return 401;
    memcpy(buffer, g_cached_bundle, (size_t)len + 1);
    *writeLength = len;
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
    long long last_ts;
    long long period_ns;
};

static pthread_mutex_t g_vsync_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_vsync_cond = PTHREAD_COND_INITIALIZER;
static bool g_vsync_started = false;
static ALooper *g_vsync_looper = NULL;
static AChoreographer *g_choreographer = NULL;

struct vsync_post_item {
    struct OH_NativeVSync *vsync;
    struct vsync_post_item *next;
};
static struct vsync_post_item *g_post_head = NULL;
static int g_wake_fds[2] = {-1, -1};

static void on_choreographer_frame(int64_t frame_time_ns, void *user_data) {
    struct OH_NativeVSync *v = (struct OH_NativeVSync *)user_data;
    if (!v) return;

    pthread_mutex_lock(&v->mu);
    if (v->destroyed) {
        pthread_mutex_unlock(&v->mu);
        free(v);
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

    struct vsync_cb_node *multi = v->multi_head;
    v->multi_head = NULL;
    pthread_mutex_unlock(&v->mu);

    if (single) {
        single((long long)frame_time_ns, single_data);
    }
    while (multi) {
        struct vsync_cb_node *next = multi->next;
        if (multi->cb) {
            multi->cb((long long)frame_time_ns, multi->data);
        }
        free(multi);
        multi = next;
    }
}

static int on_wake_pipe(int fd, int events, void *data) {
    (void)events;
    (void)data;
    char buf[64];
    while (read(fd, buf, sizeof(buf)) > 0) {}

    pthread_mutex_lock(&g_vsync_mu);
    struct vsync_post_item *list = g_post_head;
    g_post_head = NULL;
    pthread_mutex_unlock(&g_vsync_mu);

    while (list) {
        struct vsync_post_item *next = list->next;
        if (g_choreographer && list->vsync) {
            AChoreographer_postFrameCallback64(
                g_choreographer, on_choreographer_frame, list->vsync);
        }
        free(list);
        list = next;
    }
    return 1;
}

static void *vsync_looper_thread(void *arg) {
    (void)arg;
    ALooper *looper = ALooper_prepare(ALOOPER_PREPARE_ALLOW_NON_CALLBACKS);
    AChoreographer *ch = AChoreographer_getInstance();
    if (looper && g_wake_fds[0] >= 0) {
        ALooper_addFd(looper, g_wake_fds[0], ALOOPER_POLL_CALLBACK,
                      ALOOPER_EVENT_INPUT, on_wake_pipe, NULL);
    }

    pthread_mutex_lock(&g_vsync_mu);
    g_vsync_looper = looper;
    g_choreographer = ch;
    pthread_cond_broadcast(&g_vsync_cond);
    pthread_mutex_unlock(&g_vsync_mu);

    while (1) {
        ALooper_pollOnce(-1, NULL, NULL, NULL);
    }
    return NULL;
}

static void ensure_vsync_thread(void) {
    pthread_mutex_lock(&g_vsync_mu);
    if (!g_vsync_started) {
        g_vsync_started = true;
        if (pipe(g_wake_fds) == 0) {
            pthread_t tid;
            pthread_create(&tid, NULL, vsync_looper_thread, NULL);
            pthread_detach(tid);
        }
    }
    while (!g_choreographer && g_vsync_started) {
        pthread_cond_wait(&g_vsync_cond, &g_vsync_mu);
    }
    pthread_mutex_unlock(&g_vsync_mu);
}

static void schedule_vsync(struct OH_NativeVSync *v) {
    ensure_vsync_thread();
    struct vsync_post_item *item = (struct vsync_post_item *)malloc(sizeof(*item));
    if (!item) return;
    item->vsync = v;

    pthread_mutex_lock(&g_vsync_mu);
    item->next = g_post_head;
    g_post_head = item;
    pthread_mutex_unlock(&g_vsync_mu);

    if (g_wake_fds[1] >= 0) {
        char c = 1;
        write(g_wake_fds[1], &c, 1);
    }
}

EXPORT OH_NativeVSync *OH_NativeVSync_Create(const char *name, unsigned int length) {
    (void)name;
    (void)length;
    struct OH_NativeVSync *v = (struct OH_NativeVSync *)calloc(1, sizeof(*v));
    if (!v) return NULL;
    pthread_mutex_init(&v->mu, NULL);
    v->period_ns = 16666666LL;
    return v;
}

EXPORT OH_NativeVSync *OH_NativeVSync_Create_ForAssociatedWindow(
    uint64_t windowID, const char *name, unsigned int length) {
    (void)windowID;
    return OH_NativeVSync_Create(name, length);
}

EXPORT void OH_NativeVSync_Destroy(OH_NativeVSync *nativeVsync) {
    if (!nativeVsync) return;
    pthread_mutex_lock(&nativeVsync->mu);
    bool pending = nativeVsync->pending;
    nativeVsync->destroyed = true;
    nativeVsync->single_cb = NULL;
    while (nativeVsync->multi_head) {
        struct vsync_cb_node *next = nativeVsync->multi_head->next;
        free(nativeVsync->multi_head);
        nativeVsync->multi_head = next;
    }
    pthread_mutex_unlock(&nativeVsync->mu);
    if (!pending) {
        pthread_mutex_destroy(&nativeVsync->mu);
        free(nativeVsync);
    }
}

EXPORT int OH_NativeVSync_RequestFrame(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data) {
    if (!nativeVsync || !callback) return 40001000;
    pthread_mutex_lock(&nativeVsync->mu);
    nativeVsync->single_cb = callback;
    nativeVsync->single_data = data;
    bool need_post = !nativeVsync->pending;
    nativeVsync->pending = true;
    pthread_mutex_unlock(&nativeVsync->mu);
    if (need_post) schedule_vsync(nativeVsync);
    return 0;
}

EXPORT int OH_NativeVSync_RequestFrameWithMultiCallback(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data) {
    if (!nativeVsync || !callback) return 40001000;
    struct vsync_cb_node *node = (struct vsync_cb_node *)malloc(sizeof(*node));
    if (!node) return 40001000;
    node->cb = callback;
    node->data = data;

    pthread_mutex_lock(&nativeVsync->mu);
    node->next = nativeVsync->multi_head;
    nativeVsync->multi_head = node;
    bool need_post = !nativeVsync->pending;
    nativeVsync->pending = true;
    pthread_mutex_unlock(&nativeVsync->mu);
    if (need_post) schedule_vsync(nativeVsync);
    return 0;
}

EXPORT int OH_NativeVSync_GetPeriod(OH_NativeVSync *nativeVsync, long long *period) {
    if (!nativeVsync || !period) return 40001000;
    pthread_mutex_lock(&nativeVsync->mu);
    *period = nativeVsync->period_ns;
    pthread_mutex_unlock(&nativeVsync->mu);
    return 0;
}

EXPORT int OH_NativeVSync_DVSyncSwitch(OH_NativeVSync *nativeVsync, bool enable) {
    (void)nativeVsync;
    (void)enable;
    return 0;
}

EXPORT int OH_NativeVSync_SetExpectedFrameRateRange(
    OH_NativeVSync *nativeVsync, OH_NativeVSync_ExpectedRateRange *range) {
    (void)nativeVsync;
    (void)range;
    return 0;
}

/* ── 7. libimage_source (OH_DecodingOptions_*) ──────────────────────────── */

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

EXPORT int32_t OH_DecodingOptions_Create(OH_DecodingOptions **options) {
    if (!options) return 401;
    OH_DecodingOptions *opt = (OH_DecodingOptions *)calloc(1, sizeof(OH_DecodingOptions));
    if (!opt) return 62980104;
    *options = opt;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_Release(OH_DecodingOptions *options) {
    if (!options) return 401;
    free(options);
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetPixelFormat(OH_DecodingOptions *options, int32_t *pixelFormat) {
    if (!options || !pixelFormat) return 401;
    *pixelFormat = options->pixelFormat;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetPixelFormat(OH_DecodingOptions *options, int32_t pixelFormat) {
    if (!options) return 401;
    options->pixelFormat = pixelFormat;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetCropAndScaleStrategy(OH_DecodingOptions *options, int32_t *strategy) {
    if (!options || !strategy) return 401;
    *strategy = options->cropAndScaleStrategy;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetCropAndScaleStrategy(OH_DecodingOptions *options, int32_t strategy) {
    if (!options) return 401;
    options->cropAndScaleStrategy = strategy;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetIndex(OH_DecodingOptions *options, uint32_t *index) {
    if (!options || !index) return 401;
    *index = options->index;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetIndex(OH_DecodingOptions *options, uint32_t index) {
    if (!options) return 401;
    options->index = index;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetRotate(OH_DecodingOptions *options, float *rotate) {
    if (!options || !rotate) return 401;
    *rotate = options->rotate;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetRotate(OH_DecodingOptions *options, float rotate) {
    if (!options) return 401;
    options->rotate = rotate;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredSize(OH_DecodingOptions *options, Image_Size *desiredSize) {
    if (!options || !desiredSize) return 401;
    *desiredSize = options->desiredSize;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredSize(OH_DecodingOptions *options, Image_Size *desiredSize) {
    if (!options || !desiredSize) return 401;
    options->desiredSize = *desiredSize;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredRegion(OH_DecodingOptions *options, Image_Region *desiredRegion) {
    if (!options || !desiredRegion) return 401;
    *desiredRegion = options->desiredRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredRegion(OH_DecodingOptions *options, Image_Region *desiredRegion) {
    if (!options || !desiredRegion) return 401;
    options->desiredRegion = *desiredRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredDynamicRange(OH_DecodingOptions *options, int32_t *desiredDynamicRange) {
    if (!options || !desiredDynamicRange) return 401;
    *desiredDynamicRange = options->desiredDynamicRange;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredDynamicRange(OH_DecodingOptions *options, int32_t desiredDynamicRange) {
    if (!options) return 401;
    options->desiredDynamicRange = desiredDynamicRange;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetCropRegion(OH_DecodingOptions *options, Image_Region *cropRegion) {
    if (!options || !cropRegion) return 401;
    *cropRegion = options->cropRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetCropRegion(OH_DecodingOptions *options, Image_Region *cropRegion) {
    if (!options || !cropRegion) return 401;
    options->cropRegion = *cropRegion;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_GetDesiredColorSpace(OH_DecodingOptions *options, int32_t *colorSpace) {
    if (!options || !colorSpace) return 401;
    *colorSpace = options->desiredColorSpace;
    return 0;
}

EXPORT int32_t OH_DecodingOptions_SetDesiredColorSpace(OH_DecodingOptions *options, int32_t colorSpace) {
    if (!options) return 401;
    options->desiredColorSpace = colorSpace;
    return 0;
}

/* ── 8. libnative_window_manager (KeepScreenOn via JNI) ─────────────────── */

static JavaVM *g_compat_jvm = NULL;
static jclass g_activity_cls = NULL;
static jmethodID g_keep_screen_mid = NULL;

EXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved) {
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

EXPORT int32_t OH_WindowManager_SetWindowKeepScreenOn(int32_t windowId, bool isKeepScreenOn) {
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

/* ── 9. libimage_packer_ndk.z API-11 MDK (OH_ImagePacker_*) ─────────────── */

#define HOA_IMAGE_RESULT_SUCCESS 0
#define HOA_IMAGE_RESULT_BAD_PARAMETER (-1)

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
    if (res) {
        *res = NULL;
    }
    return HOA_IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT ImagePacker_Native *OH_ImagePacker_InitNative(void *env, void *packer)
{
    (void)env;
    (void)packer;
    return NULL;
}

EXPORT int32_t OH_ImagePacker_PackToData(ImagePacker_Native *native, void *source,
    ImagePacker_Opts *opts, uint8_t *outData, size_t *size)
{
    (void)native;
    (void)source;
    (void)opts;
    (void)outData;
    if (size) {
        *size = 0;
    }
    return HOA_IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT int32_t OH_ImagePacker_PackToFile(ImagePacker_Native *native, void *source,
    ImagePacker_Opts *opts, int fd)
{
    (void)native;
    (void)source;
    (void)opts;
    (void)fd;
    return HOA_IMAGE_RESULT_BAD_PARAMETER;
}

EXPORT int32_t OH_ImagePacker_Release(ImagePacker_Native *native)
{
    (void)native;
    return HOA_IMAGE_RESULT_SUCCESS;
}

/* ── 10. OH_ImageSourceInfo_* ───────────────────────────────────────────── */

typedef struct OH_ImageSource_Info {
    uint32_t width;
    uint32_t height;
    bool isHdr;
} OH_ImageSource_Info;

EXPORT int32_t OH_ImageSourceInfo_Create(OH_ImageSource_Info **info)
{
    if (!info) {
        return 401;
    }
    OH_ImageSource_Info *created = (OH_ImageSource_Info *)calloc(1, sizeof(*created));
    if (!created) {
        return 62980104;
    }
    *info = created;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetWidth(OH_ImageSource_Info *info, uint32_t *width)
{
    if (!info || !width) {
        return 401;
    }
    *width = info->width;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetHeight(OH_ImageSource_Info *info, uint32_t *height)
{
    if (!info || !height) {
        return 401;
    }
    *height = info->height;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_GetDynamicRange(OH_ImageSource_Info *info, bool *isHdr)
{
    if (!info || !isHdr) {
        return 401;
    }
    *isHdr = info->isHdr;
    return 0;
}

EXPORT int32_t OH_ImageSourceInfo_Release(OH_ImageSource_Info *info)
{
    if (!info) {
        return 401;
    }
    free(info);
    return 0;
}

/* ── 11. OH_DisplaySoloist_* backed by OH_NativeVSync_* ─────────────────── */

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
    DisplaySoloist_ExpectedRateRange range;
};

static void soloist_on_vsync(long long timestamp, void *data)
{
    struct OH_DisplaySoloist *soloist = (struct OH_DisplaySoloist *)data;
    OH_DisplaySoloist_FrameCallback cb = NULL;
    void *user = NULL;
    bool again = false;

    if (!soloist) {
        return;
    }
    pthread_mutex_lock(&soloist->mu);
    if (soloist->running && soloist->cb) {
        cb = soloist->cb;
        user = soloist->data;
        again = true;
    }
    pthread_mutex_unlock(&soloist->mu);

    if (cb) {
        cb(timestamp, timestamp + 16666667LL, user);
    }
    if (again) {
        pthread_mutex_lock(&soloist->mu);
        again = soloist->running && soloist->vsync != NULL;
        pthread_mutex_unlock(&soloist->mu);
        if (again) {
            OH_NativeVSync_RequestFrame(soloist->vsync, soloist_on_vsync, soloist);
        }
    }
}

EXPORT OH_DisplaySoloist *OH_DisplaySoloist_Create(bool useExclusiveThread)
{
    (void)useExclusiveThread;
    struct OH_DisplaySoloist *soloist = (struct OH_DisplaySoloist *)calloc(1, sizeof(*soloist));
    if (!soloist) {
        return NULL;
    }
    pthread_mutex_init(&soloist->mu, NULL);
    soloist->vsync = OH_NativeVSync_Create("displaySoloist", 14);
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
    if (!displaySoloist) {
        return -1;
    }
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->running = false;
    displaySoloist->cb = NULL;
    OH_NativeVSync *vsync = displaySoloist->vsync;
    displaySoloist->vsync = NULL;
    pthread_mutex_unlock(&displaySoloist->mu);
    if (vsync) {
        OH_NativeVSync_Destroy(vsync);
    }
    pthread_mutex_destroy(&displaySoloist->mu);
    free(displaySoloist);
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_Start(OH_DisplaySoloist *displaySoloist,
    OH_DisplaySoloist_FrameCallback callback, void *data)
{
    if (!displaySoloist || !callback || !displaySoloist->vsync) {
        return -1;
    }
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->cb = callback;
    displaySoloist->data = data;
    bool need_post = !displaySoloist->running;
    displaySoloist->running = true;
    pthread_mutex_unlock(&displaySoloist->mu);
    if (need_post) {
        return OH_NativeVSync_RequestFrame(displaySoloist->vsync, soloist_on_vsync, displaySoloist);
    }
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_Stop(OH_DisplaySoloist *displaySoloist)
{
    if (!displaySoloist) {
        return -1;
    }
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->running = false;
    pthread_mutex_unlock(&displaySoloist->mu);
    return 0;
}

EXPORT int32_t OH_DisplaySoloist_SetExpectedFrameRateRange(OH_DisplaySoloist *displaySoloist,
    DisplaySoloist_ExpectedRateRange *range)
{
    if (!displaySoloist || !range) {
        return -1;
    }
    pthread_mutex_lock(&displaySoloist->mu);
    displaySoloist->range = *range;
    pthread_mutex_unlock(&displaySoloist->mu);
    return 0;
}
