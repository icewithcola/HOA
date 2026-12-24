#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

struct got_target {
    const char *name;
    void *addr;
};

// Forward declarations
int elf_patch_libc_to_libb(const char *path);
int elf_patch_got_signal(const char *so_basename,
                          const struct got_target *targets, int ntargets);
int elf_patch_runpath_to_origin(const char *path);
int elf_load_with_deps(const char *path);
int elf_load_with_deps_ex(const char *path,
                          char *err_buf, size_t err_buf_sz,
                          char *needed_buf, size_t needed_buf_sz);
int elf_load_direct_ex(const char *path, char *err_buf, size_t err_buf_sz);
int elf_patch_libcxx(const char *path);
int elf_patch_signals(const char *path);

/*
 * Best-effort callback invoked ONLY when dlopen() fails so Kotlin callers
 * receive the exact dlerror() text and DT_NEEDED chain without requiring
 * extra JNI exports in libb.map or adding overhead on the happy path.
 */
static void report_native_load_failure(JNIEnv *env, jclass cls,
                                       const char *target,
                                       const char *error_msg,
                                       const char *needed_csv)
{
    if (env == NULL || cls == NULL) return;
    jmethodID mid = (*env)->GetStaticMethodID(
        env, cls, "onNativeLoadFailure",
        "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)V");
    if (mid == NULL) {
        if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
        return;
    }
    jstring jtarget = (*env)->NewStringUTF(env, target ? target : "");
    jstring jerr = (*env)->NewStringUTF(env, error_msg ? error_msg : "unknown dlopen error");
    jstring jneeded = (*env)->NewStringUTF(env, needed_csv ? needed_csv : "");
    if (jtarget != NULL && jerr != NULL && jneeded != NULL) {
        (*env)->CallStaticVoidMethod(env, cls, mid, jtarget, jerr, jneeded);
    }
    if ((*env)->ExceptionCheck(env)) (*env)->ExceptionClear(env);
    if (jtarget != NULL) (*env)->DeleteLocalRef(env, jtarget);
    if (jerr != NULL) (*env)->DeleteLocalRef(env, jerr);
    if (jneeded != NULL) (*env)->DeleteLocalRef(env, jneeded);
}

JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_patchSo(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (path == NULL) return JNI_FALSE;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return JNI_FALSE;

    int ret = elf_patch_libc_to_libb(cpath);
    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (ret == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_patchGot(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (path == NULL) return 0;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return 0;

    const char *slash = strrchr(cpath, '/');
    const char *basename = slash ? slash + 1 : cpath;

    /*
     * Each target redirects a GOT entry in the HAP .so from the symbol's
     * default resolution (usually bionic's libc.so) to libb.so's bridge
     * implementation.  &func resolves to libb.so's own definition via
     * -Wl,-Bsymbolic.
     */
    extern void *eglCreateWindowSurface(void *, void *, void *, const int *);
    extern void *eglCreatePlatformWindowSurface(void *, void *, void *, const int *);
    struct got_target targets[] = {
        { "sigaction", (void *)&sigaction },
        { "abort",     (void *)&abort },
        /* OHOS players (e.g. libThumbPlayer) pass HOA's OHNativeWindow* straight
         * to Android EGL; unwrap it to the real ANativeWindow* first. */
        { "eglCreateWindowSurface", (void *)&eglCreateWindowSurface },
        { "eglCreatePlatformWindowSurface", (void *)&eglCreatePlatformWindowSurface },
    };

    int n = elf_patch_got_signal(basename, targets,
                                 sizeof(targets) / sizeof(targets[0]));
    __android_log_print(ANDROID_LOG_INFO, "BRIDGE-GOT",
                        "patchGot(%s): patched %d GOT entries",
                        basename, n);

    /*
     * Unify the C++ ABI (libc++abi) across the HAP: some HAP .so files
     * statically link their own copy (libmmkv.so exports __cxa_throw,
     * __gxx_personality_v0, _Unwind_RaiseException, ...).  With RTLD_GLOBAL
     * loading, undefined references in one .so bind to whichever copy was
     * resolved first, so an exception thrown through one libc++abi runtime
     * cannot be caught by a frame linked against another (std::terminate).
     * Rebind all such slots to the isolated OHOS libc++_shared.so
     * (libcpp_n1_oh.so) so every HAP .so shares one exception runtime.
     */
    extern int hoa_cxa_probe_install(const char *so_basename);
    hoa_cxa_probe_install(basename);

    /* Patch libarkui_android.so's JsWindow objects: HAP fullscreen calls
     * window.getPreferredOrientation / getEnabledSystemBars which HOA's
     * JsWindow property table lacks -> shown=false.  Intercept napi_wrap to
     * add them when a JsWindow JS object is created. */
    {
        static int hoa_window_shim_attempted = 0;
        if (!hoa_window_shim_attempted) {
            hoa_window_shim_attempted = 1;
            extern int hoa_napi_wrap_observer(void *, void *, void *, void *, void *, void *);
            struct got_target wtargets[] = {
                { "napi_wrap", (void *)&hoa_napi_wrap_observer },
            };
            int wn = elf_patch_got_signal("libarkui_android.so", wtargets, 1);
            __android_log_print(ANDROID_LOG_INFO, "BRIDGE-GOT",
                                "window shim: patched %d napi_wrap GOT entries", wn);
            extern int hoa_napi_set_named_property_observer(void *, void *, const char *, void *);
            struct got_target prop_targets[] = {
                { "napi_set_named_property", (void *)&hoa_napi_set_named_property_observer },
            };
            int pn = elf_patch_got_signal("libarkui_android.so", prop_targets, 1);
            __android_log_print(ANDROID_LOG_INFO, "BRIDGE-GOT",
                                "window shim: patched %d napi_set_named_property GOT entries", pn);
        }
    }

    /* Apply any runtime inline hooks listed in HOA_HOOK_FILE for this .so. */
    extern int hoa_hook_apply_for(const char *so_basename);
    hoa_hook_apply_for(basename);

    /* Also honor hooks that target libarkui_android.so itself (exported NAPI
     * entry points like napi_throw_error).  patchGot only runs for HAP .so
     * files, so libarkui_android.so would otherwise never be hooked. */
    {
        static int hoa_arkui_hooks_attempted = 0;
        if (!hoa_arkui_hooks_attempted) {
            hoa_arkui_hooks_attempted = 1;
            hoa_hook_apply_for("libarkui_android.so");
        }
    }

    /* Register HOA's @ohos:bundle.bundleManager shim (signatureInfo driven by
     * the DeviceInfo overrides) after libarkui_android.so's statically
     * registered bundle.bundleManager, so our module lands at the head of
     * NativeModuleManager's list and wins lookup.  Done once per process;
     * patchGot runs from preloadNativeDeps after libarkui_android is loaded. */
    static int hoa_bundle_shim_attempted = 0;
    if (!hoa_bundle_shim_attempted) {
        hoa_bundle_shim_attempted = 1;
        void *h = dlopen("libbundle_bundlemanager.so", RTLD_NOW | RTLD_GLOBAL);
        if (h) {
            __android_log_print(ANDROID_LOG_INFO, "BRIDGE-GOT",
                                "bundle.bundleManager shim loaded");
        } else {
            const char *e = dlerror();
            __android_log_print(ANDROID_LOG_WARN, "BRIDGE-GOT",
                                "bundle.bundleManager shim not loaded: %s",
                                e ? e : "null");
        }
    }

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return n;
}

/*
 * Load a shared library via dlopen() with topological dependency
 * resolution.  DT_NEEDED dependencies that exist as files in the same
 * directory are recursively loaded first, then the target is loaded
 * with RTLD_GLOBAL.
 *
 * Returns 0 on success, -1 on failure. On failure, reports exact dlerror()
 * and DT_NEEDED chain to ElfPatcher.onNativeLoadFailure().
 */
JNIEXPORT jint JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_nativeLoad(JNIEnv *env, jclass cls, jstring path)
{
    if (path == NULL) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return -1;

    char err_buf[512];
    char needed_buf[512];
    int ret = elf_load_with_deps_ex(cpath, err_buf, sizeof(err_buf),
                                    needed_buf, sizeof(needed_buf));
    if (ret != 0) {
        report_native_load_failure(env, cls, cpath, err_buf, needed_buf);
    }

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return ret;
}

/*
 * Fast-path load used by the warm ELF cache: the cached topological order
 * guarantees dependencies are already loaded, so skip the NOLOAD probe and
 * DT_NEEDED re-parse and do one dlopen(RTLD_NOW | RTLD_GLOBAL).
 * Returns 0 on success, -1 on failure (dlerror captured for diagnostics).
 */
JNIEXPORT jint JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_nativeLoadDirect(JNIEnv *env, jclass cls, jstring path)
{
    if (path == NULL) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return -1;

    char err_buf[512];
    int ret = elf_load_direct_ex(cpath, err_buf, sizeof(err_buf));
    if (ret != 0) {
        report_native_load_failure(env, cls, cpath, err_buf, "");
    }

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return ret;
}

/*
 * Patch the DT_RUNPATH (and DT_RPATH) of an ELF shared library to
 * "$ORIGIN" so that DT_NEEDED dependencies are resolved from the
 * same directory at runtime.
 *
 * Returns JNI_TRUE if a RUNPATH/RPATH was patched (or already "$ORIGIN"),
 * JNI_FALSE if the file had none or on error.
 */
JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_patchRunpath(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (path == NULL) return JNI_FALSE;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return JNI_FALSE;

    int ret = elf_patch_runpath_to_origin(cpath);

    __android_log_print(ANDROID_LOG_INFO, "BRIDGE-RPATH",
                        "patchRunpath(%s): %s",
                        cpath, ret == 0 ? "patched" : "no runpath or error");

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (ret == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_patchLibcxx(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (path == NULL) return JNI_FALSE;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return JNI_FALSE;

    int ret = elf_patch_libcxx(cpath);

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return (ret == 0) ? JNI_TRUE : JNI_FALSE;
}

JNIEXPORT jint JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_patchSignals(JNIEnv *env, jclass cls, jstring path)
{
    (void)cls;
    if (path == NULL) return -1;
    const char *cpath = (*env)->GetStringUTFChars(env, path, NULL);
    if (cpath == NULL) return -1;

    int ret = elf_patch_signals(cpath);

    (*env)->ReleaseStringUTFChars(env, path, cpath);
    return ret;
}

JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_loadGlobal(JNIEnv *env, jclass cls, jstring name)
{
    if (name == NULL) return JNI_FALSE;
    const char *cname = (*env)->GetStringUTFChars(env, name, NULL);
    if (cname == NULL) return JNI_FALSE;

    (void)dlerror();
    void *h = dlopen(cname, RTLD_NOW | RTLD_GLOBAL);
    if (h == NULL) {
        const char *err = dlerror();
        const char *reason = (err != NULL && err[0] != '\0') ? err : "unknown dlopen error";
        __android_log_print(ANDROID_LOG_WARN, "BRIDGE-LOAD",
                            "loadGlobal(%s) FAILED: %s", cname, reason);
        report_native_load_failure(env, cls, cname, reason, "");
    }
    (*env)->ReleaseStringUTFChars(env, name, cname);
    return (h != NULL) ? JNI_TRUE : JNI_FALSE;
}

/*
 * Initialize the HAP's bundled MMKV library.
 *
 * ArkUI-X has no appStartup runtime, so HAP startup tasks that would call
 * MMKV.initialize(rootDir) never run, and the first mmkvWithID() call aborts
 * with "You should Call MMKV.initialize() first.".
 *
 * libmmkv.so exports `mmkvInitialize(const char *rootDir, int logLevel)`;
 * resolve it from the already-loaded HAP library and call it with a writable
 * directory.
 */
JNIEXPORT jboolean JNICALL
Java_app_hackeris_hoa_hap_ElfPatcher_initMmkv(JNIEnv *env, jclass cls, jstring rootDir)
{
    (void)cls;
    if (rootDir == NULL) return JNI_FALSE;
    const char *dir = (*env)->GetStringUTFChars(env, rootDir, NULL);
    if (dir == NULL) return JNI_FALSE;

    typedef void (*mmkv_init_fn)(const char *, int);
    mmkv_init_fn init_fn = (mmkv_init_fn)dlsym(RTLD_DEFAULT, "mmkvInitialize");
    if (init_fn == NULL) {
        void *h = dlopen("libmmkv.so", RTLD_NOW | RTLD_NOLOAD);
        if (h == NULL) h = dlopen("libmmkv.so", RTLD_NOW | RTLD_GLOBAL);
        if (h != NULL) init_fn = (mmkv_init_fn)dlsym(h, "mmkvInitialize");
    }
    jboolean ok = JNI_FALSE;
    if (init_fn != NULL) {
        /* logLevel 0 = MMKVLogDebug; only matters when a log handler is set. */
        init_fn(dir, 0);
        ok = JNI_TRUE;
        __android_log_print(ANDROID_LOG_INFO, "BRIDGE-LOAD",
                            "mmkvInitialize(%s) called", dir);
    } else {
        __android_log_print(ANDROID_LOG_WARN, "BRIDGE-LOAD",
                            "mmkvInitialize not found in loaded libraries");
    }
    (*env)->ReleaseStringUTFChars(env, rootDir, dir);
    return ok;
}
