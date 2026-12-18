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

static void glyph_entry_free(HoaGlyphEntry *e)
{
    if (!e) return;
    free(e->alpha);
    memset(e, 0, sizeof(*e));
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
static FT_Face select_face_locked(uint32_t cp, const char *family)
{
    ensure_faces_locked();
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
        for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) glyph_entry_free(&g_glyph_cache[i]);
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
    }
    pthread_mutex_unlock(&g_ft_lock);
}

void hoa_text_reset(void)
{
    pthread_mutex_lock(&g_ft_lock);
    reset_faces_locked();
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) glyph_entry_free(&g_glyph_cache[i]);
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

static HoaGlyphEntry *glyph_cache_find_locked(uint32_t cp, double sizePx, int weight,
                                              int slant, const void *face_key)
{
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) {
        HoaGlyphEntry *e = &g_glyph_cache[i];
        if (e->valid && e->codepoint == cp &&
            e->sizePx == sizePx && e->weight == weight && e->slant == slant &&
            e->face_key == face_key) {
            return e;
        }
    }
    return NULL;
}

static HoaGlyphEntry *glyph_cache_slot_locked(void)
{
    /* Prefer an unused slot, otherwise overwrite round-robin. */
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) {
        if (!g_glyph_cache[i].valid) return &g_glyph_cache[i];
    }
    HoaGlyphEntry *e = &g_glyph_cache[g_glyph_cache_next];
    g_glyph_cache_next = (g_glyph_cache_next + 1) % HOA_GLYPH_CACHE_SIZE;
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
                if (is_colr) {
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
            if (ok) e->valid = true;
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
