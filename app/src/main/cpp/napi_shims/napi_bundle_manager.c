/*
 * @ohos:bundle.bundleManager shim for HOA.
 *
 * The ArkUI-X static implementation in libarkui_android.so
 * (bundle_manager_module.cpp) fills BundleInfo from module.json, but
 * module.json carries no signing material on HOA, so `signatureInfo`
 * comes back with empty appId/fingerprint.  HAPs that read
 * `bundleManager.getBundleInfoForSelfSync(GET_BUNDLE_INFO_WITH_SIGNATURE_INFO)`
 * (device fingerprint / analytics SDKs) therefore see empty
 * signature data and refuse to initialize.
 *
 * This shim registers the same module name from its own shared library so
 * HAPs resolve to it first (NativeModuleManager::Register inserts at head).
 * It parses the current HAP's module.json for bundleName/vendor/version and
 * fills appId/appIdentifier/fingerprint from the DeviceInfo SHM so
 * `deviceinfo_ctl.py set bundleAppId <v>` etc. applies on the next JS call
 * without restarting the HAP.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#include "hoa_ext_state.h"
#include "hoa_json.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <android/log.h>
#define LOG_TAG "HOA-BM"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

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

/* Build the RouterItem array from the HAP's
 * resources/base/profile/hm_router_map.json.  Router frameworks read the page
 * table from BundleInfo.routerMap and HapModuleInfo.routerMap; empty arrays
 * make every route unresolvable so no page content is ever built. */
static napi_value hoa_build_router_map(napi_env env)
{
    napi_value rm = 0;
    napi_create_array(env, &rm);

    char module_json[512] = "";
    if (!hoa_find_module_json(module_json, sizeof(module_json))) return rm;
    char *slash = strrchr(module_json, '/');
    if (!slash) return rm;
    *slash = '\0';
    char map_path[600];
    snprintf(map_path, sizeof(map_path),
             "%s/resources/base/profile/hm_router_map.json", module_json);
    FILE *fp = fopen(map_path, "rb");
    if (!fp) return rm;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz <= 0 || sz > 4 * 1024 * 1024) {
        fclose(fp);
        return rm;
    }
    rewind(fp);
    char *json = (char *)malloc((size_t)sz + 1);
    if (!json) {
        fclose(fp);
        return rm;
    }
    size_t n = fread(json, 1, (size_t)sz, fp);
    fclose(fp);
    json[n] = '\0';

    HoaJsonVal *root = hoa_json_parse(json);
    free(json);
    if (!root) {
        LOGI("routerMap: parse failed for %s", map_path);
        return rm;
    }
    const HoaJsonVal *arr = hoa_json_get(root, "routerMap");
    size_t count = arr ? hoa_json_len(arr) : 0;
    LOGI("routerMap: loaded %zu entries from %s", count, map_path);
    for (size_t i = 0; i < count; i++) {
        const HoaJsonVal *e = hoa_json_at(arr, i);
        if (!e) continue;
        napi_value obj = 0;
        napi_create_object(env, &obj);
        hoa_napi_set_str(env, obj, "name",
                         hoa_json_str(hoa_json_get(e, "name"), ""));
        hoa_napi_set_str(env, obj, "moduleName",
                         hoa_json_str(hoa_json_get(e, "moduleName"), ""));
        hoa_napi_set_str(env, obj, "bundleName",
                         hoa_json_str(hoa_json_get(e, "bundleName"), ""));
        hoa_napi_set_str(env, obj, "pageSourceFile",
                         hoa_json_str(hoa_json_get(e, "pageSourceFile"), ""));
        hoa_napi_set_str(env, obj, "buildFunction",
                         hoa_json_str(hoa_json_get(e, "buildFunction"), ""));
        hoa_napi_set_str(env, obj, "ohmurl",
                         hoa_json_str(hoa_json_get(e, "ohmurl"), ""));
        /* RouterItem.customData is a JSON *string* per the SDK; frameworks
         * JSON.parse() it, so an object here would throw. Entries in the HAP's
         * map may carry `data` instead of `customData`; those must still get a
         * serialized object, otherwise JSON.parse(undefined) yields undefined
         * and the next `.name` read throws. */
        const HoaJsonVal *custom = hoa_json_get(e, "customData");
        HoaJsonBuf buf;
        hoa_jbuf_init(&buf);
        hoa_jbuf_cstr(&buf, "{");
        int first = 1;
        hoa_jbuf_key(&buf, "name", &first);
        hoa_jbuf_str(&buf, custom ? hoa_json_str(hoa_json_get(custom, "name"), "")
                                  : hoa_json_str(hoa_json_get(e, "name"), ""));
        hoa_jbuf_key(&buf, "pageUrl", &first);
        hoa_jbuf_str(&buf, custom ? hoa_json_str(hoa_json_get(custom, "pageUrl"), "")
                                  : hoa_json_str(hoa_json_get(e, "name"), ""));
        hoa_jbuf_key(&buf, "animator", &first);
        hoa_jbuf_str(&buf, custom ? hoa_json_str(hoa_json_get(custom, "animator"), "") : "");
        hoa_jbuf_key(&buf, "templatePath", &first);
        hoa_jbuf_str(&buf, custom ? hoa_json_str(hoa_json_get(custom, "templatePath"), "") : "");
        hoa_jbuf_cstr(&buf, "}");
        if (buf.data) {
            hoa_napi_set_str(env, obj, "customData", buf.data);
            hoa_jbuf_free(&buf);
        }
        napi_set_element(env, rm, (uint32_t)i, obj);
    }
    hoa_json_free(root);
    return rm;
}

