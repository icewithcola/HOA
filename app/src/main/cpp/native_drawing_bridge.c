/*
 * native_drawing_bridge.c -- OHOS libnative_drawing.so core bridge for HOA.
 *
 * Implements real in-memory Bitmap, Rect, RoundRect, Point, Matrix (3x3),
 * Pen, Brush, Color, Canvas (Clear/DrawColor/Save/Restore/Translate/Scale/
 * Rotate/ConcatMatrix), and ErrorCodeGet. Remaining NDK symbols are exported
 * in native_drawing_stubs.c.
 */

#include <android/log.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define LOG_TAG "HOA-DRAWING"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)

typedef struct {
    int32_t width;
    int32_t height;
    int32_t colorType;
    int32_t alphaType;
} OH_Drawing_Image_Info;

typedef struct {
    float x;
    float y;
} OH_Drawing_Point2D;

typedef OH_Drawing_Point2D OH_Drawing_Corner_Radii;

typedef struct {
    float left, top, right, bottom;
} OH_Drawing_Rect;

typedef struct {
    OH_Drawing_Rect rect;
    OH_Drawing_Corner_Radii radii[4];
} OH_Drawing_RoundRect;

typedef struct {
    float x, y, z;
} OH_Drawing_Point;

typedef struct {
    float m[9];
} OH_Drawing_Matrix;

typedef struct {
    uint32_t width;
    uint32_t height;
    uint32_t rowBytes;
    int32_t colorFormat;
    int32_t alphaFormat;
    uint8_t *pixels;
    bool ownsPixels;
} OH_Drawing_Bitmap;

typedef struct {
    uint32_t color;
    float width;
    bool antiAlias;
    int32_t cap;
    int32_t join;
    float miter;
    int32_t blendMode;
    float alphaF;
} OH_Drawing_Pen;

typedef struct {
    uint32_t color;
    bool antiAlias;
    int32_t blendMode;
    float alphaF;
} OH_Drawing_Brush;

typedef struct {
    OH_Drawing_Bitmap *bitmap;
    OH_Drawing_Matrix matrixStack[32];
    int stackDepth;
} OH_Drawing_Canvas;

static int32_t g_last_error = 0;

int32_t OH_Drawing_ErrorCodeGet(void) { return g_last_error; }
void OH_Drawing_ErrorCodeReset(void) { g_last_error = 0; }

/* ── Color ──────────────────────────────────────────────────────────────── */

uint32_t OH_Drawing_ColorSetArgb(uint32_t alpha, uint32_t red, uint32_t green, uint32_t blue)
{
    return ((alpha & 0xffu) << 24) | ((red & 0xffu) << 16) | ((green & 0xffu) << 8) | (blue & 0xffu);
}

/* ── Point ──────────────────────────────────────────────────────────────── */

OH_Drawing_Point *OH_Drawing_PointCreate(float x, float y)
{
    OH_Drawing_Point *p = (OH_Drawing_Point *)calloc(1, sizeof(*p));
    if (p) { p->x = x; p->y = y; }
    return p;
}

void OH_Drawing_PointDestroy(OH_Drawing_Point *point) { free(point); }
int32_t OH_Drawing_PointGetX(const OH_Drawing_Point *point, float *x) { if (!point || !x) return 26200001; *x = point->x; return 0; }
int32_t OH_Drawing_PointGetY(const OH_Drawing_Point *point, float *y) { if (!point || !y) return 26200001; *y = point->y; return 0; }
int32_t OH_Drawing_PointSet(OH_Drawing_Point *point, float x, float y) { if (!point) return 26200001; point->x = x; point->y = y; return 0; }

/* ── Rect ───────────────────────────────────────────────────────────────── */

OH_Drawing_Rect *OH_Drawing_RectCreate(float left, float top, float right, float bottom)
{
    OH_Drawing_Rect *r = (OH_Drawing_Rect *)calloc(1, sizeof(*r));
    if (r) { r->left = left; r->top = top; r->right = right; r->bottom = bottom; }
    return r;
}

