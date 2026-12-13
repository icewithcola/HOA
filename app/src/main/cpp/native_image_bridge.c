/*
 * native_image_bridge.c -- OHOS libnative_image.so C NDK + JNI bridge for Android.
 *
 * Backed by android.graphics.SurfaceTexture + NDK ASurfaceTexture (libandroid.so)
 * when JNI is bound, with a full producer/consumer buffer queue fallback otherwise.
 * Matches OHOS graphic_2d/interfaces/inner_api/surface/native_image.h.
 *
 * Key optimizations & correctness fixes:
 *  - Distinguishes OH_NativeImage_GetTransformMatrix (V1, no leading Y-flip) vs
 *    OH_NativeImage_GetTransformMatrixV2 / GetBufferMatrix (V2, OpenGL column-major
 *    with leading Y-flip matching Android ASurfaceTexture_getTransformMatrix).
 *  - Caches timestamp and transform matrices in UpdateSurfaceImage so GetTimestamp /
 *    GetTransformMatrix* avoid redundant ASurfaceTexture mutex/JNI roundtrips.
 *  - Tracks GL attachment state in AttachContext/DetachContext to avoid redundant
 *    re-attaches and cleanly detach-before-reattach when switching texture IDs.
 *  - Uses thread-persistent daemon JNI attachment (pthread_key_t destructor) and
 *    lock-free atomic JavaVM access to eliminate per-call Attach/Detach overhead.
 *  - Lazily enables SurfaceTexture OnFrameAvailableListener only when registered.
 *  - Implements AcquireNativeWindowBuffer / AcquireLatestNativeWindowBuffer /
 *    ReleaseNativeWindowBuffer (with fenceFd closing), single-buffer mode,
 *    ReleaseTextImage, GetColorSpace, IsReleased, and Release.
 */

#define _POSIX_C_SOURCE 200809L

#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifdef __ANDROID__
#include <android/log.h>
#include <android/native_window.h>
#include <android/surface_texture.h>
#include <android/surface_texture_jni.h>
#include <dlfcn.h>
#include <jni.h>
#define LOG_TAG "HOA.NativeImage"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) ((void)0)
typedef struct ASurfaceTexture ASurfaceTexture;
typedef void *jobject;
#endif

#include "native_window_internal.h"

#define HOA_SURFACE_ERROR_OK            0
#define HOA_SURFACE_ERROR_ERROR         50002000
#define HOA_GL_TEXTURE_EXTERNAL_OES     0x8D65U

#define HOA_MAX_ACTIVE_IMAGES 256
#define HOA_IMAGE_QUEUE_CAP   8

typedef void (*OH_OnFrameAvailable)(void *context);

typedef struct OH_OnFrameAvailableListener {
    void *context;
    OH_OnFrameAvailable onFrameAvailable;
} OH_OnFrameAvailableListener;

typedef struct {
    OHNativeWindowBuffer *buffer;
    int64_t timestamp;
    int32_t transform;
} HoaQueuedFrame;

struct OH_NativeImage {
    pthread_mutex_t lock;
    uint32_t texture_id;
    uint32_t texture_target;
    uint64_t surface_id;
    jobject java_holder;
    ASurfaceTexture *surface_texture;
    ANativeWindow *anw;
    OHNativeWindow *native_window;

    OH_OnFrameAvailableListener listener;
    bool has_listener;
    bool attached_to_gl;
    void *attached_egl_context;
    bool single_buffer_mode;
    bool drop_buffer_mode;
    bool is_released;

    uint64_t default_usage;
    int32_t default_width;
    int32_t default_height;
    int32_t color_space;

    int64_t timestamp;
    float transform_matrix_v2[16]; /* OpenGL column-major with leading Y-flip (Android ST native) */
    float transform_matrix_v1[16]; /* OHOS V1 column-major without leading Y-flip */

    /* Consumer buffer queue for AcquireNativeWindowBuffer / headless mode */
    HoaQueuedFrame queue[HOA_IMAGE_QUEUE_CAP];
    int32_t queue_head;
    int32_t queue_count;
};

/* -------------------------------------------------------------------------
 * ASurfaceTexture platform abstraction (direct NDK on Android, mockable on host)
 * ------------------------------------------------------------------------- */

#ifdef __ANDROID__
typedef void *(*pfn_egl_get_current_context)(void);
static pthread_once_t g_egl_once = PTHREAD_ONCE_INIT;
static pfn_egl_get_current_context g_egl_get_current_context = NULL;

