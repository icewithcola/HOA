/*
 * @ohos:app.appstartup.startupManager -- NAPI shim.
 *
 * ArkUI-X has no appStartup runtime, so HAP startup tasks never run.  HAPs
 * rely on them for framework initialization (router tables, MMKV init,
 * logging, device-ticket setup, ...), so skipping them leaves the ability's
 * pages uninitialized (e.g. a router that reports "ERR_INIT_NOT_READY") and
 * aborts on first MMKV use with "You should Call MMKV.initialize() first."
 *
 * This shim implements the minimum viable appStartup runtime:
 *   - On module init it runs the auto-start tasks listed in the HAP's
 *     resources/base/profile/startup_config.json (excluding those marked
 *     excludeFromAutoStart).
 *   - `startupManager.run(names, context, config)` loads and runs the
 *     requested tasks (defaulting to the auto-start set) in dependency order,
 *     invoking each task's `init(context)` and then notifying dependents via
 *     `onDependencyCompleted(dependency, result)`.
 *   - It also keeps the existing MMKV.initialize() bootstrap, since HAPs call
 *     that from a startup task as well.
 */
#define _POSIX_C_SOURCE 200809L

#include "hoa_napi_shim.h"
#include "hoa_json.h"

#include <stdbool.h>

#define LOG_TAG "HOA-SMN"
#include <android/log.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)

extern napi_status napi_load_module_with_info(
    napi_env env, const char *path, const char *module_info, napi_value *result);
extern napi_status napi_is_exception_pending(napi_env env, bool *result);
extern napi_status napi_get_and_clear_last_exception(napi_env env, napi_value *result);

static int g_mmkv_tried = 0;
static int g_auto_run_done = 0;
/* HAP module directory (…/files/hap/<bundle>.<module>) used to resolve
 * resources/rawfile files for the synthetic context's resourceManager. */
static char g_mod_dir[512] = "";

static int is_callable(napi_env env, napi_value v)
{
    if (!v) return 0;
    napi_valuetype t = napi_undefined;
    if (napi_typeof(env, v, &t) != napi_ok) return 0;
    return t == napi_function;
}

/* Clear any pending JS exception so a failing startup task can never abort
 * the host process; the failure is logged and the next task still runs. */
static void clear_pending_exception(napi_env env, const char *where)
{
    bool pending = false;
    if (napi_is_exception_pending(env, &pending) == napi_ok && pending) {
        napi_value err = NULL;
        napi_get_and_clear_last_exception(env, &err);
        LOGW("%s: cleared pending JS exception", where);
    }
}

/* Returns the callable initialize and sets *receiver to the object it must be
 * called on (static class methods read their state from `this`). */
static napi_value pick_initialize(napi_env env, napi_value ns, napi_value *receiver)
{
    if (receiver) *receiver = ns;
    if (!ns) return NULL;
    napi_value v = NULL;
    if (napi_get_named_property(env, ns, "initialize", &v) == napi_ok && is_callable(env, v)) {
        return v;
    }
    static const char *kHolders[] = { "MMKV", "default" };
    for (size_t i = 0; i < sizeof(kHolders) / sizeof(kHolders[0]); i++) {
        napi_value holder = NULL;
        if (napi_get_named_property(env, ns, kHolders[i], &holder) != napi_ok || !holder) continue;
        if (napi_get_named_property(env, holder, "initialize", &v) == napi_ok && is_callable(env, v)) {
            if (receiver) *receiver = holder;
            return v;
        }
    }
    return NULL;
}