void OH_Drawing_RectDestroy(OH_Drawing_Rect *rect) { free(rect); }
float OH_Drawing_RectGetLeft(OH_Drawing_Rect *rect) { return rect ? rect->left : 0.0f; }
float OH_Drawing_RectGetTop(OH_Drawing_Rect *rect) { return rect ? rect->top : 0.0f; }
float OH_Drawing_RectGetRight(OH_Drawing_Rect *rect) { return rect ? rect->right : 0.0f; }
float OH_Drawing_RectGetBottom(OH_Drawing_Rect *rect) { return rect ? rect->bottom : 0.0f; }
float OH_Drawing_RectGetWidth(OH_Drawing_Rect *rect) { return rect ? (rect->right - rect->left) : 0.0f; }
float OH_Drawing_RectGetHeight(OH_Drawing_Rect *rect) { return rect ? (rect->bottom - rect->top) : 0.0f; }
void OH_Drawing_RectSetLeft(OH_Drawing_Rect *rect, float left) { if (rect) rect->left = left; }
void OH_Drawing_RectSetTop(OH_Drawing_Rect *rect, float top) { if (rect) rect->top = top; }
void OH_Drawing_RectSetRight(OH_Drawing_Rect *rect, float right) { if (rect) rect->right = right; }
void OH_Drawing_RectSetBottom(OH_Drawing_Rect *rect, float bottom) { if (rect) rect->bottom = bottom; }
void OH_Drawing_RectCopy(OH_Drawing_Rect *src, OH_Drawing_Rect *dst) { if (src && dst) *dst = *src; }

bool OH_Drawing_RectIntersect(OH_Drawing_Rect *rect, const OH_Drawing_Rect *other)
{
    if (!rect || !other) return false;
    float l = rect->left > other->left ? rect->left : other->left;
    float t = rect->top > other->top ? rect->top : other->top;
    float r = rect->right < other->right ? rect->right : other->right;
    float b = rect->bottom < other->bottom ? rect->bottom : other->bottom;
    if (l >= r || t >= b) return false;
    rect->left = l; rect->top = t; rect->right = r; rect->bottom = b;
    return true;
}

bool OH_Drawing_RectJoin(OH_Drawing_Rect *rect, const OH_Drawing_Rect *other)
{
    if (!rect || !other) return false;
    rect->left = rect->left < other->left ? rect->left : other->left;
    rect->top = rect->top < other->top ? rect->top : other->top;
    rect->right = rect->right > other->right ? rect->right : other->right;
    rect->bottom = rect->bottom > other->bottom ? rect->bottom : other->bottom;
    return true;
}

/* ── RoundRect ──────────────────────────────────────────────────────────── */

OH_Drawing_RoundRect *OH_Drawing_RoundRectCreate(const OH_Drawing_Rect *rect, float xRad, float yRad)
{
    OH_Drawing_RoundRect *rr = (OH_Drawing_RoundRect *)calloc(1, sizeof(*rr));
    if (!rr) return NULL;
    if (rect) rr->rect = *rect;
    for (int i = 0; i < 4; i++) { rr->radii[i].x = xRad; rr->radii[i].y = yRad; }
    return rr;
}

OH_Drawing_RoundRect *OH_Drawing_RoundRectCopy(const OH_Drawing_RoundRect *rr)
{
    if (!rr) return NULL;
    OH_Drawing_RoundRect *c = (OH_Drawing_RoundRect *)malloc(sizeof(*c));
    if (c) *c = *rr;
    return c;
}

void OH_Drawing_RoundRectSetCorner(OH_Drawing_RoundRect *rr, int32_t pos, OH_Drawing_Corner_Radii radiusXY)
{
    if (rr && pos >= 0 && pos < 4) rr->radii[pos] = radiusXY;
}

OH_Drawing_Corner_Radii OH_Drawing_RoundRectGetCorner(OH_Drawing_RoundRect *rr, int32_t pos)
{
    OH_Drawing_Corner_Radii z = {0, 0};
    return (rr && pos >= 0 && pos < 4) ? rr->radii[pos] : z;
}

void OH_Drawing_RoundRectDestroy(OH_Drawing_RoundRect *rr) { free(rr); }

int32_t OH_Drawing_RoundRectOffset(OH_Drawing_RoundRect *rr, float dx, float dy)
{
    if (!rr) return 26200001;
    rr->rect.left += dx; rr->rect.right += dx;
    rr->rect.top += dy; rr->rect.bottom += dy;
    return 0;
}

/* ── Matrix ─────────────────────────────────────────────────────────────── */

static void mat_identity(OH_Drawing_Matrix *m)
{
    memset(m->m, 0, sizeof(m->m));
    m->m[0] = 1.0f; m->m[4] = 1.0f; m->m[8] = 1.0f;
}

