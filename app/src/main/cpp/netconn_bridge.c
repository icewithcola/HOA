/*
 * netconn_bridge.c -- OHOS OH_NetConn_* C NDK bridge for libb.so.
 *
 * Provides OH_NetConn_HasDefaultNet (wired to Android ConnectivityManager
 * via HoaNetConnBridge JNI when initialized, with safe fallback) and safe
 * default stubs for related OH_NetConn_* NDK functions.
 */

#include <android/log.h>
#include <jni.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <time.h>

#define LOG_TAG "HOA-NETCONN"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

static JavaVM *g_jvm = NULL;
static jclass g_bridge_cls = NULL;
static jmethodID g_has_default_net_mid = NULL;

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_net_HoaNetConnBridge_nativeInit(JNIEnv *env, jclass clazz)
{
    if (!env) return;
    if (!g_jvm) {
        (*env)->GetJavaVM(env, &g_jvm);
    }
    if (!g_bridge_cls) {
        g_bridge_cls = (jclass)(*env)->NewGlobalRef(env, clazz);
        if (g_bridge_cls) {
            g_has_default_net_mid = (*env)->GetStaticMethodID(
                env, g_bridge_cls, "hasDefaultNet", "()Z");
        }
    }
    LOGD("HoaNetConnBridge_nativeInit OK (mid=%p)", (void *)g_has_default_net_mid);
}

int32_t OH_NetConn_HasDefaultNet(int32_t *hasDefaultNet)
{
    if (!hasDefaultNet) {
        return 2100001; /* NETMANAGER_ERR_INVALID_PARAMETER */
    }
    // Net state is polled by some HAPs and the JNI path costs an
    // Attach/Detach pair on native threads plus a ConnectivityManager binder
    // round-trip per call.  Cache the answer for a short window.
    static int64_t cached_at_ms = -1;
    static int32_t cached_value = 1;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    int64_t now_ms = (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;
    if (cached_at_ms >= 0 && now_ms - cached_at_ms < 1000LL) {
        *hasDefaultNet = cached_value;
        return 0;
    }
    if (g_jvm && g_bridge_cls && g_has_default_net_mid) {
        JNIEnv *env = NULL;
        int attached = 0;
        jint rc = (*g_jvm)->GetEnv(g_jvm, (void **)&env, JNI_VERSION_1_6);
        if (rc == JNI_EDETACHED) {
            if ((*g_jvm)->AttachCurrentThread(g_jvm, &env, NULL) == JNI_OK) {
                attached = 1;
            } else {
                env = NULL;
            }
        }
        if (env) {
            jboolean res = (*env)->CallStaticBooleanMethod(
                env, g_bridge_cls, g_has_default_net_mid);
            if ((*env)->ExceptionCheck(env)) {
                (*env)->ExceptionClear(env);
                *hasDefaultNet = 1;
            } else {
                *hasDefaultNet = res ? 1 : 0;
            }
            if (attached) {
                (*g_jvm)->DetachCurrentThread(g_jvm);
            }
            cached_value = *hasDefaultNet;
            cached_at_ms = now_ms;
            return 0;
        }
    }
    LOGD("OH_NetConn_HasDefaultNet: JNI not initialized, returning default=1");
    *hasDefaultNet = 1;
    return 0;
}

typedef struct {
    int32_t netId;
} NetConn_NetHandle_Stub;

int32_t OH_NetConn_GetDefaultNet(NetConn_NetHandle_Stub *netHandle)
{
    if (!netHandle) return 2100001;
    netHandle->netId = 100;
    return 0;
}

int32_t OH_NetConn_IsDefaultNetMetered(int32_t *isMetered)
{
    if (!isMetered) return 2100001;
    *isMetered = 0;
    return 0;
}

int32_t OH_NetConn_GetConnectionProperties(void *netHandle, void *prop)
{
    (void)netHandle;
    if (!prop) return 2100001;
    LOGW("OH_NetConn_GetConnectionProperties: stub");
    return 0;
}

int32_t OH_NetConn_GetNetCapabilities(void *netHandle, void *netCapabilities)
{
    (void)netHandle;
    if (!netCapabilities) return 2100001;
    LOGW("OH_NetConn_GetNetCapabilities: stub");
    return 0;
}

int32_t OH_NetConn_GetDefaultHttpProxy(void *httpProxy)
{
    if (!httpProxy) return 2100001;
    return 0;
}

int32_t OH_NetConn_GetAllNets(void *netHandleList)
{
    if (!netHandleList) return 2100001;
    return 0;
}

int32_t OH_NetConn_BindSocket(int32_t socketFd, void *netHandle)
{
    (void)socketFd; (void)netHandle;
    return 0;
}

int32_t OH_NetConn_RegisterDefaultNetConnCallback(void *cb, uint32_t *callbackId)
{
    (void)cb;
    if (callbackId) *callbackId = 1;
    return 0;
}

int32_t OH_NetConn_RegisterNetConnCallback(void *specifier, void *cb, uint32_t timeout, uint32_t *callbackId)
{
    (void)specifier; (void)cb; (void)timeout;
    if (callbackId) *callbackId = 1;
    return 0;
}

int32_t OH_NetConn_UnregisterNetConnCallback(uint32_t callbackId)
{
    (void)callbackId;
    return 0;
}