static void hoa_fill_router_map(napi_env env, napi_value info)
{
    napi_set_named_property(env, info, "routerMap", hoa_build_router_map(env));
}

/* Fill hapModulesInfo / reqPermissionDetails / permissionGrantStates from the
 * current module.json.  HAP SDKs (Qimei, TPNS, Bugly) assume these arrays are
 * populated when the corresponding BundleFlag is requested and index [0]
 * without checking, so an empty array throws TypeError in JS. */
static void hoa_fill_module_arrays(napi_env env, napi_value info, const char *json, const char *bundle)
{
    napi_value mods = 0, perms = 0, grants = 0;
    napi_create_array(env, &mods);
    napi_create_array(env, &perms);
    napi_create_array(env, &grants);

    napi_value mod = 0;
    napi_create_object(env, &mod);
    const char *name = "entry";
    char module_name[128] = "entry";
    char desc[128] = "";
    if (json) {
        /* module.name in module.json.  Use the JSON DOM: a plain strstr for
         * "name" hits the first metadata entry ({"name": "client_id", ...})
         * instead of module.name, which mislabels the HAP module. */
        HoaJsonVal *root = hoa_json_parse(json);
        if (root) {
            const HoaJsonVal *m = hoa_json_get(root, "module");
            const char *mn = m ? hoa_json_str(hoa_json_get(m, "name"), "") : "";
            if (mn[0]) {
                snprintf(module_name, sizeof(module_name), "%s", mn);
                name = module_name;
            }
            const char *md = m ? hoa_json_str(hoa_json_get(m, "description"), "") : "";
            if (md[0]) snprintf(desc, sizeof(desc), "%s", md);
            hoa_json_free(root);
        }
    }
    LOGI("hapModulesInfo[0].name = %s (bundle=%s)", name, bundle ? bundle : "?");
    hoa_napi_set_str(env, mod, "name", name);
    hoa_napi_set_str(env, mod, "moduleName", name);
    hoa_napi_set_str(env, mod, "bundleName", bundle);
    hoa_napi_set_str(env, mod, "description", desc);
    hoa_napi_set_int(env, mod, "descriptionId", 0);
    hoa_napi_set_int(env, mod, "iconId", 0);
    hoa_napi_set_int(env, mod, "labelId", 0);
    hoa_napi_set_int(env, mod, "moduleType", 0);
    hoa_napi_set_int(env, mod, "installationFree", 0);
    napi_set_named_property(env, mod, "routerMap", hoa_build_router_map(env));
    napi_set_element(env, mods, 0, mod);

    if (json) {
        HoaJsonVal *root = hoa_json_parse(json);
        if (root) {
            const HoaJsonVal *m = hoa_json_get(root, "module");
            const HoaJsonVal *rp = m ? hoa_json_get(m, "requestPermissions") : NULL;
            size_t n = rp ? hoa_json_len(rp) : 0;
            for (size_t i = 0; i < n; i++) {
                const HoaJsonVal *p = hoa_json_at(rp, i);
                const char *pn = p ? hoa_json_str(hoa_json_get(p, "name"), "") : "";
                if (!pn[0]) continue;
                napi_value perm = 0;
                napi_create_object(env, &perm);
                hoa_napi_set_str(env, perm, "name", pn);
                const char *reason = hoa_json_str(hoa_json_get(p, "reason"), "");
                hoa_napi_set_str(env, perm, "reason", reason);
                hoa_napi_set_int(env, perm, "reasonId", 0);
                hoa_napi_set_str(env, perm, "moduleName", name);
                {
                    napi_value us = 0;
                    napi_create_object(env, &us);
                    napi_value ab = 0;
                    napi_create_array(env, &ab);
                    napi_set_named_property(env, us, "abilities", ab);
                    hoa_napi_set_str(env, us, "when", "inuse");
                    napi_set_named_property(env, perm, "usedScene", us);
                }
                napi_set_element(env, perms, (uint32_t)i, perm);

                napi_value g = 0;
                napi_create_object(env, &g);
                hoa_napi_set_str(env, g, "permissionName", pn);
                hoa_napi_set_int(env, g, "grantStatus", 0); /* PERMISSION_GRANTED */
                hoa_napi_set_int(env, g, "grantFlags", 0);
                {
                    napi_value us = 0;
                    napi_create_object(env, &us);
                    napi_value ab = 0;
                    napi_create_array(env, &ab);
                    napi_set_named_property(env, us, "abilities", ab);
                    hoa_napi_set_str(env, us, "when", "inuse");
                    napi_set_named_property(env, g, "usedScene", us);
                }
                napi_set_element(env, grants, (uint32_t)i, g);
            }
            hoa_json_free(root);
        }
    }
    /* Extra well-known permissions that HAP SDKs (Qimei AAID/OAID) query
     * unconditionally; report them granted even when module.json does not
     * list them (HOA has no runtime permission model). */
    {
        uint32_t glen = 0;
        napi_get_array_length(env, grants, &glen);
        const char *p1 = "ohos.permission.APP_TRACKING_CONSENT";
        const char *p2 = "ohos.permission.DISTRIBUTED_DATASYNC";
        for (int i = 0; i < 2; i++) {
            const char *pn = (i == 0) ? p1 : p2;
            napi_value g = 0;
            napi_create_object(env, &g);
            hoa_napi_set_str(env, g, "permissionName", pn);
            hoa_napi_set_int(env, g, "grantStatus", 0);
            hoa_napi_set_int(env, g, "grantFlags", 0);
            {
                napi_value us = 0;
                napi_create_object(env, &us);
                napi_value ab = 0;
                napi_create_array(env, &ab);
                napi_set_named_property(env, us, "abilities", ab);
                hoa_napi_set_str(env, us, "when", "inuse");
                napi_set_named_property(env, g, "usedScene", us);
            }
            napi_set_element(env, grants, glen + (uint32_t)i, g);
        }
    }
    napi_set_named_property(env, info, "hapModulesInfo", mods);
    /* HSP (shared package) info: HMRouter and friends iterate
     * bundleInfo.hspModulesInfo and read `.name` off each entry, so always
     * expose an array even when the bundle ships no shared packages. */
    {
        napi_value hsps = 0;
        napi_create_array(env, &hsps);
        napi_set_named_property(env, info, "hspModulesInfo", hsps);
    }
    napi_set_named_property(env, info, "reqPermissionDetails", perms);
    napi_set_named_property(env, info, "permissionGrantStates", grants);
}