static void try_mmkv_init(napi_env env)
{
    if (g_mmkv_tried) return;
    g_mmkv_tried = 1;

    /* MUST contain a '/': GetModuleNameWithPath() takes the segment after the
     * first slash, and an empty module name aborts the runtime. */
    static const char *kModuleInfo[] = {
        "com.tencent.hm.news/phone",
    };
    static const char *kCandidates[] = {
        "@normalized:N&&&@tencent/mmkv/Index&2.2.4",
        "@normalized:N&&&@tencent/mmkv/src/main/ets/utils/MMKV&2.2.4",
    };
    for (size_t m = 0; m < sizeof(kModuleInfo) / sizeof(kModuleInfo[0]); m++) {
        const char *module_info = kModuleInfo[m];
        for (size_t i = 0; i < sizeof(kCandidates) / sizeof(kCandidates[0]); i++) {
            napi_value ns = NULL;
            napi_status st = napi_load_module_with_info(env, kCandidates[i], module_info, &ns);
            LOGI("load %s -> st=%d ns=%p", kCandidates[i], (int)st, (void *)ns);
            if (st != napi_ok || !ns) continue;

            napi_value receiver = ns;
            napi_value initialize = pick_initialize(env, ns, &receiver);
            if (!initialize) {
                LOGW("%s: no callable initialize", kCandidates[i]);
                continue;
            }
            /* The JS wrapper takes a context-like object and derives its
             * store directory from `filesDir` (a plain string arg would
             * produce "undefined/mmkv"). */
            napi_value ctx = NULL;
            napi_create_object(env, &ctx);
            napi_value v = NULL;
            static const char *kFields[][2] = {
                { "filesDir", "/data/user/0/app.hackeris.hoa/files" },
                { "cacheDir", "/data/user/0/app.hackeris.hoa/cache" },
                { "tempDir", "/data/user/0/app.hackeris.hoa/cache" },
                { "databaseDir", "/data/user/0/app.hackeris.hoa/database" },
                { "preferencesDir", "/data/user/0/app.hackeris.hoa/preference" },
                { "bundleCodeDir", "/data/user/0/app.hackeris.hoa/files" },
            };
            for (size_t f = 0; f < sizeof(kFields) / sizeof(kFields[0]); f++) {
                if (napi_create_string_utf8(env, kFields[f][1], HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, ctx, kFields[f][0], v);
                }
            }
            napi_value res = NULL;
            napi_status cst = napi_call_function(env, receiver, initialize, 1, &ctx, &res);
            LOGI("call initialize -> st=%d", (int)cst);
            if (cst == napi_ok) return;
            clear_pending_exception(env, "mmkv initialize");
        }
    }
}

/* ── HAP module directory discovery ─────────────────────────────────────── */

/* Locate the directory that owns this process's HAP module (the most recently
 * modified <files/hap>/<bundle>.<module>/ containing module.json). */
static int find_module_dir(char *out_dir, size_t out_sz)
{
    const char *base = "/data/user/0/app.hackeris.hoa/files/hap";
    DIR *d = opendir(base);
    if (!d) return 0;
    char best[512] = "";
    time_t best_mtime = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        char dir[512];
        char path[600];
        snprintf(dir, sizeof(dir), "%s/%s", base, ent->d_name);
        snprintf(path, sizeof(path), "%s/module.json", dir);
        struct stat st;
        if (stat(path, &st) == 0 && S_ISREG(st.st_mode) && st.st_mtime >= best_mtime) {
            best_mtime = st.st_mtime;
            snprintf(best, sizeof(best), "%s", dir);
        }
    }
    closedir(d);
    if (!best[0]) return 0;
    snprintf(out_dir, out_sz, "%s", best);
    return 1;
}

/* Read a whole file into a NUL-terminated heap buffer (caller frees). */
static char *read_text_file(const char *path, size_t max_sz)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) return NULL;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    if (sz <= 0 || (size_t)sz > max_sz) {
        fclose(fp);
        return NULL;
    }
    rewind(fp);
    char *buf = (char *)malloc((size_t)sz + 1);
    if (!buf) {
        fclose(fp);
        return NULL;
    }
    size_t n = fread(buf, 1, (size_t)sz, fp);
    fclose(fp);
    buf[n] = '\0';
    return buf;
}

/* Extract "<bundleName>/<moduleName>" from module.json, which is what
 * napi_load_module_with_info() expects as its module_info argument. */
static int read_module_info(char *out, size_t out_sz, const char *mod_dir)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/module.json", mod_dir);
    char *json = read_text_file(path, 128 * 1024);
    if (!json) return 0;
    HoaJsonVal *root = hoa_json_parse(json);
    free(json);
    if (!root) return 0;
    const char *bundle = "";
    const char *module = "";
    const HoaJsonVal *app = hoa_json_get(root, "app");
    if (app) {
        bundle = hoa_json_str(hoa_json_get(app, "bundleName"), "");
    }
    const HoaJsonVal *mod = hoa_json_get(root, "module");
    if (mod) {
        module = hoa_json_str(hoa_json_get(mod, "name"), "");
    }
    int ok = 0;
    if (bundle[0] && module[0]) {
        snprintf(out, out_sz, "%s/%s", bundle, module);
        ok = 1;
    }
    hoa_json_free(root);
    return ok;
}

