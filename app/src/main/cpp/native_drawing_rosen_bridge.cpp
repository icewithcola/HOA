/*
 * native_drawing_rosen_bridge.cpp -- forward OH_Drawing_* canvas calls that
 * arrive with a foreign (ArkUI-X Rosen) Drawing::Canvas* to the matching
 * Canvas virtual methods implemented by libarkui_android.so.
 *
 * See native_drawing_rosen_bridge.h for the full rationale.
 *
 * Why not the obvious implementations
 * -----------------------------------
 * The canvas a HAP receives from OH_ArkUI_DrawContext_GetCanvas() (via
 * OH_ArkUI_NodeCustomEvent_GetDrawContextInDraw) is an
 * `OHOS::Rosen::ExtendRecordingCanvas`, a subclass of
 * `OHOS::Rosen::Drawing::RecordingCanvas`.  A RecordingCanvas does not paint
 * pixels: its overridden Draw* methods append commands to a DrawCmdList that
 * RenderService replays later.  Two consequences:
 *
 *  1. Calling the base-class symbol directly (e.g. the address of
 *     `CoreCanvas::DrawRect` resolved with dlsym) compiles down to a *static*
 *     call that bypasses the vtable, so RecordingCanvas::DrawRect never runs
 *     and nothing is ever recorded -- draws silently disappear.
 *  2. Calling through the C++ virtual syntax (canvas->DrawRect(...)) would be
 *     correct *if* the class layout matched, but the checked-in
 *     core_canvas.h is from a different revision than the prebuilt
 *     libarkui_android.so: the two disagree by 10+ virtual slots, so the
 *     vtable dispatch lands on the wrong method and crashes.
 *
 * The bridge therefore resolves the *slot index* at runtime: it locates the
 * slot that holds the exported `CoreCanvas::AttachPen` symbol (a method the
 * RecordingCanvas does not override), then addresses every other virtual as
 * `attachPenSlot + delta`, where `delta` is the fixed relative position
 * inside the RecordingCanvas vtable (identical for every build of the same
 * class declaration).  Each slot value is sanity-checked to point into
 * libarkui_android.so's code before being called.
 *
 * Notes on ABI:
 *   - Rosen's Rect / Point / RoundRect are header-only inline types, so no
 *     symbols are needed for them; we construct them on the stack.
 *   - Path is created/destroyed via new/delete (its destructor is exported by
 *     libarkui_android via the vtable).
 *   - GetWidth/GetHeight are non-virtual and resolved by symbol.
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
#include "image/bitmap.h"
#include "image/image.h"
#include "image/image_info.h"
#include "utils/point.h"
#include "utils/sampling_options.h"
#include "utils/rect.h"
#include "utils/round_rect.h"

using namespace OHOS::Rosen::Drawing;

namespace {

template <typename T>
inline T resolve(const char *name)
{
    return reinterpret_cast<T>(dlsym(RTLD_DEFAULT, name));
}

template <typename T>
inline T fn(const char *name)
{
    static T cached = resolve<T>(name);
    return cached;
}

/* Slot offsets relative to AttachPen inside the RecordingCanvas vtable.
 * Derived from the class declaration (see the header comment); the absolute
 * slot index is discovered at runtime. */
struct SlotDelta {
    static constexpr int DrawRect = -60;
    static constexpr int DrawRoundRect = -59;
    static constexpr int DrawArc = -57;
    static constexpr int DrawOval = -55;
    static constexpr int DrawCircle = -54;
    static constexpr int DrawPath = -53;
    static constexpr int DrawColor = -47;
    static constexpr int DrawImageRect = -33;  /* DrawImageRect(image, src, dst, sampling, constraint) */
    static constexpr int DrawTextBlob = -28;
    static constexpr int ClipRect = -25;
    static constexpr int ClipPath = -21;
    static constexpr int Translate = -11;
    static constexpr int Scale = -10;
    static constexpr int Rotate = -9;
    static constexpr int Shear = -8;
    static constexpr int Clear = -6;
    static constexpr int Save = -5;
    static constexpr int SaveLayer = -4;
    static constexpr int Restore = -3;
    static constexpr int AttachPen = 0;
    static constexpr int AttachBrush = 1;
    static constexpr int DetachPen = 3;
    static constexpr int DetachBrush = 4;
};

/* Cached per-process discovery state. */
struct SlotTable {
    bool resolved = false;
    bool ok = false;
    int attachPenSlot = -1;
    void **vtable = nullptr;     /* vtable of the first canvas seen */
    void *textLo = nullptr;      /* sanity range for libarkui_android code */
    void *textHi = nullptr;
};

static SlotTable g_slots;

static bool addr_looks_like_code(void *p)
{
    if (!p) return false;
    uintptr_t v = (uintptr_t)p;
    if (g_slots.textLo && g_slots.textHi) {
        return v >= (uintptr_t)g_slots.textLo && v < (uintptr_t)g_slots.textHi;
    }
    return v > 0x1000;
}

