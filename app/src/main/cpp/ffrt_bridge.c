/*
 * ffrt_bridge.c -- OHOS libffrt.z.so bridge for HOA.
 *
 * Implements OHOS Function Flow Runtime (FFRT) C NDK APIs backed by
 * POSIX pthreads (pthread_mutex_t, pthread_cond_t, pthread_rwlock_t,
 * pthread_create) so dependent OHOS .so files load and run cleanly.
 */

#include <android/log.h>
#include <errno.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define LOG_TAG "HOA-FFRT"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

typedef int ffrt_error_t;
typedef int ffrt_qos_t;
typedef void (*ffrt_function_t)(void *);

typedef struct {
    ffrt_function_t exec;
    ffrt_function_t destroy;
    uint64_t reserve[2];
} ffrt_function_header_t;

typedef struct {
    uint32_t len;
    const void *const *items;
} ffrt_deps_t;

typedef struct {
    uint64_t storage[16];
} ffrt_task_attr_t;

typedef struct {
    uint64_t storage[16];
} ffrt_queue_attr_t;

typedef struct ffrt_task_handle_s {
    pthread_t thread;
    bool joinable;
    bool done;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    int ref_count;
} *ffrt_task_handle_t;

typedef struct ffrt_queue_s {
    char name[64];
    int type;
    pthread_mutex_t mu;
} *ffrt_queue_t;

/* ── Auto-managed function storage ──────────────────────────────────────── */

void *ffrt_alloc_auto_managed_function_storage_base(int kind)
{
    (void)kind;
    return calloc(1, 128);
}

/* ── Task attributes ────────────────────────────────────────────────────── */

int ffrt_task_attr_init(ffrt_task_attr_t *attr) { if (!attr) return -1; memset(attr, 0, sizeof(*attr)); return 0; }
void ffrt_task_attr_destroy(ffrt_task_attr_t *attr) { (void)attr; }
void ffrt_task_attr_set_name(ffrt_task_attr_t *attr, const char *name) { (void)attr; (void)name; }
const char *ffrt_task_attr_get_name(const ffrt_task_attr_t *attr) { (void)attr; return "ffrt_task"; }
void ffrt_task_attr_set_qos(ffrt_task_attr_t *attr, ffrt_qos_t qos) { (void)attr; (void)qos; }
ffrt_qos_t ffrt_task_attr_get_qos(const ffrt_task_attr_t *attr) { (void)attr; return 2; }
void ffrt_task_attr_set_delay(ffrt_task_attr_t *attr, uint64_t delay_us) { (void)attr; (void)delay_us; }
uint64_t ffrt_task_attr_get_delay(const ffrt_task_attr_t *attr) { (void)attr; return 0; }
void ffrt_task_attr_set_queue_priority(ffrt_task_attr_t *attr, int priority) { (void)attr; (void)priority; }
int ffrt_task_attr_get_queue_priority(const ffrt_task_attr_t *attr) { (void)attr; return 2; }
void ffrt_task_attr_set_stack_size(ffrt_task_attr_t *attr, uint64_t size) { (void)attr; (void)size; }
uint64_t ffrt_task_attr_get_stack_size(const ffrt_task_attr_t *attr) { (void)attr; return 0; }

/* ── Submit / Wait ──────────────────────────────────────────────────────── */

typedef struct {
    ffrt_function_header_t *fn;
    ffrt_task_handle_t handle;
} ffrt_run_ctx_t;

static void *ffrt_thread_entry(void *arg)
{
    ffrt_run_ctx_t *ctx = (ffrt_run_ctx_t *)arg;
    if (ctx && ctx->fn) {
        if (ctx->fn->exec) ctx->fn->exec(ctx->fn);
        if (ctx->fn->destroy) ctx->fn->destroy(ctx->fn);
    }
    if (ctx && ctx->handle) {
        pthread_mutex_lock(&ctx->handle->mu);
        ctx->handle->done = true;
        pthread_cond_broadcast(&ctx->handle->cv);
        pthread_mutex_unlock(&ctx->handle->mu);
    }
    free(ctx);
    return NULL;
}

