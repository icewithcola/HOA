#ifndef HOA_LOG_PRIVACY_H
#define HOA_LOG_PRIVACY_H

#include <stdbool.h>
#include <stdlib.h>
#include <unistd.h>

static inline bool HoaShowPrivateLogs(void)
{
    const char *path = getenv("HOA_SHOW_PRIVATE_LOGS_FILE");
    return path != NULL && access(path, F_OK) == 0;
}

#endif
