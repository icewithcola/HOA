/*
 * native_image_bridge.c -- OHOS libnative_image.so C NDK + JNI bridge for Android.
 *
 * Backed by android.graphics.SurfaceTexture + NDK ASurfaceTexture (libandroid.so)
 * when JNI is bound, with graceful software/metadata fallback otherwise.
 * Matches OHOS graphic_2d/interfaces/inner_api/surface/native_image.h.
 */

#include <android/log.h>
#include <android/native_window.h>
#include <android/surface_texture.h>
#include <android/surface_texture_jni.h>
#include <jni.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "native_window_internal.h"

#define LOG_TAG "HOA.NativeImage"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define HOA_SURFACE_ERROR_OK            0
#define HOA_SURFACE_ERROR_INVALID_PARAM 40001000
#define HOA_SURFACE_ERROR_NO_BUFFER     40601000
#define HOA_SURFACE_ERROR_ERROR         50002000

#define HOA_MAX_ACTIVE_IMAGES 256

typedef void (*OH_OnFrameAvailable)(void *context);

typedef struct OH_OnFrameAvailableListener {
    void *context;
    OH_OnFrameAvailable onFrameAvailable;
} OH_OnFrameAvailableListener;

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
    bool drop_buffer_mode;
    int64_t timestamp;
    float transform_matrix[16];
};

/* Global JNI state cached in JNI_OnLoad */
static pthread_mutex_t g_jni_lock = PTHREAD_MUTEX_INITIALIZER;
static JavaVM *g_jvm = NULL;
static jclass g_holder_cls = NULL;
static jmethodID g_holder_ctor = NULL;
static jfieldID g_holder_st_fid = NULL;
static jmethodID g_holder_set_size_mid = NULL;
static jmethodID g_holder_release_mid = NULL;

/* Active OH_NativeImage registry to prevent UAF on async frame callbacks */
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

static bool is_active_image(struct OH_NativeImage *img)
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

static JNIEnv *acquire_env(int *out_attached)
{
    *out_attached = 0;
    pthread_mutex_lock(&g_jni_lock);
    JavaVM *vm = g_jvm;
    pthread_mutex_unlock(&g_jni_lock);
    if (vm == NULL) {
        return NULL;
    }
    JNIEnv *env = NULL;
    jint res = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
            return NULL;
        }
        *out_attached = 1;
        return env;
    }
    if (res != JNI_OK) {
        return NULL;
    }
    return env;
}

static void release_env(int attached)
{
    if (!attached) {
        return;
    }
    pthread_mutex_lock(&g_jni_lock);
    JavaVM *vm = g_jvm;
    pthread_mutex_unlock(&g_jni_lock);
    if (vm != NULL) {
        (*vm)->DetachCurrentThread(vm);
    }
}

static void set_identity_matrix(float matrix[16])
{
    memset(matrix, 0, sizeof(float) * 16);
    matrix[0] = 1.0f;
    matrix[5] = 1.0f;
    matrix[10] = 1.0f;
    matrix[15] = 1.0f;
}

