/*
 * vibrator_jni.c -- JNI bridge between app.hackeris.hoa.vibrator.HoaVibratorBridge
 * and libohvibrator.z.so (vibrator_bridge.c).
 */

#include <jni.h>
#include <pthread.h>
#include <stddef.h>
#include <stdint.h>

#include "vibrator/hoa_vibrator_internal.h"

static pthread_mutex_t g_jni_lock = PTHREAD_MUTEX_INITIALIZER;
static JavaVM   *g_jvm = NULL;
static jobject   g_bridge_obj = NULL;
static jmethodID g_play_mid = NULL;
static jmethodID g_play_custom_mid = NULL;
static jmethodID g_cancel_mid = NULL;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    pthread_mutex_lock(&g_jni_lock);
    g_jvm = vm;
    pthread_mutex_unlock(&g_jni_lock);
    return JNI_VERSION_1_6;
}

static JNIEnv *acquire_env(int *out_attached)
{
    *out_attached = 0;
    pthread_mutex_lock(&g_jni_lock);
    JavaVM *vm = g_jvm;
    pthread_mutex_unlock(&g_jni_lock);
    if (!vm) return NULL;

    JNIEnv *env = NULL;
    jint res = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
#ifdef __ANDROID__
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
#else
        if ((*vm)->AttachCurrentThread(vm, (void **)&env, NULL) != JNI_OK) {
#endif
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
    if (!attached) return;
    pthread_mutex_lock(&g_jni_lock);
    JavaVM *vm = g_jvm;
    pthread_mutex_unlock(&g_jni_lock);
    if (vm) {
        (*vm)->DetachCurrentThread(vm);
    }
}

static int32_t jni_play_vibration(int32_t duration_ms, int32_t vibrator_id, int32_t usage)
{
    pthread_mutex_lock(&g_jni_lock);
    jobject bridge = g_bridge_obj;
    jmethodID mid = g_play_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (!bridge || !mid) return DEVICE_OPERATION_FAILED;

    int attached = 0;
    JNIEnv *env = acquire_env(&attached);
    if (!env) return DEVICE_OPERATION_FAILED;

    jint ret = (*env)->CallIntMethod(
        env, bridge, mid,
        (jint)duration_ms, (jint)vibrator_id, (jint)usage);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        ret = DEVICE_OPERATION_FAILED;
    }
    release_env(attached);
    return (int32_t)ret;
}

static int32_t jni_play_vibration_custom(
    const char *json_buf, size_t json_len, int32_t vibrator_id, int32_t usage)
{
    if (!json_buf || json_len == 0) return PARAMETER_ERROR;

    pthread_mutex_lock(&g_jni_lock);
    jobject bridge = g_bridge_obj;
    jmethodID mid = g_play_custom_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (!bridge || !mid) return DEVICE_OPERATION_FAILED;

    int attached = 0;
    JNIEnv *env = acquire_env(&attached);
    if (!env) return DEVICE_OPERATION_FAILED;

    jbyteArray arr = (*env)->NewByteArray(env, (jsize)json_len);
    if (!arr) {
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        release_env(attached);
        return DEVICE_OPERATION_FAILED;
    }
    (*env)->SetByteArrayRegion(env, arr, 0, (jsize)json_len, (const jbyte *)json_buf);

    jint ret = (*env)->CallIntMethod(
        env, bridge, mid,
        arr, (jint)vibrator_id, (jint)usage);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        ret = DEVICE_OPERATION_FAILED;
    }
    (*env)->DeleteLocalRef(env, arr);
    release_env(attached);
    return (int32_t)ret;
}

static int32_t jni_cancel(void)
{
    pthread_mutex_lock(&g_jni_lock);
    jobject bridge = g_bridge_obj;
    jmethodID mid = g_cancel_mid;
    pthread_mutex_unlock(&g_jni_lock);
    if (!bridge || !mid) return DEVICE_OPERATION_FAILED;

    int attached = 0;
    JNIEnv *env = acquire_env(&attached);
    if (!env) return DEVICE_OPERATION_FAILED;

    jint ret = (*env)->CallIntMethod(env, bridge, mid);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        ret = DEVICE_OPERATION_FAILED;
    }
    release_env(attached);
    return (int32_t)ret;
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_vibrator_HoaVibratorBridge_nativeBindBridge(
    JNIEnv *env, jclass clazz, jobject bridge)
{
    (void)clazz;
    if (!bridge) return;

    jclass bridgeCls = (*env)->GetObjectClass(env, bridge);
    if (!bridgeCls) return;

    jmethodID playMid = (*env)->GetMethodID(env, bridgeCls, "onNativePlayVibration", "(III)I");
    jmethodID customMid = (*env)->GetMethodID(env, bridgeCls, "onNativePlayVibrationCustom", "([BII)I");
    jmethodID cancelMid = (*env)->GetMethodID(env, bridgeCls, "onNativeCancel", "()I");
    if (!playMid || !customMid || !cancelMid) {
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        (*env)->DeleteLocalRef(env, bridgeCls);
        return;
    }

    jobject newRef = (*env)->NewGlobalRef(env, bridge);
    (*env)->DeleteLocalRef(env, bridgeCls);
    if (!newRef) return;

    pthread_mutex_lock(&g_jni_lock);
    if (!g_jvm) {
        (*env)->GetJavaVM(env, &g_jvm);
    }
    jobject oldRef = g_bridge_obj;
    g_bridge_obj = newRef;
    g_play_mid = playMid;
    g_play_custom_mid = customMid;
    g_cancel_mid = cancelMid;
    pthread_mutex_unlock(&g_jni_lock);

    if (oldRef) {
        (*env)->DeleteGlobalRef(env, oldRef);
    }

    HoaVibratorPlatformOps ops = {
        .play_vibration = jni_play_vibration,
        .play_vibration_custom = jni_play_vibration_custom,
        .cancel = jni_cancel,
    };
    hoa_vibrator_set_platform_ops(&ops);
}
