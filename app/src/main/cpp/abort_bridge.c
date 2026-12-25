/*
 * abort_bridge.c -- Crash diagnostics bridge for libb.so.
 *
 * 1. Exports set_fatal_message(const char *) -> ANDROID_LOG_FATAL +
 *    android_set_abort_message() so debuggerd records "Abort message:".
 * 2. Redirects guest stdout/stderr (fds 1 & 2) through pipes to logcat
 *    and flushes musl's stdout/stderr + pipe buffers on abort().
 * 3. Performs a best-effort aarch64 backtrace (FP chain + bounded stack
 *    scan for musl-linked .so frames) on abort().
 */

#include <android/log.h>
#include <android/set_abort_message.h>
#include <dlfcn.h>
#include <elf.h>
#include <errno.h>
#include <fcntl.h>
#include <link.h>
#include <poll.h>
#include <pthread.h>
#include <sched.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

#define LOG_TAG_FATAL  "HOA-FATAL"
#define LOG_TAG_STDOUT "HOA-STDOUT"
#define LOG_TAG_STDERR "HOA-STDERR"
#define LOG_TAG_BT     "HOA-BT"

/* ── Bionic symbol pointers ──────────────────────────────────────────── */

static void (*bionic_abort)(void);
static int (*bionic_pthread_create)(pthread_t *, const pthread_attr_t *,
                                    void *(*)(void *), void *);
static int (*bionic_pthread_detach)(pthread_t);
static pthread_t (*bionic_pthread_self)(void);
static int (*bionic_pthread_getattr_np)(pthread_t, pthread_attr_t *);
static int (*bionic_pthread_attr_getstack)(const pthread_attr_t *,
                                           void **, size_t *);
static int (*bionic_pthread_attr_destroy)(pthread_attr_t *);

static void *resolve_bionic_sym(const char *name)
{
    void *sym = dlsym(RTLD_NEXT, name);
    if (!sym) {
        void *libc = dlopen("libc.so", RTLD_NOW | RTLD_NOLOAD);
        if (libc)
            sym = dlsym(libc, name);
    }
    return sym;
}

/* ── 1. set_fatal_message ────────────────────────────────────────────── */

static volatile int fatal_msg_set = 0;

void set_fatal_message(const char *msg)
{
    if (!msg) {
        android_set_abort_message(NULL);
        __atomic_store_n(&fatal_msg_set, 0, __ATOMIC_RELEASE);
        return;
    }
    __atomic_store_n(&fatal_msg_set, 1, __ATOMIC_RELEASE);
    __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL, "%s", msg);
    android_set_abort_message(msg);
}

/* ── 2. Guest stdout/stderr capture & flush ──────────────────────────── */

struct stream_buf {
    int fd;
    int prio;
    const char *tag;
    char buf[1024];
    size_t len;
};

static struct stream_buf out_stream = { -1, ANDROID_LOG_INFO,  LOG_TAG_STDOUT, {0}, 0 };
static struct stream_buf err_stream = { -1, ANDROID_LOG_ERROR, LOG_TAG_STDERR, {0}, 0 };
static char last_stderr_line[512];
static volatile int stdio_lock = 0;

static void lock_stdio(void)
{
    while (__atomic_exchange_n(&stdio_lock, 1, __ATOMIC_ACQUIRE))
        sched_yield();
}

static int trylock_stdio_bounded(void)
{
    for (int i = 0; i < 10000; i++) {
        if (!__atomic_exchange_n(&stdio_lock, 1, __ATOMIC_ACQUIRE))
            return 1;
        sched_yield();
    }
    return 0;
}

static void unlock_stdio(void)
{
    __atomic_store_n(&stdio_lock, 0, __ATOMIC_RELEASE);
}

static void emit_line(struct stream_buf *s)
{
    if (s->len == 0)
        return;
    s->buf[s->len] = '\0';
    if (s == &err_stream) {
        size_t n = s->len < sizeof(last_stderr_line) - 1
                       ? s->len
                       : sizeof(last_stderr_line) - 1;
        memcpy(last_stderr_line, s->buf, n);
        last_stderr_line[n] = '\0';
    }
    __android_log_write(s->prio, s->tag, s->buf);
    s->len = 0;
}

static void drain_stream(struct stream_buf *s, int flush_partial)
{
    if (s->fd < 0)
        return;

    char tmp[512];
    for (;;) {
        ssize_t n = read(s->fd, tmp, sizeof(tmp));
        if (n <= 0) {
            if (n < 0 && errno == EINTR)
                continue;
            break;
        }
        for (ssize_t i = 0; i < n; i++) {
            char c = tmp[i];
            if (c == '\n') {
                emit_line(s);
            } else if (c != '\r') {
                s->buf[s->len++] = c;
                if (s->len >= sizeof(s->buf) - 1)
                    emit_line(s);
            }
        }
    }

    if (flush_partial && s->len > 0)
        emit_line(s);
}

static void *stdio_log_thread(void *arg)
{
    (void)arg;
    struct pollfd pfds[2];
    pfds[0].fd = err_stream.fd;
    pfds[0].events = POLLIN;
    pfds[1].fd = out_stream.fd;
    pfds[1].events = POLLIN;

    for (;;) {
        int rc = poll(pfds, 2, -1);
        if (rc < 0) {
            if (errno == EINTR)
                continue;
            break;
        }
        lock_stdio();
        if (pfds[0].revents & (POLLIN | POLLHUP))
            drain_stream(&err_stream, 0);
        if (pfds[1].revents & (POLLIN | POLLHUP))
            drain_stream(&out_stream, 0);
        unlock_stdio();

        if ((pfds[0].revents & POLLNVAL) && (pfds[1].revents & POLLNVAL))
            break;
    }
    return NULL;
}