static void JNICALL native_on_frame_available(JNIEnv *env, jclass clazz, jlong native_ptr)
{
    (void)env;
    (void)clazz;
    struct OH_NativeImage *img = (struct OH_NativeImage *)(uintptr_t)native_ptr;
    OH_OnFrameAvailable cb = NULL;
    void *ctx = NULL;

    pthread_mutex_lock(&g_active_lock);
    if (is_active_image(img)) {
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
        pthread_mutex_lock(&g_jni_lock);
        g_jvm = vm;
        pthread_mutex_unlock(&g_jni_lock);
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

    jmethodID ctor = (*env)->GetMethodID(env, global_cls, "<init>", "(IJJ)V");
    jfieldID st_fid = (*env)->GetFieldID(env, global_cls, "surfaceTexture", "Landroid/graphics/SurfaceTexture;");
    jmethodID set_size_mid = (*env)->GetMethodID(env, global_cls, "setDefaultBufferSize", "(II)V");
    jmethodID release_mid = (*env)->GetMethodID(env, global_cls, "release", "()V");

    if (!ctor || !st_fid || !set_size_mid || !release_mid) {
        LOGE("Failed to resolve HoaSurfaceTextureHolder methods/fields");
        (*env)->DeleteGlobalRef(env, global_cls);
        return JNI_ERR;
    }

    pthread_mutex_lock(&g_jni_lock);
    g_jvm = vm;
    g_holder_cls = global_cls;
    g_holder_ctor = ctor;
    g_holder_st_fid = st_fid;
    g_holder_set_size_mid = set_size_mid;
    g_holder_release_mid = release_mid;
    pthread_mutex_unlock(&g_jni_lock);

    LOGD("JNI_OnLoad initialized HoaSurfaceTextureHolder bridge");
    return JNI_VERSION_1_6;
}

static void init_android_surface_texture(struct OH_NativeImage *img, uint32_t texture_id)
{
    pthread_mutex_lock(&g_jni_lock);
    jclass cls = g_holder_cls;
    jmethodID ctor = g_holder_ctor;
    jfieldID st_fid = g_holder_st_fid;
    pthread_mutex_unlock(&g_jni_lock);

    if (cls == NULL || ctor == NULL || st_fid == NULL) {
        return;
    }

    int attached = 0;
    JNIEnv *env = acquire_env(&attached);
    if (env == NULL) {
        return;
    }

    jobject holder = (*env)->NewObject(
        env, cls, ctor, (jint)texture_id, (jlong)(uintptr_t)img, (jlong)img->surface_id);
    if ((*env)->ExceptionCheck(env) || holder == NULL) {
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionClear(env);
        }
        LOGW("Failed to construct HoaSurfaceTextureHolder; using software fallback");
        release_env(attached);
        return;
    }

    jobject st_obj = (*env)->GetObjectField(env, holder, st_fid);
    if (st_obj != NULL) {
        img->surface_texture = ASurfaceTexture_fromSurfaceTexture(env, st_obj);
        (*env)->DeleteLocalRef(env, st_obj);
        if (img->surface_texture != NULL) {
            img->anw = ASurfaceTexture_acquireANativeWindow(img->surface_texture);
        }
    }

    img->java_holder = (*env)->NewGlobalRef(env, holder);
    (*env)->DeleteLocalRef(env, holder);
    release_env(attached);
}

struct OH_NativeImage *OH_NativeImage_Create(uint32_t textureId, uint32_t textureTarget)
{
    struct OH_NativeImage *img = (struct OH_NativeImage *)calloc(1, sizeof(struct OH_NativeImage));
    if (img == NULL) {
        return NULL;
    }
    pthread_mutex_init(&img->lock, NULL);
    img->texture_id = textureId;
    img->texture_target = textureTarget;
    img->surface_id = hoa_native_window_alloc_surface_id();
    set_identity_matrix(img->transform_matrix);

    register_active_image(img);
    init_android_surface_texture(img, textureId);
    hoa_native_window_register_surface(img->surface_id, img->anw);

    LOGD("OH_NativeImage_Create(tex=%u, target=0x%x) -> surfaceId=%llu, st=%p",
         textureId, textureTarget, (unsigned long long)img->surface_id,
         (void *)img->surface_texture);
    return img;
}

struct OH_NativeImage *OH_ConsumerSurface_Create(void)
{
    return OH_NativeImage_Create(0, 0x8D65 /* GL_TEXTURE_EXTERNAL_OES */);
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
    pthread_mutex_lock(&image->lock);
    image->texture_id = textureId;
    ASurfaceTexture *st = image->surface_texture;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        int rc = ASurfaceTexture_attachToGLContext(st, textureId);
        if (rc != 0) {
            LOGW("ASurfaceTexture_attachToGLContext(%u) returned %d", textureId, rc);
            return HOA_SURFACE_ERROR_ERROR;
        }
    }
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_DetachContext(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        int rc = ASurfaceTexture_detachFromGLContext(st);
        if (rc != 0) {
            LOGW("ASurfaceTexture_detachFromGLContext returned %d", rc);
            return HOA_SURFACE_ERROR_ERROR;
        }
    }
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
        int rc = ASurfaceTexture_updateTexImage(st);
        if (rc != 0) {
            LOGW("ASurfaceTexture_updateTexImage returned %d", rc);
            return HOA_SURFACE_ERROR_ERROR;
        }
        int64_t ts = ASurfaceTexture_getTimestamp(st);
        float mtx[16];
        ASurfaceTexture_getTransformMatrix(st, mtx);
        pthread_mutex_lock(&image->lock);
        image->timestamp = ts;
        memcpy(image->transform_matrix, mtx, sizeof(mtx));
        pthread_mutex_unlock(&image->lock);
    }
    return HOA_SURFACE_ERROR_OK;
}

