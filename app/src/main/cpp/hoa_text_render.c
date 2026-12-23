/*
 * hoa_text_render.c -- FreeType-backed glyph rasterization for HOA's
 * OH_Drawing_TypographyPaint.
 *
 * HOA's native_drawing_stubs.c implements the OH_Drawing_Typography object
 * model (text style state, greedy line layout, metrics) but has no font
 * engine, so OH_Drawing_TypographyPaint used to be a no-op and text was
 * invisible.  This file adds a small FreeType bridge:
 *
 *   - font lookup: buffers registered by the HAP through
 *     OH_Drawing_RegisterFontBuffer() take priority; otherwise a system font
 *     (NotoSansCJK-Regular.ttc for CJK coverage, Roboto for Latin) is used.
 *   - glyph rasterization: FT_Load_Char + FT_Render_Glyph(NORMAL) produce an
 *     8-bit coverage mask per glyph (cached per (codepoint, size, weight)).
 *   - outline extraction: the same glyph can be returned as path verbs/points
 *     so a foreign (ArkUI-X Rosen) canvas can fill it through the existing
 *     hoa_rosen_attach_brush + hoa_rosen_draw_path path.
 *
 * Font size is expressed in canvas units (which are pixels in ArkUI-X's
 * Rosen canvas and in HOA's bitmap canvases alike).
 */

#include "hoa_text_render.h"

#include <dlfcn.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __ANDROID__
#include <android/log.h>
#define HOA_TR_TAG "HOA-TEXT"
#define TRLOG(...) __android_log_print(ANDROID_LOG_DEBUG, HOA_TR_TAG, __VA_ARGS__)
#else
#define TRLOG(...) ((void)0)
#endif

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_BITMAP_H
#include FT_SYNTHESIS_H
#include FT_COLOR_H

static bool hoa_text_debug_enabled(void);
static void hoa_text_selftest_locked(void);
static void hoa_text_maybe_selftest_locked(void);


/* ── font registry ─────────────────────────────────────────────────────── */

#define HOA_MAX_FONT_BUFS 16
#define HOA_MAX_FONT_PATHS 16
#define HOA_GLYPH_CACHE_SIZE 2048

typedef struct {
    char *family;        /* NULL = default */
    uint8_t *data;       /* owned if copied */
    size_t len;
    int index;
    FT_Face face;        /* cached face opened from `data` (lazy) */
} HoaFontBuf;

typedef struct {
    char *family;
    char *path;
    int index;
    FT_Face face;        /* cached face opened from `path` (lazy) */
} HoaFontPath;

typedef struct {
    uint32_t codepoint;
    double sizePx;
    int32_t weight;
    int32_t slant;
    const void *face_key;   /* FT_Face the glyph was rasterized from */
    /* bitmap */
    int width, height;
    int left, top;       /* bitmap rect offset from pen origin */
    int pitch;
    uint8_t *alpha;      /* coverage or premultiplied BGRA pixels */
    double advanceX;     /* px */
    bool is_color;
    bool valid;
} HoaGlyphEntry;

static pthread_mutex_t g_ft_lock = PTHREAD_MUTEX_INITIALIZER;
static FT_Library g_ft_lib = NULL;
static bool g_ft_tried = false;

/* Faces: one per font source, opened lazily.  `FT_Face`s live until reset. */
static FT_Face g_face_cjk = NULL;      /* NotoSansCJK-Regular.ttc */
static FT_Face g_face_latin = NULL;    /* Roboto-Regular.ttf */
static FT_Face g_face_emoji = NULL;    /* not used for now */

static HoaFontBuf g_font_bufs[HOA_MAX_FONT_BUFS];
static int g_font_buf_count = 0;
static HoaFontPath g_font_paths[HOA_MAX_FONT_PATHS];
static int g_font_path_count = 0;

static HoaGlyphEntry g_glyph_cache[HOA_GLYPH_CACHE_SIZE];
static int g_glyph_cache_next = 0;

/* O(1) open-addressing index over g_glyph_cache.  Every painted glyph used to
 * linearly scan all 2048 entries (and again after rasterizing); text-heavy
 * pages pay that per glyph per frame.  Slots hold (entry index + 1), 0 = empty.
 * Deletion uses backward-shift so probe chains stay intact. */
#define HOA_GLYPH_INDEX_SIZE 4096u
static uint16_t g_glyph_index[HOA_GLYPH_INDEX_SIZE];

static void glyph_entry_free(HoaGlyphEntry *e)
{
    if (!e) return;
    free(e->alpha);
    memset(e, 0, sizeof(*e));
}

static inline uint32_t glyph_key_hash(uint32_t cp, double sizePx, int weight,
                                      int slant, const void *face_key)
{
    uint64_t h = (uint64_t)cp * 0x9E3779B97F4A7C15ull;
    uint64_t sz;
    memcpy(&sz, &sizePx, sizeof(sz));
    h ^= sz * 0xBF58476D1CE4E5B9ull;
    h ^= ((uint64_t)(uint32_t)weight << 32) ^ (uint64_t)(uint32_t)slant;
    h *= 0x94D049BB133111EBull;
    h ^= (uint64_t)(uintptr_t)face_key * 0xD6E8FEB86659FD93ull;
    h ^= h >> 29;
    return (uint32_t)h;
}

static void glyph_index_clear_locked(void)
{
    memset(g_glyph_index, 0, sizeof(g_glyph_index));
}

static inline bool glyph_entry_matches(const HoaGlyphEntry *e, uint32_t cp,
                                       double sizePx, int weight, int slant,
                                       const void *face_key)
{
    return e->valid && e->codepoint == cp && e->sizePx == sizePx &&
           e->weight == weight && e->slant == slant && e->face_key == face_key;
}

static HoaGlyphEntry *glyph_cache_find_locked(uint32_t cp, double sizePx, int weight,
                                              int slant, const void *face_key)
{
    uint32_t mask = HOA_GLYPH_INDEX_SIZE - 1u;
    uint32_t i = glyph_key_hash(cp, sizePx, weight, slant, face_key) & mask;
    for (uint32_t probe = 0; probe < HOA_GLYPH_INDEX_SIZE; probe++) {
        uint16_t slot = g_glyph_index[i];
        if (slot == 0) return NULL;
        HoaGlyphEntry *e = &g_glyph_cache[slot - 1];
        if (glyph_entry_matches(e, cp, sizePx, weight, slant, face_key)) return e;
        i = (i + 1u) & mask;
    }
    return NULL;
}

/* Backward-shift delete of the index slot pointing at `e` (if present).
 *
 * Standard terminating variant: scan the remainder of the probe cluster,
 * moving each entry that can legally live in the hole (its home lies on the
 * cyclic path home..hole), and stop at the first empty slot.  `j` advances on
 * every iteration, so the loop can only end at an empty slot - the index is
 * never more than half full (2048 entries in 4096 slots), so an empty slot
 * always exists. */
static void glyph_index_remove_locked(const HoaGlyphEntry *e)
{
    uint32_t mask = HOA_GLYPH_INDEX_SIZE - 1u;
    uint16_t want = (uint16_t)((e - g_glyph_cache) + 1);
    uint32_t hole = glyph_key_hash(e->codepoint, e->sizePx, e->weight, e->slant,
                                   e->face_key) & mask;
    for (uint32_t probe = 0; probe < HOA_GLYPH_INDEX_SIZE; probe++) {
        uint16_t slot = g_glyph_index[hole];
        if (slot == 0) return;
        if (slot == want) break;
        hole = (hole + 1u) & mask;
    }
    uint32_t j = (hole + 1u) & mask;
    for (uint32_t n = 0; n < HOA_GLYPH_INDEX_SIZE; n++) {
        uint16_t slot = g_glyph_index[j];
        if (slot == 0) break;
        const HoaGlyphEntry *ce = &g_glyph_cache[slot - 1];
        uint32_t home = glyph_key_hash(ce->codepoint, ce->sizePx, ce->weight,
                                       ce->slant, ce->face_key) & mask;
        /* The entry at j can fill the hole iff the hole is on its probe path,
         * i.e. home <= hole < j cyclically. */
        if (((hole - home) & mask) < ((j - home) & mask)) {
            g_glyph_index[hole] = slot;
            hole = j;
        }
        j = (j + 1u) & mask;
    }
    g_glyph_index[hole] = 0;
}

static void glyph_index_insert_locked(HoaGlyphEntry *e)
{
    uint32_t mask = HOA_GLYPH_INDEX_SIZE - 1u;
    uint32_t i = glyph_key_hash(e->codepoint, e->sizePx, e->weight, e->slant, e->face_key) & mask;
    while (g_glyph_index[i] != 0) i = (i + 1u) & mask;
    g_glyph_index[i] = (uint16_t)((e - g_glyph_cache) + 1);
}

static void glyph_cache_invalidate_all_locked(void)
{
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) glyph_entry_free(&g_glyph_cache[i]);
    g_glyph_cache_next = 0;
    glyph_index_clear_locked();
}

static void reset_faces_locked(void)
{
    if (g_face_cjk) { FT_Done_Face(g_face_cjk); g_face_cjk = NULL; }
    if (g_face_latin) { FT_Done_Face(g_face_latin); g_face_latin = NULL; }
    if (g_face_emoji) { FT_Done_Face(g_face_emoji); g_face_emoji = NULL; }
    for (int i = 0; i < g_font_buf_count; i++) {
        if (g_font_bufs[i].face) {
            FT_Done_Face(g_font_bufs[i].face);
            g_font_bufs[i].face = NULL;
        }
    }
    for (int i = 0; i < g_font_path_count; i++) {
        if (g_font_paths[i].face) {
            FT_Done_Face(g_font_paths[i].face);
            g_font_paths[i].face = NULL;
        }
    }
}

/* Default-family face memo: codepoint -> face chosen by select_face_locked.
 * Without this, every glyph picks its face by walking all HAP-registered
 * fonts and calling FT_Get_Char_Index on each system face.  The table is
 * flushed whenever the registry changes (register_* / reset). */
#define HOA_FACE_MEMO_SIZE 1024
#define HOA_FACE_MEMO_MASK (HOA_FACE_MEMO_SIZE - 1)
struct HoaFaceMemo { uint32_t cp; FT_Face face; };
static struct HoaFaceMemo g_face_memo[HOA_FACE_MEMO_SIZE];

static void face_memo_flush_locked(void)
{
    memset(g_face_memo, 0, sizeof(g_face_memo));
}

static FT_Face face_memo_lookup(uint32_t cp)
{
    struct HoaFaceMemo *slot = &g_face_memo[cp & HOA_FACE_MEMO_MASK];
    return (slot->cp == cp && slot->face) ? slot->face : NULL;
}

static void face_memo_store(uint32_t cp, FT_Face face)
{
    struct HoaFaceMemo *slot = &g_face_memo[cp & HOA_FACE_MEMO_MASK];
    slot->cp = cp;
    slot->face = face;
}
static bool ensure_ft_locked(void)
{
    if (g_ft_tried) return g_ft_lib != NULL;
    g_ft_tried = true;
    if (FT_Init_FreeType(&g_ft_lib) != 0) {
        g_ft_lib = NULL;
        return false;
    }
    return true;
}

/* Pick the best face that actually contains `cp`.  Prefer a HAP-registered
 * font buffer (it usually carries the app's brand font and CJK glyphs),
 * then NotoSansCJK, then Roboto. */
static FT_Face open_face_from_memory(const uint8_t *data, size_t len, int index)
{
    FT_Face face = NULL;
    if (!g_ft_lib || !data || len == 0) return NULL;
    if (FT_New_Memory_Face(g_ft_lib, data, (FT_Long)len, index, &face) != 0) {
        return NULL;
    }
    return face;
}

static FT_Face open_face_from_file(const char *path, int index)
{
    FT_Face face = NULL;
    if (!g_ft_lib || !path || !path[0]) return NULL;
    if (FT_New_Face(g_ft_lib, path, index, &face) != 0) {
        return NULL;
    }
    return face;
}

