/*
 * @ohos:bundle.bundleManager shim for HOA.
 *
 * The ArkUI-X static implementation in libarkui_android.so
 * (bundle_manager_module.cpp) fills BundleInfo from module.json, but
 * module.json carries no signing material on HOA, so `signatureInfo`
 * comes back with empty appId/fingerprint.  HAPs that read
 * `bundleManager.getBundleInfoForSelfSync(GET_BUNDLE_INFO_WITH_SIGNATURE_INFO)`
 * (Weishi Qimei36, Bugly device fingerprint, ...) therefore see empty
 * signature data and refuse to initialize.
 *
 * This shim registers the same module name from its own shared library so
 * HAPs resolve to it first (NativeModuleManager::Register inserts at head).
 * It parses the current HAP's module.json for bundleName/vendor/version and
 * fills appId/appIdentifier/fingerprint from the 8713 DeviceInfo SHM so
 * `deviceinfo_ctl.py set bundleAppId <v>` etc. applies on the next JS call
 * without restarting the HAP.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#include "hoa_ext_state.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define HOA_BUNDLE_FLAG_WITH_APPLICATION 0x00000001u
#define HOA_BUNDLE_FLAG_WITH_SIGNATURE_INFO 0x00000020u

/* Find the HAP module directory that owns the current process. */
static int hoa_find_module_json(char *out_path, size_t out_sz)
{
    const char *base = "/data/user/0/app.hackeris.hoa/files/hap";
    DIR *d = opendir(base);
    if (!d) return 0;
    char best_path[512] = "";
    time_t best_mtime = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char path[512];
        snprintf(path, sizeof(path), "%s/%s/module.json", base, ent->d_name);
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime >= best_mtime) {
            best_mtime = st.st_mtime;
            snprintf(best_path, sizeof(best_path), "%s", path);
        }
    }
    closedir(d);
    if (!best_path[0]) return 0;
    snprintf(out_path, out_sz, "%s", best_path);
    return 1;
}

static int hoa_json_find_string(const char *json, const char *key, char *out, size_t out_sz)
{
    char search[128];
    snprintf(search, sizeof(search), "\"%s\"", key);
    const char *p = strstr(json, search);
    if (!p) return 0;
    p += strlen(search);
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != ':') return 0;
    p++;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    if (*p != '"') return 0;
    p++;
    size_t i = 0;
    while (*p && *p != '"' && i + 1 < out_sz) {
        if (*p == '\\' && p[1]) p++;
        out[i++] = *p++;
    }
    out[i] = '\0';
    return i > 0;
}

static char *hoa_load_module_json(void)
{
    char path[512];
    if (!hoa_find_module_json(path, sizeof(path))) return NULL;
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz <= 0 || sz > 65536) { fclose(fp); return NULL; }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) { fclose(fp); return NULL; }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[n] = '\0';
    return buf;
}

static napi_value hoa_make_signature_info(napi_env env)
{
    napi_value sig = 0;
    char ov[128];
    const char *app_id = "";
    const char *fingerprint = "";
    napi_create_object(env, &sig);
    if (hoa_ext_state_get_str(HOA_DI_BUNDLE_APP_ID, ov, sizeof(ov))) app_id = ov;
    if (hoa_ext_state_get_str(HOA_DI_BUNDLE_FINGERPRINT, ov, sizeof(ov))) fingerprint = ov;
    hoa_napi_set_str(env, sig, "appId", app_id);
    hoa_napi_set_str(env, sig, "fingerprint", fingerprint);
    return sig;
}