int64_t OH_NativeImage_GetTimestamp(struct OH_NativeImage *image)
{
    if (image == NULL) {
        return -1;
    }
    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    int64_t ts = image->timestamp;
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        ts = ASurfaceTexture_getTimestamp(st);
    }
    return ts;
}

int32_t OH_NativeImage_GetTransformMatrix(struct OH_NativeImage *image, float matrix[16])
{
    if (image == NULL || matrix == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    ASurfaceTexture *st = image->surface_texture;
    memcpy(matrix, image->transform_matrix, sizeof(float) * 16);
    pthread_mutex_unlock(&image->lock);

    if (st != NULL) {
        ASurfaceTexture_getTransformMatrix(st, matrix);
    }
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_GetTransformMatrixV2(struct OH_NativeImage *image, float matrix[16])
{
    return OH_NativeImage_GetTransformMatrix(image, matrix);
}

int32_t OH_NativeImage_GetBufferMatrix(struct OH_NativeImage *image, float matrix[16])
{
    return OH_NativeImage_GetTransformMatrix(image, matrix);
}

int32_t OH_NativeImage_GetSurfaceId(struct OH_NativeImage *image, uint64_t *surfaceId)
{
    if (image == NULL || surfaceId == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    *surfaceId = image->surface_id;
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_NativeImage_SetOnFrameAvailableListener(
    struct OH_NativeImage *image, OH_OnFrameAvailableListener listener)
{
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    image->listener = listener;
    image->has_listener = (listener.onFrameAvailable != NULL);
    pthread_mutex_unlock(&image->lock);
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
    pthread_mutex_unlock(&image->lock);
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_ConsumerSurface_SetDefaultUsage(struct OH_NativeImage *image, uint64_t usage)
{
    (void)usage;
    if (image == NULL) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    return HOA_SURFACE_ERROR_OK;
}

int32_t OH_ConsumerSurface_SetDefaultSize(
    struct OH_NativeImage *image, int32_t width, int32_t height)
{
    if (image == NULL || width <= 0 || height <= 0) {
        return HOA_SURFACE_ERROR_INVALID_PARAM;
    }
    pthread_mutex_lock(&image->lock);
    jobject holder = image->java_holder;
    pthread_mutex_unlock(&image->lock);

    pthread_mutex_lock(&g_jni_lock);
    jmethodID set_size_mid = g_holder_set_size_mid;
    pthread_mutex_unlock(&g_jni_lock);

    if (holder != NULL && set_size_mid != NULL) {
        int attached = 0;
        JNIEnv *env = acquire_env(&attached);
        if (env != NULL) {
            (*env)->CallVoidMethod(env, holder, set_size_mid, (jint)width, (jint)height);
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
            }
            release_env(attached);
        }
    }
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

void OH_NativeImage_Destroy(struct OH_NativeImage **image)
{
    if (image == NULL || *image == NULL) {
        return;
    }
    struct OH_NativeImage *img = *image;
    *image = NULL;

    unregister_active_image(img);
    hoa_native_window_unregister_surface(img->surface_id);

    pthread_mutex_lock(&img->lock);
    img->has_listener = false;
    img->listener.onFrameAvailable = NULL;
    img->listener.context = NULL;
    OHNativeWindow *win = img->native_window;
    img->native_window = NULL;
    ANativeWindow *anw = img->anw;
    img->anw = NULL;
    ASurfaceTexture *st = img->surface_texture;
    img->surface_texture = NULL;
    jobject holder = img->java_holder;
    img->java_holder = NULL;
    pthread_mutex_unlock(&img->lock);

    if (win != NULL) {
        OH_NativeWindow_DestroyNativeWindow(win);
    }
    if (anw != NULL) {
        ANativeWindow_release(anw);
    }
    if (st != NULL) {
        ASurfaceTexture_release(st);
    }
    if (holder != NULL) {
        pthread_mutex_lock(&g_jni_lock);
        jmethodID release_mid = g_holder_release_mid;
        pthread_mutex_unlock(&g_jni_lock);

        int attached = 0;
        JNIEnv *env = acquire_env(&attached);
        if (env != NULL) {
            if (release_mid != NULL) {
                (*env)->CallVoidMethod(env, holder, release_mid);
                if ((*env)->ExceptionCheck(env)) {
                    (*env)->ExceptionClear(env);
                }
            }
            (*env)->DeleteGlobalRef(env, holder);
            release_env(attached);
        }
    }

    pthread_mutex_destroy(&img->lock);
    free(img);
}