static int setup_pipe_redirect(int target_fd, struct stream_buf *s)
{
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0)
        return -1;

    int flags = fcntl(p[0], F_GETFL, 0);
    if (flags >= 0)
        fcntl(p[0], F_SETFL, flags | O_NONBLOCK);

    if (dup2(p[1], target_fd) < 0) {
        close(p[0]);
        close(p[1]);
        return -1;
    }
    close(p[1]);
    s->fd = p[0];
    return 0;
}

/* ── 3. Best-effort backtrace for musl-linked .so ────────────────────── */

struct pc_match {
    uintptr_t pc;
    const char *soname;
    uintptr_t rel_pc;
    int is_musl;
    int found;
};

static int so_depends_on_libb(const struct dl_phdr_info *info)
{
    uintptr_t base = info->dlpi_addr;
    const Elf64_Dyn *dyn = NULL;
    for (int i = 0; i < info->dlpi_phnum; i++) {
        if (info->dlpi_phdr[i].p_type == PT_DYNAMIC) {
            dyn = (const Elf64_Dyn *)(base + info->dlpi_phdr[i].p_vaddr);
            break;
        }
    }
    if (!dyn)
        return 0;

    const char *dynstr = NULL;
    for (const Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_STRTAB) {
            dynstr = (const char *)(base + d->d_un.d_ptr);
            break;
        }
    }
    if (!dynstr)
        return 0;

    for (const Elf64_Dyn *d = dyn; d->d_tag != DT_NULL; d++) {
        if (d->d_tag == DT_NEEDED) {
            const char *needed = dynstr + d->d_un.d_val;
            if (strcmp(needed, "libb.so") == 0)
                return 1;
        }
    }
    return 0;
}

static int match_pc_cb(struct dl_phdr_info *info, size_t size, void *data)
{
    (void)size;
    struct pc_match *m = (struct pc_match *)data;
    uintptr_t base = info->dlpi_addr;

    for (int i = 0; i < info->dlpi_phnum; i++) {
        const Elf64_Phdr *ph = &info->dlpi_phdr[i];
        if (ph->p_type != PT_LOAD || !(ph->p_flags & PF_X))
            continue;
        uintptr_t start = base + ph->p_vaddr;
        uintptr_t end = start + ph->p_memsz;
        if (m->pc >= start && m->pc < end) {
            const char *name = info->dlpi_name;
            if (name && name[0]) {
                const char *slash = strrchr(name, '/');
                m->soname = slash ? slash + 1 : name;
            } else {
                m->soname = "<unknown>";
            }
            m->rel_pc = m->pc - base;
            m->is_musl = so_depends_on_libb(info);
            m->found = 1;
            return 1;
        }
    }
    return 0;
}

static inline uintptr_t strip_pac(uintptr_t addr)
{
    /* ARMv8.3-A XPACI (hint #7) is a NOP on CPUs without PAuth. */
    __asm__ volatile("hint #7" : "+r"(addr));
    return addr;
}

static void log_frame(const char *prefix, int idx, uintptr_t pc,
                      const struct pc_match *m)
{
    Dl_info dli;
    if (dladdr((void *)pc, &dli) && dli.dli_sname) {
        uintptr_t sym_off = pc - (uintptr_t)dli.dli_saddr;
        if (idx >= 0) {
            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                "%s#%02d pc %016lx  %s%s (%s+0x%lx)",
                prefix, idx, (unsigned long)m->rel_pc,
                m->soname, m->is_musl ? " [musl]" : "",
                dli.dli_sname, (unsigned long)sym_off);
        } else {
            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                "%spc %016lx  %s%s (%s+0x%lx)",
                prefix, (unsigned long)m->rel_pc,
                m->soname, m->is_musl ? " [musl]" : "",
                dli.dli_sname, (unsigned long)sym_off);
        }
    } else {
        if (idx >= 0) {
            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                "%s#%02d pc %016lx  %s%s",
                prefix, idx, (unsigned long)m->rel_pc,
                m->soname, m->is_musl ? " [musl]" : "");
        } else {
            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                "%spc %016lx  %s%s",
                prefix, (unsigned long)m->rel_pc,
                m->soname, m->is_musl ? " [musl]" : "");
        }
    }
}

static int get_current_stack_bounds(uintptr_t *low, uintptr_t *high)
{
    if (!bionic_pthread_self || !bionic_pthread_getattr_np ||
        !bionic_pthread_attr_getstack || !bionic_pthread_attr_destroy)
        return 0;

    pthread_attr_t attr;
    if (bionic_pthread_getattr_np(bionic_pthread_self(), &attr) != 0)
        return 0;

    void *addr = NULL;
    size_t sz = 0;
    int ok = (bionic_pthread_attr_getstack(&attr, &addr, &sz) == 0 && addr && sz > 0);
    bionic_pthread_attr_destroy(&attr);
    if (!ok)
        return 0;

    *low = (uintptr_t)addr;
    *high = (uintptr_t)addr + sz;
    return 1;
}