static napi_value hoa_make_bundle_info(napi_env env, int32_t flags)
{
    napi_value info = 0;
    napi_create_object(env, &info);

    char bundle[256] = "";
    char vendor[128] = "";
    char version_name[64] = "";
    char version_code[32] = "";
    char *json = hoa_load_module_json();
    if (json) {
        hoa_json_find_string(json, "bundleName", bundle, sizeof(bundle));
        hoa_json_find_string(json, "vendor", vendor, sizeof(vendor));
        hoa_json_find_string(json, "versionName", version_name, sizeof(version_name));
        hoa_json_find_string(json, "versionCode", version_code, sizeof(version_code));
        free(json);
    }
    hoa_napi_set_str(env, info, "name", bundle);
    hoa_napi_set_str(env, info, "vendor", vendor);
    hoa_napi_set_int(env, info, "versionCode", version_code[0] ? atoi(version_code) : 0);
    hoa_napi_set_str(env, info, "versionName", version_name);
    hoa_napi_set_int(env, info, "minCompatibleVersionCode", 0);
    hoa_napi_set_int(env, info, "targetVersion", 12);

    char str[128];
    if (hoa_ext_state_get_str(HOA_DI_BUNDLE_APP_ID, str, sizeof(str))) {
        hoa_napi_set_str(env, info, "appId", str);
    }
    if (hoa_ext_state_get_str(HOA_DI_BUNDLE_APP_IDENTIFIER, str, sizeof(str))) {
        hoa_napi_set_str(env, info, "appIdentifier", str);
    }

    if (flags & HOA_BUNDLE_FLAG_WITH_APPLICATION) {
        napi_value app = 0;
        napi_create_object(env, &app);
        hoa_napi_set_str(env, app, "name", bundle);
        if (hoa_ext_state_get_str(HOA_DI_BUNDLE_FINGERPRINT, str, sizeof(str))) {
            hoa_napi_set_str(env, app, "fingerprint", str);
        }
        if (hoa_ext_state_get_str(HOA_DI_BUNDLE_APP_IDENTIFIER, str, sizeof(str))) {
            hoa_napi_set_str(env, app, "appIdentifier", str);
        }
        napi_set_named_property(env, info, "appInfo", app);
    } else {
        napi_value nullv = 0;
        napi_get_null(env, &nullv);
        napi_set_named_property(env, info, "appInfo", nullv);
    }

    if (flags & HOA_BUNDLE_FLAG_WITH_SIGNATURE_INFO) {
        napi_set_named_property(env, info, "signatureInfo", hoa_make_signature_info(env));
    } else {
        napi_value nullv = 0;
        napi_get_null(env, &nullv);
        napi_set_named_property(env, info, "signatureInfo", nullv);
    }

    napi_value arr = 0;
    napi_create_array(env, &arr);
    napi_set_named_property(env, info, "hapModulesInfo", arr);
    napi_create_array(env, &arr);
    napi_set_named_property(env, info, "reqPermissionDetails", arr);
    napi_create_array(env, &arr);
    napi_set_named_property(env, info, "permissionGrantStates", arr);
    return info;
}

static napi_value hoa_get_bundle_info_for_self_sync(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0};
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    int32_t flags = 0;
    if (argc >= 1) hoa_napi_get_arg_i32(env, argv[0], &flags);
    return hoa_make_bundle_info(env, flags);
}

static napi_value hoa_get_bundle_info_for_self(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = {0};
    napi_get_cb_info(env, info, &argc, argv, 0, 0);
    int32_t flags = 0;
    if (argc >= 1) hoa_napi_get_arg_i32(env, argv[0], &flags);
    napi_value result = hoa_make_bundle_info(env, flags);
    return hoa_napi_async_return(env, info, result);
}

static napi_value hoa_bundle_init(napi_env env, napi_value exports)
{
    hoa_napi_set_fn(env, exports, "getBundleInfoForSelfSync", hoa_get_bundle_info_for_self_sync);
    hoa_napi_set_fn(env, exports, "getBundleInfoForSelf", hoa_get_bundle_info_for_self);

    napi_value flags = 0;
    napi_create_object(env, &flags);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_DEFAULT", 0x00000000);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_APPLICATION", 0x00000001);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_HAP_MODULE", 0x00000002);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_ABILITY", 0x00000004);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_REQUESTED_PERMISSION", 0x00000010);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_SIGNATURE_INFO", 0x00000020);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_METADATA", 0x00000040);
    hoa_napi_set_int(env, flags, "GET_BUNDLE_INFO_WITH_DISABLE", 0x00000080);
    napi_set_named_property(env, exports, "BundleFlag", flags);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("bundle.bundleManager", hoa_bundle_init)
