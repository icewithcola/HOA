/*
 * text_evict_test.c -- host test for hoa_text_render.c glyph-cache index.
 *
 * Drives the REAL hoa_text_glyph_mask()/hoa_text_glyph_mask_family() API with a
 * registered TrueType font and more distinct codepoints than the 2048-entry
 * glyph cache, forcing eviction (the old backward-shift delete spun forever at
 * the first eviction).  SIGALRM guards against a hang.
 */
#include <assert.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "hoa_text_render.h"

static void on_alarm(int s) {
    (void)s;
    static const char m[] = "HANG: glyph cache eviction did not terminate\n";
    (void)!write(2, m, sizeof(m) - 1);
    _exit(42);
}

int main(int argc, char **argv) {
    signal(SIGALRM, on_alarm);
    alarm(60);
    const char *font = argc > 1 ? argv[1] : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    FILE *f = fopen(font, "rb");
    if (!f) { fprintf(stderr, "no font %s\n", font); return 2; }
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *data = malloc((size_t)n);
    assert(fread(data, 1, (size_t)n, f) == (size_t)n);
    fclose(f);

    hoa_text_register_font_buffer("TestFont", data, (size_t)n, 0);

    HoaGlyphMask m;
    /* Paint distinct glyphs from the BMP CJK Unified Ideographs block, which
     * any CJK font covers densely, until more than 2048 entries have been
     * rasterized -> forces cache evictions on a 2048-slot glyph cache. */
    int ok = 0;
    for (uint32_t cp = 0x4E00; cp < 0x9FFF && ok < 2600; cp++) {
        if (hoa_text_glyph_mask_family(cp, 24.0, 400, 0, "TestFont", &m)) ok++;
    }
    printf("distinct glyph lookups ok=%d\n", ok);
    assert(ok > 2048);

    /* Re-lookup a spread of early + late codepoints (still ~consistent). */
    for (uint32_t cp = 0x4E00; cp < 0x9FFF; cp += 13) {
        (void)hoa_text_glyph_mask(cp, 24.0, 400, 0, &m);
    }

    /* Mixed sizes/weights/slants/families: more evictions. */
    for (uint32_t cp = 0x4E00; cp < 0x4E00 + 2600; cp++) {
        (void)hoa_text_glyph_mask_family(cp, (cp & 1) ? 28.0 : 20.0,
                                         (cp & 2) ? 700 : 400, (cp & 4) ? 1 : 0,
                                         (cp & 8) ? "TestFont" : NULL, &m);
    }
    hoa_text_reset();
    printf("text_evict_test: ALL PASSED\n");
    return 0;
}
