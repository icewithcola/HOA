/*
 * deviceinfo_jni.c -- JNI bridge between app.hackeris.hoa.deviceinfo.HoaDeviceInfoBridge
 * and libdeviceinfo_ndk.z.so (deviceinfo_ndk_stub.c).
 */

#include <jni.h>
#include <stddef.h>

#include "hoa_deviceinfo_internal.h"

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_deviceinfo_HoaDeviceInfoBridge_nativeInit(
    JNIEnv *env, jclass clazz, jstring shmPath)
{
    (void)clazz;
    if (!shmPath) return;
    const char *cpath = (*env)->GetStringUTFChars(env, shmPath, NULL);
    if (cpath) {
        hoa_deviceinfo_set_shm_path(cpath);
        (*env)->ReleaseStringUTFChars(env, shmPath, cpath);
    }
}