static void log_musl_backtrace(void)
{
    uintptr_t stack_low = 0, stack_high = 0;
    int have_bounds = get_current_stack_bounds(&stack_low, &stack_high);

    uintptr_t fp = (uintptr_t)__builtin_frame_address(0);
    uintptr_t sp = fp;
    int depth = 0;

    __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                        "=== Best-effort backtrace (tid=%ld) ===",
                        (long)syscall(SYS_gettid));

    while (fp && (fp & 0x7) == 0 && depth < 64) {
        if (have_bounds) {
            if (fp < stack_low || fp + 16 > stack_high)
                break;
        }
        uintptr_t next_fp = *(const uintptr_t *)fp;
        uintptr_t lr = strip_pac(*(const uintptr_t *)(fp + 8));
        if (!lr)
            break;

        struct pc_match m = { .pc = (lr >= 4) ? (lr - 4) : lr, .found = 0 };
        dl_iterate_phdr(match_pc_cb, &m);
        if (m.found) {
            log_frame("  ", depth, m.pc, &m);
        } else {
            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                                "  #%02d pc %016lx  <unknown>",
                                depth, (unsigned long)lr);
        }
        depth++;

        if (next_fp <= fp || (next_fp - fp) >= 0x100000)
            break;
        fp = next_fp;
    }

    /* If FP unwinding stopped early (e.g. noreturn frame omitted FP), scan
     * the stack for return addresses inside musl-linked .so segments. */
    if (depth <= 3 && have_bounds && sp >= stack_low && sp < stack_high) {
        uintptr_t scan_end = sp + 16384;
        if (scan_end > stack_high)
            scan_end = stack_high;

        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_BT,
                            "--- Stack scan for musl .so frames ---");
        int scanned = 0;
        for (uintptr_t p = (sp + 7) & ~(uintptr_t)7;
             p + 8 <= scan_end && scanned < 32;
             p += 8) {
            uintptr_t val = strip_pac(*(const uintptr_t *)p);
            if (val < 0x10000 || (val & 3) != 0)
                continue;

            struct pc_match m = { .pc = val - 4, .found = 0 };
            dl_iterate_phdr(match_pc_cb, &m);
            if (m.found && m.is_musl) {
                log_frame("  [scan] ", -1, m.pc, &m);
                scanned++;
            }
        }
    }
}

/* ── abort() interposition ───────────────────────────────────────────── */

static volatile int in_abort = 0;

void abort(void)
{
    if (__atomic_exchange_n(&in_abort, 1, __ATOMIC_ACQ_REL) == 0) {
        fflush(stdout);
        fflush(stderr);

        int locked = trylock_stdio_bounded();
        drain_stream(&err_stream, 1);
        drain_stream(&out_stream, 1);
        if (locked)
            unlock_stdio();

        if (!__atomic_load_n(&fatal_msg_set, __ATOMIC_ACQUIRE) &&
            last_stderr_line[0] != '\0') {
            android_set_abort_message(last_stderr_line);
        }

        log_musl_backtrace();
    }

    if (!bionic_abort)
        bionic_abort = (void (*)(void))resolve_bionic_sym("abort");
    if (bionic_abort)
        bionic_abort();

    __builtin_trap();
}

/* ── Constructor ─────────────────────────────────────────────────────── */

__attribute__((constructor))
static void __abort_bridge_init(void)
{
    bionic_abort = (void (*)(void))resolve_bionic_sym("abort");
    bionic_pthread_create =
        (int (*)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *))
        resolve_bionic_sym("pthread_create");
    bionic_pthread_detach =
        (int (*)(pthread_t))resolve_bionic_sym("pthread_detach");
    bionic_pthread_self =
        (pthread_t (*)(void))resolve_bionic_sym("pthread_self");
    bionic_pthread_getattr_np =
        (int (*)(pthread_t, pthread_attr_t *))
        resolve_bionic_sym("pthread_getattr_np");
    bionic_pthread_attr_getstack =
        (int (*)(const pthread_attr_t *, void **, size_t *))
        resolve_bionic_sym("pthread_attr_getstack");
    bionic_pthread_attr_destroy =
        (int (*)(pthread_attr_t *))
        resolve_bionic_sym("pthread_attr_destroy");

    if (setup_pipe_redirect(STDOUT_FILENO, &out_stream) == 0 &&
        setup_pipe_redirect(STDERR_FILENO, &err_stream) == 0 &&
        bionic_pthread_create) {
        pthread_t tid;
        if (bionic_pthread_create(&tid, NULL, stdio_log_thread, NULL) == 0 &&
            bionic_pthread_detach) {
            bionic_pthread_detach(tid);
        }
    }
}

/* ── 4. SIGABRT crash site logging ────────────────────────────────────────
 *
 * Scudo's abort() (and other bionic-internal aborts) bypass the musl abort()
 * bridge, so the HOA-BT backtrace never runs for them.  We install our own
 * SIGABRT handler via a raw rt_sigaction syscall (kernel struct layout --
 * libb.so's sigaction interposition uses musl's 40-byte layout, which would
 * mis-install a bionic-layout struct).
 */
extern void __restore_rt(void);

struct hoa_k_sigaction {
    void (*handler)(int);
    unsigned long flags;
    void (*restorer)(void);
    unsigned long mask;
};

/* Saved previous handler per fatal signal so we can hand faults back to their
 * original owner (ART's libsigchain, which implements implicit null checks in
 * JIT code by fixing up ucontext and returning). */
struct hoa_prev_sigaction {
    void (*handler)(int, siginfo_t *, void *);
    unsigned long flags;
    void (*restorer)(void);
    unsigned long mask;
    int saved;
};
static struct hoa_prev_sigaction g_prev_fatal[32];  /* indexed by signal no. */
static void hoa_sigsegv_log(int sig, siginfo_t *si, void *ucv);

static struct hoa_prev_sigaction *hoa_prev_fatal_slot(int sig)
{
    if (sig <= 0 || sig >= 32)
        return NULL;
    return &g_prev_fatal[sig];
}