/* Find the face index of the Simplified Chinese (SC) face inside a CJK
 * collection (.ttc/.otc).  Falls back to 0 when the file is a plain font or
 * no SC face can be identified. */
static int cjk_sc_face_index(const char *path)
{
    if (!path || !path[0]) return 0;
    /* Fast path: Google/Android Noto CJK collections are always
     * JP, KR, SC, TC, HK -> SC is index 2.  Verify the face name once so a
     * differently-ordered collection still works. */
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (strstr(base, "Noto") && strstr(base, "CJK")) {
        int count = 0;
        /* Probe up to 8 faces for the SC face by postscript/family name. */
        for (int idx = 0; idx < 8; idx++) {
            FT_Face probe = NULL;
            if (FT_New_Face(g_ft_lib, path, idx, &probe) != 0) break;
            count++;
            const char *fam = probe->family_name;
            bool is_sc = fam && strstr(fam, "CJK SC");
            if (hoa_text_debug_enabled()) {
                TRLOG("cjk probe %s idx=%d family=%s", base, idx, fam ? fam : "(null)");
            }
            FT_Done_Face(probe);
            if (is_sc) {
                if (hoa_text_debug_enabled()) TRLOG("cjk SC face selected: %s idx=%d", base, idx);
                return idx;
            }
        }
        return count > 2 ? 2 : 0;
    }
    return 0;
}

/* Lazily open the *buffer-registered* font (if any) and the system fonts. */
static void ensure_faces_locked(void)
{
    if (!g_ft_lib) return;
    if (!g_face_latin) {
        const char *cands[] = {
            "/system/fonts/Roboto-Regular.ttf",
            "/system/fonts/DroidSans.ttf",
            "/system/fonts/NotoSans-Regular.ttf",
            NULL
        };
        for (int i = 0; cands[i] && !g_face_latin; i++) {
            g_face_latin = open_face_from_file(cands[i], 0);
        }
    }
    if (!g_face_emoji) {
        const char *cands[] = {
            "/system/fonts/NotoColorEmoji.ttf",
            "/system/fonts/NotoColorEmojiFlags.ttf",
            NULL
        };
        for (int i = 0; cands[i] && !g_face_emoji; i++) {
            g_face_emoji = open_face_from_file(cands[i], 0);
        }
        if (g_face_emoji && hoa_text_debug_enabled()) {
            TRLOG("emoji face opened: %s color=%d", g_face_emoji->family_name ?
                  g_face_emoji->family_name : "(null)", FT_HAS_COLOR(g_face_emoji) ? 1 : 0);
        }
    }
    if (!g_face_cjk) {
        /* NotoSansCJK-Regular.ttc is an OpenType/CFF collection; face 0 is
         * typically Japanese, face 2 Simplified Chinese.  Prefer SC if the
         * collection exposes it; otherwise fall back to index 0. */
        const char *cands[] = {
            "/system/fonts/NotoSansCJK-Regular.ttc",
            "/system/fonts/NotoSerifCJK-Regular.ttc",
            NULL
        };
        for (int i = 0; cands[i] && !g_face_cjk; i++) {
            /* Android's fonts.xml maps zh-Hans -> index 2 of
             * NotoSansCJK-Regular.ttc (Noto Sans CJK SC).  Index 0 is the
             * Japanese face (JP glyph variants), which must not be used for
             * Simplified Chinese UI text. */
            int sc_index = cjk_sc_face_index(cands[i]);
            g_face_cjk = open_face_from_file(cands[i], sc_index);
            if (g_face_cjk && hoa_text_debug_enabled()) {
                TRLOG("system CJK face opened: %s idx=%d family=%s", cands[i], sc_index,
                      g_face_cjk->family_name ? g_face_cjk->family_name : "(null)");
            }
        }
    }
}

static bool face_has_char(FT_Face face, uint32_t cp)
{
    if (!face) return false;
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
    return gi != 0;
}

/* Unicode default-ignorable / zero-width codepoints.  Editors insert these
 * (most commonly ZWSP U+200B) to create line-break opportunities inside
 * hashtags and URLs; no font has a glyph for them and they must advance the
 * pen by exactly zero, otherwise every following character is shifted right
 * by a phantom inter-character gap (example "#example" rendered as
 * "# e x a m p l e"). */
bool hoa_text_is_zero_width(uint32_t cp)
{
    if (cp < 0x034F) return false;
    /* Combining marks have their own (zero-advance) glyph; leave them alone. */
    switch (cp) {
        case 0x034F:  /* COMBINING GRAPHEME JOINER */
        case 0x061C:  /* ARABIC LETTER MARK */
        case 0x115F:  /* HANGUL CHOSEONG FILLER */
        case 0x1160:  /* HANGUL JUNGSEONG FILLER */
        case 0x17B4:  /* KHMER VOWEL INHERENT AQ */
        case 0x17B5:  /* KHMER VOWEL INHERENT AA */
        case 0x3164:  /* HANGUL FILLER */
        case 0xFFA0:  /* HALFWIDTH HANGUL FILLER */
            return true;
        default:
            break;
    }
    if (cp >= 0x180B && cp <= 0x180E) return true;  /* MONGOLIAN free variation selectors + vowel separator */
    if (cp >= 0x200B && cp <= 0x200F) return true;  /* ZWSP, ZWNJ, ZWJ, LRM, RLM */
    if (cp >= 0x202A && cp <= 0x202E) return true;  /* bidi embedding / override controls */
    if (cp >= 0x2060 && cp <= 0x206F) return true;  /* word joiner, invisible operators, bidi isolates */
    if (cp == 0xFEFF) return true;                  /* BOM / ZWNBSP */
    if (cp >= 0xFE00 && cp <= 0xFE0F) return true;  /* variation selectors 1-16 */
    if (cp >= 0xFFF0 && cp <= 0xFFF8) return true;  /* unassigned specials */
    if (cp >= 0x1BCA0 && cp <= 0x1BCA3) return true; /* shorthand format controls */
    if (cp >= 0x1D173 && cp <= 0x1D17A) return true; /* musical symbol format controls */
    if (cp >= 0xE0000 && cp <= 0xE0FFF) return true; /* tags + variation selectors supplement */
    return false;
}

static bool face_has_char(FT_Face face, uint32_t cp);

/* Return a lazily-opened face for a registered font path, or NULL. */
static FT_Face ensure_path_face_locked(HoaFontPath *fp)
{
    if (!fp || !fp->path || !fp->path[0]) return NULL;
    if (!fp->face) {
        fp->face = open_face_from_file(fp->path, fp->index);
    }
    return fp->face;
}

/* Does a registered family name match the requested family?  Font families
 * from the HAP can be exact names, aliases or comma-separated fallbacks. */