static void init_egl_syms_once(void)
{
    void *h = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
    if (!h) {
        h = RTLD_DEFAULT;
    }
    g_egl_get_current_context = (pfn_egl_get_current_context)dlsym(h, "eglGetCurrentContext");
}

static inline void *get_current_egl_context(void)
{
    pthread_once(&g_egl_once, init_egl_syms_once);
    return g_egl_get_current_context ? g_egl_get_current_context() : NULL;
}

static inline void st_release(ASurfaceTexture *st) { ASurfaceTexture_release(st); }
static inline ANativeWindow *st_acquire_anw(ASurfaceTexture *st)
{
    return ASurfaceTexture_acquireANativeWindow(st);
}
static inline int st_attach(ASurfaceTexture *st, uint32_t tex)
{
    return ASurfaceTexture_attachToGLContext(st, tex);
}
static inline int st_detach(ASurfaceTexture *st)
{
    return ASurfaceTexture_detachFromGLContext(st);
}
static inline int st_update_tex_image(ASurfaceTexture *st)
{
    return ASurfaceTexture_updateTexImage(st);
}
static inline int64_t st_get_timestamp(ASurfaceTexture *st)
{
    return ASurfaceTexture_getTimestamp(st);
}
static inline void st_get_transform_matrix(ASurfaceTexture *st, float mtx[16])
{
    ASurfaceTexture_getTransformMatrix(st, mtx);
}
#else
typedef struct HoaSurfaceTextureOps {
    void (*release)(ASurfaceTexture *st);
    ANativeWindow *(*acquireANativeWindow)(ASurfaceTexture *st);
    int (*attachToGLContext)(ASurfaceTexture *st, uint32_t texName);
    int (*detachFromGLContext)(ASurfaceTexture *st);
    int (*updateTexImage)(ASurfaceTexture *st);
    int64_t (*getTimestamp)(ASurfaceTexture *st);
    void (*getTransformMatrix)(ASurfaceTexture *st, float mtx[16]);
    void *(*getCurrentEGLContext)(void);
} HoaSurfaceTextureOps;

static HoaSurfaceTextureOps g_st_ops = {0};

static inline void *get_current_egl_context(void)
{
    return g_st_ops.getCurrentEGLContext ? g_st_ops.getCurrentEGLContext() : NULL;
}

void hoa_native_image_set_st_ops(const HoaSurfaceTextureOps *ops)
{
    if (ops != NULL) {
        g_st_ops = *ops;
    } else {
        memset(&g_st_ops, 0, sizeof(g_st_ops));
    }
}

void hoa_native_image_attach_mock_st(
    struct OH_NativeImage *image, ASurfaceTexture *st, bool initially_attached)
{
    if (image == NULL) {
        return;
    }
    pthread_mutex_lock(&image->lock);
    image->surface_texture = st;
    image->attached_to_gl = initially_attached;
    pthread_mutex_unlock(&image->lock);
}

static inline void st_release(ASurfaceTexture *st) { if (g_st_ops.release) g_st_ops.release(st); }
static inline int st_attach(ASurfaceTexture *st, uint32_t tex)
{
    return g_st_ops.attachToGLContext ? g_st_ops.attachToGLContext(st, tex) : 0;
}
static inline int st_detach(ASurfaceTexture *st)
{
    return g_st_ops.detachFromGLContext ? g_st_ops.detachFromGLContext(st) : 0;
}
static inline int st_update_tex_image(ASurfaceTexture *st)
{
    return g_st_ops.updateTexImage ? g_st_ops.updateTexImage(st) : 0;
}
static inline int64_t st_get_timestamp(ASurfaceTexture *st)
{
    return g_st_ops.getTimestamp ? g_st_ops.getTimestamp(st) : 0;
}
static inline void st_get_transform_matrix(ASurfaceTexture *st, float mtx[16])
{
    if (g_st_ops.getTransformMatrix) {
        g_st_ops.getTransformMatrix(st, mtx);
    } else {
        hoa_matrix4_flip_v(mtx);
    }
}
#endif

/* -------------------------------------------------------------------------
 * Active OH_NativeImage registry to prevent UAF on async frame callbacks
 * ------------------------------------------------------------------------- */

static pthread_mutex_t g_active_lock = PTHREAD_MUTEX_INITIALIZER;
static struct OH_NativeImage *g_active_images[HOA_MAX_ACTIVE_IMAGES];

static void register_active_image(struct OH_NativeImage *img)
{
    pthread_mutex_lock(&g_active_lock);
    for (int i = 0; i < HOA_MAX_ACTIVE_IMAGES; i++) {
        if (g_active_images[i] == NULL) {
            g_active_images[i] = img;
            break;
        }
    }
    pthread_mutex_unlock(&g_active_lock);
}

