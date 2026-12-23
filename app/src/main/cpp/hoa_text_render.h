/*
 * hoa_text_render.h -- FreeType-backed glyph rasterization for HOA drawing.
 *
 * HOA's native_drawing_stubs.c implements the OH_Drawing_Typography object
 * model (text style state, greedy line layout, metrics) but has no font
 * engine, so OH_Drawing_TypographyPaint used to be a no-op and text was
 * invisible.  This module adds the missing glyph source:
 *
 *  - font lookup: buffers registered by the HAP through
 *    OH_Drawing_RegisterFontBuffer() take priority; otherwise system fonts
 *    (/system/fonts/NotoSansCJK-Regular.ttc for CJK, Roboto for Latin) are
 *    used.
 *  - glyph rasterization: an 8-bit alpha coverage mask (cached per
 *    (codepoint, size, weight, slant)).
 *  - glyph outline: path verbs/points so a foreign (ArkUI-X Rosen) canvas can
 *    fill the glyph through hoa_rosen_attach_brush + hoa_rosen_draw_path.
 *
 * Font sizes are in canvas units (pixels on both ArkUI-X Rosen canvases and
 * HOA's bitmap canvases).
 */
#ifndef HOA_TEXT_RENDER_H
#define HOA_TEXT_RENDER_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct HoaGlyphMask {
    int width, height;      /* bitmap size in pixels */
    int left, top;          /* bitmap offset from pen origin (pixels) */
    int pitch;              /* bytes per row (== width for alpha masks,
                               == width*4 for color BGRA bitmaps) */
    const uint8_t *alpha;   /* coverage mask (is_color=false) or premultiplied
                               BGRA pixels (is_color=true), owned by cache */
    bool is_color;          /* true for COLR/CBDT color glyphs (emoji) */
    double advanceX;        /* pen advance in pixels */
} HoaGlyphMask;

/* True for Unicode default-ignorable / zero-width codepoints (ZWSP U+200B,
 * ZWNJ/ZWJ, word joiner, bidi controls, BOM, variation selectors...).  Rich
 * text editors insert ZWSP to allow line breaks (e.g. example hashtags
 * "#\u200bexample"); they must never contribute a pen advance. */
bool hoa_text_is_zero_width(uint32_t cp);

/* Register a font supplied by the HAP (OH_Drawing_RegisterFontBuffer). */
void hoa_text_register_font_buffer(const char *family, const uint8_t *data,
                                   size_t len, int index);
/* Register a font file path (OH_Drawing_RegisterFont). */
void hoa_text_register_font_path(const char *family, const char *path);
/* Release cached faces and glyphs. */
void hoa_text_reset(void);

/* Rasterize a codepoint into an 8-bit alpha mask (cached). */
bool hoa_text_glyph_mask(uint32_t cp, double sizePx, int32_t weight, int32_t slant,
                         HoaGlyphMask *out);

/* Family-aware variants: when `family` names a HAP-registered font (via
 * OH_Drawing_RegisterFont/FontBuffer) that face is preferred over the
 * default system faces.  `family` may be NULL. */
bool hoa_text_glyph_mask_family(uint32_t cp, double sizePx, int32_t weight,
                                int32_t slant, const char *family,
                                HoaGlyphMask *out);

/* Real vertical font metrics for the face that would be used for `cp` at
 * `sizePx` (scaled pixels, not fractions of em).  Returns true when a face
 * with metrics was found; false leaves the caller's heuristic in place. */
bool hoa_text_metrics(uint32_t cp, double sizePx, double *ascentOut,
                      double *descentOut, double *lineHeightOut);

/* Advance width in pixels for `cp` at `sizePx` (from the actual font).  Falls
 * back to 0 when no font could be loaded, letting the caller keep using its
 * heuristic estimate. */
double hoa_text_advance(uint32_t cp, double sizePx, int32_t weight, int32_t slant);
double hoa_text_advance_family(uint32_t cp, double sizePx, int32_t weight,
                               int32_t slant, const char *family);

/*
 * A single positioned glyph relative to the typography paint origin.
 * `x`/`y` are in typography-local units (y is the baseline of the line).
 */
typedef struct HoaTextGlyph {
    uint32_t codepoint;
    double x;
    double y;
    double fontSize;
    int32_t fontWeight;
    int32_t fontStyle;
    uint32_t color;   /* ARGB */
    const char *fontFamily;  /* requested family (HAP-registered) or NULL */
} HoaTextGlyph;

/*
 * Paint positioned glyphs onto a HOA-owned or foreign (Rosen) canvas.
 * Implemented in native_drawing_bridge.c because it needs the canvas layout.
 * Returns the number of glyphs drawn.
 */
size_t hoa_drawing_paint_glyphs(void *canvas, const HoaTextGlyph *glyphs, size_t count,
                                double originX, double originY);

/*
 * Decompose a codepoint's outline into path verbs/points.
 * verbs: 0=MOVE, 1=LINE, 2=QUAD, 4=CUBIC, 5=CLOSE (matches
 * hoa_rosen_path_build).  Coordinates are already translated by
 * (originX, originY) and scaled by `scale`; Y is flipped for canvas space.
 * Buffers are malloc'd; the caller frees them.
 */
bool hoa_text_glyph_outline(uint32_t cp, double sizePx, int32_t weight,
                            double originX, double originY, double scale,
                            uint8_t **verbsOut, int *verbCountOut,
                            float **pointsOut, int *pointCountOut,
                            double *advanceOut);

#ifdef __cplusplus
}
#endif
#endif /* HOA_TEXT_RENDER_H */
