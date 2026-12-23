/*
 * art_code_range.h -- portable helper for spotting ART-managed mappings.
 *
 * Two kinds of ART mappings matter to the crash logger in abort_bridge.c:
 *
 * 1. ART-generated code (`/memfd:jit-cache` or a `*.oat` file).  ART
 *    implements Java null checks as a plain load through a null base
 *    register, so every ordinary NullPointerException raises a real SIGSEGV
 *    whose fault address is a small offset from zero and whose PC lies inside
 *    one of these ranges.  art_sigsegv_fault() in libart.so recognises that
 *    combination and rewrites the ucontext so the thread throws a Java NPE.
 *
 * 2. ART GC heap mappings (`[anon:dalvik-*]`: main space, region space,
 *    LinearAlloc, boot image, ...).  When ART runs its userfaultfd GC
 *    (`ro.dalvik.vm.enable_uffd_gc=true`) it leaves GC heap pages missing and
 *    relies on the kernel delivering SIGBUS/BUS_ADRERR when a thread touches
 *    one; FaultManager::HandleSigbusFault() resolves the page and resumes.
 *    Those faults are normal GC traffic, not process crashes.
 *
 * The signal handler in abort_bridge.c uses these helpers to recognise such
 * faults and hand them to ART's signal chain instead of logging them as fatal
 * crashes.
 *
 * Kept header-only and free of Android headers so the host unit test
 * (app/src/test/cpp/art_implicit_null_parse_test.c) can compile it directly.
 */
#ifndef HOA_ART_CODE_RANGE_H
#define HOA_ART_CODE_RANGE_H

#include <stddef.h>
#include <stdint.h>

/* Parse the "start-end perms offset dev inode path" columns of one
 * /proc/self/maps line.  On success stores [start,end) and the offset of the
 * path column (the first character of the path, or line end when the mapping
 * is anonymous without a name) in *out_path_off, then returns 1.  Returns 0
 * for malformed input. */
static inline int hoa_parse_maps_prefix(const char *line, size_t len,
                                        uintptr_t *out_start,
                                        uintptr_t *out_end,
                                        int *out_exec,
                                        size_t *out_path_off)
{
    size_t k = 0;
    uintptr_t a = 0, b = 0;
    while (k < len && line[k] != '-') {
        char c = line[k];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return 0;
        a = a * 16 + (uintptr_t)(c <= '9' ? c - '0' : c - 'a' + 10);
        k++;
    }
    if (k >= len || line[k] != '-')
        return 0;
    k++;
    while (k < len && line[k] != ' ') {
        char c = line[k];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return 0;
        b = b * 16 + (uintptr_t)(c <= '9' ? c - '0' : c - 'a' + 10);
        k++;
    }
    /* After the address range comes " perms offset dev inode path". */
    if (k + 5 > len || line[k] != ' ')
        return 0;
    int is_exec = (line[k + 1] == 'x' || line[k + 2] == 'x' ||
                   line[k + 3] == 'x' || line[k + 4] == 'x');
    k += 5;
    /* Skip the offset, dev and inode columns, then the gap before the path. */
    for (int field = 0; field < 3; field++) {
        while (k < len && line[k] == ' ')
            k++;
        if (k < len && line[k] != ' ' && line[k] != '\t') {
            while (k < len && line[k] != ' ' && line[k] != '\t')
                k++;
        }
    }
    while (k < len && (line[k] == ' ' || line[k] == '\t'))
        k++;
    if (b <= a)
        return 0;
    if (out_start) *out_start = a;
    if (out_end) *out_end = b;
    if (out_exec) *out_exec = is_exec;
    if (out_path_off) *out_path_off = k;
    return 1;
}

static inline int hoa_mem_contains(const char *hay, size_t hay_len,
                                   const char *needle)
{
    size_t n = 0;
    while (needle[n])
        n++;
    if (n == 0 || hay_len < n)
        return 0;
    for (size_t i = 0; i + n <= hay_len; i++) {
        size_t j = 0;
        while (j < n && hay[i + j] == needle[j])
            j++;
        if (j == n)
            return 1;
    }
    return 0;
}

/* Returns 1 when the line is an executable ART-generated mapping (a
 * jit-cache or a *.oat file) and stores its [start,end) range. */
static inline int hoa_parse_art_code_line(const char *line, size_t len,
                                          uintptr_t *out_start,
                                          uintptr_t *out_end)
{
    uintptr_t a = 0, b = 0;
    int is_exec = 0;
    size_t path_off = 0;
    if (!hoa_parse_maps_prefix(line, len, &a, &b, &is_exec, &path_off))
        return 0;
    if (!is_exec)
        return 0;
    const char *path = line + path_off;
    size_t path_len = len > path_off ? len - path_off : 0;
    if (!hoa_mem_contains(path, path_len, "jit-cache") &&
        !hoa_mem_contains(path, path_len, ".oat"))
        return 0;
    if (out_start) *out_start = a;
    if (out_end) *out_end = b;
    return 1;
}

/* Returns 1 when the line is an ART GC heap mapping ([anon:dalvik-*]).  Such
 * mappings back ART's managed heap (main space, region space, LinearAlloc,
 * boot.art, ...) and are the target of ART's userfaultfd GC SIGBUS
 * page-missing faults. */
static inline int hoa_parse_art_heap_line(const char *line, size_t len,
                                          uintptr_t *out_start,
                                          uintptr_t *out_end)
{
    uintptr_t a = 0, b = 0;
    int is_exec = 0;
    size_t path_off = 0;
    if (!hoa_parse_maps_prefix(line, len, &a, &b, &is_exec, &path_off))
        return 0;
    const char *path = line + path_off;
    size_t path_len = len > path_off ? len - path_off : 0;
    if (!hoa_mem_contains(path, path_len, "[anon:dalvik-"))
        return 0;
    if (out_start) *out_start = a;
    if (out_end) *out_end = b;
    return 1;
}

#endif /* HOA_ART_CODE_RANGE_H */
