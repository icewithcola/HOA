/*
 * hoa_hook.c -- Runtime inline-hook engine for HAP .so probes.
 *
 * Why
 * ---
 * When a HAP misbehaves inside its own native code (e.g. a Kuikly composable
 * passing a negative Dp into padding()), we cannot modify the HAP package and
 * we cannot rebuild the HAP's .so.  What we *can* do is patch code in memory
 * after the .so is loaded, from libb.so which is already resident in the same
 * process.
 *
 * How
 * ---
 * The target function's first 4 instructions (16 bytes) are copied into a
 * per-hook "relocated prologue" blob, then the original entry is overwritten
 * with a single `b <trampoline>` branch.  The trampoline:
 *
 *   1. saves x0-x7, q0-q7, x29/x30 on the stack (208 bytes, 16-byte aligned)
 *   2. calls hoa_hook_logger(ctx, saved_regs)
 *   3. restores everything
 *   4. branches to the relocated prologue, which replays the 4 stolen
 *      instructions and then jumps to (target + 16)
 *
 * The trampoline is assembled into a position-independent template. Each
 * hook gets a copy with its own context, logger and resume address literals.
 *
 * Scope
 * -----
 * Only for functions whose first 16 bytes contain no PC-relative
 * instructions (adrp/adr/ldr-literal/b/b.cond/cbz/tbz/bl).  If they do, the
 * 4 copied instructions would refer to the wrong place after relocation, so
 * the hook is refused with a diagnostic.  This is enough for typical
 * composable entry points (stp/sub/mov prologues).
 */

