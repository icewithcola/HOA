/*
 * bundle_bridge.cpp -- OHOS libbundle_ndk.z.so bridge for HOA
 *
 * Implements OHOS native bundle APIs by reading the HAP's module.json
 * from the extraction directory.  The HAP module directory is discovered
 * by enumerating files/hap/ (same approach as rawfile_bridge).
 *
 * APIs implemented:
 *   GetCurrentApplicationInfo   -- bundleName + fingerprint from module.json
 *   GetAppId / GetAppIdentifier -- empty (HOA has no OHOS signing)
 *   GetMainElementName          -- bundleName + moduleName + mainElement
 *   GetCompatibleDeviceType     -- deviceTypes from module.json
 *   IsDebugMode                 -- app.debug from module.json
 *   GetModuleMetadata           -- module.metadata[] parsed from module.json
 *   GetAbilityResourceInfo + accessors -- module.abilities[] parsed from
 *                                  module.json, filtered by fileType skills
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

#include "bundle/native_interface_bundle.h"
/* Forward declarations for types from ability_resource_info.h */
struct OH_NativeBundle_AbilityResourceInfo;
typedef struct OH_NativeBundle_AbilityResourceInfo OH_NativeBundle_AbilityResourceInfo;
struct ArkUI_DrawableDescriptor;
typedef struct ArkUI_DrawableDescriptor ArkUI_DrawableDescriptor;

/* ── Path discovery ──────────────────────────────────────────────────── */

/* Find the most recently installed HAP's module.json. Returns a malloc'd path. */
static char *find_hap_module_dir(void)
{
    const char *base = "/data/user/0/app.hackeris.hoa/files/hap";
    DIR *d = opendir(base);
    if (!d) return NULL;

    char *result = NULL;
    time_t newest = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        size_t len = strlen(base) + 1 + strlen(ent->d_name) + strlen("/module.json") + 1;
        char *path = (char*)malloc(len);
        if (!path) continue;
        snprintf(path, len, "%s/%s/module.json", base, ent->d_name);
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime > newest) {
            newest = st.st_mtime;
            free(result);
            result = path;
        } else {
            free(path);
        }
    }
    closedir(d);
    return result;
}

/* ── Minimal JSON string extractor ───────────────────────────────────── */

/*
 * Extract a string value for a top-level key in a flat JSON scan.
 * Looks for "key": "value" and writes value to buf.
 * Does NOT distinguish between nested objects -- use with care.
 * Returns true on success.
 */
static bool json_get_string(const char *json, const char *key,
                             char *buf, size_t bufsz)
{
    char search[256];
    snprintf(search, sizeof(search), "\"%s\"", key);

    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);

    /* Skip whitespace and colon+whitespace */
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '"') return false;
    p++;

    /* Copy until closing quote */
    size_t i = 0;
    while (*p && *p != '"' && i < bufsz - 1) {
        if (*p == '\\' && *(p+1)) p++; // skip escape
        buf[i++] = *p++;
    }
    buf[i] = '\0';
    return i > 0;
}

/*
 * Extract a boolean value. Returns true and sets *val on success.
 */
static bool json_get_bool(const char *json, const char *key, bool *val)
{
    char search[256];
    snprintf(search, sizeof(search), "\"%s\"", key);

    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;

    if (strncmp(p, "true", 4) == 0) { *val = true; return true; }
    if (strncmp(p, "false", 5) == 0) { *val = false; return true; }
    return false;
}

/*
 * Extract a string array and concatenate entries with commas.
 * Looks for "key": ["v1", "v2"] and writes "v1,v2" to buf.
 */
static bool json_get_string_array(const char *json, const char *key,
                                   char *buf, size_t bufsz)
{
    char search[256];
    snprintf(search, sizeof(search), "\"%s\"", key);

    const char *p = strstr(json, search);
    if (!p) return false;
    p += strlen(search);

    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return false;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '[') return false;

    /* Read items */
    size_t total = 0;
    buf[0] = '\0';
    while (*p && *p != ']') {
        p++; /* skip [ or , */
        while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
        if (*p == ']') break;
        if (*p == '"') {
            p++;
            if (total > 0) {
                if (total + 2 < bufsz) { strcat(buf, ","); total++; }
            }
            while (*p && *p != '"' && total < bufsz - 1) {
                buf[total++] = *p++;
            }
            buf[total] = '\0';
            if (*p == '"') p++;
        }
    }
    return total > 0;
}

