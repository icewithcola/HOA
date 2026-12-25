/*
 * @ohos:hilog NAPI shim for HOA.
 *
 * ArkUI-X ships a hilog plugin (plugins/hilog) that is not linked into the
 * cross-platform engine, and HOA has no @ohos:hilog native module at all.
 * Any HAP that logs through @ohos:hilog therefore either throws on import or
 * silently loses every log line — which makes framework diagnostics (routers,
 * state managers, ...) completely invisible.
 *
 * This shim implements the JS API on top of Android logcat, formatting
 * OHOS `%{public}*` / `%{private}*` specifiers with the same privacy rules
 * used by libhilog_ndk.z.so.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"

#include <android/log.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HOA_HILOG_TAG "HOA-HILOG"

/* LogLevel enum values from hilog/log.h */
#define HOA_LOG_DEBUG 0
#define HOA_LOG_INFO 1
#define HOA_LOG_WARN 2
#define HOA_LOG_ERROR 3
#define HOA_LOG_FATAL 4

#define HOA_MAX_ARGS 32
#define HOA_LINE_BUF 2048

typedef struct {
    int level;
    const char *suffix; /* "<private>" or the rendered value */
    char *owned;
} HoaLogArg;

static int hoa_level_to_android(int level)
{
    switch (level) {
        case HOA_LOG_DEBUG: return ANDROID_LOG_DEBUG;
        case HOA_LOG_INFO: return ANDROID_LOG_INFO;
        case HOA_LOG_WARN: return ANDROID_LOG_WARN;
        case HOA_LOG_ERROR: return ANDROID_LOG_ERROR;
        case HOA_LOG_FATAL: return ANDROID_LOG_FATAL;
        default: return ANDROID_LOG_INFO;
    }
}

/* Render one argument to its textual form, mirroring hilog's ParseLogContent
 * coercion rules (numbers/booleans/undefined/null coerced, objects to a
 * string form).  Returns a malloc'd string or NULL. */
static char *hoa_arg_to_string(napi_env env, napi_value value)
{
    napi_valuetype type = napi_undefined;
    if (value == 0 || napi_typeof(env, value, &type) != napi_ok) {
        return NULL;
    }
    if (type == napi_string) {
        size_t len = 0;
        if (napi_get_value_string_utf8(env, value, NULL, 0, &len) != napi_ok) {
            return NULL;
        }
        char *buf = (char *)malloc(len + 1);
        if (!buf) return NULL;
        if (napi_get_value_string_utf8(env, value, buf, len + 1, &len) != napi_ok) {
            free(buf);
            return NULL;
        }
        return buf;
    }
    if (type == napi_number || type == napi_boolean || type == napi_undefined ||
        type == napi_null || type == napi_bigint) {
        napi_value coerced = 0;
        if (napi_coerce_to_string(env, value, &coerced) == napi_ok && coerced != 0) {
            return hoa_arg_to_string(env, coerced);
        }
        return NULL;
    }
    if (type == napi_object || type == napi_function) {
        napi_value coerced = 0;
        if (napi_coerce_to_string(env, value, &coerced) == napi_ok && coerced != 0) {
            return hoa_arg_to_string(env, coerced);
        }
        return NULL;
    }
    return NULL;
}

/* Expand OHOS format specifiers (%{public}s, %{private}d, ...) into a single
 * logcat line.  `args` holds up to HOA_MAX_ARGS rendered values. */
