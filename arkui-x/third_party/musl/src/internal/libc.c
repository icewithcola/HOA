#include "libc.h"

struct __libc __libc = {
    .can_do_threads = 1,
    .need_locks = 1,
    .page_size = 4096,
    .tls_align = 1,
};

size_t __hwcap;
char *__progname=0, *__progname_full=0;

weak_alias(__progname, program_invocation_short_name);
weak_alias(__progname_full, program_invocation_name);
