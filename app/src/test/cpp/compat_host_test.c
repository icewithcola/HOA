#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200809L
#endif
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <arpa/inet.h>
#include <assert.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

/* ── Declarations from pixelmap_ndk_bridge.c ────────────────────────────── */

typedef int32_t Image_ErrorCode;
typedef struct OH_PixelmapNative OH_PixelmapNative;
typedef struct OH_Pixelmap_ImageInfo OH_Pixelmap_ImageInfo;
typedef struct OH_Pixelmap_InitializationOptions OH_Pixelmap_InitializationOptions;

typedef struct { uint32_t width; uint32_t height; } Image_Size;
typedef struct { uint32_t x, y, width, height; } Image_Region;
typedef struct { float x, y; } Image_Scale;
typedef struct {
    uint8_t *pixels;
    size_t pixelsSize;
    uint32_t offset;
    uint32_t stride;
    struct { uint32_t x, y, width, height; } region;
} Image_PositionArea;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t rowSize;
    int32_t pixelFormat;
} OhosPixelMapInfo;

typedef struct {
    uint32_t width;
    uint32_t height;
    int32_t pixelFormat;
    int32_t editable;
    int32_t alphaType;
} OhosPixelMapCreateOps;

extern Image_ErrorCode OH_PixelmapInitializationOptions_Create(OH_Pixelmap_InitializationOptions **options);
extern Image_ErrorCode OH_PixelmapInitializationOptions_Release(OH_Pixelmap_InitializationOptions *options);
extern Image_ErrorCode OH_PixelmapInitializationOptions_SetWidth(OH_Pixelmap_InitializationOptions *options, uint32_t width);
extern Image_ErrorCode OH_PixelmapInitializationOptions_SetHeight(OH_Pixelmap_InitializationOptions *options, uint32_t height);
extern Image_ErrorCode OH_PixelmapInitializationOptions_SetPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t pixelFormat);
extern Image_ErrorCode OH_PixelmapInitializationOptions_SetSrcPixelFormat(OH_Pixelmap_InitializationOptions *options, int32_t srcPixelFormat);
extern Image_ErrorCode OH_PixelmapInitializationOptions_SetAlphaType(OH_Pixelmap_InitializationOptions *options, int32_t alphaType);

extern Image_ErrorCode OH_PixelmapImageInfo_Create(OH_Pixelmap_ImageInfo **info);
extern Image_ErrorCode OH_PixelmapImageInfo_Release(OH_Pixelmap_ImageInfo *info);
extern Image_ErrorCode OH_PixelmapImageInfo_GetWidth(OH_Pixelmap_ImageInfo *info, uint32_t *width);
extern Image_ErrorCode OH_PixelmapImageInfo_GetHeight(OH_Pixelmap_ImageInfo *info, uint32_t *height);
extern Image_ErrorCode OH_PixelmapImageInfo_GetRowStride(OH_Pixelmap_ImageInfo *info, uint32_t *rowStride);
extern Image_ErrorCode OH_PixelmapImageInfo_GetPixelFormat(OH_Pixelmap_ImageInfo *info, int32_t *pixelFormat);
extern Image_ErrorCode OH_PixelmapImageInfo_GetAlphaType(OH_Pixelmap_ImageInfo *info, int32_t *alphaType);
extern Image_ErrorCode OH_PixelmapImageInfo_GetDynamicRange(OH_Pixelmap_ImageInfo *info, bool *isHdr);

extern Image_ErrorCode OH_PixelmapNative_CreatePixelmap(uint8_t *data, size_t dataLength,
    OH_Pixelmap_InitializationOptions *options, OH_PixelmapNative **pixelmap);
extern Image_ErrorCode OH_PixelmapNative_GetImageInfo(OH_PixelmapNative *pixelmap, OH_Pixelmap_ImageInfo *imageInfo);
extern Image_ErrorCode OH_PixelmapNative_ReadPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize);
extern Image_ErrorCode OH_PixelmapNative_WritePixels(OH_PixelmapNative *pixelmap, uint8_t *source, size_t bufferSize);
extern Image_ErrorCode OH_PixelmapNative_ReadPixelsFromArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area);
extern Image_ErrorCode OH_PixelmapNative_WritePixelsToArea(OH_PixelmapNative *pixelmap, Image_PositionArea *area);
extern Image_ErrorCode OH_PixelmapNative_GetArgbPixels(OH_PixelmapNative *pixelmap, uint8_t *destination, size_t *bufferSize);
extern Image_ErrorCode OH_PixelmapNative_SetOpacity(OH_PixelmapNative *pixelmap, float value);
extern Image_ErrorCode OH_PixelmapNative_ApplyScale(OH_PixelmapNative *pixelmap, float scaleX, float scaleY);
extern Image_ErrorCode OH_PixelmapNative_ApplyScaleWithAntiAliasing(OH_PixelmapNative *pixelmap, float scaleX, float scaleY, int32_t level);
extern Image_ErrorCode OH_PixelmapNative_ApplyRotate(OH_PixelmapNative *pixelmap, float angle);
extern Image_ErrorCode OH_PixelmapNative_ApplyFlip(OH_PixelmapNative *pixelmap, bool horizontal, bool vertical);
extern Image_ErrorCode OH_PixelmapNative_ApplyCrop(OH_PixelmapNative *pixelmap, Image_Region *region);
extern Image_ErrorCode OH_PixelmapNative_ApplyTranslate(OH_PixelmapNative *pixelmap, float x, float y);
extern Image_ErrorCode OH_PixelmapNative_CreateAlphaPixelmap(OH_PixelmapNative *src, OH_PixelmapNative **dst);
extern Image_ErrorCode OH_PixelmapNative_CreateCroppedAndScaledPixelMap(OH_PixelmapNative *src, Image_Region *region,
    Image_Scale *scale, int32_t level, OH_PixelmapNative **dst);
extern Image_ErrorCode OH_PixelmapNative_ConvertAlphaType(OH_PixelmapNative *src, OH_PixelmapNative *dst, bool isPremul);
extern Image_ErrorCode OH_PixelMapNative_ConvertPixelFormat(OH_PixelmapNative *src, OH_PixelmapNative **dst, int32_t dstFormat);
extern Image_ErrorCode OH_PixelmapNative_ToSdr(OH_PixelmapNative *pixelmap);
extern Image_ErrorCode OH_PixelmapNative_SetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void *value);
extern Image_ErrorCode OH_PixelmapNative_GetMetadata(OH_PixelmapNative *pixelmap, int32_t key, void **value);
extern Image_ErrorCode OH_PixelmapNative_GetUniqueId(OH_PixelmapNative *pixelmap, uint32_t *uniqueId);
extern Image_ErrorCode OH_PixelmapNative_Destroy(OH_PixelmapNative **pixelmap);
extern Image_ErrorCode OH_PixelmapNative_Release(OH_PixelmapNative *pixelmap);

extern int32_t OH_PixelMap_CreatePixelMap(void *env, OhosPixelMapCreateOps info, void *buf, size_t len, void **res);
extern int32_t OH_PixelMap_GetImageInfo(const void *native, OhosPixelMapInfo *info);
extern int32_t OH_PixelMap_Crop(const void *native, int32_t x, int32_t y, int32_t w, int32_t h);
extern int32_t OH_PixelMap_Rotate(const void *native, float angle);
extern int32_t OH_PixelMap_Flip(const void *native, int32_t x, int32_t y);
extern int32_t OH_PixelMap_SetOpacity(const void *native, float opacity);

/* ── Declarations from ohos_compat_impl.c & image_source_ndk_stub.c ─────── */

typedef struct { char *data; size_t size; } Image_String;
typedef Image_String Image_MimeType;

typedef struct OH_ImageSourceNative OH_ImageSourceNative;
typedef struct OH_ImageSource_Info OH_ImageSource_Info;
typedef struct OH_DecodingOptions OH_DecodingOptions;
typedef struct OH_ImageRawData OH_ImageRawData;
typedef struct OH_ImagePackerNative OH_ImagePackerNative;
typedef struct OH_PackingOptions OH_PackingOptions;

extern int32_t OH_ImageSourceInfo_Create(OH_ImageSource_Info **info);
extern int32_t OH_ImageSourceInfo_GetWidth(OH_ImageSource_Info *info, uint32_t *width);
extern int32_t OH_ImageSourceInfo_GetHeight(OH_ImageSource_Info *info, uint32_t *height);
extern int32_t OH_ImageSourceInfo_GetMimeType(OH_ImageSource_Info *info, void *mimeType);
extern int32_t OH_ImageSourceInfo_Release(OH_ImageSource_Info *info);

extern int32_t OH_DecodingOptions_Create(OH_DecodingOptions **options);
extern int32_t OH_DecodingOptions_Release(OH_DecodingOptions *options);
extern int32_t OH_DecodingOptions_SetDesiredSize(OH_DecodingOptions *options, Image_Size *desiredSize);
extern int32_t OH_DecodingOptions_SetCropRegion(OH_DecodingOptions *options, Image_Region *cropRegion);
extern int32_t OH_DecodingOptions_SetRotate(OH_DecodingOptions *options, float rotate);

