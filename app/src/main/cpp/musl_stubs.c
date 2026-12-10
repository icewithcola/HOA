#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <fcntl.h>

// ── __libc_malloc / __libc_calloc / __libc_realloc ──────────────────
//
// Some musl source files (#define malloc __libc_malloc) redirect their
// malloc calls.  Route all three to bionic's allocator.

void *__libc_malloc(size_t n)       { return malloc(n); }

// ── __environ ────────────────────────────────────────────────────────
//
// Used by popen.c to pass the environment to posix_spawn.
// In musl, __environ is weak_alias(environ). We can't alias to an
// external bionic symbol, so we provide a separate definition and
// point it to environ at load time.

extern char **environ;
char **__environ = NULL;

__attribute__((constructor)) static void __musl_stubs_init(void) {
    __environ = environ;
}

// __thread_list_lock and __copy_tls are now provided by
// musl's src/env/__init_tls.c which is compiled into libb.so.

// ── MUSL_LOGW ───────────────────────────────────────────────────────
//
// OHOS HiLog wrapper.  The guard in pthread_impl.h prevents inclusion
// of the real header, but some code still references the function.
// Provide a weak no-op stub.
//
// The real signature is MUSL_LOGW(const char *fmt, ...) but since we
// define it as a no-op, a variadic macro in the OHOS header would be
// ideal.  Here we provide a function stub.

void MUSL_LOGW(const char *fmt, ...) { (void)fmt; }

// ── fdsan (OHOS file descriptor sanitizer) ───────────────────────────
//
// Several musl source files (stdio/__fdopen.c, __fopen_rb_ca.c,
// __stdio_close.c, dirent/opendir.c, fdopendir.c, closedir.c) call
// OHOS fdsan functions that don't exist on Android.  Provide no-op stubs.

uint64_t fdsan_create_owner_tag(int type, uint64_t value)
    { (void)type; return value; }
int fdsan_exchange_owner_tag(int fd, uint64_t old_tag, uint64_t new_tag)
    { (void)fd; (void)old_tag; (void)new_tag; return 0; }
int fdsan_close_with_tag(int fd, uint64_t tag)
    { (void)tag; return close(fd); }
void __init_fdsan(void) {}
int fdsan_set_error_level(int level) { (void)level; return 0; }

// ── __get_vdso_addr ──────────────────────────────────────────────────
//
// Resolves VDSO function pointers for fast clock_gettime etc. on Linux.
// On Android bionic manages VDSO internally.  Return NULL to force the
// slower syscall fallback path.

void *__get_vdso_addr(const char *vername, const char *name)
{
    (void)vername; (void)name;
    return NULL;
}

void __get_vdso_info(void) {}

// ── __assert_fail ────────────────────────────────────────────────────
//
// musl's assert() macro calls __assert_fail(), but bionic uses
// __assert() / __assert2().  Provide a bridge so OHOS-built .so files
// (including libc++_shared.so) can resolve this symbol.
//
// The musl signature is:
//   _Noreturn void __assert_fail(const char *expr, const char *file,
//                                 int line, const char *func);

#include <android/log.h>

void __assert_fail(const char *expr, const char *file, int line,
                   const char *func)
{
    __android_log_print(ANDROID_LOG_FATAL, "HOA-BRIDGE",
        "__assert_fail: %s:%d: %s: assertion \"%s\" failed",
        file ? file : "?", line,
        func ? func : "?", expr ? expr : "?");
    abort();
}

// ── bcmp ────────────────────────────────────────────────────────────
//
// BSD byte-compare function present in musl but not in bionic (which
// only provides memcmp).  OHOS libc++_shared.so references it.

int bcmp(const void *s1, const void *s2, size_t n)
{
    return memcmp(s1, s2, n);
}

// ── __fd_chk ────────────────────────────────────────────────────────
//
// musl fortify check for FD_SET / FD_CLR (FD_SETSIZE = 1024).

void __fd_chk(int fd)
{
    if (fd < 0 || fd >= 1024) {
        __android_log_print(ANDROID_LOG_FATAL, "HOA-BRIDGE",
            "__fd_chk: invalid file descriptor %d (FD_SETSIZE=1024)", fd);
        abort();
    }
}

// ── __open_chk ──────────────────────────────────────────────────────
//
// musl fortify check for 2-argument open(pathname, flags).
// Delegates directly to bionic's open(pathname, flags, 0).

int __open_chk(const char *pathname, int flags)
{
    return open(pathname, flags, 0);
}

// ── atexit ──────────────────────────────────────────────────────────
//
// On Android bionic, atexit() is a static wrapper in crtbegin_so.o
// rather than a dynamic export in libc.so.  OHOS musl-linked .so
// files import atexit dynamically from libc.so (-> libb.so).

extern int __cxa_atexit(void (*func)(void *), void *arg, void *dso);

static void __atexit_trampoline(void *p)
{
    ((void (*)(void))(uintptr_t)p)();
}

int atexit(void (*func)(void))
{
    if (!func) {
        return -1;
    }
    return __cxa_atexit(__atexit_trampoline, (void *)(uintptr_t)func, NULL);
}