/* Read the startup task table from resources/base/profile/startup_config.json.
 * Returns the parsed root (caller frees), or NULL if absent. */
static HoaJsonVal *load_startup_config(const char *mod_dir)
{
    char path[600];
    snprintf(path, sizeof(path), "%s/resources/base/profile/startup_config.json", mod_dir);
    char *json = read_text_file(path, 256 * 1024);
    if (!json) {
        LOGW("startup_config.json not found at %s", path);
        return NULL;
    }
    HoaJsonVal *root = hoa_json_parse(json);
    free(json);
    return root;
}

/* ── task execution ─────────────────────────────────────────────────────── */

typedef struct {
    const char *name;
    const char *ohmurl;
    int done;
} TaskEntry;

/* Track per-name results so dependents can receive them, plus skip re-running
 * the same task twice (e.g. auto-start and an explicit run() request). */
#define MAX_TASKS 32
static TaskEntry g_tasks[MAX_TASKS];
static int g_task_count = 0;

static TaskEntry *find_task(const char *name)
{
    for (int i = 0; i < g_task_count; i++) {
        if (g_tasks[i].name && strcmp(g_tasks[i].name, name) == 0) {
            return &g_tasks[i];
        }
    }
    return NULL;
}

/* Resolve the task class from a module namespace: prefer `default`, then any
 * callable own property (HAP modules export either `export default class X`
 * or a named class). */
static napi_value pick_task_ctor(napi_env env, napi_value ns)
{
    if (!ns) return NULL;
    napi_value ctor = NULL;
    if (napi_get_named_property(env, ns, "default", &ctor) == napi_ok && ctor) {
        if (is_callable(env, ctor)) return ctor;
        /* `default` may itself be an object wrapping the class. */
        napi_value inner = NULL;
        if (napi_get_named_property(env, ctor, "default", &inner) == napi_ok && is_callable(env, inner)) {
            return inner;
        }
    }
    napi_value names = NULL;
    if (napi_get_property_names(env, ns, &names) == napi_ok && names) {
        uint32_t len = 0;
        napi_get_array_length(env, names, &len);
        for (uint32_t i = 0; i < len; i++) {
            napi_value key = NULL;
            char buf[128] = { 0 };
            if (napi_get_element(env, names, i, &key) != napi_ok || !key) continue;
            if (!hoa_napi_get_str(env, key, buf, sizeof(buf), NULL)) continue;
            if (strcmp(buf, "default") == 0 || strcmp(buf, "__esModule") == 0) continue;
            napi_value v = NULL;
            if (napi_get_named_property(env, ns, buf, &v) != napi_ok || !v) continue;
            if (is_callable(env, v)) return v;
        }
    }
    return NULL;
}

/* Construct a task instance from its module and call init(context).  Returns
 * the module namespace value (for result propagation) in *out_result. */
static void run_task(napi_env env, const char *module_info, const char *name,
                     const char *ohmurl, napi_value context, napi_value *out_result)
{
    if (out_result) *out_result = NULL;
    if (!ohmurl || !ohmurl[0]) return;

    napi_value ns = NULL;
    napi_status st = napi_load_module_with_info(env, ohmurl, module_info, &ns);
    if (st != napi_ok || !ns) {
        LOGW("task %s: load module %s failed st=%d", name, ohmurl, (int)st);
        clear_pending_exception(env, "load startup task");
        return;
    }
    napi_value ctor = pick_task_ctor(env, ns);
    if (!ctor) {
        LOGW("task %s: module exports no task class", name);
        return;
    }
    napi_value inst = NULL;
    if (is_callable(env, ctor)) {
        if (napi_new_instance(env, ctor, 0, NULL, &inst) != napi_ok || !inst) {
            LOGW("task %s: instantiation failed", name);
            clear_pending_exception(env, "instantiate startup task");
            return;
        }
    } else {
        /* Some tasks may export an object literal rather than a class. */
        inst = ctor;
    }

    napi_value init_fn = NULL;
    if (napi_get_named_property(env, inst, "init", &init_fn) == napi_ok && is_callable(env, init_fn)) {
        napi_value res = NULL;
        napi_value argv[1] = { context };
        napi_status cst = napi_call_function(env, inst, init_fn, 1, argv, &res);
        LOGI("task %s: init -> st=%d", name, (int)cst);
        if (out_result) *out_result = res;
        clear_pending_exception(env, "startup task init");
    } else {
        LOGW("task %s: no callable init()", name);
    }
}

