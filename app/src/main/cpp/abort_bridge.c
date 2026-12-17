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

static int hoa_install_abrt_raw(void (*handler)(int, siginfo_t *, void *))
{
    struct hoa_k_sigaction ksa;
    memset(&ksa, 0, sizeof(ksa));
    ksa.handler = (void (*)(int))handler;
    ksa.flags = 0x00000004 /* SA_SIGINFO */ | 0x04000000 /* SA_RESTORER */ |
                0x10000000 /* SA_RESTART */;
    ksa.restorer = __restore_rt;
    ksa.mask = 0;
    long r = syscall(134 /* SYS_rt_sigaction */, SIGABRT,
                     &ksa, 0, sizeof(unsigned long));
    return (int)r;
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
    syscall(134, SIGABRT, &dfl, 0, sizeof(unsigned long));
    syscall(SYS_tgkill, getpid(), syscall(SYS_gettid), SIGABRT);
    syscall(SYS_exit_group, 134);
}

__attribute__((constructor(200)))
static void __sigabrt_crashlog_init(void)
{
    hoa_install_abrt_raw(hoa_sigabrt_log);
}

/* Re-install our SIGABRT crash logger whenever another library (e.g. Bugly)
 * overwrites it.  Called cheaply from the malloc bridge (no threads needed,
 * so it is safe during early dlopen). */
static unsigned abrt_recheck_counter;

void hoa_abrt_recheck(void)
{
    if ((++abrt_recheck_counter & 0xfff) != 0)
        return;
    struct hoa_k_sigaction cur;
    memset(&cur, 0, sizeof(cur));
    if (syscall(134, SIGABRT, 0, &cur, sizeof(unsigned long)) == 0 &&
        (void (*)(int, siginfo_t *, void *))cur.handler != hoa_sigabrt_log) {
        hoa_install_abrt_raw(hoa_sigabrt_log);
    }
}