/* ── Depth-aware JSON scanner ────────────────────────────────────────── */
/*
 * The flat json_get_* helpers above use strstr() and cannot tell nested
 * objects apart (module.json repeats keys such as "name" and "label" in
 * every ability and metadata entry).  The helpers below walk the value
 * grammar so nested keys are resolved against the correct object.
 */

static const char *js_skip_ws(const char *p)
{
    while (p && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
    return p;
}

/* p points at the opening quote; returns the pointer past the closing quote. */
static const char *js_skip_string(const char *p)
{
    if (!p || *p != '"') return NULL;
    p++;
    while (*p) {
        if (*p == '\\' && p[1]) { p += 2; continue; }
        if (*p == '"') return p + 1;
        p++;
    }
    return NULL;
}

/* Returns the pointer right after the JSON value starting at p. */
static const char *js_skip_value(const char *p)
{
    p = js_skip_ws(p);
    if (!p || !*p) return NULL;
    if (*p == '"') return js_skip_string(p);
    if (*p == '{' || *p == '[') {
        /* Valid JSON keeps the brackets balanced; strings are skipped whole. */
        int depth = 0;
        while (*p) {
            if (*p == '"') {
                const char *end = js_skip_string(p);
                if (!end) return NULL;
                p = end;
                continue;
            }
            if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') {
                depth--;
                if (depth <= 0) return p + 1;
            }
            p++;
        }
        return NULL;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' &&
           *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
    return p;
}

/* Reads a JSON string at p; returns true when a string token was found. */
static bool js_read_string(const char *p, char *buf, size_t bufsz)
{
    p = js_skip_ws(p);
    if (!p || *p != '"') return false;
    p++;
    size_t i = 0;
    while (*p && *p != '"') {
        char c = *p;
        if (c == '\\' && p[1]) {
            p++;
            switch (*p) {
                case 'n': c = '\n'; break;
                case 't': c = '\t'; break;
                case 'r': c = '\r'; break;
                case 'b': c = '\b'; break;
                case 'f': c = '\f'; break;
                case 'u':
                    c = '?';
                    /* Skip the 4 hex digits without running past the NUL. */
                    for (int k = 0; k < 4 && p[1]; k++) p++;
                    break;
                default: c = *p; break;
            }
        }
        if (buf && i + 1 < bufsz) buf[i++] = c;
        p++;
    }
    if (buf && bufsz) buf[i] = '\0';
    return true;
}

static bool js_read_bool(const char *p, bool *out)
{
    p = js_skip_ws(p);
    if (!p) return false;
    if (strncmp(p, "true", 4) == 0) { if (out) *out = true; return true; }
    if (strncmp(p, "false", 5) == 0) { if (out) *out = false; return true; }
    return false;
}

/* Returns a malloc'd copy of the string value at p, or NULL. */
static char *js_dup_string(const char *p)
{
    char buf[1024];
    if (!js_read_string(p, buf, sizeof(buf))) return NULL;
    return strdup(buf);
}

/* obj points at '{'; returns the value pointer of the first top-level "key". */
static const char *js_object_get(const char *obj, const char *key)
{
    if (!obj || !key) return NULL;
    const char *p = js_skip_ws(obj);
    if (!p || *p != '{') return NULL;
    p++;
    size_t klen = strlen(key);
    while (p && *p) {
        p = js_skip_ws(p);
        if (!p || !*p || *p == '}') return NULL;
        if (*p == ',') { p++; continue; }
        if (*p != '"') return NULL;
        const char *key_start = p;
        const char *key_end = js_skip_string(p);
        if (!key_end) return NULL;
        p = js_skip_ws(key_end);
        if (*p != ':') return NULL;
        p = js_skip_ws(p + 1);
        if ((size_t)(key_end - key_start) == klen + 2 &&
            memcmp(key_start + 1, key, klen) == 0) {
            return p;
        }
        p = js_skip_value(p);
        if (!p) return NULL;
    }
    return NULL;
}

/*
 * Iterates a JSON array.  *cursor must point at the '[' on the first call;
 * each call returns the current element and advances *cursor past it.
 * Returns NULL at the end of the array or on malformed input.
 */
static const char *js_array_iter(const char **cursor)
{
    if (!cursor || !*cursor) return NULL;
    const char *p = js_skip_ws(*cursor);
    if (!p || !*p) return NULL;
    if (*p == '[' || *p == ',') {
        p = js_skip_ws(p + 1);
    } else if (*p == ']') {
        return NULL;
    } else {
        return NULL;
    }
    if (!p || *p == ']' || !*p) { *cursor = NULL; return NULL; }
    const char *elem = p;
    const char *after = js_skip_value(elem);
    *cursor = after ? after : NULL;
    return elem;
}

/* ── Cached module.json content ──────────────────────────────────────── */

static char  *g_json_buf = NULL;
static size_t g_json_len = 0;

/* Load module.json into memory (once, cached). */
static const char *load_module_json(void)
{
    if (g_json_buf) return g_json_buf;

    char *mod_dir = find_hap_module_dir();
    if (!mod_dir) return NULL;

    FILE *fp = fopen(mod_dir, "rb");
    free(mod_dir);
    if (!fp) return NULL;

    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz <= 0 || sz > 65536) { fclose(fp); return NULL; }
    rewind(fp);

    g_json_buf = (char*)malloc((size_t)sz + 1);
    if (!g_json_buf) { fclose(fp); return NULL; }
    g_json_len = (size_t)fread(g_json_buf, 1, (size_t)sz, fp);
    fclose(fp);
    g_json_buf[g_json_len] = '\0';
    return g_json_buf;
}