extern int32_t OH_ImageSourceNative_CreateFromData(uint8_t *data, size_t dataSize, OH_ImageSourceNative **res);
extern int32_t OH_ImageSourceNative_CreateFromFd(int32_t fd, OH_ImageSourceNative **res);
extern int32_t OH_ImageSourceNative_CreateFromUri(char *uri, size_t uriSize, OH_ImageSourceNative **res);
extern int32_t OH_ImageSourceNative_Release(OH_ImageSourceNative *source);
extern int32_t OH_ImageSourceNative_GetSupportedFormats(Image_MimeType **supportedFormats, size_t *length);
extern int32_t OH_ImageSourceNative_GetImageInfo(OH_ImageSourceNative *source, int32_t index, OH_ImageSource_Info *info);
extern int32_t OH_ImageSourceNative_GetFrameCount(OH_ImageSourceNative *source, uint32_t *frameCount);
extern int32_t OH_ImageSourceNative_GetDelayTimeList(OH_ImageSourceNative *source, int32_t *delayTimeList, size_t size);
extern int32_t OH_ImageSourceNative_CreatePixelmap(OH_ImageSourceNative *source, OH_DecodingOptions *options, OH_PixelmapNative **pixelmap);
extern int32_t OH_ImageSourceNative_GetImageProperty(OH_ImageSourceNative *source, Image_String *key, Image_String *value);
extern int32_t OH_ImageSourceNative_ModifyImageProperty(OH_ImageSourceNative *source, Image_String *key, Image_String *value);
extern int32_t OH_ImageSourceNative_ReadImageMetadataByType(OH_ImageSourceNative *source,
    uint32_t index, int32_t *metadataTypes, size_t typeCount, void **metadatas, size_t *metadataCount);
extern int32_t OH_ImageSourceNative_CreateImageRawData(OH_ImageSourceNative *source, OH_ImageRawData **rawData);
extern int32_t OH_ImageSourceNative_DestroyImageRawData(OH_ImageRawData *rawData);
extern int32_t OH_ImageSourceNative_GetBufferFromRawData(const OH_ImageRawData *rawData, uint8_t **data, size_t *length);
extern int32_t OH_ImageSourceNative_GetBitsPerPixelFromRawData(const OH_ImageRawData *rawData, uint8_t *bitsPerPixel);

extern int32_t OH_PackingOptions_Create(OH_PackingOptions **options);
extern int32_t OH_PackingOptions_Release(OH_PackingOptions *options);
extern int32_t OH_PackingOptions_SetMimeType(OH_PackingOptions *options, Image_MimeType *mimeType);
extern int32_t OH_ImagePackerNative_Create(OH_ImagePackerNative **imagePacker);
extern int32_t OH_ImagePackerNative_Release(OH_ImagePackerNative *imagePacker);
extern int32_t OH_ImagePackerNative_GetSupportedFormats(Image_MimeType **supportedFormats, size_t *length);
extern int32_t OH_ImagePackerNative_PackToDataFromPixelmap(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PixelmapNative *pixelmap, uint8_t *outData, size_t *size);
extern int32_t OH_ImagePackerNative_PackToFileFromPixelmap(OH_ImagePackerNative *imagePacker,
    OH_PackingOptions *options, OH_PixelmapNative *pixelmap, int32_t fd);

/* Legacy MDK OH_ImageSource_* */
typedef struct ImageSourceNative_ ImageSourceNative;
struct OhosImageSourceInfo {
    int32_t pixelFormat;
    int32_t colorSpace;
    int32_t alphaType;
    int32_t density;
    struct { int32_t width; int32_t height; } size;
};
struct OhosImageDecodingOps {
    int32_t editable;
    int32_t pixelFormat;
    int32_t fitDensity;
    uint32_t index;
    uint32_t sampleSize;
    uint32_t rotate;
    struct { int32_t width; int32_t height; } desiredSize;
    struct { int32_t x; int32_t y; int32_t width; int32_t height; } desiredRegion;
};
struct OhosImageSourceUpdateData {
    uint8_t *buffer;
    size_t bufferSize;
    uint32_t offset;
    uint32_t updateLength;
    int8_t isCompleted;
};
struct OhosImageSourceSupportedFormat { char *format; size_t size; };
struct OhosImageSourceSupportedFormatList {
    struct OhosImageSourceSupportedFormat **supportedFormatList;
    size_t size;
};
extern int32_t OH_ImageSource_CreateFromData(void *env, uint8_t *data, size_t dataSize, void *ops, void **res);
extern int32_t OH_ImageSource_CreateIncrementalFromData(void *env, uint8_t *data, size_t dataSize, void *ops, void **res);
extern int32_t OH_ImageSource_UpdateData(const ImageSourceNative *native, struct OhosImageSourceUpdateData *data);
extern ImageSourceNative *OH_ImageSource_InitNative(void *env, void *source);
extern int32_t OH_ImageSource_GetImageInfo(const ImageSourceNative *native, int32_t index, struct OhosImageSourceInfo *info);
extern int32_t OH_ImageSource_CreatePixelMap(const ImageSourceNative *native, struct OhosImageDecodingOps *ops, void **res);
extern int32_t OH_ImageSource_CreatePixelMapList(const ImageSourceNative *native, struct OhosImageDecodingOps *ops, void **res);
extern int32_t OH_ImageSource_GetSupportedFormats(struct OhosImageSourceSupportedFormatList *res);
extern int32_t OH_ImageSource_Release(ImageSourceNative *native);

/* ── VSync & DisplaySoloist ─────────────────────────────────────────────── */

typedef struct OH_NativeVSync OH_NativeVSync;
typedef void (*OH_NativeVSync_FrameCallback)(long long timestamp, void *data);
typedef struct { int32_t min, max, expected; } OH_NativeVSync_ExpectedRateRange;
extern OH_NativeVSync *OH_NativeVSync_Create(const char *name, unsigned int length);
extern void OH_NativeVSync_Destroy(OH_NativeVSync *nativeVsync);
extern int OH_NativeVSync_RequestFrame(OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data);
extern int OH_NativeVSync_RequestFrameWithMultiCallback(OH_NativeVSync *nativeVsync, OH_NativeVSync_FrameCallback callback, void *data);
extern int OH_NativeVSync_GetPeriod(OH_NativeVSync *nativeVsync, long long *period);
extern int OH_NativeVSync_SetExpectedFrameRateRange(OH_NativeVSync *nativeVsync, OH_NativeVSync_ExpectedRateRange *range);

typedef struct OH_DisplaySoloist OH_DisplaySoloist;
typedef void (*OH_DisplaySoloist_FrameCallback)(long long timestamp, long long targetTimestamp, void *data);
typedef struct { int32_t min, max, expected; } DisplaySoloist_ExpectedRateRange;
extern OH_DisplaySoloist *OH_DisplaySoloist_Create(bool useExclusiveThread);
extern int32_t OH_DisplaySoloist_Destroy(OH_DisplaySoloist *displaySoloist);
extern int32_t OH_DisplaySoloist_Start(OH_DisplaySoloist *displaySoloist, OH_DisplaySoloist_FrameCallback callback, void *data);
extern int32_t OH_DisplaySoloist_Stop(OH_DisplaySoloist *displaySoloist);
extern int32_t OH_DisplaySoloist_SetExpectedFrameRateRange(OH_DisplaySoloist *displaySoloist, DisplaySoloist_ExpectedRateRange *range);

/* ── Media: AVFormat, AVBuffer, AVCapability, AVCodec, AVPlayer ─────────── */

typedef struct OH_AVFormat OH_AVFormat;
typedef struct OH_AVBuffer OH_AVBuffer;
typedef struct OH_AVMemory OH_AVMemory;
typedef struct OH_AVCodec OH_AVCodec;
typedef struct OH_AVCapability OH_AVCapability;
typedef struct OH_AVPlayer OH_AVPlayer;

typedef struct { int64_t pts; int32_t size; int32_t offset; uint32_t flags; } OH_AVCodecBufferAttr;
typedef struct { int32_t minVal; int32_t maxVal; } OH_AVRange;
typedef struct {
    void (*onError)(OH_AVCodec *codec, int32_t errorCode, void *userData);
    void (*onStreamChanged)(OH_AVCodec *codec, OH_AVFormat *format, void *userData);
    void (*onNeedInputBuffer)(OH_AVCodec *codec, uint32_t index, OH_AVBuffer *buffer, void *userData);
    void (*onNewOutputBuffer)(OH_AVCodec *codec, uint32_t index, OH_AVBuffer *buffer, void *userData);
} OH_AVCodecCallback;

