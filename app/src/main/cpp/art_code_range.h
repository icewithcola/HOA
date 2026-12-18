/*
 * art_code_range.h -- portable helper for spotting ART-generated code ranges.
 *
 * ART implements Java null checks as a plain load through a null base
 * register, so every ordinary NullPointerException raises a real SIGSEGV
 * whose fault address is a small offset from zero and whose PC lies inside a
 * JIT/AOT code range (`/memfd:jit-cache` or a `*.oat` mapping).  The signal
 * handler in abort_bridge.c uses these helpers to recognise such faults and
 * hand them to ART instead of logging them as fatal crashes.
 *
 * Kept header-only and free of Android headers so the host unit test
 * (app/src/test/cpp/art_implicit_null_parse_test.c) can compile it directly.
 */
#ifndef HOA_ART_CODE_RANGE_H
#define HOA_ART_CODE_RANGE_H

#include <stddef.h>
#include <stdint.h>

/* Parse one /proc/self/maps line ("start-end perms ... path").  Returns 1
 * when the line is an executable ART-generated mapping (a jit-cache or a
 * *.oat file) and stores its [start,end) range in *out_start / *out_end;
 * returns 0 otherwise (including for malformed input). */
static inline int hoa_parse_art_code_line(const char *line, size_t len,
                                          uintptr_t *out_start,
                                          uintptr_t *out_end)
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
    /* After the address range comes " perms ...": any of perms[0..3] must
     * be 'x' (r-xp, r-xs, --xp, ...). */
    if (k + 4 > len || line[k] != ' ')
        return 0;
    if (!(line[k + 1] == 'x' || line[k + 2] == 'x' ||
          line[k + 3] == 'x' || line[k + 4] == 'x'))
        return 0;
    int is_art = 0;
    for (size_t j = k + 5; j + 4 <= len; j++) {
        if (j + 8 <= len &&
            line[j] == 'j' && line[j + 1] == 'i' &&
            line[j + 2] == 't' && line[j + 3] == '-' &&
            line[j + 4] == 'c' && line[j + 5] == 'a' &&
            line[j + 6] == 'c' && line[j + 7] == 'h') {
            is_art = 1;
            break;
        }
        if (line[j] == '.' && line[j + 1] == 'o' &&
            line[j + 2] == 'a' && line[j + 3] == 't') {
            is_art = 1;
            break;
        }
    }
    if (!is_art || b <= a)
        return 0;
    if (out_start) *out_start = a;
    if (out_end) *out_end = b;
    return 1;
}

#endif /* HOA_ART_CODE_RANGE_H */