/* ── Worker pool ─────────────────────────────────────────────────────────
 *
 * Previously every ffrt_submit_base / ffrt_submit_h_base (and every
 * ffrt_queue_submit, which forwards to it) spawned a brand-new detached
 * pthread.  A thread creation here costs a clone + stack mmap + the
 * clone_bridge futex handshake + pthread registration, so any significant
 * event/post traffic paid tens of microseconds per submission.  Use a small
 * fixed pool instead: workers are created lazily and park on a condvar.
 */
#define FFRT_POOL_MAX_WORKERS 4

typedef struct ffrt_pool_node {
    ffrt_run_ctx_t *ctx;
    struct ffrt_pool_node *next;
} ffrt_pool_node_t;

static pthread_mutex_t g_pool_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_pool_cv = PTHREAD_COND_INITIALIZER;
static ffrt_pool_node_t *g_pool_head = NULL;
static ffrt_pool_node_t *g_pool_tail = NULL;
static int g_pool_workers = 0;
static int g_pool_idle = 0;

static void *ffrt_pool_worker(void *arg)
{
    (void)arg;
    for (;;) {
        pthread_mutex_lock(&g_pool_mu);
        while (!g_pool_head) {
            g_pool_idle++;
            pthread_cond_wait(&g_pool_cv, &g_pool_mu);
            g_pool_idle--;
        }
        ffrt_pool_node_t *node = g_pool_head;
        g_pool_head = node->next;
        if (!g_pool_head) g_pool_tail = NULL;
        pthread_mutex_unlock(&g_pool_mu);

        ffrt_run_ctx_t *ctx = node->ctx;
        free(node);
        ffrt_thread_entry(ctx);
    }
    return NULL;
}

static int ffrt_pool_submit(ffrt_run_ctx_t *ctx)
{
    ffrt_pool_node_t *node = (ffrt_pool_node_t *)calloc(1, sizeof(*node));
    if (!node) return -1;
    node->ctx = ctx;

    pthread_mutex_lock(&g_pool_mu);
    node->next = NULL;
    if (g_pool_tail) g_pool_tail->next = node;
    else g_pool_head = node;
    g_pool_tail = node;

    // Grow the pool while there is work and no idle worker to pick it up.
    if (g_pool_idle == 0 && g_pool_workers < FFRT_POOL_MAX_WORKERS) {
        pthread_t th;
        pthread_attr_t pattr;
        pthread_attr_init(&pattr);
        pthread_attr_setdetachstate(&pattr, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&th, &pattr, ffrt_pool_worker, NULL) == 0) {
            g_pool_workers++;
        }
        pthread_attr_destroy(&pattr);
    }
    pthread_cond_signal(&g_pool_cv);
    pthread_mutex_unlock(&g_pool_mu);
    return 0;
}

void ffrt_submit_base(ffrt_function_header_t *f, const ffrt_deps_t *in_deps,
                      const ffrt_deps_t *out_deps, const ffrt_task_attr_t *attr)
{
    (void)in_deps; (void)out_deps; (void)attr;
    if (!f) return;
    ffrt_run_ctx_t *ctx = (ffrt_run_ctx_t *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        if (f->exec) f->exec(f);
        if (f->destroy) f->destroy(f);
        return;
    }
    ctx->fn = f;
    if (ffrt_pool_submit(ctx) != 0) {
        free(ctx);
        if (f->exec) f->exec(f);
        if (f->destroy) f->destroy(f);
    }
}

ffrt_task_handle_t ffrt_submit_h_base(ffrt_function_header_t *f, const ffrt_deps_t *in_deps,
                                       const ffrt_deps_t *out_deps, const ffrt_task_attr_t *attr)
{
    (void)in_deps; (void)out_deps; (void)attr;
    ffrt_task_handle_t h = (ffrt_task_handle_t)calloc(1, sizeof(*h));
    if (!h) return NULL;
    pthread_mutex_init(&h->mu, NULL);
    pthread_cond_init(&h->cv, NULL);
    h->ref_count = 1;
    if (!f) { h->done = true; return h; }
    ffrt_run_ctx_t *ctx = (ffrt_run_ctx_t *)calloc(1, sizeof(*ctx));
    if (!ctx) {
        if (f->exec) f->exec(f);
        if (f->destroy) f->destroy(f);
        h->done = true;
        return h;
    }
    ctx->fn = f;
    ctx->handle = h;
    if (ffrt_pool_submit(ctx) == 0) {
        h->joinable = false;
    } else {
        free(ctx);
        if (f->exec) f->exec(f);
        if (f->destroy) f->destroy(f);
        h->done = true;
    }
    return h;
}

