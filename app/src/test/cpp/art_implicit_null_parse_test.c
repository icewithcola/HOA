#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* ── Pull in the pure parsing helper from abort_bridge.c ───────────────────
 * abort_bridge.c is Android-only (syscall()/ucontext_t), so instead of
 * including the whole translation unit we reproduce the helper's contract
 * here and assert on the real implementation via a tiny shim file compiled
 * alongside.  Keep this test in sync with hoa_parse_art_code_line().
 */

/* The helper is shared verbatim with libb.so via art_code_range.h. */
#include "art_code_range.h"

static void test_jit_cache_range(void)
{
    const char *line =
        "48000000-4a000000 r-xs 02000000 00:01 10074770                          "
        "/memfd:jit-cache (deleted)";
    uintptr_t a = 0, b = 0;
    assert(hoa_parse_art_code_line(line, strlen(line), &a, &b) == 1);
    assert(a == 0x48000000UL);
    assert(b == 0x4a000000UL);
}

static void test_oat_range(void)
{
    const char *line =
        "72428000-72a8a000 r-xp 001ec000 fc:07 1416                             "
        "/system/framework/arm64/boot-framework.oat";
    uintptr_t a = 0, b = 0;
    assert(hoa_parse_art_code_line(line, strlen(line), &a, &b) == 1);
    assert(a == 0x72428000UL);
    assert(b == 0x72a8a000UL);
}

static void test_non_exec_and_other_mappings_rejected(void)
{
    uintptr_t a = 0, b = 0;
    /* jit-cache data mapping (no x) must not count */
    const char *ro =
        "46000000-48000000 r--s 00000000 00:01 10220707                          "
        "/memfd:jit-cache (deleted)";
    assert(hoa_parse_art_code_line(ro, strlen(ro), &a, &b) == 0);

    /* executable but not ART-generated (a real native library) */
    const char *lib =
        "71557b5000-71557e3000 r-xp 00000000 00:9a 105364                         "
        "/data/app/foo/lib/arm64/libb.so";
    assert(hoa_parse_art_code_line(lib, strlen(lib), &a, &b) == 0);

    /* boot .art mapping is not executable code either */
    const char *art =
        "708c0000-70bc4000 rw-p 00000000 00:00 0                                  "
        "[anon:dalvik-/system/framework/boot.art]";
    assert(hoa_parse_art_code_line(art, strlen(art), &a, &b) == 0);
}

static void test_art_heap_ranges(void)
{
    uintptr_t a = 0, b = 0;
    /* main space: target of userfaultfd GC SIGBUS (BUS_ADRERR) faults */
    const char *main_space =
        "02000000-02c73000 rw-p 00000000 00:00 0                                  "
        "[anon:dalvik-main space]";
    assert(hoa_parse_art_heap_line(main_space, strlen(main_space), &a, &b) == 1);
    assert(a == 0x02000000UL);
    assert(b == 0x02c73000UL);

    const char *linear =
        "6dc0000000-6e00000000 rw-p 00000000 00:00 0                              "
        "[anon:dalvik-LinearAlloc]";
    assert(hoa_parse_art_heap_line(linear, strlen(linear), &a, &b) == 1);
    assert(a == 0x6dc0000000UL);
    assert(b == 0x6e00000000UL);

    const char *boot =
        "6f260000-6f564000 rw-p 00000000 00:00 0                                  "
        "[anon:dalvik-/system/framework/boot.art]";
    assert(hoa_parse_art_heap_line(boot, strlen(boot), &a, &b) == 1);

    /* non-heap mappings must not qualify */
    const char *lib =
        "71557b5000-71557e3000 r-xp 00000000 00:9a 105364                         "
        "/data/app/foo/lib/arm64/libb.so";
    assert(hoa_parse_art_heap_line(lib, strlen(lib), &a, &b) == 0);
    const char *jit =
        "48000000-4a000000 r-xs 02000000 00:01 10074770                          "
        "/memfd:jit-cache (deleted)";
    assert(hoa_parse_art_heap_line(jit, strlen(jit), &a, &b) == 0);
    assert(hoa_parse_art_heap_line("", 0, &a, &b) == 0);
}

static void test_malformed_lines_rejected(void)
{
    uintptr_t a = 0, b = 0;
    assert(hoa_parse_art_code_line("", 0, &a, &b) == 0);
    const char *bad = "not-a-mapping";
    assert(hoa_parse_art_code_line(bad, strlen(bad), &a, &b) == 0);
    const char *trunc = "48000000-4a000000 r-xs";
    assert(hoa_parse_art_code_line(trunc, strlen(trunc), &a, &b) == 0);
}

int main(void)
{
    test_jit_cache_range();
    test_oat_range();
    test_non_exec_and_other_mappings_rejected();
    test_art_heap_ranges();
    test_malformed_lines_rejected();
    printf("art_implicit_null_parse_test: ALL PASSED\n");
    return 0;
}
