/*
 * cxa_probe.c -- C++ ABI (libc++abi) unifier for HAP .so files.
 *
 * Several HAP .so files statically link their own libc++abi (libmmkv.so
 * exports __cxa_throw, __cxa_allocate_exception, __gxx_personality_v0,
 * _Unwind_RaiseException, _ZSt9terminatev ...).  Because the HAP .so files
 * are loaded with RTLD_GLOBAL, undefined references in other HAP .so files
 * can bind to whichever static copy happened to be resolved first.  One
 * library's __cxa_throw can bind to a statically linked copy while another
 * binds to libcpp_n1_oh.so (the HAP's OHOS libc++_shared.so), so
 * Kotlin/Native exceptions cannot be caught and the process dies through
 * std::terminate.
 *
 * This module rebinds the C++ ABI slots of every HAP .so to libcpp_n1_oh.so
 * -- the isolated OHOS libc++_shared.so always loaded first -- so all HAP
 * .so files share one exception runtime.
 *
 * It also rebinds malloc/free/... slots to libb.so's wrappers so every
 * allocation/free goes through the same bridge (and misaligned frees are
 * logged with a caller trace before bionic aborts).
 */

#include <android/log.h>
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#define LOG_TAG "HOA-CXA"
#define CAXA_LOG(prio, fmt, ...) \
    __android_log_print((prio), LOG_TAG, fmt, ##__VA_ARGS__)

/* The single runtime every HAP .so must use for C++ exceptions. */
#define OHOS_LIBCXX_NAME "libcpp_n1_oh.so"
#define LIBB_NAME "libb.so"

static const char *kAbiSymbolNames[] = {
    "__cxa_throw",
    "__cxa_allocate_exception",
    "__cxa_free_exception",
    "__cxa_allocate_dependent_exception",
    "__cxa_free_dependent_exception",
    "__cxa_begin_catch",
    "__cxa_end_catch",
    "__cxa_rethrow",
    "__cxa_rethrow_primary_exception",
    "__cxa_get_exception_ptr",
    "__cxa_get_globals",
    "__cxa_get_globals_fast",
    "__cxa_current_exception_type",
    "__cxa_current_primary_exception",
    "__cxa_increment_exception_refcount",
    "__cxa_decrement_exception_refcount",
    "__cxa_uncaught_exception",
    "__cxa_uncaught_exceptions",
    "__cxa_guard_acquire",
    "__cxa_guard_release",
    "__cxa_guard_abort",
    "__cxa_pure_virtual",
    "__cxa_deleted_virtual",
    "__cxa_bad_cast",
    "__cxa_bad_typeid",
    "__cxa_throw_bad_array_new_length",
    "__cxa_demangle",
    "__gxx_personality_v0",
    "_Unwind_RaiseException",
    "_Unwind_Resume",
    "_Unwind_Resume_or_Rethrow",
    "_Unwind_ForcedUnwind",
    "_Unwind_DeleteException",
    "_Unwind_GetIP",
    "_Unwind_GetIPInfo",
    "_Unwind_GetGR",
    "_Unwind_SetGR",
    "_Unwind_SetIP",
    "_Unwind_GetRegionStart",
    "_Unwind_GetLanguageSpecificData",
    "_Unwind_GetDataRelBase",
    "_Unwind_GetTextRelBase",
    "_Unwind_FindEnclosingFunction",
    "_Unwind_Backtrace",
    "_ZSt9terminatev",
    "_ZSt13set_terminatePFvvE",
    /* C++ operator new/delete: bionic libc.so also exports weak versions
     * that free() directly, bypassing libb.so's TLS-aware free wrapper.
     * Rebind them to libcpp_n1_oh.so so they chain through libb.so. */
    "_Znwm",
    "_Znam",
    "_ZdlPv",
    "_ZdaPv",
    "_ZnwmRKSt9nothrow_t",
    "_ZnamRKSt9nothrow_t",
    "_ZdlPvRKSt9nothrow_t",
    "_ZdaPvRKSt9nothrow_t",
    "_ZnwmSt11align_val_t",
    "_ZnamSt11align_val_t",
    "_ZdlPvSt11align_val_t",
    "_ZdaPvSt11align_val_t",
    "_ZdlPvm",
    "_ZdaPvm",
    0
};

static const char *kAllocSymbolNames[] = {
    "malloc",
    "free",
    "calloc",
    "realloc",
    "posix_memalign",
    0
};

/* ── locate an already-loaded library by basename, then get its handle ── */

struct locate_ctx {
    const char *soname;
    char path[512];
    int found;
    uintptr_t base;
};

static int locate_cb(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    struct locate_ctx *c = (struct locate_ctx *)data;
    const char *name = info->dlpi_name;
    if (!name || !name[0])
        return 0;
    const char *slash = strrchr(name, '/');
    const char *base = slash ? slash + 1 : name;
    if (strcmp(base, c->soname) != 0)
        return 0;
    snprintf(c->path, sizeof(c->path), "%s", name);
    c->base = info->dlpi_addr;
    c->found = 1;
    return 1;
}

static void *find_handle(const char *soname, char *path_out, size_t path_sz)
{
    struct locate_ctx c;
    memset(&c, 0, sizeof(c));
    c.soname = soname;
    dl_iterate_phdr(locate_cb, &c);
    if (!c.found)
        return NULL;
    if (path_out && path_sz)
        snprintf(path_out, path_sz, "%s", c.path);
    return dlopen(c.path, RTLD_NOW | RTLD_NOLOAD);
}

static void *libcxx_handle;
static void *libb_handle;

static int ensure_runtimes(void)
{
    if (!libcxx_handle) {
        char path[512];
        libcxx_handle = find_handle(OHOS_LIBCXX_NAME, path, sizeof(path));
        if (!libcxx_handle) {
            CAXA_LOG(ANDROID_LOG_ERROR,
                     "cannot locate %s (dlopen NOLOAD failed: %s)",
                     OHOS_LIBCXX_NAME, dlerror() ? dlerror() : "?");
            return 0;
        }
    }
    if (!libb_handle) {
        char path[512];
        libb_handle = find_handle(LIBB_NAME, path, sizeof(path));
        if (!libb_handle)
            CAXA_LOG(ANDROID_LOG_WARN, "cannot locate %s", LIBB_NAME);
    }
    return 1;
}

static void describe(const void *pc, char *buf, size_t n)
{
    Dl_info dli;
    if (!pc || !dladdr(pc, &dli) || !dli.dli_fname) {
        snprintf(buf, n, "<unresolved>");
        return;
    }
    const char *base = strrchr(dli.dli_fname, '/');
    base = base ? base + 1 : dli.dli_fname;
    snprintf(buf, n, "%s+0x%lx", base,
             (unsigned long)((uintptr_t)pc - (uintptr_t)dli.dli_fbase));
}

struct patch_ctx {
    const char *so_basename;
    int patched;
    int already_ok;
    int show_left;
};

static void patch_slot(struct patch_ctx *c, uintptr_t addr, void *want,
                       const char *sym, const void *existing)
{
    if (existing == want) {
        c->already_ok++;
        return;
    }
    long pg_sz = sysconf(_SC_PAGESIZE);
    uintptr_t pg = addr & ~(uintptr_t)(pg_sz - 1);
    if (mprotect((void *)pg, (size_t)pg_sz, PROT_READ | PROT_WRITE) != 0)
        return;
    char before[128], after[128];
    describe(existing, before, sizeof(before));
    describe(want, after, sizeof(after));
    *(void **)addr = want;
    c->patched++;
    if (c->show_left > 0) {
        c->show_left--;
        CAXA_LOG(ANDROID_LOG_INFO, "cxx-abi %s %-28s %s -> %s",
                 c->so_basename, sym, before, after);
    }
}

static void *lookup_abi(const char *sym)
{
    return libcxx_handle ? dlsym(libcxx_handle, sym) : NULL;
}

/* True for mangled OHOS libc++ (std::__n1, old ABI) symbols. */
static int is_std_n1_symbol(const char *sym)
{
    return sym && strstr(sym, "St4__n1") != NULL;
}

static void *lookup_alloc(const char *sym)
{
    return libb_handle ? dlsym(libb_handle, sym) : NULL;
}

static int patch_one(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    struct patch_ctx *c = (struct patch_ctx *)data;

    const char *name = info->dlpi_name;
    if (!name || !name[0])
        return 0;
    const char *slash = strrchr(name, '/');
    const char *basename = slash ? slash + 1 : name;
    if (strcmp(basename, c->so_basename) != 0)
        return 0;

    uintptr_t base = info->dlpi_addr;
    const Elf64_Phdr *phdr = info->dlpi_phdr;
    const Elf64_Dyn *dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn *)(base + phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn)
        return 1;

    const Elf64_Sym *dynsym = NULL;
    const char *dynstr = NULL;
    const Elf64_Rela *jmprel = NULL;
    size_t jmprel_sz = 0;
    const Elf64_Rela *rela = NULL;
    size_t rela_sz = 0;
    for (const Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        switch (d->d_tag) {
        case DT_SYMTAB:   dynsym    = (const Elf64_Sym  *)(base + d->d_un.d_ptr); break;
        case DT_STRTAB:   dynstr    = (const char       *)(base + d->d_un.d_ptr); break;
        case DT_JMPREL:   jmprel    = (const Elf64_Rela *)(base + d->d_un.d_ptr); break;
        case DT_PLTRELSZ: jmprel_sz = d->d_un.d_val;                              break;
        case DT_RELA:     rela      = (const Elf64_Rela *)(base + d->d_un.d_ptr); break;
        case DT_RELASZ:   rela_sz   = d->d_un.d_val;                                break;
        }
    }
    if (!dynsym || !dynstr)
        return 1;

    for (int pass = 0; pass < 2; pass++) {
        const Elf64_Rela *rel = pass == 0 ? jmprel : rela;
        size_t rel_sz = pass == 0 ? jmprel_sz : rela_sz;
        if (!rel || !rel_sz)
            continue;
        size_t n = rel_sz / sizeof(Elf64_Rela);
        for (size_t i = 0; i < n; i++) {
            uint32_t type = ELF64_R_TYPE(rel[i].r_info);
            if (pass == 1 && type != R_AARCH64_GLOB_DAT && type != R_AARCH64_ABS64)
                continue;
            const char *sym = dynstr + dynsym[ELF64_R_SYM(rel[i].r_info)].st_name;
            void *want = NULL;
            for (int k = 0; kAbiSymbolNames[k]; k++) {
                if (strcmp(sym, kAbiSymbolNames[k]) == 0) {
                    want = lookup_abi(sym);
                    break;
                }
            }
            if (!want) {
                for (int k = 0; kAllocSymbolNames[k]; k++) {
                    if (strcmp(sym, kAllocSymbolNames[k]) == 0) {
                        want = lookup_alloc(sym);
                        break;
                    }
                }
            }
            /* Fallback: any other OHOS std::__n1 / std::__ndk1 symbol the
             * loader left zero (an inline weak function that the executable's
             * dynamic linker didn't see, e.g. basic_string::insert in
             * libimageknifepro.so: its PLT slot stayed 0 and the `bl` landed at
             * pc=0).  Resolve it from libcpp_n1_oh.so, which exports the whole
             * OHOS libc++ surface. */
            if (!want && is_std_n1_symbol(sym)) {
                want = lookup_abi(sym);
            }
            if (!want)
                continue;
            uintptr_t slot = base + rel[i].r_offset;
            patch_slot(c, slot, want, sym, *(void **)slot);
        }
    }
    return 1;
}

/*
 * Rebind C++ ABI and allocator slots of one HAP .so.
 * Returns the total number of matching slots (patched + already-ok).
 */
int hoa_cxa_probe_install(const char *so_basename)
{
    if (!so_basename)
        return 0;
    if (!ensure_runtimes())
        return 0;
    if (strcmp(so_basename, LIBB_NAME) == 0)
        return 0;

    struct patch_ctx ctx;
    memset(&ctx, 0, sizeof(ctx));
    ctx.so_basename = so_basename;
    ctx.show_left = 4;
    dl_iterate_phdr(patch_one, &ctx);
    {
        struct locate_ctx lc;
        memset(&lc, 0, sizeof(lc));
        lc.soname = so_basename;
        dl_iterate_phdr(locate_cb, &lc);
        CAXA_LOG(ANDROID_LOG_INFO, "cxx-abi %s: rebound=%d already-ok=%d base=%p",
                 so_basename, ctx.patched, ctx.already_ok,
                 lc.found ? (void *)lc.base : NULL);
    }
    return ctx.patched + ctx.already_ok;
}
