/*
 * native_drawing_rosen_bridge.cpp -- forward OH_Drawing_* canvas calls that
 * arrive with a foreign (ArkUI-X Rosen) Drawing::Canvas* to the matching
 * CoreCanvas C++ methods exported by libarkui_android.so.
 *
 * See native_drawing_rosen_bridge.h for the full rationale.
 *
 * Notes on ABI:
 *   - Rosen's RectF / PointF / RoundRect are header-only inline types, so no
 *     symbols are needed for them; we construct them on the stack from the
 *     real headers (with the right scalar layout).
 *   - Brush / Pen / Path constructors are exported; their destructors are
 *     inline and trivial (~Brush(){} / ~Pen(){} / Path::~Path() is virtual
 *     but the object is only ever destroyed by the caller that allocated it).
 *   - Matrix has no exported constructor in this ArkUI-X build, so
 *     concat-matrix is silently ignored rather than risking an unresolved
 *     symbol.
 *   - Every symbol is resolved with dlsym(RTLD_DEFAULT, ...) (libarkui_android
 *     is loaded RTLD_GLOBAL by HOA), so missing exports degrade to no-ops.
 */

#include "native_drawing_rosen_bridge.h"

#include <cstdint>
#include <cstring>
#include <dlfcn.h>
#include <new>

#include "draw/brush.h"
#include "draw/canvas.h"
#include "draw/clip.h"
#include "draw/path.h"
#include "draw/pen.h"
#include "utils/point.h"
#include "utils/rect.h"
#include "utils/round_rect.h"

using namespace OHOS::Rosen::Drawing;

namespace {

template <typename T>
inline T resolve(const char *name)
{
    return reinterpret_cast<T>(dlsym(RTLD_DEFAULT, name));
}

// Lazy per-call resolution; the static caches the pointer after first lookup.
template <typename T>
inline T fn(const char *name)
{
    static T cached = resolve<T>(name);
    return cached;
}

} // namespace

// ── canvas state ────────────────────────────────────────────────────────
extern "C" void hoa_rosen_save(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas4SaveEv");
    if (f && canvas) f(canvas);
}

extern "C" void hoa_rosen_restore(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas7RestoreEv");
    if (f && canvas) f(canvas);
}

extern "C" void hoa_rosen_save_layer(void *canvas)
{
    using f_t = void (*)(void *, const SaveLayerOps *);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas9SaveLayerERKNS1_12SaveLayerOpsE");
    if (!f || !canvas) return;
    SaveLayerOps ops(nullptr, nullptr, 0);
    f(canvas, &ops);
}

extern "C" void hoa_rosen_translate(void *canvas, float dx, float dy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas9TranslateEff");
    if (f && canvas) f(canvas, dx, dy);
}

extern "C" void hoa_rosen_scale(void *canvas, float sx, float sy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas5ScaleEff");
    if (f && canvas) f(canvas, sx, sy);
}

extern "C" void hoa_rosen_rotate(void *canvas, float deg, float px, float py)
{
    using f_t = void (*)(void *, float, float, float);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas6RotateEfff");
    if (f && canvas) f(canvas, deg, px, py);
}

extern "C" void hoa_rosen_skew(void *canvas, float sx, float sy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas9SkewEff");
    if (f && canvas) f(canvas, sx, sy);
}

extern "C" void hoa_rosen_clip_rect(void *canvas, float l, float t, float r, float b,
                                    int32_t clip_op, bool aa)
{
    using f_t = void (*)(void *, const Rect &, ClipOp, bool);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas8ClipRectERKNS1_5RectFENS1_6ClipOpEb");
    if (!f || !canvas) return;
    Rect rect(l, t, r, b);
    ClipOp op = (clip_op == 1) ? ClipOp::INTERSECT : ClipOp::DIFFERENCE;
    f(canvas, rect, op, aa);
}

extern "C" void hoa_rosen_clip_path(void *canvas, const void *rosen_path,
                                    int32_t clip_op, bool aa)
{
    using f_t = void (*)(void *, const Path &, ClipOp, bool);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas8ClipPathERKNS1_4PathENS1_6ClipOpEb");
    if (!f || !canvas || !rosen_path) return;
    ClipOp op = (clip_op == 1) ? ClipOp::INTERSECT : ClipOp::DIFFERENCE;
    f(canvas, *reinterpret_cast<const Path *>(rosen_path), op, aa);
}