#include <android/log.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#define HOOK_LOG_TAG "HOA-HOOK"
#define HOOK_LOG(prio, fmt, ...) \
    __android_log_print((prio), HOOK_LOG_TAG, fmt, ##__VA_ARGS__)

/*
 * Control file: lines of "so_basename sym_name" pairs to hook.  One pair per
 * line; '#' starts a comment.  Path comes from HOA_HOOK_FILE (env) or defaults
 * to /data/user/0/app.hackeris.hoa/files/hoa_hooks.txt.  The file is re-read
 * on every install pass, so changing it needs a HAP restart, not a reinstall.
 */
#define HOOK_DEFAULT_FILE "/data/user/0/app.hackeris.hoa/files/hoa_hooks.txt"

/*
 * Copy this template to executable memory for each hook. The assembler
 * resolves the PC-relative loads to local labels, so they remain valid
 * after copying the entire template.
 */
extern const unsigned char hoa_tramp_start[] __attribute__((visibility("hidden")));
extern const unsigned char hoa_tramp_literals[] __attribute__((visibility("hidden")));
extern const unsigned char hoa_tramp_end[] __attribute__((visibility("hidden")));

/* One live hook. */
struct hoa_hook {
    char so_name[64];
    char sym_name[512];
    uintptr_t target;      /* patched function entry (absolute)        */
    uint32_t stolen[4];    /* original first 4 instructions             */
    uint32_t *tramp;       /* our emitted trampoline (RWX page)         */
    uint32_t *reloc;       /* 4 stolen insns + branch to target+16      */
    int active;
    struct hoa_hook *next;
};

static struct hoa_hook *g_hooks;
static pthread_mutex_t g_hook_mu = PTHREAD_MUTEX_INITIALIZER;

/* ── instruction helpers ─────────────────────────────────────────────── */

/* Assemble representative encodings with zero operands for the decoder,
 * plus the two instructions used by the absolute branch stub. */
extern __attribute__((visibility("hidden"))) const uint32_t
    hoa_opcode_adr, hoa_opcode_ldr, hoa_opcode_b,
    hoa_opcode_b_cond, hoa_opcode_cbz, hoa_opcode_tbz;
extern const uint32_t hoa_absolute_branch[2] __attribute__((visibility("hidden")));

static int insn_is_pc_relative(uint32_t w)
{
    /* Match A64 instruction classes, masking out their operand bits. */
    return (w & 0x1f000000u) == hoa_opcode_adr ||    /* ADR, ADRP */
           (w & 0x3b000000u) == hoa_opcode_ldr ||    /* LDR/LDRSW/PRFM literal */
           (w & 0x7c000000u) == hoa_opcode_b ||      /* B, BL */
           (w & 0xff000000u) == hoa_opcode_b_cond || /* B.cond, BC.cond */
           (w & 0x7e000000u) == hoa_opcode_cbz ||    /* CBZ, CBNZ */
           (w & 0x7e000000u) == hoa_opcode_tbz;      /* TBZ, TBNZ */
}

/* Absolute branch from `from` to `to` as `b` if in range, else 4 insns. */
static int emit_branch_or_stub(uint32_t *dst, uintptr_t dst_addr,
                               uintptr_t to, int *words_used)
{
    int64_t delta = (int64_t)to - (int64_t)dst_addr;
    if ((delta & 3) == 0 && delta >= -(1 << 27) && delta < (1 << 27)) {
        dst[0] = hoa_opcode_b | (uint32_t)((delta >> 2) & 0x03ffffffu);
        *words_used = 1;
        return 0;
    }
    /* ldr x16, #8 ; br x16 ; .quad to */
    memcpy(dst, hoa_absolute_branch, sizeof(hoa_absolute_branch));
    memcpy(&dst[2], &to, sizeof(to));
    *words_used = 4;
    return 0;
}

/* ── logger callback (called from the trampoline!) ───────────────────── */
/*
 * Runs on the hooked thread's own stack with the caller's x0-x7 and
 * q0-q7 saved in `regs`.  Keep it small, allocation-free and async-signal
 * safe enough: a single __android_log_print.
 */
/* Safe read of remote (own-process) memory without risking a fault. */
#include <sys/uio.h>

static int safe_read(uintptr_t addr, void *buf, size_t n)
{
    if (addr < 0x10000)
        return 0;
    struct iovec local = { .iov_base = buf, .iov_len = n };
    struct iovec remote = { .iov_base = (void *)addr, .iov_len = n };
    ssize_t r = process_vm_readv(getpid(), &local, 1, &remote, 1, 0);
    return r == (ssize_t)n;
}

/*
 * Dump the first words of a Kotlin object (x0/x1 often point at one) and,
 * if its header points at another object (typeinfo / vtable), dump that too.
 * Everything goes through safe_read, so bad pointers just print nothing.
 */
/*
 * Kotlin/Native String layout (new MM, aarch64), verified against
 * Kotlin_String_getStringLength (ldr w0,[x0,#8]) and Kotlin_String_get
 * (ldrh w0,[x0+0x10+idx*2]):
 *   +0x00 typeinfo, +0x08 length (int32), +0x0c flags/pad,
 *   +0x10 chars inline, UTF-16LE.
 */
static void log_kotlin_string(const char *tag, uintptr_t p)
{
    uint32_t len = 0;
    if (!safe_read(p + 8, &len, sizeof(len)))
        return;
    if (len == 0 || len > 96)
        return;
    unsigned char raw[96 * 2];
    size_t n = (size_t)len * 2;
    if (!safe_read(p + 0x10, raw, n))
        return;
    char out[200];
    size_t o = 0;
    for (size_t i = 0; i < len && o + 4 < sizeof(out); i++) {
        uint16_t c = (uint16_t)(raw[2 * i] | (raw[2 * i + 1] << 8));
        if (c < 0x20 || c > 0x7e) {
            out[o++] = '\\';
            out[o++] = '?';
            continue;
        }
        out[o++] = (char)c;
    }
    out[o] = 0;
    HOOK_LOG(ANDROID_LOG_INFO, "  %s str(len=%u)=\"%s\"", tag, len, out);
}

static void log_object(const char *tag, uintptr_t p)
{
    if (p < 0x10000)
        return;
    uintptr_t w[8] = {0};
    if (!safe_read(p, w, sizeof(w)))
        return;
    HOOK_LOG(ANDROID_LOG_INFO,
             "  %s obj=%p: %016lx %016lx %016lx %016lx | %016lx %016lx %016lx %016lx",
             tag, (void *)p, (unsigned long)w[0], (unsigned long)w[1],
             (unsigned long)w[2], (unsigned long)w[3],
             (unsigned long)w[4], (unsigned long)w[5],
             (unsigned long)w[6], (unsigned long)w[7]);
    log_kotlin_string(tag, p);
}

__attribute__((used))
void hoa_hook_logger(struct hoa_hook *h, uintptr_t *regs)
{
    if (!h)
        return;

    /* AAPCS: float args s0..s3 live in the LOW 32 bits of v0..v3, i.e.
     * at q0[0], q1[0], q2[0], q3[0] -- NOT q0[0], q0[1], q1[0], ...
     * regs layout: x0..x7 at bytes 0..63, q0..q7 at bytes 64..191 (16B each). */
    float fv[4];
    memcpy(&fv[0], (const char *)regs + 64, 4);
    memcpy(&fv[1], (const char *)regs + 80, 4);   /* v1 low32 = s1 */
    memcpy(&fv[2], (const char *)regs + 96, 4);   /* v2 low32 = s2 */
    memcpy(&fv[3], (const char *)regs + 112, 4);  /* v3 low32 = s3 */
    HOOK_LOG(ANDROID_LOG_INFO,
             "HOOK %s %s x0=%p x1=%p x2=%p x3=%p x4=%p x5=%p "
             "x6=%p x7=%p | s0=%.4f(0x%08x) s1=%.4f(0x%08x) "
             "s2=%.4f(0x%08x) s3=%.4f(0x%08x)",
             h->so_name, h->sym_name,
             (void *)regs[0], (void *)regs[1], (void *)regs[2], (void *)regs[3],
             (void *)regs[4], (void *)regs[5], (void *)regs[6], (void *)regs[7],
             fv[0], ((const uint32_t *)&fv[0])[0],
             fv[1], ((const uint32_t *)&fv[1])[0],
             fv[2], ((const uint32_t *)&fv[2])[0],
             fv[3], ((const uint32_t *)&fv[3])[0]);
    log_object("x0", (uintptr_t)regs[0]);
    log_object("x1", (uintptr_t)regs[1]);
    log_object("x2", (uintptr_t)regs[2]);
    /* The trampoline stores x29/x30 at sp+192/sp+200. */
    uintptr_t *pair = (uintptr_t *)((char *)regs + 192);
    HOOK_LOG(ANDROID_LOG_INFO, "  fp=%p lr=%p sp=%p",
             (void *)pair[0], (void *)pair[1], (void *)regs);
}

/* ── hook installation ───────────────────────────────────────────────── */

struct hoa_locate_ctx {
    const char *name;
    char path[512];
    uintptr_t base;
    int ok;
};

static int hoa_hook_locate_cb(struct dl_phdr_info *info, size_t sz, void *data)
{
    (void)sz;
    struct hoa_locate_ctx *lc = (struct hoa_locate_ctx *)data;
    const char *n = info->dlpi_name;
    if (!n || !n[0])
        return 0;
    const char *slash = strrchr(n, '/');
    const char *base = slash ? slash + 1 : n;
    if (strcmp(base, lc->name) != 0)
        return 0;
    snprintf(lc->path, sizeof(lc->path), "%s", n);
    lc->base = info->dlpi_addr;
    lc->ok = 1;
    return 1;
}

/*
 * Resolve a symbol in the .so's *static* symbol table (.symtab).  Kotlin/Native
 * kfun:* symbols are local (`t`) and never exported to .dynsym, so dlsym()
 * cannot see them; only the on-disk ELF has them.
 */
static uintptr_t find_symbol_in_so(const char *so_basename, const char *sym)
{
    struct hoa_locate_ctx lc;
    memset(&lc, 0, sizeof(lc));
    lc.name = so_basename;
    dl_iterate_phdr(hoa_hook_locate_cb, &lc);
    if (!lc.ok)
        return 0;

    FILE *fp = fopen(lc.path, "rb");
    if (!fp)
        return 0;

    Elf64_Ehdr eh;
    if (fread(&eh, sizeof(eh), 1, fp) != 1 ||
        memcmp(eh.e_ident, ELFMAG, SELFMAG) != 0 ||
        eh.e_ident[EI_CLASS] != ELFCLASS64) {
        fclose(fp);
        return 0;
    }

    Elf64_Shdr *shdrs = calloc(eh.e_shnum ? eh.e_shnum : 1, sizeof(Elf64_Shdr));
    if (!shdrs) { fclose(fp); return 0; }
    if (fseek(fp, (long)eh.e_shoff, SEEK_SET) != 0 ||
        fread(shdrs, sizeof(Elf64_Shdr), eh.e_shnum, fp) != eh.e_shnum) {
        free(shdrs); fclose(fp); return 0;
    }

    const Elf64_Shdr *symtab = NULL, *strtab = NULL;
    if (eh.e_shstrndx < eh.e_shnum) {
        const Elf64_Shdr *shstr = &shdrs[eh.e_shstrndx];
        char *names = malloc(shstr->sh_size);
        if (names) {
            if (fseek(fp, (long)shstr->sh_offset, SEEK_SET) == 0 &&
                fread(names, 1, shstr->sh_size, fp) == shstr->sh_size) {
                for (int i = 0; i < eh.e_shnum; i++) {
                    const char *nm = names + shdrs[i].sh_name;
                    if (shdrs[i].sh_type == SHT_SYMTAB && strcmp(nm, ".symtab") == 0)
                        symtab = &shdrs[i];
                    else if (shdrs[i].sh_type == SHT_STRTAB && strcmp(nm, ".strtab") == 0)
                        strtab = &shdrs[i];
                }
                /* Fall back to the dynamic symbol table when .symtab was
                 * stripped (e.g. libarkui_android.so).  This lets hooks target
                 * exported NAPI entry points such as napi_throw_error. */
                if (!symtab) {
                    for (int i = 0; i < eh.e_shnum; i++) {
                        const char *nm = names + shdrs[i].sh_name;
                        if (shdrs[i].sh_type == SHT_DYNSYM && strcmp(nm, ".dynsym") == 0)
                            symtab = &shdrs[i];
                        else if (shdrs[i].sh_type == SHT_STRTAB && strcmp(nm, ".dynstr") == 0)
                            strtab = &shdrs[i];
                    }
                }
            }
            free(names);
        }
    }
    if (!symtab || !strtab) {
        free(shdrs); fclose(fp); return 0;
    }

    size_t n = symtab->sh_size / symtab->sh_entsize;
    Elf64_Sym *syms = malloc(symtab->sh_size);
    char *strs = malloc(strtab->sh_size);
    if (!syms || !strs) {
        free(syms); free(strs); free(shdrs); fclose(fp); return 0;
    }
    if (fseek(fp, (long)symtab->sh_offset, SEEK_SET) != 0 ||
        fread(syms, symtab->sh_entsize, n, fp) != n ||
        fseek(fp, (long)strtab->sh_offset, SEEK_SET) != 0 ||
        fread(strs, 1, strtab->sh_size, fp) != strtab->sh_size) {
        free(syms); free(strs); free(shdrs); fclose(fp); return 0;
    }

    uintptr_t result = 0;
    for (size_t i = 0; i < n; i++) {
        if (syms[i].st_shndx == SHN_UNDEF)
            continue;
        if (syms[i].st_name >= strtab->sh_size)
            continue;
        if (strcmp(strs + syms[i].st_name, sym) == 0) {
            result = lc.base + syms[i].st_value;
            break;
        }
    }

    free(syms); free(strs); free(shdrs); fclose(fp);
    return result;
}

/* Allocate a RWX page for the trampoline + relocated prologue. */
static void *hook_alloc_exec(size_t bytes)
{
    void *p = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC,
                   MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED)
        return NULL;
    memset(p, 0, 4096);
    (void)bytes;
    return p;
}

