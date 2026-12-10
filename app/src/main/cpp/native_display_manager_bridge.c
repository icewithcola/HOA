/*
 * native_display_manager_bridge.c -- OHOS libnative_display_manager.so bridge for HOA.
 *
 * Wires OH_NativeDisplayManager_* to Android DisplayMetrics / Display via
 * HoaDisplayBridge JNI (with safe 1080x2400@480dpi fallback).
 */

#include <android/log.h>
#include <jni.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "HOA-DISPLAY"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

typedef int32_t NativeDisplayManager_ErrorCode;
#define DISPLAY_MANAGER_OK 0
#define DISPLAY_MANAGER_ERROR_INVALID_PARAM 401

typedef struct {
    int32_t left;
    int32_t top;
    uint32_t width;
    uint32_t height;
} NativeDisplayManager_Rect;

typedef struct {
    int32_t number;
    NativeDisplayManager_Rect *rects;
} NativeDisplayManager_WaterfallDisplayAreaRects;

typedef struct {
    int32_t boundingRectsLength;
    NativeDisplayManager_Rect *boundingRects;
    NativeDisplayManager_WaterfallDisplayAreaRects waterfallDisplayAreaRects;
} NativeDisplayManager_CutoutInfo;

typedef struct {
    uint64_t id;
    char *name;
    bool isAlive;
    int32_t width;
    int32_t height;
    int32_t physicalWidth;
    int32_t physicalHeight;
    uint32_t refreshRate;
    uint32_t availableWidth;
    uint32_t availableHeight;
    int32_t densityDpi;
    float densityPixels;
    float scaledDensity;
    float xDpi;
    float yDpi;
    int32_t rotation;
    int32_t state;
    int32_t orientation;
} NativeDisplayManager_DisplayInfo;

typedef struct {
    uint32_t displaysLength;
    NativeDisplayManager_DisplayInfo *displaysInfo;
} NativeDisplayManager_DisplaysInfo;

static int32_t g_width = 1080;
static int32_t g_height = 2400;
static int32_t g_density_dpi = 480;
static float g_density_pixels = 3.0f;
static float g_scaled_density = 3.0f;
static float g_xdpi = 480.0f;
static float g_ydpi = 480.0f;
static uint32_t g_refresh_rate = 60;
static int32_t g_rotation = 0;

JNIEXPORT void JNICALL
Java_app_hackeris_hoa_display_HoaDisplayBridge_nativeUpdateDisplayMetrics(
    JNIEnv *env, jclass clazz, jint width, jint height, jint densityDpi,
    jfloat density, jfloat scaledDensity, jfloat xdpi, jfloat ydpi,
    jint refreshRate, jint rotation)
{
    (void)env; (void)clazz;
    if (width > 0) g_width = width;
    if (height > 0) g_height = height;
    if (densityDpi > 0) g_density_dpi = densityDpi;
    if (density > 0.0f) g_density_pixels = density;
    if (scaledDensity > 0.0f) g_scaled_density = scaledDensity;
    if (xdpi > 0.0f) g_xdpi = xdpi;
    if (ydpi > 0.0f) g_ydpi = ydpi;
    if (refreshRate > 0) g_refresh_rate = (uint32_t)refreshRate;
    g_rotation = rotation;
    LOGD("DisplayMetrics updated: %dx%d dpi=%d density=%.2f rr=%u rot=%d",
         g_width, g_height, g_density_dpi, g_density_pixels, g_refresh_rate, g_rotation);
}