extern OH_AVFormat *OH_AVFormat_Create(void);
extern OH_AVFormat *OH_AVFormat_CreateVideoFormat(const char *mimeType, int32_t width, int32_t height);
extern OH_AVFormat *OH_AVFormat_CreateAudioFormat(const char *mimeType, int32_t sampleRate, int32_t channelCount);
extern void OH_AVFormat_Destroy(OH_AVFormat *format);
extern bool OH_AVFormat_SetIntValue(OH_AVFormat *format, const char *key, int32_t value);
extern bool OH_AVFormat_GetIntValue(OH_AVFormat *format, const char *key, int32_t *out);
extern bool OH_AVFormat_SetStringValue(OH_AVFormat *format, const char *key, const char *value);
extern bool OH_AVFormat_GetStringValue(OH_AVFormat *format, const char *key, const char **out);
extern bool OH_AVFormat_SetBuffer(OH_AVFormat *format, const char *key, const uint8_t *addr, size_t size);
extern bool OH_AVFormat_GetBuffer(OH_AVFormat *format, const char *key, uint8_t **addr, size_t *size);
extern bool OH_AVFormat_Copy(OH_AVFormat *to, OH_AVFormat *from);
extern const char *OH_AVFormat_DumpInfo(OH_AVFormat *format);
extern uint32_t OH_AVFormat_GetKeyCount(OH_AVFormat *format);

extern OH_AVBuffer *OH_AVBuffer_Create(int32_t capacity);
extern int32_t OH_AVBuffer_Destroy(OH_AVBuffer *buffer);
extern uint8_t *OH_AVBuffer_GetAddr(OH_AVBuffer *buffer);
extern int32_t OH_AVBuffer_GetCapacity(OH_AVBuffer *buffer);
extern int32_t OH_AVBuffer_SetBufferAttr(OH_AVBuffer *buffer, const OH_AVCodecBufferAttr *attr);
extern int32_t OH_AVBuffer_GetBufferAttr(OH_AVBuffer *buffer, OH_AVCodecBufferAttr *attr);

extern OH_AVCapability *OH_AVCodec_GetCapability(const char *mime, bool isEncoder);
extern OH_AVCapability *OH_AVCodec_GetCapabilityByCategory(const char *mime, bool isEncoder, int32_t category);
extern OH_AVCapability **OH_AVCodec_GetCapabilityList(int32_t codecType, uint32_t *count);
extern bool OH_AVCapability_IsHardware(OH_AVCapability *capability);
extern const char *OH_AVCapability_GetName(OH_AVCapability *capability);
extern bool OH_AVCapability_CheckMimeType(OH_AVCapability *capability, const char *mimeType);
extern bool OH_AVCapability_IsVideoSizeSupported(OH_AVCapability *capability, int32_t width, int32_t height);
extern bool OH_AVCapability_AreVideoSizeAndFrameRateSupported(OH_AVCapability *capability, int32_t width, int32_t height, int32_t frameRate);
extern int32_t OH_AVCapability_GetVideoSupportedPixelFormats(OH_AVCapability *capability, const int32_t **pixelFormats, uint32_t *pixelFormatNum);
extern int32_t OH_AVCapability_GetAudioSupportedSampleRates(OH_AVCapability *capability, const int32_t **sampleRates, uint32_t *sampleRateNum);
extern int32_t OH_AVCapability_GetEncoderBitrateRange(OH_AVCapability *capability, OH_AVRange *bitrateRange);