uint32_t ffrt_task_handle_inc_ref(ffrt_task_handle_t handle)
{
    if (!handle) return 0;
    return (uint32_t)__sync_add_and_fetch(&handle->ref_count, 1);
}

uint32_t ffrt_task_handle_dec_ref(ffrt_task_handle_t handle)
{
    if (!handle) return 0;
    int r = __sync_sub_and_fetch(&handle->ref_count, 1);
    if (r <= 0) {
        if (handle->joinable) pthread_detach(handle->thread);
        pthread_mutex_destroy(&handle->mu);
        pthread_cond_destroy(&handle->cv);
        free(handle);
        return 0;
    }
    return (uint32_t)r;
}

void ffrt_task_handle_destroy(ffrt_task_handle_t handle)
{
    ffrt_task_handle_dec_ref(handle);
}

void ffrt_wait_deps(const ffrt_deps_t *deps) { (void)deps; }
void ffrt_wait(void) {}

uint64_t ffrt_this_task_get_id(void) { return (uint64_t)pthread_self(); }
int ffrt_this_task_update_qos(ffrt_qos_t qos) { (void)qos; return 0; }
ffrt_qos_t ffrt_this_task_get_qos(void) { return 2; }
void ffrt_this_task_set_legacy_mode(bool mode) { (void)mode; }
void *ffrt_get_cur_task(void) { return NULL; }
uint32_t ffrt_task_get_tid(void *task) { (void)task; return (uint32_t)gettid(); }
uint64_t ffrt_get_cur_cached_task_id(void) { return (uint64_t)pthread_self(); }
int ffrt_get_current_coroutine_stack(void **addr, size_t *size) { if (addr) *addr = NULL; if (size) *size = 0; return -1; }

/* ── Queue ──────────────────────────────────────────────────────────────── */

int ffrt_queue_attr_init(ffrt_queue_attr_t *attr) { if (!attr) return -1; memset(attr, 0, sizeof(*attr)); return 0; }
void ffrt_queue_attr_destroy(ffrt_queue_attr_t *attr) { (void)attr; }
void ffrt_queue_attr_set_qos(ffrt_queue_attr_t *attr, ffrt_qos_t qos) { (void)attr; (void)qos; }
ffrt_qos_t ffrt_queue_attr_get_qos(const ffrt_queue_attr_t *attr) { (void)attr; return 2; }
void ffrt_queue_attr_set_timeout(ffrt_queue_attr_t *attr, uint64_t timeout_us) { (void)attr; (void)timeout_us; }
uint64_t ffrt_queue_attr_get_timeout(const ffrt_queue_attr_t *attr) { (void)attr; return 0; }
void ffrt_queue_attr_set_callback(ffrt_queue_attr_t *attr, ffrt_function_header_t *f) { (void)attr; (void)f; }
ffrt_function_header_t *ffrt_queue_attr_get_callback(const ffrt_queue_attr_t *attr) { (void)attr; return NULL; }
void ffrt_queue_attr_set_max_concurrency(ffrt_queue_attr_t *attr, const int max_concurrency) { (void)attr; (void)max_concurrency; }
int ffrt_queue_attr_get_max_concurrency(const ffrt_queue_attr_t *attr) { (void)attr; return 1; }
void ffrt_queue_attr_set_thread_mode(ffrt_queue_attr_t *attr, bool mode) { (void)attr; (void)mode; }

ffrt_queue_t ffrt_queue_create(int type, const char *name, const ffrt_queue_attr_t *attr)
{
    (void)attr;
    ffrt_queue_t q = (ffrt_queue_t)calloc(1, sizeof(*q));
    if (!q) return NULL;
    q->type = type;
    if (name) strncpy(q->name, name, sizeof(q->name) - 1);
    pthread_mutex_init(&q->mu, NULL);
    return q;
}