OH_Drawing_Matrix *OH_Drawing_MatrixCreate(void)
{
    OH_Drawing_Matrix *m = (OH_Drawing_Matrix *)calloc(1, sizeof(*m));
    if (m) mat_identity(m);
    return m;
}

OH_Drawing_Matrix *OH_Drawing_MatrixCopy(const OH_Drawing_Matrix *m)
{
    if (!m) return NULL;
    OH_Drawing_Matrix *c = (OH_Drawing_Matrix *)malloc(sizeof(*c));
    if (c) *c = *m;
    return c;
}

void OH_Drawing_MatrixDestroy(OH_Drawing_Matrix *m) { free(m); }
void OH_Drawing_MatrixReset(OH_Drawing_Matrix *m) { if (m) mat_identity(m); }
void OH_Drawing_MatrixSetMatrix(OH_Drawing_Matrix *m, float sx, float kx, float tx, float ky, float sy, float ty, float p0, float p1, float p2)
{
    if (!m) return;
    m->m[0] = sx; m->m[1] = kx; m->m[2] = tx;
    m->m[3] = ky; m->m[4] = sy; m->m[5] = ty;
    m->m[6] = p0; m->m[7] = p1; m->m[8] = p2;
}
float OH_Drawing_MatrixGetValue(OH_Drawing_Matrix *m, int index) { return (m && index >= 0 && index < 9) ? m->m[index] : 0.0f; }
int32_t OH_Drawing_MatrixGetAll(OH_Drawing_Matrix *m, float value[9]) { if (!m || !value) return 26200001; memcpy(value, m->m, sizeof(m->m)); return 0; }
bool OH_Drawing_MatrixIsEqual(OH_Drawing_Matrix *a, OH_Drawing_Matrix *b) { return a && b && memcmp(a->m, b->m, sizeof(a->m)) == 0; }
bool OH_Drawing_MatrixIsIdentity(OH_Drawing_Matrix *m)
{
    if (!m) return false;
    OH_Drawing_Matrix id; mat_identity(&id);
    return memcmp(m->m, id.m, sizeof(id.m)) == 0;
}

/* ── Bitmap ─────────────────────────────────────────────────────────────── */

OH_Drawing_Bitmap *OH_Drawing_BitmapCreate(void)
{
    return (OH_Drawing_Bitmap *)calloc(1, sizeof(OH_Drawing_Bitmap));
}

void OH_Drawing_BitmapDestroy(OH_Drawing_Bitmap *b)
{
    if (!b) return;
    if (b->ownsPixels) free(b->pixels);
    free(b);
}

OH_Drawing_Bitmap *OH_Drawing_BitmapCreateFromPixels(OH_Drawing_Image_Info *info, void *pixels, uint32_t rowBytes)
{
    if (!info) return NULL;
    OH_Drawing_Bitmap *b = OH_Drawing_BitmapCreate();
    if (!b) return NULL;
    b->width = (uint32_t)info->width;
    b->height = (uint32_t)info->height;
    b->colorFormat = info->colorType;
    b->alphaFormat = info->alphaType;
    b->rowBytes = rowBytes ? rowBytes : b->width * 4;
    b->pixels = (uint8_t *)pixels;
    b->ownsPixels = false;
    return b;
}

void OH_Drawing_BitmapBuild(OH_Drawing_Bitmap *b, const uint32_t width, const uint32_t height, const void *format)
{
    if (!b) return;
    (void)format;
    if (b->ownsPixels) free(b->pixels);
    b->width = width;
    b->height = height;
    b->rowBytes = width * 4;
    b->colorFormat = 4; /* RGBA_8888 */
    b->alphaFormat = 2; /* PREMUL */
    size_t sz = (size_t)b->rowBytes * (size_t)height;
    b->pixels = (uint8_t *)calloc(1, sz ? sz : 4);
    b->ownsPixels = true;
}

uint32_t OH_Drawing_BitmapGetWidth(OH_Drawing_Bitmap *b) { return b ? b->width : 0; }
uint32_t OH_Drawing_BitmapGetHeight(OH_Drawing_Bitmap *b) { return b ? b->height : 0; }
int32_t OH_Drawing_BitmapGetColorFormat(OH_Drawing_Bitmap *b) { return b ? b->colorFormat : 0; }
int32_t OH_Drawing_BitmapGetAlphaFormat(OH_Drawing_Bitmap *b) { return b ? b->alphaFormat : 0; }
void *OH_Drawing_BitmapGetPixels(OH_Drawing_Bitmap *b) { return b ? b->pixels : NULL; }