static bool family_matches(const char *reg_family, const char *want_family)
{
    if (!reg_family || !reg_family[0] || !want_family || !want_family[0]) return false;
    if (strcmp(reg_family, want_family) == 0) return true;
    /* case-insensitive compare */
    const char *a = reg_family, *b = want_family;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca = (char)(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z') cb = (char)(cb - 'A' + 'a');
        if (ca != cb) return false;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

/* Return the face to use for `cp`.  Registered HAP font buffers and font
 * files are tried first (preferring a requested family), then the CJK and
 * Latin system faces. */
static FT_Face select_face_scan_locked(uint32_t cp, const char *family)
{
    /* 1. A HAP-registered family that matches the requested family. */
    if (family && family[0]) {
        for (int i = 0; i < g_font_buf_count; i++) {
            HoaFontBuf *fb = &g_font_bufs[i];
            if (!fb->data || fb->len == 0) continue;
            if (!family_matches(fb->family, family)) continue;
            if (!fb->face) {
                FT_Face f = NULL;
                if (FT_New_Memory_Face(g_ft_lib, fb->data, (FT_Long)fb->len,
                                       fb->index, &f) != 0) {
                    continue;
                }
                fb->face = f;
            }
            if (face_has_char(fb->face, cp)) {
                if (hoa_text_debug_enabled()) {
                    static int lc;
                    if (lc++ < 16) TRLOG("face: family '%s' -> registered buffer '%s' (cp U+%04X)",
                                          family, fb->family ? fb->family : "(null)", cp);
                }
                return fb->face;
            }
        }
        for (int i = 0; i < g_font_path_count; i++) {
            HoaFontPath *fp = &g_font_paths[i];
            if (!family_matches(fp->family, family)) continue;
            FT_Face f = ensure_path_face_locked(fp);
            if (f && face_has_char(f, cp)) {
                if (hoa_text_debug_enabled()) {
                    static int lp;
                    if (lp++ < 16) TRLOG("face: family '%s' -> registered path '%s'",
                                          family, fp->path ? fp->path : "(null)");
                }
                return f;
            }
        }
    }
    /* 2. Any HAP-registered font buffer (in registration order). */
    for (int i = 0; i < g_font_buf_count; i++) {
        HoaFontBuf *fb = &g_font_bufs[i];
        if (!fb->data || fb->len == 0) continue;
        if (!fb->face) {
            FT_Face f = NULL;
            if (FT_New_Memory_Face(g_ft_lib, fb->data, (FT_Long)fb->len,
                                   fb->index, &f) != 0) {
                continue;
            }
            fb->face = f;
        }
        if (face_has_char(fb->face, cp)) return fb->face;
    }
    /* 3. Any HAP-registered font file (in registration order). */
    for (int i = 0; i < g_font_path_count; i++) {
        HoaFontPath *fp = &g_font_paths[i];
        FT_Face f = ensure_path_face_locked(fp);
        if (f && face_has_char(f, cp)) return f;
    }
    if (hoa_text_debug_enabled()) {
        static int logged_miss;
        if (family && family[0] && logged_miss < 8) {
            TRLOG("family '%s' not registered; falling back (bufs=%d paths=%d)",
                  family, g_font_buf_count, g_font_path_count);
            logged_miss++;
        }
    }
    /* 4. System fonts: emoji (COLR color) first for emoji codepoints,
     *    then CJK (SC face) then Latin. */
    if (g_face_emoji && g_face_emoji != g_face_cjk &&
        face_has_char(g_face_emoji, cp)) {
        bool is_emoji_cp = (cp >= 0x1F000) || (cp >= 0x2600 && cp <= 0x27BF) ||
                           (cp >= 0xFE00 && cp <= 0xFE0F) || cp == 0x200D;
        if (is_emoji_cp) {
            if (hoa_text_debug_enabled()) {
                static int le;
                if (le++ < 8) TRLOG("face: U+%04X -> emoji %s (color=%d)", cp,
                                    g_face_emoji->family_name ? g_face_emoji->family_name : "(null)",
                                    FT_HAS_COLOR(g_face_emoji) ? 1 : 0);
            }
            return g_face_emoji;
        }
    }
    if (g_face_cjk && face_has_char(g_face_cjk, cp)) {
        if (hoa_text_debug_enabled()) {
            static int ls;
            if (ls++ < 8) TRLOG("face: U+%04X -> system CJK %s",
                                 cp, g_face_cjk->family_name ? g_face_cjk->family_name : "(null)");
        }
        return g_face_cjk;
    }
    if (g_face_latin && face_has_char(g_face_latin, cp)) return g_face_latin;
    if (g_face_cjk) return g_face_cjk;
    if (g_face_latin) return g_face_latin;
    return NULL;
}

/* Face selection with a per-codepoint memo for the default (no requested
 * family) path.  select_face_scan_locked() walks all registered fonts and
 * calls FT_Get_Char_Index on each system face, which is pure per-glyph cost
 * once the glyph cache is warm. */
static FT_Face select_face_locked(uint32_t cp, const char *family)
{
    ensure_faces_locked();
    if (family && family[0]) return select_face_scan_locked(cp, family);
    FT_Face memo = face_memo_lookup(cp);
    if (memo) return memo;
    FT_Face face = select_face_scan_locked(cp, NULL);
    if (face) face_memo_store(cp, face);
    return face;
}

/* ── public registration ───────────────────────────────────────────────── */

void hoa_text_register_font_buffer(const char *family, const uint8_t *data,
                                   size_t len, int index)
{
    if (!data || len == 0) return;
    if (hoa_text_debug_enabled()) {
        TRLOG("register_font_buffer family=%s len=%zu index=%d",
              family ? family : "(null)", len, index);
    }
    pthread_mutex_lock(&g_ft_lock);
    if (g_font_buf_count < HOA_MAX_FONT_BUFS) {
        /* replace an existing registration with the same family */
        HoaFontBuf *dst = NULL;
        for (int i = 0; i < g_font_buf_count; i++) {
            if ((g_font_bufs[i].family == NULL && family == NULL) ||
                (g_font_bufs[i].family && family && strcmp(g_font_bufs[i].family, family) == 0)) {
                dst = &g_font_bufs[i];
                break;
            }
        }
        if (!dst) dst = &g_font_bufs[g_font_buf_count++];
        if (dst->face) { FT_Done_Face(dst->face); dst->face = NULL; }
        free(dst->family);
        free(dst->data);
        memset(dst, 0, sizeof(*dst));
        dst->family = family ? strdup(family) : NULL;
        dst->data = (uint8_t *)malloc(len);
        if (!dst->data) { memset(dst, 0, sizeof(*dst)); pthread_mutex_unlock(&g_ft_lock); return; }
        memcpy(dst->data, data, len);
        dst->len = len;
        dst->index = index;
        /* Invalidate cached glyphs that may have come from an older font. */
        glyph_cache_invalidate_all_locked();
        face_memo_flush_locked();
    }
    pthread_mutex_unlock(&g_ft_lock);
}

void hoa_text_register_font_path(const char *family, const char *path)
{
    if (!path || !path[0]) return;
    if (hoa_text_debug_enabled()) {
        TRLOG("register_font_path family=%s path=%s", family ? family : "(null)", path);
    }
    pthread_mutex_lock(&g_ft_lock);
    if (g_font_path_count < HOA_MAX_FONT_PATHS) {
        HoaFontPath *dst = &g_font_paths[g_font_path_count++];
        dst->family = family ? strdup(family) : NULL;
        dst->path = strdup(path);
        dst->index = 0;
        face_memo_flush_locked();
    }
    pthread_mutex_unlock(&g_ft_lock);
}

void hoa_text_reset(void)
{
    pthread_mutex_lock(&g_ft_lock);
    reset_faces_locked();
    glyph_cache_invalidate_all_locked();
    face_memo_flush_locked();
    for (int i = 0; i < g_font_buf_count; i++) {
        free(g_font_bufs[i].family);
        free(g_font_bufs[i].data);
    }
    memset(g_font_bufs, 0, sizeof(g_font_bufs));
    g_font_buf_count = 0;
    for (int i = 0; i < g_font_path_count; i++) {
        free(g_font_paths[i].family);
        free(g_font_paths[i].path);
    }
    memset(g_font_paths, 0, sizeof(g_font_paths));
    g_font_path_count = 0;
    pthread_mutex_unlock(&g_ft_lock);
}

/* Debug switch: file /data/user/0/app.hackeris.hoa/files/hoa_text_debug
 * enables verbose HOA-TEXT logs (face selection, SC index, run styles). */
int hoa_text_debug_on(void)
{
    return hoa_text_debug_enabled() ? 1 : 0;
}

void hoa_text_layout_log(const char *text, size_t len, double maxWidth,
                         int32_t maxLines, size_t n, double layoutHeight,
                         double lineH, double ascent, double descent)
{
    if (!hoa_text_debug_enabled()) return;
    /* log first 48 bytes of UTF-8 text, escaped-ish by replacing newlines */
    char preview[64];
    size_t take = len < sizeof(preview) - 1 ? len : sizeof(preview) - 1;
    for (size_t i = 0; i < take; i++) {
        char c = text ? text[i] : 0;
        preview[i] = (c == '\n' || c == '\r') ? ' ' : c;
    }
    preview[take] = 0;
    TRLOG("layout lines=%zu layoutH=%.1f lineH=%.1f asc=%.1f desc=%.1f "
          "maxW=%.1f maxLines=%d len=%zu text='%s'",
          n, layoutHeight, lineH, ascent, descent, maxWidth, (int)maxLines,
          len, preview);
}

static bool hoa_text_debug_enabled(void)
{
    static int cached = -1;
    if (cached >= 0) return cached != 0;
    cached = 0;
    FILE *f = fopen("/data/user/0/app.hackeris.hoa/files/hoa_text_debug", "r");
    if (f) { cached = 1; fclose(f); }
    return cached != 0;
}

/* ── glyph cache ───────────────────────────────────────────────────────── */

static HoaGlyphEntry *glyph_cache_slot_locked(void)
{
    /* Prefer an unused slot, otherwise overwrite round-robin. */
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) {
        if (!g_glyph_cache[i].valid) return &g_glyph_cache[i];
    }
    HoaGlyphEntry *e = &g_glyph_cache[g_glyph_cache_next];
    g_glyph_cache_next = (g_glyph_cache_next + 1) % HOA_GLYPH_CACHE_SIZE;
    glyph_index_remove_locked(e);
    glyph_entry_free(e);
    return e;
}


/* ── COLR v0 layered color glyph compositor ───────────────────────────────
 * Android's /system/fonts/NotoColorEmoji.ttf is a COLR/CPAL glyph-collection
 * font (not CBDT/sbix): its base glyph is an empty outline and the visible
 * emoji is drawn as a stack of solid-colored outline layers.  FreeType's
 * FT_Render_Glyph therefore yields a 0x0 bitmap for the base glyph.  Iterate
 * the layers ourselves and composite them into one premultiplied BGRA bitmap
 * so emoji render as real color glyphs. */

typedef struct {
    int x, y;                 /* offset within the composited bitmap */
    int w, h;
    const uint8_t *cov;       /* 8-bit coverage */
    int pitch;
    uint32_t argb;            /* straight (non-premultiplied) layer color */
} HoaColrLayer;

static bool hoa_face_is_colr(FT_Face face, FT_UInt base_glyph)
{
    FT_LayerIterator it;
    it.p = NULL;
    FT_UInt lgi = 0, lci = 0;
    return FT_Get_Color_Glyph_Layer(face, base_glyph, &lgi, &lci, &it) != 0;
}

/* Composite COLR layers of `base_glyph` into an entry. Returns true when the
 * glyph is a COLR glyph (even if no layer rendered). */
static bool hoa_rasterize_colr_locked(FT_Face face, FT_UInt base_glyph, double sizePx,
                                      int32_t weight, int32_t slant, HoaGlyphEntry *e)
{
    (void)sizePx; (void)weight; (void)slant;
    FT_LayerIterator it;
    it.p = NULL;
    FT_UInt layer_gi = 0, layer_ci = 0;
    if (!FT_Get_Color_Glyph_Layer(face, base_glyph, &layer_gi, &layer_ci, &it))
        return false;

    FT_Color *palette = NULL;
    if (FT_Palette_Select(face, 0, &palette) != 0) palette = NULL;

    enum { MAX_LAYERS = 256 };
    HoaColrLayer layers[MAX_LAYERS];
    uint8_t *cov_bufs[MAX_LAYERS];
    int n = 0;
    memset(layers, 0, sizeof(layers));
    memset(cov_bufs, 0, sizeof(cov_bufs));

    int minX = 0, maxX = 0, minY = 0, maxY = 0;
    bool any = false;

    do {
        if (n >= MAX_LAYERS) break;
        if (layer_gi == 0) continue;
        if (FT_Load_Glyph(face, layer_gi, FT_LOAD_DEFAULT | FT_LOAD_NO_HINTING) != 0)
            continue;
        if (face->glyph->format != FT_GLYPH_FORMAT_OUTLINE &&
            face->glyph->format != FT_GLYPH_FORMAT_BITMAP)
            continue;
        if (face->glyph->format != FT_GLYPH_FORMAT_BITMAP &&
            FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) != 0)
            continue;
        FT_GlyphSlot slot = face->glyph;
        FT_Bitmap *bm = &slot->bitmap;
        if (bm->width == 0 || bm->rows == 0 || !bm->buffer) continue;

        int pitch = (int)bm->width;
        uint8_t *cov = (uint8_t *)malloc((size_t)pitch * (size_t)bm->rows);
        if (!cov) continue;
        for (int y = 0; y < (int)bm->rows; y++) {
            const uint8_t *src;
            if (bm->pitch < 0)
                src = bm->buffer + (size_t)(bm->rows - 1 - y) * (size_t)(-bm->pitch);
            else
                src = bm->buffer + (size_t)y * (size_t)bm->pitch;
            uint8_t *dst = cov + (size_t)y * (size_t)pitch;
            if (bm->pixel_mode == FT_PIXEL_MODE_GRAY) {
                memcpy(dst, src, (size_t)bm->width);
            } else if (bm->pixel_mode == FT_PIXEL_MODE_MONO) {
                for (int x = 0; x < (int)bm->width; x++)
                    dst[x] = ((src[x >> 3] >> (7 - (x & 7))) & 1) ? 255 : 0;
            } else {
                memset(dst, 0, (size_t)bm->width);
            }
        }

        uint32_t argb = 0xFFFFFFFFu;   /* 0xFFFF = text foreground */
        if (layer_ci != 0xFFFF && palette) {
            FT_Color c = palette[layer_ci];
            argb = ((uint32_t)c.alpha << 24) | ((uint32_t)c.red << 16) |
                   ((uint32_t)c.green << 8) | (uint32_t)c.blue;
        }
        HoaColrLayer *L = &layers[n];
        L->x = slot->bitmap_left;
        L->y = slot->bitmap_top;      /* baseline-relative top */
        L->w = (int)bm->width;
        L->h = (int)bm->rows;
        L->cov = cov;
        L->pitch = pitch;
        L->argb = argb;
        cov_bufs[n] = cov;
        n++;

        int l = slot->bitmap_left;
        int r = l + (int)bm->width;
        int top = slot->bitmap_top;
        int bottom = top - (int)bm->rows;
        if (!any) {
            minX = l; maxX = r; minY = top; maxY = bottom; any = true;
        } else {
            if (l < minX) minX = l;
            if (r > maxX) maxX = r;
            if (top > minY) minY = top;
            if (bottom < maxY) maxY = bottom;
        }
    } while (FT_Get_Color_Glyph_Layer(face, base_glyph, &layer_gi, &layer_ci, &it));

    bool ok = false;
    if (any && maxX > minX && minY > maxY) {
        int W = maxX - minX, H = minY - maxY;
        uint8_t *pix = (uint8_t *)calloc((size_t)W * (size_t)H * 4, 1);
        if (pix) {
            for (int i = 0; i < n; i++) {
                HoaColrLayer *L = &layers[i];
                uint32_t a8 = L->argb >> 24;
                uint32_t r8 = (L->argb >> 16) & 0xFF;
                uint32_t g8 = (L->argb >> 8) & 0xFF;
                uint32_t b8 = L->argb & 0xFF;
                for (int y = 0; y < L->h; y++) {
                    int dy = (L->y - y) - maxY;       /* top-down row in bitmap */
                    if (dy < 0 || dy >= H) continue;
                    const uint8_t *crow = L->cov + (size_t)y * (size_t)L->pitch;
                    for (int x = 0; x < L->w; x++) {
                        int dx = L->x + x - minX;
                        if (dx < 0 || dx >= W) continue;
                        uint32_t cov = crow[x];
                        if (!cov) continue;
                        uint32_t sa = (a8 * cov + 127) / 255;         /* 0..255 */
                        uint8_t *p = pix + ((size_t)dy * W + dx) * 4;
                        uint32_t dr = p[2], dg = p[1], db = p[0], da = p[3];
                        /* premultiplied OVER: out = src + dst*(1-sa) */
                        uint32_t inv = 255 - sa;
                        uint32_t orr = (r8 * sa + 127) / 255 + (dr * inv + 127) / 255;
                        uint32_t ogg = (g8 * sa + 127) / 255 + (dg * inv + 127) / 255;
                        uint32_t obb = (b8 * sa + 127) / 255 + (db * inv + 127) / 255;
                        uint32_t oaa = sa + (da * inv + 127) / 255;
                        if (orr > 255) orr = 255;
                        if (ogg > 255) ogg = 255;
                        if (obb > 255) obb = 255;
                        if (oaa > 255) oaa = 255;
                        p[0] = (uint8_t)obb; p[1] = (uint8_t)ogg;
                        p[2] = (uint8_t)orr; p[3] = (uint8_t)oaa;
                    }
                }
            }
            e->width = W;
            e->height = H;
            e->left = minX;
            e->top = minY;
            e->pitch = W * 4;
            e->alpha = pix;
            e->is_color = true;
            ok = true;
        }
    }
    for (int i = 0; i < n; i++) free(cov_bufs[i]);
    return ok;
}



