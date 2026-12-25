#define _GNU_SOURCE
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <stdint.h>
#include <pthread.h>
#include <stdbool.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <stdarg.h>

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

// ── Fortify *_chk stubs for musl-linked .so files ───────────────────

ssize_t __send_chk(int socket, const void *buf, size_t len, size_t buf_size, int flags)
{
    if (len > buf_size) abort();
    return send(socket, buf, len, flags);
}

ssize_t __recv_chk(int socket, void *buf, size_t len, size_t buf_size, int flags)
{
    if (len > buf_size) abort();
    return recv(socket, buf, len, flags);
}

ssize_t __read_chk(int fd, void *buf, size_t count, size_t buf_size)
{
    if (count > buf_size) abort();
    return read(fd, buf, count);
}

ssize_t __write_chk(int fd, const void *buf, size_t count, size_t buf_size)
{
    if (count > buf_size) abort();
    return write(fd, buf, count);
}

size_t __fread_chk(void *buf, size_t size, size_t count, FILE *stream, size_t buf_size)
{
    if (size != 0 && count > buf_size / size) abort();
    return fread(buf, size, count, stream);
}

size_t __fwrite_chk(const void *buf, size_t size, size_t count, FILE *stream, size_t buf_size)
{
    if (size != 0 && count > buf_size / size) abort();
    return fwrite(buf, size, count, stream);
}

void *__memcpy_chk(void *dest, const void *src, size_t count, size_t dst_len)
{
    if (count > dst_len) abort();
    return memcpy(dest, src, count);
}

