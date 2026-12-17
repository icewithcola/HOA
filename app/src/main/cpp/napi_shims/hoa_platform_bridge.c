/*
 * hoa_platform_bridge.c -- JNI implementation of hoa_platform_bridge.h.
 *
 * Kotlin peer: app.hackeris.hoa.platform.HoaPlatformBridge
 *   static byte[] call(String module, String method, byte[] argsUtf8)
 *   static native void nativeInit()
 *   static native void nativeEmit(String module, String event, byte[] payloadUtf8)
 *
 * Payloads cross JNI as raw UTF-8 byte arrays (not jstring) so supplementary
 * code points (emoji in song titles, etc.) never hit Modified-UTF-8 checks.
 */
#define _GNU_SOURCE
#include "hoa_platform_bridge.h"

#include <android/log.h>
#include <jni.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "HOA-PlatformBridge"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

#define HOA_BRIDGE_MAX_SUBS 64
#define HOA_BRIDGE_MODULE_MAX 64

typedef struct {
    int id;
    char module[HOA_BRIDGE_MODULE_MAX];
    hoa_bridge_event_cb cb;
    void *user;
} HoaBridgeSub;

static JavaVM *g_vm = NULL;
static jclass g_cls = NULL;
static jmethodID g_call_mid = NULL;
static pthread_mutex_t g_init_mu = PTHREAD_MUTEX_INITIALIZER;

static pthread_mutex_t g_sub_mu;
static pthread_once_t g_sub_once = PTHREAD_ONCE_INIT;
static HoaBridgeSub g_subs[HOA_BRIDGE_MAX_SUBS];
static int g_next_sub_id = 1;

static pthread_key_t g_detach_key;
static pthread_once_t g_detach_once = PTHREAD_ONCE_INIT;

static void init_sub_mutex(void)
{
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_sub_mu, &attr);
    pthread_mutexattr_destroy(&attr);
}

static void detach_on_thread_exit(void *value)
{
    JavaVM *vm = (JavaVM *)value;
    if (vm != NULL) {
        (*vm)->DetachCurrentThread(vm);
    }
}

static void make_detach_key(void)
{
    pthread_key_create(&g_detach_key, detach_on_thread_exit);
}

static JNIEnv *bridge_env(void)
{
    JNIEnv *env = NULL;
    JavaVM *vm = g_vm;
    if (vm == NULL) {
        return NULL;
    }
    jint rc = (*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6);
    if (rc == JNI_OK) {
        return env;
    }
    if (rc != JNI_EDETACHED) {
        return NULL;
    }
    JavaVMAttachArgs args;
    args.version = JNI_VERSION_1_6;
    args.name = "HOA-NapiBridge";
    args.group = NULL;
    if ((*vm)->AttachCurrentThread(vm, &env, &args) != JNI_OK) {
        return NULL;
    }
    /* Stay attached for the lifetime of the (JS) thread; detach on exit. */
    pthread_once(&g_detach_once, make_detach_key);
    pthread_setspecific(g_detach_key, vm);
    return env;
}

JNIEXPORT jint JNICALL JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    g_vm = vm;
    return JNI_VERSION_1_6;
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_platform_HoaPlatformBridge_nativeInit(JNIEnv *env, jclass clazz)
{
    pthread_mutex_lock(&g_init_mu);
    if (g_vm == NULL) {
        (*env)->GetJavaVM(env, &g_vm);
    }
    if (g_cls == NULL) {
        g_cls = (jclass)(*env)->NewGlobalRef(env, clazz);
        g_call_mid = (*env)->GetStaticMethodID(env, g_cls, "call",
            "(Ljava/lang/String;Ljava/lang/String;[B)[B");
        if (g_call_mid == NULL) {
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
            }
            LOGE("HoaPlatformBridge.call(String,String,byte[]) not found");
        }
    }
    pthread_mutex_unlock(&g_init_mu);
    LOGI("nativeInit OK (call=%p)", (void *)g_call_mid);
}

static char *dup_bytes(JNIEnv *env, jbyteArray arr)
{
    if (arr == NULL) {
        return NULL;
    }
    jsize len = (*env)->GetArrayLength(env, arr);
    char *out = (char *)malloc((size_t)len + 1);
    if (out == NULL) {
        return NULL;
    }
    if (len > 0) {
        (*env)->GetByteArrayRegion(env, arr, 0, len, (jbyte *)out);
    }
    out[len] = '\0';
    return out;
}