static int hoa_install_sig_raw(int sig, void (*handler)(int, siginfo_t *, void *))
{
    struct hoa_k_sigaction prev;
    memset(&prev, 0, sizeof(prev));
    syscall(SYS_rt_sigaction, sig, NULL, &prev, sizeof(unsigned long));
    struct hoa_prev_sigaction *slot = hoa_prev_fatal_slot(sig);
    if (slot && prev.handler &&
        (void *)prev.handler != (void *)handler && !slot->saved) {
        /* Freeze the FIRST foreign handler we see: that is ART's sigchain
         * handler, which implements implicit null checks (Java NPE).  Later
         * installers (Bugly, etc.) must never replace it, or a benign NPE
         * turns into a process crash. */
        slot->handler = (void (*)(int, siginfo_t *, void *))prev.handler;
        slot->flags = prev.flags;
        slot->restorer = prev.restorer;
        slot->mask = prev.mask;
        slot->saved = 1;
        __android_log_print(ANDROID_LOG_INFO, LOG_TAG_FATAL,
            "sig=%d prev handler=%p flags=0x%lx (frozen)",
            sig, (void *)prev.handler, prev.flags);
    }

    struct hoa_k_sigaction ksa;
    memset(&ksa, 0, sizeof(ksa));
    ksa.handler = (void (*)(int))handler;
    ksa.flags = 0x00000004 /* SA_SIGINFO */ | 0x04000000 /* SA_RESTORER */ |
                0x10000000 /* SA_RESTART */;
    if (slot && slot->saved) {
        /* Keep the original owner's flags (notably SA_ONSTACK, which ART's
         * sigchain relies on) so that running our handler then chaining to
         * theirs behaves like the original setup. */
        ksa.flags = slot->flags | 0x04000000;
    }
    ksa.restorer = slot && slot->restorer ? slot->restorer : __restore_rt;
    ksa.mask = 0;
    long r = syscall(SYS_rt_sigaction, sig,
                     &ksa, 0, sizeof(unsigned long));
    return (int)r;
}

static int hoa_install_abrt_raw(void (*handler)(int, siginfo_t *, void *))
{
    return hoa_install_sig_raw(SIGABRT, handler);
}

/* Only HAP subprocesses (:hapN) run musl-linked native code where debuggerd's
 * crash_dump64 fails on the huge sparse mappings (no tombstone).  The Android
 * main process (ART) relies on its own SIGSEGV handling, so don't touch it. */
static int hoa_in_hap_process(void)
{
    static int cached = -1;
    if (cached >= 0)
        return cached;
    cached = 0;
    int fd = (int)syscall(SYS_openat, -100 /*AT_FDCWD*/, "/proc/self/cmdline", 0, 0);
    if (fd < 0)
        return cached;
    char buf[256];
    long n = syscall(SYS_read, fd, buf, sizeof(buf) - 1);
    syscall(SYS_close, fd);
    if (n <= 0)
        return cached;
    for (long i = 0; i + 4 < n; i++) {
        if (buf[i] == ':' && buf[i + 1] == 'h' && buf[i + 2] == 'a' &&
            buf[i + 3] == 'p' && buf[i + 4] >= '0' && buf[i + 4] <= '9') {
            cached = 1;
            break;
        }
    }
    return cached;
}

static volatile int in_abrt_log;

static void hoa_sigabrt_log(int sig, siginfo_t *si, void *ucv)
{
    (void)sig;
    if (__atomic_exchange_n(&in_abrt_log, 1, __ATOMIC_ACQ_REL) != 0) {
        syscall(SYS_exit_group, 134);
    }
    ucontext_t *uc = (ucontext_t *)ucv;
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.pc;
    uintptr_t lr = (uintptr_t)uc->uc_mcontext.regs[30];
    uintptr_t fp = (uintptr_t)uc->uc_mcontext.regs[29];
    uintptr_t sp = (uintptr_t)uc->uc_mcontext.sp;

    __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
                        "SIGABRT si_code=%d addr=%p pc=%p lr=%p fp=%p sp=%p",
                        si ? si->si_code : 0, si ? si->si_addr : NULL,
                        (void *)pc, (void *)lr, (void *)fp, (void *)sp);

    struct pc_match m = { .pc = lr ? lr - 4 : 0, .found = 0 };
    if (m.pc) {
        dl_iterate_phdr(match_pc_cb, &m);
        if (m.found)
            log_frame("  crash-lr ", 0, m.pc, &m);
    }

    /* Bounded frame chain walk (stack bounds read from sp, no pthread calls). */
    uintptr_t lo = sp & ~(uintptr_t)0xfff;
    uintptr_t hi = sp + 0x10000;
    uintptr_t cur = fp;
    for (int depth = 0; cur && (cur & 7) == 0 && depth < 24; depth++) {
        if (cur < lo || cur + 16 > hi)
            break;
        uintptr_t next = *(const uintptr_t *)cur;
        uintptr_t ra = strip_pac(*(const uintptr_t *)(cur + 8));
        if (!ra)
            break;
        struct pc_match fm = { .pc = ra - 4, .found = 0 };
        dl_iterate_phdr(match_pc_cb, &fm);
        if (fm.found)
            log_frame("  crash-bt ", depth, fm.pc, &fm);
        if (next <= cur || (next - cur) > 0x100000)
            break;
        cur = next;
    }

    /* Restore default and re-raise so debuggerd still dumps the tombstone. */
    struct hoa_k_sigaction dfl;
    memset(&dfl, 0, sizeof(dfl));
    syscall(SYS_rt_sigaction, SIGABRT, &dfl, 0, sizeof(unsigned long));
    syscall(SYS_tgkill, getpid(), syscall(SYS_gettid), SIGABRT);
    syscall(SYS_exit_group, 134);
}

/* ART's JIT/AOT compiler implements a Java null check as a plain load through
 * a null base register, so every ordinary NullPointerException raises a real
 * SIGSEGV whose fault address is a small offset from zero (0x0, 0x8, ...) and
 * whose PC lies inside a JIT/AOT code range (memfd:jit-cache or a .oat file).
 * art_sigsegv_fault() in libart.so sees that combination, treats it as an
 * implicit-null-check, fixes up the ucontext and lets the thread throw a Java
 * NPE.  Such faults are not process crashes and must never be logged as FATAL
 * or they bury the genuine ones. */

#include "art_code_range.h"

/* True when `pc` falls in an executable mapping backing ART-generated code
 * (a JIT code cache or an OAT file).  Ranges are cached in a small fixed
 * table so the common case is a linear scan with no syscalls; the table is
 * refreshed whenever `pc` is not found (ART may add JIT code at any time). */
