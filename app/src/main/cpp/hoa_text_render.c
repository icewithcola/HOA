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

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_BITMAP_H

/* ── font registry ─────────────────────────────────────────────────────── */

#define HOA_MAX_FONT_BUFS 8
#define HOA_MAX_FONT_PATHS 8
#define HOA_GLYPH_CACHE_SIZE 512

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
} HoaFontPath;

typedef struct {
    uint32_t codepoint;
    double sizePx;
    int32_t weight;
    int32_t slant;
    /* bitmap */
    int width, height;
    int left, top;       /* bitmap rect offset from pen origin */
    int pitch;
    uint8_t *alpha;      /* width * height coverage */
    double advanceX;     /* px */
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
            g_face_cjk = open_face_from_file(cands[i], 0);
        }
    }
}

static bool face_has_char(FT_Face face, uint32_t cp)
{
    if (!face) return false;
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
    return gi != 0;
}

/* Return the face to use for `cp`.  Registered HAP font buffers are tried
 * first (in registration order), then the CJK and Latin system faces. */
static FT_Face select_face_locked(uint32_t cp)
{
    ensure_faces_locked();
    /* HAP-registered font buffers first (their face is opened once and kept). */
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
    if (g_face_cjk && face_has_char(g_face_cjk, cp)) return g_face_cjk;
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

/* ── glyph cache ───────────────────────────────────────────────────────── */

static HoaGlyphEntry *glyph_cache_find_locked(uint32_t cp, double sizePx, int weight, int slant)
{
    for (int i = 0; i < HOA_GLYPH_CACHE_SIZE; i++) {
        HoaGlyphEntry *e = &g_glyph_cache[i];
        if (e->valid && e->codepoint == cp &&
            e->sizePx == sizePx && e->weight == weight && e->slant == slant) {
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

/* Rasterize `cp` at `sizePx`, filling `out`.  Returns true on success. */
bool hoa_text_glyph_mask(uint32_t cp, double sizePx, int32_t weight, int32_t slant,
                         HoaGlyphMask *out)
{
    if (!out) return false;
    memset(out, 0, sizeof(*out));
    if (sizePx <= 0.0) return false;

    pthread_mutex_lock(&g_ft_lock);
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return false; }

    HoaGlyphEntry *cached = glyph_cache_find_locked(cp, sizePx, weight, slant);
    if (cached) {
        out->width = cached->width;
        out->height = cached->height;
        out->left = cached->left;
        out->top = cached->top;
        out->pitch = cached->pitch;
        out->alpha = cached->alpha;
        out->advanceX = cached->advanceX;
        pthread_mutex_unlock(&g_ft_lock);
        return true;
    }

    FT_Face face = select_face_locked(cp);
    if (!face) { pthread_mutex_unlock(&g_ft_lock); return false; }

    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
    bool ok = false;
    if (gi != 0 || cp == ' ') {
        if (FT_Load_Glyph(face, gi, FT_LOAD_DEFAULT | FT_LOAD_TARGET_NORMAL) == 0) {
            bool bitmap_ok = true;
            if (face->glyph->format != FT_GLYPH_FORMAT_BITMAP) {
                bitmap_ok = (FT_Render_Glyph(face->glyph, FT_RENDER_MODE_NORMAL) == 0);
            }
            FT_GlyphSlot slot = face->glyph;
            FT_Bitmap *bm = &slot->bitmap;
            HoaGlyphEntry *e = glyph_cache_slot_locked();
            e->codepoint = cp;
            e->sizePx = sizePx;
            e->weight = weight;
            e->slant = slant;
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
            } else {
                /* whitespace: valid glyph with no bitmap */
                e->width = 0;
                e->height = 0;
                ok = true;
            }
            if (ok) e->valid = true;
            else glyph_entry_free(e);
        }
    }

    if (ok) {
        HoaGlyphEntry *e = glyph_cache_find_locked(cp, sizePx, weight, slant);
        if (e) {
            out->width = e->width;
            out->height = e->height;
            out->left = e->left;
            out->top = e->top;
            out->pitch = e->pitch;
            out->alpha = e->alpha;
            out->advanceX = e->advanceX;
        }
    }
    pthread_mutex_unlock(&g_ft_lock);
    return ok;
}

/* Advance width in pixels from the real font (0 if unavailable). */
double hoa_text_advance(uint32_t cp, double sizePx, int32_t weight, int32_t slant)
{
    (void)weight; (void)slant;
    if (sizePx <= 0.0) return 0.0;
    pthread_mutex_lock(&g_ft_lock);
    if (!ensure_ft_locked()) { pthread_mutex_unlock(&g_ft_lock); return 0.0; }
    FT_Face face = select_face_locked(cp);
    if (!face) { pthread_mutex_unlock(&g_ft_lock); return 0.0; }
    FT_Set_Pixel_Sizes(face, 0, (FT_UInt)lround(sizePx));
    FT_UInt gi = FT_Get_Char_Index(face, (FT_ULong)cp);
    double adv = 0.0;
    if (gi != 0 && FT_Load_Glyph(face, gi, FT_LOAD_DEFAULT) == 0) {
        adv = (double)face->glyph->advance.x / 64.0;
    }
    pthread_mutex_unlock(&g_ft_lock);
    return adv;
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
    FT_Face face = select_face_locked(cp);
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