static void unregister_active_image(struct OH_NativeImage *img)
{
    pthread_mutex_lock(&g_active_lock);
    for (int i = 0; i < HOA_MAX_ACTIVE_IMAGES; i++) {
        if (g_active_images[i] == img) {
            g_active_images[i] = NULL;
            break;
        }
    }
    pthread_mutex_unlock(&g_active_lock);
}

static bool is_active_image_locked(struct OH_NativeImage *img)
{
    if (img == NULL) {
        return false;
    }
    for (int i = 0; i < HOA_MAX_ACTIVE_IMAGES; i++) {
        if (g_active_images[i] == img) {
            return true;
        }
    }
    return false;
}

/* -------------------------------------------------------------------------
 * Android JNI bridge (thread-persistent daemon attach, zero lock on hot path)
 * ------------------------------------------------------------------------- */

#ifdef __ANDROID__
static _Atomic(JavaVM *) g_jvm;
static pthread_mutex_t g_jni_lock = PTHREAD_MUTEX_INITIALIZER;
static jclass g_holder_cls = NULL;
static jmethodID g_holder_ctor = NULL;
static jfieldID g_holder_st_fid = NULL;
static jmethodID g_holder_set_size_mid = NULL;
static jmethodID g_holder_set_listener_mid = NULL;
static jmethodID g_holder_release_mid = NULL;

static pthread_once_t g_detach_key_once = PTHREAD_ONCE_INIT;
static pthread_key_t g_jni_detach_key;

static void jni_thread_detach_destructor(void *value)
{
    JavaVM *vm = (JavaVM *)value;
    if (vm != NULL) {
        JNIEnv *env = NULL;
        if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) == JNI_OK) {
            (*vm)->DetachCurrentThread(vm);
        }
    }
}

static void create_detach_key_once(void)
{
    pthread_key_create(&g_jni_detach_key, jni_thread_detach_destructor);
}

/* Thread-persistent daemon JNIEnv lookup: avoids Attach/Detach per call on GL threads. */
static JNIEnv *acquire_env(void)
{
    JavaVM *vm = atomic_load_explicit(&g_jvm, memory_order_acquire);
    if (vm == NULL) {
        return NULL;
    }
    JNIEnv *env = NULL;
    jint res = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_OK) {
        return env;
    }
    if (res == JNI_EDETACHED) {
        pthread_once(&g_detach_key_once, create_detach_key_once);
        if ((*vm)->AttachCurrentThreadAsDaemon(vm, &env, NULL) != JNI_OK) {
            return NULL;
        }
        pthread_setspecific(g_jni_detach_key, vm);
        return env;
    }
    return NULL;
}

static void JNICALL native_on_frame_available(JNIEnv *env, jclass clazz, jlong native_ptr)
{
    (void)env;
    (void)clazz;
    struct OH_NativeImage *img = (struct OH_NativeImage *)(uintptr_t)native_ptr;
    OH_OnFrameAvailable cb = NULL;
    void *ctx = NULL;

    pthread_mutex_lock(&g_active_lock);
    if (is_active_image_locked(img)) {
        pthread_mutex_lock(&img->lock);
        if (img->has_listener && img->listener.onFrameAvailable != NULL) {
            cb = img->listener.onFrameAvailable;
            ctx = img->listener.context;
        }
        pthread_mutex_unlock(&img->lock);
    }
    pthread_mutex_unlock(&g_active_lock);

    if (cb != NULL) {
        cb(ctx);
    }
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    JNIEnv *env = NULL;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        return JNI_ERR;
    }

    jclass local_cls = (*env)->FindClass(env, "app/hackeris/hoa/graphics/HoaSurfaceTextureHolder");
    if (local_cls == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        LOGW("HoaSurfaceTextureHolder class not found; using fallback mode");
        atomic_store_explicit(&g_jvm, vm, memory_order_release);
        return JNI_VERSION_1_6;
    }

    static const JNINativeMethod methods[] = {
        { "nativeOnFrameAvailable", "(J)V", (void *)native_on_frame_available },
    };
    if ((*env)->RegisterNatives(env, local_cls, methods, 1) < 0) {
        LOGE("RegisterNatives failed for HoaSurfaceTextureHolder");
        (*env)->DeleteLocalRef(env, local_cls);
        return JNI_ERR;
    }

    jclass global_cls = (jclass)(*env)->NewGlobalRef(env, local_cls);
    (*env)->DeleteLocalRef(env, local_cls);

    jmethodID ctor = (*env)->GetMethodID(env, global_cls, "<init>", "(IJJZ)V");
    jfieldID st_fid = (*env)->GetFieldID(env, global_cls, "surfaceTexture", "Landroid/graphics/SurfaceTexture;");
    jmethodID set_size_mid = (*env)->GetMethodID(env, global_cls, "setDefaultBufferSize", "(II)V");
    jmethodID set_listener_mid = (*env)->GetMethodID(env, global_cls, "setFrameAvailableListenerEnabled", "(Z)V");
    jmethodID release_mid = (*env)->GetMethodID(env, global_cls, "release", "()V");

    if (!ctor || !st_fid || !set_size_mid || !set_listener_mid || !release_mid) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        LOGE("Failed to resolve HoaSurfaceTextureHolder methods/fields");
        (*env)->DeleteGlobalRef(env, global_cls);
        return JNI_ERR;
    }

    pthread_mutex_lock(&g_jni_lock);
    g_holder_cls = global_cls;
    g_holder_ctor = ctor;
    g_holder_st_fid = st_fid;
    g_holder_set_size_mid = set_size_mid;
    g_holder_set_listener_mid = set_listener_mid;
    g_holder_release_mid = release_mid;
    pthread_mutex_unlock(&g_jni_lock);
    atomic_store_explicit(&g_jvm, vm, memory_order_release);

    LOGD("JNI_OnLoad initialized HoaSurfaceTextureHolder bridge");
    return JNI_VERSION_1_6;
}