struct hoa_code_range { uintptr_t start, end; };
#define HOA_MAX_CODE_RANGES 16
static struct hoa_code_range g_art_code_ranges[HOA_MAX_CODE_RANGES];
static int g_art_code_range_count;

static int hoa_is_art_generated_code(uintptr_t pc)
{
    int n = __atomic_load_n(&g_art_code_range_count, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n; i++) {
        if (pc >= g_art_code_ranges[i].start &&
            pc < g_art_code_ranges[i].end)
            return 1;
    }

    int fd = (int)syscall(SYS_openat, -100, "/proc/self/maps", 0, 0);
    if (fd < 0)
        return 0;
    int found = 0;
    int count = 0;
    char buf[4096];
    long got;
    while ((got = syscall(SYS_read, fd, buf, sizeof(buf))) > 0) {
        long off = 0;
        while (off < got) {
            long nl = off;
            while (nl < got && buf[nl] != '\n') nl++;
            uintptr_t a = 0, b = 0;
            if (hoa_parse_art_code_line(buf + off, (size_t)(nl - off), &a, &b)) {
                if (pc >= a && pc < b)
                    found = 1;
                if (count < HOA_MAX_CODE_RANGES) {
                    g_art_code_ranges[count].start = a;
                    g_art_code_ranges[count].end = b;
                    count++;
                }
            }
            off = nl + 1;
        }
        if (found)
            break;
    }
    syscall(SYS_close, fd);
    __atomic_store_n(&g_art_code_range_count, count, __ATOMIC_RELEASE);
    return found;
}

static int hoa_is_art_implicit_null_check(uintptr_t pc, uintptr_t addr)
{
    /* The null page plus the small offsets a compiler folds into a single
     * load ([xN, #8] etc). */
    if (addr >= 0x1000 || pc < 0x10000)
        return 0;
    /* ART recognises its implicit null checks by PC lying inside one of its
     * generated-code ranges (JIT cache or OAT); a fault anywhere else is a
     * native fault and must still be reported. */
    return hoa_is_art_generated_code(pc);
}

/* True when `addr` falls inside an ART GC heap mapping ([anon:dalvik-*]).
 * ART's userfaultfd GC (ro.dalvik.vm.enable_uffd_gc=true) leaves GC heap
 * pages missing and relies on the kernel delivering SIGBUS/BUS_ADRERR when a
 * thread touches one; libart.so's FaultManager::HandleSigbusFault() resolves
 * the page and resumes the thread.  These are normal GC faults, not process
 * crashes, and must never be logged as FATAL or handed to debuggerd.
 *
 * Only faults in ART heap mappings qualify: a SIGBUS anywhere else (file
 * mapping beyond EOF, device memory, etc.) is a genuine crash. */
struct hoa_heap_range { uintptr_t start, end; };
#define HOA_MAX_HEAP_RANGES 32
static struct hoa_heap_range g_art_heap_ranges[HOA_MAX_HEAP_RANGES];
static int g_art_heap_range_count;

static int hoa_is_art_heap_addr(uintptr_t addr)
{
    /* Fast path: the cached ranges cover the common case with no syscalls. */
    int n = __atomic_load_n(&g_art_heap_range_count, __ATOMIC_ACQUIRE);
    for (int i = 0; i < n; i++) {
        if (addr >= g_art_heap_ranges[i].start &&
            addr < g_art_heap_ranges[i].end)
            return 1;
    }

    int fd = (int)syscall(SYS_openat, -100, "/proc/self/maps", 0, 0);
    if (fd < 0)
        return 0;
    int found = 0;
    int count = 0;
    char buf[4096];
    char carry[512];
    size_t carry_len = 0;
    long got;
    while ((got = syscall(SYS_read, fd, buf, sizeof(buf))) > 0) {
        /* Concatenate the tail of the previous chunk so lines split across
         * read() boundaries are still parsed as one line. */
        char line[4608];
        size_t total = carry_len + (size_t)got;
        if (total > sizeof(line))
            total = sizeof(line);
        memcpy(line, carry, carry_len);
        memcpy(line + carry_len, buf,
               total > carry_len ? total - carry_len : 0);
        carry_len = 0;
        size_t off = 0;
        while (off < total) {
            size_t nl = off;
            while (nl < total && line[nl] != '\n') nl++;
            uintptr_t a = 0, b = 0;
            if (hoa_parse_art_heap_line(line + off, nl - off, &a, &b)) {
                if (addr >= a && addr < b)
                    found = 1;
                if (count < HOA_MAX_HEAP_RANGES) {
                    g_art_heap_ranges[count].start = a;
                    g_art_heap_ranges[count].end = b;
                    count++;
                }
            }
            off = nl + 1;
        }
        if (found)
            break;
        /* Keep the trailing partial line for the next chunk. */
        if (total > 0 && line[total - 1] != '\n') {
            size_t start = total;
            while (start > 0 && line[start - 1] != '\n') start--;
            size_t rem = total - start;
            if (rem > sizeof(carry))
                rem = sizeof(carry);
            memcpy(carry, line + start, rem);
            carry_len = rem;
        }
    }
    syscall(SYS_close, fd);
    __atomic_store_n(&g_art_heap_range_count, count, __ATOMIC_RELEASE);
    return found;
}

static int hoa_is_art_uffd_gc_fault(int sig, int code, uintptr_t addr)
{
    /* userfaultfd GC page-missing faults are SIGBUS/BUS_ADRERR on an ART
     * heap page.  SIGSEGV never comes from that path, and a SIGBUS with any
     * other si_code (BUS_OBJERR, BUS_ADRALN, ...) is a genuine crash. */
    if (sig != SIGBUS || code != BUS_ADRERR)
        return 0;
    if (addr < 0x10000)
        return 0;
    return hoa_is_art_heap_addr(addr);
}

