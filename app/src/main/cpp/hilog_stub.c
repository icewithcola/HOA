/*
 * libhilog_ndk.z.so stub for HOA.
 *
 * OHOS HAP native .so files link against libhilog_ndk.z.so via DT_NEEDED.
 * Format OHOS privacy specifiers before writing to Android logcat.
 */
#include <android/log.h>
#include <stdarg.h>

#include "hoa_log_privacy.h"
#include "vsnprintf_s_p.h"

static int print_log(int level, const char *tag, const char *fmt, va_list ap)
{
    // Android logcat accepts a payload of about 4 KiB.
    char message[4096];
    vsnprintfp_s(message, sizeof(message), sizeof(message) - 1, !HoaShowPrivateLogs(), fmt, ap);
    return __android_log_write(level, tag ? tag : "HOA", message);
}

int OH_LOG_Print(int type, int level, unsigned int domain, const char *tag,
                 const char *fmt, ...)
{
    (void)type;
    (void)domain;
    va_list ap;
    va_start(ap, fmt);
    int ret = print_log(level, tag, fmt, ap);
    va_end(ap);
    return ret;
}

int OH_LOG_IsLoggable(unsigned int domain, const char *tag, int level)
{
    (void)domain;
    (void)tag;
    (void)level;
    return 1;
}

int OH_LOG_PrintMsg(int type, int level, unsigned int domain, const char *tag,
                    const char *message)
{
    (void)type;
    (void)domain;
    return __android_log_write(level, tag ? tag : "HOA", message);
}

int OH_LOG_PrintMsgByLen(int type, int level, unsigned int domain,
                         const char *tag, size_t tagLen,
                         const char *message, size_t messageLen)
{
    (void)type;
    (void)domain;
    (void)tagLen;
    if (messageLen > 0)
        return __android_log_write(level, tag ? tag : "HOA", message);
    return 0;
}

int OH_LOG_VPrint(int type, int level, unsigned int domain, const char *tag,
                  const char *fmt, va_list ap)
{
    (void)type;
    (void)domain;
    return print_log(level, tag, fmt, ap);
}

void OH_LOG_SetCallback(void (*callback)(int, int, unsigned int,
                                         const char *, const char *))
{
    (void)callback;
}

void OH_LOG_SetMinLogLevel(int level) { (void)level; }
void OH_LOG_SetLogLevel(int level, int prefer) { (void)level; (void)prefer; }