/* ── OH_NativeBundle_ApplicationInfo ─────────────────────────────────── */

OH_NativeBundle_ApplicationInfo OH_NativeBundle_GetCurrentApplicationInfo()
{
    OH_NativeBundle_ApplicationInfo info = {NULL, NULL};
    const char *json = load_module_json();
    if (!json) return info;

    /* bundleName -- look under "app" scope at depth 1 */
    const char *app = strstr(json, "\"app\"");
    if (app) {
        int depth = 0;
        const char *p = app;
        while (*p) {
            if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') { depth--; if (depth <= 0) break; }
            else if (depth == 1 && strncmp(p, "\"bundleName\"", 12) == 0) {
                p += 12;
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                if (*p == ':') {
                    p++;
                    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                    if (*p == '"') {
                        p++;
                        char name[256]; size_t i = 0;
                        while (*p && *p != '"' && i < sizeof(name) - 1) {
                            if (*p == '\\' && *(p+1)) p++;
                            name[i++] = *p++;
                        }
                        name[i] = '\0';
                        if (i > 0) info.bundleName = strdup(name);
                    }
                }
                break;
            }
            p++;
        }
    }

    /* fingerprint -- not available in HOA, leave NULL */
    info.fingerprint = NULL;
    return info;
}

/* ── AppId / AppIdentifier ───────────────────────────────────────────── */

char *OH_NativeBundle_GetAppId()
{
    /* HOA has no OHOS signature, return empty string */
    return strdup("");
}

char *OH_NativeBundle_GetAppIdentifier()
{
    return strdup("");
}

/* ── MainElementName ─────────────────────────────────────────────────── */