/* ── COLR v1 color-glyph rasterizer ───────────────────────────────────────
 * Android's /system/fonts/NotoColorEmoji.ttf is a COLR version 1 font: a
 * colour glyph is a directed acyclic graph of paint tables (PaintColrLayers,
 * PaintGlyph, PaintSolid, PaintLinearGradient, PaintRadialGradient,
 * PaintTransform / Translate / Scale / Rotate / Skew, PaintComposite,
 * PaintColrGlyph).  FreeType 2.13 exposes the graph through
 * FT_Get_Color_Glyph_Paint / FT_Get_Paint / FT_Get_Paint_Layers /
 * FT_Get_Colorline_Stops but does not rasterize it, so the rendered bitmap for
 * the base glyph is 0x0 and the COLR v0 layer API finds nothing.
 *
 * This is a small software compositor.  Coordinates are kept in font units
 * (y-up) while walking the graph; a PaintGlyph outline is loaded with
 * FT_LOAD_NO_SCALE, transformed through the accumulated 2x3 affine (including
 * the font-unit -> pixel root transform), flipped into bitmap space and
 * rasterized to an 8-bit AA coverage mask which is then filled with a solid
 * colour or a linear/radial gradient and composited (premultiplied BGRA,
 * source-over) into the destination bitmap. */

typedef struct {
    double xx, xy, dx;   /* x' = x*xx + y*xy + dx */
    double yx, yy, dy;   /* y' = x*yx + y*yy + dy */
} HoaAffine;

static void aff_mul(HoaAffine *o, const HoaAffine *a, const HoaAffine *b)
{
    HoaAffine r;
    r.xx = a->xx * b->xx + a->xy * b->yx;
    r.xy = a->xx * b->xy + a->xy * b->yy;
    r.dx = a->xx * b->dx + a->xy * b->dy + a->dx;
    r.yx = a->yx * b->xx + a->yy * b->yx;
    r.yy = a->yx * b->xy + a->yy * b->yy;
    r.dy = a->yx * b->dx + a->yy * b->dy + a->dy;
    *o = r;
}

static void aff_point(const HoaAffine *a, double x, double y, double *ox, double *oy)
{
    *ox = x * a->xx + y * a->xy + a->dx;
    *oy = x * a->yx + y * a->yy + a->dy;
}

typedef struct { double r, g, b, a; } HoaRGBA;   /* straight RGB 0..255, a 0..1 */

static HoaRGBA colr_palette_color(FT_Face face, FT_UInt16 palette_index, double alpha_mul)
{
    HoaRGBA out = { 0, 0, 0, 0 };
    if (alpha_mul < 0) alpha_mul = 0;
    if (alpha_mul > 1) alpha_mul = 1;
    if (palette_index == 0xFFFF) {   /* foreground colour */
        out.a = alpha_mul;
        return out;
    }
    FT_Color *pal = NULL;
    if (FT_Palette_Select(face, 0, &pal) == 0 && pal) {
        FT_Color c = pal[palette_index];
        out.r = c.red; out.g = c.green; out.b = c.blue;
        out.a = (double)c.alpha / 255.0 * alpha_mul;
    }
    return out;
}

static HoaRGBA color_lerp(HoaRGBA a, HoaRGBA b, double t)
{
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    HoaRGBA o;
    o.r = a.r + (b.r - a.r) * t;
    o.g = a.g + (b.g - a.g) * t;
    o.b = a.b + (b.b - a.b) * t;
    o.a = a.a + (b.a - a.a) * t;
    return o;
}

#define HOA_MAX_STOPS 16
typedef struct {
    int n;
    double pos[HOA_MAX_STOPS];
    HoaRGBA col[HOA_MAX_STOPS];
    int extend;
} HoaColorLine;

static int fetch_colorline(FT_Face face, FT_ColorLine *line, HoaColorLine *out)
{
    memset(out, 0, sizeof(*out));
    if (!face || !line) return 0;
    out->extend = (int)line->extend;
    FT_ColorStopIterator it = line->color_stop_iterator;
    it.current_color_stop = 0;
    FT_ColorStop stop;
    int n = 0;
    while (n < HOA_MAX_STOPS && FT_Get_Colorline_Stops(face, &stop, &it)) {
        out->pos[n] = (double)stop.stop_offset / 65536.0;
        out->col[n] = colr_palette_color(face, stop.color.palette_index,
                                         (double)stop.color.alpha / 16384.0);
        n++;
    }
    out->n = n;
    for (int i = 1; i < n; i++) {          /* stable insertion sort by offset */
        double p = out->pos[i]; HoaRGBA c = out->col[i];
        int j = i - 1;
        while (j >= 0 && out->pos[j] > p) {
            out->pos[j + 1] = out->pos[j];
            out->col[j + 1] = out->col[j];
            j--;
        }
        out->pos[j + 1] = p;
        out->col[j + 1] = c;
    }
    return n;
}

static double apply_extend(const HoaColorLine *cl, double t)
{
    if (cl->n < 2) return t;
    double t0 = cl->pos[0], t1 = cl->pos[cl->n - 1];
    double span = t1 - t0;
    if (span <= 1e-9) return t0;
    if (t >= t0 && t <= t1) return t;
    if (cl->extend == 1) {                 /* repeat */
        double k = (t - t0) / span;
        return t0 + (k - floor(k)) * span;
    }
    if (cl->extend == 2) {                 /* reflect */
        double k = (t - t0) / span;
        double f = k - 2.0 * floor(k / 2.0);
        if (f > 1.0) f = 2.0 - f;
        return t0 + f * span;
    }
    return t < t0 ? t0 : t1;
}

static HoaRGBA colorline_eval(const HoaColorLine *cl, double t)
{
    if (cl->n <= 0) { HoaRGBA z = { 0, 0, 0, 0 }; return z; }
    if (cl->n == 1) return cl->col[0];
    t = apply_extend(cl, t);
    if (t <= cl->pos[0]) return cl->col[0];
    if (t >= cl->pos[cl->n - 1]) return cl->col[cl->n - 1];
    for (int i = 0; i + 1 < cl->n; i++) {
        if (t >= cl->pos[i] && t <= cl->pos[i + 1]) {
            double d = cl->pos[i + 1] - cl->pos[i];
            double f = d <= 1e-12 ? 0.0 : (t - cl->pos[i]) / d;
            return color_lerp(cl->col[i], cl->col[i + 1], f);
        }
    }
    return cl->col[cl->n - 1];
}

/* Fill description; geometry expressed in *pixel* space (after the affine) so
 * each destination pixel can be evaluated directly. */
typedef struct {
    int kind;    /* 0 solid, 1 linear, 2 radial */
    HoaRGBA solid;
    HoaColorLine line;
    /* linear: gradient axis a -> b in pixel space (stops 0..1) */
    double ax, ay, bx, by;
    /* radial: circles c0/r0 -> c1/r1 in pixel space */
    double cx0, cy0, r0, cx1, cy1, r1;
} HoaFill;

static HoaRGBA fill_eval(const HoaFill *f, double px, double py)
{
    if (f->kind == 0) return f->solid;
    if (f->kind == 1) {
        double dx = f->bx - f->ax, dy = f->by - f->ay;
        double d2 = dx * dx + dy * dy;
        double t = d2 <= 1e-12 ? 0.0 : ((px - f->ax) * dx + (py - f->ay) * dy) / d2;
        return colorline_eval(&f->line, t);
    }
    if (f->kind == 2) {
        /* two-point radial gradient: solve |p - c(s)| = r(s) */
        double dx = f->cx1 - f->cx0, dy = f->cy1 - f->cy0;
        double dr = f->r1 - f->r0;
        double qx = px - f->cx0, qy = py - f->cy0;
        double A = dx * dx + dy * dy - dr * dr;
        double B = -2.0 * (qx * dx + qy * dy + f->r0 * dr);
        double C = qx * qx + qy * qy - f->r0 * f->r0;
        double t = 0.0;
        if (fabs(A) < 1e-12) {
            t = fabs(B) < 1e-12 ? 0.0 : -C / B;
        } else {
            double disc = B * B - 4.0 * A * C;
            if (disc < 0) disc = 0;
            double sq = sqrt(disc);
            double t1 = (-B + sq) / (2.0 * A);
            double t2 = (-B - sq) / (2.0 * A);
            double r1 = f->r0 + t1 * dr, r2 = f->r0 + t2 * dr;
            double e1 = fabs((qx - t1 * dx) * (qx - t1 * dx) + (qy - t1 * dy) * (qy - t1 * dy) - r1 * r1);
            double e2 = fabs((qx - t2 * dx) * (qx - t2 * dx) + (qy - t2 * dy) * (qy - t2 * dy) - r2 * r2);
            t = e1 <= e2 ? t1 : t2;
        }
        return colorline_eval(&f->line, t);
    }
    HoaRGBA z = { 0, 0, 0, 0 };
    return z;
}

/* Rasterize a y-up pixel-space outline to an 8-bit AA mask.  The returned
 * mask has row 0 = top (max y) and (left, top) measured from the pen origin
 * with y down, matching HoaGlyphEntry's convention. */
static bool rasterize_outline_mask(FT_Library lib, FT_Outline *outline,
                                   int *wOut, int *hOut, int *leftOut, int *topOut,
                                   uint8_t **covOut)
{
    if (outline->n_points <= 0) return false;
    FT_Pos minx = outline->points[0].x, maxx = outline->points[0].x;
    FT_Pos miny = outline->points[0].y, maxy = outline->points[0].y;
    for (int i = 1; i < outline->n_points; i++) {
        FT_Pos x = outline->points[i].x, y = outline->points[i].y;
        if (x < minx) minx = x;
        if (x > maxx) maxx = x;
        if (y < miny) miny = y;
        if (y > maxy) maxy = y;
    }
    int x0 = (int)(minx >> 6) - 1;
    int x1 = (int)(maxx >> 6) + 2;
    int y0 = (int)(miny >> 6) - 1;
    int y1 = (int)(maxy >> 6) + 2;
    int W = x1 - x0, H = y1 - y0;
    if (W <= 0 || H <= 0 || W > 4096 || H > 4096) return false;
    uint8_t *cov = (uint8_t *)calloc((size_t)W * (size_t)H, 1);
    if (!cov) return false;
    FT_Bitmap bm;
    memset(&bm, 0, sizeof(bm));
    bm.width = (unsigned)W;
    bm.rows = (unsigned)H;
    bm.pitch = W;
    bm.buffer = cov;
    bm.pixel_mode = FT_PIXEL_MODE_GRAY;
    bm.num_grays = 256;
    /* FreeType's gray rasterizer writes rows bottom-up for positive pitch, so
     * translate the outline so that yMin lands on the bottom row. */
    FT_Outline_Translate(outline, -(FT_Pos)(x0 << 6), -(FT_Pos)(y0 << 6));
    FT_Raster_Params params;
    memset(&params, 0, sizeof(params));
    params.flags = FT_RASTER_FLAG_AA;
    params.target = &bm;
    FT_Error rerr = FT_Outline_Render(lib, outline, &params);
    if (rerr != 0) {
        if (hoa_text_debug_enabled())
            TRLOG("colrv1: FT_Outline_Render err=%d W=%d H=%d", (int)rerr, W, H);
        free(cov);
        return false;
    }
    *wOut = W; *hOut = H;
    *leftOut = x0;
    *topOut = y1;         /* bitmap_top: top edge above baseline */
    *covOut = cov;
    return true;
}