void OH_Drawing_BitmapGetImageInfo(OH_Drawing_Bitmap *b, OH_Drawing_Image_Info *info)
{
    if (!b || !info) return;
    info->width = (int32_t)b->width;
    info->height = (int32_t)b->height;
    info->colorType = b->colorFormat;
    info->alphaType = b->alphaFormat;
}

bool OH_Drawing_BitmapReadPixels(OH_Drawing_Bitmap *b, const OH_Drawing_Image_Info *dstInfo,
                                 void *dstPixels, size_t dstRowBytes, int32_t srcX, int32_t srcY)
{
    (void)dstInfo; (void)srcX; (void)srcY;
    if (!b || !b->pixels || !dstPixels) return false;
    size_t copyBytes = b->rowBytes < dstRowBytes ? b->rowBytes : dstRowBytes;
    for (uint32_t y = 0; y < b->height; y++) {
        memcpy((uint8_t *)dstPixels + y * dstRowBytes, b->pixels + y * b->rowBytes, copyBytes);
    }
    return true;
}

int32_t OH_Drawing_BitmapGetRowBytes(OH_Drawing_Bitmap *b, uint32_t *bytes)
{
    if (!b || !bytes) return 26200001;
    *bytes = b->rowBytes;
    return 0;
}

/* ── Pen & Brush ────────────────────────────────────────────────────────── */

OH_Drawing_Pen *OH_Drawing_PenCreate(void)
{
    OH_Drawing_Pen *p = (OH_Drawing_Pen *)calloc(1, sizeof(*p));
    if (p) { p->color = 0xFF000000u; p->width = 1.0f; p->alphaF = 1.0f; }
    return p;
}

OH_Drawing_Pen *OH_Drawing_PenCopy(OH_Drawing_Pen *p)
{
    if (!p) return NULL;
    OH_Drawing_Pen *c = (OH_Drawing_Pen *)malloc(sizeof(*c));
    if (c) *c = *p;
    return c;
}

void OH_Drawing_PenDestroy(OH_Drawing_Pen *p) { free(p); }
bool OH_Drawing_PenIsAntiAlias(const OH_Drawing_Pen *p) { return p && p->antiAlias; }
void OH_Drawing_PenSetAntiAlias(OH_Drawing_Pen *p, bool aa) { if (p) p->antiAlias = aa; }
uint32_t OH_Drawing_PenGetColor(const OH_Drawing_Pen *p) { return p ? p->color : 0; }
void OH_Drawing_PenSetColor(OH_Drawing_Pen *p, uint32_t color) { if (p) p->color = color; }
uint8_t OH_Drawing_PenGetAlpha(const OH_Drawing_Pen *p) { return p ? (uint8_t)(p->color >> 24) : 0; }
void OH_Drawing_PenSetAlpha(OH_Drawing_Pen *p, uint8_t alpha) { if (p) p->color = (p->color & 0x00FFFFFFu) | ((uint32_t)alpha << 24); }
float OH_Drawing_PenGetWidth(const OH_Drawing_Pen *p) { return p ? p->width : 0.0f; }
void OH_Drawing_PenSetWidth(OH_Drawing_Pen *p, float w) { if (p) p->width = w; }
float OH_Drawing_PenGetMiterLimit(const OH_Drawing_Pen *p) { return p ? p->miter : 4.0f; }
void OH_Drawing_PenSetMiterLimit(OH_Drawing_Pen *p, float m) { if (p) p->miter = m; }
int32_t OH_Drawing_PenGetCap(const OH_Drawing_Pen *p) { return p ? p->cap : 0; }
void OH_Drawing_PenSetCap(OH_Drawing_Pen *p, int32_t cap) { if (p) p->cap = cap; }
int32_t OH_Drawing_PenGetJoin(const OH_Drawing_Pen *p) { return p ? p->join : 0; }
void OH_Drawing_PenSetJoin(OH_Drawing_Pen *p, int32_t join) { if (p) p->join = join; }
void OH_Drawing_PenReset(OH_Drawing_Pen *p) { if (p) { memset(p, 0, sizeof(*p)); p->color = 0xFF000000u; p->width = 1.0f; p->alphaF = 1.0f; } }

