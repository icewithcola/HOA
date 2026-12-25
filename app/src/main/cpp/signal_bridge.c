#include <errno.h>
#include <stddef.h>
#include <sys/syscall.h>

/* Signal numbers (aarch64/ARM Linux generic) — avoid <signal.h> because this
 * file hand-declares musl-layout sigprocmask/signal below. */
#ifndef SIGILL
#define SIGILL 4
#endif
#ifndef SIGABRT
#define SIGABRT 6
#endif
#ifndef SIGFPE
#define SIGFPE 8
#endif
#ifndef SIGBUS
#define SIGBUS 7
#endif
#ifndef SIGSEGV
#define SIGSEGV 11
#endif
#ifndef SIG_DFL
#define SIG_DFL ((void (*)(int))0)
#endif
#ifndef SIG_IGN
#define SIG_IGN ((void (*)(int))1)
#endif

/* SA_RESTORER — must match kernel UAPI (not exposed by musl on all archs) */
#ifndef SA_RESTORER
#define SA_RESTORER 0x04000000
#endif

/* Fatal signals whose handlers are owned by abort_bridge.c.  A HAP native
 * library must not replace them: e.g. crash reporters install handlers with a
 * process-wide, never-reset re-entrancy flag, so a second signal on another
 * thread makes them call exit(-1) — which runs every static destructor and
 * leaves process-wide mutexes marked destroyed.
 *
 * Only the three signals abort_bridge.c installs handlers for are protected:
 * SIGILL and SIGFPE handlers are also used by CPU-feature probes (OpenSSL
 * executes optional instructions and continues after a caught SIGILL). */
static int hoa_is_owned_fatal_signal(int sig)
{
    switch (sig) {
        case SIGSEGV:
        case SIGBUS:
        case SIGABRT:
            return 1;
        default:
            return 0;
    }
}

/* Provided by musl src/signal/aarch64/restore.s (compiled into libb.so).
 * Both labels are at the same address; the function executes rt_sigreturn. */
extern void __restore_rt(void);
extern void __restore(void);

/*
 * HAP .so is compiled with OHOS SDK (musl headers).  struct sigaction layout:
 *   offset 0: union { void (*sa_handler)(int);
 *                     void (*sa_sigaction)(int, siginfo_t*, void*); }
 *   offset 8: unsigned long sa_mask[2]   (musl sigset_t, _NSIG=65)
 *   offset 24: int sa_flags + 4 pad
 *   offset 32: void (*sa_restorer)(void)
 * total: 40 bytes.
 *
 * The kernel struct on aarch64 is:
 *   offset 0: sa_handler (8 bytes)
 *   offset 8: sa_flags   (8 bytes)
 *   offset 16: sa_restorer (8 bytes)
 *   offset 24: sa_mask[1]  (8 bytes, _KERNEL__NSIG=64 -> 1 word)
 * total: 32 bytes.
 *
 * We convert from HAP (musl) layout to kernel layout.
 *
 * CRITICAL: We must set SA_RESTORER with a proper restorer (__restore_rt
 * for SA_SIGINFO, __restore for plain handlers).  Without SA_RESTORER,
 * some Android vendor kernels fail to initialise the siginfo_t pointer
 * correctly for SA_SIGINFO handlers, passing a corrupted value (e.g.
 * the ucontext offset 0x80 instead of the siginfo address).
 */
struct kernel_sigaction {
    void (*sa_handler)(int);
    unsigned long sa_flags;
    void (*sa_restorer)(void);
    unsigned long sa_mask[1];
};

/* HAP's struct sigaction — must match OHOS SDK (musl) layout exactly */
struct hap_sigaction {
    void (*sa_handler)(int);    /* offset 0,  also .sa_sigaction via union */
    unsigned long sa_mask[2];   /* offset 8,  musl sigset_t */
    int sa_flags;               /* offset 24 */
    int __pad;                  /* offset 28 */
    void (*sa_restorer)(void);  /* offset 32 */
};

static long _sig_syscall(long n, long a, long b, long c, long d)
{
    register long x8 __asm__("x8") = n;
    register long x0 __asm__("x0") = a;
    register long x1 __asm__("x1") = b;
    register long x2 __asm__("x2") = c;
    register long x3 __asm__("x3") = d;
    __asm__ volatile("svc 0"
                     : "+r"(x0)
                     : "r"(x8), "r"(x1), "r"(x2), "r"(x3)
                     : "memory");
    return x0;
}