static inline void bgra_over(uint8_t *dst, double sr, double sg, double sb, double sa)
{
    if (sa <= 0) return;
    double da = dst[3] / 255.0;
    double inv = 1.0 - sa;
    double oa = sa + da * inv;
    double ob = sb * sa + (dst[0] / 255.0) * inv;
    double og = sg * sa + (dst[1] / 255.0) * inv;
    double orr = sr * sa + (dst[2] / 255.0) * inv;
    dst[0] = (uint8_t)lround(fmin(1.0, ob) * 255.0);
    dst[1] = (uint8_t)lround(fmin(1.0, og) * 255.0);
    dst[2] = (uint8_t)lround(fmin(1.0, orr) * 255.0);
    dst[3] = (uint8_t)lround(fmin(1.0, oa) * 255.0);
}

typedef struct {
    FT_Face face;
    FT_Library lib;
    double sizePx;
    int W, H;
    int originX, originY;
    uint8_t *dst;
    int minX, minY, maxX, maxY;
    bool drew;
    int depth;
} HoaColrV1Ctx;

static void colrv1_bounds_add(HoaColrV1Ctx *c, int l, int t, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    int x0 = l, y0 = t, x1 = l + w, y1 = t + h;
    if (!c->drew) {
        c->minX = x0; c->minY = y0; c->maxX = x1; c->maxY = y1;
        c->drew = true;
    } else {
        if (x0 < c->minX) c->minX = x0;
        if (y0 < c->minY) c->minY = y0;
        if (x1 > c->maxX) c->maxX = x1;
        if (y1 > c->maxY) c->maxY = y1;
    }
}

/* Load one COLR glyph outline in font units and transform it to pixel space
 * (y down, relative to the pen origin). */
static FT_Outline *colrv1_transformed_outline(HoaColrV1Ctx *c, FT_UInt glyph_id,
                                              const HoaAffine *aff)
{
    if (FT_Load_Glyph(c->face, glyph_id,
                      FT_LOAD_NO_SCALE | FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0)
        return NULL;
    FT_GlyphSlot slot = c->face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_OUTLINE || slot->outline.n_points <= 0)
        return NULL;
    FT_Outline *o = (FT_Outline *)malloc(sizeof(FT_Outline));
    if (!o) return NULL;
    *o = slot->outline;
    o->points = (FT_Vector *)malloc(sizeof(FT_Vector) * (size_t)o->n_points);
    o->tags = (char *)malloc((size_t)o->n_points);
    o->contours = (short *)malloc(sizeof(short) * (size_t)o->n_contours);
    if (!o->points || !o->tags || !o->contours) {
        free(o->points); free(o->tags); free(o->contours); free(o);
        return NULL;
    }
    memcpy(o->points, slot->outline.points, sizeof(FT_Vector) * (size_t)o->n_points);
    memcpy(o->tags, slot->outline.tags, (size_t)o->n_points);
    memcpy(o->contours, slot->outline.contours, sizeof(short) * (size_t)o->n_contours);
    /* Font units are integers (FT_LOAD_NO_SCALE), so scale by 64 into 26.6
     * output pixels after the affine (which already maps units -> pixels). */
    for (int i = 0; i < o->n_points; i++) {
        double fx = (double)o->points[i].x;
        double fy = (double)o->points[i].y;
        double px, py;
        aff_point(aff, fx, fy, &px, &py);
        o->points[i].x = (FT_Pos)lround(px * 64.0);
        o->points[i].y = (FT_Pos)lround(py * 64.0);
    }
    return o;
}

static void colrv1_fill_glyph(HoaColrV1Ctx *c, FT_UInt glyph_id, const HoaFill *fill,
                              const HoaAffine *aff)
{
    FT_Outline *o = colrv1_transformed_outline(c, glyph_id, aff);
    if (!o) {
        if (hoa_text_debug_enabled()) TRLOG("colrv1: outline fail gid=%u", glyph_id);
        return;
    }
    int lw = 0, lh = 0, ll = 0, lt = 0;
    uint8_t *cov = NULL;
    if (!rasterize_outline_mask(c->lib, o, &lw, &lh, &ll, &lt, &cov)) {
        if (hoa_text_debug_enabled()) TRLOG("colrv1: raster fail gid=%u", glyph_id);
        free(o->points); free(o->tags); free(o->contours);
        free(o);
        return;
    }
    free(o->points); free(o->tags); free(o->contours); free(o);
    int ox = c->originX + ll;          /* dest x of mask left */
    int oy = c->originY - lt;          /* dest y of mask top (lt is bitmap_top) */
    colrv1_bounds_add(c, ox, oy, lw, lh);
    for (int y = 0; y < lh; y++) {
        int dy = oy + y;
        if (dy < 0 || dy >= c->H) continue;
        const uint8_t *crow = cov + (size_t)y * (size_t)lw;
        uint8_t *drow = c->dst + ((size_t)dy * (size_t)c->W) * 4;
        for (int x = 0; x < lw; x++) {
            uint32_t a = crow[x];
            if (!a) continue;
            int dx = ox + x;
            if (dx < 0 || dx >= c->W) continue;
            double qx = (double)(dx - c->originX) + 0.5;   /* pixel space, y up */
            double qy = (double)(c->originY - dy) - 0.5;
            HoaRGBA col = fill_eval(fill, qx, qy);
            double sa = col.a * ((double)a / 255.0);
            if (sa <= 0) continue;
            bgra_over(drow + (size_t)dx * 4, col.r / 255.0, col.g / 255.0,
                      col.b / 255.0, sa);
        }
    }
    free(cov);
}

/* Convert a paint node whose value is a fill (solid / linear / radial) into
 * pixel-space HoaFill using the affine in effect at the glyph site.
 * Transform wrappers around fills are followed recursively. */
static bool colrv1_resolve_fill(HoaColrV1Ctx *c, FT_OpaquePaint opaque,
                                HoaAffine aff, HoaFill *out)
{
    for (int guard = 0; guard < 32; guard++) {
        FT_COLR_Paint p;
        memset(&p, 0, sizeof(p));
        if (!FT_Get_Paint(c->face, opaque, &p)) return false;
        switch (p.format) {
            case FT_COLR_PAINTFORMAT_SOLID:
                out->kind = 0;
                out->solid = colr_palette_color(c->face, p.u.solid.color.palette_index,
                                                (double)p.u.solid.color.alpha / 16384.0);
                return true;
            case FT_COLR_PAINTFORMAT_LINEAR_GRADIENT: {
                HoaColorLine cl;
                fetch_colorline(c->face, &p.u.linear_gradient.colorline, &cl);
                double p0x = (double)p.u.linear_gradient.p0.x / 65536.0;
                double p0y = (double)p.u.linear_gradient.p0.y / 65536.0;
                double p1x = (double)p.u.linear_gradient.p1.x / 65536.0;
                double p1y = (double)p.u.linear_gradient.p1.y / 65536.0;
                double p2x = (double)p.u.linear_gradient.p2.x / 65536.0;
                double p2y = (double)p.u.linear_gradient.p2.y / 65536.0;
                /* orthogonal projection of p1 onto the line through p0
                 * perpendicular to p0->p2 (same as Skia's COLRv1 renderer) */
                double vx = p2x - p0x, vy = p2y - p0y;
                double nx = vy, ny = -vx;
                double nl = nx * nx + ny * ny;
                double proj = nl > 1e-12 ? ((p1x - p0x) * nx + (p1y - p0y) * ny) / nl : 0.0;
                double p3x = p0x + proj * nx, p3y = p0y + proj * ny;
                double t0 = cl.n >= 2 ? cl.pos[0] : 0.0;
                double t1 = cl.n >= 2 ? cl.pos[cl.n - 1] : 1.0;
                double ax, ay, bx, by;
                aff_point(&aff, p0x, p0y, &ax, &ay);
                aff_point(&aff, p3x, p3y, &bx, &by);
                out->kind = 1;
                out->ax = ax + (bx - ax) * t0;
                out->ay = ay + (by - ay) * t0;
                out->bx = ax + (bx - ax) * t1;
                out->by = ay + (by - ay) * t1;
                double span = t1 - t0;
                if (cl.n >= 2 && span > 1e-9) {
                    for (int i = 0; i < cl.n; i++)
                        cl.pos[i] = (cl.pos[i] - t0) / span;
                }
                out->line = cl;
                return true;
            }
            case FT_COLR_PAINTFORMAT_RADIAL_GRADIENT: {
                HoaColorLine cl;
                fetch_colorline(c->face, &p.u.radial_gradient.colorline, &cl);
                double x0 = (double)p.u.radial_gradient.c0.x / 65536.0;
                double y0 = (double)p.u.radial_gradient.c0.y / 65536.0;
                double x1 = (double)p.u.radial_gradient.c1.x / 65536.0;
                double y1 = (double)p.u.radial_gradient.c1.y / 65536.0;
                double r0 = (double)p.u.radial_gradient.r0 / 65536.0;
                double r1 = (double)p.u.radial_gradient.r1 / 65536.0;
                double t0 = cl.n >= 2 ? cl.pos[0] : 0.0;
                double t1 = cl.n >= 2 ? cl.pos[cl.n - 1] : 1.0;
                if (cl.n >= 2) {
                    double span = t1 - t0;
                    if (span > 1e-9) {
                        for (int i = 0; i < cl.n; i++)
                            cl.pos[i] = (cl.pos[i] - t0) / span;
                    }
                    double ddx = x1 - x0, ddy = y1 - y0, ddr = r1 - r0;
                    double nx0 = x0 + ddx * t0, ny0 = y0 + ddy * t0;
                    double nx1 = x0 + ddx * t1, ny1 = y0 + ddy * t1;
                    double nr0 = r0 + ddr * t0, nr1 = r0 + ddr * t1;
                    x0 = nx0; y0 = ny0; x1 = nx1; y1 = ny1;
                    r0 = nr0; r1 = nr1;
                }
                aff_point(&aff, x0, y0, &out->cx0, &out->cy0);
                aff_point(&aff, x1, y1, &out->cx1, &out->cy1);
                double sx = hypot(aff.xx, aff.yx);
                double sy = hypot(aff.xy, aff.yy);
                double sc = (sx + sy) * 0.5;
                out->r0 = r0 * sc;
                out->r1 = r1 * sc;
                out->kind = 2;
                out->line = cl;
                return true;
            }
            case FT_COLR_PAINTFORMAT_TRANSFORM: {
                HoaAffine m;
                m.xx = (double)p.u.transform.affine.xx / 65536.0;
                m.xy = (double)p.u.transform.affine.xy / 65536.0;
                m.dx = (double)p.u.transform.affine.dx / 65536.0;
                m.yx = (double)p.u.transform.affine.yx / 65536.0;
                m.yy = (double)p.u.transform.affine.yy / 65536.0;
                m.dy = (double)p.u.transform.affine.dy / 65536.0;
                aff_mul(&aff, &aff, &m);
                opaque = p.u.transform.paint;
                break;
            }
            case FT_COLR_PAINTFORMAT_TRANSLATE: {
                HoaAffine m = { 1, 0, (double)p.u.translate.dx / 65536.0,
                                0, 1, (double)p.u.translate.dy / 65536.0 };
                aff_mul(&aff, &aff, &m);
                opaque = p.u.translate.paint;
                break;
            }
            case FT_COLR_PAINTFORMAT_SCALE: {
                double sx = (double)p.u.scale.scale_x / 65536.0;
                double sy = (double)p.u.scale.scale_y / 65536.0;
                double cx = (double)p.u.scale.center_x / 65536.0;
                double cy = (double)p.u.scale.center_y / 65536.0;
                HoaAffine m = { sx, 0, cx - sx * cx, 0, sy, cy - sy * cy };
                aff_mul(&aff, &aff, &m);
                opaque = p.u.scale.paint;
                break;
            }
            case FT_COLR_PAINTFORMAT_ROTATE: {
                double ang = (double)p.u.rotate.angle / 65536.0 * M_PI;
                double cx = (double)p.u.rotate.center_x / 65536.0;
                double cy = (double)p.u.rotate.center_y / 65536.0;
                double co = cos(ang), si = sin(ang);
                HoaAffine m = { co, -si, cx - co * cx + si * cy,
                                si,  co, cy - si * cx - co * cy };
                aff_mul(&aff, &aff, &m);
                opaque = p.u.rotate.paint;
                break;
            }
            case FT_COLR_PAINTFORMAT_SKEW: {
                double ax = (double)p.u.skew.x_skew_angle / 65536.0 * M_PI;
                double ay = (double)p.u.skew.y_skew_angle / 65536.0 * M_PI;
                double cx = (double)p.u.skew.center_x / 65536.0;
                double cy = (double)p.u.skew.center_y / 65536.0;
                double tx = tan(ax), ty = tan(ay);
                HoaAffine m = { 1, tx, -tx * cy, ty, 1, -ty * cx };
                aff_mul(&aff, &aff, &m);
                opaque = p.u.skew.paint;
                break;
            }
            default:
                return false;
        }
    }
    return false;
}