/* Notify a task that one of its dependencies completed. */
static void notify_dependency(napi_env env, const char *module_info, TaskEntry *t,
                              const char *dep_name, napi_value dep_result)
{
    if (!t || !t->done) return;
    napi_value ns = NULL;
    if (napi_load_module_with_info(env, t->ohmurl, module_info, &ns) != napi_ok || !ns) {
        clear_pending_exception(env, "reload startup task");
        return;
    }
    napi_value ctor = pick_task_ctor(env, ns);
    if (!ctor) return;
    napi_value inst = NULL;
    if (is_callable(env, ctor)) {
        if (napi_new_instance(env, ctor, 0, NULL, &inst) != napi_ok || !inst) {
            clear_pending_exception(env, "instantiate startup task");
            return;
        }
    } else {
        inst = ctor;
    }
    napi_value cb = NULL;
    if (napi_get_named_property(env, inst, "onDependencyCompleted", &cb) != napi_ok ||
        !is_callable(env, cb)) {
        return;
    }
    napi_value dep_name_val = NULL;
    napi_value undefined = NULL;
    napi_create_string_utf8(env, dep_name, HOA_NAPI_AUTO_LENGTH, &dep_name_val);
    napi_get_undefined(env, &undefined);
    napi_value argv[2] = { dep_name_val, dep_result ? dep_result : undefined };
    napi_status cst = napi_call_function(env, inst, cb, 2, argv, NULL);
    LOGI("task %s: onDependencyCompleted(%s) -> st=%d", t->name, dep_name, (int)cst);
    clear_pending_exception(env, "onDependencyCompleted");
}

/* Run the configured startup tasks in dependency order.
 * want_names: optional NULL-terminated array of task names to restrict to
 * (NULL = all tasks that are not excludeFromAutoStart). */
static void run_startup_tasks(napi_env env, const char *module_info, const char *mod_dir,
                              const char *const *want_names, napi_value context)
{
    HoaJsonVal *root = load_startup_config(mod_dir);
    if (!root) return;
    const HoaJsonVal *tasks = hoa_json_get(root, "startupTasks");
    size_t n = tasks ? hoa_json_len(tasks) : 0;
    LOGI("startup tasks to consider: %zu", n);

    /* Collect the task table. */
    g_task_count = 0;
    for (size_t i = 0; i < n && g_task_count < MAX_TASKS; i++) {
        const HoaJsonVal *t = hoa_json_at(tasks, i);
        if (!t) continue;
        const char *name = hoa_json_str(hoa_json_get(t, "name"), "");
        const char *ohmurl = hoa_json_str(hoa_json_get(t, "ohmurl"), "");
        int exclude = hoa_json_bool(hoa_json_get(t, "excludeFromAutoStart"), 0);
        if (!name[0] || !ohmurl[0]) continue;
        if (!want_names && exclude) continue;
        if (want_names) {
            int found = 0;
            for (const char *const *w = want_names; *w; w++) {
                if (strcmp(*w, name) == 0) {
                    found = 1;
                    break;
                }
            }
            if (!found) continue;
        }
        TaskEntry *e = find_task(name);
        if (!e) {
            e = &g_tasks[g_task_count++];
            e->name = name;
            e->ohmurl = ohmurl;
            e->done = 0;
        }
    }

    /* Simple iterative dependency ordering: repeatedly run any task whose
     * dependencies are all done (or not part of the selected set). */
    int progress = 1;
    int guard = 0;
    while (progress && guard++ < (int)g_task_count + 2) {
        progress = 0;
        for (size_t i = 0; i < n; i++) {
            const HoaJsonVal *t = hoa_json_at(tasks, i);
            if (!t) continue;
            const char *name = hoa_json_str(hoa_json_get(t, "name"), "");
            TaskEntry *e = find_task(name);
            if (!e || e->done) continue;
            const HoaJsonVal *deps = hoa_json_get(t, "dependencies");
            size_t dn = deps ? hoa_json_len(deps) : 0;
            int ready = 1;
            for (size_t d = 0; d < dn; d++) {
                const char *dep_name = hoa_json_str(hoa_json_at(deps, d), "");
                if (!dep_name[0]) continue;
                TaskEntry *de = find_task(dep_name);
                if (de && !de->done) {
                    ready = 0;
                    break;
                }
            }
            if (!ready) continue;

            napi_value res = NULL;
            run_task(env, module_info, e->name, e->ohmurl, context, &res);
            e->done = 1;
            progress = 1;

            /* Notify any already-run task that depends on this one. */
            for (size_t j = 0; j < n; j++) {
                const HoaJsonVal *other = hoa_json_at(tasks, j);
                if (!other) continue;
                TaskEntry *oe = find_task(hoa_json_str(hoa_json_get(other, "name"), ""));
                if (!oe || !oe->done) continue;
                const HoaJsonVal *od = hoa_json_get(other, "dependencies");
                size_t odn = od ? hoa_json_len(od) : 0;
                for (size_t k = 0; k < odn; k++) {
                    const char *dep_name = hoa_json_str(hoa_json_at(od, k), "");
                    if (dep_name[0] && strcmp(dep_name, e->name) == 0) {
                        notify_dependency(env, module_info, oe, e->name, res);
                    }
                }
            }
        }
    }
    hoa_json_free(root);
}