static void init_android_surface_texture(
    struct OH_NativeImage *img, uint32_t texture_id, bool single_buffer_mode)
{
    pthread_mutex_lock(&g_jni_lock);
    jclass cls = g_holder_cls;
    jmethodID ctor = g_holder_ctor;
    jfieldID st_fid = g_holder_st_fid;
    pthread_mutex_unlock(&g_jni_lock);

    if (cls == NULL || ctor == NULL || st_fid == NULL) {
        return;
    }

    JNIEnv *env = acquire_env();
    if (env == NULL) {
        return;
    }

    jobject holder = (*env)->NewObject(
        env, cls, ctor,
        (jint)texture_id,
        (jlong)(uintptr_t)img,
        (jlong)img->surface_id,
        single_buffer_mode ? JNI_TRUE : JNI_FALSE);
    if ((*env)->ExceptionCheck(env) || holder == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        if (holder != NULL) {
            (*env)->DeleteLocalRef(env, holder);
        }
        LOGW("Failed to construct HoaSurfaceTextureHolder; using software fallback");
        return;
    }

    jobject st_obj = (*env)->GetObjectField(env, holder, st_fid);
    if (st_obj != NULL) {
        img->surface_texture = ASurfaceTexture_fromSurfaceTexture(env, st_obj);
        (*env)->DeleteLocalRef(env, st_obj);
        if (img->surface_texture != NULL) {
            img->anw = st_acquire_anw(img->surface_texture);
            /* SurfaceTexture(texName, singleBufferMode) starts attached only when texName != 0
             * and an EGL context is current; record the exact EGLContext so multi-context
             * AttachContext calls are never mistakenly skipped. */
            void *cur_ctx = get_current_egl_context();
            img->attached_to_gl = (texture_id != 0 && cur_ctx != NULL);
            img->attached_egl_context = img->attached_to_gl ? cur_ctx : NULL;
        }
    }

    img->java_holder = (*env)->NewGlobalRef(env, holder);
    (*env)->DeleteLocalRef(env, holder);
}

static void jni_set_listener_enabled(jobject holder, bool enabled)
{
    if (holder == NULL) {
        return;
    }
    pthread_mutex_lock(&g_jni_lock);
    jmethodID mid = g_holder_set_listener_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (mid == NULL) {
        return;
    }
    JNIEnv *env = acquire_env();
    if (env == NULL) {
        return;
    }
    (*env)->CallVoidMethod(env, holder, mid, enabled ? JNI_TRUE : JNI_FALSE);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }
}

static void jni_set_default_size(jobject holder, int32_t width, int32_t height)
{
    if (holder == NULL) {
        return;
    }
    pthread_mutex_lock(&g_jni_lock);
    jmethodID mid = g_holder_set_size_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (mid == NULL) {
        return;
    }
    JNIEnv *env = acquire_env();
    if (env == NULL) {
        return;
    }
    (*env)->CallVoidMethod(env, holder, mid, (jint)width, (jint)height);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }
}