static int hook_write_code(uintptr_t addr, const void *src, size_t n)
{
    long pg = sysconf(_SC_PAGESIZE);
    uintptr_t lo = addr & ~(uintptr_t)(pg - 1);
    uintptr_t hi = (addr + n + pg - 1) & ~(uintptr_t)(pg - 1);
    if (mprotect((void *)lo, hi - lo, PROT_READ | PROT_WRITE | PROT_EXEC) != 0) {
        HOOK_LOG(ANDROID_LOG_ERROR, "mprotect RWX %p..%p failed: %s",
                 (void *)lo, (void *)hi, strerror(errno));
        return -1;
    }
    memcpy((void *)addr, src, n);
    __builtin___clear_cache((char *)addr, (char *)(addr + n));
    return 0;
}

/*
 * Install a hook on `sym` inside `so_basename`.  Returns 0 on success.
 * `*out` receives the hook record (may be NULL on failure).
 */
int hoa_hook_install(const char *so_basename, const char *sym,
                     struct hoa_hook **out)
{
    if (out) *out = NULL;
    if (!so_basename || !sym)
        return -1;

    pthread_mutex_lock(&g_hook_mu);
    for (struct hoa_hook *h = g_hooks; h; h = h->next) {
        if (h->active && strcmp(h->so_name, so_basename) == 0 &&
            strcmp(h->sym_name, sym) == 0) {
            pthread_mutex_unlock(&g_hook_mu);
            if (out) *out = h;
            return 0;
        }
    }
    pthread_mutex_unlock(&g_hook_mu);