extern OH_AVCodec *OH_VideoDecoder_CreateByMime(const char *mime);
extern int32_t OH_VideoDecoder_Destroy(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_Configure(OH_AVCodec *codec, OH_AVFormat *format);
extern int32_t OH_VideoDecoder_Prepare(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_Start(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_Stop(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_Flush(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_Reset(OH_AVCodec *codec);
extern int32_t OH_VideoDecoder_IsValid(OH_AVCodec *codec, bool *isValid);
extern int32_t OH_VideoDecoder_RegisterCallback(OH_AVCodec *codec, OH_AVCodecCallback callback, void *userData);
extern int32_t OH_VideoDecoder_QueryInputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs);
extern OH_AVBuffer *OH_VideoDecoder_GetInputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_VideoDecoder_PushInputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_VideoDecoder_QueryOutputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs);
extern OH_AVBuffer *OH_VideoDecoder_GetOutputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_VideoDecoder_FreeOutputBuffer(OH_AVCodec *codec, uint32_t index);
extern OH_AVFormat *OH_VideoDecoder_GetOutputDescription(OH_AVCodec *codec);

extern OH_AVCodec *OH_AudioCodec_CreateByMime(const char *mime, bool isEncoder);
extern int32_t OH_AudioCodec_Destroy(OH_AVCodec *codec);
extern int32_t OH_AudioCodec_Configure(OH_AVCodec *codec, const OH_AVFormat *format);
extern int32_t OH_AudioCodec_Prepare(OH_AVCodec *codec);
extern int32_t OH_AudioCodec_Start(OH_AVCodec *codec);
extern int32_t OH_AudioCodec_Stop(OH_AVCodec *codec);
extern int32_t OH_AudioCodec_QueryInputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs);
extern OH_AVBuffer *OH_AudioCodec_GetInputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_AudioCodec_PushInputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_AudioCodec_QueryOutputBuffer(OH_AVCodec *codec, uint32_t *index, int64_t timeoutUs);
extern OH_AVBuffer *OH_AudioCodec_GetOutputBuffer(OH_AVCodec *codec, uint32_t index);
extern int32_t OH_AudioCodec_FreeOutputBuffer(OH_AVCodec *codec, uint32_t index);

extern OH_AVPlayer *OH_AVPlayer_Create(void);
extern int32_t OH_AVPlayer_SetURLSource(OH_AVPlayer *player, const char *url);
extern int32_t OH_AVPlayer_Prepare(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Play(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Pause(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Stop(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Reset(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Release(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_GetState(OH_AVPlayer *player, int32_t *state);
extern bool OH_AVPlayer_IsPlaying(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_Seek(OH_AVPlayer *player, int32_t mSeconds, int32_t mode);
extern int32_t OH_AVPlayer_GetCurrentTime(OH_AVPlayer *player, int32_t *currentTime);
extern int32_t OH_AVPlayer_SetPlaybackSpeed(OH_AVPlayer *player, int32_t speed);
extern int32_t OH_AVPlayer_GetPlaybackRate(OH_AVPlayer *player, float *rate);
extern int32_t OH_AVPlayer_SetLooping(OH_AVPlayer *player, bool loop);
extern bool OH_AVPlayer_IsLooping(OH_AVPlayer *player);
extern int32_t OH_AVPlayer_SetOnInfoCallback(OH_AVPlayer *player, void *callback, void *userData);

/* ── System / Utility & RCP ─────────────────────────────────────────────── */

typedef struct {
    uint32_t pss, vss, rss, privateDirty, sharedDirty, privateClean, sharedClean;
} HiDebug_NativeMemInfo;

extern int OH_QoS_SetThreadQoS(int level);
extern int OH_QoS_GetThreadQoS(int *level);
extern int OH_QoS_ResetThreadQoS(void);
extern int OH_HiDebug_GetAppNativeMemInfo(HiDebug_NativeMemInfo *memoryInfo);
extern int OH_FileUri_GetUriFromPath(const char *path, unsigned int length, char **result);
extern int OH_FileUri_GetPathFromUri(const char *uri, unsigned int length, char **result);
extern bool OH_FileUri_IsValidUri(const char *uri, unsigned int length);
extern int OH_FileUri_GetFullDirectoryUri(const char *uri, unsigned int length, char **result);
extern int OH_FileUri_GetFileName(const char *uri, unsigned int length, char **result);
extern int32_t OH_AbilityRuntime_ApplicationContextGetBundleName(char *buffer, int32_t bufferSize, int32_t *writeLength);

typedef struct Rcp_HeaderValue { char *value; struct Rcp_HeaderValue *next; } Rcp_HeaderValue;
typedef struct Rcp_HeaderEntry { char *key; Rcp_HeaderValue *value; struct Rcp_HeaderEntry *next; } Rcp_HeaderEntry;
typedef struct Rcp_Headers Rcp_Headers;
typedef struct { const char *buffer; uint32_t length; } Rcp_Buffer;
typedef struct Rcp_Request {
    char id[64];
    char *url;
    const char *method;
    Rcp_Headers *headers;
    void *content;
    void *configuration;
    void *transferRange;
    void *cookies;
    void *requestPrivate;
} Rcp_Request;
typedef struct Rcp_Response {
    void *field_00;
    void *field_08;
    int32_t statusCode;
    Rcp_Headers *headers;
    Rcp_Buffer body;
    void *effectiveUrl;
    void *timeInfo;
    void (*destroyResponse)(struct Rcp_Response *response);
} Rcp_Response;
typedef struct {
    void (*responseCallback)(void *usrCtx, Rcp_Response *response, uint32_t errCode);
    void *usrCtx;
} Rcp_ResponseCallbackObject;
typedef struct Rcp_Session Rcp_Session;

extern Rcp_Headers *HMS_Rcp_CreateHeaders(void);
extern void HMS_Rcp_DestroyHeaders(Rcp_Headers *headers);
extern uint32_t HMS_Rcp_SetHeaderValue(Rcp_Headers *headers, const char *name, const char *value);
extern Rcp_HeaderValue *HMS_Rcp_GetHeaderValue(Rcp_Headers *headers, const char *name);
extern Rcp_HeaderEntry *HMS_Rcp_GetHeaderEntries(Rcp_Headers *headers);
extern void HMS_Rcp_DestroyHeaderEntries(Rcp_HeaderEntry *headerEntry);
extern char **HMS_Rcp_GetHeaderNames(Rcp_Headers *headers, uint32_t *count);
extern Rcp_Request *HMS_Rcp_CreateRequest(const char *url);
extern void HMS_Rcp_DestroyRequest(Rcp_Request *request);
extern uint32_t HMS_Rcp_SetHeaders(Rcp_Request *request, Rcp_Headers *headers);
extern Rcp_Session *HMS_Rcp_CreateSession(void *config, uint32_t *errCode);
extern uint32_t HMS_Rcp_CloseSession(Rcp_Session **session);
extern Rcp_Response *HMS_Rcp_FetchSync(Rcp_Session *session, Rcp_Request *request, uint32_t *errCode);
extern uint32_t HMS_Rcp_Fetch(Rcp_Session *session, Rcp_Request *request, const Rcp_ResponseCallbackObject *responseCallback);

/* ── Test 1: PixelMap NDK + Legacy ──────────────────────────────────────── */

static void test_pixelmap(void)
{
    /* 4x2 RGBA8888 test image: distinct quadrants */
    uint8_t pixels[4 * 2 * 4];
    for (int y = 0; y < 2; y++) {
        for (int x = 0; x < 4; x++) {
            uint8_t *p = &pixels[(y * 4 + x) * 4];
            p[0] = (uint8_t)(x * 60 + 10);
            p[1] = (uint8_t)(y * 100 + 20);
            p[2] = (uint8_t)(x + y * 10);
            p[3] = 200;
        }
    }

    OH_Pixelmap_InitializationOptions *opt = NULL;
    assert(OH_PixelmapInitializationOptions_Create(&opt) == 0);
    assert(OH_PixelmapInitializationOptions_SetWidth(opt, 4) == 0);
    assert(OH_PixelmapInitializationOptions_SetHeight(opt, 2) == 0);
    assert(OH_PixelmapInitializationOptions_SetPixelFormat(opt, 3) == 0);
    assert(OH_PixelmapInitializationOptions_SetAlphaType(opt, 3) == 0);

    OH_PixelmapNative *pm = NULL;
    assert(OH_PixelmapNative_CreatePixelmap(pixels, sizeof(pixels), opt, &pm) == 0);
    assert(pm != NULL);
    OH_PixelmapInitializationOptions_Release(opt);

    uint32_t uid = 0;
    assert(OH_PixelmapNative_GetUniqueId(pm, &uid) == 0 && uid > 0);

    /* Metadata */
    int metaVal = 42;
    assert(OH_PixelmapNative_SetMetadata(pm, 7, &metaVal) == 0);
    void *gotMeta = NULL;
    assert(OH_PixelmapNative_GetMetadata(pm, 7, &gotMeta) == 0 && gotMeta == &metaVal);

    /* Area read/write (2x1 at x=1, y=1) */
    uint8_t areaBuf[2 * 4] = {0};
    Image_PositionArea area = { areaBuf, sizeof(areaBuf), 0, 8, { 1, 1, 2, 1 } };
    assert(OH_PixelmapNative_ReadPixelsFromArea(pm, &area) == 0);
    assert(areaBuf[0] == 70 && areaBuf[1] == 120 && areaBuf[2] == 11 && areaBuf[3] == 200);

    /* Flip horizontal + back */
    assert(OH_PixelmapNative_ApplyFlip(pm, true, false) == 0);
    uint8_t out[4 * 2 * 4];
    size_t outSz = sizeof(out);
    assert(OH_PixelmapNative_ReadPixels(pm, out, &outSz) == 0);
    assert(out[0] == 190 && out[3] == 200);
    assert(OH_PixelmapNative_ApplyFlip(pm, true, false) == 0);

    /* Crop to 2x2 at x=1, y=0 */
    OH_PixelmapNative *cropped = NULL;
    Image_Region reg = { 1, 0, 2, 2 };
    Image_Scale sc = { 2.0f, 2.0f };
    assert(OH_PixelmapNative_CreateCroppedAndScaledPixelMap(pm, &reg, &sc, 1, &cropped) == 0);
    OH_Pixelmap_ImageInfo *ii = NULL;
    assert(OH_PixelmapImageInfo_Create(&ii) == 0);
    assert(OH_PixelmapNative_GetImageInfo(cropped, ii) == 0);
    uint32_t w = 0, h = 0;
    OH_PixelmapImageInfo_GetWidth(ii, &w);
    OH_PixelmapImageInfo_GetHeight(ii, &h);
    assert(w == 4 && h == 4);

    /* Rotate 90 degrees -> dimensions swap for non-square */
    assert(OH_PixelmapNative_ApplyRotate(pm, 90.0f) == 0);
    assert(OH_PixelmapNative_GetImageInfo(pm, ii) == 0);
    OH_PixelmapImageInfo_GetWidth(ii, &w);
    OH_PixelmapImageInfo_GetHeight(ii, &h);
    assert(w == 2 && h == 4);

    /* Rotate 45 degrees */
    assert(OH_PixelmapNative_ApplyRotate(pm, 45.0f) == 0);
    assert(OH_PixelmapNative_GetImageInfo(pm, ii) == 0);
    OH_PixelmapImageInfo_GetWidth(ii, &w);
    OH_PixelmapImageInfo_GetHeight(ii, &h);
    assert(w > 2 && h > 4);

    /* Format conversion: RGBA8888 -> RGB565 -> RGBA_F16 -> ToSdr */
    int32_t origAlphaType = 0;
    assert(OH_PixelmapNative_GetImageInfo(cropped, ii) == 0);
    OH_PixelmapImageInfo_GetAlphaType(ii, &origAlphaType);

    OH_PixelmapNative *pm565 = NULL;
    assert(OH_PixelMapNative_ConvertPixelFormat(cropped, &pm565, 2 /* RGB_565 */) == 0 &&
           pm565 != NULL && pm565 != cropped);
    assert(OH_PixelmapNative_GetImageInfo(pm565, ii) == 0);
    int32_t fmt = 0, at = 0;
    OH_PixelmapImageInfo_GetPixelFormat(ii, &fmt);
    OH_PixelmapImageInfo_GetAlphaType(ii, &at);
    assert(fmt == 2 && at == origAlphaType);

    OH_PixelmapNative *pmF16 = NULL;
    assert(OH_PixelMapNative_ConvertPixelFormat(pm565, &pmF16, 7 /* RGBA_F16 */) == 0 && pmF16 != NULL);
    bool isHdr = false;
    assert(OH_PixelmapNative_GetImageInfo(pmF16, ii) == 0);
    OH_PixelmapImageInfo_GetDynamicRange(ii, &isHdr);
    OH_PixelmapImageInfo_GetAlphaType(ii, &at);
    assert(isHdr == true && at == origAlphaType);
    assert(OH_PixelmapNative_ToSdr(pmF16) == 0);
    assert(OH_PixelmapNative_GetImageInfo(pmF16, ii) == 0);
    OH_PixelmapImageInfo_GetDynamicRange(ii, &isHdr);
    OH_PixelmapImageInfo_GetPixelFormat(ii, &fmt);
    assert(!isHdr && fmt == 3);
    OH_PixelmapNative_Destroy(&pmF16);
    OH_PixelmapNative_Destroy(&pm565);

    /* Alpha pixelmap + Opacity */
    OH_PixelmapNative *alphaPm = NULL;
    assert(OH_PixelmapNative_CreateAlphaPixelmap(cropped, &alphaPm) == 0);
    assert(OH_PixelmapNative_SetOpacity(cropped, 0.5f) == 0);
    uint8_t argb[4 * 4 * 4];
    size_t argbSz = sizeof(argb);
    assert(OH_PixelmapNative_GetArgbPixels(cropped, argb, &argbSz) == 0);
    assert(argb[0] < 255); /* reduced alpha in byte 0 (ARGB) */

    OH_PixelmapImageInfo_Release(ii);
    OH_PixelmapNative_Destroy(&alphaPm);
    OH_PixelmapNative_Destroy(&cropped);
    OH_PixelmapNative_Destroy(&pm);
    assert(pm == NULL);

    /* Legacy OH_PixelMap_* */
    OhosPixelMapCreateOps lops = { 4, 4, 3, 1, 3 };
    void *lpm = NULL;
    uint8_t lbuf[4 * 4 * 4];
    memset(lbuf, 0x80, sizeof(lbuf));
    assert(OH_PixelMap_CreatePixelMap(NULL, lops, lbuf, sizeof(lbuf), &lpm) == 0 && lpm != NULL);
    assert(OH_PixelMap_Crop(lpm, 1, 1, 2, 2) == 0);
    assert(OH_PixelMap_Rotate(lpm, 90.0f) == 0);
    assert(OH_PixelMap_Flip(lpm, 1, 0) == 0);
    assert(OH_PixelMap_SetOpacity(lpm, 0.5f) == 0);
    OhosPixelMapInfo linfo;
    assert(OH_PixelMap_GetImageInfo(lpm, &linfo) == 0);
    assert(linfo.width == 2 && linfo.height == 2);
    OH_PixelmapNative_Release((OH_PixelmapNative *)lpm);

    printf("[PASS] test_pixelmap\n");
}

/* ── Test 2: ImagePacker + ImageSourceNative + ImageSource MDK ──────────── */

static void test_image_source_and_packer(void)
{
    uint8_t px[2 * 2 * 4] = {
        255,   0,   0, 255,
          0, 255,   0, 255,
          0,   0, 255, 255,
        255, 255,   0, 128,
    };
    OH_Pixelmap_InitializationOptions *opt = NULL;
    OH_PixelmapInitializationOptions_Create(&opt);
    OH_PixelmapInitializationOptions_SetWidth(opt, 2);
    OH_PixelmapInitializationOptions_SetHeight(opt, 2);
    OH_PixelmapNative *pm = NULL;
    assert(OH_PixelmapNative_CreatePixelmap(px, sizeof(px), opt, &pm) == 0);
    OH_PixelmapInitializationOptions_Release(opt);

    OH_ImagePackerNative *packer = NULL;
    assert(OH_ImagePackerNative_Create(&packer) == 0);
    Image_MimeType *pkMimes = NULL;
    size_t pkCount = 0;
    assert(OH_ImagePackerNative_GetSupportedFormats(&pkMimes, &pkCount) == 0 && pkCount >= 3);

    /* Pack to PNG in memory */
    OH_PackingOptions *pkOpt = NULL;
    assert(OH_PackingOptions_Create(&pkOpt) == 0);
    Image_MimeType pngMime = { (char *)"image/png", 9 };
    assert(OH_PackingOptions_SetMimeType(pkOpt, &pngMime) == 0);
    uint8_t pngBuf[4096];
    size_t pngLen = sizeof(pngBuf);
    assert(OH_ImagePackerNative_PackToDataFromPixelmap(packer, pkOpt, pm, pngBuf, &pngLen) == 0);
    assert(pngLen > 45 && memcmp(pngBuf, "\x89PNG\r\n\x1a\n", 8) == 0);

    /* Pack to BMP file via fd */
    Image_MimeType bmpMime = { (char *)"image/bmp", 9 };
    assert(OH_PackingOptions_SetMimeType(pkOpt, &bmpMime) == 0);
    char tmpBmp[] = "/tmp/hoa_test_XXXXXX.bmp";
    int fd = mkstemps(tmpBmp, 4);
    assert(fd >= 0);
    assert(OH_ImagePackerNative_PackToFileFromPixelmap(packer, pkOpt, pm, fd) == 0);
    close(fd);

    /* Decode PNG from memory via OH_ImageSourceNative */
    OH_ImageSourceNative *src = NULL;
    assert(OH_ImageSourceNative_CreateFromData(pngBuf, pngLen, &src) == 0 && src != NULL);
    OH_ImageSource_Info *sinfo = NULL;
    assert(OH_ImageSourceInfo_Create(&sinfo) == 0);
    assert(OH_ImageSourceNative_GetImageInfo(src, 0, sinfo) == 0);
    uint32_t sw = 0, sh = 0;
    OH_ImageSourceInfo_GetWidth(sinfo, &sw);
    OH_ImageSourceInfo_GetHeight(sinfo, &sh);
    assert(sw == 2 && sh == 2);
    Image_MimeType gotMime = {0};
    assert(OH_ImageSourceInfo_GetMimeType(sinfo, &gotMime) == 0);
    assert(strcmp(gotMime.data, "image/png") == 0);
    free(gotMime.data);
    OH_ImageSourceInfo_Release(sinfo);

    OH_DecodingOptions *dopt = NULL;
    assert(OH_DecodingOptions_Create(&dopt) == 0);
    Image_Size dsz = { 4, 4 };
    assert(OH_DecodingOptions_SetDesiredSize(dopt, &dsz) == 0);
    OH_PixelmapNative *decPm = NULL;
    assert(OH_ImageSourceNative_CreatePixelmap(src, dopt, &decPm) == 0 && decPm != NULL);
    OH_DecodingOptions_Release(dopt);

    OH_Pixelmap_ImageInfo *dinfo = NULL;
    OH_PixelmapImageInfo_Create(&dinfo);
    OH_PixelmapNative_GetImageInfo(decPm, dinfo);
    OH_PixelmapImageInfo_GetWidth(dinfo, &sw);
    OH_PixelmapImageInfo_GetHeight(dinfo, &sh);
    assert(sw == 4 && sh == 4);
    OH_PixelmapImageInfo_Release(dinfo);
    OH_PixelmapNative_Release(decPm);

    /* Image properties + RawData */
    Image_String pk = { (char *)"Make", 4 };
    Image_String pv = { (char *)"OpenHarmonyTest", 15 };
    assert(OH_ImageSourceNative_ModifyImageProperty(src, &pk, &pv) == 0);
    Image_String pgot = {0};
    assert(OH_ImageSourceNative_GetImageProperty(src, &pk, &pgot) == 0);
    assert(strcmp(pgot.data, "OpenHarmonyTest") == 0);
    free(pgot.data);

    OH_ImageRawData *rawData = NULL;
    assert(OH_ImageSourceNative_CreateImageRawData(src, &rawData) == 0 && rawData != NULL);
    uint8_t *rbuf = NULL;
    size_t rlen = 0;
    uint8_t bpp = 0;
    assert(OH_ImageSourceNative_GetBufferFromRawData(rawData, &rbuf, &rlen) == 0 && rlen == 16);
    assert(OH_ImageSourceNative_GetBitsPerPixelFromRawData(rawData, &bpp) == 0 && bpp == 32);
    assert(rbuf[0] == 255 && rbuf[1] == 0 && rbuf[2] == 0 && rbuf[3] == 255);
    assert(rbuf[12] == 255 && rbuf[13] == 255 && rbuf[14] == 0 && rbuf[15] == 128);
    OH_ImageSourceNative_DestroyImageRawData(rawData);
    OH_ImageSourceNative_Release(src);

    /* Decode BMP via CreateFromUri */
    char uri[256];
    snprintf(uri, sizeof(uri), "file://%s", tmpBmp);
    OH_ImageSourceNative *bmpSrc = NULL;
    assert(OH_ImageSourceNative_CreateFromUri(uri, strlen(uri), &bmpSrc) == 0 && bmpSrc != NULL);
    OH_PixelmapNative *bmpPm = NULL;
    assert(OH_ImageSourceNative_CreatePixelmap(bmpSrc, NULL, &bmpPm) == 0);
    uint8_t decBmp[16];
    size_t decBmpSz = sizeof(decBmp);
    assert(OH_PixelmapNative_ReadPixels(bmpPm, decBmp, &decBmpSz) == 0);
    assert(decBmp[0] == 255 && decBmp[3] == 255 && decBmp[12] == 255 && decBmp[15] == 128);
    OH_PixelmapNative_Release(bmpPm);
    OH_ImageSourceNative_Release(bmpSrc);
    unlink(tmpBmp);

    /* Multi-frame GIF header & delay list */
    uint8_t gif2[] = {
        'G','I','F','8','9','a',
        2,0, 2,0, 0x00, 0, 0,
        0x21, 0xF9, 4, 0, 5, 0, 0, 0, /* delay = 50ms */
        0x2C, 0,0, 0,0, 2,0, 2,0, 0, 2, 0,
        0x21, 0xF9, 4, 0, 12, 0, 0, 0, /* delay = 120ms */
        0x2C, 0,0, 0,0, 2,0, 2,0, 0, 2, 0,
        0x3B
    };
    OH_ImageSourceNative *gifSrc = NULL;
    assert(OH_ImageSourceNative_CreateFromData(gif2, sizeof(gif2), &gifSrc) == 0);
    uint32_t fc = 0;
    assert(OH_ImageSourceNative_GetFrameCount(gifSrc, &fc) == 0 && fc == 2);
    int32_t delays[2] = {0};
    assert(OH_ImageSourceNative_GetDelayTimeList(gifSrc, delays, 2) == 0);
    assert(delays[0] == 50 && delays[1] == 120);
    int32_t metaType = 1;
    void *metaOut = (void *)0x1;
    size_t metaCount = 99;
    assert(OH_ImageSourceNative_ReadImageMetadataByType(gifSrc, 0, &metaType, 1, &metaOut, &metaCount) == 7600202);
    assert(metaOut == NULL && metaCount == 0);
    assert(OH_ImageSourceNative_ReadImageMetadataByType(gifSrc, 5, &metaType, 1, &metaOut, &metaCount) == 7600201);
    OH_ImageSourceNative_Release(gifSrc);

    /* Legacy MDK CreatePixelMapList on PNG (and clean failure path on minimal GIF without LZW) */
    void *gifMdkJs = NULL;
    assert(OH_ImageSource_CreateFromData(NULL, gif2, sizeof(gif2), NULL, &gifMdkJs) == 0);
    ImageSourceNative *gifMdk = OH_ImageSource_InitNative(NULL, gifMdkJs);
    assert(gifMdk != NULL);
    void *gifMdkPm = (void *)0x1;
    assert(OH_ImageSource_CreatePixelMapList(gifMdk, NULL, &gifMdkPm) != 0 && gifMdkPm == NULL);
    OH_ImageSource_Release(gifMdk);

    /* Legacy MDK OH_ImageSource_* incremental + CreatePixelMap + CreatePixelMapList */
    void *mdkJs = NULL;
    assert(OH_ImageSource_CreateIncrementalFromData(NULL, NULL, 0, NULL, &mdkJs) == 0);
    ImageSourceNative *mdk = OH_ImageSource_InitNative(NULL, mdkJs);
    assert(mdk != NULL);
    struct OhosImageSourceUpdateData up1 = { pngBuf, pngLen, 0, 20, 0 };
    struct OhosImageSourceUpdateData up2 = { pngBuf, pngLen, 20, (uint32_t)(pngLen - 20), 1 };
    assert(OH_ImageSource_UpdateData(mdk, &up1) == 0);
    assert(OH_ImageSource_UpdateData(mdk, &up2) == 0);
    struct OhosImageSourceInfo minfo = {0};
    assert(OH_ImageSource_GetImageInfo(mdk, 0, &minfo) == 0);
    assert(minfo.pixelFormat == 3 && minfo.size.width == 2 && minfo.size.height == 2);
    void *mdkPm = NULL;
    assert(OH_ImageSource_CreatePixelMap(mdk, NULL, &mdkPm) == 0 && mdkPm != NULL);
    OH_PixelmapNative_Release((OH_PixelmapNative *)mdkPm);
    void *mdkPmList = NULL;
    assert(OH_ImageSource_CreatePixelMapList(mdk, NULL, &mdkPmList) == 0 && mdkPmList != NULL);
    OH_PixelmapNative_Release((OH_PixelmapNative *)mdkPmList);
    OH_ImageSource_Release(mdk);

    struct OhosImageSourceSupportedFormatList supList = {0};
    assert(OH_ImageSource_GetSupportedFormats(&supList) == 0 && supList.size == 5);
    for (size_t i = 0; i < supList.size; i++) {
        free(supList.supportedFormatList[i]->format);
        free(supList.supportedFormatList[i]);
    }
    free(supList.supportedFormatList);

    OH_PackingOptions_Release(pkOpt);
    OH_ImagePackerNative_Release(packer);
    OH_PixelmapNative_Release(pm);
    printf("[PASS] test_image_source_and_packer\n");
}

/* ── Test 3: VSync & DisplaySoloist ─────────────────────────────────────── */

static atomic_int g_vsync_hits = 0;
static atomic_int g_soloist_hits = 0;

static void on_vsync_cb(long long ts, void *data)
{
    (void)ts; (void)data;
    atomic_fetch_add(&g_vsync_hits, 1);
}

static void on_soloist_cb(long long ts, long long targetTs, void *data)
{
    (void)data;
    assert(targetTs > ts);
    atomic_fetch_add(&g_soloist_hits, 1);
}

static void test_vsync_and_soloist(void)
{
    OH_NativeVSync *v = OH_NativeVSync_Create("test", 4);
    assert(v != NULL);
    OH_NativeVSync_ExpectedRateRange rr = { 60, 120, 120 };
    assert(OH_NativeVSync_SetExpectedFrameRateRange(v, &rr) == 0);
    long long period = 0;
    assert(OH_NativeVSync_GetPeriod(v, &period) == 0);
    assert(period > 8000000LL && period < 9000000LL);

    assert(OH_NativeVSync_RequestFrame(v, on_vsync_cb, NULL) == 0);
    assert(OH_NativeVSync_RequestFrameWithMultiCallback(v, on_vsync_cb, NULL) == 0);
    for (int i = 0; i < 50 && atomic_load(&g_vsync_hits) < 2; i++) {
        usleep(10000);
    }
    assert(atomic_load(&g_vsync_hits) >= 2);
    OH_NativeVSync_Destroy(v);

    OH_DisplaySoloist *sol = OH_DisplaySoloist_Create(true);
    assert(sol != NULL);
    DisplaySoloist_ExpectedRateRange srr = { 60, 120, 120 };
    assert(OH_DisplaySoloist_SetExpectedFrameRateRange(sol, &srr) == 0);
    assert(OH_DisplaySoloist_Start(sol, on_soloist_cb, NULL) == 0);
    for (int i = 0; i < 50 && atomic_load(&g_soloist_hits) < 2; i++) {
        usleep(10000);
    }
    assert(atomic_load(&g_soloist_hits) >= 2);
    assert(OH_DisplaySoloist_Stop(sol) == 0);
    /* Start -> Stop -> Start must not double-retain ref_count */
    atomic_store(&g_soloist_hits, 0);
    assert(OH_DisplaySoloist_Start(sol, on_soloist_cb, NULL) == 0);
    for (int i = 0; i < 50 && atomic_load(&g_soloist_hits) < 1; i++) {
        usleep(10000);
    }
    assert(atomic_load(&g_soloist_hits) >= 1);
    assert(OH_DisplaySoloist_Stop(sol) == 0);
    assert(OH_DisplaySoloist_Destroy(sol) == 0);

    printf("[PASS] test_vsync_and_soloist\n");
}

/* ── Test 4: Media (AVFormat, AVCapability, AVCodec, AVPlayer) ──────────── */

static atomic_int g_codec_async_in = 0;
static atomic_int g_codec_async_out = 0;

static void codec_on_err(OH_AVCodec *c, int32_t err, void *ud) { (void)c; (void)err; (void)ud; }
static void codec_on_fmt(OH_AVCodec *c, OH_AVFormat *f, void *ud) { (void)c; (void)f; (void)ud; }
static void codec_on_in(OH_AVCodec *c, uint32_t idx, OH_AVBuffer *b, void *ud)
{
    (void)ud;
    if (atomic_fetch_add(&g_codec_async_in, 1) == 0) {
        uint8_t *p = OH_AVBuffer_GetAddr(b);
        memcpy(p, "NAL", 3);
        OH_AVCodecBufferAttr attr = { 1234, 3, 0, 2 };
        OH_AVBuffer_SetBufferAttr(b, &attr);
        OH_VideoDecoder_PushInputBuffer(c, idx);
    }
}
static void codec_on_out(OH_AVCodec *c, uint32_t idx, OH_AVBuffer *b, void *ud)
{
    (void)ud;
    OH_AVCodecBufferAttr attr = {0};
    OH_AVBuffer_GetBufferAttr(b, &attr);
    if (attr.pts == 1234 && attr.size == 3) {
        atomic_fetch_add(&g_codec_async_out, 1);
    }
    OH_VideoDecoder_FreeOutputBuffer(c, idx);
}

static atomic_int g_player_states = 0;
static atomic_int g_player_seeks = 0;
static atomic_int g_player_speeds = 0;
static atomic_int g_player_reentrant_released = 0;
static void player_on_info(void *p, int32_t type, void *body, void *ud)
{
    (void)p; (void)ud;
    if (!body) return;
    if (type == 4) {
        int32_t st = -1, reason = -1;
        if (OH_AVFormat_GetIntValue((OH_AVFormat *)body, "player_state_change", &st) &&
            OH_AVFormat_GetIntValue((OH_AVFormat *)body, "state_changed_reason", &reason) &&
            st >= 0 && reason >= 1) {
            atomic_fetch_add(&g_player_states, 1);
        }
    } else if (type == 0) {
        int32_t pos = -1;
        if (OH_AVFormat_GetIntValue((OH_AVFormat *)body, "seek_done", &pos) && pos >= 0) {
            atomic_fetch_add(&g_player_seeks, 1);
        }
    } else if (type == 1) {
        int32_t spd = -1;
        if (OH_AVFormat_GetIntValue((OH_AVFormat *)body, "speed_done", &spd) && spd >= 0) {
            atomic_fetch_add(&g_player_speeds, 1);
        }
    }
}
static void player_reentrant_on_info(void *p, int32_t type, void *body, void *ud)
{
    (void)body; (void)ud;
    if (type == 4 && atomic_exchange(&g_player_reentrant_released, 1) == 0) {
        OH_AVPlayer_Release((OH_AVPlayer *)p);
    }
}

static void test_media_stack(void)
{
    /* AVFormat */
    OH_AVFormat *vf = OH_AVFormat_CreateVideoFormat("video/avc", 1920, 1080);
    assert(vf != NULL);
    int32_t w = 0, h = 0;
    const char *mime = NULL;
    assert(OH_AVFormat_GetIntValue(vf, "width", &w) && w == 1920);
    assert(OH_AVFormat_GetIntValue(vf, "height", &h) && h == 1080);
    assert(OH_AVFormat_GetStringValue(vf, "codec_mime", &mime) && strcmp(mime, "video/avc") == 0);
    assert(OH_AVFormat_GetKeyCount(vf) == 3);
    assert(strstr(OH_AVFormat_DumpInfo(vf), "1920") != NULL);

    /* AVCapability */
    OH_AVCapability *vcap = OH_AVCodec_GetCapability("video/avc", false);
    assert(vcap != NULL && OH_AVCapability_IsHardware(vcap));
    assert(OH_AVCapability_CheckMimeType(vcap, "video/avc"));
    assert(OH_AVCapability_IsVideoSizeSupported(vcap, 1920, 1080));
    assert(!OH_AVCapability_IsVideoSizeSupported(vcap, 1921, 1080));
    assert(OH_AVCapability_AreVideoSizeAndFrameRateSupported(vcap, 1920, 1080, 60));
    const int32_t *pixFmts = NULL;
    uint32_t pixNum = 0;
    assert(OH_AVCapability_GetVideoSupportedPixelFormats(vcap, &pixFmts, &pixNum) == 0 && pixNum == 4);

    OH_AVCapability *acap = OH_AVCodec_GetCapability("audio/mp4a-latm", true);
    assert(acap != NULL);
    const int32_t *srs = NULL;
    uint32_t srNum = 0;
    assert(OH_AVCapability_GetAudioSupportedSampleRates(acap, &srs, &srNum) == 0 && srNum > 0);
    OH_AVRange br = {0};
    assert(OH_AVCapability_GetEncoderBitrateRange(acap, &br) == 0 && br.maxVal > br.minVal);

    /* Capability lookup by category (HARDWARE=0, SOFTWARE=1).  A player does
     * this to pick a decoder component name and then CreateByName()s it, so the
     * hardware lookup must report a name whose capability says isHardware. */
    OH_AVCapability *hwVdec = OH_AVCodec_GetCapabilityByCategory("video/hevc", false, 0);
    assert(hwVdec != NULL);
    assert(OH_AVCapability_IsHardware(hwVdec));
    assert(OH_AVCapability_CheckMimeType(hwVdec, "video/hevc"));
    assert(OH_AVCapability_GetName(hwVdec) != NULL &&
           OH_AVCapability_GetName(hwVdec)[0] != '\0');
    OH_AVCapability *swVdec = OH_AVCodec_GetCapabilityByCategory("video/hevc", false, 1);
    /* On host there is no MediaCodecStore, so the static fallback answers
     * both categories with its single entry; only the mime and non-NULL
     * contract is guaranteed there. */
    assert(swVdec != NULL);
    assert(OH_AVCapability_CheckMimeType(swVdec, "video/hevc"));
    /* Encoder category lookup must not return a decoder capability. */
    OH_AVCapability *hwVenc = OH_AVCodec_GetCapabilityByCategory("video/avc", true, 0);
    assert(hwVenc != NULL && OH_AVCapability_IsHardware(hwVenc));
    assert(OH_AVCodec_GetCapabilityByCategory(NULL, false, 0) == NULL);

    uint32_t capCnt = 0;
    assert(OH_AVCodec_GetCapabilityList(2 /* VIDEO_DECODER */, &capCnt) != NULL && capCnt >= 5);

    /* VideoDecoder sync mode */
    OH_AVCodec *vdec = OH_VideoDecoder_CreateByMime("video/avc");
    assert(vdec != NULL);
    bool valid = false;
    assert(OH_VideoDecoder_IsValid(vdec, &valid) == 0 && valid);
    OH_AVFormat_SetIntValue(vf, "enable_sync_mode", 1);
    assert(OH_VideoDecoder_Configure(vdec, vf) == 0);
    assert(OH_VideoDecoder_Prepare(vdec) == 0);
    assert(OH_VideoDecoder_Start(vdec) == 0);
    uint32_t inIdx = 99, outIdx = 99;
    assert(OH_VideoDecoder_QueryInputBuffer(vdec, &inIdx, 0) == 0 && inIdx < 8);
    OH_AVBuffer *inBuf = OH_VideoDecoder_GetInputBuffer(vdec, inIdx);
    assert(inBuf != NULL && OH_AVBuffer_GetCapacity(inBuf) > 100);
    memcpy(OH_AVBuffer_GetAddr(inBuf), "H264", 4);
    OH_AVCodecBufferAttr attr = { 5000, 4, 0, 2 };
    assert(OH_AVBuffer_SetBufferAttr(inBuf, &attr) == 0);
    assert(OH_VideoDecoder_PushInputBuffer(vdec, inIdx) == 0);
    assert(OH_VideoDecoder_QueryOutputBuffer(vdec, &outIdx, 100000) == 0);
    OH_AVBuffer *outBuf = OH_VideoDecoder_GetOutputBuffer(vdec, outIdx);
    assert(outBuf != NULL);
    OH_AVCodecBufferAttr outAttr = {0};
    assert(OH_AVBuffer_GetBufferAttr(outBuf, &outAttr) == 0);
    assert(outAttr.pts == 5000 && outAttr.size == 4);
    assert(memcmp(OH_AVBuffer_GetAddr(outBuf), "H264", 4) == 0);
    assert(OH_VideoDecoder_FreeOutputBuffer(vdec, outIdx) == 0);
    OH_AVFormat *outDesc = OH_VideoDecoder_GetOutputDescription(vdec);
    assert(outDesc != NULL);
    OH_AVFormat_Destroy(outDesc);
    assert(OH_VideoDecoder_Flush(vdec) == 0);
    assert(OH_VideoDecoder_Stop(vdec) == 0);
    assert(OH_VideoDecoder_Reset(vdec) == 0);
    assert(OH_VideoDecoder_Destroy(vdec) == 0);

    /* VideoDecoder async callback mode */
    OH_AVFormat_SetIntValue(vf, "enable_sync_mode", 0);
    OH_AVCodec *vdecAsync = OH_VideoDecoder_CreateByMime("video/hevc");
    OH_AVCodecCallback cb = { codec_on_err, codec_on_fmt, codec_on_in, codec_on_out };
    assert(OH_VideoDecoder_RegisterCallback(vdecAsync, cb, NULL) == 0);
    assert(OH_VideoDecoder_Configure(vdecAsync, vf) == 0);
    assert(OH_VideoDecoder_Start(vdecAsync) == 0);
    for (int i = 0; i < 50 && atomic_load(&g_codec_async_out) < 1; i++) {
        usleep(10000);
    }
    assert(atomic_load(&g_codec_async_out) == 1);
    assert(OH_VideoDecoder_Destroy(vdecAsync) == 0);
    OH_AVFormat_Destroy(vf);

    /* AudioCodec sync mode */
    OH_AVFormat *af = OH_AVFormat_CreateAudioFormat("audio/mp4a-latm", 48000, 2);
    OH_AVFormat_SetIntValue(af, "enable_sync_mode", 1);
    OH_AVCodec *adec = OH_AudioCodec_CreateByMime("audio/mp4a-latm", false);
    assert(adec != NULL);
    assert(OH_AudioCodec_Configure(adec, af) == 0);
    assert(OH_AudioCodec_Prepare(adec) == 0);
    assert(OH_AudioCodec_Start(adec) == 0);
    assert(OH_AudioCodec_QueryInputBuffer(adec, &inIdx, 0) == 0);
    inBuf = OH_AudioCodec_GetInputBuffer(adec, inIdx);
    memcpy(OH_AVBuffer_GetAddr(inBuf), "AAC", 3);
    OH_AVCodecBufferAttr aattr = { 900, 3, 0, 0 };
    OH_AVBuffer_SetBufferAttr(inBuf, &aattr);
    assert(OH_AudioCodec_PushInputBuffer(adec, inIdx) == 0);
    assert(OH_AudioCodec_QueryOutputBuffer(adec, &outIdx, 100000) == 0);
    assert(OH_AudioCodec_FreeOutputBuffer(adec, outIdx) == 0);
    assert(OH_AudioCodec_Stop(adec) == 0);
    assert(OH_AudioCodec_Destroy(adec) == 0);
    OH_AVFormat_Destroy(af);

    /* AVPlayer */
    OH_AVPlayer *player = OH_AVPlayer_Create();
    assert(player != NULL);
    assert(OH_AVPlayer_SetOnInfoCallback(player, (void *)player_on_info, NULL) == 0);
    int32_t pst = -1;
    assert(OH_AVPlayer_GetState(player, &pst) == 0 && pst == 0 /* AV_IDLE */);
    assert(OH_AVPlayer_Prepare(player) != 0); /* invalid from IDLE */
    assert(OH_AVPlayer_SetURLSource(player, "http://127.0.0.1/test.mp4") == 0);
    assert(OH_AVPlayer_Prepare(player) == 0);
    assert(OH_AVPlayer_SetPlaybackSpeed(player, 4 /* 2.0x */) == 0);
    float rate = 0.0f;
    assert(OH_AVPlayer_GetPlaybackRate(player, &rate) == 0 && rate == 2.0f);
    assert(OH_AVPlayer_SetLooping(player, true) == 0 && OH_AVPlayer_IsLooping(player));
    assert(OH_AVPlayer_Play(player) == 0 && OH_AVPlayer_IsPlaying(player));
    usleep(120000);
    int32_t curMs = 0;
    assert(OH_AVPlayer_GetCurrentTime(player, &curMs) == 0 && curMs > 0);
    assert(OH_AVPlayer_Seek(player, 1500, 0) == 0);
    assert(OH_AVPlayer_GetCurrentTime(player, &curMs) == 0 && curMs == 1500);
    assert(OH_AVPlayer_Pause(player) == 0 && !OH_AVPlayer_IsPlaying(player));
    assert(OH_AVPlayer_Stop(player) == 0);
    assert(OH_AVPlayer_Reset(player) == 0);
    assert(OH_AVPlayer_GetState(player, &pst) == 0 && pst == 0);
    assert(atomic_load(&g_player_states) >= 5);
    assert(atomic_load(&g_player_seeks) >= 1);
    assert(atomic_load(&g_player_speeds) >= 1);
    assert(OH_AVPlayer_Release(player) == 0);

    /* Reentrant Release inside onInfoCb must not UAF or deadlock */
    OH_AVPlayer *rp = OH_AVPlayer_Create();
    assert(rp != NULL);
    assert(OH_AVPlayer_SetOnInfoCallback(rp, (void *)player_reentrant_on_info, NULL) == 0);
    assert(OH_AVPlayer_SetURLSource(rp, "http://127.0.0.1/reentrant.mp4") == 0);
    assert(atomic_load(&g_player_reentrant_released) == 1);

    printf("[PASS] test_media_stack\n");
}

/* ── Test 5: System / FileUri / AbilityRuntime / RCP HTTP ───────────────── */

typedef struct {
    int listenFd;
    uint16_t port;
} LoopbackServer;

static void *http_server_thread(void *arg)
{
    LoopbackServer *srv = (LoopbackServer *)arg;
    for (int i = 0; i < 2; i++) {
        int c = accept(srv->listenFd, NULL, NULL);
        if (c < 0) break;
        char req[2048];
        ssize_t r = recv(c, req, sizeof(req) - 1, 0);
        (void)r;
        const char *resp =
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: text/plain\r\n"
            "X-Hoa-Test: ok\r\n"
            "Content-Length: 11\r\n"
            "\r\n"
            "hello-rcp!\n";
        send(c, resp, strlen(resp), 0);
        close(c);
    }
    return NULL;
}

static atomic_int g_rcp_async_done = 0;
static void rcp_async_cb(void *ctx, Rcp_Response *resp, uint32_t err)
{
    (void)ctx;
    assert(err == 0 && resp != NULL && resp->statusCode == 200);
    assert(resp->body.length == 11 && memcmp(resp->body.buffer, "hello-rcp!\n", 11) == 0);
    resp->destroyResponse(resp);
    atomic_store(&g_rcp_async_done, 1);
}

static void test_system_and_rcp(void)
{
    /* QoS & HiDebug */
    assert(OH_QoS_SetThreadQoS(0) == 0);
    int q = -1;
    assert(OH_QoS_GetThreadQoS(&q) == 0);
    assert(OH_QoS_ResetThreadQoS() == 0);

    HiDebug_NativeMemInfo mem = {0};
    assert(OH_HiDebug_GetAppNativeMemInfo(&mem) == 0 && mem.rss > 0);

    /* FileUri */
    char *uri = NULL, *path = NULL, *dir = NULL, *fname = NULL;
    assert(OH_FileUri_GetUriFromPath("/data/a/b.png", 0, &uri) == 0);
    assert(strcmp(uri, "file:///data/a/b.png") == 0);
    assert(OH_FileUri_IsValidUri(uri, 0));
    assert(OH_FileUri_GetPathFromUri(uri, 0, &path) == 0 && strcmp(path, "/data/a/b.png") == 0);
    assert(OH_FileUri_GetFullDirectoryUri(uri, 0, &dir) == 0 && strcmp(dir, "file:///data/a") == 0);
    assert(OH_FileUri_GetFileName(uri, 0, &fname) == 0 && strcmp(fname, "b.png") == 0);
    free(uri); free(path); free(dir); free(fname);

    /* AbilityRuntime bundleName */
    char hapRoot[] = "/tmp/hoa_hap_XXXXXX";
    assert(mkdtemp(hapRoot) != NULL);
    char modDir[256], modJson[512];
    snprintf(modDir, sizeof(modDir), "%s/entry", hapRoot);
    mkdir(modDir, 0755);
    snprintf(modJson, sizeof(modJson), "%s/module.json", modDir);
    FILE *mf = fopen(modJson, "w");
    assert(mf != NULL);
    fprintf(mf, "{ \"app\": { \"bundleName\": \"com.example.hoatest\" } }");
    fclose(mf);
    setenv("HOA_HAP_DIR", hapRoot, 1);
    char bundle[128] = {0};
    int32_t wlen = 0;
    assert(OH_AbilityRuntime_ApplicationContextGetBundleName(bundle, sizeof(bundle), &wlen) == 0);
    assert(strcmp(bundle, "com.example.hoatest") == 0 && wlen == (int32_t)strlen(bundle));
    unlink(modJson);
    rmdir(modDir);
    rmdir(hapRoot);

    /* RCP headers + loopback HTTP FetchSync & Fetch */
    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    assert(lfd >= 0);
    int yes = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &yes, sizeof(yes));
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    assert(bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) == 0);
    socklen_t alen = sizeof(addr);
    assert(getsockname(lfd, (struct sockaddr *)&addr, &alen) == 0);
    assert(listen(lfd, 4) == 0);

    LoopbackServer srv = { lfd, ntohs(addr.sin_port) };
    pthread_t sth;
    assert(pthread_create(&sth, NULL, http_server_thread, &srv) == 0);

    uint32_t err = 99;
    Rcp_Session *sess = HMS_Rcp_CreateSession(NULL, &err);
    assert(sess != NULL && err == 0);

    char url[128];
    snprintf(url, sizeof(url), "http://127.0.0.1:%u/hello", srv.port);
    Rcp_Request *req = HMS_Rcp_CreateRequest(url);
    Rcp_Headers *hdrs = HMS_Rcp_CreateHeaders();
    assert(HMS_Rcp_SetHeaderValue(hdrs, "X-Client", "hoa-test") == 0);
    HMS_Rcp_SetHeaders(req, hdrs);

    Rcp_Response *resp = HMS_Rcp_FetchSync(sess, req, &err);
    assert(err == 0 && resp != NULL && resp->statusCode == 200);
    Rcp_HeaderValue *hv = HMS_Rcp_GetHeaderValue(resp->headers, "X-Hoa-Test");
    assert(hv != NULL && strcmp(hv->value, "ok") == 0);
    assert(resp->body.length == 11 && memcmp(resp->body.buffer, "hello-rcp!\n", 11) == 0);
    resp->destroyResponse(resp);

    Rcp_ResponseCallbackObject cbObj = { rcp_async_cb, NULL };
    assert(HMS_Rcp_Fetch(sess, req, &cbObj) == 0);
    for (int i = 0; i < 100 && !atomic_load(&g_rcp_async_done); i++) {
        usleep(10000);
    }
    assert(atomic_load(&g_rcp_async_done) == 1);

    /* Oversized headers (>4096 bytes) must fail cleanly without stack buffer over-read */
    Rcp_Request *bigReq = HMS_Rcp_CreateRequest(url);
    Rcp_Headers *bigHdrs = HMS_Rcp_CreateHeaders();
    char bigVal[512];
    memset(bigVal, 'A', sizeof(bigVal) - 1);
    bigVal[sizeof(bigVal) - 1] = '\0';
    for (int i = 0; i < 10; i++) {
        char k[32];
        snprintf(k, sizeof(k), "X-Big-%d", i);
        assert(HMS_Rcp_SetHeaderValue(bigHdrs, k, bigVal) == 0);
    }
    HMS_Rcp_SetHeaders(bigReq, bigHdrs);
    uint32_t bigErr = 0;
    Rcp_Response *bigResp = HMS_Rcp_FetchSync(sess, bigReq, &bigErr);
    assert(bigResp == NULL && bigErr != 0);
    HMS_Rcp_DestroyHeaders(bigHdrs);
    HMS_Rcp_DestroyRequest(bigReq);

    pthread_join(sth, NULL);
    close(lfd);
    HMS_Rcp_DestroyHeaders(hdrs);
    HMS_Rcp_DestroyRequest(req);
    assert(HMS_Rcp_CloseSession(&sess) == 0 && sess == NULL);

    printf("[PASS] test_system_and_rcp\n");
}

int main(void)
{
    test_pixelmap();
    test_image_source_and_packer();
    test_vsync_and_soloist();
    test_media_stack();
    test_system_and_rcp();
    printf("ALL compat_host_test suites PASSED!\n");
    return 0;
}