/* Hand the fault to the saved original owner (ART's libsigchain handler) and
 * return so the kernel re-delivers the signal to it; if there is no saved
 * handler, re-raise with the default action. */
static void hoa_chain_to_prev_or_die(int sig, siginfo_t *si, void *ucv)
{
    struct hoa_prev_sigaction *slot = hoa_prev_fatal_slot(sig);
    if (slot && slot->saved && slot->handler &&
        (void *)slot->handler != (void *)SIG_DFL &&
        (void *)slot->handler != (void *)SIG_IGN) {
        /* Restore the original owner (libsigchain -> ART handler) and
         * return.  The faulting instruction retries and the kernel
         * re-delivers the signal to the real handler, which for a JIT
         * implicit null check rewrites ucontext and resumes.  Calling
         * that handler directly does NOT work (it needs the kernel's
         * hand-off); restoring it is enough, and hoa_abrt_recheck()
         * re-arms us shortly after so genuine crashes are still logged. */
        struct hoa_k_sigaction prev;
        memset(&prev, 0, sizeof(prev));
        prev.handler = (void (*)(int))slot->handler;
        prev.flags = slot->flags;
        prev.restorer = slot->restorer;
        prev.mask = slot->mask;
        syscall(SYS_rt_sigaction, sig, &prev, 0,
                sizeof(unsigned long));
        return;
    }
    /* No previous handler: pass on the signal the default way. */
    struct hoa_k_sigaction dfl;
    memset(&dfl, 0, sizeof(dfl));
    syscall(SYS_rt_sigaction, sig, &dfl, 0, sizeof(unsigned long));
    syscall(SYS_tgkill, syscall(SYS_getpid), syscall(SYS_gettid), sig);
    syscall(SYS_exit_group, 128 + sig);
}