/* Locate the slot holding CoreCanvas::AttachPen by scanning the first
 * canvas's vtable for the exported symbol address. */
static void resolve_slot_table(void *canvas)
{
    if (g_slots.resolved) return;
    g_slots.resolved = true;
    if (!canvas) return;
    void **vt = *(void ***)canvas;
    if (!vt) return;

    void *attachPen = resolve<void *>("_ZN4OHOS5Rosen7Drawing10CoreCanvas9AttachPenERKNS1_3PenE");
    void *getTotalMatrix = resolve<void *>("_ZNK4OHOS5Rosen7Drawing10CoreCanvas14GetTotalMatrixEv");
    if (!attachPen) {
        return;
    }
    if (getTotalMatrix) {
        /* Derive a rough code range from two known libarkui_android symbols:
         * anything between (min-0x2000000) and (max+0x4000000) is plausibly in
         * the same .text as those symbols. */
        uintptr_t lo = (uintptr_t)attachPen, hi = (uintptr_t)getTotalMatrix;
        if (hi < lo) { uintptr_t t = lo; lo = hi; hi = t; }
        g_slots.textLo = (void *)(lo > 0x2000000u ? lo - 0x2000000u : 0);
        g_slots.textHi = (void *)(hi + 0x4000000u);
    }
    for (int i = 0; i < 400; i++) {
        if (vt[i] == attachPen) {
            g_slots.attachPenSlot = i;
            g_slots.vtable = vt;
            g_slots.ok = true;
            return;
        }
    }
}

/* Return the callable vtable entry for `delta` (relative to AttachPen). */
static void *slot_fn(void *canvas, int delta)
{
    if (!canvas) return nullptr;
    resolve_slot_table(canvas);
    if (!g_slots.ok) return nullptr;
    void **vt = *(void ***)canvas;
    if (!vt) return nullptr;
    int idx = g_slots.attachPenSlot + delta;
    if (idx < 0) return nullptr;
    void *f = vt[idx];
    if (!addr_looks_like_code(f)) return nullptr;
    return f;
}

inline Canvas *as_canvas(void *p)
{
    return reinterpret_cast<Canvas *>(p);
}

} // namespace

// ── canvas state ────────────────────────────────────────────────────────
extern "C" void hoa_rosen_save(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Save));
    if (f) f(canvas);
}

extern "C" void hoa_rosen_restore(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Restore));
    if (f) f(canvas);
}

extern "C" void hoa_rosen_save_layer(void *canvas)
{
    using f_t = void (*)(void *, const SaveLayerOps &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::SaveLayer));
    if (!f) return;
    SaveLayerOps ops(nullptr, nullptr, 0);
    f(canvas, ops);
}

extern "C" void hoa_rosen_translate(void *canvas, float dx, float dy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Translate));
    if (f) f(canvas, dx, dy);
}

extern "C" void hoa_rosen_scale(void *canvas, float sx, float sy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Scale));
    if (f) f(canvas, sx, sy);
}

extern "C" void hoa_rosen_rotate(void *canvas, float deg, float px, float py)
{
    using f_t = void (*)(void *, float, float, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Rotate));
    if (f) f(canvas, deg, px, py);
}

extern "C" void hoa_rosen_skew(void *canvas, float sx, float sy)
{
    using f_t = void (*)(void *, float, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Shear));
    if (f) f(canvas, sx, sy);
}

extern "C" void hoa_rosen_clip_rect(void *canvas, float l, float t, float r, float b,
                                    int32_t clip_op, bool aa)
{
    using f_t = void (*)(void *, const Rect &, ClipOp, bool);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::ClipRect));
    if (!f) return;
    Rect rect(l, t, r, b);
    ClipOp op = (clip_op == 1) ? ClipOp::INTERSECT : ClipOp::DIFFERENCE;
    f(canvas, rect, op, aa);
}

extern "C" void hoa_rosen_clip_path(void *canvas, const void *rosen_path, int32_t clip_op, bool aa)
{
    using f_t = void (*)(void *, const Path &, ClipOp, bool);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::ClipPath));
    if (!f || !rosen_path) return;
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
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawColor));
    if (f) f(canvas, argb, static_cast<BlendMode>(blend_mode));
}

extern "C" void hoa_rosen_clear(void *canvas, uint32_t argb)
{
    using f_t = void (*)(void *, uint32_t);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::Clear));
    if (f) f(canvas, argb);
}

extern "C" void hoa_rosen_reset_matrix(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, -13 /* ResetMatrix */));
    if (f) f(canvas);
}

extern "C" int32_t hoa_rosen_get_width(const void *canvas)
{
    if (!canvas) return 0;
    using f_t = int32_t (*)(const void *);
    f_t f = fn<f_t>("_ZNK4OHOS5Rosen7Drawing10CoreCanvas8GetWidthEv");
    return f ? f(canvas) : 0;
}