extern "C" void hoa_rosen_concat_matrix(void *canvas, const float m[9])
{
    (void)canvas; (void)m; // Matrix ctor is not exported by this build.
}

extern "C" void hoa_rosen_draw_color(void *canvas, uint32_t argb, int32_t blend_mode)
{
    using f_t = void (*)(void *, uint32_t, BlendMode);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas9DrawColorEjNS1_9BlendModeE");
    if (f && canvas) f(canvas, argb, static_cast<BlendMode>(blend_mode));
}

extern "C" void hoa_rosen_clear(void *canvas, uint32_t argb)
{
    using f_t = void (*)(void *, uint32_t);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas5ClearEj");
    if (f && canvas) f(canvas, argb);
}

extern "C" void hoa_rosen_reset_matrix(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas11ResetMatrixEv");
    if (f && canvas) f(canvas);
}

extern "C" int32_t hoa_rosen_get_width(const void *canvas)
{
    using f_t = int32_t (*)(const void *);
    f_t f = fn<f_t>("_ZNK4OHOS5Rosen7Drawing10CoreCanvas8GetWidthEv");
    return (f && canvas) ? f(canvas) : 0;
}

extern "C" int32_t hoa_rosen_get_height(const void *canvas)
{
    using f_t = int32_t (*)(const void *);
    f_t f = fn<f_t>("_ZNK4OHOS5Rosen7Drawing10CoreCanvas9GetHeightEv");
    return (f && canvas) ? f(canvas) : 0;
}

// ── paint attach / detach ───────────────────────────────────────────────
extern "C" void hoa_rosen_attach_brush(void *canvas, uint32_t color,
                                       bool anti_alias, int32_t blend_mode)
{
    using f_t = void (*)(void *, const Brush &);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas11AttachBrushERKNS1_5BrushE");
    if (!f || !canvas) return;
    Brush b;
    b.SetColor(color);
    b.SetAntiAlias(anti_alias);
    BlendMode bm = static_cast<BlendMode>(blend_mode);
    b.SetBlendMode(bm);
    f(canvas, b);
}

extern "C" void hoa_rosen_attach_pen(void *canvas, uint32_t color, bool anti_alias,
                                     int32_t blend_mode, float width, int32_t cap,
                                     int32_t join, float miter)
{
    using f_t = void (*)(void *, const Pen &);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas9AttachPenERKNS1_3PenE");
    if (!f || !canvas) return;
    Pen p;
    p.SetColor(color);
    p.SetAntiAlias(anti_alias);
    p.SetBlendMode(static_cast<BlendMode>(blend_mode));
    p.SetWidth(width);
    // OH_Drawing cap order: FLAT(0), SQUARE(1), ROUND(2);
    // Rosen Pen::CapStyle order: FLAT(0), ROUND(1), SQUARE(2).
    Pen::CapStyle rcap = Pen::CapStyle::FLAT_CAP;
    if (cap == 1) rcap = Pen::CapStyle::SQUARE_CAP;
    else if (cap == 2) rcap = Pen::CapStyle::ROUND_CAP;
    p.SetCapStyle(rcap);
    p.SetJoinStyle(static_cast<Pen::JoinStyle>(join));
    p.SetMiterLimit(miter);
    f(canvas, p);
}

extern "C" void hoa_rosen_detach_brush(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas11DetachBrushEv");
    if (f && canvas) f(canvas);
}

extern "C" void hoa_rosen_detach_pen(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas9DetachPenEv");
    if (f && canvas) f(canvas);
}

// ── draw primitives ─────────────────────────────────────────────────────
extern "C" void hoa_rosen_draw_path(void *canvas, const void *rosen_path)
{
    using f_t = void (*)(void *, const Path &);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas8DrawPathERKNS1_4PathE");
    if (f && canvas && rosen_path)
        f(canvas, *reinterpret_cast<const Path *>(rosen_path));
}