    uintptr_t target = find_symbol_in_so(so_basename, sym);
    if (!target) {
        HOOK_LOG(ANDROID_LOG_WARN, "hook %s %s: symbol not found",
                 so_basename, sym);
        return -1;
    }
    if (target & 3) {
        HOOK_LOG(ANDROID_LOG_WARN, "hook %s %s: unaligned target %p",
                 so_basename, sym, (void *)target);
        return -1;
    }

    uint32_t stolen[4];
    memcpy(stolen, (const void *)target, sizeof(stolen));
    for (int i = 0; i < 4; i++) {
        if (insn_is_pc_relative(stolen[i])) {
            HOOK_LOG(ANDROID_LOG_WARN,
                     "hook %s %s: first 16 bytes contain PC-relative insn "
                     "#%d (0x%08x); refusing",
                     so_basename, sym, i, stolen[i]);
            return -1;
        }
    }

    uint32_t *code = (uint32_t *)hook_alloc_exec(4096);
    if (!code) {
        HOOK_LOG(ANDROID_LOG_ERROR, "hook %s %s: no executable memory",
                 so_basename, sym);
        return -1;
    }

    /* trampoline copy at +0 */
    uint32_t *tramp = code;
    size_t tramp_bytes = (uintptr_t)hoa_tramp_end - (uintptr_t)hoa_tramp_start;
    memcpy(tramp, hoa_tramp_start, tramp_bytes);