static void hoa_format_line(char *out, size_t out_size, const char *fmt,
                            char **args, size_t nargs, int show_private)
{
    size_t o = 0;
    size_t ai = 0;
    const char *p = fmt ? fmt : "";
    while (*p != '\0' && o + 1 < out_size) {
        if (*p != '%' || ai >= nargs) {
            out[o++] = *p++;
            continue;
        }
        const char *q = p + 2; /* skip the '%' and '{' */
        int is_public = 0;
        int is_private = 0;
        if (strncmp(q, "public", 6) == 0 && q[6] == '}') {
            is_public = 1;
            q += 7;
        } else if (strncmp(q, "private", 7) == 0 && q[7] == '}') {
            is_private = 1;
            q += 8;
        }
        if (*q == '\0') break;
        if (*q == '%') {
            out[o++] = '%';
            p = q + 1;
            continue;
        }
        char spec = *q;
        if (spec == 'd' || spec == 'i' || spec == 's' || spec == 'o' || spec == 'O' ||
            spec == 'u' || spec == 'x' || spec == 'X' || spec == 'f' || spec == 'p') {
            const char *val = args[ai] ? args[ai] : "";
            ++ai;
            int hide = (!show_private && !is_public) || is_private;
            const char *text = hide ? "<private>" : val;
            size_t tlen = strlen(text);
            if (o + tlen + 1 >= out_size) {
                tlen = out_size - o - 1;
            }
            memcpy(out + o, text, tlen);
            o += tlen;
            p = q + 1;
            continue;
        }
        out[o++] = *p++;
    }
    out[o] = '\0';
}

