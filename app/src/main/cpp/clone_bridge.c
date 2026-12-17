// Replaces musl src/thread/aarch64/clone.s.
//
// Delegates OS thread creation to bionic's pthread_create() so every
// musl-created thread gets its own genuine bionic pthread_internal_t,
// bionic_tls, and distinct TPIDR_EL0 (required by libbinder IPCThreadState,
// scudo, bionic errno, EGL/GLES, etc.), while musl still manages its own
// struct pthread, thread list, join/detach state, and TLS/TSD.

#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <dlfcn.h>
#include <pthread.h>
#include <errno.h>
#include <sys/syscall.h>
#include <linux/futex.h>

typedef int (*musl_start_t)(void *);

static int (*bionic_pthread_create)(pthread_t *, const pthread_attr_t *,
                                    void *(*)(void *), void *);
static int (*bionic_pthread_attr_init)(pthread_attr_t *);
static int (*bionic_pthread_attr_setdetachstate)(pthread_attr_t *, int);
static int (*bionic_pthread_attr_destroy)(pthread_attr_t *);
static void (*bionic_pthread_exit)(void *);

__attribute__((constructor))
static void __clone_bridge_init(void)
{
    bionic_pthread_create = (int (*)(pthread_t *, const pthread_attr_t *,
                                     void *(*)(void *), void *))
        dlsym(RTLD_NEXT, "pthread_create");
    bionic_pthread_attr_init = (int (*)(pthread_attr_t *))
        dlsym(RTLD_NEXT, "pthread_attr_init");
    bionic_pthread_attr_setdetachstate = (int (*)(pthread_attr_t *, int))
        dlsym(RTLD_NEXT, "pthread_attr_setdetachstate");
    bionic_pthread_attr_destroy = (int (*)(pthread_attr_t *))
        dlsym(RTLD_NEXT, "pthread_attr_destroy");
    bionic_pthread_exit = (void (*)(void *))
        dlsym(RTLD_NEXT, "pthread_exit");
}

struct clone_trampoline_args {
    musl_start_t func;
    void *arg;
    int *ptid;
    int ready;
};

static void *bionic_trampoline(void *p)
{
    struct clone_trampoline_args *targs = (struct clone_trampoline_args *)p;
    musl_start_t fn = targs->func;
    void *fn_arg = targs->arg;
    int *ptid = targs->ptid;

    // Populate musl's new->tid before waking the parent so __pthread_create
    // and __musl_bridge_register observe the exact kernel tid.
    pid_t tid = (pid_t)syscall(SYS_gettid);
    if (ptid) {
        *ptid = (int)tid;
    }

    __atomic_store_n(&targs->ready, 1, __ATOMIC_RELEASE);
    syscall(SYS_futex, &targs->ready, FUTEX_WAKE_PRIVATE, 1, 0, 0, 0);

    fn(fn_arg);
    return NULL;
}

int __clone(musl_start_t func, void *stack, int flags, void *arg,
            int *ptid, void *tls, int *ctid)
{
    (void)stack;
    (void)flags;
    (void)tls;
    (void)ctid;

    if (!bionic_pthread_create) {
        __clone_bridge_init();
        if (!bionic_pthread_create) {
            return -ENOSYS;
        }
    }

    struct clone_trampoline_args targs = {
        .func = func,
        .arg = arg,
        .ptid = ptid,
        .ready = 0,
    };

    pthread_attr_t attr;
    pthread_attr_t *attrp = NULL;
    if (bionic_pthread_attr_init && bionic_pthread_attr_setdetachstate &&
        bionic_pthread_attr_init(&attr) == 0) {
        bionic_pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
        attrp = &attr;
    }

    pthread_t bthread;
    int rc = bionic_pthread_create(&bthread, attrp, bionic_trampoline, &targs);

    if (attrp && bionic_pthread_attr_destroy) {
        bionic_pthread_attr_destroy(&attr);
    }

    if (rc != 0) {
        return -rc;
    }

    while (__atomic_load_n(&targs.ready, __ATOMIC_ACQUIRE) == 0) {
        syscall(SYS_futex, &targs.ready, FUTEX_WAIT_PRIVATE, 0, NULL, NULL, 0);
    }

    return ptid ? *ptid : 1;
}

_Noreturn void __musl_bridge_exit(void)
{
    extern void __musl_bridge_unregister(void);
    __musl_bridge_unregister();
    if (bionic_pthread_exit) {
        bionic_pthread_exit(NULL);
    }
    for (;;) {
        syscall(SYS_exit, 0);
    }
    __builtin_unreachable();
}