void ffrt_queue_destroy(ffrt_queue_t queue)
{
    if (!queue) return;
    pthread_mutex_destroy(&queue->mu);
    free(queue);
}

void ffrt_queue_submit(ffrt_queue_t queue, ffrt_function_header_t *f, const ffrt_task_attr_t *attr)
{
    (void)queue;
    ffrt_submit_base(f, NULL, NULL, attr);
}

ffrt_task_handle_t ffrt_queue_submit_h(ffrt_queue_t queue, ffrt_function_header_t *f, const ffrt_task_attr_t *attr)
{
    (void)queue;
    return ffrt_submit_h_base(f, NULL, NULL, attr);
}

int ffrt_queue_cancel(ffrt_task_handle_t handle) { (void)handle; return 0; }
int ffrt_queue_cancel_all(ffrt_queue_t queue) { (void)queue; return 0; }
int ffrt_queue_cancel_by_name(ffrt_queue_t queue, const char *name) { (void)queue; (void)name; return 0; }
bool ffrt_queue_has_task(ffrt_queue_t queue, const char *name) { (void)queue; (void)name; return false; }
bool ffrt_queue_is_idle(ffrt_queue_t queue) { (void)queue; return true; }
int ffrt_queue_dump(ffrt_queue_t queue, const char *tag, char *buf, uint32_t len, bool history_info) { (void)queue; (void)tag; (void)buf; (void)len; (void)history_info; return 0; }

void ffrt_queue_wait(ffrt_task_handle_t handle)
{
    if (!handle) return;
    pthread_mutex_lock(&handle->mu);
    while (!handle->done) {
        pthread_cond_wait(&handle->cv, &handle->mu);
    }
    pthread_mutex_unlock(&handle->mu);
}

/* ── Mutex / Cond / RWLock / Sleep ──────────────────────────────────────── */

typedef struct {
    pthread_mutex_t mu;
    int inited;
} ffrt_mutex_storage_t;

typedef struct {
    pthread_cond_t cv;
    int inited;
} ffrt_cond_storage_t;

typedef struct {
    pthread_rwlock_t rw;
    int inited;
} ffrt_rwlock_storage_t;

int ffrt_mutexattr_init(void *attr) { (void)attr; return 0; }
int ffrt_mutexattr_settype(void *attr, int type) { (void)attr; (void)type; return 0; }
int ffrt_mutexattr_gettype(void *attr, int *type) { (void)attr; if (type) *type = 0; return 0; }
int ffrt_mutexattr_destroy(void *attr) { (void)attr; return 0; }

int ffrt_mutex_init(void *mutex, const void *attr)
{
    (void)attr;
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!m) return -1;
    m->inited = 1;
    return pthread_mutex_init(&m->mu, NULL);
}

int ffrt_mutex_lock(void *mutex)
{
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!m) return -1;
    if (!m->inited) ffrt_mutex_init(m, NULL);
    return pthread_mutex_lock(&m->mu);
}

int ffrt_mutex_trylock(void *mutex)
{
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!m) return -1;
    if (!m->inited) ffrt_mutex_init(m, NULL);
    return pthread_mutex_trylock(&m->mu);
}

int ffrt_mutex_unlock(void *mutex)
{
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!m) return -1;
    return pthread_mutex_unlock(&m->mu);
}

int ffrt_mutex_destroy(void *mutex)
{
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!m || !m->inited) return 0;
    m->inited = 0;
    return pthread_mutex_destroy(&m->mu);
}

int ffrt_cond_init(void *cond, const void *attr)
{
    (void)attr;
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    if (!c) return -1;
    c->inited = 1;
    return pthread_cond_init(&c->cv, NULL);
}

int ffrt_cond_signal(void *cond)
{
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    if (!c) return -1;
    if (!c->inited) ffrt_cond_init(c, NULL);
    return pthread_cond_signal(&c->cv);
}

int ffrt_cond_broadcast(void *cond)
{
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    if (!c) return -1;
    if (!c->inited) ffrt_cond_init(c, NULL);
    return pthread_cond_broadcast(&c->cv);
}