static void colrv1_walk(HoaColrV1Ctx *c, FT_OpaquePaint opaque, HoaAffine aff)
{
    if (!opaque.p || c->depth > 64) return;
    c->depth++;
    FT_COLR_Paint p;
    memset(&p, 0, sizeof(p));
    if (!FT_Get_Paint(c->face, opaque, &p)) { c->depth--; return; }
    switch (p.format) {
        case FT_COLR_PAINTFORMAT_COLR_LAYERS: {
            FT_LayerIterator it = p.u.colr_layers.layer_iterator;
            FT_OpaquePaint child;
            while (FT_Get_Paint_Layers(c->face, &it, &child))
                colrv1_walk(c, child, aff);
            break;
        }
        case FT_COLR_PAINTFORMAT_GLYPH: {
            HoaFill fill;
            memset(&fill, 0, sizeof(fill));
            bool rf = colrv1_resolve_fill(c, p.u.glyph.paint, aff, &fill);
            if (rf)
                colrv1_fill_glyph(c, p.u.glyph.glyphID, &fill, &aff);
            break;
        }
        case FT_COLR_PAINTFORMAT_COLR_GLYPH: {
            FT_OpaquePaint root;
            memset(&root, 0, sizeof(root));
            if (FT_Get_Color_Glyph_Paint(c->face, p.u.colr_glyph.glyphID,
                                         FT_COLOR_NO_ROOT_TRANSFORM, &root))
                colrv1_walk(c, root, aff);
            break;
        }
        case FT_COLR_PAINTFORMAT_COMPOSITE: {
            colrv1_walk(c, p.u.composite.backdrop_paint, aff);
            colrv1_walk(c, p.u.composite.source_paint, aff);
            break;
        }
        case FT_COLR_PAINTFORMAT_TRANSFORM: {
            HoaAffine m;
            m.xx = (double)p.u.transform.affine.xx / 65536.0;
            m.xy = (double)p.u.transform.affine.xy / 65536.0;
            m.dx = (double)p.u.transform.affine.dx / 65536.0;
            m.yx = (double)p.u.transform.affine.yx / 65536.0;
            m.yy = (double)p.u.transform.affine.yy / 65536.0;
            m.dy = (double)p.u.transform.affine.dy / 65536.0;
            HoaAffine a2 = aff;
            aff_mul(&a2, &a2, &m);
            colrv1_walk(c, p.u.transform.paint, a2);
            break;
        }
        case FT_COLR_PAINTFORMAT_TRANSLATE: {
            HoaAffine m = { 1, 0, (double)p.u.translate.dx / 65536.0,
                            0, 1, (double)p.u.translate.dy / 65536.0 };
            HoaAffine a2 = aff;
            aff_mul(&a2, &a2, &m);
            colrv1_walk(c, p.u.translate.paint, a2);
            break;
        }
        case FT_COLR_PAINTFORMAT_SCALE: {
            double sx = (double)p.u.scale.scale_x / 65536.0;
            double sy = (double)p.u.scale.scale_y / 65536.0;
            double cx = (double)p.u.scale.center_x / 65536.0;
            double cy = (double)p.u.scale.center_y / 65536.0;
            HoaAffine m = { sx, 0, cx - sx * cx, 0, sy, cy - sy * cy };
            HoaAffine a2 = aff;
            aff_mul(&a2, &a2, &m);
            colrv1_walk(c, p.u.scale.paint, a2);
            break;
        }
        case FT_COLR_PAINTFORMAT_ROTATE: {
            double ang = (double)p.u.rotate.angle / 65536.0 * M_PI;
            double cx = (double)p.u.rotate.center_x / 65536.0;
            double cy = (double)p.u.rotate.center_y / 65536.0;
            double co = cos(ang), si = sin(ang);
            HoaAffine m = { co, -si, cx - co * cx + si * cy,
                            si,  co, cy - si * cx - co * cy };
            HoaAffine a2 = aff;
            aff_mul(&a2, &a2, &m);
            colrv1_walk(c, p.u.rotate.paint, a2);
            break;
        }
        case FT_COLR_PAINTFORMAT_SKEW: {
            double ax = (double)p.u.skew.x_skew_angle / 65536.0 * M_PI;
            double ay = (double)p.u.skew.y_skew_angle / 65536.0 * M_PI;
            double cx = (double)p.u.skew.center_x / 65536.0;
            double cy = (double)p.u.skew.center_y / 65536.0;
            double tx = tan(ax), ty = tan(ay);
            HoaAffine m = { 1, tx, -tx * cy, ty, 1, -ty * cx };
            HoaAffine a2 = aff;
            aff_mul(&a2, &a2, &m);
            colrv1_walk(c, p.u.skew.paint, a2);
            break;
        }
        case FT_COLR_PAINTFORMAT_COLR_LAYERS + 0x100:
        default:
            break;
    }
    c->depth--;
}

/* Rasterize `base_glyph` as a COLR v1 colour glyph at `sizePx` pixels. */
static bool hoa_rasterize_colr_v1_locked(FT_Face face, FT_UInt base_glyph, double sizePx,
                                         HoaGlyphEntry *e)
{
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
    FT_OpaquePaint root;
    memset(&root, 0, sizeof(root));
    if (!FT_Get_Color_Glyph_Paint(face, base_glyph,
                                  FT_COLOR_INCLUDE_ROOT_TRANSFORM, &root)) {
        if (hoa_text_debug_enabled()) TRLOG("colrv1: no root paint gi=%u", base_glyph);
        return false;
    }
    FT_ClipBox clip;
    memset(&clip, 0, sizeof(clip));
    bool haveClip = FT_Get_Color_Glyph_ClipBox(face, base_glyph, &clip) != 0;
    double pxScale = sizePx / (double)(face->units_per_EM ? face->units_per_EM : 1000);
    double bx0, by0, bx1, by1;
    if (haveClip) {
        /* clip box is in 26.6 pixels, y-up */
        bx0 = (double)clip.top_left.x / 64.0;
        bx1 = (double)clip.top_right.x / 64.0;
        by1 = (double)clip.bottom_left.y / 64.0;   /* max y (top) */
        by0 = (double)clip.top_left.y / 64.0;      /* min y (bottom) */
        if (by0 > by1) { double t = by0; by0 = by1; by1 = t; }
    } else {
        bx0 = -0.2 * face->units_per_EM * pxScale;
        bx1 =  1.2 * face->units_per_EM * pxScale;
        by1 =  1.1 * face->units_per_EM * pxScale;
        by0 = -0.3 * face->units_per_EM * pxScale;
    }
    /* pad to absorb AA + rounding */
    int W = (int)ceil(bx1 - bx0) + 8;
    int H = (int)ceil(by1 - by0) + 8;
    if (hoa_text_debug_enabled()) {
        TRLOG("colrv1 box gi=%u W=%d H=%d clip=[%.1f,%.1f,%.1f,%.1f] upem=%d pxScale=%.3f",
              base_glyph, W, H, bx0, by0, bx1, by1, face->units_per_EM, pxScale);
    }
    if (W <= 0 || H <= 0 || W > 2048 || H > 2048) return false;
    /* pixel space used by the rasterizer is y-down relative to the pen origin;
     * we set the dst origin so clip box maps into the bitmap. */
    int originX = (int)lround(-bx0) + 4;
    int originY = (int)lround(by1) + 4;     /* y-up: dst row of baseline */
    uint8_t *dst = (uint8_t *)calloc((size_t)W * (size_t)H * 4, 1);
    if (!dst) return false;

    HoaColrV1Ctx c;
    memset(&c, 0, sizeof(c));
    c.face = face;
    c.lib = g_ft_lib;
    c.sizePx = sizePx;
    c.W = W; c.H = H;
    c.originX = originX; c.originY = originY;
    c.dst = dst;

    /* The root transform from FreeType maps font units -> pixels, y-up.  All
     * geometry (rasterizer and gradients) stays in that y-up pixel space. */
    HoaAffine aff;
    memset(&aff, 0, sizeof(aff));
    aff.xx = 1; aff.yy = 1;

    colrv1_walk(&c, root, aff);

    if (hoa_text_debug_enabled()) {
        TRLOG("colrv1 walk gi=%u drew=%d bounds=[%d,%d,%d,%d] W=%d H=%d clip=%d",
              base_glyph, c.drew ? 1 : 0, c.minX, c.minY, c.maxX, c.maxY, W, H,
              haveClip ? 1 : 0);
    }
    if (!c.drew) { free(dst); return false; }
    int x0 = c.minX < 0 ? 0 : c.minX;
    int y0 = c.minY < 0 ? 0 : c.minY;
    int x1 = c.maxX > W ? W : c.maxX;
    int y1 = c.maxY > H ? H : c.maxY;
    int w = x1 - x0, h = y1 - y0;
    if (w <= 0 || h <= 0) { free(dst); return false; }
    uint8_t *pix = (uint8_t *)malloc((size_t)w * (size_t)h * 4);
    if (!pix) { free(dst); return false; }
    for (int y = 0; y < h; y++) {
        memcpy(pix + (size_t)y * (size_t)(w * 4),
               dst + ((size_t)(y0 + y) * (size_t)W + (size_t)x0) * 4,
               (size_t)w * 4);
    }
    free(dst);
    e->width = w;
    e->height = h;
    e->left = x0 - originX;
    e->top  = originY - y0;
    e->pitch = w * 4;
    e->alpha = pix;
    e->is_color = true;
    return true;
}