extern "C" void hoa_rosen_draw_rect(void *canvas, float l, float t, float r, float b)
{
    using f_t = void (*)(void *, const Rect &);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas8DrawRectERKNS1_5RectFE");
    if (!f || !canvas) return;
    Rect rect(l, t, r, b);
    f(canvas, rect);
}

extern "C" void hoa_rosen_draw_round_rect(void *canvas, float l, float t, float r,
                                          float b, float rx, float ry)
{
    using f_t = void (*)(void *, const RoundRect &);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas13DrawRoundRectERKNS1_9RoundRectE");
    if (!f || !canvas) return;
    RoundRect rr(Rect(l, t, r, b), rx, ry);
    f(canvas, rr);
}

extern "C" void hoa_rosen_draw_circle(void *canvas, float cx, float cy, float radius)
{
    using f_t = void (*)(void *, const Point &, float);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas10DrawCircleERKNS1_6PointFEf");
    if (!f || !canvas) return;
    Point c(cx, cy);
    f(canvas, c, radius);
}

extern "C" void hoa_rosen_draw_oval(void *canvas, float l, float t, float r, float b)
{
    using f_t = void (*)(void *, const Rect &);
    f_t f = fn<f_t>("_ZN4OHOS5Rosen7Drawing10CoreCanvas8DrawOvalERKNS1_5RectFE");
    if (!f || !canvas) return;
    Rect rect(l, t, r, b);
    f(canvas, rect);
}

extern "C" void hoa_rosen_draw_line(void *canvas, float x0, float y0, float x1, float y1)
{
    using f_t = void (*)(void *, const Point &, const Point &);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas8DrawLineERKNS1_6PointFES5_");
    if (!f || !canvas) return;
    Point a(x0, y0), b(x1, y1);
    f(canvas, a, b);
}

extern "C" void hoa_rosen_draw_arc(void *canvas, float l, float t, float r, float b,
                                   float start_deg, float sweep_deg)
{
    using f_t = void (*)(void *, const Rect &, float, float);
    f_t f = fn<f_t>(
        "_ZN4OHOS5Rosen7Drawing10CoreCanvas7DrawArcERKNS1_5RectFEff");
    if (!f || !canvas) return;
    Rect rect(l, t, r, b);
    f(canvas, rect, start_deg, sweep_deg);
}

// ── Rosen Path holder ───────────────────────────────────────────────────
extern "C" void *hoa_rosen_path_new(void)
{
    return new Path();
}

extern "C" void hoa_rosen_path_free(void *rosen_path)
{
    delete reinterpret_cast<Path *>(rosen_path);
}

extern "C" void hoa_rosen_path_build(void *rosen_path, const void *verbs,
                                     int32_t verb_count, const void *points,
                                     int32_t point_count, int32_t fill_type)
{
    (void)point_count;
    if (!rosen_path) return;
    Path *p = reinterpret_cast<Path *>(rosen_path);
    p->Reset();
    const uint8_t *v = reinterpret_cast<const uint8_t *>(verbs);
    const float *pts = reinterpret_cast<const float *>(points);
    int32_t pi = 0;
    for (int32_t i = 0; i < verb_count; i++) {
        switch (v[i]) {
            case 0: p->MoveTo(pts[pi * 2], pts[pi * 2 + 1]); pi += 1; break;
            case 1: p->LineTo(pts[pi * 2], pts[pi * 2 + 1]); pi += 1; break;
            case 2:
                p->QuadTo(pts[pi * 2], pts[pi * 2 + 1],
                          pts[(pi + 1) * 2], pts[(pi + 1) * 2 + 1]);
                pi += 2;
                break;
            case 3: // conic: approximate with a quad, weight ignored
                p->QuadTo(pts[pi * 2], pts[pi * 2 + 1],
                          pts[(pi + 1) * 2], pts[(pi + 1) * 2 + 1]);
                pi += 2;
                break;
            case 4:
                p->CubicTo(pts[pi * 2], pts[pi * 2 + 1],
                           pts[(pi + 1) * 2], pts[(pi + 1) * 2 + 1],
                           pts[(pi + 2) * 2], pts[(pi + 2) * 2 + 1]);
                pi += 3;
                break;
            case 5: p->Close(); break;
            default: break;
        }
    }
    p->SetFillStyle(static_cast<PathFillType>(fill_type));
}