/* getApplicationContext(): HAP startup tasks call this to reach filesDir etc.
 * Returning the context itself keeps every field visible, which is what the
 * startup tasks (Rightly / Qimei / MMKV / TPush / Shiply / Beacon) read. */
static napi_value hoa_get_application_context(napi_env env, napi_callback_info info)
{
    size_t argc = 0;
    napi_value this_arg = NULL;
    napi_get_cb_info(env, info, &argc, NULL, &this_arg, NULL);
    return this_arg;
}

static napi_value hoa_get_application_info(napi_env env, napi_callback_info info)
{
    size_t argc = 0;
    napi_value this_arg = NULL;
    napi_get_cb_info(env, info, &argc, NULL, &this_arg, NULL);
    napi_value info_obj = NULL;
    if (this_arg != NULL) {
        napi_get_named_property(env, this_arg, "applicationInfo", &info_obj);
    }
    return info_obj;
}

/* ── resourceManager.getRawFileContentSync ─────────────────────────────────
 * Router frameworks (HMRouterStore et al.) read their route table from the
 * HAP's resources/rawfile via context.resourceManager.getRawFileContentSync().
 * The synthetic startup context had no resourceManager, so the store ended up
 * empty and every route reported "not exist pageUrl in store". */
static napi_value hoa_resmgr_raw_file_content_sync(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char name[512] = "";
    if (argc < 1 || !hoa_napi_get_str(env, argv[0], name, sizeof(name), NULL) || !name[0]) {
        napi_throw_type_error(env, NULL, "rawfile name must be a non-empty string");
        return NULL;
    }
    char path[1024];
    snprintf(path, sizeof(path), "%s/resources/rawfile/%s", g_mod_dir, name);
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        LOGW("getRawFileContentSync: missing %s", path);
        napi_throw_error(env, NULL, "rawfile not found");
        return NULL;
    }
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    rewind(fp);
    if (sz < 0 || sz > 32 * 1024 * 1024) {
        fclose(fp);
        napi_throw_error(env, NULL, "rawfile too large");
        return NULL;
    }
    void *ab_data = NULL;
    napi_value ab = NULL;
    if (napi_create_arraybuffer(env, (size_t)sz, &ab_data, &ab) != napi_ok || !ab) {
        fclose(fp);
        return NULL;
    }
    if (sz > 0 && ab_data != NULL) {
        size_t n = fread(ab_data, 1, (size_t)sz, fp);
        (void)n;
    }
    fclose(fp);
    napi_value u8 = NULL;
    if (napi_create_typedarray(env, napi_uint8_array, (size_t)sz, ab, 0, &u8) != napi_ok || !u8) {
        return ab;
    }
    return u8;
}

static napi_value hoa_resmgr_raw_file_content(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    napi_value content = hoa_resmgr_raw_file_content_sync(env, info);
    if (content == NULL) {
        /* surface the failure through the callback/promise contract */
        return hoa_napi_async_error(env, info, 9001009, "rawfile not found");
    }
    return hoa_napi_async_return(env, info, content);
}