/* Rasterize `cp` at `sizePx` assuming g_ft_lock is already held. */
static bool hoa_text_glyph_face_locked(FT_Face face, uint32_t cp, double sizePx,
                                       int32_t weight, int32_t slant, HoaGlyphMask *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (sizePx <= 0.0 || !face) return false;

    HoaGlyphEntry *cached = glyph_cache_find_locked(cp, sizePx, weight, slant, face);
    if (cached) {
        out->width = cached->width;
        out->height = cached->height;
        out->left = cached->left;
        out->top = cached->top;
        out->pitch = cached->pitch;
        out->alpha = cached->alpha;
        out->is_color = cached->is_color;
        out->advanceX = cached->advanceX;
        return true;
    }

    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
    bool ok = false;
    if (gi != 0 || cp == ' ') {
        FT_Int32 load_flags = FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL;
        if (FT_HAS_COLOR(face)) load_flags |= FT_LOAD_COLOR;
        if (FT_Load_Glyph(face, gi, load_flags) == 0) {
            /* Synthetic bold/italic for faces that only ship one style
             * (system NotoSansCJK has Regular only; HAP brand fonts are
             * single-weight .otf files).  Never synthesize for bitmap-only
             * faces (colour emoji) where FreeType cannot embolden. */
            if (face->glyph->format != FT_GLYPH_FORMAT_BITMAP && !FT_HAS_COLOR(face)) {
                if (weight >= 600 && face->face_flags & FT_FACE_FLAG_SFNT &&
                    !(face->style_flags & FT_STYLE_FLAG_BOLD)) {
                    long strength = (weight >= 800 ? 50 : 25) * (long)sizePx / 400;
                    if (strength < 1) strength = 1;
                    FT_Outline_Embolden(&face->glyph->outline,
                                        (FT_Pos)(strength * 64 / 10));
                    face->glyph->advance.x += (FT_Pos)(strength * 64 / 10);
                }
                if (slant != 0 && !(face->style_flags & FT_STYLE_FLAG_ITALIC)) {
                    FT_GlyphSlot_Oblique(face->glyph);
                }
            }
            bool bitmap_ok = true;
            if (hoa_text_debug_enabled() && FT_HAS_COLOR(face)) {
                TRLOG("loaded U+%04X fmt=%d w=%d rows=%d mode=%d pitch=%d left=%d top=%d",
                      cp, face->glyph->format, face->glyph->bitmap.width,
                      face->glyph->bitmap.rows, face->glyph->bitmap.pixel_mode,
                      face->glyph->bitmap.pitch, face->glyph->bitmap_left,
                      face->glyph->bitmap_top);
            }
            if (face->glyph->format != FT_GLYPH_FORMAT_BITMAP) {
                bitmap_ok = (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) == 0);
            }
            FT_GlyphSlot slot = face->glyph;
            FT_Bitmap *bm = &slot->bitmap;
            if (hoa_text_debug_enabled() && FT_HAS_COLOR(face)) {
                TRLOG("after render U+%04X ok=%d w=%d rows=%d mode=%d pitch=%d left=%d top=%d",
                      cp, bitmap_ok ? 1 : 0, bm->width, bm->rows, bm->pixel_mode,
                      bm->pitch, slot->bitmap_left, slot->bitmap_top);
            }
            HoaGlyphEntry *e = glyph_cache_slot_locked();
            e->codepoint = cp;
            e->sizePx = sizePx;
            e->weight = weight;
            e->slant = slant;
            e->face_key = face;
            e->advanceX = (double)slot->advance.x / 64.0;
            if (!bitmap_ok) {
                /* Rasterization failed: keep only the advance. */
                e->width = 0;
                e->height = 0;
                e->advanceX = (double)slot->advance.x / 64.0;
                ok = true;
            } else if (bm->width > 0 && bm->rows > 0 && bm->buffer) {
                e->width = (int)bm->width;
                e->height = (int)bm->rows;
                e->left = slot->bitmap_left;
                e->top = slot->bitmap_top;
                if (bm->pixel_mode == FT_PIXEL_MODE_BGRA) {
                    /* Color glyph (COLR/CBDT/SVG): keep premultiplied BGRA. */
                    e->is_color = true;
                    e->pitch = e->width * 4;
                    e->alpha = (uint8_t *)malloc((size_t)e->pitch * (size_t)e->height);
                    if (e->alpha) {
                        for (int y = 0; y < e->height; y++) {
                            const uint8_t *src = bm->buffer + (size_t)y * (size_t)(bm->pitch < 0 ? -bm->pitch : bm->pitch);
                            if (bm->pitch < 0) src = bm->buffer + (size_t)(e->height - 1 - y) * (size_t)(-bm->pitch);
                            memcpy(e->alpha + (size_t)y * (size_t)e->pitch, src, (size_t)e->pitch);
                        }
                        ok = true;
                    }
                } else {
                e->pitch = e->width; /* we normalize to 1 byte/px */
                e->alpha = (uint8_t *)malloc((size_t)e->width * (size_t)e->height);
                if (e->alpha) {
                    for (int y = 0; y < e->height; y++) {
                        const uint8_t *src;
                        if (bm->pitch < 0) {
                            src = bm->buffer + (size_t)(e->height - 1 - y) * (size_t)(-bm->pitch);
                        } else {
                            src = bm->buffer + (size_t)y * (size_t)bm->pitch;
                        }
                        uint8_t *dst = e->alpha + (size_t)y * (size_t)e->width;
                        if (bm->pixel_mode == FT_PIXEL_MODE_GRAY) {
                            memcpy(dst, src, (size_t)e->width);
                        } else if (bm->pixel_mode == FT_PIXEL_MODE_MONO) {
                            for (int x = 0; x < e->width; x++) {
                                uint8_t bit = (src[x >> 3] >> (7 - (x & 7))) & 1;
                                dst[x] = bit ? 255 : 0;
                            }
                        } else {
                            memset(dst, 0, (size_t)e->width);
                        }
                    }
                    ok = true;
                }
                }
            } else {
                /* Space glyph or COLR v0 glyph whose base outline is empty. */
                bool is_colr = FT_HAS_COLOR(face) && hoa_face_is_colr(face, gi);
                if (hoa_text_debug_enabled() && FT_HAS_COLOR(face)) {
                    TRLOG("glyph U+%04X gi=%u fmt=%d has_color=%d is_colr=%d",
                          cp, gi, face->glyph->format, FT_HAS_COLOR(face) ? 1 : 0, is_colr ? 1 : 0);
                }
                /* Try COLR v1 (NotoColorEmoji on Android is a v1 font) first. */
                if (FT_HAS_COLOR(face)) {
                    if (hoa_rasterize_colr_v1_locked(face, gi, sizePx, e)) {
                        ok = true;
                        if (hoa_text_debug_enabled()) {
                            TRLOG("colrv1 U+%04X gi=%u ok w=%d h=%d left=%d top=%d",
                                  cp, gi, e->width, e->height, e->left, e->top);
                        }
                    }
                }
                if (!ok && is_colr) {
                    if (hoa_rasterize_colr_locked(face, gi, sizePx, weight, slant, e)) {
                        ok = true;
                    }
                }
                if (!ok) {
                    /* whitespace: valid glyph with no bitmap */
                    e->width = 0;
                    e->height = 0;
                    ok = true;
                }
            }
            if (ok) { e->valid = true; glyph_index_insert_locked(e); }
            else glyph_entry_free(e);
        }
    }

    if (ok) {
        HoaGlyphEntry *e = glyph_cache_find_locked(cp, sizePx, weight, slant, face);
        if (e) {
            out->width = e->width;
            out->height = e->height;
            out->left = e->left;
            out->top = e->top;
            out->pitch = e->pitch;
            out->alpha = e->alpha;
            out->is_color = e->is_color;
            out->advanceX = e->advanceX;
        }
    }
    return ok;
}

static bool hoa_text_glyph_mask_locked(uint32_t cp, double sizePx, int32_t weight,
                                       int32_t slant, HoaGlyphMask *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (sizePx <= 0.0) return false;
    if (!ensure_ft_locked()) return false;
    FT_Face face = select_face_locked(cp, NULL);
    if (!face) return false;
    return hoa_text_glyph_face_locked(face, cp, sizePx, weight, slant, out);
}

/* Rasterize `cp` at `sizePx`, filling `out`.  Returns true on success. */
bool hoa_text_glyph_mask(uint32_t cp, double sizePx, int32_t weight, int32_t slant,
                         HoaGlyphMask *out)
{
    pthread_mutex_lock(&g_ft_lock);
    hoa_text_maybe_selftest_locked();
    bool ok = hoa_text_glyph_mask_locked(cp, sizePx, weight, slant, out);
    pthread_mutex_unlock(&g_ft_lock);
    return ok;
}

/* Family-aware variant: `family` may name a HAP-registered font.  The face
 * chosen for the family is part of the glyph-cache key, so inline font-family
 * spans in rich text never collide with the default face. */
bool hoa_text_glyph_mask_family(uint32_t cp, double sizePx, int32_t weight,
                                int32_t slant, const char *family,
                                HoaGlyphMask *out)
{
    if (!family || !family[0]) {
        return hoa_text_glyph_mask(cp, sizePx, weight, slant, out);
    }
    pthread_mutex_lock(&g_ft_lock);
    hoa_text_maybe_selftest_locked();
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return false; }
    FT_Face face = select_face_locked(cp, family);
    bool ok = face ? hoa_text_glyph_face_locked(face, cp, sizePx, weight, slant, out) : false;
    pthread_mutex_unlock(&g_ft_lock);
    if (!ok) return hoa_text_glyph_mask(cp, sizePx, weight, slant, out);
    return true;
}

double hoa_text_advance_family(uint32_t cp, double sizePx, int32_t weight,
                               int32_t slant, const char *family)
{
    if (hoa_text_is_zero_width(cp)) return 0.0;
    HoaGlyphMask m;
    if (hoa_text_glyph_mask_family(cp, sizePx, weight, slant, family, &m)) {
        return m.advanceX;
    }
    return hoa_text_advance(cp, sizePx, weight, slant);
}

/* Advance width in pixels from the real font (0 if unavailable). */
double hoa_text_advance(uint32_t cp, double sizePx, int32_t weight, int32_t slant)
{
    (void)weight; (void)slant;
    if (sizePx <= 0.0) return 0.0;
    if (hoa_text_is_zero_width(cp)) return 0.0;
    pthread_mutex_lock(&g_ft_lock);
    hoa_text_maybe_selftest_locked();
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return 0.0; }
    /* Use the same glyph cache the rasterizer uses so layout and painting
     * agree on the advance (including the synthetic-bold step). */
    HoaGlyphMask mask;
    if (hoa_text_glyph_mask_locked(cp, sizePx, weight, slant, &mask)) {
        pthread_mutex_unlock(&g_ft_lock);
        return mask.advanceX;
    }
    FT_Face face = select_face_locked(cp, NULL);
    double adv = 0.0;
    if (face) {
        FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
        FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
        if (gi != 0 && FT_Load_Glyph(face, gi, FT_LOAD_DEFAULT) == 0) {
            adv = (double)face->glyph->advance.x / 64.0;
        }
    }
    pthread_mutex_unlock(&g_ft_lock);
    return adv;
}

/* Real vertical metrics for the face used by `cp` at `sizePx`.
 * ascent/descent are positive pixel distances from the baseline; lineHeight is
 * the font's natural line spacing (hhea ascender - descender + lineGap). */
bool hoa_text_metrics(uint32_t cp, double sizePx, double *ascentOut,
                      double *descentOut, double *lineHeightOut)
{
    if (ascentOut) *ascentOut = 0.0;
    if (descentOut) *descentOut = 0.0;
    if (lineHeightOut) *lineHeightOut = 0.0;
    if (sizePx <= 0.0) return false;
    pthread_mutex_lock(&g_ft_lock);
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return false; }
    FT_Face face = select_face_locked(cp, NULL);
    if (!face) { pthread_mutex_unlock(&g_ft_lock); return false; }
    /* Use the real scaled metrics of the selected face. */
    if (FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx)) != 0) {
        pthread_mutex_unlock(&g_ft_lock);
        return false;
    }
    double asc = (double)face->size->metrics.ascender / 64.0;
    double desc = -(double)face->size->metrics.descender / 64.0;  /* positive */
    double height = (double)face->size->metrics.height / 64.0;
    if (asc <= 0.0 || desc < 0.0 || height <= 0.0) {
        pthread_mutex_unlock(&g_ft_lock);
        return false;
    }
    if (ascentOut) *ascentOut = asc;
    if (descentOut) *descentOut = desc;
    if (lineHeightOut) *lineHeightOut = height;
    pthread_mutex_unlock(&g_ft_lock);
    return true;
}

