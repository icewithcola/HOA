/*
 * sensor_jni.c -- JNI bridge between app.hackeris.hoa.sensor.HoaSensorBridge
 * and libohsensor.so (sensor_bridge.c).
 */

#include <jni.h>
#include <pthread.h>
#include <stdint.h>
#include <stddef.h>

#include "sensors/hoa_sensor_internal.h"

static pthread_mutex_t g_jni_lock = PTHREAD_MUTEX_INITIALIZER;
static JavaVM   *g_jvm = NULL;
static jobject   g_bridge_obj = NULL;
static jmethodID g_on_sub_changed_mid = NULL;

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    pthread_mutex_lock(&g_jni_lock);
    g_jvm = vm;
    pthread_mutex_unlock(&g_jni_lock);
    return JNI_VERSION_1_6;
}

static void on_hw_listener_changed(int32_t sensor_type, int active, int32_t sampling_period_us)
{
    JavaVM *vm = NULL;
    jobject bridge = NULL;
    jmethodID mid = NULL;

    pthread_mutex_lock(&g_jni_lock);
    vm = g_jvm;
    bridge = g_bridge_obj;
    mid = g_on_sub_changed_mid;
    pthread_mutex_unlock(&g_jni_lock);

    if (!vm || !bridge || !mid) return;

    JNIEnv *env = NULL;
    int attached = 0;
    jint res = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (res == JNI_EDETACHED) {
#ifdef __ANDROID__
        if ((*vm)->AttachCurrentThread(vm, &env, NULL) != JNI_OK) {
#else
        if ((*vm)->AttachCurrentThread(vm, (void **)&env, NULL) != JNI_OK) {
#endif
            return;
        }
        attached = 1;
    } else if (res != JNI_OK || !env) {
        return;
    }

    (*env)->CallVoidMethod(
        env, bridge, mid,
        (jint)sensor_type,
        active ? JNI_TRUE : JNI_FALSE,
        (jint)sampling_period_us);

    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }

    if (attached) {
        (*vm)->DetachCurrentThread(vm);
    }
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_sensor_HoaSensorBridge_nativeInit(
    JNIEnv *env, jclass clazz, jstring shmPath)
{
    (void)clazz;
    if (!shmPath) return;
    const char *cpath = (*env)->GetStringUTFChars(env, shmPath, NULL);
    if (cpath) {
        hoa_sensor_set_shm_path(cpath);
        (*env)->ReleaseStringUTFChars(env, shmPath, cpath);
    }
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_sensor_HoaSensorBridge_nativeBindBridge(
    JNIEnv *env, jclass clazz, jobject bridge)
{
    (void)clazz;
    if (!bridge) return;

    jclass bridgeCls = (*env)->GetObjectClass(env, bridge);
    if (!bridgeCls) return;

    jmethodID mid = (*env)->GetMethodID(env, bridgeCls, "onNativeSubscriptionChanged", "(IZI)V");
    if (!mid) {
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
    g_on_sub_changed_mid = mid;
    pthread_mutex_unlock(&g_jni_lock);

    if (oldRef) {
        (*env)->DeleteGlobalRef(env, oldRef);
    }

    hoa_sensor_set_hw_listener_cb(on_hw_listener_changed);
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_sensor_HoaSensorBridge_nativeUpdateSensorMeta(
    JNIEnv *env, jclass clazz,
    jint sensorType, jstring name, jstring vendor,
    jfloat maxRange, jfloat resolution, jfloat power,
    jlong minSamplingNs, jlong maxSamplingNs, jboolean hwAvailable)
{
    (void)clazz;
    const char *cname = name ? (*env)->GetStringUTFChars(env, name, NULL) : NULL;
    const char *cvendor = vendor ? (*env)->GetStringUTFChars(env, vendor, NULL) : NULL;

    hoa_sensor_update_meta(
        (int32_t)sensorType,
        cname,
        cvendor,
        (float)maxRange,
        (float)resolution,
        (float)power,
        (int64_t)minSamplingNs,
        (int64_t)maxSamplingNs,
        hwAvailable ? 1 : 0);

    if (cname) (*env)->ReleaseStringUTFChars(env, name, cname);
    if (cvendor) (*env)->ReleaseStringUTFChars(env, vendor, cvendor);
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_sensor_HoaSensorBridge_nativeOnHardwareSample(
    JNIEnv *env, jclass clazz,
    jint sensorType, jfloatArray data, jint accuracy, jlong timestampNs)
{
    (void)clazz;
    if (!data) return;
    jsize len = (*env)->GetArrayLength(env, data);
    if (len <= 0) return;

    jfloat buf[HOA_SENSOR_MAX_DATA_LEN];
    jsize copyLen = len < (jsize)HOA_SENSOR_MAX_DATA_LEN ? len : (jsize)HOA_SENSOR_MAX_DATA_LEN;
    (*env)->GetFloatArrayRegion(env, data, 0, copyLen, buf);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return;
    }

    hoa_sensor_push_hardware_data(
        (int32_t)sensorType,
        buf,
        (uint32_t)copyLen,
        (int32_t)accuracy,
        (int64_t)timestampNs);
}