static void fill_display_info(NativeDisplayManager_DisplayInfo *info)
{
    memset(info, 0, sizeof(*info));
    info->id = 0;
    info->name = strdup("default");
    info->isAlive = true;
    info->width = g_width;
    info->height = g_height;
    info->physicalWidth = g_width;
    info->physicalHeight = g_height;
    info->refreshRate = g_refresh_rate;
    info->availableWidth = (uint32_t)g_width;
    info->availableHeight = (uint32_t)g_height;
    info->densityDpi = g_density_dpi;
    info->densityPixels = g_density_pixels;
    info->scaledDensity = g_scaled_density;
    info->xDpi = g_xdpi;
    info->yDpi = g_ydpi;
    info->rotation = g_rotation;
    info->state = 2; /* DISPLAY_STATE_ON */
    info->orientation = (g_width > g_height) ? 1 : 0;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayId(uint64_t *displayId)
{
    if (!displayId) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayId = 0;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayWidth(int32_t *displayWidth)
{
    if (!displayWidth) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayWidth = g_width;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayHeight(int32_t *displayHeight)
{
    if (!displayHeight) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayHeight = g_height;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayRotation(int32_t *displayRotation)
{
    if (!displayRotation) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayRotation = g_rotation;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayOrientation(int32_t *displayOrientation)
{
    if (!displayOrientation) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayOrientation = (g_width > g_height) ? 1 : 0;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayVirtualPixelRatio(float *virtualPixels)
{
    if (!virtualPixels) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *virtualPixels = g_density_pixels;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayRefreshRate(uint32_t *refreshRate)
{
    if (!refreshRate) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *refreshRate = g_refresh_rate;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayDensityDpi(int32_t *densityDpi)
{
    if (!densityDpi) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *densityDpi = g_density_dpi;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayDensityPixels(float *densityPixels)
{
    if (!densityPixels) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *densityPixels = g_density_pixels;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayScaledDensity(float *scaledDensity)
{
    if (!scaledDensity) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *scaledDensity = g_scaled_density;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayDensityXdpi(float *xDpi)
{
    if (!xDpi) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *xDpi = g_xdpi;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDefaultDisplayDensityYdpi(float *yDpi)
{
    if (!yDpi) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *yDpi = g_ydpi;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_CreateDefaultDisplayCutoutInfo(
    NativeDisplayManager_CutoutInfo **cutoutInfo)
{
    if (!cutoutInfo) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *cutoutInfo = (NativeDisplayManager_CutoutInfo *)calloc(1, sizeof(NativeDisplayManager_CutoutInfo));
    return *cutoutInfo ? DISPLAY_MANAGER_OK : 1400003;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_DestroyDefaultDisplayCutoutInfo(
    NativeDisplayManager_CutoutInfo *cutoutInfo)
{
    if (cutoutInfo) {
        free(cutoutInfo->boundingRects);
        free(cutoutInfo->waterfallDisplayAreaRects.rects);
        free(cutoutInfo);
    }
    return DISPLAY_MANAGER_OK;
}

bool OH_NativeDisplayManager_IsFoldable(void) { return false; }

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetFoldDisplayMode(int32_t *displayMode)
{
    if (!displayMode) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayMode = 0; /* UNKNOWN */
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_RegisterFoldDisplayModeChangeListener(
    void (*listener)(int32_t), uint32_t *listenerIndex)
{
    (void)listener;
    if (listenerIndex) *listenerIndex = 1;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_UnregisterFoldDisplayModeChangeListener(uint32_t listenerIndex)
{
    (void)listenerIndex;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_RegisterDisplayChangeListener(
    void (*listener)(uint64_t), uint32_t *listenerIndex)
{
    (void)listener;
    if (listenerIndex) *listenerIndex = 1;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_UnregisterDisplayChangeListener(uint32_t listenerIndex)
{
    (void)listenerIndex;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_RegisterAvailableAreaChangeListener(
    void (*listener)(uint64_t), uint32_t *listenerIndex)
{
    (void)listener;
    if (listenerIndex) *listenerIndex = 1;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_UnregisterAvailableAreaChangeListener(uint32_t listenerIndex)
{
    (void)listenerIndex;
    return DISPLAY_MANAGER_OK;
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_CreateAllDisplays(
    NativeDisplayManager_DisplaysInfo **allDisplays)
{
    if (!allDisplays) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    NativeDisplayManager_DisplaysInfo *arr = (NativeDisplayManager_DisplaysInfo *)calloc(1, sizeof(*arr));
    if (!arr) return 1400003;
    arr->displaysLength = 1;
    arr->displaysInfo = (NativeDisplayManager_DisplayInfo *)calloc(1, sizeof(NativeDisplayManager_DisplayInfo));
    if (!arr->displaysInfo) { free(arr); return 1400003; }
    fill_display_info(&arr->displaysInfo[0]);
    *allDisplays = arr;
    return DISPLAY_MANAGER_OK;
}

void OH_NativeDisplayManager_DestroyAllDisplays(NativeDisplayManager_DisplaysInfo *allDisplays)
{
    if (!allDisplays) return;
    for (uint32_t i = 0; i < allDisplays->displaysLength; i++) {
        free(allDisplays->displaysInfo[i].name);
    }
    free(allDisplays->displaysInfo);
    free(allDisplays);
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_CreateDisplayById(
    uint32_t displayId, NativeDisplayManager_DisplayInfo **displayInfo)
{
    (void)displayId;
    if (!displayInfo) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    *displayInfo = (NativeDisplayManager_DisplayInfo *)calloc(1, sizeof(NativeDisplayManager_DisplayInfo));
    if (!*displayInfo) return 1400003;
    fill_display_info(*displayInfo);
    return DISPLAY_MANAGER_OK;
}

void OH_NativeDisplayManager_DestroyDisplay(NativeDisplayManager_DisplayInfo *displayInfo)
{
    if (!displayInfo) return;
    free(displayInfo->name);
    free(displayInfo);
}

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_CreatePrimaryDisplay(
    NativeDisplayManager_DisplayInfo **displayInfo)
{
    return OH_NativeDisplayManager_CreateDisplayById(0, displayInfo);
}

bool OH_NativeDisplayManager_IsCaptured(void) { return false; }

NativeDisplayManager_ErrorCode OH_NativeDisplayManager_GetDisplayAvailableArea(
    uint64_t displayId, NativeDisplayManager_Rect **availableArea)
{
    (void)displayId;
    if (!availableArea) return DISPLAY_MANAGER_ERROR_INVALID_PARAM;
    NativeDisplayManager_Rect *r = (NativeDisplayManager_Rect *)calloc(1, sizeof(*r));
    if (!r) return 1400003;
    r->width = (uint32_t)g_width;
    r->height = (uint32_t)g_height;
    *availableArea = r;
    return DISPLAY_MANAGER_OK;
}