static inline long _syscall_ret(long r)
{
    if (r > -4096UL) { errno = -r; return -1; }
    return r;
}

int sigaction(int sig, const struct sigaction *restrict act, struct sigaction *restrict old)
{
    struct kernel_sigaction ksa, ksa_old;
    const struct hap_sigaction *hap_act = (const struct hap_sigaction *)act;
    struct hap_sigaction *hap_old = (struct hap_sigaction *)old;

    /* musl reserves signals 32-34 (SIGCANCEL/SIGSYNCCALL/SIGTIMER);
       signals >= 64 exceed _KERNEL__NSIG */
    if (sig - 32U < 3 || sig - 1U >= (unsigned)(8*sizeof(unsigned long)) - 1) {
        errno = EINVAL;
        return -1;
    }

    if (act) {
        ksa.sa_handler  = hap_act->sa_handler;
        ksa.sa_flags    = (unsigned long)(unsigned int)hap_act->sa_flags;
        ksa.sa_mask[0]  = hap_act->sa_mask[0];

        /* Always set SA_RESTORER with the proper restorer, matching musl's
         * own sigaction.c.  Both __restore_rt and __restore resolve to the
         * same rt_sigreturn trampoline in musl src/signal/aarch64/restore.s. */
        ksa.sa_flags   |= SA_RESTORER;
        ksa.sa_restorer = (hap_act->sa_flags & 0x00000004 /* SA_SIGINFO */)
                          ? __restore_rt : __restore;

        if (hoa_is_owned_fatal_signal(sig) &&
            hap_act->sa_handler != SIG_DFL && hap_act->sa_handler != SIG_IGN) {
            /* Keep the handler owned by libb.so's crash bridge.  Report the
             * currently installed handler through `old` as if the call had
             * succeeded, and silently ignore the request. */
            if (old) {
                struct kernel_sigaction cur;
                if (_sig_syscall(SYS_rt_sigaction, sig, 0, (long)&cur,
                                 sizeof(unsigned long)) >= 0) {
                    hap_old->sa_handler  = cur.sa_handler;
                    hap_old->sa_mask[0]  = cur.sa_mask[0];
                    hap_old->sa_mask[1]  = 0;
                    hap_old->sa_flags    = (int)cur.sa_flags;
                    hap_old->sa_restorer = cur.sa_restorer;
                } else {
                    hap_old->sa_handler = SIG_DFL;
                    hap_old->sa_mask[0] = 0;
                    hap_old->sa_mask[1] = 0;
                    hap_old->sa_flags = 0;
                    hap_old->sa_restorer = 0;
                }
            }
            return 0;
        }
    }

    long r = _sig_syscall(SYS_rt_sigaction,
                          sig,
                          (long)(act ? &ksa : 0),
                          (long)(old ? &ksa_old : 0),
                          sizeof(unsigned long));

    if (old && r >= 0) {
        hap_old->sa_handler  = ksa_old.sa_handler;
        hap_old->sa_mask[0]  = ksa_old.sa_mask[0];
        hap_old->sa_mask[1]  = 0;
        hap_old->sa_flags    = (int)ksa_old.sa_flags;
        hap_old->sa_restorer = ksa_old.sa_restorer;
    }
    return _syscall_ret(r);
}

/* musl internal aliases — signal.c and siginterrupt.c call these */
int __sigaction(int sig, const struct sigaction *restrict act, struct sigaction *restrict old)
    __attribute__((alias("sigaction")));
int __libc_sigaction(int sig, const struct sigaction *restrict act, struct sigaction *restrict old)
    __attribute__((alias("sigaction")));

/* Exact-length aliases for pre-load .dynstr patching (elf_patch_signals) so
 * dlopen() resolves sigaction/sigprocmask/signal directly to libb.so during
 * .init/.init_array, bypassing libsigchain.so in app_process64's global group. */
int hoa_sigac(int sig, const struct sigaction *restrict act, struct sigaction *restrict old)
    __attribute__((alias("sigaction")));

extern int sigprocmask(int how, const void *set, void *old);
int hoa_sigmask(int how, const void *set, void *old)
{
    return sigprocmask(how, set, old);
}

extern void (*signal(int sig, void (*func)(int)))(int);
void (*hoa_sg(int sig, void (*func)(int)))(int)
{
    return signal(sig, func);
}