static jbyteArray make_bytes(JNIEnv *env, const char *s)
{
    size_t len = s ? strlen(s) : 0;
    jbyteArray arr = (*env)->NewByteArray(env, (jsize)len);
    if (arr != NULL && len > 0) {
        (*env)->SetByteArrayRegion(env, arr, 0, (jsize)len, (const jbyte *)s);
    }
    return arr;
}

int hoa_bridge_ready(void)
{
    return g_vm != NULL && g_cls != NULL && g_call_mid != NULL;
}

void hoa_bridge_free(char *ptr)
{
    free(ptr);
}

char *hoa_bridge_call(const char *module, const char *method, const char *args_json)
{
    if (!hoa_bridge_ready() || module == NULL || method == NULL) {
        LOGW("hoa_bridge_call(%s.%s): bridge not ready", module ? module : "?", method ? method : "?");
        return NULL;
    }
    JNIEnv *env = bridge_env();
    if (env == NULL) {
        return NULL;
    }
    if ((*env)->PushLocalFrame(env, 8) != 0) {
        (*env)->ExceptionClear(env);
        return NULL;
    }
    char *result = NULL;
    jstring jmod = (*env)->NewStringUTF(env, module);
    jstring jmeth = (*env)->NewStringUTF(env, method);
    jbyteArray jargs = make_bytes(env, args_json ? args_json : "[]");
    if (jmod != NULL && jmeth != NULL && jargs != NULL) {
        jbyteArray jres = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_cls, g_call_mid, jmod, jmeth, jargs);
        if ((*env)->ExceptionCheck(env)) {
            (*env)->ExceptionDescribe(env);
            (*env)->ExceptionClear(env);
            jres = NULL;
        }
        result = dup_bytes(env, jres);
    } else if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
    }
    (*env)->PopLocalFrame(env, NULL);
    return result;
}

int hoa_bridge_subscribe(const char *module, hoa_bridge_event_cb cb, void *user)
{
    int id = 0;
    if (module == NULL || cb == NULL) {
        return 0;
    }
    pthread_once(&g_sub_once, init_sub_mutex);
    pthread_mutex_lock(&g_sub_mu);
    for (int i = 0; i < HOA_BRIDGE_MAX_SUBS; ++i) {
        if (g_subs[i].id == 0) {
            id = g_next_sub_id++;
            if (g_next_sub_id <= 0) {
                g_next_sub_id = 1;
            }
            g_subs[i].id = id;
            strncpy(g_subs[i].module, module, HOA_BRIDGE_MODULE_MAX - 1);
            g_subs[i].module[HOA_BRIDGE_MODULE_MAX - 1] = '\0';
            g_subs[i].cb = cb;
            g_subs[i].user = user;
            break;
        }
    }
    pthread_mutex_unlock(&g_sub_mu);
    if (id == 0) {
        LOGE("hoa_bridge_subscribe(%s): subscriber table full", module);
    }
    return id;
}

void hoa_bridge_unsubscribe(int id)
{
    if (id <= 0) {
        return;
    }
    pthread_once(&g_sub_once, init_sub_mutex);
    /* Blocks until an in-flight dispatch on another thread completes. */
    pthread_mutex_lock(&g_sub_mu);
    for (int i = 0; i < HOA_BRIDGE_MAX_SUBS; ++i) {
        if (g_subs[i].id == id) {
            memset(&g_subs[i], 0, sizeof(g_subs[i]));
            break;
        }
    }
    pthread_mutex_unlock(&g_sub_mu);
}

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_platform_HoaPlatformBridge_nativeEmit(
    JNIEnv *env, jclass clazz, jstring jmodule, jstring jevent, jbyteArray jpayload)
{
    (void)clazz;
    if (jmodule == NULL || jevent == NULL) {
        return;
    }
    const char *module = (*env)->GetStringUTFChars(env, jmodule, NULL);
    const char *event = (*env)->GetStringUTFChars(env, jevent, NULL);
    char *payload = dup_bytes(env, jpayload);
    if (module != NULL && event != NULL) {
        pthread_once(&g_sub_once, init_sub_mutex);
        pthread_mutex_lock(&g_sub_mu);
        for (int i = 0; i < HOA_BRIDGE_MAX_SUBS; ++i) {
            if (g_subs[i].id != 0 && g_subs[i].cb != NULL && strcmp(g_subs[i].module, module) == 0) {
                g_subs[i].cb(module, event, payload ? payload : "null", g_subs[i].user);
            }
        }
        pthread_mutex_unlock(&g_sub_mu);
    }
    if (module != NULL) {
        (*env)->ReleaseStringUTFChars(env, jmodule, module);
    }
    if (event != NULL) {
        (*env)->ReleaseStringUTFChars(env, jevent, event);
    }
    free(payload);
}