static napi_value hoa_resmgr_raw_file_content_str_sync(napi_env env, napi_callback_info info)
{
    size_t argc = 2;
    napi_value argv[2] = { NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    char name[512] = "";
    if (argc < 1 || !hoa_napi_get_str(env, argv[0], name, sizeof(name), NULL) || !name[0]) {
        napi_throw_type_error(env, NULL, "rawfile name must be a non-empty string");
        return NULL;
    }
    char path[1024];
    snprintf(path, sizeof(path), "%s/resources/rawfile/%s", g_mod_dir, name);
    char *text = read_text_file(path, 32 * 1024 * 1024);
    if (!text) {
        LOGW("getRawFileContentStrSync: missing %s", path);
        napi_throw_error(env, NULL, "rawfile not found");
        return NULL;
    }
    napi_value out = NULL;
    napi_create_string_utf8(env, text, HOA_NAPI_AUTO_LENGTH, &out);
    free(text);
    return out;
}

static napi_value hoa_resmgr_raw_file_list_sync(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value arr = NULL;
    napi_create_array(env, &arr);
    char dir[1024];
    snprintf(dir, sizeof(dir), "%s/resources/rawfile", g_mod_dir);
    DIR *d = opendir(dir);
    if (!d) return arr;
    uint32_t idx = 0;
    struct dirent *ent;
    while ((ent = readdir(d)) != NULL) {
        if (ent->d_name[0] == '.') continue;
        napi_value s = NULL;
        if (napi_create_string_utf8(env, ent->d_name, HOA_NAPI_AUTO_LENGTH, &s) == napi_ok && s) {
            napi_set_element(env, arr, idx++, s);
        }
    }
    closedir(d);
    return arr;
}

static napi_value hoa_resmgr_noop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static void hoa_add_resource_manager(napi_env env, napi_value ctx)
{
    napi_value rm = NULL;
    napi_create_object(env, &rm);
    if (!rm) return;
    napi_value fn = NULL;
    if (napi_create_function(env, "getRawFileContentSync", HOA_NAPI_AUTO_LENGTH,
            hoa_resmgr_raw_file_content_sync, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, rm, "getRawFileContentSync", fn);
    }
    fn = NULL;
    if (napi_create_function(env, "getRawFileContent", HOA_NAPI_AUTO_LENGTH,
            hoa_resmgr_raw_file_content, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, rm, "getRawFileContent", fn);
    }
    fn = NULL;
    if (napi_create_function(env, "getRawFileContentStrSync", HOA_NAPI_AUTO_LENGTH,
            hoa_resmgr_raw_file_content_str_sync, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, rm, "getRawFileContentStrSync", fn);
    }
    fn = NULL;
    if (napi_create_function(env, "getRawFileListSync", HOA_NAPI_AUTO_LENGTH,
            hoa_resmgr_raw_file_list_sync, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, rm, "getRawFileListSync", fn);
    }
    napi_set_named_property(env, ctx, "resourceManager", rm);
    (void)hoa_resmgr_noop;
}

static void hoa_add_context_methods(napi_env env, napi_value ctx)
{
    napi_value fn = NULL;
    if (napi_create_function(env, "getApplicationContext", HOA_NAPI_AUTO_LENGTH,
            hoa_get_application_context, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, ctx, "getApplicationContext", fn);
    }
    fn = NULL;
    if (napi_create_function(env, "getApplicationInfo", HOA_NAPI_AUTO_LENGTH,
            hoa_get_application_info, NULL, &fn) == napi_ok && fn) {
        napi_set_named_property(env, ctx, "getApplicationInfo", fn);
    }
    hoa_add_resource_manager(env, ctx);
}

/* Build a plain context-like object for startup tasks (matches the shape the
 * HAP's StartupTask#init(context) implementations read). */
static napi_value make_startup_context(napi_env env, const char *mod_dir, const char *module_info)
{
    napi_value ctx = NULL;
    napi_create_object(env, &ctx);
    napi_value v = NULL;
    static const char *kFields[][2] = {
        { "filesDir", "/data/user/0/app.hackeris.hoa/files" },
        { "cacheDir", "/data/user/0/app.hackeris.hoa/cache" },
        { "tempDir", "/data/user/0/app.hackeris.hoa/cache" },
        { "databaseDir", "/data/user/0/app.hackeris.hoa/database" },
        { "preferencesDir", "/data/user/0/app.hackeris.hoa/preference" },
        { "bundleCodeDir", "/data/user/0/app.hackeris.hoa/files" },
    };
    for (size_t f = 0; f < sizeof(kFields) / sizeof(kFields[0]); f++) {
        if (napi_create_string_utf8(env, kFields[f][1], HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
            napi_set_named_property(env, ctx, kFields[f][0], v);
        }
    }
    if (mod_dir && mod_dir[0]) {
        if (napi_create_string_utf8(env, mod_dir, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
            napi_set_named_property(env, ctx, "modulePath", v);
        }
    }
    if (module_info && module_info[0]) {
        if (napi_create_string_utf8(env, module_info, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
            napi_set_named_property(env, ctx, "moduleName", v);
        }
        const char *slash = strchr(module_info, '/');
        if (slash) {
            char bundle[256];
            size_t n = (size_t)(slash - module_info);
            if (n >= sizeof(bundle)) n = sizeof(bundle) - 1;
            memcpy(bundle, module_info, n);
            bundle[n] = '\0';
            if (napi_create_string_utf8(env, bundle, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                napi_set_named_property(env, ctx, "bundleName", v);
            }
            const char *mod = slash + 1;
            /* HAP startup tasks read context.applicationInfo.name / bundleName and
             * context.currentHapModuleInfo.* while initializing framework pieces
             * (router, logger).  A context without them makes them throw
             * "Cannot read property name of undefined". */
            napi_value app_info = NULL;
            napi_create_object(env, &app_info);
            if (app_info) {
                if (napi_create_string_utf8(env, bundle, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, app_info, "name", v);
                }
                if (napi_create_string_utf8(env, bundle, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, app_info, "bundleName", v);
                }
                if (napi_create_string_utf8(env, mod, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, app_info, "moduleName", v);
                }
                napi_set_named_property(env, ctx, "applicationInfo", app_info);
            }
            napi_value hap_info = NULL;
            napi_create_object(env, &hap_info);
            if (hap_info) {
                if (napi_create_string_utf8(env, mod, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, hap_info, "name", v);
                }
                if (napi_create_string_utf8(env, mod, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, hap_info, "moduleName", v);
                }
                if (napi_create_string_utf8(env, bundle, HOA_NAPI_AUTO_LENGTH, &v) == napi_ok && v) {
                    napi_set_named_property(env, hap_info, "bundleName", v);
                }
                napi_set_named_property(env, ctx, "currentHapModuleInfo", hap_info);
            }
        }
    }
    hoa_add_context_methods(env, ctx);
    return ctx;
}

/* Auto-run the non-excluded startup tasks once.  Called both from module init
 * and lazily on the first run() to guarantee it happens after the JS runtime
 * is ready. */
static void hoa_open_hmrouter_log(napi_env env, const char *module_info);

static void auto_run_startup(napi_env env)
{
    if (g_auto_run_done) return;
    g_auto_run_done = 1;
    char mod_dir[512] = "";
    char module_info[320] = "";
    if (!find_module_dir(mod_dir, sizeof(mod_dir))) {
        LOGW("auto startup: HAP module dir not found");
        return;
    }
    if (!read_module_info(module_info, sizeof(module_info), mod_dir)) {
        snprintf(module_info, sizeof(module_info), "com.tencent.hm.news/phone");
    }
    snprintf(g_mod_dir, sizeof(g_mod_dir), "%s", mod_dir);
    LOGI("auto startup: module_info=%s dir=%s", module_info, mod_dir);
    napi_value ctx = make_startup_context(env, mod_dir, module_info);
    run_startup_tasks(env, module_info, mod_dir, NULL, ctx);
    hoa_open_hmrouter_log(env, module_info);
}

/* Enable the HAP's router diagnostics.  The router keeps its own logger at
 * ERROR level unless the app calls openLog(); without it every internal state
 * transition (path stack creation, failed pushes) is invisible. */
static void hoa_open_hmrouter_log(napi_env env, const char *module_info)
{
    napi_value ns = NULL;
    if (napi_load_module_with_info(env,
            "@normalized:N&&&@hadss/hmrouter/src/main/ets/api/HMRouterMgr&1.2.4",
            module_info, &ns) != napi_ok || !ns) {
        clear_pending_exception(env, "load router mgr");
        return;
    }
    napi_value mgr = NULL;
    napi_value ctor = NULL;
    napi_get_named_property(env, ns, "HMRouterMgr", &mgr);
    napi_value open_fn = NULL;
    napi_value target = NULL;
    if (mgr != NULL) {
        napi_get_named_property(env, mgr, "openLog", &open_fn);
        if (!is_callable(env, open_fn)) {
            napi_get_named_property(env, mgr, "default", &target);
            if (target != NULL) {
                napi_get_named_property(env, target, "openLog", &open_fn);
                mgr = target;
            }
        } else {
            target = mgr;
        }
    }
    if (!is_callable(env, open_fn)) {
        /* fall back to the module namespace itself */
        napi_get_named_property(env, ns, "openLog", &open_fn);
        target = ns;
    }
    if (!is_callable(env, open_fn)) {
        LOGW("router openLog not found");
        return;
    }
    napi_value level = NULL;
    napi_create_string_utf8(env, "DEBUG", HOA_NAPI_AUTO_LENGTH, &level);
    napi_value argv[1] = { level };
    napi_status st = napi_call_function(env, target, open_fn, 1, argv, NULL);
    LOGI("router openLog(DEBUG) -> st=%d", (int)st);
    clear_pending_exception(env, "router openLog");
    (void)ctor;
}

static napi_value SmRun(napi_env env, napi_callback_info info)
{
    size_t argc = 3;
    napi_value argv[3] = { NULL, NULL, NULL };
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);

    auto_run_startup(env);

    char mod_dir[512] = "";
    char module_info[320] = "";
    if (find_module_dir(mod_dir, sizeof(mod_dir)) &&
        !read_module_info(module_info, sizeof(module_info), mod_dir)) {
        snprintf(module_info, sizeof(module_info), "com.tencent.hm.news/phone");
    }
    if (!mod_dir[0]) {
        snprintf(module_info, sizeof(module_info), "com.tencent.hm.news/phone");
    }

    /* Optional task name list: run(names, context, config) */
    const char *names[32];
    const char *const *want = NULL;
    int name_count = 0;
    if (argc >= 1 && argv[0]) {
        int is_arr = 0;
        if (napi_is_array(env, argv[0], &is_arr) == napi_ok && is_arr) {
            uint32_t len = 0;
            napi_get_array_length(env, argv[0], &len);
            for (uint32_t i = 0; i < len && name_count < 31; i++) {
                napi_value el = NULL;
                char buf[128] = { 0 };
                if (napi_get_element(env, argv[0], i, &el) == napi_ok && el &&
                    hoa_napi_get_str(env, el, buf, sizeof(buf), NULL)) {
                    char *copy = (char *)malloc(strlen(buf) + 1);
                    if (copy) {
                        strcpy(copy, buf);
                        names[name_count++] = copy;
                    }
                }
            }
            names[name_count] = NULL;
            if (name_count > 0) want = names;
        }
    }

    napi_value ctx = (argc >= 2 && argv[1] && hoa_napi_is_object(env, argv[1]))
                         ? argv[1]
                         : make_startup_context(env, mod_dir, module_info);

    if (want) {
        run_startup_tasks(env, module_info, mod_dir, want, ctx);
    }

    for (int i = 0; i < name_count; i++) {
        free((void *)names[i]);
    }

    /* Resolve the returned Promise after running the tasks. */
    napi_value promise = NULL;
    napi_deferred deferred = NULL;
    if (napi_create_promise(env, &deferred, &promise) == napi_ok && promise) {
        napi_value undefined = NULL;
        napi_get_undefined(env, &undefined);
        napi_resolve_deferred(env, deferred, undefined);
        return promise;
    }
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmNoop(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmGetStartupTaskResult(napi_env env, napi_callback_info info)
{
    (void)info;
    napi_value undefined = NULL;
    napi_get_undefined(env, &undefined);
    return undefined;
}

static napi_value SmInit(napi_env env, napi_value exports)
{
    try_mmkv_init(env);
    auto_run_startup(env);

    hoa_napi_set_fn(env, exports, "run", SmRun);
    hoa_napi_set_fn(env, exports, "removeAllStartupTaskResults", SmNoop);
    hoa_napi_set_fn(env, exports, "getStartupTaskResult", SmGetStartupTaskResult);
    hoa_napi_set_fn(env, exports, "isStartupTaskInitialized", SmNoop);
    hoa_napi_set_fn(env, exports, "removeStartupTaskResult", SmNoop);
    napi_set_named_property(env, exports, "startupManager", exports);
    napi_set_named_property(env, exports, "default", exports);
    return exports;
}

HOA_NAPI_REGISTER_MODULE("app.appstartup.startupManager", SmInit)
