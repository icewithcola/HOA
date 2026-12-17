#ifndef HOA_LOG_PRIVACY_H
#define HOA_LOG_PRIVACY_H

#include <stdbool.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

// Cached privacy-flag check.
//
// Previously this ran getenv() + access(2) on *every* log line — a VFS stat
// syscall per formatted message on whichever thread logs (including
// per-frame render logs).  The flag file can be toggled at runtime from the
// settings UI in any process of the app, so instead of caching forever we
// cache for a short window: hot log paths skip the syscall almost always,
// while a toggle still takes effect within ~200 ms.
#define HOA_LOG_PRIVACY_TTL_MS 200

static inline bool HoaShowPrivateLogs(void)
{
    static long long cached_at_ms = -1;
    static int cached_value = 0;

    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    long long now_ms = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000LL;

    long long at = __atomic_load_n(&cached_at_ms, __ATOMIC_RELAXED);
    if (at >= 0 && now_ms - at < HOA_LOG_PRIVACY_TTL_MS)
        return __atomic_load_n(&cached_value, __ATOMIC_RELAXED) != 0;

    const char *path = getenv("HOA_SHOW_PRIVATE_LOGS_FILE");
    int value = (path != NULL && access(path, F_OK) == 0) ? 1 : 0;
    __atomic_store_n(&cached_value, value, __ATOMIC_RELAXED);
    __atomic_store_n(&cached_at_ms, now_ms, __ATOMIC_RELEASE);
    return value != 0;
}

#endif