static void hoa_sigsegv_log(int sig, siginfo_t *si, void *ucv)
{
    ucontext_t *uc = (ucontext_t *)ucv;
    uintptr_t pc = (uintptr_t)uc->uc_mcontext.pc;
    uintptr_t lr = (uintptr_t)uc->uc_mcontext.regs[30];
    uintptr_t fp = (uintptr_t)uc->uc_mcontext.regs[29];
    uintptr_t sp = (uintptr_t)uc->uc_mcontext.sp;
    uintptr_t addr = si ? (uintptr_t)si->si_addr : 0;

    /* ART implicit null checks (every Java NPE) raise a legitimate SIGSEGV
     * with si_addr == 0 at `ldr x21, [x21]`.  Hand those straight back to
     * ART's libsigchain handler without logging: they are not process
     * crashes and spamming FATAL for them buries real faults. */
    if (sig == SIGSEGV && hoa_is_art_implicit_null_check(pc, addr)) {
        struct hoa_prev_sigaction *slot = hoa_prev_fatal_slot(sig);
        if (slot && slot->saved && slot->handler) {
            /* Trace these: if ART does not actually fix the fault up, the
             * kernel re-delivers and the process dies from a plain
             * "Fatal signal 11" with no address/backtrace anywhere. */
            __android_log_print(ANDROID_LOG_INFO, LOG_TAG_FATAL,
                "HOA-NULCHK sig=%d addr=%p pc=%p lr=%p tid=%ld",
                sig, (void *)addr, (void *)pc, (void *)lr,
                (long)syscall(SYS_gettid));
            hoa_chain_to_prev_or_die(sig, si, ucv);
            return;
        }
    }

    /* ART's userfaultfd GC leaves GC heap pages missing and handles the
     * resulting SIGBUS/BUS_ADRERR itself (FaultManager::HandleSigbusFault).
     * Those faults are normal GC traffic: hand them back to ART's signal
     * chain silently so the page fault is resolved instead of dumping a fake
     * FATAL block (which also stalls the GC thread while it logs). */
    if (hoa_is_art_uffd_gc_fault(sig, si ? si->si_code : 0, addr)) {
        struct hoa_prev_sigaction *slot = hoa_prev_fatal_slot(sig);
        if (slot && slot->saved && slot->handler) {
            hoa_chain_to_prev_or_die(sig, si, ucv);
            return;
        }
    }

    /* Log once per (sig,pc,addr): a fault that the ArkTS/ART signal chain
     * handles normally re-faults after we hand it back, so don't spam. */
    static uintptr_t last_pc, last_addr;
    static int last_sig;
    int first = !(pc == last_pc && addr == last_addr && sig == last_sig);
    if (first) {
        last_pc = pc; last_addr = addr; last_sig = sig;
        long tid = syscall(SYS_gettid);
        char comm[32] = "?";
        {
            char pth[64];
            snprintf(pth, sizeof(pth), "/proc/self/task/%ld/comm", tid);
            int fd = (int)syscall(SYS_openat, -100, pth, 0, 0);
            if (fd >= 0) {
                long n = syscall(SYS_read, fd, comm, sizeof(comm) - 1);
                syscall(SYS_close, fd);
                if (n > 0) { while (n > 0 && (comm[n-1] == '\n' || comm[n-1] == '\0')) n--; comm[n] = 0; }
            }
        }
        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
            "SEGV sig=%d code=%d addr=%p pc=%p lr=%p fp=%p sp=%p tid=%ld comm=%s",
            sig, si ? si->si_code : 0, (void *)addr,
            (void *)pc, (void *)lr, (void *)fp, (void *)sp, tid, comm);
        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
            "  x0=%p x1=%p x2=%p x3=%p x4=%p x5=%p x6=%p x7=%p",
            (void *)uc->uc_mcontext.regs[0], (void *)uc->uc_mcontext.regs[1],
            (void *)uc->uc_mcontext.regs[2], (void *)uc->uc_mcontext.regs[3],
            (void *)uc->uc_mcontext.regs[4], (void *)uc->uc_mcontext.regs[5],
            (void *)uc->uc_mcontext.regs[6], (void *)uc->uc_mcontext.regs[7]);
        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
            "  x8=%p x9=%p x10=%p x11=%p x12=%p x13=%p x14=%p x15=%p",
            (void *)uc->uc_mcontext.regs[8], (void *)uc->uc_mcontext.regs[9],
            (void *)uc->uc_mcontext.regs[10], (void *)uc->uc_mcontext.regs[11],
            (void *)uc->uc_mcontext.regs[12], (void *)uc->uc_mcontext.regs[13],
            (void *)uc->uc_mcontext.regs[14], (void *)uc->uc_mcontext.regs[15]);
        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
            "  x16=%p x17=%p x18=%p x19=%p x20=%p x21=%p x22=%p x23=%p",
            (void *)uc->uc_mcontext.regs[16], (void *)uc->uc_mcontext.regs[17],
            (void *)uc->uc_mcontext.regs[18], (void *)uc->uc_mcontext.regs[19],
            (void *)uc->uc_mcontext.regs[20], (void *)uc->uc_mcontext.regs[21],
            (void *)uc->uc_mcontext.regs[22], (void *)uc->uc_mcontext.regs[23]);
        __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
            "  x24=%p x25=%p x26=%p x27=%p x28=%p x29=%p x30=%p",
            (void *)uc->uc_mcontext.regs[24], (void *)uc->uc_mcontext.regs[25],
            (void *)uc->uc_mcontext.regs[26], (void *)uc->uc_mcontext.regs[27],
            (void *)uc->uc_mcontext.regs[28], (void *)uc->uc_mcontext.regs[29],
            (void *)uc->uc_mcontext.regs[30]);
        /* Faulting instruction neighbourhood (raw process_vm_readv). */
        if (pc >= 0x10000) {
            uint32_t ins[8];
            struct iovec li = { .iov_base = ins, .iov_len = sizeof(ins) };
            struct iovec ri = { .iov_base = (void *)(pc - 8),
                                .iov_len = sizeof(ins) };
            long got = syscall(SYS_process_vm_readv,
                               (long)syscall(SYS_getpid),
                               &li, 1L, &ri, 1L, 0L);
            if (got == (long)sizeof(ins)) {
                __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
                    "  code@pc-8: %08x %08x [%08x] %08x %08x %08x %08x %08x",
                    ins[0], ins[1], ins[2], ins[3], ins[4], ins[5], ins[6],
                    ins[7]);
            }
        }
        /* Dump the object pointed at by x0 and the fault address (32 bytes
         * each) with their mapping info: needed to make sense of GC-sweep
         * null typeinfo faults. */        {
            uintptr_t x0r = (uintptr_t)uc->uc_mcontext.regs[0];
            uintptr_t probes[4] = { x0r, addr, x0r & ~(uintptr_t)0xfff,
                                    x0r > 0x40 ? x0r - 0x40 : 0 };
            const char *plabel[4] = { "x0", "addr", "x0page", "x0-0x40" };
            for (int pi = 0; pi < 4; pi++) {
                uintptr_t pa = probes[pi];
                if (pa < 0x10000) continue;
                uint64_t words[4];
                struct iovec li2 = { .iov_base = words, .iov_len = sizeof(words) };
                struct iovec ri2 = { .iov_base = (void *)pa, .iov_len = sizeof(words) };
                long g2 = syscall(SYS_process_vm_readv,
                                  (long)syscall(SYS_getpid),
                                  &li2, 1L, &ri2, 1L, 0L);
                if (g2 > 0) {
                    __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
                        "  %s mem@%p: %016lx %016lx %016lx %016lx",
                        plabel[pi], (void *)pa,
                        (unsigned long)words[0], (unsigned long)words[1],
                        (unsigned long)words[2], (unsigned long)words[3]);
                }
            }
        }
        /* Also report which mapping holds pc and lr (via /proc/self/maps).
         * Lines are reassembled across read() chunk boundaries so a long
         * mapping path never produces a truncated/garbled "map:" line. */
        int mfd = (int)syscall(SYS_openat, -100, "/proc/self/maps", 0, 0);
        if (mfd >= 0) {
            char mbuf[4096];
            char carry[512];
            size_t carry_len = 0;
            long got;
            uintptr_t x0v = (uintptr_t)uc->uc_mcontext.regs[0];
            while ((got = syscall(SYS_read, mfd, mbuf, sizeof(mbuf))) > 0) {
                char line[4608];
                size_t total = carry_len + (size_t)got;
                if (total > sizeof(line))
                    total = sizeof(line);
                memcpy(line, carry, carry_len);
                memcpy(line + carry_len, mbuf,
                       total > carry_len ? total - carry_len : 0);
                carry_len = 0;
                size_t off = 0;
                while (off < total) {
                    size_t nl = off;
                    while (nl < total && line[nl] != '\n') nl++;
                    if (nl == total && total > 0 && line[total - 1] != '\n') {
                        /* Incomplete line: carry it into the next chunk. */
                        size_t rem = total - off;
                        if (rem > sizeof(carry))
                            rem = sizeof(carry);
                        memcpy(carry, line + off, rem);
                        carry_len = rem;
                        break;
                    }
                    line[nl] = '\0';
                    uintptr_t a = 0, b = 0;
                    if (hoa_parse_maps_prefix(line + off, nl - off,
                                              &a, &b, NULL, NULL)) {
                        if ((pc >= a && pc < b) || (lr >= a && lr < b) ||
                            (x0v >= a && x0v < b) || (addr >= a && addr < b)) {
                            __android_log_print(ANDROID_LOG_FATAL, LOG_TAG_FATAL,
                                "  map: %s", line + off);
                        }
                    }
                    off = nl + 1;
                }
            }
            syscall(SYS_close, mfd);
        }
    }

    /* Frame-chain backtrace for the faulting thread.  Without it a SIGSEGV in
     * ArkUI's ng layout code only shows one pc/lr pair, which is not enough to
     * tell which container triggered it. */
    {
        uintptr_t lo = sp & ~(uintptr_t)0xfff;
        uintptr_t hi = sp + 0x10000;
        uintptr_t cur = fp;
        for (int depth = 0; cur && (cur & 7) == 0 && depth < 24; depth++) {
            if (cur < lo || cur + 16 > hi)
                break;
            uintptr_t next = *(const uintptr_t *)cur;
            uintptr_t ra = strip_pac(*(const uintptr_t *)(cur + 8));
            if (!ra)
                break;
            struct pc_match fm = { .pc = ra - 4, .found = 0 };
            dl_iterate_phdr(match_pc_cb, &fm);
            if (fm.found)
                log_frame("  segv-bt ", depth, fm.pc, &fm);
            if (next <= cur || (next - cur) > 0x100000)
                break;
            cur = next;
        }
    }

    /* Hand the fault to the original owner (ART's libsigchain handler) by
     * restoring it and returning, keeping OUR handler installed so later
     * faults -- including genuine crashes -- are still reported. */
    hoa_chain_to_prev_or_die(sig, si, ucv);
}

