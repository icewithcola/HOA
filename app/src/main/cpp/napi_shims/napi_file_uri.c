/*
 * @ohos:file.fileuri NAPI shim providing FileUri and getUriFromPath.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_bridge_napi.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void uri_extract_path_and_uri(const char *input, char **out_path, char **out_uri)
{
    if (!input) input = "";
    if (strncmp(input, "file://", 7) == 0) {
        const char *rest = input + 7;
        const char *slash = strchr(rest, '/');
        const char *path = slash ? slash : "";
        *out_path = hoa_strdup(path);
        *out_uri = hoa_strdup(input);
    } else if (strstr(input, "://") != NULL) {
        *out_path = hoa_strdup(input);
        *out_uri = hoa_strdup(input);
    } else {
        *out_path = hoa_strdup(input);
        size_t len = strlen(input);
        char *u = (char *)malloc(len + 16);
        if (u) {
            if (input[0] == '/') snprintf(u, len + 16, "file://%s", input);
            else snprintf(u, len + 16, "file:///%s", input);
        }
        *out_uri = u ? u : hoa_strdup(input);
    }
}

static const char *uri_basename(const char *path)
{
    if (!path || !path[0]) return "";
    const char *slash = strrchr(path, '/');
    return slash ? (slash + 1) : path;
}

static napi_value FileUriToString(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL, uri_prop = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    if (js_this && napi_get_named_property(env, js_this, "_uri", &uri_prop) == napi_ok && uri_prop) {
        return uri_prop;
    }
    napi_value empty = NULL;
    napi_create_string_utf8(env, "", HOA_NAPI_AUTO_LENGTH, &empty);
    return empty;
}

static napi_value FileUriGetFullDirUri(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL, uri_prop = NULL, out = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    char *uri = NULL;
    if (js_this && napi_get_named_property(env, js_this, "_uri", &uri_prop) == napi_ok && uri_prop) {
        uri = hoa_napi_dup_str(env, uri_prop, NULL);
    }
    if (!uri) {
        napi_create_string_utf8(env, "", HOA_NAPI_AUTO_LENGTH, &out);
        return out;
    }
    char *slash = strrchr(uri, '/');
    if (slash && slash > uri) {
        *slash = '\0';
    }
    napi_create_string_utf8(env, uri, HOA_NAPI_AUTO_LENGTH, &out);
    free(uri);
    return out;
}

static napi_value FileUriIsRemote(napi_env env, napi_callback_info info)
{
    napi_value js_this = NULL, uri_prop = NULL, res = NULL;
    napi_get_cb_info(env, info, NULL, NULL, &js_this, NULL);
    int remote = 0;
    if (js_this && napi_get_named_property(env, js_this, "_uri", &uri_prop) == napi_ok && uri_prop) {
        char *uri = hoa_napi_dup_str(env, uri_prop, NULL);
        if (uri) {
            remote = (strncmp(uri, "http://", 7) == 0 || strncmp(uri, "https://", 8) == 0);
            free(uri);
        }
    }
    napi_get_boolean(env, remote, &res);
    return res;
}

static napi_value FileUriConstructor(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value js_this = NULL;
    napi_get_cb_info(env, info, &argc, argv, &js_this, NULL);

    char *input = (argc >= 1) ? hoa_napi_dup_str(env, argv[0], NULL) : hoa_strdup("");
    if (!input) {
        napi_throw_business_error(env, 401, "uriOrPath must be a string");
        return js_this;
    }
    char *path = NULL, *uri = NULL;
    uri_extract_path_and_uri(input, &path, &uri);
    free(input);

    hoa_napi_set_str(env, js_this, "path", path ? path : "");
    hoa_napi_set_str(env, js_this, "name", uri_basename(path));
    hoa_napi_set_str(env, js_this, "_uri", uri ? uri : "");
    hoa_napi_set_fn(env, js_this, "toString", FileUriToString);
    hoa_napi_set_fn(env, js_this, "getFullDirectoryUri", FileUriGetFullDirUri);
    hoa_napi_set_fn(env, js_this, "isRemoteUri", FileUriIsRemote);

    free(path);
    free(uri);
    return js_this;
}

static napi_value GetUriFromPath(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = { NULL };
    napi_value res = NULL;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char *path = (argc >= 1) ? hoa_napi_dup_str(env, argv[0], NULL) : NULL;
    if (!path) {
        napi_throw_business_error(env, 401, "path must be a string");
        napi_create_string_utf8(env, "", HOA_NAPI_AUTO_LENGTH, &res);
        return res;
    }
    char *clean_path = NULL, *uri = NULL;
    uri_extract_path_and_uri(path, &clean_path, &uri);
    napi_create_string_utf8(env, uri ? uri : "", HOA_NAPI_AUTO_LENGTH, &res);
    free(path);
    free(clean_path);
    free(uri);
    return res;
}

static napi_value FileUriInit(napi_env env, napi_value exports)
{
    napi_value ctor = NULL;
    if (napi_define_class(env, "FileUri", HOA_NAPI_AUTO_LENGTH, FileUriConstructor, NULL,
            0, NULL, &ctor) == napi_ok && ctor) {
        napi_set_named_property(env, exports, "FileUri", ctor);
    }
    hoa_napi_set_fn(env, exports, "getUriFromPath", GetUriFromPath);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("file.fileuri", FileUriInit)
