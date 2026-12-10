/*
 * uv_android_compat.c -- OHOS-specific libuv trace/log hooks for Android.
 */
#include <stdint.h>

void uv__log_impl(const char *fmt, ...) { (void)fmt; }
void uv_start_trace(const char *name, ...) { (void)name; }
void uv_end_trace(void) {}