    /* relocated prologue immediately after the trampoline (16 bytes),
     * then a branch back to target+16. */
    uint32_t *reloc = (uint32_t *)((char *)tramp + tramp_bytes);
    memcpy(reloc, stolen, sizeof(stolen));
    int used = 0;
    emit_branch_or_stub(reloc + 4,
                        (uintptr_t)reloc + 4 * sizeof(uint32_t),
                        target + 16, &used);

    struct hoa_hook *h = calloc(1, sizeof(*h));
    if (!h)
        return -1;
    snprintf(h->so_name, sizeof(h->so_name), "%s", so_basename);
    snprintf(h->sym_name, sizeof(h->sym_name), "%s", sym);
    h->target = target;
    memcpy(h->stolen, stolen, sizeof(stolen));
    h->tramp = tramp;
    h->reloc = reloc;

    /* Fill the pointer literals in the same order as the template. */
    const uintptr_t literals[] = {
        (uintptr_t)h, (uintptr_t)&hoa_hook_logger, (uintptr_t)reloc,
    };
    size_t literal_offset = (uintptr_t)hoa_tramp_literals - (uintptr_t)hoa_tramp_start;
    memcpy((char *)tramp + literal_offset, literals, sizeof(literals));

    /* patch the entry: b trampoline (always in range within 128MB? use stub) */
    uint32_t patch[4];
    memset(patch, 0, sizeof(patch));
    int pused = 0;
    emit_branch_or_stub(patch, target, (uintptr_t)tramp, &pused);

    if (hook_write_code(target, patch, 16) != 0) {
        HOOK_LOG(ANDROID_LOG_ERROR, "hook %s %s: entry patch failed",
                 so_basename, sym);
        free(h);
        return -1;
    }

    h->active = 1;
    if (out) *out = h;
    pthread_mutex_lock(&g_hook_mu);
    h->next = g_hooks;
    g_hooks = h;
    pthread_mutex_unlock(&g_hook_mu);

    HOOK_LOG(ANDROID_LOG_INFO, "HOOK installed: %s %s @ %p (tramp=%p)",
             so_basename, sym, (void *)target, (void *)tramp);
    return 0;
}

/* ── control file ────────────────────────────────────────────────────── */

static const char *hook_file_path(void)
{
    const char *p = getenv("HOA_HOOK_FILE");
    return (p && p[0]) ? p : HOOK_DEFAULT_FILE;
}

/*
 * Read the hook control file and install any listed (so, symbol) pairs.
 * Called from patchGot() for the .so that just loaded (so_basename filters
 * which lines apply).  Returns the number of lines matched.
 */
int hoa_hook_apply_for(const char *so_basename)
{
    if (!so_basename)
        return 0;
    const char *path = hook_file_path();
    FILE *fp = fopen(path, "r");
    if (!fp)
        return 0;

    int matched = 0;
    char line[1024];
    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '#' || *p == '\n' || *p == '\0')
            continue;
        char so[64], sym[512];
        if (sscanf(p, "%63s %511s", so, sym) != 2)
            continue;
        if (strcmp(so, so_basename) != 0)
            continue;
        if (hoa_hook_install(so, sym, NULL) == 0)
            matched++;
    }
    fclose(fp);
    return matched;
}
