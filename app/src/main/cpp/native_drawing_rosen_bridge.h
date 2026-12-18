/*
 * native_drawing_rosen_bridge.h -- forward OH_Drawing_* canvas calls made on a
 * foreign (ArkUI-X Rosen) Drawing::Canvas to its C++ CoreCanvas methods.
 *
 * On real OHOS, OH_Drawing_Canvas IS OHOS::Rosen::Drawing::Canvas.  ArkUI-X
 * keeps the same convention: OH_ArkUI_DrawContext_GetCanvas() returns
 * &context.canvas, a Rosen Drawing::Canvas*.  A HAP that picks up a canvas
 * from a NodeCustomEvent draw callback and then feeds it to OH_Drawing_*
 * (Kuikly-based apps do exactly this) therefore hands libnative_drawing a
 * pointer that is NOT one of HOA's OH_Drawing_Canvas objects.
 *
 * Rather than sniffing the pointer's memory (unsafe), HOA keeps a registry of
 * the canvases it allocated.  Any canvas pointer missing from the registry is
 * assumed to be a Rosen canvas and the call is forwarded here.
 *
 * Every entry point is implemented in C++ (the Rosen methods are C++ member
 * functions) and resolves its target with dlsym(RTLD_DEFAULT, ...) so a
 * missing symbol degrades to a no-op.
 */
#ifndef HOA_NATIVE_DRAWING_ROSEN_BRIDGE_H
#define HOA_NATIVE_DRAWING_ROSEN_BRIDGE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ── canvas state ────────────────────────────────────────────────────── */
void hoa_rosen_save(void *canvas);
void hoa_rosen_restore(void *canvas);
void hoa_rosen_save_layer(void *canvas);
void hoa_rosen_translate(void *canvas, float dx, float dy);
void hoa_rosen_scale(void *canvas, float sx, float sy);
void hoa_rosen_rotate(void *canvas, float deg, float px, float py);
void hoa_rosen_skew(void *canvas, float sx, float sy);
void hoa_rosen_clip_rect(void *canvas, float l, float t, float r, float b,
                         int32_t clip_op, bool aa);
void hoa_rosen_clip_path(void *canvas, const void *rosen_path, int32_t clip_op, bool aa);
void hoa_rosen_concat_matrix(void *canvas, const float m[9]);
void hoa_rosen_draw_color(void *canvas, uint32_t argb, int32_t blend_mode);
void hoa_rosen_clear(void *canvas, uint32_t argb);
void hoa_rosen_reset_matrix(void *canvas);
int32_t hoa_rosen_get_width(const void *canvas);
int32_t hoa_rosen_get_height(const void *canvas);

/* ── paint attach / detach (build the Rosen Brush/Pen from HOA paint state) */
void hoa_rosen_attach_brush(void *canvas, uint32_t color, bool anti_alias,
                            int32_t blend_mode);
void hoa_rosen_attach_pen(void *canvas, uint32_t color, bool anti_alias,
                          int32_t blend_mode, float width, int32_t cap,
                          int32_t join, float miter);
void hoa_rosen_detach_brush(void *canvas);
void hoa_rosen_detach_pen(void *canvas);

/* ── draw primitives ─────────────────────────────────────────────────── */
void hoa_rosen_draw_path(void *canvas, const void *rosen_path);
void hoa_rosen_draw_rect(void *canvas, float l, float t, float r, float b);
void hoa_rosen_draw_round_rect(void *canvas, float l, float t, float r, float b,
                               float rx, float ry);
void hoa_rosen_draw_circle(void *canvas, float cx, float cy, float radius);
void hoa_rosen_draw_oval(void *canvas, float l, float t, float r, float b);
void hoa_rosen_draw_line(void *canvas, float x0, float y0, float x1, float y1);
void hoa_rosen_draw_arc(void *canvas, float l, float t, float r, float b,
                        float start_deg, float sweep_deg);

/* ── Rosen Path holder (owned by the caller; see rosen_path_new/free) ─── */
void *hoa_rosen_path_new(void);
void hoa_rosen_path_free(void *rosen_path);
/* verbs: 0=MOVE,1=LINE,2=QUAD,3=CONIC,4=CUBIC,5=CLOSE
 * points: OH_Drawing_Point2D array (x,y pairs). */
void hoa_rosen_path_build(void *rosen_path, const void *verbs, int32_t verb_count,
                          const void *points, int32_t point_count,
                          int32_t fill_type);

/* ── raster image blitting ─────────────────────────────────────────────── */
/* Draw raw pixels (stride bytes per row) scaled into the rect (l,t,r,b).
 * colorType / alphaType use the Rosen Drawing enum values
 * (4=RGBA_8888, 5=BGRA_8888; 1=OPAQUE, 2=PREMUL, 3=UNPREMUL). */
void hoa_rosen_draw_rgba_pixels(void *canvas, const uint8_t *pixels, int32_t width,
                                int32_t height, int32_t stride, int32_t colorType,
                                int32_t alphaType, float l, float t, float r, float b,
                                int32_t linearSampling);

#ifdef __cplusplus
}
#endif
#endif /* HOA_NATIVE_DRAWING_ROSEN_BRIDGE_H */