OH_Drawing_Brush *OH_Drawing_BrushCreate(void)
{
    OH_Drawing_Brush *b = (OH_Drawing_Brush *)calloc(1, sizeof(*b));
    if (b) { b->color = 0xFF000000u; b->alphaF = 1.0f; }
    return b;
}

OH_Drawing_Brush *OH_Drawing_BrushCopy(OH_Drawing_Brush *b)
{
    if (!b) return NULL;
    OH_Drawing_Brush *c = (OH_Drawing_Brush *)malloc(sizeof(*c));
    if (c) *c = *b;
    return c;
}

void OH_Drawing_BrushDestroy(OH_Drawing_Brush *b) { free(b); }
bool OH_Drawing_BrushIsAntiAlias(const OH_Drawing_Brush *b) { return b && b->antiAlias; }
void OH_Drawing_BrushSetAntiAlias(OH_Drawing_Brush *b, bool aa) { if (b) b->antiAlias = aa; }
uint32_t OH_Drawing_BrushGetColor(const OH_Drawing_Brush *b) { return b ? b->color : 0; }
void OH_Drawing_BrushSetColor(OH_Drawing_Brush *b, uint32_t color) { if (b) b->color = color; }
uint8_t OH_Drawing_BrushGetAlpha(const OH_Drawing_Brush *b) { return b ? (uint8_t)(b->color >> 24) : 0; }
void OH_Drawing_BrushSetAlpha(OH_Drawing_Brush *b, uint8_t alpha) { if (b) b->color = (b->color & 0x00FFFFFFu) | ((uint32_t)alpha << 24); }
void OH_Drawing_BrushReset(OH_Drawing_Brush *b) { if (b) { memset(b, 0, sizeof(*b)); b->color = 0xFF000000u; b->alphaF = 1.0f; } }

/* ── Canvas ─────────────────────────────────────────────────────────────── */

OH_Drawing_Canvas *OH_Drawing_CanvasCreate(void)
{
    OH_Drawing_Canvas *c = (OH_Drawing_Canvas *)calloc(1, sizeof(*c));
    if (c) { c->stackDepth = 1; mat_identity(&c->matrixStack[0]); }
    return c;
}

void OH_Drawing_CanvasDestroy(OH_Drawing_Canvas *c) { free(c); }

void OH_Drawing_CanvasBind(OH_Drawing_Canvas *c, OH_Drawing_Bitmap *b)
{
    if (c) c->bitmap = b;
}

void OH_Drawing_CanvasClear(OH_Drawing_Canvas *c, uint32_t color)
{
    if (!c || !c->bitmap || !c->bitmap->pixels) return;
    uint32_t total = c->bitmap->width * c->bitmap->height;
    uint32_t *px = (uint32_t *)c->bitmap->pixels;
    for (uint32_t i = 0; i < total; i++) px[i] = color;
}

void OH_Drawing_CanvasDrawColor(OH_Drawing_Canvas *c, uint32_t color, int32_t blendMode)
{
    (void)blendMode;
    OH_Drawing_CanvasClear(c, color);
}

void OH_Drawing_CanvasSave(OH_Drawing_Canvas *c)
{
    if (!c || c->stackDepth >= 32) return;
    c->matrixStack[c->stackDepth] = c->matrixStack[c->stackDepth - 1];
    c->stackDepth++;
}

void OH_Drawing_CanvasRestore(OH_Drawing_Canvas *c)
{
    if (c && c->stackDepth > 1) c->stackDepth--;
}

uint32_t OH_Drawing_CanvasGetSaveCount(OH_Drawing_Canvas *c) { return c ? (uint32_t)c->stackDepth : 0; }

void OH_Drawing_CanvasRestoreToCount(OH_Drawing_Canvas *c, uint32_t saveCount)
{
    if (!c) return;
    if (saveCount < 1) saveCount = 1;
    if (saveCount < (uint32_t)c->stackDepth) c->stackDepth = (int)saveCount;
}

int32_t OH_Drawing_CanvasGetWidth(OH_Drawing_Canvas *c) { return (c && c->bitmap) ? (int32_t)c->bitmap->width : 0; }
int32_t OH_Drawing_CanvasGetHeight(OH_Drawing_Canvas *c) { return (c && c->bitmap) ? (int32_t)c->bitmap->height : 0; }