extern "C" int32_t hoa_rosen_get_height(const void *canvas)
{
    if (!canvas) return 0;
    using f_t = int32_t (*)(const void *);
    f_t f = fn<f_t>("_ZNK4OHOS5Rosen7Drawing10CoreCanvas9GetHeightEv");
    return f ? f(canvas) : 0;
}

// ── paint attach / detach ───────────────────────────────────────────────
extern "C" void hoa_rosen_attach_brush(void *canvas, uint32_t color,
                                       bool anti_alias, int32_t blend_mode)
{
    using f_t = void (*)(void *, const Brush &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::AttachBrush));
    if (!f) return;
    Brush b;
    b.SetColor(color);
    b.SetAntiAlias(anti_alias);
    b.SetBlendMode(static_cast<BlendMode>(blend_mode));
    f(canvas, b);
}

extern "C" void hoa_rosen_attach_pen(void *canvas, uint32_t color, bool anti_alias,
                                     int32_t blend_mode, float width, int32_t cap,
                                     int32_t join, float miter)
{
    using f_t = void (*)(void *, const Pen &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::AttachPen));
    if (!f) return;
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
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DetachBrush));
    if (f) f(canvas);
}

extern "C" void hoa_rosen_detach_pen(void *canvas)
{
    using f_t = void (*)(void *);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DetachPen));
    if (f) f(canvas);
}

// ── draw primitives ─────────────────────────────────────────────────────
extern "C" void hoa_rosen_draw_path(void *canvas, const void *rosen_path)
{
    using f_t = void (*)(void *, const Path &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawPath));
    if (f && rosen_path) f(canvas, *reinterpret_cast<const Path *>(rosen_path));
}

extern "C" void hoa_rosen_draw_rect(void *canvas, float l, float t, float r, float b)
{
    using f_t = void (*)(void *, const Rect &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawRect));
    if (!f) return;
    Rect rect(l, t, r, b);
    f(canvas, rect);
}

extern "C" void hoa_rosen_draw_round_rect(void *canvas, float l, float t, float r,
                                          float b, float rx, float ry)
{
    using f_t = void (*)(void *, const RoundRect &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawRoundRect));
    if (!f) return;
    RoundRect rr(Rect(l, t, r, b), rx, ry);
    f(canvas, rr);
}

extern "C" void hoa_rosen_draw_circle(void *canvas, float cx, float cy, float radius)
{
    using f_t = void (*)(void *, const Point &, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawCircle));
    if (!f) return;
    Point center(cx, cy);
    f(canvas, center, radius);
}

extern "C" void hoa_rosen_draw_oval(void *canvas, float l, float t, float r, float b)
{
    using f_t = void (*)(void *, const Rect &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawOval));
    if (!f) return;
    Rect rect(l, t, r, b);
    f(canvas, rect);
}

extern "C" void hoa_rosen_draw_line(void *canvas, float x0, float y0, float x1, float y1)
{
    using f_t = void (*)(void *, const Point &, const Point &);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, -61 /* DrawLine */));
    if (!f) return;
    Point a(x0, y0), b(x1, y1);
    f(canvas, a, b);
}

extern "C" void hoa_rosen_draw_arc(void *canvas, float l, float t, float r, float b,
                                   float start_deg, float sweep_deg)
{
    using f_t = void (*)(void *, const Rect &, float, float);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawArc));
    if (!f) return;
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


// ── raster image blitting ───────────────────────────────────────────────
// Build a Rosen Drawing::Bitmap / Image from raw pixels and blit it through
// the canvas' (vtable-dispatched) DrawImageRect override.  The ArkUI-X canvas
// is a RecordingCanvas: calling the base-class symbol directly would record
// nothing, so we go through the same slot table as the other draw calls.
extern "C" void hoa_rosen_draw_rgba_pixels(void *canvas, const uint8_t *pixels,
                                           int32_t width, int32_t height, int32_t stride,
                                           int32_t colorType, int32_t alphaType,
                                           float l, float t, float r, float b,
                                           int32_t linearSampling)
{
    if (!canvas || !pixels || width <= 0 || height <= 0) return;
    if (r <= l || b <= t) return;

    Bitmap bm;
    ImageInfo info(width, height, static_cast<ColorType>(colorType),
                   static_cast<AlphaType>(alphaType));
    if (!bm.Build(info, stride)) return;
    bm.SetPixels(const_cast<uint8_t *>(pixels));
    Image img;
    if (!img.BuildFromBitmap(bm, false)) return;

    SamplingOptions sampling(linearSampling ? FilterMode::LINEAR : FilterMode::NEAREST);
    Rect src(0.0f, 0.0f, (float)width, (float)height);
    Rect dst(l, t, r, b);

    using f_t = void (*)(void *, const Image &, const Rect &, const Rect &,
                         const SamplingOptions &, SrcRectConstraint);
    f_t f = reinterpret_cast<f_t>(slot_fn(canvas, SlotDelta::DrawImageRect));
    if (!f) return;
    f(canvas, img, src, dst, sampling, SrcRectConstraint::STRICT_SRC_RECT_CONSTRAINT);
}