/* ── glyph outline (for foreign Rosen canvas) ──────────────────────────── */

typedef struct {
    uint8_t *verbs;
    float *points;
    int verbCount, verbCap;
    int pointCount, pointCap;
    double scale;
    double originX, originY;   /* absolute glyph origin in canvas units */
    bool failed;
} HoaOutlineSink;

static void sink_push_point(HoaOutlineSink *s, float x, float y)
{
    if (s->failed) return;
    if (s->pointCount + 2 > s->pointCap) {
        int cap = s->pointCap ? s->pointCap * 2 : 32;
        float *np = (float *)realloc(s->points, (size_t)cap * 2 * sizeof(float));
        if (!np) { s->failed = true; return; }
        s->points = np;
        s->pointCap = cap;
    }
    s->points[s->pointCount * 2] = (float)(s->originX + x * s->scale);
    s->points[s->pointCount * 2 + 1] = (float)(s->originY - y * s->scale);
    s->pointCount++;
}

static void sink_push_verb(HoaOutlineSink *s, uint8_t v)
{
    if (s->failed) return;
    if (s->verbCount + 1 > s->verbCap) {
        int cap = s->verbCap ? s->verbCap * 2 : 32;
        uint8_t *nv = (uint8_t *)realloc(s->verbs, (size_t)cap);
        if (!nv) { s->failed = true; return; }
        s->verbs = nv;
        s->verbCap = cap;
    }
    s->verbs[s->verbCount++] = v;
}

static int outline_move_to(const FT_Vector *to, void *user)
{
    HoaOutlineSink *s = (HoaOutlineSink *)user;
    sink_push_verb(s, 0);
    sink_push_point(s, (float)to->x / 64.0f, (float)to->y / 64.0f);
    return 0;
}
static int outline_line_to(const FT_Vector *to, void *user)
{
    HoaOutlineSink *s = (HoaOutlineSink *)user;
    sink_push_verb(s, 1);
    sink_push_point(s, (float)to->x / 64.0f, (float)to->y / 64.0f);
    return 0;
}
static int outline_conic_to(const FT_Vector *ctrl, const FT_Vector *to, void *user)
{
    HoaOutlineSink *s = (HoaOutlineSink *)user;
    sink_push_verb(s, 2);
    sink_push_point(s, (float)ctrl->x / 64.0f, (float)ctrl->y / 64.0f);
    sink_push_point(s, (float)to->x / 64.0f, (float)to->y / 64.0f);
    return 0;
}
static int outline_cubic_to(const FT_Vector *ctrl1, const FT_Vector *ctrl2,
                            const FT_Vector *to, void *user)
{
    HoaOutlineSink *s = (HoaOutlineSink *)user;
    sink_push_verb(s, 4);
    sink_push_point(s, (float)ctrl1->x / 64.0f, (float)ctrl1->y / 64.0f);
    sink_push_point(s, (float)ctrl2->x / 64.0f, (float)ctrl2->y / 64.0f);
    sink_push_point(s, (float)to->x / 64.0f, (float)to->y / 64.0f);
    return 0;
}

bool hoa_text_glyph_outline(uint32_t cp, double sizePx, int32_t weight,
                            double originX, double originY, double scale,
                            uint8_t **verbsOut, int *verbCountOut,
                            float **pointsOut, int *pointCountOut,
                            double *advanceOut)
{
    if (verbsOut) *verbsOut = NULL;
    if (pointsOut) *pointsOut = NULL;
    if (verbCountOut) *verbCountOut = 0;
    if (pointCountOut) *pointCountOut = 0;
    if (advanceOut) *advanceOut = 0.0;
    if (sizePx <= 0.0) return false;
    if (scale <= 0.0) scale = 1.0;

    pthread_mutex_lock(&g_ft_lock);
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return false; }
    FT_Face face = select_face_locked(cp, NULL);
    if (!face) { pthread_mutex_unlock(&g_ft_lock); return false; }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);

    HoaOutlineSink sink;
    memset(&sink, 0, sizeof(sink));
    sink.scale = scale;
    sink.originX = originX;
    sink.originY = originY;

    bool ok = false;
    if (gi != 0) {
        if (FT_Load_Glyph(face, gi, FT_LOAD_NO_BITMAP | FT_LOAD_NO_HINTING) == 0 &&
            face->glyph->format == FT_GLYPH_FORMAT_OUTLINE) {
            FT_Outline_Funcs funcs;
            memset(&funcs, 0, sizeof(funcs));
            funcs.move_to = outline_move_to;
            funcs.line_to = outline_line_to;
            funcs.conic_to = outline_conic_to;
            funcs.cubic_to = outline_cubic_to;
            if (FT_Outline_Decompose(&face->glyph->outline, &funcs, &sink) == 0) {
                ok = !sink.failed;
            }
        }
        if (advanceOut) *advanceOut = (double)face->glyph->advance.x / 64.0 * scale;
    } else if (cp == ' ') {
        ok = true;
    }
    pthread_mutex_unlock(&g_ft_lock);

    if (!ok) { free(sink.verbs); free(sink.points); return false; }
    if (verbsOut) *verbsOut = sink.verbs; else free(sink.verbs);
    if (pointsOut) *pointsOut = sink.points; else free(sink.points);
    if (verbCountOut) *verbCountOut = sink.verbCount;
    if (pointCountOut) *pointCountOut = sink.pointCount;
    return true;
}

/* ── debug self-test ──────────────────────────────────────────────────────
 * Triggered once per process when /data/user/0/app.hackeris.hoa/files/hoa_text_debug
 * exists.  Renders a CJK char, an emoji codepoint and an iconfont PUA char,
 * and logs the chosen face + bitmap size/format so emoji and glyph coverage can
 * be verified from logcat without needing the app UI to display them. */
static void hoa_text_maybe_selftest_locked(void)
{
    static bool done = false, running = false;
    if (done || running) return;
    running = true;
    hoa_text_selftest_locked();
    running = false;
    done = true;
}

static void hoa_text_selftest_locked(void)
{
    if (!hoa_text_debug_enabled()) return;
    struct { uint32_t cp; const char *name; } cases[] = {
        { 0x4E2D, "CJK 中" },
        { 0x1F600, "emoji 😀" },
        { 0x1F44D, "emoji 👍" },
        { 0x2764,  "emoji ❤" },
        { 0xE902,  "PUA iconfont" },
    };
    for (size_t i = 0; i < sizeof(cases)/sizeof(cases[0]); i++) {
        HoaGlyphMask m;
        bool ok = hoa_text_glyph_mask_locked(cases[i].cp, 32.0, 400, 0, &m);
        TRLOG("selftest %s U+%04X ok=%d w=%d h=%d color=%d adv=%.2f",
              cases[i].name, cases[i].cp, ok ? 1 : 0, m.width, m.height,
              m.is_color ? 1 : 0, m.advanceX);
    }
    /* Dump the COLR v1 emoji bitmaps as PPM so the rendering can be
     * inspected visually (adb pull /data/user/0/.../files/hoa_emoji_*.ppm). */
    {
        const uint32_t cps[] = { 0x1F600, 0x1F44D, 0x2764 };
        for (size_t i = 0; i < 3; i++) {
            HoaGlyphMask m;
            if (hoa_text_glyph_mask_locked(cps[i], 64.0, 400, 0, &m) &&
                m.is_color && m.width > 0 && m.height > 0 && m.alpha) {
                char path[128];
                snprintf(path, sizeof(path),
                         "/data/user/0/app.hackeris.hoa/files/hoa_emoji_U%04X.ppm",
                         cps[i]);
                FILE *pf = fopen(path, "wb");
                if (pf) {
                    fprintf(pf, "P6\n%d %d\n255\n", m.width, m.height);
                    for (int y = 0; y < m.height; y++) {
                        for (int x = 0; x < m.width; x++) {
                            const uint8_t *px = m.alpha + (size_t)y * m.pitch + (size_t)x * 4;
                            /* premultiplied BGRA over white */
                            int a = px[3];
                            int r = px[2] + (255 - a);
                            int g = px[1] + (255 - a);
                            int b = px[0] + (255 - a);
                            uint8_t rgb[3] = { (uint8_t)(r > 255 ? 255 : r),
                                               (uint8_t)(g > 255 ? 255 : g),
                                               (uint8_t)(b > 255 ? 255 : b) };
                            fwrite(rgb, 1, 3, pf);
                        }
                    }
                    fclose(pf);
                    TRLOG("selftest dumped emoji U+%04X %dx%d to %s",
                          cps[i], m.width, m.height, path);
                }
            }
        }
    }
    if (g_face_emoji) {
        TRLOG("selftest emoji face=%s has_color=%d num_fixed=%d",
              g_face_emoji->family_name ? g_face_emoji->family_name : "(null)",
              FT_HAS_COLOR(g_face_emoji) ? 1 : 0,
              g_face_emoji->num_fixed_sizes);
        if (g_face_emoji->num_fixed_sizes > 0) {
            for (int i = 0; i < g_face_emoji->num_fixed_sizes && i < 4; i++) {
                TRLOG("selftest emoji strike %d: %dx%d ppem=%ld",
                      i, g_face_emoji->available_sizes[i].width,
                      g_face_emoji->available_sizes[i].height,
                      (long)g_face_emoji->available_sizes[i].y_ppem);
            }
            int rc = FT_Select_Size(g_face_emoji, 0);
            TRLOG("selftest FT_Select_Size(0) -> %d", rc);
            FT_UInt gi = FT_Get_Char_Index(g_face_emoji, 0x1F600);
            TRLOG("selftest emoji glyph index U+1F600 = %u", gi);
            FT_Error el = FT_Load_Glyph(g_face_emoji, gi, FT_LOAD_DEFAULT | FT_LOAD_COLOR);
            TRLOG("selftest FT_Load_Glyph -> %d format=%d w=%d rows=%d mode=%d adv=%ld",
                  el, g_face_emoji->glyph ? g_face_emoji->glyph->format : -1,
                  g_face_emoji->glyph ? g_face_emoji->glyph->bitmap.width : -1,
                  g_face_emoji->glyph ? g_face_emoji->glyph->bitmap.rows : -1,
                  g_face_emoji->glyph ? g_face_emoji->glyph->bitmap.pixel_mode : -1,
                  g_face_emoji->glyph ? (long)g_face_emoji->glyph->advance.x : -1L);
            if (el == 0) {
                FT_Error er = FT_Render_Glyph(g_face_emoji->glyph, FT_RENDER_MODE_NORMAL);
                TRLOG("selftest FT_Render_Glyph -> %d w=%d rows=%d mode=%d pitch=%d left=%d top=%d",
                      er, g_face_emoji->glyph->bitmap.width,
                      g_face_emoji->glyph->bitmap.rows,
                      g_face_emoji->glyph->bitmap.pixel_mode,
                      g_face_emoji->glyph->bitmap.pitch,
                      g_face_emoji->glyph->bitmap_left,
                      g_face_emoji->glyph->bitmap_top);
                HoaGlyphMask cm;
                bool cok = hoa_text_glyph_face_locked(g_face_emoji, 0x1F600, 32.0, 400, 0, &cm);
                TRLOG("selftest emoji via face_locked ok=%d w=%d h=%d color=%d pitch=%d",
                      cok ? 1 : 0, cm.width, cm.height, cm.is_color ? 1 : 0, cm.pitch);
            }
        }
    } else {
        TRLOG("selftest emoji face NOT loaded");
    }
}
