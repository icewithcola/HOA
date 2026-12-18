/*
 * egl_window_shim.c -- unwrap HOA's OHNativeWindow* before Android EGL sees it.
 *
 * OHOS players (e.g. weishi's libThumbPlayer TPVideoRender) obtain a window
 * through OH_NativeWindow_CreateNativeWindowFromSurfaceId() and pass that
 * pointer straight to eglCreateWindowSurface().  On OHOS, EGL's NativeWindowType
 * is OHNativeWindow*; on Android, EGL expects ANativeWindow*.
 *
 * HOA's OHNativeWindow is our own struct starting with magic 'nwnd'
 * (0x6e776e64) and a refcount -- not an ANativeWindow.  Passing it to Android
 * libEGL makes eglCreateWindowSurface() read bogus fields (offset 0x90) and
 * call a NULL function pointer -> SIGSEGV in Thread-14 (TPVideoRender).
 *
 * This shim interposes eglCreateWindowSurface (exported by libb.so and also
 * installed via GOT redirect in patchGot) and translates HOA OHNativeWindow*
 * to the real ANativeWindow* stored inside it (hoa_native_window_get_anw).
 * Anything that is not a HOA OHNativeWindow passes through unchanged.
 */
#include <dlfcn.h>
#include <stdint.h>
#include <stddef.h>
#ifdef __ANDROID__
#include <android/log.h>
#define EGL_SHIM_LOG(...) __android_log_print(ANDROID_LOG_INFO, "HOA-EGL", __VA_ARGS__)
#else
#define EGL_SHIM_LOG(...) ((void)0)
#endif

#define HOA_NATIVE_OBJECT_MAGIC_WINDOW 0x6e776e64 /* 'nwnd' */

typedef void *(*eglCreateWindowSurface_fn)(void *dpy, void *config,
                                           void *win, const int *attrib_list);
typedef void *(*hoa_get_anw_fn)(void *win);

static void *resolve_egl_create_window_surface(void)
{
    void *h = dlopen("libEGL.so", RTLD_NOW | RTLD_GLOBAL);
    if (!h) h = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
    /* Fall back to whatever is loaded already (e.g. resolved by the linker). */
    const char *const names[] = {
        "eglCreateWindowSurface",
        NULL
    };
    void *sym = NULL;
    if (h) sym = dlsym(h, names[0]);
    if (!sym) sym = dlsym(RTLD_DEFAULT, names[0]);
    if (!sym) sym = dlsym(RTLD_NEXT, names[0]);
    return sym;
}

/* Translate a HOA OHNativeWindow* to its underlying ANativeWindow* (if any).
 * Returns `window` unchanged for real ANativeWindow pointers. */
void *hoa_egl_unwrap_window(void *window)
{
    if (!window) return window;
    int32_t magic = *(const int32_t *)window;
    if (magic != HOA_NATIVE_OBJECT_MAGIC_WINDOW) return window;
    static hoa_get_anw_fn get_anw;
    if (!get_anw) {
        get_anw = (hoa_get_anw_fn)dlsym(RTLD_DEFAULT, "hoa_native_window_get_anw");
        if (!get_anw) {
            void *h = dlopen("libnative_window.so", RTLD_NOW | RTLD_NOLOAD);
            if (!h) h = dlopen("libnative_window.so", RTLD_NOW | RTLD_GLOBAL);
            if (h) get_anw = (hoa_get_anw_fn)dlsym(h, "hoa_native_window_get_anw");
        }
    }
    if (!get_anw) return window;
    void *anw = get_anw(window);
    if (anw) {
        static int logged;
        if (logged < 3) {
            logged++;
            EGL_SHIM_LOG(
                                "eglCreateWindowSurface: unwrapped OHNativeWindow %p -> ANativeWindow %p",
                                window, anw);
        }
        return anw;
    }
    return window;
}

void *eglCreateWindowSurface(void *dpy, void *config, void *window,
                             const int *attrib_list)
{
    static eglCreateWindowSurface_fn real;
    if (!real) {
        /* Resolve the Android implementation without re-entering ourselves:
         * dlsym on the already-loaded libEGL handle. */
        real = (eglCreateWindowSurface_fn)resolve_egl_create_window_surface();
    }
    void *win = hoa_egl_unwrap_window(window);
    if (!real) return NULL;
    return real(dpy, config, win, attrib_list);
}

/* Some OHOS players use the platform variant instead. */
typedef void *(*eglCreatePlatformWindowSurface_fn)(void *dpy, void *config,
                                                   void *win, const int *attrib_list);

void *eglCreatePlatformWindowSurface(void *dpy, void *config, void *window,
                                     const int *attrib_list)
{
    static eglCreatePlatformWindowSurface_fn real;
    if (!real) {
        void *h = dlopen("libEGL.so", RTLD_NOW | RTLD_GLOBAL);
        if (!h) h = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
        if (h) real = (eglCreatePlatformWindowSurface_fn)dlsym(h, "eglCreatePlatformWindowSurface");
        if (!real) real = (eglCreatePlatformWindowSurface_fn)dlsym(RTLD_DEFAULT, "eglCreatePlatformWindowSurface");
    }
    void *win = hoa_egl_unwrap_window(window);
    if (!real) return NULL;
    return real(dpy, config, win, attrib_list);
}