int ffrt_cond_wait(void *cond, void *mutex)
{
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!c || !m) return -1;
    if (!c->inited) ffrt_cond_init(c, NULL);
    return pthread_cond_wait(&c->cv, &m->mu);
}

int ffrt_cond_timedwait(void *cond, void *mutex, const struct timespec *time_point)
{
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    ffrt_mutex_storage_t *m = (ffrt_mutex_storage_t *)mutex;
    if (!c || !m) return -1;
    if (!c->inited) ffrt_cond_init(c, NULL);
    return pthread_cond_timedwait(&c->cv, &m->mu, time_point);
}

int ffrt_cond_destroy(void *cond)
{
    ffrt_cond_storage_t *c = (ffrt_cond_storage_t *)cond;
    if (!c || !c->inited) return 0;
    c->inited = 0;
    return pthread_cond_destroy(&c->cv);
}

int ffrt_rwlock_init(void *rwlock, const void *attr)
{
    (void)attr;
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    r->inited = 1;
    return pthread_rwlock_init(&r->rw, NULL);
}

int ffrt_rwlock_wrlock(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    if (!r->inited) ffrt_rwlock_init(r, NULL);
    return pthread_rwlock_wrlock(&r->rw);
}

int ffrt_rwlock_trywrlock(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    if (!r->inited) ffrt_rwlock_init(r, NULL);
    return pthread_rwlock_trywrlock(&r->rw);
}

int ffrt_rwlock_rdlock(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    if (!r->inited) ffrt_rwlock_init(r, NULL);
    return pthread_rwlock_rdlock(&r->rw);
}

int ffrt_rwlock_tryrdlock(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    if (!r->inited) ffrt_rwlock_init(r, NULL);
    return pthread_rwlock_tryrdlock(&r->rw);
}

int ffrt_rwlock_unlock(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r) return -1;
    return pthread_rwlock_unlock(&r->rw);
}

int ffrt_rwlock_destroy(void *rwlock)
{
    ffrt_rwlock_storage_t *r = (ffrt_rwlock_storage_t *)rwlock;
    if (!r || !r->inited) return 0;
    r->inited = 0;
    return pthread_rwlock_destroy(&r->rw);
}

int ffrt_usleep(uint64_t usec) { return usleep((useconds_t)usec); }
void ffrt_yield(void) { sched_yield(); }

/* ── Timer / Loop / Poller stubs ────────────────────────────────────────── */

int ffrt_timer_start(ffrt_qos_t qos, uint64_t timeout, void *data, void (*cb)(void *), bool repeat)
{
    (void)qos; (void)timeout; (void)data; (void)cb; (void)repeat;
    return 1;
}

int ffrt_timer_stop(ffrt_qos_t qos, int handle) { (void)qos; (void)handle; return 0; }
void *ffrt_loop_create(ffrt_queue_t queue) { (void)queue; return calloc(1, 8); }
int ffrt_loop_destroy(void *loop) { free(loop); return 0; }
int ffrt_loop_run(void *loop) { (void)loop; return 0; }
void ffrt_loop_stop(void *loop) { (void)loop; }
int ffrt_loop_epoll_ctl(void *loop, int op, int fd, uint32_t events, void *data, void (*cb)(void *, uint32_t)) { (void)loop; (void)op; (void)fd; (void)events; (void)data; (void)cb; return 0; }
ffrt_task_handle_t ffrt_loop_timer_start(void *loop, uint64_t timeout, void *data, void (*cb)(void *), bool repeat) { (void)loop; (void)timeout; (void)data; (void)cb; (void)repeat; return NULL; }
int ffrt_loop_timer_stop(void *loop, ffrt_task_handle_t handle) { (void)loop; (void)handle; return 0; }
int ffrt_poller_register(ffrt_qos_t qos, int fd, uint32_t events, void *data, void (*cb)(void *, uint32_t)) { (void)qos; (void)fd; (void)events; (void)data; (void)cb; return 0; }
int ffrt_poller_deregister(ffrt_qos_t qos, int fd) { (void)qos; (void)fd; return 0; }