static napi_value hoa_make_signature_info(napi_env env)
{
    napi_value sig = 0;
    char ov[128];
    const char *app_id = HOA_EXT_DEFAULT_BUNDLE_APP_ID;
    const char *fingerprint = HOA_EXT_DEFAULT_BUNDLE_FINGERPRINT;
    const char *app_identifier = HOA_EXT_DEFAULT_BUNDLE_APP_IDENTIFIER;
    napi_create_object(env, &sig);
    if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_APP_ID, ov, sizeof(ov))) app_id = ov;
    if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_FINGERPRINT, ov, sizeof(ov))) fingerprint = ov;
    if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_APP_IDENTIFIER, ov, sizeof(ov))) app_identifier = ov;
    hoa_napi_set_str(env, sig, "appId", app_id);
    hoa_napi_set_str(env, sig, "fingerprint", fingerprint);
    hoa_napi_set_str(env, sig, "appIdentifier", app_identifier);

    /* certificate is a single base64 DER string per @ohos.bundle.bundleManager
     * SignatureInfo.certificate: string (not an array). */
    hoa_napi_set_str(env, sig, "certificate", "114514");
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
    LOGI("bundleInfo flags=0x%x bundle=%s versionName=%s versionCode=%s", flags, bundle, version_name, version_code);
    hoa_napi_set_str(env, info, "name", bundle);
    hoa_napi_set_str(env, info, "vendor", vendor);
    hoa_napi_set_int(env, info, "versionCode", version_code[0] ? atoi(version_code) : 0);
    hoa_napi_set_str(env, info, "versionName", version_name);
    hoa_napi_set_int(env, info, "minCompatibleVersionCode", 0);
    hoa_napi_set_int(env, info, "targetVersion", 12);

    char str[128];
    if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_APP_ID, str, sizeof(str))) {
        hoa_napi_set_str(env, info, "appId", str);
    }
    if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_APP_IDENTIFIER, str, sizeof(str))) {
        hoa_napi_set_str(env, info, "appIdentifier", str);
    }
    hoa_napi_set_int(env, info, "installTime", 0);
    hoa_napi_set_int(env, info, "updateTime", 0);
    hoa_napi_set_int(env, info, "firstInstallTime", 0);
    hoa_napi_set_int(env, info, "appIndex", 0);
    hoa_napi_set_str(env, info, "buildVersion", "0");
    hoa_fill_router_map(env, info);

    {
        napi_value app = 0;
        napi_create_object(env, &app);
        hoa_napi_set_str(env, app, "name", bundle);
        hoa_napi_set_str(env, app, "description", "");
        hoa_napi_set_int(env, app, "descriptionId", 0);
        hoa_napi_set_bool(env, app, "enabled", 1);
        hoa_napi_set_str(env, app, "label", "");
        hoa_napi_set_int(env, app, "labelId", 0);
        hoa_napi_set_str(env, app, "icon", "");
        hoa_napi_set_int(env, app, "iconId", 0);
        hoa_napi_set_str(env, app, "process", bundle);
        {
            napi_value pa = 0;
            napi_create_array(env, &pa);
            napi_set_named_property(env, app, "permissions", pa);
        }
        hoa_napi_set_str(env, app, "codePath", "");
        { napi_value mu = 0; napi_create_object(env, &mu); napi_set_named_property(env, app, "metadata", mu); }
        { napi_value ma = 0; napi_create_array(env, &ma); napi_set_named_property(env, app, "metadataArray", ma); }
        hoa_napi_set_bool(env, app, "removable", 1);
        hoa_napi_set_int(env, app, "bundleType", 0);
        hoa_napi_set_int(env, app, "accessTokenId", 0);
        hoa_napi_set_int(env, app, "appCloneIndex", 0);
        hoa_napi_set_int(env, app, "uid", 0);
        hoa_napi_set_int(env, app, "installTime", 0);
        hoa_napi_set_int(env, app, "firstInstallTime", 0);
        hoa_napi_set_int(env, app, "updateTime", 0);
        hoa_napi_set_str(env, app, "appDistributionType", "app_gallery");
        hoa_napi_set_str(env, app, "appProvisionType", "debug");
        hoa_napi_set_bool(env, app, "systemApp", 0);
        hoa_napi_set_bool(env, app, "debug", 1);
        hoa_napi_set_bool(env, app, "dataUnclearable", 0);
        hoa_napi_set_str(env, app, "nativeLibraryPath", "");
        hoa_napi_set_int(env, app, "appIndex", 0);
        hoa_napi_set_str(env, app, "installSource", "");
        hoa_napi_set_str(env, app, "releaseType", "");
        hoa_napi_set_bool(env, app, "cloudFileSyncEnabled", 0);
        hoa_napi_set_int(env, app, "flags", 0);
        hoa_napi_set_str(env, app, "moduleName", "");
        if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_FINGERPRINT, str, sizeof(str))) {
            hoa_napi_set_str(env, app, "fingerprint", str);
        }
        if (hoa_ext_state_get_str_or_default(HOA_DI_BUNDLE_APP_IDENTIFIER, str, sizeof(str))) {
            hoa_napi_set_str(env, app, "appIdentifier", str);
        }
        napi_set_named_property(env, info, "appInfo", app);
    }

    /* Kotlin/Native HAP layers read bundleInfo.appInfo / signatureInfo
     * unconditionally (passing them into non-null Kotlin params), so always
     * populate both objects instead of nulling them out when the caller did
     * not set the corresponding flag. */
    (void)flags;
    napi_set_named_property(env, info, "signatureInfo", hoa_make_signature_info(env));

    {
        char *mj = hoa_load_module_json();
        hoa_fill_module_arrays(env, info, mj, bundle);
        free(mj);
    }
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