static void jni_release_holder(jobject holder)
{
    if (holder == NULL) {
        return;
    }
    pthread_mutex_lock(&g_jni_lock);
    jmethodID release_mid = g_holder_release_mid;
    pthread_mutex_unlock(&g_jni_lock);

    JNIEnv *env = acquire_env();
    if (env != NULL) {
        if (release_mid != NULL) {
            (*env)->CallVoidMethod(env, holder, release_mid);
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
            }
        }
        (*env)->DeleteGlobalRef(env, holder);
    }
}
#else
static void init_android_surface_texture(
    struct OH_NativeImage *img, uint32_t texture_id, bool single_buffer_mode)
{
    (void)img;
    (void)texture_id;
    (void)single_buffer_mode;
}
static void jni_set_listener_enabled(jobject holder, bool enabled)
{
    (void)holder;
    (void)enabled;
}
static void jni_set_default_size(jobject holder, int32_t width, int32_t height)
{
    (void)holder;
    (void)width;
    (void)height;
}
static void jni_release_holder(jobject holder)
{
    (void)holder;
}
#endif

/* -------------------------------------------------------------------------
 * Consumer buffer queue helpers (for AcquireNativeWindowBuffer & headless mode)
 * ------------------------------------------------------------------------- */

static void drain_queue_locked(struct OH_NativeImage *img)
{
    while (img->queue_count > 0) {
        OHNativeWindowBuffer *buf = img->queue[img->queue_head].buffer;
        img->queue[img->queue_head].buffer = NULL;
        img->queue_head = (img->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
        img->queue_count--;
        if (buf != NULL) {
            OH_NativeWindow_NativeObjectUnreference(buf);
        }
    }
    img->queue_head = 0;
}

static void on_producer_buffer_flushed(
    uint64_t surface_id, OHNativeWindowBuffer *buffer,
    int64_t timestamp, int32_t transform, void *user_data)
{
    (void)surface_id;
    struct OH_NativeImage *img = (struct OH_NativeImage *)user_data;
    if (img == NULL || buffer == NULL) {
        return;
    }

    OH_OnFrameAvailable cb = NULL;
    void *ctx = NULL;

    pthread_mutex_lock(&g_active_lock);
    if (is_active_image_locked(img)) {
        pthread_mutex_lock(&img->lock);
        int32_t max_q = (img->single_buffer_mode || img->drop_buffer_mode) ? 1 : HOA_IMAGE_QUEUE_CAP;
        while (img->queue_count >= max_q) {
            OHNativeWindowBuffer *dropped = img->queue[img->queue_head].buffer;
            img->queue[img->queue_head].buffer = NULL;
            img->queue_head = (img->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
            img->queue_count--;
            if (dropped != NULL) {
                OH_NativeWindow_NativeObjectUnreference(dropped);
            }
        }
        int32_t tail = (img->queue_head + img->queue_count) % HOA_IMAGE_QUEUE_CAP;
        OH_NativeWindow_NativeObjectReference(buffer);
        img->queue[tail].buffer = buffer;
        img->queue[tail].timestamp = timestamp;
        img->queue[tail].transform = transform;
        img->queue_count++;

        /* Fire C listener directly when not backed by Java SurfaceTexture (which fires via JNI). */
        if (img->surface_texture == NULL && img->has_listener &&
            img->listener.onFrameAvailable != NULL) {
            cb = img->listener.onFrameAvailable;
            ctx = img->listener.context;
        }
        pthread_mutex_unlock(&img->lock);
    }
    pthread_mutex_unlock(&g_active_lock);

    if (cb != NULL) {
        cb(ctx);
    }
}

static void update_cached_matrices_from_v2_locked(struct OH_NativeImage *img, const float v2[16])
{
    memcpy(img->transform_matrix_v2, v2, sizeof(float) * 16);
    hoa_matrix4_toggle_flip_v(v2, img->transform_matrix_v1);
}

/* -------------------------------------------------------------------------
 * Public OH_NativeImage_* & OH_ConsumerSurface_* C NDK API
 * ------------------------------------------------------------------------- */

struct OH_NativeImage *OH_NativeImage_CreateWithSingleBufferMode(
    uint32_t textureId, uint32_t textureTarget, bool singleBufferMode)
{
    struct OH_NativeImage *img = (struct OH_NativeImage *)calloc(1, sizeof(struct OH_NativeImage));
    if (img == NULL) {
        return NULL;
    }
    pthread_mutex_init(&img->lock, NULL);
    img->texture_id = textureId;
    img->texture_target = (textureTarget != 0) ? textureTarget : HOA_GL_TEXTURE_EXTERNAL_OES;
    img->surface_id = hoa_native_window_alloc_surface_id();
    img->single_buffer_mode = singleBufferMode;
    img->is_released = true;

    /* Default upright matrices: V2 has OpenGL Y-flip; V1 is identity. */
    hoa_matrix4_flip_v(img->transform_matrix_v2);
    hoa_matrix4_identity(img->transform_matrix_v1);

    register_active_image(img);
    init_android_surface_texture(img, textureId, singleBufferMode);
    hoa_native_window_register_surface(img->surface_id, img->anw);
    hoa_native_window_register_flush_callback(img->surface_id, on_producer_buffer_flushed, img);

    LOGD("OH_NativeImage_Create(tex=%u, target=0x%x, single=%d) -> surfaceId=%llu, st=%p",
         textureId, img->texture_target, singleBufferMode ? 1 : 0,
         (unsigned long long)img->surface_id, (void *)img->surface_texture);
    return img;
}

struct OH_NativeImage *OH_NativeImage_Create(uint32_t textureId, uint32_t textureTarget)
{
    return OH_NativeImage_CreateWithSingleBufferMode(textureId, textureTarget, false);
}

struct OH_NativeImage *OH_ConsumerSurface_CreateWithSingleBufferMode(bool singleBufferMode)
{
    return OH_NativeImage_CreateWithSingleBufferMode(
        0, HOA_GL_TEXTURE_EXTERNAL_OES, singleBufferMode);
}

struct OH_NativeImage *OH_ConsumerSurface_Create(void)
{
    return OH_ConsumerSurface_CreateWithSingleBufferMode(false);
}

OHNativeWindow *OH_NativeImage_AcquireNativeWindow(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return NULL;
    }
    pthread_mutex_lock(&image->lock);
    if (image->native_window == NULL) {
        image->native_window = hoa_native_window_create_with_id(image->anw, image->surface_id);
    }
    OHNativeWindow *win = image->native_window;
    pthread_mutex_unlock(&image->lock);
    return win;
}

int32_t OH_NativeImage_AttachContext(struct OH_NativeImage *image, uint32_t textureId)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    void *cur_ctx = get_current_egl_context();

    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    bool was_attached = image->attached_to_gl;
    uint32_t prev_tex = image->texture_id;
    void *prev_ctx = image->attached_egl_context;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        /* Fast path only when attached to the exact same texture ID AND non-NULL EGLContext. */
        if (was_attached && prev_tex == textureId && textureId != 0 &&
            cur_ctx != NULL && cur_ctx == prev_ctx) {
            return HOA_SURFACE_ERROR_OK;
        }
        /* Switching texture ID within the same context: detach first so attachToGLContext succeeds. */
        if (was_attached && (cur_ctx == NULL || cur_ctx == prev_ctx)) {
            int drc = st_detach(st);
            if (drc != 0) {
                LOGW("ASurfaceTexture_detachFromGLContext before re-attach returned %d", drc);
            }
        }
        int rc = st_attach(st, textureId);
        if (rc != 0) {
            LOGW("ASurfaceTexture_attachToGLContext(%u) returned %d", textureId, rc);
            pthread_mutex_lock(&image->lock);
            image->attached_to_gl = false;
            image->attached_egl_context = NULL;
            pthread_mutex_unlock(&image->lock);
            return HOA_SURFACE_ERROR_ERROR;
        }
    }

    pthread_mutex_lock(&image->lock);
    image->texture_id = textureId;
    image->attached_to_gl = true;
    image->attached_egl_context = cur_ctx;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_DetachContext(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    bool was_attached = image->attached_to_gl;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL && was_attached) {
        int rc = st_detach(st);
        if (rc != 0) {
            LOGW("ASurfaceTexture_detachFromGLContext returned %d", rc);
            return HOA_SURFACE_ERROR_ERROR;
        }
    }

    pthread_mutex_lock(&image->lock);
    image->attached_to_gl = false;
    image->attached_egl_context = NULL;
    image->texture_id = 0;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_UpdateSurfaceImage(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        int rc = st_update_tex_image(st);
        if (rc != 0) {
            LOGW("ASurfaceTexture_updateTexImage returned %d", rc);
            return HOA_SURFACE_ERROR_ERROR;
        }
        int64_t ts = st_get_timestamp(st);
        float mtx_v2[16];
        st_get_transform_matrix(st, mtx_v2);
        pthread_mutex_lock(&image->lock);
        image->timestamp = ts;
        update_cached_matrices_from_v2_locked(image, mtx_v2);
        image->is_released = false;
        pthread_mutex_unlock(&image->lock);
        return HOA_SURFACE_ERROR_OK;
    }

    /* Software / headless fallback: consume latest queued frame if present. */
    pthread_mutex_lock(&image->lock);
    if (image->queue_count > 0) {
        while (image->queue_count > 1) {
            OHNativeWindowBuffer *dropped = image->queue[image->queue_head].buffer;
            image->queue[image->queue_head].buffer = NULL;
            image->queue_head = (image->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
            image->queue_count--;
            if (dropped != NULL) {
                OH_NativeWindow_NativeObjectUnreference(dropped);
            }
        }
        HoaQueuedFrame frame = image->queue[image->queue_head];
        image->queue[image->queue_head].buffer = NULL;
        image->queue_head = (image->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
        image->queue_count--;

        image->timestamp = frame.timestamp;
        float mtx_v2[16];
        hoa_matrix4_from_ohos_transform_v2(frame.transform, mtx_v2);
        update_cached_matrices_from_v2_locked(image, mtx_v2);
        image->is_released = false;
        pthread_mutex_unlock(&image->lock);
        if (frame.buffer != NULL) {
            OH_NativeWindow_NativeObjectUnreference(frame.buffer);
        }
        return HOA_SURFACE_ERROR_OK;
    }
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int64_t OH_NativeImage_GetTimestamp(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return -1;
    }
    /* Return cached timestamp populated by UpdateSurfaceImage / AcquireNativeWindowBuffer
     * (per OHOS spec, avoids redundant ASurfaceTexture mutex/JNI roundtrips). */
    pthread_mutex_lock(&image->lock);
    int64_t ts = image->timestamp;
    pthread_mutex_unlock(&image->lock);
    return ts;
}

int32_t OH_NativeImage_GetTransformMatrix(struct OH_NativeImage *image, float matrix[16])
{
    if (image == NULL || matrix == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    memcpy(matrix, image->transform_matrix_v1, sizeof(float) * 16);
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_GetTransformMatrixV2(struct OH_NativeImage *image, float matrix[16])
{
    if (image == NULL || matrix == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    memcpy(matrix, image->transform_matrix_v2, sizeof(float) * 16);
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_GetBufferMatrix(struct OH_NativeImage *image, float matrix[16])
{
    return OH_NativeImage_GetTransformMatrixV2(image, matrix);
}

int32_t OH_NativeImage_GetSurfaceId(struct OH_NativeImage *image, uint64_t *surfaceId)
{
    if (image == NULL || surfaceId == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    /* surface_id is immutable after creation — lock-free read. */
    *surfaceId = image->surface_id;
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_SetOnFrameAvailableListener(
    struct OH_NativeImage *image, OH_OnFrameAvailableListener listener)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    bool enabled = (listener.onFrameAvailable != NULL);
    pthread_mutex_lock(&image->lock);
    image->listener = listener;
    image->has_listener = enabled;
    jobject holder = image->java_holder;
    pthread_mutex_unlock(&image->lock);

    jni_set_listener_enabled(holder, enabled);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_UnsetOnFrameAvailableListener(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    image->listener.context = NULL;
    image->listener.onFrameAvailable = NULL;
    image->has_listener = false;
    jobject holder = image->java_holder;
    pthread_mutex_unlock(&image->lock);

    jni_set_listener_enabled(holder, false);
    return HOA_SURFACE_ERROR_OK;
}

static int32_t acquire_native_window_buffer_impl(
    struct OH_NativeImage *image, OHNativeWindowBuffer **nativeWindowBuffer,
    int *fenceFd, bool latest)
{
    if (image == NULL || nativeWindowBuffer == NULL || fenceFd == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }

    pthread_mutex_lock(&image->lock);
    if (image->queue_count <= 0) {
        pthread_mutex_unlock(&image->lock);
        return HOA_SURFACE_ERROR_NO_BUFFER;
    }

    bool drop_older = latest || image->drop_buffer_mode;
    if (drop_older) {
        while (image->queue_count > 1) {
            OHNativeWindowBuffer *dropped = image->queue[image->queue_head].buffer;
            image->queue[image->queue_head].buffer = NULL;
            image->queue_head = (image->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
            image->queue_count--;
            if (dropped != NULL) {
                OH_NativeWindow_NativeObjectUnreference(dropped);
            }
        }
    }

    HoaQueuedFrame frame = image->queue[image->queue_head];
    image->queue[image->queue_head].buffer = NULL;
    image->queue_head = (image->queue_head + 1) % HOA_IMAGE_QUEUE_CAP;
    image->queue_count--;

    image->timestamp = frame.timestamp;
    float mtx_v2[16];
    hoa_matrix4_from_ohos_transform_v2(frame.transform, mtx_v2);
    update_cached_matrices_from_v2_locked(image, mtx_v2);
    image->is_released = false;
    pthread_mutex_unlock(&image->lock);

    *nativeWindowBuffer = frame.buffer;
    *fenceFd = -1;
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_AcquireNativeWindowBuffer(
    struct OH_NativeImage *image, OHNativeWindowBuffer **nativeWindowBuffer, int *fenceFd)
{
    return acquire_native_window_buffer_impl(image, nativeWindowBuffer, fenceFd, false);
}

int32_t OH_NativeImage_AcquireLatestNativeWindowBuffer(
    struct OH_NativeImage *image, OHNativeWindowBuffer **nativeWindowBuffer, int *fenceFd)
{
    return acquire_native_window_buffer_impl(image, nativeWindowBuffer, fenceFd, true);
}

int32_t OH_NativeImage_ReleaseNativeWindowBuffer(
    struct OH_NativeImage *image, OHNativeWindowBuffer *nativeWindowBuffer, int fenceFd)
{
    if (image == NULL || nativeWindowBuffer == NULL) {
        if (fenceFd >= 0) {
            close(fenceFd);
        }
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    /* Per OHOS native_image.h contract, the system closes fenceFd. */
    if (fenceFd >= 0) {
        close(fenceFd);
    }
    OH_NativeWindow_NativeObjectUnreference(nativeWindowBuffer);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_ConsumerSurface_SetDefaultUsage(struct OH_NativeImage *image, uint64_t usage)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    image->default_usage = usage;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_ConsumerSurface_SetDefaultSize(
    struct OH_NativeImage *image, int32_t width, int32_t height)
{
    if (image == NULL || width <= 0 || height <= 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    if (image->default_width == width && image->default_height == height) {
        pthread_mutex_unlock(&image->lock);
        return HOA_SURFACE_ERROR_OK;
    }
    image->default_width = width;
    image->default_height = height;
    jobject holder = image->java_holder;
    pthread_mutex_unlock(&image->lock);

    jni_set_default_size(holder, width, height);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_SetDropBufferMode(struct OH_NativeImage *image, bool isOpen)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    image->drop_buffer_mode = isOpen;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_ReleaseTextImage(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    image->timestamp = 0;
    image->color_space = 0;
    image->is_released = true;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_GetColorSpace(struct OH_NativeImage *image, int32_t *colorSpace)
{
    if (image == NULL || colorSpace == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    *colorSpace = image->color_space;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_IsReleased(struct OH_NativeImage *image, bool *isReleased)
{
    if (image == NULL || isReleased == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    *isReleased = image->is_released;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_Release(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    drain_queue_locked(image);
    OHNativeWindow *win = image->native_window;
    image->is_released = true;
    pthread_mutex_unlock(&image->lock);

    if (win != NULL) {
        OH_NativeWindow_CleanCache(win);
    }
    return OH_NativeImage_DetachContext(image);
}

void OH_NativeImage_Destroy(struct OH_NativeImage **image)
{
    if (image == NULL || *image == NULL) {
        return;
    }
    struct OH_NativeImage *img = *image;
    *image = NULL;

    unregister_active_image(img);
    hoa_native_window_unregister_flush_callback(img->surface_id);
    hoa_native_window_unregister_surface(img->surface_id);

    pthread_mutex_lock(&img->lock);
    img->has_listener = false;
    img->listener.onFrameAvailable = NULL;
    img->listener.context = NULL;
    drain_queue_locked(img);
    OHNativeWindow *win = img->native_window;
    img->native_window = NULL;
    ANativeWindow *anw = img->anw;
    img->anw = NULL;
    ASurfaceTexture *st = img->surface_texture;
    img->surface_texture = NULL;
    jobject holder = img->java_holder;
    img->java_holder = NULL;
    img->attached_to_gl = false;
    img->is_released = true;
    pthread_mutex_unlock(&img->lock);

    if (win != NULL) {
        OH_NativeWindow_DestroyNativeWindow(win);
    }
#ifdef __ANDROID__
    if (anw != NULL) {
        ANativeWindow_release(anw);
    }
#else
    (void)anw;
#endif
    if (st != NULL) {
        st_release(st);
    }
    if (holder != NULL) {
        jni_release_holder(holder);
    }

    pthread_mutex_destroy(&img->lock);
    free(img);
}