OH_NativeBundle_ElementName OH_NativeBundle_GetMainElementName()
{
    OH_NativeBundle_ElementName ename = {NULL, NULL, NULL};
    const char *json = load_module_json();
    if (!json) return ename;

    /* bundleName from app scope */
    const char *app = strstr(json, "\"app\"");
    if (app) {
        char name[256];
        if (json_get_string(app, "bundleName", name, sizeof(name)))
            ename.bundleName = strdup(name);
    }

    /* moduleName and mainElement from module scope.
     * "moduleName" is "name" directly under "module": { ... }.
     * Use a depth-aware scan to skip nested objects/arrays. */
    const char *mod = strstr(json, "\"module\"");
    if (mod) {
        char val[256];

        /* Find "name" within the top-level module object (depth 1) */
        int depth = 0;
        const char *p = mod;
        while (*p) {
            if (*p == '{' || *p == '[') depth++;
            else if (*p == '}' || *p == ']') { depth--; if (depth <= 0) break; }
            else if (depth == 1 && strncmp(p, "\"name\"", 6) == 0) {
                p += 6;
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                if (*p == ':') {
                    p++;
                    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
                    if (*p == '"') {
                        p++;
                        size_t i = 0;
                        while (*p && *p != '"' && i < sizeof(val) - 1) {
                            if (*p == '\\' && *(p+1)) p++;
                            val[i++] = *p++;
                        }
                        val[i] = '\0';
                        if (i > 0) ename.moduleName = strdup(val);
                    }
                }
                break;
            }
            p++;
        }

        /* Find "mainElement" at depth 1 */
        if (json_get_string(mod, "mainElement", val, sizeof(val)))
            ename.abilityName = strdup(val);
    }

    return ename;
}

/* ── CompatibleDeviceType ────────────────────────────────────────────── */

char *OH_NativeBundle_GetCompatibleDeviceType()
{
    const char *json = load_module_json();
    if (!json) return strdup("");

    /* deviceTypes from module scope */
    const char *mod = strstr(json, "\"module\"");
    if (mod) {
        char types[512];
        if (json_get_string_array(mod, "deviceTypes", types, sizeof(types)))
            return strdup(types);
    }

    /* Default */
    return strdup("phone");
}

/* ── IsDebugMode ─────────────────────────────────────────────────────── */

bool OH_NativeBundle_IsDebugMode(bool *isDebugMode)
{
    if (!isDebugMode) return false;

    const char *json = load_module_json();
    if (!json) { *isDebugMode = false; return true; }

    const char *app = strstr(json, "\"app\"");
    if (app) {
        /* Try "debug" first, then "buildMode" */
        if (json_get_bool(app, "debug", isDebugMode))
            return true;
        char mode[32];
        if (json_get_string(app, "buildMode", mode, sizeof(mode))) {
            *isDebugMode = (strcmp(mode, "debug") == 0 || strcmp(mode, "release") != 0);
            return true;
        }
    }

    *isDebugMode = false;
    return true;
}

/* ── ModuleMetadata ──────────────────────────────────────────────────── */
/*
 * Per native_interface_bundle.h the returned array is one entry per module
 * of the current bundle (a HAP contains exactly one module), each carrying
 * the module.metadata[] array of {name, value, resource}.  Every string and
 * inner array is malloc'd separately so callers may release them either
 * field-by-field or by freeing the outer array.
 */
OH_NativeBundle_ModuleMetadata *OH_NativeBundle_GetModuleMetadata(size_t *size)
{
    if (size) *size = 0;
    const char *json = load_module_json();
    if (!json) return NULL;
    const char *mod = js_object_get(json, "module");
    if (!mod) return NULL;

    const char *meta_arr = js_object_get(mod, "metadata");
    size_t count = 0;
    if (meta_arr && *js_skip_ws(meta_arr) == '[') {
        const char *cur = meta_arr;
        const char *elem;
        while ((elem = js_array_iter(&cur)) != NULL) {
            if (*js_skip_ws(elem) == '{' && count < 1024) count++;
        }
    }

    OH_NativeBundle_ModuleMetadata *out = (OH_NativeBundle_ModuleMetadata *)
        calloc(1, sizeof(*out));
    if (!out) return NULL;
    out[0].moduleName = js_dup_string(js_object_get(mod, "name"));

    if (count > 0) {
        OH_NativeBundle_Metadata *arr = (OH_NativeBundle_Metadata *)
            calloc(count, sizeof(*arr));
        if (!arr) {
            free(out[0].moduleName);
            free(out);
            return NULL;
        }
        size_t i = 0;
        const char *cur = meta_arr;
        const char *elem;
        while ((elem = js_array_iter(&cur)) != NULL && i < count) {
            if (*js_skip_ws(elem) != '{') continue;
            arr[i].name = js_dup_string(js_object_get(elem, "name"));
            arr[i].value = js_dup_string(js_object_get(elem, "value"));
            arr[i].resource = js_dup_string(js_object_get(elem, "resource"));
            i++;
        }
        out[0].metadataArray = arr;
        out[0].metadataArraySize = i;
    }
    if (size) *size = 1;
    return out;
}

