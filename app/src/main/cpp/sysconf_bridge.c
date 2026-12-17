/*
 * sysconf_bridge.c -- OHOS musl <-> Android bionic sysconf() ABI bridge.
 *
 * OHOS musl and Android bionic disagree on _SC_* numbering.  In particular
 * OHOS musl's _SC_PAGESIZE is 30 while bionic's is 39 (0x27); asking bionic
 * for 30 yields a different (or invalid) value.  Kotlin/Native's GC calls
 * sysconf(30) to size its page-aligned madvise(MADV_DONTNEED) calls; with a
 * bogus answer it releases only a prefix of a page, the kernel rounds that
 * up to a whole page and zeroes live objects, and GC sweep then dereferences
 * a NULL typeinfo.
 *
 * Provide a musl-compatible sysconf for HAP .so files (libb.so is what they
 * resolve libc symbols against) that maps the OHOS numbers we care about and
 * otherwise forwards to bionic.
 */
#include <errno.h>
#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <dlfcn.h>

/* OHOS musl values from arkui-x/third_party/musl/include/unistd.h */
#define HOA_MUSL_SC_PAGESIZE 30

static long (*bionic_sysconf)(int);

static void sysconf_bridge_init(void)
{
    if (!bionic_sysconf)
        bionic_sysconf = (long (*)(int))dlsym(RTLD_NEXT, "sysconf");
}

long sysconf(int name)
{
    sysconf_bridge_init();
    if (name == HOA_MUSL_SC_PAGESIZE)
        return 4096;
    if (bionic_sysconf)
        return bionic_sysconf(name);
    errno = EINVAL;
    return -1;
}