static int g_watchdog_started;
static void *hoa_sig_watchdog(void *arg);

__attribute__((constructor(200)))
static void __sigabrt_crashlog_init(void)
{
    hoa_install_abrt_raw(hoa_sigabrt_log);
    if (hoa_in_hap_process()) {
        hoa_install_sig_raw(SIGSEGV, hoa_sigsegv_log);
        hoa_install_sig_raw(SIGBUS, hoa_sigsegv_log);
    }
    /* Start the signal watchdog once (after init, so the handlers are already
     * ours and the thread does not race the constructor). */
    if (hoa_in_hap_process() && !g_watchdog_started) {
        static pthread_t wd;
        int (*create_fn)(pthread_t *, const pthread_attr_t *, void *(*)(void *), void *);
        create_fn = bionic_pthread_create;
        if (create_fn != NULL && create_fn(&wd, NULL, hoa_sig_watchdog, NULL) == 0) {
            g_watchdog_started = 1;
            if (bionic_pthread_detach) (void)bionic_pthread_detach(wd);
        }
    }
}

/* Watchdog: keep our fatal-signal handlers installed.
 *
 * hoa_chain_to_prev_or_die() restores ART's libsigchain handler so a Java
 * implicit null check can be fixed up, which also unhooks US.  Re-arming from
 * the malloc bridge only helps threads that allocate afterwards; a bionic
 * thread such as RSRenderThread that never calls musl malloc would then crash
 * through bare bionic handling (no backtrace, no registers).  A tiny sleeping
 * thread closes that window. */
static void *hoa_sig_watchdog(void *arg)
{
    (void)arg;
    for (;;) {
        struct timespec ts;
        ts.tv_sec = 0;
        ts.tv_nsec = 20 * 1000 * 1000; /* 20ms */
        nanosleep(&ts, NULL);
        struct hoa_k_sigaction cur;
        memset(&cur, 0, sizeof(cur));
        if (syscall(SYS_rt_sigaction, SIGABRT, 0, &cur, sizeof(unsigned long)) == 0 &&
            (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigabrt_log) {
            hoa_install_abrt_raw(hoa_sigabrt_log);
        }
        if (hoa_in_hap_process()) {
            memset(&cur, 0, sizeof(cur));
            if (syscall(SYS_rt_sigaction, SIGSEGV, 0, &cur, sizeof(unsigned long)) == 0 &&
                (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigsegv_log) {
                hoa_install_sig_raw(SIGSEGV, hoa_sigsegv_log);
            }
            memset(&cur, 0, sizeof(cur));
            if (syscall(SYS_rt_sigaction, SIGBUS, 0, &cur, sizeof(unsigned long)) == 0 &&
                (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigsegv_log) {
                hoa_install_sig_raw(SIGBUS, hoa_sigsegv_log);
            }
        }
    }
    return NULL;
}

/* Re-install our SIGABRT crash logger whenever another library (e.g. Bugly)
 * overwrites it.  Called cheaply from the malloc bridge (no threads needed,
 * so it is safe during early dlopen). */
static unsigned abrt_recheck_counter;

void hoa_abrt_recheck(void)
{
    /* Re-arm at a much finer granularity than before: chaining a fault to ART
     * restores ART's handler, and until the next recheck our own handler is
     * gone.  A genuine crash in that window (e.g. on a render thread) then
     * dies as a bare "Fatal signal 11" with no address information. */
    if ((++abrt_recheck_counter & 0x3f) != 0)
        return;
    struct hoa_k_sigaction cur;
    memset(&cur, 0, sizeof(cur));
    if (syscall(SYS_rt_sigaction, SIGABRT, 0, &cur, sizeof(unsigned long)) == 0 &&
        (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigabrt_log) {
        hoa_install_abrt_raw(hoa_sigabrt_log);
    }
    if (hoa_in_hap_process()) {
        memset(&cur, 0, sizeof(cur));
        if (syscall(SYS_rt_sigaction, SIGSEGV, 0, &cur, sizeof(unsigned long)) == 0 &&
            (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigsegv_log) {
            hoa_install_sig_raw(SIGSEGV, hoa_sigsegv_log);
        }
        memset(&cur, 0, sizeof(cur));
        if (syscall(SYS_rt_sigaction, SIGBUS, 0, &cur, sizeof(unsigned long)) == 0 &&
            (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigsegv_log) {
            hoa_install_sig_raw(SIGBUS, hoa_sigsegv_log);
        }
    }
}