int __vsnprintf_chk(char *dest, size_t supplied_size, int flags, size_t dst_len, const char *format, va_list va)
{
    (void)flags;
    if (supplied_size > dst_len) abort();
    return vsnprintf(dest, supplied_size, format, va);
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

// ── OHOS libc++ (std::__n1) fallback symbols ────────────────────────
//
// Fallback for HAP .so files referencing std::__n1 symbols when the HAP
// does not bundle its own libc++_shared.so (which is otherwise isolated
// as libcpp_n1_oh.so).

size_t _ZNSt4__n112__next_primeEm(size_t n)
{
    static const size_t primes[] = {
        2, 3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53,
        59, 61, 67, 71, 73, 79, 83, 89, 97, 101, 103, 107, 109, 113,
        127, 131, 137, 139, 149, 151, 157, 163, 167, 173, 179, 181,
        191, 193, 197, 199, 211, 223, 227, 229, 233, 239, 241, 251,
        257, 263, 269, 271, 277, 281, 283, 293, 307, 311, 313, 317,
        331, 337, 347, 349, 353, 359, 367, 373, 379, 383, 389, 397,
        401, 409, 419, 421, 431, 433, 439, 443, 449, 457, 461, 463,
        467, 479, 487, 491, 499, 503, 509, 521, 523, 541, 547, 557,
        563, 569, 571, 577, 587, 593, 599, 601, 607, 613, 617, 619,
        631, 641, 643, 647, 653, 659, 661, 673, 677, 683, 691, 701,
        709, 719, 727, 733, 739, 743, 751, 757, 761, 769, 773, 787,
        797, 809, 811, 821, 823, 827, 829, 839, 853, 857, 859, 863,
        877, 881, 883, 887, 907, 911, 919, 929, 937, 941, 947, 953,
        967, 971, 977, 983, 991, 997, 1009, 1013, 1019, 1021, 1031,
        1033, 1039, 1049, 1051, 1061, 1063, 1069, 1087, 1091, 1093,
        1097, 1103, 1109, 1117, 1123, 1129, 1151, 1153, 1163, 1171,
        1181, 1187, 1193, 1201, 1213, 1217, 1223, 1229, 1231, 1237,
        1249, 1259, 1277, 1279, 1283, 1289, 1291, 1297, 1301, 1303,
        1307, 1319, 1321, 1327, 1361, 1367, 1373, 1381, 1399, 1409,
        1423, 1427, 1429, 1433, 1439, 1447, 1451, 1453, 1459, 1471,
        1481, 1483, 1487, 1489, 1493, 1499, 1511, 1523, 1531, 1543,
        1549, 1553, 1559, 1567, 1571, 1579, 1583, 1597, 1601, 1607,
        1609, 1613, 1619, 1621, 1627, 1637, 1657, 1663, 1667, 1669,
        1693, 1697, 1699, 1709, 1721, 1723, 1733, 1741, 1747, 1753,
        1759, 1777, 1783, 1787, 1789, 1801, 1811, 1823, 1831, 1847,
        1861, 1867, 1871, 1873, 1877, 1879, 1889, 1901, 1907, 1913,
        1931, 1933, 1949, 1951, 1973, 1979, 1987, 1993, 1997, 1999,
        2003, 2011, 2017, 2027, 2029, 2039, 2053, 2063, 2069, 2081,
        2083, 2087, 2089, 2099, 2111, 2113, 2129, 2131, 2137, 2141,
        2143, 2153, 2161, 2179, 2203, 2207, 2213, 2221, 2237, 2239,
        2243, 2251, 2267, 2269, 2273, 2281, 2287, 2293, 2297, 2309,
        2311, 2333, 2339, 2341, 2347, 2351, 2357, 2371, 2377, 2381,
        2383, 2389, 2393, 2399, 2411, 2417, 2423, 2437, 2441, 2447,
        2459, 2467, 2473, 2477, 2503, 2521, 2531, 2539, 2543, 2549,
        2551, 2557, 2579, 2591, 2593, 2609, 2617, 2621, 2633, 2647,
        2657, 2659, 2663, 2671, 2677, 2683, 2687, 2689, 2693, 2699,
        2707, 2711, 2713, 2719, 2729, 2731, 2741, 2749, 2753, 2767,
        2777, 2789, 2791, 2797, 2801, 2803, 2819, 2833, 2837, 2843,
        2851, 2857, 2861, 2879, 2887, 2897, 2903, 2909, 2917, 2927,
        2939, 2953, 2957, 2963, 2969, 2971, 2999, 3001, 3011, 3019,
        3023, 3037, 3041, 3049, 3061, 3067, 3079, 3083, 3089, 3109,
        3119, 3121, 3137, 3163, 3167, 3169, 3181, 3187, 3191, 3203,
        3209, 3217, 3221, 3229, 3251, 3253, 3257, 3259, 3271, 3299,
        3301, 3307, 3313, 3319, 3323, 3329, 3331, 3343, 3347, 3359,
        3361, 3371, 3373, 3389, 3391, 3407, 3413, 3433, 3449, 3457,
        3461, 3463, 3467, 3469, 3491, 3499, 3511, 3517, 3527, 3529,
        3533, 3539, 3541, 3547, 3557, 3559, 3571, 3581, 3583, 3593,
        3607, 3613, 3617, 3623, 3631, 3637, 3643, 3659, 3671, 3673,
        3677, 3691, 3697, 3701, 3709, 3719, 3727, 3733, 3739, 3761,
        3767, 3769, 3779, 3793, 3797, 3803, 3821, 3823, 3833, 3847,
        3851, 3853, 3863, 3877, 3881, 3889, 3907, 3911, 3917, 3919,
        3923, 3929, 3931, 3943, 3947, 3967, 3989, 4001, 4003, 4007,
        4013, 4019, 4021, 4027, 4049, 4051, 4057, 4073, 4079, 4091,
        4093, 4099, 4111, 4127, 4129, 4133, 4139, 4153, 4157, 4159,
        4177, 4201, 4211, 4217, 4219, 4229, 4231, 4241, 4243, 4253,
        4259, 4261, 4271, 4273, 4283, 4289, 4297, 4327, 4337, 4339,
        4349, 4357, 4363, 4373, 4391, 4397, 4409, 4421, 4423, 4441,
        4447, 4451, 4457, 4463, 4481, 4483, 4493, 4507, 4513, 4517,
        4519, 4523, 4547, 4549, 4561, 4567, 4583, 4591, 4597, 4603,
        4621, 4637, 4639, 4643, 4649, 4651, 4657, 4663, 4673, 4679,
        4691, 4703, 4721, 4723, 4729, 4733, 4751, 4759, 4783, 4787,
        4789, 4793, 4799, 4801, 4813, 4817, 4831, 4861, 4871, 4877,
        4889, 4903, 4909, 4919, 4931, 4933, 4937, 4943, 4951, 4957,
        4967, 4969, 4973, 4987, 4993, 4999
    };
    const size_t count = sizeof(primes) / sizeof(primes[0]);
    for (size_t i = 0; i < count; i++) {
        if (primes[i] >= n) return primes[i];
    }
    if ((n & 1) == 0) n++;
    for (;; n += 2) {
        bool is_prime = true;
        for (size_t d = 3; d * d <= n; d += 2) {
            if (n % d == 0) {
                is_prime = false;
                break;
            }
        }
        if (is_prime) return n;
    }
}

void _ZNSt4__n15mutexD1Ev(void *m)
{
    if (m) pthread_mutex_destroy((pthread_mutex_t *)m);
}

void _ZNSt4__n15mutex4lockEv(void *m)
{
    if (m) pthread_mutex_lock((pthread_mutex_t *)m);
}

void _ZNSt4__n15mutex6unlockEv(void *m)
{
    if (m) pthread_mutex_unlock((pthread_mutex_t *)m);
}

bool _ZNSt4__n15mutex8try_lockEv(void *m)
{
    return m ? (pthread_mutex_trylock((pthread_mutex_t *)m) == 0) : false;
}

// ── CRT startup symbols referenced by Kotlin/Native shared objects ──
//
// A KN binary packaged as a .so (e.g. libexample.so). Its dynamic symbol
// table still has undefined references to main and __libc_start_main
// even though nothing calls them. RTLD_NOW fails the whole dlopen
// unless some already-loaded library exports them. These weak
// definitions satisfy that lookup. A real main in another global
// object still wins.

__attribute__((weak))
int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    return 0;
}

__attribute__((weak))
int __libc_start_main(int (*main_fn)(int, char **, char **), int argc, char **argv)
{
    (void)main_fn;
    (void)argc;
    (void)argv;
    return 0;
}


// ── exit tracing ────────────────────────────────────────────────────
//
// HAP .so files import exit() from libc.so, which the ELF patch rewrites to
// libb.so, so every HAP-side exit() lands here.  Log the caller so unexpected
// process-wide exit() calls (which run every static destructor and leave
// mutexes marked destroyed) can be traced back to the library that issued
// them, then forward to bionic's exit.
#include <dlfcn.h>

void exit(int status)
{
    static void (*real_exit)(int) = NULL;
    void* caller = __builtin_return_address(0);
    Dl_info info;
    const char* fname = "?";
    if (caller != NULL && dladdr(caller, &info) != 0 && info.dli_fname != NULL) {
        fname = info.dli_fname;
    }
    __android_log_print(ANDROID_LOG_ERROR, "HOA-EXIT",
        "exit(%d) called from %p (%s)", status, caller, fname);
    if (real_exit == NULL) {
        real_exit = (void (*)(int))dlsym(RTLD_NEXT, "exit");
        if (real_exit == NULL) {
            syscall(94 /*SYS_exit_group*/, status + 128);
            __builtin_unreachable();
        }
    }
    real_exit(status);
}