/* hilog.<level>(domain, tag, format, ...args) */
static napi_value hoa_hilog_log(napi_env env, napi_callback_info info, int level, int is_app_log)
{
    size_t argc = HOA_MAX_ARGS + 3;
    napi_value argv[HOA_MAX_ARGS + 3];
    memset(argv, 0, sizeof(argv));
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    int32_t domain = 0;
    char tag[128] = "HOA";
    char fmt[HOA_LINE_BUF] = "";
    if (argc >= 1) {
        hoa_napi_get_arg_i32(env, argv[0], &domain);
    }
    if (argc >= 2) {
        size_t len = 0;
        if (!hoa_napi_get_str(env, argv[1], tag, sizeof(tag), &len)) {
            tag[0] = '\0';
        }
    }
    if (argc >= 3) {
        size_t len = 0;
        if (!hoa_napi_get_str(env, argv[2], fmt, sizeof(fmt), &len)) {
            fmt[0] = '\0';
        }
    }

    /* The remaining arguments may be passed individually or as a single array
     * (the OHOS JS wrapper supports both). */
    char *rendered[HOA_MAX_ARGS];
    size_t nargs = 0;
    memset(rendered, 0, sizeof(rendered));

    size_t first_vararg = 3;
    if (argc > first_vararg) {
        int is_array = 0;
        if (napi_is_array(env, argv[first_vararg], &is_array) == napi_ok && is_array &&
            argc == first_vararg + 1) {
            uint32_t arr_len = 0;
            napi_get_array_length(env, argv[first_vararg], &arr_len);
            for (uint32_t i = 0; i < arr_len && nargs < HOA_MAX_ARGS; ++i) {
                napi_value elem = 0;
                if (napi_get_element(env, argv[first_vararg], i, &elem) == napi_ok) {
                    rendered[nargs++] = hoa_arg_to_string(env, elem);
                }
            }
        } else {
            for (size_t i = first_vararg; i < argc && nargs < HOA_MAX_ARGS; ++i) {
                rendered[nargs++] = hoa_arg_to_string(env, argv[i]);
            }
        }
    }

    char line[HOA_LINE_BUF];
    hoa_format_line(line, sizeof(line), fmt, rendered, nargs, 1);

    char *full = NULL;
    size_t full_len = strlen(tag) + strlen(line) + 8;
    full = (char *)malloc(full_len);
    if (full) {
        snprintf(full, full_len, "[%s] %s", tag, line);
    }

    __android_log_write(hoa_level_to_android(level), HOA_HILOG_TAG,
                        full ? full : (line[0] ? line : "(hilog)"));

    if (full) free(full);
    for (size_t i = 0; i < nargs; ++i) {
        if (rendered[i]) free(rendered[i]);
    }
    (void)domain;
    (void)is_app_log;

    napi_value undefined = 0;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value HoaHilogDebug(napi_env env, napi_callback_info info)
{
    return hoa_hilog_log(env, info, HOA_LOG_DEBUG, 1);
}

static napi_value HoaHilogInfo(napi_env env, napi_callback_info info)
{
    return hoa_hilog_log(env, info, HOA_LOG_INFO, 1);
}

static napi_value HoaHilogWarn(napi_env env, napi_callback_info info)
{
    return hoa_hilog_log(env, info, HOA_LOG_WARN, 1);
}

static napi_value HoaHilogError(napi_env env, napi_callback_info info)
{
    return hoa_hilog_log(env, info, HOA_LOG_ERROR, 1);
}

static napi_value HoaHilogFatal(napi_env env, napi_callback_info info)
{
    return hoa_hilog_log(env, info, HOA_LOG_FATAL, 1);
}

static napi_value HoaHilogIsLoggable(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = {0};
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    int32_t domain = 0;
    int32_t level = 0;
    if (argc >= 1) hoa_napi_get_arg_i32(env, argv[0], &domain);
    if (argc >= 3) hoa_napi_get_arg_i32(env, argv[2], &level);
    /* App domains on OHOS are 0xD000000..0xDFFFFFF; accept everything so
     * frameworks that gate logs on isLoggable() do not drop them. */
    (void)domain;
    (void)level;
    napi_value result = 0;
    napi_get_boolean(env, 1, &result);
    return result;
}

static napi_value HoaHilogSetMinLogLevel(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = 0;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value HoaHilogSetLogLevel(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = 0;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value HilogInit(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "debug", HoaHilogDebug);
    hoa_napi_set_fn(env, exports, "info", HoaHilogInfo);
    hoa_napi_set_fn(env, exports, "warn", HoaHilogWarn);
    hoa_napi_set_fn(env, exports, "error", HoaHilogError);
    hoa_napi_set_fn(env, exports, "fatal", HoaHilogFatal);
    hoa_napi_set_fn(env, exports, "sLogD", HoaHilogDebug);
    hoa_napi_set_fn(env, exports, "sLogI", HoaHilogInfo);
    hoa_napi_set_fn(env, exports, "sLogW", HoaHilogWarn);
    hoa_napi_set_fn(env, exports, "sLogE", HoaHilogError);
    hoa_napi_set_fn(env, exports, "sLogF", HoaHilogFatal);
    hoa_napi_set_fn(env, exports, "isLoggable", HoaHilogIsLoggable);
    hoa_napi_set_fn(env, exports, "setMinLogLevel", HoaHilogSetMinLogLevel);
    hoa_napi_set_fn(env, exports, "setLogLevel", HoaHilogSetLogLevel);

    napi_value levels = 0;
    napi_create_object(env, &levels);
    hoa_napi_set_int(env, levels, "DEBUG", HOA_LOG_DEBUG);
    hoa_napi_set_int(env, levels, "INFO", HOA_LOG_INFO);
    hoa_napi_set_int(env, levels, "WARN", HOA_LOG_WARN);
    hoa_napi_set_int(env, levels, "ERROR", HOA_LOG_ERROR);
    hoa_napi_set_int(env, levels, "FATAL", HOA_LOG_FATAL);
    napi_set_named_property(env, exports, "LogLevel", levels);

    napi_value prefer = 0;
    napi_create_object(env, &prefer);
    hoa_napi_set_int(env, prefer, "UNSET_LOGLEVEL", 0);
    hoa_napi_set_int(env, prefer, "PREFER_CLOSE_LOG", 1);
    hoa_napi_set_int(env, prefer, "PREFER_OPEN_LOG", 2);
    napi_set_named_property(env, exports, "PreferStrategy", prefer);

    napi_value domain = 0;
    napi_create_object(env, &domain);
    hoa_napi_set_int(env, domain, "DOMAIN_APP_MIN", 0xD000000);
    hoa_napi_set_int(env, domain, "DOMAIN_APP_MAX", 0xDFFFFFF);
    napi_set_named_property(env, exports, "domain", domain);

    return exports;
}

HOA_NAPI_REGISTER_MODULE("hilog", HilogInit)