/* ── AbilityResourceInfo ─────────────────────────────────────────────── */

#define HOA_ABILITY_INFO_MAGIC 0x4142494fu /* 'ABIO' */
#define HOA_ABILITY_INFO_MAX   256u

struct OH_NativeBundle_AbilityResourceInfo {
    uint32_t magic;
    char *bundleName;
    char *moduleName;
    char *abilityName;
    char *label;
    int32_t appIndex;
    bool isDefault;
};

typedef struct {
    const char *ext;
    const char *mime;
} HoaExtMime;

static const HoaExtMime kExtMime[] = {
    { "txt",  "text/plain" },
    { "html", "text/html" },
    { "htm",  "text/html" },
    { "json", "application/json" },
    { "csv",  "text/csv" },
    { "pdf",  "application/pdf" },
    { "zip",  "application/zip" },
    { "mp3",  "audio/mpeg" },
    { "m4a",  "audio/mp4" },
    { "wav",  "audio/x-wav" },
    { "mp4",  "video/mp4" },
    { "jpg",  "image/jpeg" },
    { "jpeg", "image/jpeg" },
    { "png",  "image/png" },
    { "webp", "image/webp" },
};

static bool str_ieq(const char *a, const char *b, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

/* Maps a file extension (with or without leading '.') to a MIME type. */
static const char *ext_to_mime(const char *fileType)
{
    if (!fileType || !fileType[0]) return NULL;
    if (fileType[0] == '.') fileType++;
    for (size_t i = 0; i < sizeof(kExtMime) / sizeof(kExtMime[0]); i++) {
        if (strlen(fileType) == strlen(kExtMime[i].ext) &&
            str_ieq(fileType, kExtMime[i].ext, strlen(kExtMime[i].ext))) {
            return kExtMime[i].mime;
        }
    }
    return NULL;
}

/* Does a skill uri "type" declaration cover the requested file type? */
static bool uri_type_matches(const char *declared, const char *fileType, const char *mime)
{
    if (!declared || !declared[0]) return false;
    if (mime && str_ieq(declared, mime, strlen(mime) + 1)) return true;
    if (str_ieq(declared, fileType, strlen(fileType) + 1)) return true;
    /* wildcard declarations such as the text slash-star family */
    if (mime) {
        size_t dl = strlen(declared);
        if (dl >= 2 && declared[dl - 2] == '/' && declared[dl - 1] == '*') {
            if (str_ieq(declared, mime, dl - 1) && strlen(mime) >= dl - 1) return true;
        }
        if (strcmp(declared, "*/*") == 0) return true;
    }
    return false;
}

/* Does a skill uri "path" declaration (e.g. ".txt", "*.txt") cover fileType? */
static bool uri_path_matches(const char *path, const char *fileType)
{
    if (!path || !fileType || !fileType[0]) return false;
    const char *ft = (fileType[0] == '.') ? fileType + 1 : fileType;
    size_t fl = strlen(ft);
    size_t pl = strlen(path);
    if (pl < fl) return false;
    if (str_ieq(path + pl - fl, ft, fl)) {
        if (pl == fl) return true;
        char prev = path[pl - fl - 1];
        if (prev == '.' || prev == '*') return true;
    }
    return false;
}

/* Returns true when the ability object declares a skill handling fileType. */
static bool ability_handles_file_type(const char *ability, const char *fileType, const char *mime)
{
    const char *skills = js_object_get(ability, "skills");
    if (!skills || *js_skip_ws(skills) != '[') return false;
    const char *sk_cur = skills;
    const char *sk;
    while ((sk = js_array_iter(&sk_cur)) != NULL) {
        if (*js_skip_ws(sk) != '{') continue;
        const char *uris = js_object_get(sk, "uris");
        if (!uris || *js_skip_ws(uris) != '[') continue;
        const char *uri_cur = uris;
        const char *uri;
        while ((uri = js_array_iter(&uri_cur)) != NULL) {
            if (*js_skip_ws(uri) != '{') continue;
            char declared[128];
            const char *type_p = js_object_get(uri, "type");
            if (type_p && js_read_string(type_p, declared, sizeof(declared)) &&
                uri_type_matches(declared, fileType, mime)) {
                return true;
            }
            const char *path_p = js_object_get(uri, "path");
            if (path_p && js_read_string(path_p, declared, sizeof(declared)) &&
                uri_path_matches(declared, fileType)) {
                return true;
            }
        }
    }
    return false;
}

/* Resolves an ability label; "$string:key" is reduced to its key because
 * HOA does not decode resources.index strings in this shim. */
static char *resolve_ability_label(const char *ability)
{
    char buf[512];
    if (!js_read_string(js_object_get(ability, "label"), buf, sizeof(buf))) return NULL;
    if (strncmp(buf, "$string:", 8) == 0) {
        return strdup(buf + 8);
    }
    if (buf[0] == '$') return NULL;
    return strdup(buf);
}

static bool valid_ability_info(const OH_NativeBundle_AbilityResourceInfo *info)
{
    return info != NULL && info->magic == HOA_ABILITY_INFO_MAGIC;
}

static BundleManager_ErrorCode dup_info_field(const char *src, char **out)
{
    *out = strdup(src ? src : "");
    return *out ? BUNDLE_MANAGER_ERROR_CODE_NO_ERROR
                : BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
}

BundleManager_ErrorCode OH_NativeBundle_GetAbilityResourceInfo(
    char *fileType,
    OH_NativeBundle_AbilityResourceInfo **abilityResourceInfo,
    size_t *size)
{
    if (!abilityResourceInfo || !size) return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    *abilityResourceInfo = NULL;
    *size = 0;

    const char *json = load_module_json();
    if (!json) return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
    const char *app = js_object_get(json, "app");
    const char *mod = js_object_get(json, "module");
    if (!mod) return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
    const char *abilities = js_object_get(mod, "abilities");
    if (!abilities || *js_skip_ws(abilities) != '[') return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;

    const char *ft = (fileType && fileType[0]) ? fileType : NULL;
    const char *mime = ft ? (strchr(ft, '/') ? ft : ext_to_mime(ft)) : NULL;

    /* Pass 1: count matching abilities. */
    size_t count = 0;
    const char *cur = abilities;
    const char *ab;
    while ((ab = js_array_iter(&cur)) != NULL) {
        if (*js_skip_ws(ab) != '{') continue;
        bool include;
        if (!ft) {
            bool exported = true;
            js_read_bool(js_object_get(ab, "exported"), &exported);
            include = exported;
        } else {
            include = ability_handles_file_type(ab, ft, mime);
        }
        if (include && count < HOA_ABILITY_INFO_MAX) count++;
    }
    if (count == 0) return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;

    OH_NativeBundle_AbilityResourceInfo *arr = (OH_NativeBundle_AbilityResourceInfo *)
        calloc(count, sizeof(*arr));
    if (!arr) return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;

    char bundle_name[256] = {0};
    if (app) js_read_string(js_object_get(app, "bundleName"), bundle_name, sizeof(bundle_name));
    char module_name[256] = {0};
    js_read_string(js_object_get(mod, "name"), module_name, sizeof(module_name));

    /* Pass 2: fill the matched entries. */
    size_t i = 0;
    cur = abilities;
    while ((ab = js_array_iter(&cur)) != NULL && i < count) {
        if (*js_skip_ws(ab) != '{') continue;
        bool include;
        if (!ft) {
            bool exported = true;
            js_read_bool(js_object_get(ab, "exported"), &exported);
            include = exported;
        } else {
            include = ability_handles_file_type(ab, ft, mime);
        }
        if (!include) continue;
        arr[i].magic = HOA_ABILITY_INFO_MAGIC;
        arr[i].bundleName = bundle_name[0] ? strdup(bundle_name) : NULL;
        arr[i].moduleName = module_name[0] ? strdup(module_name) : NULL;
        arr[i].abilityName = js_dup_string(js_object_get(ab, "name"));
        arr[i].label = resolve_ability_label(ab);
        arr[i].appIndex = 0;
        arr[i].isDefault = false; /* HOA has no default-app registry */
        i++;
    }
    *abilityResourceInfo = arr;
    *size = i;
    return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
}

BundleManager_ErrorCode OH_NativeBundle_GetBundleName(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, char **bundleName)
{
    if (!valid_ability_info(abilityResourceInfo) || !bundleName)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    return dup_info_field(abilityResourceInfo->bundleName, bundleName);
}

BundleManager_ErrorCode OH_NativeBundle_GetModuleName(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, char **moduleName)
{
    if (!valid_ability_info(abilityResourceInfo) || !moduleName)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    return dup_info_field(abilityResourceInfo->moduleName, moduleName);
}

BundleManager_ErrorCode OH_NativeBundle_GetAbilityName(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, char **abilityName)
{
    if (!valid_ability_info(abilityResourceInfo) || !abilityName)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    return dup_info_field(abilityResourceInfo->abilityName, abilityName);
}

BundleManager_ErrorCode OH_NativeBundle_GetLabel(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, char **label)
{
    if (!valid_ability_info(abilityResourceInfo) || !label)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    return dup_info_field(abilityResourceInfo->label, label);
}

BundleManager_ErrorCode OH_NativeBundle_GetAppIndex(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, int *appIndex)
{
    if (!valid_ability_info(abilityResourceInfo) || !appIndex)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    *appIndex = abilityResourceInfo->appIndex;
    return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
}

BundleManager_ErrorCode OH_NativeBundle_CheckDefaultApp(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, bool *isDefault)
{
    if (!valid_ability_info(abilityResourceInfo) || !isDefault)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    *isDefault = abilityResourceInfo->isDefault;
    return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
}

BundleManager_ErrorCode OH_AbilityResourceInfo_Destroy(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo, size_t count)
{
    if (!abilityResourceInfo || count == 0 || count > HOA_ABILITY_INFO_MAX)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    for (size_t i = 0; i < count; i++) {
        if (abilityResourceInfo[i].magic != HOA_ABILITY_INFO_MAGIC) continue;
        free(abilityResourceInfo[i].bundleName);
        free(abilityResourceInfo[i].moduleName);
        free(abilityResourceInfo[i].abilityName);
        free(abilityResourceInfo[i].label);
        memset(&abilityResourceInfo[i], 0, sizeof(abilityResourceInfo[i]));
    }
    free(abilityResourceInfo);
    return BUNDLE_MANAGER_ERROR_CODE_NO_ERROR;
}

int OH_NativeBundle_GetSize()
{
    return (int)sizeof(struct OH_NativeBundle_AbilityResourceInfo);
}

/*
 * Kept as a stub: HOA cannot build an ArkUI_DrawableDescriptor from the HAP
 * icon here (that requires decoding resources.index/resfile through ArkUI's
 * pixelmap API, which this shim does not link).  Arguments are validated so
 * callers get a documented error code rather than a crash.
 */
BundleManager_ErrorCode OH_NativeBundle_GetDrawableDescriptor(
    OH_NativeBundle_AbilityResourceInfo *abilityResourceInfo,
    ArkUI_DrawableDescriptor **drawableIcon)
{
    if (!valid_ability_info(abilityResourceInfo) || !drawableIcon)
        return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
    *drawableIcon = NULL;
    return BUNDLE_MANAGER_ERROR_CODE_PARAM_INVALID;
}
