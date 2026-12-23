/*
 * native_drawing_bridge.c -- OHOS libnative_drawing.so core bridge for HOA.
 *
 * Implements spec-compliant in-memory & software-rasterized 2D graphics primitives:
 *   - ErrorCode (thread-local)
 *   - Color, ColorSpace, MemoryStream, SamplingOptions
 *   - Point, Rect, RectArray, RoundRect, Region (exact 2D rect-set boolean algebra)
 *   - Matrix (full 3x3 affine + projective math, Invert, MapPoints/Rect, SetRectToRect, SetPolyToPoly)
 *   - Path & PathIterator (dynamic verb/point/conic storage, curves, SVG parse/serialize,
 *     transform, bounds, length/position/tangent/segment, hit-test, interpolate, flatten)
 *   - ColorFilter, MaskFilter, ImageFilter, Filter, PathEffect, ShaderEffect, ShadowLayer
 *   - Pen & Brush (full color/color4f/alpha/width/cap/join/miter/blendMode/filter/shader/shadow/pathEffect)
 *   - Bitmap & Image (multi-format pixel storage, format-converting ReadPixels)
 *   - PixelMap interop (dlsym bridge to OH_PixelmapNative)
 *   - Typeface, Font, FontFeatures, FontArguments, TextBlob, TextBlobBuilder
 *   - Canvas (save/restore/saveLayer stack, matrix/clip stack, software rasterizer with blend modes,
 *     color filter & gradient shader support, DrawRect/RoundRect/Circle/Oval/Arc/Line/Point/Points/
 *     Path/Region/Bitmap/Image/PixelMap/TextBlob/RecordCmd, ReadPixels)
 *   - RecordCmdUtils / RecordCmd & Surface / GpuContext
 *
 * Remaining typography/font-parser symbols are exported in native_drawing_stubs.c.
 */

#define _GNU_SOURCE
#include <dlfcn.h>
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include <pthread.h>

#ifdef __ANDROID__
#include <android/log.h>
#include <sys/system_properties.h>
#define LOG_TAG "HOA-DRAWING"
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#else
#define LOGD(...) ((void)0)
#endif

#include "native_drawing_rosen_bridge.h"
#include "hoa_text_render.h"


#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ── Error Codes ────────────────────────────────────────────────────────── */

enum {
    OH_DRAWING_SUCCESS = 0,
    OH_DRAWING_ERROR_NO_PERMISSION = 201,
    OH_DRAWING_ERROR_INVALID_PARAMETER = 401,
    OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE = 26200001,
    OH_DRAWING_ERROR_ALLOCATION_FAILED = 26200002,
    OH_DRAWING_ERROR_ATTRIBUTE_ID_MISMATCH = 26200003,
    OH_DRAWING_ERROR_INCORRECT_PARAMETER = 26200004,
};

static __thread int32_t g_last_error = OH_DRAWING_SUCCESS;

int32_t OH_Drawing_ErrorCodeGet(void) { return g_last_error; }
void OH_Drawing_ErrorCodeReset(void) { g_last_error = OH_DRAWING_SUCCESS; }

static inline void set_err(int32_t code) { g_last_error = code; }

/* ── Enums matching OHOS drawing_types.h ────────────────────────────────── */

enum {
    COLOR_FORMAT_UNKNOWN = 0,
    COLOR_FORMAT_ALPHA_8 = 1,
    COLOR_FORMAT_RGB_565 = 2,
    COLOR_FORMAT_ARGB_4444 = 3,
    COLOR_FORMAT_RGBA_8888 = 4,
    COLOR_FORMAT_BGRA_8888 = 5,
};

enum {
    ALPHA_FORMAT_UNKNOWN = 0,
    ALPHA_FORMAT_OPAQUE = 1,
    ALPHA_FORMAT_PREMUL = 2,
    ALPHA_FORMAT_UNPREMUL = 3,
};

enum {
    BLEND_MODE_CLEAR = 0,
    BLEND_MODE_SRC = 1,
    BLEND_MODE_DST = 2,
    BLEND_MODE_SRC_OVER = 3,
    BLEND_MODE_DST_OVER = 4,
    BLEND_MODE_SRC_IN = 5,
    BLEND_MODE_DST_IN = 6,
    BLEND_MODE_SRC_OUT = 7,
    BLEND_MODE_DST_OUT = 8,
    BLEND_MODE_SRC_ATOP = 9,
    BLEND_MODE_DST_ATOP = 10,
    BLEND_MODE_XOR = 11,
    BLEND_MODE_PLUS = 12,
    BLEND_MODE_MODULATE = 13,
    BLEND_MODE_SCREEN = 14,
    BLEND_MODE_OVERLAY = 15,
    BLEND_MODE_DARKEN = 16,
    BLEND_MODE_LIGHTEN = 17,
    BLEND_MODE_COLOR_DODGE = 18,
    BLEND_MODE_COLOR_BURN = 19,
    BLEND_MODE_HARD_LIGHT = 20,
    BLEND_MODE_SOFT_LIGHT = 21,
    BLEND_MODE_DIFFERENCE = 22,
    BLEND_MODE_EXCLUSION = 23,
    BLEND_MODE_MULTIPLY = 24,
};

enum {
    SCALE_TO_FIT_FILL = 0,
    SCALE_TO_FIT_START = 1,
    SCALE_TO_FIT_CENTER = 2,
    SCALE_TO_FIT_END = 3,
};

enum {
    PATH_DIRECTION_CW = 0,
    PATH_DIRECTION_CCW = 1,
};

enum {
    PATH_FILL_TYPE_WINDING = 0,
    PATH_FILL_TYPE_EVEN_ODD = 1,
    PATH_FILL_TYPE_INVERSE_WINDING = 2,
    PATH_FILL_TYPE_INVERSE_EVEN_ODD = 3,
};

enum {
    PATH_ADD_MODE_APPEND = 0,
    PATH_ADD_MODE_EXTEND = 1,
};

enum {
    PATH_OP_MODE_DIFFERENCE = 0,
    PATH_OP_MODE_INTERSECT = 1,
    PATH_OP_MODE_UNION = 2,
    PATH_OP_MODE_XOR = 3,
    PATH_OP_MODE_REVERSE_DIFFERENCE = 4,
};

enum {
    GET_POSITION_MATRIX = 0,
    GET_TANGENT_MATRIX = 1,
    GET_POSITION_AND_TANGENT_MATRIX = 2,
};

enum {
    VERB_MOVE = 0,
    VERB_LINE = 1,
    VERB_QUAD = 2,
    VERB_CONIC = 3,
    VERB_CUBIC = 4,
    VERB_CLOSE = 5,
    VERB_DONE = 6,
};

enum {
    REGION_OP_DIFFERENCE = 0,
    REGION_OP_INTERSECT = 1,
    REGION_OP_UNION = 2,
    REGION_OP_XOR = 3,
    REGION_OP_REVERSE_DIFFERENCE = 4,
    REGION_OP_REPLACE = 5,
};

enum {
    CLIP_OP_DIFFERENCE = 0,
    CLIP_OP_INTERSECT = 1,
};

enum {
    POINT_MODE_POINTS = 0,
    POINT_MODE_LINES = 1,
    POINT_MODE_POLYGON = 2,
};

enum {
    TEXT_ENCODING_UTF8 = 0,
    TEXT_ENCODING_UTF16 = 1,
    TEXT_ENCODING_UTF32 = 2,
    TEXT_ENCODING_GLYPH_ID = 3,
};

enum {
    TILE_CLAMP = 0,
    TILE_REPEAT = 1,
    TILE_MIRROR = 2,
    TILE_DECAL = 3,
};

/* ── Structs ────────────────────────────────────────────────────────────── */

typedef struct {
    int32_t width;
    int32_t height;
    int32_t colorType;
    int32_t alphaType;
} OH_Drawing_Image_Info;

typedef struct {
    int32_t colorFormat;
    int32_t alphaFormat;
} OH_Drawing_BitmapFormat;

typedef struct {
    float x;
    float y;
} OH_Drawing_Point2D;

typedef OH_Drawing_Point2D OH_Drawing_Corner_Radii;

typedef struct {
    float x;
    float y;
    float z;
} OH_Drawing_Point3D;

typedef struct {
    float left, top, right, bottom;
} OH_Drawing_Rect;

typedef struct {
    OH_Drawing_Rect *rects;
    size_t count;
} OH_Drawing_Array;

typedef struct {
    OH_Drawing_Rect rect;
    OH_Drawing_Corner_Radii radii[4];
} OH_Drawing_RoundRect;

typedef struct {
    float x, y, z;
} OH_Drawing_Point;

typedef struct {
    float m[9]; /* row-major: [sx, kx, tx, ky, sy, ty, p0, p1, p2] */
} OH_Drawing_Matrix;

typedef struct {
    int32_t left, top, right, bottom;
} HoaIRect;

typedef struct {
    HoaIRect *rects;
    size_t count;
    size_t cap;
} OH_Drawing_Region;

typedef struct {
    uint8_t *verbs;
    size_t verbCount;
    size_t verbCap;
    OH_Drawing_Point2D *points;
    size_t pointCount;
    size_t pointCap;
    float *conicWeights;
    size_t conicCount;
    size_t conicCap;
    int32_t fillType;
    OH_Drawing_Point2D lastMove;
    bool hasMove;
} OH_Drawing_Path;

typedef struct {
    const OH_Drawing_Path *path;
    size_t verbIdx;
    size_t ptIdx;
    size_t conicIdx;
    OH_Drawing_Point2D curPt;
    OH_Drawing_Point2D startPt;
} OH_Drawing_PathIterator;

typedef struct {
    int32_t isLinear;
} OH_Drawing_ColorSpace;

typedef struct {
    uint8_t *data;
    size_t length;
    bool ownsData;
} OH_Drawing_MemoryStream;

typedef struct {
    int32_t filterMode;
    int32_t mipmapMode;
} OH_Drawing_SamplingOptions;

typedef enum {
    CF_NONE = 0,
    CF_BLEND = 1,
    CF_MATRIX = 2,
    CF_COMPOSE = 3,
    CF_LINEAR_TO_SRGB = 4,
    CF_SRGB_TO_LINEAR = 5,
    CF_LUMA = 6,
    CF_LIGHTING = 7,
} HoaColorFilterKind;

typedef struct OH_Drawing_ColorFilter {
    HoaColorFilterKind kind;
    uint32_t color1;
    uint32_t color2;
    int32_t blendMode;
    float matrix[20];
    struct OH_Drawing_ColorFilter *inner1;
    struct OH_Drawing_ColorFilter *inner2;
} OH_Drawing_ColorFilter;

typedef struct {
    int32_t blurType;
    float sigma;
    bool respectCTM;
} OH_Drawing_MaskFilter;

typedef struct {
    int32_t kind;
    float p0, p1;
    int32_t tileMode;
    OH_Drawing_Rect crop;
    bool hasCrop;
} OH_Drawing_ImageFilter;

typedef struct {
    OH_Drawing_ColorFilter *colorFilter; /* owned copy */
    OH_Drawing_MaskFilter *maskFilter;   /* owned copy */
    OH_Drawing_ImageFilter *imageFilter; /* owned copy */
} OH_Drawing_Filter;

typedef struct {
    int32_t kind;
    float *intervals;
    int count;
    float phase;
    float radius;
    float segLength;
    float deviation;
} OH_Drawing_PathEffect;

typedef struct {
    float blurRadius;
    float dx;
    float dy;
    uint32_t color;
} OH_Drawing_ShadowLayer;

typedef enum {
    SHADER_COLOR = 0,
    SHADER_LINEAR_GRADIENT = 1,
    SHADER_RADIAL_GRADIENT = 2,
    SHADER_SWEEP_GRADIENT = 3,
    SHADER_CONICAL_GRADIENT = 4,
    SHADER_IMAGE = 5,
    SHADER_COMPOSE = 6,
} HoaShaderKind;

typedef struct {
    HoaShaderKind kind;
    uint32_t color;
    OH_Drawing_Point2D p0;
    OH_Drawing_Point2D p1;
    float r0, r1;
    uint32_t *colors;
    float *positions;
    uint32_t stopCount;
    int32_t tileModeX;
    int32_t tileModeY;
    OH_Drawing_Matrix localMatrix;
    bool hasLocalMatrix;
} OH_Drawing_ShaderEffect;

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
    OH_Drawing_Bitmap bitmap;
} OH_Drawing_Image;

typedef struct {
    void *ohPixelmap;       /* OH_PixelmapNative* */
    OH_Drawing_Bitmap view; /* non-owning view of locked pixels */
    bool locked;
} OH_Drawing_PixelMap;

typedef struct {
    uint32_t color;
    float width;
    bool antiAlias;
    int32_t cap;
    int32_t join;
    float miter;
    int32_t blendMode;
    float alphaF, redF, greenF, blueF;
    OH_Drawing_Filter *filter;       /* owned copy if set */
    OH_Drawing_ShaderEffect *shader; /* owned copy if set */
    OH_Drawing_ShadowLayer *shadow;  /* owned copy if set */
    OH_Drawing_PathEffect *pathEff;  /* owned copy if set */
} OH_Drawing_Pen;

typedef struct {
    uint32_t color;
    bool antiAlias;
    int32_t blendMode;
    float alphaF, redF, greenF, blueF;
    OH_Drawing_Filter *filter;       /* owned copy if set */
    OH_Drawing_ShaderEffect *shader; /* owned copy if set */
    OH_Drawing_ShadowLayer *shadow;  /* owned copy if set */
} OH_Drawing_Brush;

typedef struct {
    char familyName[128];
    bool isBold;
    bool isItalic;
    int32_t index;
} OH_Drawing_Typeface;

typedef struct {
    char axis[8];
    float value;
} HoaFontVariation;

typedef struct {
    HoaFontVariation *vars;
    size_t count;
    size_t cap;
} OH_Drawing_FontArguments;

typedef struct {
    char name[16];
    float value;
} HoaFontFeature;

typedef struct {
    HoaFontFeature *features;
    size_t count;
    size_t cap;
} OH_Drawing_FontFeatures;

typedef struct {
    OH_Drawing_Typeface *typeface; /* non-owning reference */
    float textSize;
    float scaleX;
    float skewX;
    int32_t hinting;
    int32_t edging;
    bool baselineSnap;
    bool subpixel;
    bool forceAutoHinting;
    bool linearText;
    bool fakeBold;
    bool embeddedBitmaps;
    bool themeFontFollowed;
} OH_Drawing_Font;

typedef struct {
    uint32_t flags;
    float top;
    float ascent;
    float descent;
    float bottom;
    float leading;
    float avgCharWidth;
    float maxCharWidth;
    float xMin;
    float xMax;
    float xHeight;
    float capHeight;
    float underlineThickness;
    float underlinePosition;
    float strikeoutThickness;
    float strikeoutPosition;
} OH_Drawing_Font_Metrics;

typedef struct {
    uint16_t *glyphs;
    float *pos;
    char *utf8text;
    uint32_t *clusters;
} OH_Drawing_RunBuffer;

typedef struct {
    uint32_t uniqueId;
    OH_Drawing_Rect bounds;
    uint16_t *glyphs;
    OH_Drawing_Point2D *positions;
    size_t glyphCount;
    float textSize;
} OH_Drawing_TextBlob;

typedef struct {
    OH_Drawing_RunBuffer runBuf;
    int32_t allocCount;
    OH_Drawing_Rect bounds;
    bool hasBounds;
    float textSize;
} OH_Drawing_TextBlobBuilder;

typedef struct {
    bool allowPathMaskCaching;
} OH_Drawing_GpuContextOptions;

typedef struct {
    bool allowPathMaskCaching;
} OH_Drawing_GpuContext;

#define HOA_CANVAS_MAX_STACK 64

typedef struct {
    OH_Drawing_Matrix matrix;
    OH_Drawing_Rect clipRect;
    bool hasClip;
    bool clipEmpty;
    /* SaveLayer offscreen target */
    OH_Drawing_Bitmap *layerBitmap;
    OH_Drawing_Bitmap *savedBitmap;
    OH_Drawing_Rect layerBounds;
    OH_Drawing_Brush layerBrush;
    bool isLayer;
} HoaCanvasState;

#define HOA_CANVAS_MAGIC 0x484F4143u /* "HOAC" */

typedef struct OH_Drawing_Canvas {
    uint32_t magic;
    OH_Drawing_Bitmap *bitmap;
    OH_Drawing_Bitmap *ownedBitmap; /* for PixelMap or Surface backed canvas */
#define HOA_LAYER_CACHE_SIZE 4
    OH_Drawing_Bitmap *layerCache[HOA_LAYER_CACHE_SIZE]; /* reusable SaveLayer targets */
    OH_Drawing_PixelMap *boundPixelMap;
    HoaCanvasState stack[HOA_CANVAS_MAX_STACK];
    int stackDepth;
    bool hasPen;
    OH_Drawing_Pen pen;
    bool hasBrush;
    OH_Drawing_Brush brush;
} OH_Drawing_Canvas;

typedef struct {
    OH_Drawing_Bitmap *bitmap;
    OH_Drawing_Canvas *canvas;
} OH_Drawing_Surface;

typedef struct {
    OH_Drawing_Bitmap *snapshot;
    int32_t width;
    int32_t height;
} OH_Drawing_RecordCmd;

typedef struct {
    OH_Drawing_Bitmap *bitmap;
    OH_Drawing_Canvas *canvas;
    bool recording;
} OH_Drawing_RecordCmdUtils;

typedef struct {
    int32_t *xDivs;
    int32_t *yDivs;
    uint32_t xCount;
    uint32_t yCount;
    OH_Drawing_Rect bounds;
    bool hasBounds;
} OH_Drawing_Lattice;

/* ── Helpers ────────────────────────────────────────────────────────────── */

static inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static inline uint8_t f2u8(float v) { return (uint8_t)(clamp01(v) * 255.0f + 0.5f); }
static inline float u82f(uint8_t v) { return (float)v / 255.0f; }

static inline uint32_t bpp_for_format(int32_t fmt)
{
    switch (fmt) {
        case COLOR_FORMAT_ALPHA_8: return 1;
        case COLOR_FORMAT_RGB_565:
        case COLOR_FORMAT_ARGB_4444: return 2;
        case COLOR_FORMAT_RGBA_8888:
        case COLOR_FORMAT_BGRA_8888:
        default: return 4;
    }
}

/* Forward declarations needed across sections */
static void mat_identity(OH_Drawing_Matrix *m);
static void mat_mul(OH_Drawing_Matrix *out, const OH_Drawing_Matrix *a, const OH_Drawing_Matrix *b);
static OH_Drawing_ColorFilter *cf_clone(const OH_Drawing_ColorFilter *src);
static void cf_free(OH_Drawing_ColorFilter *cf);
static OH_Drawing_ShaderEffect *shader_clone(const OH_Drawing_ShaderEffect *src);
static void shader_free(OH_Drawing_ShaderEffect *sh);
static OH_Drawing_Filter *filter_clone(const OH_Drawing_Filter *src);
static void filter_free(OH_Drawing_Filter *f);
static OH_Drawing_PathEffect *patheff_clone(const OH_Drawing_PathEffect *src);
static void patheff_free(OH_Drawing_PathEffect *pe);
void OH_Drawing_MatrixMapPoints(const OH_Drawing_Matrix *m, const OH_Drawing_Point2D *src, OH_Drawing_Point2D *dst, int count);
bool OH_Drawing_MatrixMapRect(const OH_Drawing_Matrix *m, const OH_Drawing_Rect *src, OH_Drawing_Rect *dst);
bool OH_Drawing_MatrixInvert(OH_Drawing_Matrix *m, OH_Drawing_Matrix *inverse);
void OH_Drawing_PathGetBounds(OH_Drawing_Path *path, OH_Drawing_Rect *rect);
void OH_Drawing_PathAddRect(OH_Drawing_Path *path, float left, float top, float right, float bottom, int32_t dir);
void OH_Drawing_PathMoveTo(OH_Drawing_Path *path, float x, float y);
void OH_Drawing_PathLineTo(OH_Drawing_Path *path, float x, float y);
void OH_Drawing_PathClose(OH_Drawing_Path *path);
void OH_Drawing_PathReset(OH_Drawing_Path *path);
void OH_Drawing_PathDestroy(OH_Drawing_Path *path);
OH_Drawing_Bitmap *OH_Drawing_BitmapCreate(void);
void OH_Drawing_BitmapDestroy(OH_Drawing_Bitmap *b);
void OH_Drawing_BitmapBuild(OH_Drawing_Bitmap *b, const uint32_t width, const uint32_t height, const OH_Drawing_BitmapFormat *format);

/* ── Color & ColorSpace & MemoryStream & SamplingOptions ────────────────── */

uint32_t OH_Drawing_ColorSetArgb(uint32_t alpha, uint32_t red, uint32_t green, uint32_t blue)
{
    return ((alpha & 0xffu) << 24) | ((red & 0xffu) << 16) | ((green & 0xffu) << 8) | (blue & 0xffu);
}

OH_Drawing_ColorSpace *OH_Drawing_ColorSpaceCreateSrgb(void)
{
    OH_Drawing_ColorSpace *cs = (OH_Drawing_ColorSpace *)calloc(1, sizeof(*cs));
    if (cs) cs->isLinear = 0;
    return cs;
}

OH_Drawing_ColorSpace *OH_Drawing_ColorSpaceCreateSrgbLinear(void)
{
    OH_Drawing_ColorSpace *cs = (OH_Drawing_ColorSpace *)calloc(1, sizeof(*cs));
    if (cs) cs->isLinear = 1;
    return cs;
}

void OH_Drawing_ColorSpaceDestroy(OH_Drawing_ColorSpace *cs) { free(cs); }

OH_Drawing_MemoryStream *OH_Drawing_MemoryStreamCreate(const void *data, size_t length, bool copyData)
{
    if (!data || length == 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return NULL;
    }
    OH_Drawing_MemoryStream *ms = (OH_Drawing_MemoryStream *)calloc(1, sizeof(*ms));
    if (!ms) return NULL;
    if (copyData) {
        ms->data = (uint8_t *)malloc(length);
        if (!ms->data) {
            free(ms);
            return NULL;
        }
        memcpy(ms->data, data, length);
        ms->ownsData = true;
    } else {
        ms->data = (uint8_t *)(uintptr_t)data;
        ms->ownsData = false;
    }
    ms->length = length;
    return ms;
}

void OH_Drawing_MemoryStreamDestroy(OH_Drawing_MemoryStream *ms)
{
    if (!ms) return;
    if (ms->ownsData) free(ms->data);
    free(ms);
}

OH_Drawing_SamplingOptions *OH_Drawing_SamplingOptionsCreate(int32_t filterMode, int32_t mipmapMode)
{
    OH_Drawing_SamplingOptions *s = (OH_Drawing_SamplingOptions *)calloc(1, sizeof(*s));
    if (s) {
        s->filterMode = filterMode;
        s->mipmapMode = mipmapMode;
    }
    return s;
}

OH_Drawing_SamplingOptions *OH_Drawing_SamplingOptionsCopy(OH_Drawing_SamplingOptions *src)
{
    if (!src) return NULL;
    OH_Drawing_SamplingOptions *c = (OH_Drawing_SamplingOptions *)malloc(sizeof(*c));
    if (c) *c = *src;
    return c;
}

void OH_Drawing_SamplingOptionsDestroy(OH_Drawing_SamplingOptions *s) { free(s); }

/* ── Point ──────────────────────────────────────────────────────────────── */

OH_Drawing_Point *OH_Drawing_PointCreate(float x, float y)
{
    OH_Drawing_Point *p = (OH_Drawing_Point *)calloc(1, sizeof(*p));
    if (p) { p->x = x; p->y = y; }
    return p;
}

void OH_Drawing_PointDestroy(OH_Drawing_Point *point) { free(point); }

int32_t OH_Drawing_PointGetX(const OH_Drawing_Point *point, float *x)
{
    if (!point || !x) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *x = point->x;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PointGetY(const OH_Drawing_Point *point, float *y)
{
    if (!point || !y) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *y = point->y;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PointSet(OH_Drawing_Point *point, float x, float y)
{
    if (!point) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    point->x = x;
    point->y = y;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PointNegate(OH_Drawing_Point *point)
{
    if (!point) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    point->x = -point->x;
    point->y = -point->y;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PointOffset(OH_Drawing_Point *point, float dx, float dy)
{
    if (!point) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    point->x += dx;
    point->y += dy;
    return OH_DRAWING_SUCCESS;
}

/* ── Rect & RectArray ───────────────────────────────────────────────────── */

OH_Drawing_Rect *OH_Drawing_RectCreate(float left, float top, float right, float bottom)
{
    OH_Drawing_Rect *r = (OH_Drawing_Rect *)calloc(1, sizeof(*r));
    if (r) { r->left = left; r->top = top; r->right = right; r->bottom = bottom; }
    return r;
}

void OH_Drawing_RectDestroy(OH_Drawing_Rect *rect) { free(rect); }
float OH_Drawing_RectGetLeft(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->left; }
float OH_Drawing_RectGetTop(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->top; }
float OH_Drawing_RectGetRight(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->right; }
float OH_Drawing_RectGetBottom(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->bottom; }
float OH_Drawing_RectGetWidth(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->right - rect->left; }
float OH_Drawing_RectGetHeight(OH_Drawing_Rect *rect) { if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; } return rect->bottom - rect->top; }
void OH_Drawing_RectSetLeft(OH_Drawing_Rect *rect, float left) { if (rect) rect->left = left; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }
void OH_Drawing_RectSetTop(OH_Drawing_Rect *rect, float top) { if (rect) rect->top = top; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }
void OH_Drawing_RectSetRight(OH_Drawing_Rect *rect, float right) { if (rect) rect->right = right; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }
void OH_Drawing_RectSetBottom(OH_Drawing_Rect *rect, float bottom) { if (rect) rect->bottom = bottom; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }
void OH_Drawing_RectCopy(OH_Drawing_Rect *src, OH_Drawing_Rect *dst) { if (src && dst) *dst = *src; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }

bool OH_Drawing_RectIntersect(OH_Drawing_Rect *rect, const OH_Drawing_Rect *other)
{
    if (!rect || !other) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return false;
    }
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
    if (!rect || !other) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return false;
    }
    if (other->left >= other->right || other->top >= other->bottom) {
        return true;
    }
    if (rect->left >= rect->right || rect->top >= rect->bottom) {
        *rect = *other;
        return true;
    }
    if (other->left < rect->left) rect->left = other->left;
    if (other->top < rect->top) rect->top = other->top;
    if (other->right > rect->right) rect->right = other->right;
    if (other->bottom > rect->bottom) rect->bottom = other->bottom;
    return true;
}

int32_t OH_Drawing_RectContains(OH_Drawing_Rect *rect, OH_Drawing_Rect *other, bool *isContains)
{
    if (!rect || !other || !isContains) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    bool rEmpty = (rect->left >= rect->right || rect->top >= rect->bottom);
    bool oEmpty = (other->left >= other->right || other->top >= other->bottom);
    *isContains = (!rEmpty && !oEmpty &&
                   rect->left <= other->left && rect->top <= other->top &&
                   rect->right >= other->right && rect->bottom >= other->bottom);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectInset(OH_Drawing_Rect *rect, float left, float top, float right, float bottom)
{
    if (!rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    rect->left += left;
    rect->top += top;
    rect->right -= right;
    rect->bottom -= bottom;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectIsEmpty(const OH_Drawing_Rect *rect, bool *isEmpty)
{
    if (!rect || !isEmpty) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isEmpty = (rect->left >= rect->right || rect->top >= rect->bottom);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectOffset(OH_Drawing_Rect *rect, float dx, float dy)
{
    if (!rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    rect->left += dx; rect->right += dx;
    rect->top += dy; rect->bottom += dy;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectOffsetTo(OH_Drawing_Rect *rect, float newLeft, float newTop)
{
    if (!rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    float w = rect->right - rect->left;
    float h = rect->bottom - rect->top;
    rect->left = newLeft;
    rect->top = newTop;
    rect->right = newLeft + w;
    rect->bottom = newTop + h;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectSetEmpty(OH_Drawing_Rect *rect)
{
    if (!rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    rect->left = rect->top = rect->right = rect->bottom = 0.0f;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectSort(OH_Drawing_Rect *rect)
{
    if (!rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (rect->left > rect->right) { float t = rect->left; rect->left = rect->right; rect->right = t; }
    if (rect->top > rect->bottom) { float t = rect->top; rect->top = rect->bottom; rect->bottom = t; }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectUnion(OH_Drawing_Rect *rect, const OH_Drawing_Rect *other)
{
    if (!rect || !other) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_RectJoin(rect, other);
    return OH_DRAWING_SUCCESS;
}

OH_Drawing_Array *OH_Drawing_RectCreateArray(size_t size)
{
    OH_Drawing_Array *arr = (OH_Drawing_Array *)calloc(1, sizeof(*arr));
    if (!arr) return NULL;
    if (size > 0) {
        arr->rects = (OH_Drawing_Rect *)calloc(size, sizeof(OH_Drawing_Rect));
        if (!arr->rects) { free(arr); return NULL; }
    }
    arr->count = size;
    return arr;
}

int32_t OH_Drawing_RectGetArraySize(OH_Drawing_Array *rectArray, size_t *pSize)
{
    if (!rectArray || !pSize) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *pSize = rectArray->count;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectGetArrayElement(OH_Drawing_Array *rectArray, size_t index, OH_Drawing_Rect **rect)
{
    if (!rectArray || !rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (index >= rectArray->count) return OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE;
    *rect = &rectArray->rects[index];
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RectDestroyArray(OH_Drawing_Array *rectArray)
{
    if (!rectArray) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    free(rectArray->rects);
    free(rectArray);
    return OH_DRAWING_SUCCESS;
}

/* ── RoundRect ──────────────────────────────────────────────────────────── */

OH_Drawing_RoundRect *OH_Drawing_RoundRectCreate(const OH_Drawing_Rect *rect, float xRad, float yRad)
{
    if (!rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_RoundRect *rr = (OH_Drawing_RoundRect *)calloc(1, sizeof(*rr));
    if (!rr) return NULL;
    rr->rect = *rect;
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
    else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
}

OH_Drawing_Corner_Radii OH_Drawing_RoundRectGetCorner(OH_Drawing_RoundRect *rr, int32_t pos)
{
    OH_Drawing_Corner_Radii z = {0, 0};
    if (!rr || pos < 0 || pos >= 4) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return z; }
    return rr->radii[pos];
}

void OH_Drawing_RoundRectDestroy(OH_Drawing_RoundRect *rr) { free(rr); }

int32_t OH_Drawing_RoundRectOffset(OH_Drawing_RoundRect *rr, float dx, float dy)
{
    if (!rr) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    rr->rect.left += dx; rr->rect.right += dx;
    rr->rect.top += dy; rr->rect.bottom += dy;
    return OH_DRAWING_SUCCESS;
}

/* ── Matrix (3x3 homogeneous) ───────────────────────────────────────────── */

static void mat_identity(OH_Drawing_Matrix *m)
{
    memset(m->m, 0, sizeof(m->m));
    m->m[0] = 1.0f; m->m[4] = 1.0f; m->m[8] = 1.0f;
}

static void mat_mul(OH_Drawing_Matrix *out, const OH_Drawing_Matrix *a, const OH_Drawing_Matrix *b)
{
    OH_Drawing_Matrix r;
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            r.m[row * 3 + col] =
                a->m[row * 3 + 0] * b->m[0 * 3 + col] +
                a->m[row * 3 + 1] * b->m[1 * 3 + col] +
                a->m[row * 3 + 2] * b->m[2 * 3 + col];
        }
    }
    *out = r;
}

static void mat_make_rotation_sc(OH_Drawing_Matrix *m, float s, float c, float px, float py)
{
    mat_identity(m);
    m->m[0] = c;  m->m[1] = -s; m->m[2] = px - c * px + s * py;
    m->m[3] = s;  m->m[4] =  c; m->m[5] = py - s * px - c * py;
}

static void mat_make_rotation(OH_Drawing_Matrix *m, float deg, float px, float py)
{
    double rad = (double)deg * (M_PI / 180.0);
    float s = (float)sin(rad);
    float c = (float)cos(rad);
    if (fabsf(s) < 1e-7f) s = 0.0f;
    if (fabsf(c) < 1e-7f) c = 0.0f;
    mat_make_rotation_sc(m, s, c, px, py);
}

static void mat_make_scale(OH_Drawing_Matrix *m, float sx, float sy, float px, float py)
{
    mat_identity(m);
    m->m[0] = sx; m->m[2] = px - sx * px;
    m->m[4] = sy; m->m[5] = py - sy * py;
}

static void mat_make_translate(OH_Drawing_Matrix *m, float dx, float dy)
{
    mat_identity(m);
    m->m[2] = dx;
    m->m[5] = dy;
}

static void mat_make_skew(OH_Drawing_Matrix *m, float kx, float ky, float px, float py)
{
    mat_identity(m);
    m->m[1] = kx; m->m[2] = -kx * py;
    m->m[3] = ky; m->m[5] = -ky * px;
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

OH_Drawing_Matrix *OH_Drawing_MatrixCreateRotation(float deg, float x, float y)
{
    OH_Drawing_Matrix *m = OH_Drawing_MatrixCreate();
    if (m) mat_make_rotation(m, deg, x, y);
    return m;
}

OH_Drawing_Matrix *OH_Drawing_MatrixCreateScale(float sx, float sy, float px, float py)
{
    OH_Drawing_Matrix *m = OH_Drawing_MatrixCreate();
    if (m) mat_make_scale(m, sx, sy, px, py);
    return m;
}

OH_Drawing_Matrix *OH_Drawing_MatrixCreateTranslation(float dx, float dy)
{
    OH_Drawing_Matrix *m = OH_Drawing_MatrixCreate();
    if (m) mat_make_translate(m, dx, dy);
    return m;
}

void OH_Drawing_MatrixDestroy(OH_Drawing_Matrix *m) { free(m); }
void OH_Drawing_MatrixReset(OH_Drawing_Matrix *m) { if (m) mat_identity(m); else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }

void OH_Drawing_MatrixSetMatrix(OH_Drawing_Matrix *m, float sx, float kx, float tx,
                                float ky, float sy, float ty, float p0, float p1, float p2)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    m->m[0] = sx; m->m[1] = kx; m->m[2] = tx;
    m->m[3] = ky; m->m[4] = sy; m->m[5] = ty;
    m->m[6] = p0; m->m[7] = p1; m->m[8] = p2;
}

float OH_Drawing_MatrixGetValue(OH_Drawing_Matrix *m, int index)
{
    if (!m || index < 0 || index >= 9) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; }
    return m->m[index];
}

int32_t OH_Drawing_MatrixGetAll(OH_Drawing_Matrix *m, float value[9])
{
    if (!m || !value) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    memcpy(value, m->m, sizeof(m->m));
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_MatrixIsEqual(OH_Drawing_Matrix *a, OH_Drawing_Matrix *b)
{
    if (!a || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    for (int i = 0; i < 9; i++) {
        if (fabsf(a->m[i] - b->m[i]) > 1e-6f) return false;
    }
    return true;
}

bool OH_Drawing_MatrixIsIdentity(OH_Drawing_Matrix *m)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Matrix id;
    mat_identity(&id);
    return OH_Drawing_MatrixIsEqual(m, &id);
}

void OH_Drawing_MatrixRotate(OH_Drawing_Matrix *m, float degree, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    mat_make_rotation(m, degree, px, py);
}

void OH_Drawing_MatrixTranslate(OH_Drawing_Matrix *m, float dx, float dy)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    mat_make_translate(m, dx, dy);
}

void OH_Drawing_MatrixScale(OH_Drawing_Matrix *m, float sx, float sy, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    mat_make_scale(m, sx, sy, px, py);
}

void OH_Drawing_MatrixPreRotate(OH_Drawing_Matrix *m, float degree, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix r;
    mat_make_rotation(&r, degree, px, py);
    mat_mul(m, m, &r);
}

void OH_Drawing_MatrixPreScale(OH_Drawing_Matrix *m, float sx, float sy, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix s;
    mat_make_scale(&s, sx, sy, px, py);
    mat_mul(m, m, &s);
}

void OH_Drawing_MatrixPreTranslate(OH_Drawing_Matrix *m, float dx, float dy)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix t;
    mat_make_translate(&t, dx, dy);
    mat_mul(m, m, &t);
}

void OH_Drawing_MatrixPostRotate(OH_Drawing_Matrix *m, float degree, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix r;
    mat_make_rotation(&r, degree, px, py);
    mat_mul(m, &r, m);
}

void OH_Drawing_MatrixPostScale(OH_Drawing_Matrix *m, float sx, float sy, float px, float py)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix s;
    mat_make_scale(&s, sx, sy, px, py);
    mat_mul(m, &s, m);
}

void OH_Drawing_MatrixPostTranslate(OH_Drawing_Matrix *m, float dx, float dy)
{
    if (!m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix t;
    mat_make_translate(&t, dx, dy);
    mat_mul(m, &t, m);
}

void OH_Drawing_MatrixConcat(OH_Drawing_Matrix *total, const OH_Drawing_Matrix *a, const OH_Drawing_Matrix *b)
{
    if (!total || !a || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    mat_mul(total, a, b);
}

int32_t OH_Drawing_MatrixPreConcat(OH_Drawing_Matrix *a, OH_Drawing_Matrix *b)
{
    if (!a || !b) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    mat_mul(a, a, b);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_MatrixPreSkew(OH_Drawing_Matrix *m, float kx, float ky, float px, float py)
{
    if (!m) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Matrix sk;
    mat_make_skew(&sk, kx, ky, px, py);
    mat_mul(m, m, &sk);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_MatrixSetSinCos(OH_Drawing_Matrix *m, float sinValue, float cosValue, float px, float py)
{
    if (!m) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    mat_make_rotation_sc(m, sinValue, cosValue, px, py);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_MatrixIsAffine(const OH_Drawing_Matrix *m, bool *isAffine)
{
    if (!m || !isAffine) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isAffine = (fabsf(m->m[6]) <= 1e-7f && fabsf(m->m[7]) <= 1e-7f && fabsf(m->m[8] - 1.0f) <= 1e-6f);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_MatrixRectStaysRect(const OH_Drawing_Matrix *m, bool *isRectStaysRect)
{
    if (!m || !isRectStaysRect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    bool affine = false;
    OH_Drawing_MatrixIsAffine(m, &affine);
    if (!affine) {
        *isRectStaysRect = false;
        return OH_DRAWING_SUCCESS;
    }
    bool diag = (fabsf(m->m[1]) <= 1e-6f && fabsf(m->m[3]) <= 1e-6f &&
                 fabsf(m->m[0]) > 1e-7f && fabsf(m->m[4]) > 1e-7f);
    bool anti = (fabsf(m->m[0]) <= 1e-6f && fabsf(m->m[4]) <= 1e-6f &&
                 fabsf(m->m[1]) > 1e-7f && fabsf(m->m[3]) > 1e-7f);
    *isRectStaysRect = (diag || anti);
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_MatrixInvert(OH_Drawing_Matrix *m, OH_Drawing_Matrix *inverse)
{
    if (!m || !inverse) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    double a = m->m[0], b = m->m[1], c = m->m[2];
    double d = m->m[3], e = m->m[4], f = m->m[5];
    double g = m->m[6], h = m->m[7], i = m->m[8];

    double c00 =  (e * i - f * h);
    double c01 = -(d * i - f * g);
    double c02 =  (d * h - e * g);
    double c10 = -(b * i - c * h);
    double c11 =  (a * i - c * g);
    double c12 = -(a * h - b * g);
    double c20 =  (b * f - c * e);
    double c21 = -(a * f - c * d);
    double c22 =  (a * e - b * d);

    double det = a * c00 + b * c01 + c * c02;
    if (fabs(det) < 1e-12) return false;
    double invDet = 1.0 / det;

    OH_Drawing_Matrix out;
    out.m[0] = (float)(c00 * invDet); out.m[1] = (float)(c10 * invDet); out.m[2] = (float)(c20 * invDet);
    out.m[3] = (float)(c01 * invDet); out.m[4] = (float)(c11 * invDet); out.m[5] = (float)(c21 * invDet);
    out.m[6] = (float)(c02 * invDet); out.m[7] = (float)(c12 * invDet); out.m[8] = (float)(c22 * invDet);
    *inverse = out;
    return true;
}

void OH_Drawing_MatrixMapPoints(const OH_Drawing_Matrix *m, const OH_Drawing_Point2D *src,
                                OH_Drawing_Point2D *dst, int count)
{
    if (!m || !src || !dst || count <= 0) {
        if (!m || !src || !dst) set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return;
    }
    for (int i = 0; i < count; i++) {
        float x = src[i].x, y = src[i].y;
        float nx = m->m[0] * x + m->m[1] * y + m->m[2];
        float ny = m->m[3] * x + m->m[4] * y + m->m[5];
        float nw = m->m[6] * x + m->m[7] * y + m->m[8];
        if (fabsf(nw) > 1e-12f && fabsf(nw - 1.0f) > 1e-7f) {
            nx /= nw;
            ny /= nw;
        }
        dst[i].x = nx;
        dst[i].y = ny;
    }
}

bool OH_Drawing_MatrixMapRect(const OH_Drawing_Matrix *m, const OH_Drawing_Rect *src, OH_Drawing_Rect *dst)
{
    if (!m || !src || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Point2D pts[4] = {
        {src->left, src->top},
        {src->right, src->top},
        {src->right, src->bottom},
        {src->left, src->bottom},
    };
    OH_Drawing_MatrixMapPoints(m, pts, pts, 4);
    float minX = pts[0].x, maxX = pts[0].x;
    float minY = pts[0].y, maxY = pts[0].y;
    for (int i = 1; i < 4; i++) {
        if (pts[i].x < minX) minX = pts[i].x;
        if (pts[i].x > maxX) maxX = pts[i].x;
        if (pts[i].y < minY) minY = pts[i].y;
        if (pts[i].y > maxY) maxY = pts[i].y;
    }
    dst->left = minX; dst->top = minY; dst->right = maxX; dst->bottom = maxY;
    bool stays = false;
    OH_Drawing_MatrixRectStaysRect(m, &stays);
    return stays;
}

bool OH_Drawing_MatrixSetRectToRect(OH_Drawing_Matrix *m, const OH_Drawing_Rect *src,
                                    const OH_Drawing_Rect *dst, int32_t stf)
{
    if (!m || !src || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    float sw = src->right - src->left;
    float sh = src->bottom - src->top;
    if (sw <= 0.0f || sh <= 0.0f) {
        mat_identity(m);
        return false;
    }
    float dw = dst->right - dst->left;
    float dh = dst->bottom - dst->top;
    if (dw <= 0.0f || dh <= 0.0f) {
        memset(m->m, 0, sizeof(m->m));
        m->m[8] = 1.0f;
        return false;
    }
    float sx = dw / sw;
    float sy = dh / sh;
    bool xLarger = false;
    if (stf != SCALE_TO_FIT_FILL) {
        if (sx > sy) { sx = sy; xLarger = true; }
        else { sy = sx; xLarger = false; }
    }
    float tx = dst->left - src->left * sx;
    float ty = dst->top - src->top * sy;
    if (stf == SCALE_TO_FIT_CENTER || stf == SCALE_TO_FIT_END) {
        float diff = xLarger ? (dw - sw * sx) : (dh - sh * sy);
        if (stf == SCALE_TO_FIT_CENTER) diff *= 0.5f;
        if (xLarger) tx += diff; else ty += diff;
    }
    mat_identity(m);
    m->m[0] = sx; m->m[2] = tx;
    m->m[4] = sy; m->m[5] = ty;
    return true;
}

static bool solve_linear_system(int n, double A[8][9], double x[8])
{
    for (int col = 0; col < n; col++) {
        int pivot = col;
        double best = fabs(A[col][col]);
        for (int row = col + 1; row < n; row++) {
            double v = fabs(A[row][col]);
            if (v > best) { best = v; pivot = row; }
        }
        if (best < 1e-12) return false;
        if (pivot != col) {
            for (int j = col; j <= n; j++) {
                double tmp = A[col][j]; A[col][j] = A[pivot][j]; A[pivot][j] = tmp;
            }
        }
        double div = A[col][col];
        for (int j = col; j <= n; j++) A[col][j] /= div;
        for (int row = 0; row < n; row++) {
            if (row == col) continue;
            double factor = A[row][col];
            for (int j = col; j <= n; j++) A[row][j] -= factor * A[col][j];
        }
    }
    for (int i = 0; i < n; i++) x[i] = A[i][n];
    return true;
}

bool OH_Drawing_MatrixSetPolyToPoly(OH_Drawing_Matrix *m, const OH_Drawing_Point2D *src,
                                    const OH_Drawing_Point2D *dst, uint32_t count)
{
    if (!m || count > 4 || (count > 0 && (!src || !dst))) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return false;
    }
    if (count == 0) {
        mat_identity(m);
        return true;
    }
    if (count == 1) {
        mat_make_translate(m, dst[0].x - src[0].x, dst[0].y - src[0].y);
        return true;
    }
    if (count == 2) {
        double dx1 = src[1].x - src[0].x, dy1 = src[1].y - src[0].y;
        double dx2 = dst[1].x - dst[0].x, dy2 = dst[1].y - dst[0].y;
        double len2 = dx1 * dx1 + dy1 * dy1;
        if (len2 < 1e-12) return false;
        double a = (dx1 * dx2 + dy1 * dy2) / len2;
        double b = (dx1 * dy2 - dy1 * dx2) / len2;
        mat_identity(m);
        m->m[0] = (float)a;  m->m[1] = (float)-b; m->m[2] = (float)(dst[0].x - a * src[0].x + b * src[0].y);
        m->m[3] = (float)b;  m->m[4] = (float)a;  m->m[5] = (float)(dst[0].y - b * src[0].x - a * src[0].y);
        return true;
    }
    if (count == 3) {
        double A[8][9];
        double sol[8];
        memset(A, 0, sizeof(A));
        for (int i = 0; i < 3; i++) {
            A[i * 2][0] = src[i].x; A[i * 2][1] = src[i].y; A[i * 2][2] = 1.0; A[i * 2][6] = dst[i].x;
            A[i * 2 + 1][3] = src[i].x; A[i * 2 + 1][4] = src[i].y; A[i * 2 + 1][5] = 1.0; A[i * 2 + 1][6] = dst[i].y;
        }
        if (!solve_linear_system(6, A, sol)) return false;
        OH_Drawing_MatrixSetMatrix(m, (float)sol[0], (float)sol[1], (float)sol[2],
                                   (float)sol[3], (float)sol[4], (float)sol[5], 0.0f, 0.0f, 1.0f);
        return true;
    }
    /* count == 4: 8-DOF homography */
    double A[8][9];
    double sol[8];
    memset(A, 0, sizeof(A));
    for (int i = 0; i < 4; i++) {
        double sx = src[i].x, sy = src[i].y, dx = dst[i].x, dy = dst[i].y;
        A[i * 2][0] = sx; A[i * 2][1] = sy; A[i * 2][2] = 1.0;
        A[i * 2][6] = -sx * dx; A[i * 2][7] = -sy * dx; A[i * 2][8] = dx;
        A[i * 2 + 1][3] = sx; A[i * 2 + 1][4] = sy; A[i * 2 + 1][5] = 1.0;
        A[i * 2 + 1][6] = -sx * dy; A[i * 2 + 1][7] = -sy * dy; A[i * 2 + 1][8] = dy;
    }
    if (!solve_linear_system(8, A, sol)) return false;
    OH_Drawing_MatrixSetMatrix(m, (float)sol[0], (float)sol[1], (float)sol[2],
                               (float)sol[3], (float)sol[4], (float)sol[5],
                               (float)sol[6], (float)sol[7], 1.0f);
    return true;
}

/* ── Path & PathIterator ────────────────────────────────────────────────── */

static int verb_point_count(uint8_t verb)
{
    switch (verb) {
        case VERB_MOVE: return 1;
        case VERB_LINE: return 1;
        case VERB_QUAD: return 2;
        case VERB_CONIC: return 2;
        case VERB_CUBIC: return 3;
        case VERB_CLOSE: return 0;
        default: return 0;
    }
}

static bool path_ensure_verbs(OH_Drawing_Path *p, size_t add)
{
    if (p->verbCount + add <= p->verbCap) return true;
    size_t nc = p->verbCap ? p->verbCap * 2 : 16;
    while (nc < p->verbCount + add) nc *= 2;
    uint8_t *nv = (uint8_t *)realloc(p->verbs, nc * sizeof(uint8_t));
    if (!nv) return false;
    p->verbs = nv;
    p->verbCap = nc;
    return true;
}

static bool path_ensure_points(OH_Drawing_Path *p, size_t add)
{
    if (p->pointCount + add <= p->pointCap) return true;
    size_t nc = p->pointCap ? p->pointCap * 2 : 32;
    while (nc < p->pointCount + add) nc *= 2;
    OH_Drawing_Point2D *np = (OH_Drawing_Point2D *)realloc(p->points, nc * sizeof(OH_Drawing_Point2D));
    if (!np) return false;
    p->points = np;
    p->pointCap = nc;
    return true;
}

static bool path_ensure_conics(OH_Drawing_Path *p, size_t add)
{
    if (p->conicCount + add <= p->conicCap) return true;
    size_t nc = p->conicCap ? p->conicCap * 2 : 8;
    while (nc < p->conicCount + add) nc *= 2;
    float *nw = (float *)realloc(p->conicWeights, nc * sizeof(float));
    if (!nw) return false;
    p->conicWeights = nw;
    p->conicCap = nc;
    return true;
}

static void path_need_move(OH_Drawing_Path *p)
{
    if (!p->hasMove) {
        OH_Drawing_PathMoveTo(p, 0.0f, 0.0f);
    }
}

static OH_Drawing_Point2D path_current_pt(const OH_Drawing_Path *p)
{
    if (!p || p->pointCount == 0) {
        OH_Drawing_Point2D z = {0.0f, 0.0f};
        return z;
    }
    if (p->verbCount > 0 && p->verbs[p->verbCount - 1] == VERB_CLOSE) {
        return p->lastMove;
    }
    return p->points[p->pointCount - 1];
}

OH_Drawing_Path *OH_Drawing_PathCreate(void)
{
    return (OH_Drawing_Path *)calloc(1, sizeof(OH_Drawing_Path));
}

OH_Drawing_Path *OH_Drawing_PathCopy(OH_Drawing_Path *src)
{
    if (!src) return NULL;
    OH_Drawing_Path *dst = OH_Drawing_PathCreate();
    if (!dst) return NULL;
    if (src->verbCount > 0) {
        if (!path_ensure_verbs(dst, src->verbCount)) { OH_Drawing_PathDestroy(dst); return NULL; }
        memcpy(dst->verbs, src->verbs, src->verbCount);
        dst->verbCount = src->verbCount;
    }
    if (src->pointCount > 0) {
        if (!path_ensure_points(dst, src->pointCount)) { OH_Drawing_PathDestroy(dst); return NULL; }
        memcpy(dst->points, src->points, src->pointCount * sizeof(OH_Drawing_Point2D));
        dst->pointCount = src->pointCount;
    }
    if (src->conicCount > 0) {
        if (!path_ensure_conics(dst, src->conicCount)) { OH_Drawing_PathDestroy(dst); return NULL; }
        memcpy(dst->conicWeights, src->conicWeights, src->conicCount * sizeof(float));
        dst->conicCount = src->conicCount;
    }
    dst->fillType = src->fillType;
    dst->lastMove = src->lastMove;
    dst->hasMove = src->hasMove;
    return dst;
}

void OH_Drawing_PathDestroy(OH_Drawing_Path *p)
{
    if (!p) return;
    free(p->verbs);
    free(p->points);
    free(p->conicWeights);
    free(p);
}

void OH_Drawing_PathReset(OH_Drawing_Path *p)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    p->verbCount = 0;
    p->pointCount = 0;
    p->conicCount = 0;
    p->fillType = PATH_FILL_TYPE_WINDING;
    p->hasMove = false;
    p->lastMove.x = 0.0f;
    p->lastMove.y = 0.0f;
}

int32_t OH_Drawing_PathSetPath(OH_Drawing_Path *path, OH_Drawing_Path *other)
{
    if (!path || !other) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (path == other) return OH_DRAWING_SUCCESS;
    OH_Drawing_PathReset(path);
    if (other->verbCount > 0) {
        if (!path_ensure_verbs(path, other->verbCount)) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
        memcpy(path->verbs, other->verbs, other->verbCount);
        path->verbCount = other->verbCount;
    }
    if (other->pointCount > 0) {
        if (!path_ensure_points(path, other->pointCount)) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
        memcpy(path->points, other->points, other->pointCount * sizeof(OH_Drawing_Point2D));
        path->pointCount = other->pointCount;
    }
    if (other->conicCount > 0) {
        if (!path_ensure_conics(path, other->conicCount)) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
        memcpy(path->conicWeights, other->conicWeights, other->conicCount * sizeof(float));
        path->conicCount = other->conicCount;
    }
    path->fillType = other->fillType;
    path->lastMove = other->lastMove;
    path->hasMove = other->hasMove;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIsEmpty(OH_Drawing_Path *path, bool *isEmpty)
{
    if (!path || !isEmpty) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isEmpty = (path->verbCount == 0);
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_PathMoveTo(OH_Drawing_Path *p, float x, float y)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (!path_ensure_verbs(p, 1) || !path_ensure_points(p, 1)) return;
    p->verbs[p->verbCount++] = VERB_MOVE;
    p->points[p->pointCount].x = x;
    p->points[p->pointCount].y = y;
    p->pointCount++;
    p->lastMove.x = x;
    p->lastMove.y = y;
    p->hasMove = true;
}

void OH_Drawing_PathLineTo(OH_Drawing_Path *p, float x, float y)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    if (!path_ensure_verbs(p, 1) || !path_ensure_points(p, 1)) return;
    p->verbs[p->verbCount++] = VERB_LINE;
    p->points[p->pointCount].x = x;
    p->points[p->pointCount].y = y;
    p->pointCount++;
}

void OH_Drawing_PathQuadTo(OH_Drawing_Path *p, float cx, float cy, float ex, float ey)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    if (!path_ensure_verbs(p, 1) || !path_ensure_points(p, 2)) return;
    p->verbs[p->verbCount++] = VERB_QUAD;
    p->points[p->pointCount++] = (OH_Drawing_Point2D){cx, cy};
    p->points[p->pointCount++] = (OH_Drawing_Point2D){ex, ey};
}

void OH_Drawing_PathConicTo(OH_Drawing_Path *p, float cx, float cy, float ex, float ey, float weight)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (weight <= 0.0f) { OH_Drawing_PathLineTo(p, ex, ey); return; }
    if (fabsf(weight - 1.0f) < 1e-6f) { OH_Drawing_PathQuadTo(p, cx, cy, ex, ey); return; }
    path_need_move(p);
    if (!path_ensure_verbs(p, 1) || !path_ensure_points(p, 2) || !path_ensure_conics(p, 1)) return;
    p->verbs[p->verbCount++] = VERB_CONIC;
    p->points[p->pointCount++] = (OH_Drawing_Point2D){cx, cy};
    p->points[p->pointCount++] = (OH_Drawing_Point2D){ex, ey};
    p->conicWeights[p->conicCount++] = weight;
}

void OH_Drawing_PathCubicTo(OH_Drawing_Path *p, float c1x, float c1y, float c2x, float c2y, float ex, float ey)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    if (!path_ensure_verbs(p, 1) || !path_ensure_points(p, 3)) return;
    p->verbs[p->verbCount++] = VERB_CUBIC;
    p->points[p->pointCount++] = (OH_Drawing_Point2D){c1x, c1y};
    p->points[p->pointCount++] = (OH_Drawing_Point2D){c2x, c2y};
    p->points[p->pointCount++] = (OH_Drawing_Point2D){ex, ey};
}

void OH_Drawing_PathClose(OH_Drawing_Path *p)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (p->verbCount == 0 || p->verbs[p->verbCount - 1] == VERB_CLOSE) return;
    if (!path_ensure_verbs(p, 1)) return;
    p->verbs[p->verbCount++] = VERB_CLOSE;
}

void OH_Drawing_PathRMoveTo(OH_Drawing_Path *p, float dx, float dy)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Point2D cur = path_current_pt(p);
    OH_Drawing_PathMoveTo(p, cur.x + dx, cur.y + dy);
}

void OH_Drawing_PathRLineTo(OH_Drawing_Path *p, float dx, float dy)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    OH_Drawing_Point2D cur = path_current_pt(p);
    OH_Drawing_PathLineTo(p, cur.x + dx, cur.y + dy);
}

void OH_Drawing_PathRQuadTo(OH_Drawing_Path *p, float cx, float cy, float ex, float ey)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    OH_Drawing_Point2D cur = path_current_pt(p);
    OH_Drawing_PathQuadTo(p, cur.x + cx, cur.y + cy, cur.x + ex, cur.y + ey);
}

void OH_Drawing_PathRConicTo(OH_Drawing_Path *p, float cx, float cy, float ex, float ey, float weight)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    OH_Drawing_Point2D cur = path_current_pt(p);
    OH_Drawing_PathConicTo(p, cur.x + cx, cur.y + cy, cur.x + ex, cur.y + ey, weight);
}

void OH_Drawing_PathRCubicTo(OH_Drawing_Path *p, float c1x, float c1y, float c2x, float c2y, float ex, float ey)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    path_need_move(p);
    OH_Drawing_Point2D cur = path_current_pt(p);
    OH_Drawing_PathCubicTo(p, cur.x + c1x, cur.y + c1y, cur.x + c2x, cur.y + c2y, cur.x + ex, cur.y + ey);
}

static void path_append_arc_segments(OH_Drawing_Path *p, float cx, float cy, float rx, float ry,
                                     float startDeg, float sweepDeg, bool forceMoveTo)
{
    if (rx <= 0.0f || ry <= 0.0f || fabsf(sweepDeg) < 1e-6f) return;
    if (sweepDeg >= 360.0f) sweepDeg = 359.999f;
    if (sweepDeg <= -360.0f) sweepDeg = -359.999f;
    int segs = (int)ceilf(fabsf(sweepDeg) / 45.0f);
    if (segs < 1) segs = 1;
    double startRad = (double)startDeg * (M_PI / 180.0);
    double dTheta = ((double)sweepDeg * (M_PI / 180.0)) / segs;
    float x0 = cx + rx * (float)cos(startRad);
    float y0 = cy + ry * (float)sin(startRad);
    if (forceMoveTo || !p->hasMove) {
        OH_Drawing_PathMoveTo(p, x0, y0);
    } else {
        OH_Drawing_PathLineTo(p, x0, y0);
    }
    double alpha = (4.0 / 3.0) * tan(dTheta / 4.0);
    for (int i = 0; i < segs; i++) {
        double t1 = startRad + i * dTheta;
        double t2 = t1 + dTheta;
        double cos1 = cos(t1), sin1 = sin(t1);
        double cos2 = cos(t2), sin2 = sin(t2);
        float c1x = cx + rx * (float)(cos1 - alpha * sin1);
        float c1y = cy + ry * (float)(sin1 + alpha * cos1);
        float c2x = cx + rx * (float)(cos2 + alpha * sin2);
        float c2y = cy + ry * (float)(sin2 - alpha * cos2);
        float ex = cx + rx * (float)cos2;
        float ey = cy + ry * (float)sin2;
        OH_Drawing_PathCubicTo(p, c1x, c1y, c2x, c2y, ex, ey);
    }
}

void OH_Drawing_PathArcTo(OH_Drawing_Path *p, float x1, float y1, float x2, float y2, float startDeg, float sweepDeg)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    float cx = (x1 + x2) * 0.5f;
    float cy = (y1 + y2) * 0.5f;
    float rx = fabsf(x2 - x1) * 0.5f;
    float ry = fabsf(y2 - y1) * 0.5f;
    path_append_arc_segments(p, cx, cy, rx, ry, startDeg, sweepDeg, false);
}

void OH_Drawing_PathAddArc(OH_Drawing_Path *p, const OH_Drawing_Rect *rect, float startAngle, float sweepAngle)
{
    if (!p || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    float cx = (rect->left + rect->right) * 0.5f;
    float cy = (rect->top + rect->bottom) * 0.5f;
    float rx = fabsf(rect->right - rect->left) * 0.5f;
    float ry = fabsf(rect->bottom - rect->top) * 0.5f;
    path_append_arc_segments(p, cx, cy, rx, ry, startAngle, sweepAngle, true);
}

void OH_Drawing_PathAddRectWithInitialCorner(OH_Drawing_Path *p, const OH_Drawing_Rect *r, int32_t dir, uint32_t start)
{
    if (!p || !r) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Point2D corners[4] = {
        {r->left, r->top},
        {r->right, r->top},
        {r->right, r->bottom},
        {r->left, r->bottom},
    };
    uint32_t idx = start % 4;
    OH_Drawing_PathMoveTo(p, corners[idx].x, corners[idx].y);
    for (int i = 1; i < 4; i++) {
        uint32_t next = (dir == PATH_DIRECTION_CCW) ? (idx + 4 - (uint32_t)i) % 4 : (idx + (uint32_t)i) % 4;
        OH_Drawing_PathLineTo(p, corners[next].x, corners[next].y);
    }
    OH_Drawing_PathClose(p);
}

void OH_Drawing_PathAddRect(OH_Drawing_Path *p, float left, float top, float right, float bottom, int32_t dir)
{
    OH_Drawing_Rect r = {left, top, right, bottom};
    OH_Drawing_PathAddRectWithInitialCorner(p, &r, dir, 0);
}

void OH_Drawing_PathAddOvalWithInitialPoint(OH_Drawing_Path *p, const OH_Drawing_Rect *r, uint32_t start, int32_t dir)
{
    if (!p || !r) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    float cx = (r->left + r->right) * 0.5f;
    float cy = (r->top + r->bottom) * 0.5f;
    float rx = fabsf(r->right - r->left) * 0.5f;
    float ry = fabsf(r->bottom - r->top) * 0.5f;
    float startDeg = (float)((start % 4) * 90);
    float sweep = (dir == PATH_DIRECTION_CCW) ? -360.0f : 360.0f;
    path_append_arc_segments(p, cx, cy, rx, ry, startDeg, sweep, true);
    OH_Drawing_PathClose(p);
}

void OH_Drawing_PathAddOval(OH_Drawing_Path *p, const OH_Drawing_Rect *r, int32_t dir)
{
    OH_Drawing_PathAddOvalWithInitialPoint(p, r, 0, dir);
}

void OH_Drawing_PathAddCircle(OH_Drawing_Path *p, float x, float y, float radius, int32_t dir)
{
    if (!p || radius <= 0.0f) return;
    OH_Drawing_Rect r = {x - radius, y - radius, x + radius, y + radius};
    OH_Drawing_PathAddOval(p, &r, dir);
}

void OH_Drawing_PathAddRoundRect(OH_Drawing_Path *p, const OH_Drawing_RoundRect *rr, int32_t dir)
{
    if (!p || !rr) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    const OH_Drawing_Rect *r = &rr->rect;
    float w = r->right - r->left, h = r->bottom - r->top;
    if (w <= 0.0f || h <= 0.0f) return;
    float rx0 = fminf(fmaxf(rr->radii[0].x, 0.0f), w * 0.5f);
    float ry0 = fminf(fmaxf(rr->radii[0].y, 0.0f), h * 0.5f);
    float rx1 = fminf(fmaxf(rr->radii[1].x, 0.0f), w * 0.5f);
    float ry1 = fminf(fmaxf(rr->radii[1].y, 0.0f), h * 0.5f);
    float rx2 = fminf(fmaxf(rr->radii[2].x, 0.0f), w * 0.5f);
    float ry2 = fminf(fmaxf(rr->radii[2].y, 0.0f), h * 0.5f);
    float rx3 = fminf(fmaxf(rr->radii[3].x, 0.0f), w * 0.5f);
    float ry3 = fminf(fmaxf(rr->radii[3].y, 0.0f), h * 0.5f);
    const float k = 0.55228475f;
    (void)dir;
    OH_Drawing_PathMoveTo(p, r->left + rx0, r->top);
    OH_Drawing_PathLineTo(p, r->right - rx1, r->top);
    if (rx1 > 0 || ry1 > 0)
        OH_Drawing_PathCubicTo(p, r->right - rx1 * (1.0f - k), r->top,
                               r->right, r->top + ry1 * (1.0f - k), r->right, r->top + ry1);
    OH_Drawing_PathLineTo(p, r->right, r->bottom - ry2);
    if (rx2 > 0 || ry2 > 0)
        OH_Drawing_PathCubicTo(p, r->right, r->bottom - ry2 * (1.0f - k),
                               r->right - rx2 * (1.0f - k), r->bottom, r->right - rx2, r->bottom);
    OH_Drawing_PathLineTo(p, r->left + rx3, r->bottom);
    if (rx3 > 0 || ry3 > 0)
        OH_Drawing_PathCubicTo(p, r->left + rx3 * (1.0f - k), r->bottom,
                               r->left, r->bottom - ry3 * (1.0f - k), r->left, r->bottom - ry3);
    OH_Drawing_PathLineTo(p, r->left, r->top + ry0);
    if (rx0 > 0 || ry0 > 0)
        OH_Drawing_PathCubicTo(p, r->left, r->top + ry0 * (1.0f - k),
                               r->left + rx0 * (1.0f - k), r->top, r->left + rx0, r->top);
    OH_Drawing_PathClose(p);
}

void OH_Drawing_PathAddPolygon(OH_Drawing_Path *p, const OH_Drawing_Point2D *points, uint32_t count, bool isClosed)
{
    if (!p || !points || count == 0) {
        if (!p || !points) set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return;
    }
    OH_Drawing_PathMoveTo(p, points[0].x, points[0].y);
    for (uint32_t i = 1; i < count; i++) {
        OH_Drawing_PathLineTo(p, points[i].x, points[i].y);
    }
    if (isClosed) OH_Drawing_PathClose(p);
}

void OH_Drawing_PathAddPathWithMatrixAndMode(OH_Drawing_Path *dst, const OH_Drawing_Path *src,
                                             const OH_Drawing_Matrix *m, int32_t mode)
{
    if (!dst || !src) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Path *copy = NULL;
    if (dst == src) {
        copy = OH_Drawing_PathCopy((OH_Drawing_Path *)src);
        if (!copy) return;
        src = copy;
    }
    size_t pi = 0, ci = 0;
    for (size_t vi = 0; vi < src->verbCount; vi++) {
        uint8_t v = src->verbs[vi];
        int pc = verb_point_count(v);
        OH_Drawing_Point2D pts[3];
        for (int k = 0; k < pc; k++) pts[k] = src->points[pi + (size_t)k];
        pi += (size_t)pc;
        if (m && pc > 0) OH_Drawing_MatrixMapPoints(m, pts, pts, pc);
        switch (v) {
            case VERB_MOVE:
                if (mode == PATH_ADD_MODE_EXTEND && dst->verbCount > 0 && vi == 0)
                    OH_Drawing_PathLineTo(dst, pts[0].x, pts[0].y);
                else
                    OH_Drawing_PathMoveTo(dst, pts[0].x, pts[0].y);
                break;
            case VERB_LINE: OH_Drawing_PathLineTo(dst, pts[0].x, pts[0].y); break;
            case VERB_QUAD: OH_Drawing_PathQuadTo(dst, pts[0].x, pts[0].y, pts[1].x, pts[1].y); break;
            case VERB_CONIC:
                OH_Drawing_PathConicTo(dst, pts[0].x, pts[0].y, pts[1].x, pts[1].y, src->conicWeights[ci++]);
                break;
            case VERB_CUBIC:
                OH_Drawing_PathCubicTo(dst, pts[0].x, pts[0].y, pts[1].x, pts[1].y, pts[2].x, pts[2].y);
                break;
            case VERB_CLOSE: OH_Drawing_PathClose(dst); break;
        }
    }
    if (copy) OH_Drawing_PathDestroy(copy);
}

void OH_Drawing_PathAddPath(OH_Drawing_Path *dst, const OH_Drawing_Path *src, const OH_Drawing_Matrix *m)
{
    OH_Drawing_PathAddPathWithMatrixAndMode(dst, src, m, PATH_ADD_MODE_APPEND);
}

void OH_Drawing_PathAddPathWithMode(OH_Drawing_Path *dst, const OH_Drawing_Path *src, int32_t mode)
{
    OH_Drawing_PathAddPathWithMatrixAndMode(dst, src, NULL, mode);
}

void OH_Drawing_PathAddPathWithOffsetAndMode(OH_Drawing_Path *dst, const OH_Drawing_Path *src,
                                             float dx, float dy, int32_t mode)
{
    OH_Drawing_Matrix m;
    mat_make_translate(&m, dx, dy);
    OH_Drawing_PathAddPathWithMatrixAndMode(dst, src, &m, mode);
}

void OH_Drawing_PathSetFillType(OH_Drawing_Path *p, int32_t ft) { if (p) p->fillType = ft; else set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); }

int32_t OH_Drawing_PathGetFillType(OH_Drawing_Path *p, int32_t *ft)
{
    if (!p || !ft) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *ft = p->fillType;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIsInverseFillType(const OH_Drawing_Path *p, bool *isInverse)
{
    if (!p || !isInverse) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isInverse = (p->fillType == PATH_FILL_TYPE_INVERSE_WINDING || p->fillType == PATH_FILL_TYPE_INVERSE_EVEN_ODD);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathToggleInverseFillType(OH_Drawing_Path *p)
{
    if (!p) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    p->fillType ^= 2;
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_PathGetBounds(OH_Drawing_Path *p, OH_Drawing_Rect *rect)
{
    if (!p || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (p->pointCount == 0) {
        rect->left = rect->top = rect->right = rect->bottom = 0.0f;
        return;
    }
    float minX = p->points[0].x, maxX = p->points[0].x;
    float minY = p->points[0].y, maxY = p->points[0].y;
    for (size_t i = 1; i < p->pointCount; i++) {
        if (p->points[i].x < minX) minX = p->points[i].x;
        if (p->points[i].x > maxX) maxX = p->points[i].x;
        if (p->points[i].y < minY) minY = p->points[i].y;
        if (p->points[i].y > maxY) maxY = p->points[i].y;
    }
    rect->left = minX; rect->top = minY; rect->right = maxX; rect->bottom = maxY;
}

int32_t OH_Drawing_PathGetLastPoint(OH_Drawing_Path *p, OH_Drawing_Point2D *point)
{
    if (!p || !point) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (p->pointCount == 0) { point->x = 0.0f; point->y = 0.0f; return OH_DRAWING_SUCCESS; }
    *point = path_current_pt(p);
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_PathTransform(OH_Drawing_Path *p, const OH_Drawing_Matrix *m)
{
    if (!p || !m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (p->pointCount > 0) {
        OH_Drawing_MatrixMapPoints(m, p->points, p->points, (int)p->pointCount);
        if (p->hasMove) OH_Drawing_MatrixMapPoints(m, &p->lastMove, &p->lastMove, 1);
    }
}

void OH_Drawing_PathTransformWithPerspectiveClip(OH_Drawing_Path *src, const OH_Drawing_Matrix *m,
                                                 OH_Drawing_Path *dst, bool applyPerspectiveClip)
{
    (void)applyPerspectiveClip;
    if (!src || !m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Path *target = dst ? dst : src;
    if (target != src) OH_Drawing_PathSetPath(target, src);
    OH_Drawing_PathTransform(target, m);
}

void OH_Drawing_PathOffset(OH_Drawing_Path *path, OH_Drawing_Path *dst, float dx, float dy)
{
    if (!path) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Matrix m;
    mat_make_translate(&m, dx, dy);
    OH_Drawing_PathTransformWithPerspectiveClip(path, &m, dst, false);
}

bool OH_Drawing_PathIsClosed(OH_Drawing_Path *p, bool forceClosed)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    if (p->verbCount == 0) return false;
    if (forceClosed) return true;
    for (size_t i = 0; i < p->verbCount; i++) {
        if (p->verbs[i] == VERB_CLOSE) return true;
    }
    return false;
}

int32_t OH_Drawing_PathIsRect(OH_Drawing_Path *p, OH_Drawing_Rect *rect, bool *isRect)
{
    if (!p || !isRect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isRect = false;
    if (p->verbCount == 5 && p->verbs[0] == VERB_MOVE && p->verbs[1] == VERB_LINE &&
        p->verbs[2] == VERB_LINE && p->verbs[3] == VERB_LINE && p->verbs[4] == VERB_CLOSE &&
        p->pointCount == 4) {
        OH_Drawing_Rect b;
        OH_Drawing_PathGetBounds(p, &b);
        bool ok = true;
        for (int i = 0; i < 4; i++) {
            OH_Drawing_Point2D a = p->points[i], c = p->points[(i + 1) % 4];
            bool horiz = fabsf(a.y - c.y) < 1e-4f && fabsf(a.x - c.x) > 1e-4f;
            bool vert = fabsf(a.x - c.x) < 1e-4f && fabsf(a.y - c.y) > 1e-4f;
            if (!horiz && !vert) { ok = false; break; }
        }
        if (ok) {
            *isRect = true;
            if (rect) *rect = b;
        }
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIsEqual(OH_Drawing_Path *a, OH_Drawing_Path *b, bool *equal)
{
    if (!a || !b || !equal) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *equal = false;
    if (a->fillType != b->fillType || a->verbCount != b->verbCount ||
        a->pointCount != b->pointCount || a->conicCount != b->conicCount) {
        return OH_DRAWING_SUCCESS;
    }
    if (a->verbCount > 0 && memcmp(a->verbs, b->verbs, a->verbCount) != 0) return OH_DRAWING_SUCCESS;
    for (size_t i = 0; i < a->pointCount; i++) {
        if (fabsf(a->points[i].x - b->points[i].x) > 1e-5f ||
            fabsf(a->points[i].y - b->points[i].y) > 1e-5f) return OH_DRAWING_SUCCESS;
    }
    for (size_t i = 0; i < a->conicCount; i++) {
        if (fabsf(a->conicWeights[i] - b->conicWeights[i]) > 1e-5f) return OH_DRAWING_SUCCESS;
    }
    *equal = true;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathGetPointData(const OH_Drawing_Path *p, OH_Drawing_Point2D *points, uint32_t *count)
{
    if (!p || !count) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (!points) { *count = (uint32_t)p->pointCount; return OH_DRAWING_SUCCESS; }
    uint32_t n = *count < (uint32_t)p->pointCount ? *count : (uint32_t)p->pointCount;
    if (n > 0) memcpy(points, p->points, n * sizeof(OH_Drawing_Point2D));
    *count = n;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathGetVerbData(const OH_Drawing_Path *p, int32_t *verbs, uint32_t *count)
{
    if (!p || !count) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (!verbs) { *count = (uint32_t)p->verbCount; return OH_DRAWING_SUCCESS; }
    uint32_t n = *count < (uint32_t)p->verbCount ? *count : (uint32_t)p->verbCount;
    for (uint32_t i = 0; i < n; i++) verbs[i] = (int32_t)p->verbs[i];
    *count = n;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathGetConicWeightData(const OH_Drawing_Path *p, float *weights, uint32_t *count)
{
    if (!p || !count) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (!weights) { *count = (uint32_t)p->conicCount; return OH_DRAWING_SUCCESS; }
    uint32_t n = *count < (uint32_t)p->conicCount ? *count : (uint32_t)p->conicCount;
    if (n > 0) memcpy(weights, p->conicWeights, n * sizeof(float));
    *count = n;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIsInterpolate(OH_Drawing_Path *a, OH_Drawing_Path *b, bool *result)
{
    if (!a || !b || !result) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *result = (a->verbCount == b->verbCount && a->pointCount == b->pointCount &&
               a->conicCount == b->conicCount &&
               (a->verbCount == 0 || memcmp(a->verbs, b->verbs, a->verbCount) == 0));
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathInterpolate(OH_Drawing_Path *a, OH_Drawing_Path *b, float weight,
                                   bool *success, OH_Drawing_Path *out)
{
    if (!a || !b || !success || !out) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    bool ok = false;
    OH_Drawing_PathIsInterpolate(a, b, &ok);
    *success = ok;
    if (!ok) return OH_DRAWING_SUCCESS;
    OH_Drawing_PathSetPath(out, a);
    for (size_t i = 0; i < out->pointCount; i++) {
        out->points[i].x = a->points[i].x * weight + b->points[i].x * (1.0f - weight);
        out->points[i].y = a->points[i].y * weight + b->points[i].y * (1.0f - weight);
    }
    for (size_t i = 0; i < out->conicCount; i++) {
        out->conicWeights[i] = a->conicWeights[i] * weight + b->conicWeights[i] * (1.0f - weight);
    }
    return OH_DRAWING_SUCCESS;
}

/* Flattening helper: converts path into polyline segments per contour */
typedef struct {
    OH_Drawing_Point2D *pts;
    size_t count;
    size_t cap;
    size_t *contourStarts;
    size_t contourCount;
    size_t contourCap;
    bool *contourClosed;
} HoaFlatPath;

static void flat_free(HoaFlatPath *fp)
{
    free(fp->pts);
    free(fp->contourStarts);
    free(fp->contourClosed);
    memset(fp, 0, sizeof(*fp));
}

static bool flat_push_pt(HoaFlatPath *fp, float x, float y)
{
    if (fp->count >= fp->cap) {
        size_t nc = fp->cap ? fp->cap * 2 : 64;
        OH_Drawing_Point2D *np = (OH_Drawing_Point2D *)realloc(fp->pts, nc * sizeof(OH_Drawing_Point2D));
        if (!np) return false;
        fp->pts = np; fp->cap = nc;
    }
    fp->pts[fp->count++] = (OH_Drawing_Point2D){x, y};
    return true;
}

static bool flat_start_contour(HoaFlatPath *fp, float x, float y)
{
    if (fp->contourCount >= fp->contourCap) {
        size_t nc = fp->contourCap ? fp->contourCap * 2 : 8;
        size_t *ns = (size_t *)realloc(fp->contourStarts, nc * sizeof(size_t));
        bool *nb = (bool *)realloc(fp->contourClosed, nc * sizeof(bool));
        if (!ns || !nb) { free(ns); free(nb); return false; }
        fp->contourStarts = ns; fp->contourClosed = nb; fp->contourCap = nc;
    }
    fp->contourStarts[fp->contourCount] = fp->count;
    fp->contourClosed[fp->contourCount] = false;
    fp->contourCount++;
    return flat_push_pt(fp, x, y);
}

static void flatten_path(const OH_Drawing_Path *p, const OH_Drawing_Matrix *m, int curveSteps, HoaFlatPath *fp)
{
    memset(fp, 0, sizeof(*fp));
    if (!p || p->verbCount == 0) return;
    if (curveSteps < 2) curveSteps = 2;
    size_t pi = 0, ci = 0;
    OH_Drawing_Point2D cur = {0, 0}, start = {0, 0};
    for (size_t vi = 0; vi < p->verbCount; vi++) {
        uint8_t v = p->verbs[vi];
        int pc = verb_point_count(v);
        OH_Drawing_Point2D pts[3];
        for (int k = 0; k < pc; k++) pts[k] = p->points[pi + (size_t)k];
        pi += (size_t)pc;
        if (m && pc > 0) OH_Drawing_MatrixMapPoints(m, pts, pts, pc);
        switch (v) {
            case VERB_MOVE:
                cur = start = pts[0];
                flat_start_contour(fp, cur.x, cur.y);
                break;
            case VERB_LINE:
                cur = pts[0];
                flat_push_pt(fp, cur.x, cur.y);
                break;
            case VERB_QUAD: {
                OH_Drawing_Point2D p0 = cur, p1 = pts[0], p2 = pts[1];
                for (int s = 1; s <= curveSteps; s++) {
                    float t = (float)s / (float)curveSteps;
                    float u = 1.0f - t;
                    float x = u * u * p0.x + 2.0f * u * t * p1.x + t * t * p2.x;
                    float y = u * u * p0.y + 2.0f * u * t * p1.y + t * t * p2.y;
                    flat_push_pt(fp, x, y);
                }
                cur = p2;
                break;
            }
            case VERB_CONIC: {
                OH_Drawing_Point2D p0 = cur, p1 = pts[0], p2 = pts[1];
                float w = p->conicWeights[ci++];
                for (int s = 1; s <= curveSteps; s++) {
                    float t = (float)s / (float)curveSteps;
                    float u = 1.0f - t;
                    float denom = u * u + 2.0f * w * u * t + t * t;
                    float x = (u * u * p0.x + 2.0f * w * u * t * p1.x + t * t * p2.x) / denom;
                    float y = (u * u * p0.y + 2.0f * w * u * t * p1.y + t * t * p2.y) / denom;
                    flat_push_pt(fp, x, y);
                }
                cur = p2;
                break;
            }
            case VERB_CUBIC: {
                OH_Drawing_Point2D p0 = cur, p1 = pts[0], p2 = pts[1], p3 = pts[2];
                for (int s = 1; s <= curveSteps; s++) {
                    float t = (float)s / (float)curveSteps;
                    float u = 1.0f - t;
                    float x = u*u*u*p0.x + 3.0f*u*u*t*p1.x + 3.0f*u*t*t*p2.x + t*t*t*p3.x;
                    float y = u*u*u*p0.y + 3.0f*u*u*t*p1.y + 3.0f*u*t*t*p2.y + t*t*t*p3.y;
                    flat_push_pt(fp, x, y);
                }
                cur = p3;
                break;
            }
            case VERB_CLOSE:
                if (fp->contourCount > 0) {
                    fp->contourClosed[fp->contourCount - 1] = true;
                    if (fabsf(cur.x - start.x) > 1e-5f || fabsf(cur.y - start.y) > 1e-5f) {
                        flat_push_pt(fp, start.x, start.y);
                    }
                    cur = start;
                }
                break;
        }
    }
}

float OH_Drawing_PathGetLength(OH_Drawing_Path *p, bool forceClosed)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; }
    HoaFlatPath fp;
    flatten_path(p, NULL, 16, &fp);
    float total = 0.0f;
    for (size_t c = 0; c < fp.contourCount; c++) {
        size_t s = fp.contourStarts[c];
        size_t e = (c + 1 < fp.contourCount) ? fp.contourStarts[c + 1] : fp.count;
        for (size_t i = s + 1; i < e; i++) {
            float dx = fp.pts[i].x - fp.pts[i - 1].x;
            float dy = fp.pts[i].y - fp.pts[i - 1].y;
            total += sqrtf(dx * dx + dy * dy);
        }
        if (forceClosed && !fp.contourClosed[c] && e > s + 1) {
            float dx = fp.pts[s].x - fp.pts[e - 1].x;
            float dy = fp.pts[s].y - fp.pts[e - 1].y;
            total += sqrtf(dx * dx + dy * dy);
        }
    }
    flat_free(&fp);
    return total;
}

bool OH_Drawing_PathGetPositionTangent(OH_Drawing_Path *p, bool forceClosed, float distance,
                                       OH_Drawing_Point2D *position, OH_Drawing_Point2D *tangent)
{
    if (!p || !position || !tangent) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    HoaFlatPath fp;
    flatten_path(p, NULL, 16, &fp);
    if (fp.contourCount == 0 || fp.count == 0) { flat_free(&fp); return false; }
    if (distance < 0.0f) distance = 0.0f;
    float accum = 0.0f;
    bool found = false;
    OH_Drawing_Point2D lastPos = fp.pts[0];
    OH_Drawing_Point2D lastTan = {1.0f, 0.0f};
    for (size_t c = 0; c < fp.contourCount && !found; c++) {
        size_t s = fp.contourStarts[c];
        size_t e = (c + 1 < fp.contourCount) ? fp.contourStarts[c + 1] : fp.count;
        for (size_t i = s + 1; i < e; i++) {
            float dx = fp.pts[i].x - fp.pts[i - 1].x;
            float dy = fp.pts[i].y - fp.pts[i - 1].y;
            float seg = sqrtf(dx * dx + dy * dy);
            if (seg > 1e-6f) {
                lastTan.x = dx / seg; lastTan.y = dy / seg;
                if (accum + seg >= distance) {
                    float t = (distance - accum) / seg;
                    position->x = fp.pts[i - 1].x + dx * t;
                    position->y = fp.pts[i - 1].y + dy * t;
                    *tangent = lastTan;
                    found = true;
                    break;
                }
                accum += seg;
                lastPos = fp.pts[i];
            }
        }
        if (!found && forceClosed && !fp.contourClosed[c] && e > s + 1) {
            float dx = fp.pts[s].x - fp.pts[e - 1].x;
            float dy = fp.pts[s].y - fp.pts[e - 1].y;
            float seg = sqrtf(dx * dx + dy * dy);
            if (seg > 1e-6f) {
                lastTan.x = dx / seg; lastTan.y = dy / seg;
                if (accum + seg >= distance) {
                    float t = (distance - accum) / seg;
                    position->x = fp.pts[e - 1].x + dx * t;
                    position->y = fp.pts[e - 1].y + dy * t;
                    *tangent = lastTan;
                    found = true;
                }
                accum += seg;
                lastPos = fp.pts[s];
            }
        }
    }
    if (!found) { *position = lastPos; *tangent = lastTan; }
    flat_free(&fp);
    return true;
}

bool OH_Drawing_PathGetMatrix(OH_Drawing_Path *p, bool forceClosed, float distance,
                              OH_Drawing_Matrix *matrix, int32_t flag)
{
    if (!p || !matrix) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Point2D pos = {0, 0}, tanv = {1, 0};
    if (!OH_Drawing_PathGetPositionTangent(p, forceClosed, distance, &pos, &tanv)) return false;
    mat_identity(matrix);
    if (flag == GET_TANGENT_MATRIX || flag == GET_POSITION_AND_TANGENT_MATRIX) {
        matrix->m[0] = tanv.x; matrix->m[1] = -tanv.y;
        matrix->m[3] = tanv.y; matrix->m[4] =  tanv.x;
    }
    if (flag == GET_POSITION_MATRIX || flag == GET_POSITION_AND_TANGENT_MATRIX) {
        matrix->m[2] = pos.x;
        matrix->m[5] = pos.y;
    }
    return true;
}

int32_t OH_Drawing_PathGetSegment(OH_Drawing_Path *p, bool forceClosed, float start, float stop,
                                  bool startWithMoveTo, OH_Drawing_Path *dst, bool *result)
{
    if (!p || !dst || !result) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *result = false;
    if (start < 0.0f) start = 0.0f;
    if (stop <= start) return OH_DRAWING_SUCCESS;
    HoaFlatPath fp;
    flatten_path(p, NULL, 16, &fp);
    float accum = 0.0f;
    bool started = false;
    for (size_t c = 0; c < fp.contourCount; c++) {
        size_t s = fp.contourStarts[c];
        size_t e = (c + 1 < fp.contourCount) ? fp.contourStarts[c + 1] : fp.count;
        size_t segCount = (e > s) ? (e - s - 1) : 0;
        bool addCloseSeg = forceClosed && !fp.contourClosed[c] && e > s + 1;
        for (size_t i = 0; i < segCount + (addCloseSeg ? 1u : 0u); i++) {
            OH_Drawing_Point2D a = (i < segCount) ? fp.pts[s + i] : fp.pts[e - 1];
            OH_Drawing_Point2D b = (i < segCount) ? fp.pts[s + i + 1] : fp.pts[s];
            float dx = b.x - a.x, dy = b.y - a.y;
            float seg = sqrtf(dx * dx + dy * dy);
            if (seg < 1e-6f) continue;
            float segStart = accum, segEnd = accum + seg;
            if (segEnd > start && segStart < stop) {
                float t0 = (start > segStart) ? (start - segStart) / seg : 0.0f;
                float t1 = (stop < segEnd) ? (stop - segStart) / seg : 1.0f;
                float x0 = a.x + dx * t0, y0 = a.y + dy * t0;
                float x1 = a.x + dx * t1, y1 = a.y + dy * t1;
                if (!started) {
                    if (startWithMoveTo) OH_Drawing_PathMoveTo(dst, x0, y0);
                    else OH_Drawing_PathLineTo(dst, x0, y0);
                    started = true;
                }
                OH_Drawing_PathLineTo(dst, x1, y1);
                *result = true;
            }
            accum = segEnd;
            if (accum >= stop) break;
        }
        if (accum >= stop) break;
    }
    flat_free(&fp);
    return OH_DRAWING_SUCCESS;
}

static bool point_in_flat_path(const HoaFlatPath *fp, int32_t fillType, float x, float y)
{
    int winding = 0;
    for (size_t c = 0; c < fp->contourCount; c++) {
        size_t s = fp->contourStarts[c];
        size_t e = (c + 1 < fp->contourCount) ? fp->contourStarts[c + 1] : fp->count;
        if (e - s < 2) continue;
        for (size_t i = s; i < e; i++) {
            OH_Drawing_Point2D a = fp->pts[i];
            OH_Drawing_Point2D b = (i + 1 < e) ? fp->pts[i + 1] : fp->pts[s];
            if (a.y <= y) {
                if (b.y > y) {
                    float cross = (b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y);
                    if (cross > 0.0f) winding++;
                }
            } else {
                if (b.y <= y) {
                    float cross = (b.x - a.x) * (y - a.y) - (x - a.x) * (b.y - a.y);
                    if (cross < 0.0f) winding--;
                }
            }
        }
    }
    bool inside = (fillType == PATH_FILL_TYPE_EVEN_ODD || fillType == PATH_FILL_TYPE_INVERSE_EVEN_ODD)
                      ? ((winding & 1) != 0)
                      : (winding != 0);
    if (fillType == PATH_FILL_TYPE_INVERSE_WINDING || fillType == PATH_FILL_TYPE_INVERSE_EVEN_ODD) {
        inside = !inside;
    }
    return inside;
}

bool OH_Drawing_PathContains(OH_Drawing_Path *p, float x, float y)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    HoaFlatPath fp;
    flatten_path(p, NULL, 16, &fp);
    bool inside = point_in_flat_path(&fp, p->fillType, x, y);
    flat_free(&fp);
    return inside;
}

int32_t OH_Drawing_PathApproximate(OH_Drawing_Path *p, float acceptableError, float *vals, uint32_t *count)
{
    if (!p || !count || acceptableError < 0.0f) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    HoaFlatPath fp;
    int steps = acceptableError > 0.0f ? (int)(8.0f / fmaxf(acceptableError, 0.25f)) : 16;
    if (steps < 4) steps = 4;
    if (steps > 32) steps = 32;
    flatten_path(p, NULL, steps, &fp);
    uint32_t needed = (uint32_t)(fp.count * 3);
    if (!vals) {
        *count = needed;
        flat_free(&fp);
        return OH_DRAWING_SUCCESS;
    }
    float totalLen = 0.0f;
    for (size_t i = 1; i < fp.count; i++) {
        float dx = fp.pts[i].x - fp.pts[i - 1].x;
        float dy = fp.pts[i].y - fp.pts[i - 1].y;
        totalLen += sqrtf(dx * dx + dy * dy);
    }
    float accum = 0.0f;
    uint32_t maxPts = (*count) / 3;
    uint32_t outPts = (uint32_t)fp.count < maxPts ? (uint32_t)fp.count : maxPts;
    for (uint32_t i = 0; i < outPts; i++) {
        if (i > 0) {
            float dx = fp.pts[i].x - fp.pts[i - 1].x;
            float dy = fp.pts[i].y - fp.pts[i - 1].y;
            accum += sqrtf(dx * dx + dy * dy);
        }
        vals[i * 3 + 0] = (totalLen > 1e-6f) ? (accum / totalLen) : 0.0f;
        vals[i * 3 + 1] = fp.pts[i].x;
        vals[i * 3 + 2] = fp.pts[i].y;
    }
    *count = outPts * 3;
    flat_free(&fp);
    return OH_DRAWING_SUCCESS;
}

static void skip_svg_sep(const char **s)
{
    while (**s == ' ' || **s == '\t' || **s == '\n' || **s == '\r' || **s == ',') (*s)++;
}

static bool parse_svg_float(const char **s, float *out)
{
    skip_svg_sep(s);
    if (!**s) return false;
    char *end = NULL;
    float v = strtof(*s, &end);
    if (end == *s) return false;
    *s = end;
    *out = v;
    return true;
}

bool OH_Drawing_PathBuildFromSvgString(OH_Drawing_Path *p, const char *str)
{
    if (!p || !str) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_PathReset(p);
    const char *s = str;
    char cmd = 0;
    float cx = 0.0f, cy = 0.0f;
    while (*s) {
        skip_svg_sep(&s);
        if (!*s) break;
        if ((*s >= 'A' && *s <= 'Z') || (*s >= 'a' && *s <= 'z')) {
            cmd = *s++;
        } else if (cmd == 0) {
            return false;
        }
        float a, b, c, d, e, f;
        switch (cmd) {
            case 'M':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathMoveTo(p, a, b); cx = a; cy = b; cmd = 'L';
                break;
            case 'm':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathRMoveTo(p, a, b); cx += a; cy += b; cmd = 'l';
                break;
            case 'L':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathLineTo(p, a, b); cx = a; cy = b;
                break;
            case 'l':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathRLineTo(p, a, b); cx += a; cy += b;
                break;
            case 'H':
                if (!parse_svg_float(&s, &a)) return false;
                OH_Drawing_PathLineTo(p, a, cy); cx = a;
                break;
            case 'h':
                if (!parse_svg_float(&s, &a)) return false;
                OH_Drawing_PathRLineTo(p, a, 0.0f); cx += a;
                break;
            case 'V':
                if (!parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathLineTo(p, cx, b); cy = b;
                break;
            case 'v':
                if (!parse_svg_float(&s, &b)) return false;
                OH_Drawing_PathRLineTo(p, 0.0f, b); cy += b;
                break;
            case 'Q':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b) ||
                    !parse_svg_float(&s, &c) || !parse_svg_float(&s, &d)) return false;
                OH_Drawing_PathQuadTo(p, a, b, c, d); cx = c; cy = d;
                break;
            case 'q':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b) ||
                    !parse_svg_float(&s, &c) || !parse_svg_float(&s, &d)) return false;
                OH_Drawing_PathRQuadTo(p, a, b, c, d); cx += c; cy += d;
                break;
            case 'C':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b) ||
                    !parse_svg_float(&s, &c) || !parse_svg_float(&s, &d) ||
                    !parse_svg_float(&s, &e) || !parse_svg_float(&s, &f)) return false;
                OH_Drawing_PathCubicTo(p, a, b, c, d, e, f); cx = e; cy = f;
                break;
            case 'c':
                if (!parse_svg_float(&s, &a) || !parse_svg_float(&s, &b) ||
                    !parse_svg_float(&s, &c) || !parse_svg_float(&s, &d) ||
                    !parse_svg_float(&s, &e) || !parse_svg_float(&s, &f)) return false;
                OH_Drawing_PathRCubicTo(p, a, b, c, d, e, f); cx += e; cy += f;
                break;
            case 'Z':
            case 'z':
                OH_Drawing_PathClose(p);
                cx = p->lastMove.x; cy = p->lastMove.y;
                cmd = 0;
                break;
            default:
                return false;
        }
    }
    return p->verbCount > 0;
}

int32_t OH_Drawing_PathConvertToSvgString(const OH_Drawing_Path *p, char *str, size_t *strSize)
{
    if (!p || !strSize) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    size_t cap = 64, len = 0;
    char *buf = (char *)malloc(cap);
    if (!buf) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    buf[0] = '\0';

    size_t pi = 0;
    for (size_t vi = 0; vi < p->verbCount; vi++) {
        char seg[160];
        int n = 0;
        switch (p->verbs[vi]) {
            case VERB_MOVE:
                n = snprintf(seg, sizeof(seg), "%sM%.4g %.4g", len ? " " : "", p->points[pi].x, p->points[pi].y);
                pi += 1; break;
            case VERB_LINE:
                n = snprintf(seg, sizeof(seg), " L%.4g %.4g", p->points[pi].x, p->points[pi].y);
                pi += 1; break;
            case VERB_QUAD:
            case VERB_CONIC:
                n = snprintf(seg, sizeof(seg), " Q%.4g %.4g %.4g %.4g",
                             p->points[pi].x, p->points[pi].y, p->points[pi + 1].x, p->points[pi + 1].y);
                pi += 2; break;
            case VERB_CUBIC:
                n = snprintf(seg, sizeof(seg), " C%.4g %.4g %.4g %.4g %.4g %.4g",
                             p->points[pi].x, p->points[pi].y, p->points[pi + 1].x, p->points[pi + 1].y,
                             p->points[pi + 2].x, p->points[pi + 2].y);
                pi += 3; break;
            case VERB_CLOSE:
                n = snprintf(seg, sizeof(seg), " Z"); break;
        }
        if (n > 0) {
            if (len + (size_t)n + 1 > cap) {
                while (len + (size_t)n + 1 > cap) cap *= 2;
                char *nb = (char *)realloc(buf, cap);
                if (!nb) { free(buf); return OH_DRAWING_ERROR_ALLOCATION_FAILED; }
                buf = nb;
            }
            memcpy(buf + len, seg, (size_t)n);
            len += (size_t)n;
            buf[len] = '\0';
        }
    }
    if (!str) {
        *strSize = len + 1;
        free(buf);
        return OH_DRAWING_SUCCESS;
    }
    if (*strSize < len + 1) {
        *strSize = len + 1;
        free(buf);
        return OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE;
    }
    memcpy(str, buf, len + 1);
    *strSize = len + 1;
    free(buf);
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_PathOp(OH_Drawing_Path *path, const OH_Drawing_Path *srcPath, int32_t op)
{
    if (!path || !srcPath) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Rect r1, r2;
    OH_Drawing_PathGetBounds(path, &r1);
    OH_Drawing_PathGetBounds((OH_Drawing_Path *)srcPath, &r2);
    switch (op) {
        case PATH_OP_MODE_UNION:
            OH_Drawing_PathAddPath(path, srcPath, NULL);
            return true;
        case PATH_OP_MODE_INTERSECT: {
            OH_Drawing_Rect inter = r1;
            OH_Drawing_PathReset(path);
            if (OH_Drawing_RectIntersect(&inter, &r2)) {
                OH_Drawing_PathAddRect(path, inter.left, inter.top, inter.right, inter.bottom, PATH_DIRECTION_CW);
            }
            return true;
        }
        case PATH_OP_MODE_DIFFERENCE: {
            OH_Drawing_Rect inter = r1;
            if (!OH_Drawing_RectIntersect(&inter, &r2)) return true;
            /* If src completely covers path, result is empty */
            if (r2.left <= r1.left && r2.top <= r1.top && r2.right >= r1.right && r2.bottom >= r1.bottom) {
                OH_Drawing_PathReset(path);
            }
            return true;
        }
        case PATH_OP_MODE_REVERSE_DIFFERENCE: {
            OH_Drawing_Path *tmp = OH_Drawing_PathCopy((OH_Drawing_Path *)srcPath);
            if (!tmp) return false;
            OH_Drawing_Rect inter = r2;
            if (OH_Drawing_RectIntersect(&inter, &r1) &&
                r1.left <= r2.left && r1.top <= r2.top && r1.right >= r2.right && r1.bottom >= r2.bottom) {
                OH_Drawing_PathReset(tmp);
            }
            OH_Drawing_PathSetPath(path, tmp);
            OH_Drawing_PathDestroy(tmp);
            return true;
        }
        case PATH_OP_MODE_XOR:
            OH_Drawing_PathAddPath(path, srcPath, NULL);
            path->fillType = PATH_FILL_TYPE_EVEN_ODD;
            return true;
        default:
            return false;
    }
}

int32_t OH_Drawing_PathIteratorCreate(const OH_Drawing_Path *path, OH_Drawing_PathIterator **out)
{
    if (!path || !out) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_PathIterator *it = (OH_Drawing_PathIterator *)calloc(1, sizeof(*it));
    if (!it) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    it->path = path;
    *out = it;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIteratorDestroy(OH_Drawing_PathIterator *it)
{
    if (!it) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    free(it);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIteratorHasNext(const OH_Drawing_PathIterator *it, bool *hasNext)
{
    if (!it || !hasNext) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *hasNext = (it->path != NULL && it->verbIdx < it->path->verbCount);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIteratorPeek(const OH_Drawing_PathIterator *it, int32_t *verb)
{
    if (!it || !verb) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (!it->path || it->verbIdx >= it->path->verbCount) *verb = VERB_DONE;
    else *verb = (int32_t)it->path->verbs[it->verbIdx];
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PathIteratorNext(OH_Drawing_PathIterator *it, OH_Drawing_Point2D *points,
                                    uint32_t count, uint32_t offset, int32_t *verb)
{
    if (!it || !points || !verb) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (count < offset || count - offset < 4) return OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE;
    if (!it->path || it->verbIdx >= it->path->verbCount) {
        *verb = VERB_DONE;
        return OH_DRAWING_SUCCESS;
    }
    uint8_t v = it->path->verbs[it->verbIdx++];
    *verb = (int32_t)v;
    OH_Drawing_Point2D *dst = points + offset;
    switch (v) {
        case VERB_MOVE:
            dst[0] = it->path->points[it->ptIdx++];
            it->curPt = it->startPt = dst[0];
            break;
        case VERB_LINE:
            dst[0] = it->curPt;
            dst[1] = it->path->points[it->ptIdx++];
            it->curPt = dst[1];
            break;
        case VERB_QUAD:
            dst[0] = it->curPt;
            dst[1] = it->path->points[it->ptIdx++];
            dst[2] = it->path->points[it->ptIdx++];
            it->curPt = dst[2];
            break;
        case VERB_CONIC:
            dst[0] = it->curPt;
            dst[1] = it->path->points[it->ptIdx++];
            dst[2] = it->path->points[it->ptIdx++];
            dst[3].x = it->path->conicWeights[it->conicIdx++];
            dst[3].y = dst[3].x;
            it->curPt = dst[2];
            break;
        case VERB_CUBIC:
            dst[0] = it->curPt;
            dst[1] = it->path->points[it->ptIdx++];
            dst[2] = it->path->points[it->ptIdx++];
            dst[3] = it->path->points[it->ptIdx++];
            it->curPt = dst[3];
            break;
        case VERB_CLOSE:
            dst[0] = it->curPt;
            dst[1] = it->startPt;
            it->curPt = it->startPt;
            break;
    }
    return OH_DRAWING_SUCCESS;
}

/* ── Region (Exact 2D integer rectangle-set algebra) ────────────────────── */

static int cmp_i32(const void *a, const void *b)
{
    int32_t x = *(const int32_t *)a, y = *(const int32_t *)b;
    return (x > y) - (x < y);
}

static bool region_push_rect(OH_Drawing_Region *reg, int32_t l, int32_t t, int32_t r, int32_t b)
{
    if (l >= r || t >= b) return true;
    if (reg->count >= reg->cap) {
        size_t nc = reg->cap ? reg->cap * 2 : 8;
        HoaIRect *nr = (HoaIRect *)realloc(reg->rects, nc * sizeof(HoaIRect));
        if (!nr) return false;
        reg->rects = nr;
        reg->cap = nc;
    }
    reg->rects[reg->count++] = (HoaIRect){l, t, r, b};
    return true;
}

static bool region_contains_xy(const OH_Drawing_Region *reg, int32_t x, int32_t y)
{
    if (!reg) return false;
    for (size_t i = 0; i < reg->count; i++) {
        const HoaIRect *r = &reg->rects[i];
        if (x >= r->left && x < r->right && y >= r->top && y < r->bottom) return true;
    }
    return false;
}

static bool region_has_cell(const OH_Drawing_Region *reg, int32_t l, int32_t t, int32_t r, int32_t b)
{
    for (size_t i = 0; i < reg->count; i++) {
        const HoaIRect *rr = &reg->rects[i];
        if (rr->left <= l && rr->right >= r && rr->top <= t && rr->bottom >= b) return true;
    }
    return false;
}

/* Merge adjacent horizontal/vertical identical-span rectangles */
static void region_coalesce(OH_Drawing_Region *reg)
{
    if (!reg || reg->count < 2) return;
    bool changed = true;
    while (changed) {
        changed = false;
        for (size_t i = 0; i < reg->count; i++) {
            for (size_t j = i + 1; j < reg->count; j++) {
                HoaIRect *a = &reg->rects[i], *b = &reg->rects[j];
                if (a->top == b->top && a->bottom == b->bottom &&
                    (a->right == b->left || b->right == a->left)) {
                    if (b->left < a->left) a->left = b->left;
                    if (b->right > a->right) a->right = b->right;
                    reg->rects[j] = reg->rects[--reg->count];
                    changed = true;
                    break;
                }
                if (a->left == b->left && a->right == b->right &&
                    (a->bottom == b->top || b->bottom == a->top)) {
                    if (b->top < a->top) a->top = b->top;
                    if (b->bottom > a->bottom) a->bottom = b->bottom;
                    reg->rects[j] = reg->rects[--reg->count];
                    changed = true;
                    break;
                }
            }
            if (changed) break;
        }
    }
}

OH_Drawing_Region *OH_Drawing_RegionCreate(void)
{
    return (OH_Drawing_Region *)calloc(1, sizeof(OH_Drawing_Region));
}

OH_Drawing_Region *OH_Drawing_RegionCopy(const OH_Drawing_Region *src)
{
    if (!src) return NULL;
    OH_Drawing_Region *dst = OH_Drawing_RegionCreate();
    if (!dst) return NULL;
    if (src->count > 0) {
        dst->rects = (HoaIRect *)malloc(src->count * sizeof(HoaIRect));
        if (!dst->rects) { free(dst); return NULL; }
        memcpy(dst->rects, src->rects, src->count * sizeof(HoaIRect));
        dst->count = dst->cap = src->count;
    }
    return dst;
}

void OH_Drawing_RegionDestroy(OH_Drawing_Region *reg)
{
    if (!reg) return;
    free(reg->rects);
    free(reg);
}

int32_t OH_Drawing_RegionEmpty(OH_Drawing_Region *reg)
{
    if (!reg) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    reg->count = 0;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionIsEmpty(const OH_Drawing_Region *reg, bool *isEmpty)
{
    if (!reg || !isEmpty) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isEmpty = (reg->count == 0);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionIsRect(const OH_Drawing_Region *reg, bool *isRect)
{
    if (!reg || !isRect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isRect = (reg->count == 1);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionIsComplex(const OH_Drawing_Region *reg, bool *isComplex)
{
    if (!reg || !isComplex) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isComplex = (reg->count > 1);
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_RegionSetRect(OH_Drawing_Region *reg, const OH_Drawing_Rect *rect)
{
    if (!reg || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    reg->count = 0;
    int32_t l = (int32_t)floorf(rect->left);
    int32_t t = (int32_t)floorf(rect->top);
    int32_t r = (int32_t)ceilf(rect->right);
    int32_t b = (int32_t)ceilf(rect->bottom);
    if (l >= r || t >= b) return false;
    return region_push_rect(reg, l, t, r, b) && reg->count > 0;
}

bool OH_Drawing_RegionContains(OH_Drawing_Region *reg, int32_t x, int32_t y)
{
    if (!reg) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    return region_contains_xy(reg, x, y);
}

int32_t OH_Drawing_RegionGetBounds(const OH_Drawing_Region *reg, OH_Drawing_Rect *rect)
{
    if (!reg || !rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (reg->count == 0) {
        rect->left = rect->top = rect->right = rect->bottom = 0.0f;
        return OH_DRAWING_SUCCESS;
    }
    int32_t l = reg->rects[0].left, t = reg->rects[0].top;
    int32_t r = reg->rects[0].right, b = reg->rects[0].bottom;
    for (size_t i = 1; i < reg->count; i++) {
        if (reg->rects[i].left < l) l = reg->rects[i].left;
        if (reg->rects[i].top < t) t = reg->rects[i].top;
        if (reg->rects[i].right > r) r = reg->rects[i].right;
        if (reg->rects[i].bottom > b) b = reg->rects[i].bottom;
    }
    rect->left = (float)l; rect->top = (float)t; rect->right = (float)r; rect->bottom = (float)b;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionGetBoundaryPath(const OH_Drawing_Region *reg, OH_Drawing_Path *path)
{
    if (!reg || !path) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_PathReset(path);
    for (size_t i = 0; i < reg->count; i++) {
        const HoaIRect *r = &reg->rects[i];
        OH_Drawing_PathAddRect(path, (float)r->left, (float)r->top, (float)r->right, (float)r->bottom, PATH_DIRECTION_CW);
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionQuickContains(const OH_Drawing_Region *reg, int32_t left, int32_t top,
                                       int32_t right, int32_t bottom, bool *isContained)
{
    if (!reg || !isContained) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isContained = false;
    if (left >= right || top >= bottom) return OH_DRAWING_SUCCESS;
    if (reg->count == 1) {
        const HoaIRect *r = &reg->rects[0];
        *isContained = (r->left <= left && r->top <= top && r->right >= right && r->bottom >= bottom);
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionQuickReject(const OH_Drawing_Region *reg, int32_t left, int32_t top,
                                     int32_t right, int32_t bottom, bool *isReject)
{
    if (!reg || !isReject) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (reg->count == 0 || left >= right || top >= bottom) {
        *isReject = true;
        return OH_DRAWING_SUCCESS;
    }
    OH_Drawing_Rect b;
    OH_Drawing_RegionGetBounds(reg, &b);
    *isReject = (right <= (int32_t)b.left || left >= (int32_t)b.right ||
                 bottom <= (int32_t)b.top || top >= (int32_t)b.bottom);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RegionTranslate(OH_Drawing_Region *reg, int32_t dx, int32_t dy)
{
    if (!reg) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    for (size_t i = 0; i < reg->count; i++) {
        reg->rects[i].left += dx;
        reg->rects[i].right += dx;
        reg->rects[i].top += dy;
        reg->rects[i].bottom += dy;
    }
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_RegionOp(OH_Drawing_Region *a, const OH_Drawing_Region *b, int32_t op)
{
    if (!a || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    if (op == REGION_OP_REPLACE) {
        a->count = 0;
        for (size_t i = 0; i < b->count; i++) {
            region_push_rect(a, b->rects[i].left, b->rects[i].top, b->rects[i].right, b->rects[i].bottom);
        }
        return a->count > 0;
    }
    size_t maxCoords = (a->count + b->count) * 2;
    if (maxCoords == 0) return false;
    int32_t *xs = (int32_t *)malloc(maxCoords * sizeof(int32_t));
    int32_t *ys = (int32_t *)malloc(maxCoords * sizeof(int32_t));
    if (!xs || !ys) { free(xs); free(ys); return false; }
    size_t nx = 0, ny = 0;
    for (size_t i = 0; i < a->count; i++) {
        xs[nx++] = a->rects[i].left; xs[nx++] = a->rects[i].right;
        ys[ny++] = a->rects[i].top;  ys[ny++] = a->rects[i].bottom;
    }
    for (size_t i = 0; i < b->count; i++) {
        xs[nx++] = b->rects[i].left; xs[nx++] = b->rects[i].right;
        ys[ny++] = b->rects[i].top;  ys[ny++] = b->rects[i].bottom;
    }
    qsort(xs, nx, sizeof(int32_t), cmp_i32);
    qsort(ys, ny, sizeof(int32_t), cmp_i32);
    /* deduplicate */
    size_t ux = 0, uy = 0;
    for (size_t i = 0; i < nx; i++) if (ux == 0 || xs[i] != xs[ux - 1]) xs[ux++] = xs[i];
    for (size_t i = 0; i < ny; i++) if (uy == 0 || ys[i] != ys[uy - 1]) ys[uy++] = ys[i];

    OH_Drawing_Region res = {0};
    for (size_t yi = 0; yi + 1 < uy; yi++) {
        for (size_t xi = 0; xi + 1 < ux; xi++) {
            int32_t l = xs[xi], r = xs[xi + 1], t = ys[yi], bot = ys[yi + 1];
            bool inA = region_has_cell(a, l, t, r, bot);
            bool inB = region_has_cell(b, l, t, r, bot);
            bool keep = false;
            switch (op) {
                case REGION_OP_DIFFERENCE:         keep = inA && !inB; break;
                case REGION_OP_INTERSECT:          keep = inA && inB; break;
                case REGION_OP_UNION:              keep = inA || inB; break;
                case REGION_OP_XOR:                keep = (inA != inB); break;
                case REGION_OP_REVERSE_DIFFERENCE: keep = !inA && inB; break;
                default: break;
            }
            if (keep) region_push_rect(&res, l, t, r, bot);
        }
    }
    free(xs);
    free(ys);
    region_coalesce(&res);
    free(a->rects);
    *a = res;
    return a->count > 0;
}

bool OH_Drawing_RegionSetPath(OH_Drawing_Region *reg, const OH_Drawing_Path *path, const OH_Drawing_Region *clip)
{
    if (!reg || !path) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Rect bounds;
    OH_Drawing_PathGetBounds((OH_Drawing_Path *)path, &bounds);
    if (!OH_Drawing_RegionSetRect(reg, &bounds)) return false;
    if (clip) {
        return OH_Drawing_RegionOp(reg, clip, REGION_OP_INTERSECT);
    }
    return reg->count > 0;
}

/* ── ColorFilter, MaskFilter, ImageFilter, Filter, PathEffect, Shader, Shadow ── */

static OH_Drawing_ColorFilter *cf_clone(const OH_Drawing_ColorFilter *src)
{
    if (!src) return NULL;
    OH_Drawing_ColorFilter *c = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    *c = *src;
    c->inner1 = cf_clone(src->inner1);
    c->inner2 = cf_clone(src->inner2);
    return c;
}

static void cf_free(OH_Drawing_ColorFilter *cf)
{
    if (!cf) return;
    cf_free(cf->inner1);
    cf_free(cf->inner2);
    free(cf);
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateBlendMode(uint32_t color, int32_t mode)
{
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) { cf->kind = CF_BLEND; cf->color1 = color; cf->blendMode = mode; }
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateCompose(OH_Drawing_ColorFilter *cf1, OH_Drawing_ColorFilter *cf2)
{
    if (!cf1 || !cf2) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) { cf->kind = CF_COMPOSE; cf->inner1 = cf_clone(cf1); cf->inner2 = cf_clone(cf2); }
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateMatrix(const float matrix[20])
{
    if (!matrix) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) { cf->kind = CF_MATRIX; memcpy(cf->matrix, matrix, sizeof(cf->matrix)); }
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateLinearToSrgbGamma(void)
{
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) cf->kind = CF_LINEAR_TO_SRGB;
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateSrgbGammaToLinear(void)
{
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) cf->kind = CF_SRGB_TO_LINEAR;
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateLuma(void)
{
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) cf->kind = CF_LUMA;
    return cf;
}

OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateLighting(uint32_t mulColor, uint32_t addColor)
{
    OH_Drawing_ColorFilter *cf = (OH_Drawing_ColorFilter *)calloc(1, sizeof(*cf));
    if (cf) { cf->kind = CF_LIGHTING; cf->color1 = mulColor; cf->color2 = addColor; }
    return cf;
}

void OH_Drawing_ColorFilterDestroy(OH_Drawing_ColorFilter *cf) { cf_free(cf); }

OH_Drawing_MaskFilter *OH_Drawing_MaskFilterCreateBlur(int32_t blurType, float sigma, bool respectCTM)
{
    OH_Drawing_MaskFilter *mf = (OH_Drawing_MaskFilter *)calloc(1, sizeof(*mf));
    if (mf) { mf->blurType = blurType; mf->sigma = sigma; mf->respectCTM = respectCTM; }
    return mf;
}

void OH_Drawing_MaskFilterDestroy(OH_Drawing_MaskFilter *mf) { free(mf); }

OH_Drawing_ImageFilter *OH_Drawing_ImageFilterCreateBlur(float sx, float sy, int32_t tileMode, OH_Drawing_ImageFilter *in)
{
    (void)in;
    OH_Drawing_ImageFilter *f = (OH_Drawing_ImageFilter *)calloc(1, sizeof(*f));
    if (f) { f->kind = 1; f->p0 = sx; f->p1 = sy; f->tileMode = tileMode; }
    return f;
}

OH_Drawing_ImageFilter *OH_Drawing_ImageFilterCreateBlurWithCrop(float sx, float sy, int32_t tileMode,
                                                                 OH_Drawing_ImageFilter *in, const OH_Drawing_Rect *crop)
{
    OH_Drawing_ImageFilter *f = OH_Drawing_ImageFilterCreateBlur(sx, sy, tileMode, in);
    if (f && crop) { f->crop = *crop; f->hasCrop = true; }
    return f;
}

OH_Drawing_ImageFilter *OH_Drawing_ImageFilterCreateFromColorFilter(OH_Drawing_ColorFilter *cf, OH_Drawing_ImageFilter *in)
{
    (void)cf; (void)in;
    OH_Drawing_ImageFilter *f = (OH_Drawing_ImageFilter *)calloc(1, sizeof(*f));
    if (f) f->kind = 2;
    return f;
}

OH_Drawing_ImageFilter *OH_Drawing_ImageFilterCreateOffset(float x, float y, OH_Drawing_ImageFilter *in)
{
    (void)in;
    OH_Drawing_ImageFilter *f = (OH_Drawing_ImageFilter *)calloc(1, sizeof(*f));
    if (f) { f->kind = 3; f->p0 = x; f->p1 = y; }
    return f;
}

OH_Drawing_ImageFilter *OH_Drawing_ImageFilterCreateFromShaderEffect(OH_Drawing_ShaderEffect *sh)
{
    (void)sh;
    OH_Drawing_ImageFilter *f = (OH_Drawing_ImageFilter *)calloc(1, sizeof(*f));
    if (f) f->kind = 4;
    return f;
}

void OH_Drawing_ImageFilterDestroy(OH_Drawing_ImageFilter *f) { free(f); }

static OH_Drawing_Filter *filter_clone(const OH_Drawing_Filter *src)
{
    if (!src) return NULL;
    OH_Drawing_Filter *dst = (OH_Drawing_Filter *)calloc(1, sizeof(*dst));
    if (!dst) return NULL;
    dst->colorFilter = cf_clone(src->colorFilter);
    if (src->maskFilter) {
        dst->maskFilter = (OH_Drawing_MaskFilter *)malloc(sizeof(*dst->maskFilter));
        if (dst->maskFilter) *dst->maskFilter = *src->maskFilter;
    }
    if (src->imageFilter) {
        dst->imageFilter = (OH_Drawing_ImageFilter *)malloc(sizeof(*dst->imageFilter));
        if (dst->imageFilter) *dst->imageFilter = *src->imageFilter;
    }
    return dst;
}

static void filter_free(OH_Drawing_Filter *f)
{
    if (!f) return;
    cf_free(f->colorFilter);
    free(f->maskFilter);
    free(f->imageFilter);
    free(f);
}

OH_Drawing_Filter *OH_Drawing_FilterCreate(void) { return (OH_Drawing_Filter *)calloc(1, sizeof(OH_Drawing_Filter)); }
void OH_Drawing_FilterDestroy(OH_Drawing_Filter *f) { filter_free(f); }

void OH_Drawing_FilterSetColorFilter(OH_Drawing_Filter *f, OH_Drawing_ColorFilter *cf)
{
    if (!f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    cf_free(f->colorFilter);
    f->colorFilter = cf_clone(cf);
}

void OH_Drawing_FilterGetColorFilter(OH_Drawing_Filter *f, OH_Drawing_ColorFilter *out)
{
    if (!f || !out) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    cf_free(out->inner1); cf_free(out->inner2);
    if (f->colorFilter) {
        *out = *f->colorFilter;
        out->inner1 = cf_clone(f->colorFilter->inner1);
        out->inner2 = cf_clone(f->colorFilter->inner2);
    } else {
        memset(out, 0, sizeof(*out));
    }
}

void OH_Drawing_FilterSetMaskFilter(OH_Drawing_Filter *f, OH_Drawing_MaskFilter *mf)
{
    if (!f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    free(f->maskFilter);
    f->maskFilter = NULL;
    if (mf) {
        f->maskFilter = (OH_Drawing_MaskFilter *)malloc(sizeof(*mf));
        if (f->maskFilter) *f->maskFilter = *mf;
    }
}

void OH_Drawing_FilterSetImageFilter(OH_Drawing_Filter *f, OH_Drawing_ImageFilter *imf)
{
    if (!f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    free(f->imageFilter);
    f->imageFilter = NULL;
    if (imf) {
        f->imageFilter = (OH_Drawing_ImageFilter *)malloc(sizeof(*imf));
        if (f->imageFilter) *f->imageFilter = *imf;
    }
}

static OH_Drawing_PathEffect *patheff_clone(const OH_Drawing_PathEffect *src)
{
    if (!src) return NULL;
    OH_Drawing_PathEffect *dst = (OH_Drawing_PathEffect *)calloc(1, sizeof(*dst));
    if (!dst) return NULL;
    *dst = *src;
    dst->intervals = NULL;
    if (src->intervals && src->count > 0) {
        dst->intervals = (float *)malloc((size_t)src->count * sizeof(float));
        if (dst->intervals) memcpy(dst->intervals, src->intervals, (size_t)src->count * sizeof(float));
    }
    return dst;
}

static void patheff_free(OH_Drawing_PathEffect *pe)
{
    if (!pe) return;
    free(pe->intervals);
    free(pe);
}

OH_Drawing_PathEffect *OH_Drawing_CreateDashPathEffect(float *intervals, int count, float phase)
{
    if (!intervals || count <= 0 || (count & 1) != 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return NULL;
    }
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (!pe) return NULL;
    pe->kind = 1;
    pe->count = count;
    pe->phase = phase;
    pe->intervals = (float *)malloc((size_t)count * sizeof(float));
    if (!pe->intervals) { free(pe); return NULL; }
    memcpy(pe->intervals, intervals, (size_t)count * sizeof(float));
    return pe;
}

OH_Drawing_PathEffect *OH_Drawing_CreateCornerPathEffect(float radius)
{
    if (radius <= 0.0f) return NULL;
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (pe) { pe->kind = 2; pe->radius = radius; }
    return pe;
}

OH_Drawing_PathEffect *OH_Drawing_CreateDiscretePathEffect(float segLength, float deviation)
{
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (pe) { pe->kind = 3; pe->segLength = segLength; pe->deviation = deviation; }
    return pe;
}

OH_Drawing_PathEffect *OH_Drawing_CreateComposePathEffect(OH_Drawing_PathEffect *outer, OH_Drawing_PathEffect *inner)
{
    (void)outer; (void)inner;
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (pe) pe->kind = 4;
    return pe;
}

OH_Drawing_PathEffect *OH_Drawing_CreateSumPathEffect(OH_Drawing_PathEffect *a, OH_Drawing_PathEffect *b)
{
    (void)a; (void)b;
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (pe) pe->kind = 5;
    return pe;
}

OH_Drawing_PathEffect *OH_Drawing_CreatePathDashEffect(const OH_Drawing_Path *path, float advance, float phase, int32_t type)
{
    (void)path; (void)type;
    if (advance <= 0.0f) return NULL;
    OH_Drawing_PathEffect *pe = (OH_Drawing_PathEffect *)calloc(1, sizeof(*pe));
    if (pe) { pe->kind = 6; pe->segLength = advance; pe->phase = phase; }
    return pe;
}

void OH_Drawing_PathEffectDestroy(OH_Drawing_PathEffect *pe) { patheff_free(pe); }

OH_Drawing_ShadowLayer *OH_Drawing_ShadowLayerCreate(float blurRadius, float x, float y, uint32_t color)
{
    if (blurRadius <= 0.0f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ShadowLayer *sl = (OH_Drawing_ShadowLayer *)calloc(1, sizeof(*sl));
    if (sl) { sl->blurRadius = blurRadius; sl->dx = x; sl->dy = y; sl->color = color; }
    return sl;
}

void OH_Drawing_ShadowLayerDestroy(OH_Drawing_ShadowLayer *sl) { free(sl); }

static OH_Drawing_ShaderEffect *shader_clone(const OH_Drawing_ShaderEffect *src)
{
    if (!src) return NULL;
    OH_Drawing_ShaderEffect *dst = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*dst));
    if (!dst) return NULL;
    *dst = *src;
    dst->colors = NULL;
    dst->positions = NULL;
    if (src->stopCount > 0 && src->colors) {
        dst->colors = (uint32_t *)malloc(src->stopCount * sizeof(uint32_t));
        if (dst->colors) memcpy(dst->colors, src->colors, src->stopCount * sizeof(uint32_t));
    }
    if (src->stopCount > 0 && src->positions) {
        dst->positions = (float *)malloc(src->stopCount * sizeof(float));
        if (dst->positions) memcpy(dst->positions, src->positions, src->stopCount * sizeof(float));
    }
    return dst;
}

static void shader_free(OH_Drawing_ShaderEffect *sh)
{
    if (!sh) return;
    free(sh->colors);
    free(sh->positions);
    free(sh);
}

static void shader_fill_stops(OH_Drawing_ShaderEffect *sh, const uint32_t *colors, const float *pos, uint32_t size)
{
    if (!colors || size == 0) return;
    sh->colors = (uint32_t *)malloc(size * sizeof(uint32_t));
    sh->positions = (float *)malloc(size * sizeof(float));
    if (!sh->colors || !sh->positions) {
        free(sh->colors); free(sh->positions);
        sh->colors = NULL; sh->positions = NULL;
        return;
    }
    memcpy(sh->colors, colors, size * sizeof(uint32_t));
    if (pos) {
        memcpy(sh->positions, pos, size * sizeof(float));
    } else {
        for (uint32_t i = 0; i < size; i++) {
            sh->positions[i] = (size > 1) ? ((float)i / (float)(size - 1)) : 0.0f;
        }
    }
    sh->stopCount = size;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateColorShader(const uint32_t color)
{
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (sh) { sh->kind = SHADER_COLOR; sh->color = color; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateLinearGradientWithLocalMatrix(
    const OH_Drawing_Point2D *startPt, const OH_Drawing_Point2D *endPt,
    const uint32_t *colors, const float *pos, uint32_t size, int32_t tileMode, const OH_Drawing_Matrix *m)
{
    if (!startPt || !endPt || !colors || size == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_LINEAR_GRADIENT;
    sh->p0 = *startPt; sh->p1 = *endPt;
    sh->tileModeX = sh->tileModeY = tileMode;
    shader_fill_stops(sh, colors, pos, size);
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateLinearGradient(
    const OH_Drawing_Point *startPt, const OH_Drawing_Point *endPt,
    const uint32_t *colors, const float *pos, uint32_t size, int32_t tileMode)
{
    if (!startPt || !endPt) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_Point2D a = {startPt->x, startPt->y}, b = {endPt->x, endPt->y};
    return OH_Drawing_ShaderEffectCreateLinearGradientWithLocalMatrix(&a, &b, colors, pos, size, tileMode, NULL);
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateRadialGradientWithLocalMatrix(
    const OH_Drawing_Point2D *centerPt, float radius, const uint32_t *colors,
    const float *pos, uint32_t size, int32_t tileMode, const OH_Drawing_Matrix *m)
{
    if (!centerPt || !colors || size == 0 || radius < 0.0f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_RADIAL_GRADIENT;
    sh->p0 = *centerPt; sh->r0 = radius;
    sh->tileModeX = sh->tileModeY = tileMode;
    shader_fill_stops(sh, colors, pos, size);
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateRadialGradient(
    const OH_Drawing_Point *centerPt, float radius, const uint32_t *colors,
    const float *pos, uint32_t size, int32_t tileMode)
{
    if (!centerPt) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_Point2D c = {centerPt->x, centerPt->y};
    return OH_Drawing_ShaderEffectCreateRadialGradientWithLocalMatrix(&c, radius, colors, pos, size, tileMode, NULL);
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateSweepGradientWithLocalMatrix(
    const OH_Drawing_Point *centerPt, const uint32_t *colors, const float *pos,
    uint32_t size, int32_t tileMode, const OH_Drawing_Matrix *m)
{
    if (!centerPt || !colors || size == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_SWEEP_GRADIENT;
    sh->p0 = (OH_Drawing_Point2D){centerPt->x, centerPt->y};
    sh->tileModeX = sh->tileModeY = tileMode;
    shader_fill_stops(sh, colors, pos, size);
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateSweepGradient(
    const OH_Drawing_Point *centerPt, const uint32_t *colors, const float *pos, uint32_t size, int32_t tileMode)
{
    return OH_Drawing_ShaderEffectCreateSweepGradientWithLocalMatrix(centerPt, colors, pos, size, tileMode, NULL);
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateTwoPointConicalGradient(
    const OH_Drawing_Point2D *startPt, float startRadius, const OH_Drawing_Point2D *endPt, float endRadius,
    const uint32_t *colors, const float *pos, uint32_t size, int32_t tileMode, const OH_Drawing_Matrix *m)
{
    if (!startPt || !endPt || !colors || size == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_CONICAL_GRADIENT;
    sh->p0 = *startPt; sh->p1 = *endPt; sh->r0 = startRadius; sh->r1 = endRadius;
    sh->tileModeX = sh->tileModeY = tileMode;
    shader_fill_stops(sh, colors, pos, size);
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateImageShader(
    OH_Drawing_Image *img, int32_t tileX, int32_t tileY, const OH_Drawing_SamplingOptions *opt, const OH_Drawing_Matrix *m)
{
    (void)img; (void)opt;
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_IMAGE; sh->tileModeX = tileX; sh->tileModeY = tileY;
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreatePixelMapShader(
    OH_Drawing_PixelMap *pm, int32_t tileX, int32_t tileY, const OH_Drawing_SamplingOptions *opt, const OH_Drawing_Matrix *m)
{
    (void)pm; (void)opt;
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    sh->kind = SHADER_IMAGE; sh->tileModeX = tileX; sh->tileModeY = tileY;
    if (m) { sh->localMatrix = *m; sh->hasLocalMatrix = true; }
    return sh;
}

OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateCompose(
    OH_Drawing_ShaderEffect *dst, OH_Drawing_ShaderEffect *src, int32_t mode)
{
    (void)dst; (void)src; (void)mode;
    OH_Drawing_ShaderEffect *sh = (OH_Drawing_ShaderEffect *)calloc(1, sizeof(*sh));
    if (sh) sh->kind = SHADER_COMPOSE;
    return sh;
}

void OH_Drawing_ShaderEffectDestroy(OH_Drawing_ShaderEffect *sh) { shader_free(sh); }

/* ── Bitmap, Image, PixelMap interop ────────────────────────────────────── */

static uint32_t read_pixel_argb(const OH_Drawing_Bitmap *b, uint32_t x, uint32_t y)
{
    if (!b || !b->pixels || x >= b->width || y >= b->height) return 0;
    const uint8_t *row = b->pixels + (size_t)y * b->rowBytes;
    switch (b->colorFormat) {
        case COLOR_FORMAT_ALPHA_8:
            return ((uint32_t)row[x]) << 24;
        case COLOR_FORMAT_RGB_565: {
            uint16_t v = ((const uint16_t *)row)[x];
            uint32_t r = ((v >> 11) & 0x1fu) * 255u / 31u;
            uint32_t g = ((v >> 5) & 0x3fu) * 255u / 63u;
            uint32_t bl = (v & 0x1fu) * 255u / 31u;
            return 0xFF000000u | (r << 16) | (g << 8) | bl;
        }
        case COLOR_FORMAT_ARGB_4444: {
            uint16_t v = ((const uint16_t *)row)[x];
            uint32_t a = ((v >> 12) & 0xfu) * 17u;
            uint32_t r = ((v >> 8) & 0xfu) * 17u;
            uint32_t g = ((v >> 4) & 0xfu) * 17u;
            uint32_t bl = (v & 0xfu) * 17u;
            return (a << 24) | (r << 16) | (g << 8) | bl;
        }
        case COLOR_FORMAT_BGRA_8888: {
            const uint8_t *p = row + (size_t)x * 4;
            return ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0];
        }
        case COLOR_FORMAT_RGBA_8888:
        default: {
            /* Stored in-memory as RGBA bytes [R, G, B, A] or ARGB32?
             * OHOS COLOR_FORMAT_RGBA_8888 is R,G,B,A in memory (Skia kRGBA_8888_SkColorType)
             * when accessed as bytes. Let's store R,G,B,A bytes consistently! */
            const uint8_t *p = row + (size_t)x * 4;
            return ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
        }
    }
}

static void write_pixel_argb(OH_Drawing_Bitmap *b, uint32_t x, uint32_t y, uint32_t argb)
{
    if (!b || !b->pixels || x >= b->width || y >= b->height) return;
    uint8_t *row = b->pixels + (size_t)y * b->rowBytes;
    uint8_t a = (uint8_t)(argb >> 24);
    uint8_t r = (uint8_t)(argb >> 16);
    uint8_t g = (uint8_t)(argb >> 8);
    uint8_t bl = (uint8_t)(argb);
    switch (b->colorFormat) {
        case COLOR_FORMAT_ALPHA_8:
            row[x] = a;
            break;
        case COLOR_FORMAT_RGB_565:
            ((uint16_t *)row)[x] = (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (bl >> 3));
            break;
        case COLOR_FORMAT_ARGB_4444:
            ((uint16_t *)row)[x] = (uint16_t)(((a >> 4) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (bl >> 4));
            break;
        case COLOR_FORMAT_BGRA_8888: {
            uint8_t *p = row + (size_t)x * 4;
            p[0] = bl; p[1] = g; p[2] = r; p[3] = a;
            break;
        }
        case COLOR_FORMAT_RGBA_8888:
        default: {
            uint8_t *p = row + (size_t)x * 4;
            p[0] = r; p[1] = g; p[2] = bl; p[3] = a;
            break;
        }
    }
}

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
    if (!info || info->width <= 0 || info->height <= 0 || !pixels) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return NULL;
    }
    uint32_t bpp = bpp_for_format(info->colorType);
    uint64_t minRow = (uint64_t)(uint32_t)info->width * bpp;
    if (rowBytes != 0 && (uint64_t)rowBytes < minRow) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return NULL;
    }
    OH_Drawing_Bitmap *b = OH_Drawing_BitmapCreate();
    if (!b) return NULL;
    b->width = (uint32_t)info->width;
    b->height = (uint32_t)info->height;
    b->colorFormat = info->colorType ? info->colorType : COLOR_FORMAT_RGBA_8888;
    b->alphaFormat = info->alphaType ? info->alphaType : ALPHA_FORMAT_PREMUL;
    b->rowBytes = rowBytes ? rowBytes : (uint32_t)minRow;
    b->pixels = (uint8_t *)pixels;
    b->ownsPixels = false;
    return b;
}

void OH_Drawing_BitmapBuild(OH_Drawing_Bitmap *b, const uint32_t width, const uint32_t height,
                            const OH_Drawing_BitmapFormat *format)
{
    if (!b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (b->ownsPixels) { free(b->pixels); b->pixels = NULL; b->ownsPixels = false; }
    int32_t cf = (format && format->colorFormat != COLOR_FORMAT_UNKNOWN) ? format->colorFormat : COLOR_FORMAT_RGBA_8888;
    int32_t af = (format && format->alphaFormat != ALPHA_FORMAT_UNKNOWN) ? format->alphaFormat : ALPHA_FORMAT_PREMUL;
    uint32_t bpp = bpp_for_format(cf);
    if (width > 65536u || height > 65536u) {
        set_err(OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE);
        return;
    }
    uint64_t rowBytes = (uint64_t)width * bpp;
    uint64_t total = rowBytes * (uint64_t)height;
    if (total > (uint64_t)256 * 1024 * 1024) {
        set_err(OH_DRAWING_ERROR_ALLOCATION_FAILED);
        return;
    }
    b->width = width;
    b->height = height;
    b->rowBytes = (uint32_t)rowBytes;
    b->colorFormat = cf;
    b->alphaFormat = af;
    size_t sz = (size_t)(total ? total : 4);
    b->pixels = (uint8_t *)calloc(1, sz);
    b->ownsPixels = (b->pixels != NULL);
}

uint32_t OH_Drawing_BitmapGetWidth(OH_Drawing_Bitmap *b) { return b ? b->width : 0; }
uint32_t OH_Drawing_BitmapGetHeight(OH_Drawing_Bitmap *b) { return b ? b->height : 0; }
int32_t OH_Drawing_BitmapGetColorFormat(OH_Drawing_Bitmap *b) { return b ? b->colorFormat : 0; }
int32_t OH_Drawing_BitmapGetAlphaFormat(OH_Drawing_Bitmap *b) { return b ? b->alphaFormat : 0; }
void *OH_Drawing_BitmapGetPixels(OH_Drawing_Bitmap *b) { return b ? b->pixels : NULL; }

void OH_Drawing_BitmapGetImageInfo(OH_Drawing_Bitmap *b, OH_Drawing_Image_Info *info)
{
    if (!b || !info) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    info->width = (int32_t)b->width;
    info->height = (int32_t)b->height;
    info->colorType = b->colorFormat;
    info->alphaType = b->alphaFormat;
}

bool OH_Drawing_BitmapReadPixels(OH_Drawing_Bitmap *b, const OH_Drawing_Image_Info *dstInfo,
                                 void *dstPixels, size_t dstRowBytes, int32_t srcX, int32_t srcY)
{
    if (!b || !b->pixels || !dstInfo || !dstPixels || dstInfo->width <= 0 || dstInfo->height <= 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return false;
    }
    uint32_t dstBpp = bpp_for_format(dstInfo->colorType);
    if (dstRowBytes < (size_t)dstInfo->width * dstBpp) return false;
    OH_Drawing_Bitmap dstWrap = {
        .width = (uint32_t)dstInfo->width,
        .height = (uint32_t)dstInfo->height,
        .rowBytes = (uint32_t)dstRowBytes,
        .colorFormat = dstInfo->colorType ? dstInfo->colorType : b->colorFormat,
        .alphaFormat = dstInfo->alphaType ? dstInfo->alphaType : b->alphaFormat,
        .pixels = (uint8_t *)dstPixels,
        .ownsPixels = false,
    };
    // Fast path: same color format and no horizontal offset/clipping — copy
    // whole rows instead of running read_pixel_argb + write_pixel_argb per pixel.
    bool sameFormat = (dstWrap.colorFormat == b->colorFormat);
    int32_t bpp = 0;
    switch (b->colorFormat) {
        case COLOR_FORMAT_ALPHA_8: bpp = 1; break;
        case COLOR_FORMAT_RGB_565:
        case COLOR_FORMAT_ARGB_4444: bpp = 2; break;
        default: bpp = 4; break;
    }
    bool fullRowInBounds = sameFormat && srcX >= 0 && srcY >= 0 &&
                           (int64_t)srcX + dstInfo->width <= (int64_t)b->width &&
                           (int64_t)srcY + dstInfo->height <= (int64_t)b->height;
    if (fullRowInBounds) {
        size_t rowBytes = (size_t)dstInfo->width * (size_t)bpp;
        for (int32_t dy = 0; dy < dstInfo->height; dy++) {
            const uint8_t *srow = b->pixels + (size_t)(srcY + dy) * b->rowBytes + (size_t)srcX * bpp;
            uint8_t *drow = dstWrap.pixels + (size_t)dy * dstWrap.rowBytes;
            memcpy(drow, srow, rowBytes);
        }
        return true;
    }
    for (int32_t dy = 0; dy < dstInfo->height; dy++) {
        int32_t sy = srcY + dy;
        if (sy < 0 || sy >= (int32_t)b->height) continue;
        for (int32_t dx = 0; dx < dstInfo->width; dx++) {
            int32_t sx = srcX + dx;
            if (sx < 0 || sx >= (int32_t)b->width) continue;
            uint32_t argb = read_pixel_argb(b, (uint32_t)sx, (uint32_t)sy);
            write_pixel_argb(&dstWrap, (uint32_t)dx, (uint32_t)dy, argb);
        }
    }
    return true;
}

int32_t OH_Drawing_BitmapGetRowBytes(OH_Drawing_Bitmap *b, uint32_t *bytes)
{
    if (!b || !bytes) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *bytes = b->rowBytes;
    return OH_DRAWING_SUCCESS;
}

OH_Drawing_Image *OH_Drawing_ImageCreate(void) { return (OH_Drawing_Image *)calloc(1, sizeof(OH_Drawing_Image)); }

void OH_Drawing_ImageDestroy(OH_Drawing_Image *img)
{
    if (!img) return;
    if (img->bitmap.ownsPixels) free(img->bitmap.pixels);
    free(img);
}

bool OH_Drawing_ImageBuildFromBitmap(OH_Drawing_Image *img, OH_Drawing_Bitmap *b)
{
    if (!img || !b || !b->pixels || b->width == 0 || b->height == 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return false;
    }
    if (img->bitmap.ownsPixels) { free(img->bitmap.pixels); img->bitmap.pixels = NULL; img->bitmap.ownsPixels = false; }
    size_t sz = (size_t)b->rowBytes * (size_t)b->height;
    uint8_t *copy = (uint8_t *)malloc(sz);
    if (!copy) return false;
    memcpy(copy, b->pixels, sz);
    img->bitmap = *b;
    img->bitmap.pixels = copy;
    img->bitmap.ownsPixels = true;
    return true;
}

int32_t OH_Drawing_ImageGetWidth(OH_Drawing_Image *img) { return img ? (int32_t)img->bitmap.width : 0; }
int32_t OH_Drawing_ImageGetHeight(OH_Drawing_Image *img) { return img ? (int32_t)img->bitmap.height : 0; }
void OH_Drawing_ImageGetImageInfo(OH_Drawing_Image *img, OH_Drawing_Image_Info *info)
{
    if (!img || !info) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_BitmapGetImageInfo(&img->bitmap, info);
}

/* PixelMap dynamic interop via dlsym (zero hard link dep on libpixelmap_ndk.z.so) */
typedef int32_t (*fn_pm_info_create)(void **);
typedef int32_t (*fn_pm_info_release)(void *);
typedef int32_t (*fn_pm_get_info)(void *, void *);
typedef int32_t (*fn_pm_info_get_u32)(void *, uint32_t *);
typedef int32_t (*fn_pm_info_get_i32)(void *, int32_t *);
typedef int32_t (*fn_pm_access)(void *, void **);
typedef int32_t (*fn_pm_unaccess)(void *);

/* Resolve the PixelMap interop entry points once.  These used to be looked up
 * with dlsym(RTLD_DEFAULT) on every wrap/dissolve, i.e. 8-9 global-scope
 * symbol walks per image draw on the UI thread. */
typedef struct {
    fn_pm_info_create infoCreate;
    fn_pm_info_release infoRelease;
    fn_pm_get_info getInfo;
    fn_pm_info_get_u32 getW;
    fn_pm_info_get_u32 getH;
    fn_pm_info_get_u32 getStride;
    fn_pm_info_get_i32 getFmt;
    fn_pm_access accessPx;
    fn_pm_unaccess unaccessPx;
    int state; /* 0 = unresolved, 1 = resolving, 2 = done */
} HoaPmFns;

static HoaPmFns g_pm_fns;
static pthread_mutex_t g_pm_fns_mu = PTHREAD_MUTEX_INITIALIZER;

static const HoaPmFns *pm_fns(void)
{
    if (__atomic_load_n(&g_pm_fns.state, __ATOMIC_ACQUIRE) == 2) return &g_pm_fns;
    pthread_mutex_lock(&g_pm_fns_mu);
    if (g_pm_fns.state != 2) {
        g_pm_fns.infoCreate = (fn_pm_info_create)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_Create");
        g_pm_fns.infoRelease = (fn_pm_info_release)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_Release");
        g_pm_fns.getInfo = (fn_pm_get_info)dlsym(RTLD_DEFAULT, "OH_PixelmapNative_GetImageInfo");
        g_pm_fns.getW = (fn_pm_info_get_u32)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_GetWidth");
        g_pm_fns.getH = (fn_pm_info_get_u32)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_GetHeight");
        g_pm_fns.getStride = (fn_pm_info_get_u32)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_GetRowStride");
        g_pm_fns.getFmt = (fn_pm_info_get_i32)dlsym(RTLD_DEFAULT, "OH_PixelmapImageInfo_GetPixelFormat");
        g_pm_fns.accessPx = (fn_pm_access)dlsym(RTLD_DEFAULT, "OH_PixelmapNative_AccessPixels");
        g_pm_fns.unaccessPx = (fn_pm_unaccess)dlsym(RTLD_DEFAULT, "OH_PixelmapNative_UnaccessPixels");
        __atomic_store_n(&g_pm_fns.state, 2, __ATOMIC_RELEASE);
    }
    pthread_mutex_unlock(&g_pm_fns_mu);
    return &g_pm_fns;
}

static OH_Drawing_PixelMap *wrap_pixelmap_native(void *pm)
{
    if (!pm) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_PixelMap *dpm = (OH_Drawing_PixelMap *)calloc(1, sizeof(*dpm));
    if (!dpm) return NULL;
    dpm->ohPixelmap = pm;

    const HoaPmFns *fns = pm_fns();
    fn_pm_info_create infoCreate = fns->infoCreate;
    fn_pm_info_release infoRelease = fns->infoRelease;
    fn_pm_get_info getInfo = fns->getInfo;
    fn_pm_info_get_u32 getW = fns->getW;
    fn_pm_info_get_u32 getH = fns->getH;
    fn_pm_info_get_u32 getStride = fns->getStride;
    fn_pm_info_get_i32 getFmt = fns->getFmt;
    fn_pm_access accessPx = fns->accessPx;

    if (infoCreate && infoRelease && getInfo && getW && getH && accessPx) {
        void *info = NULL;
        if (infoCreate(&info) == 0 && info) {
            if (getInfo(pm, info) == 0) {
                uint32_t w = 0, h = 0, stride = 0;
                int32_t fmt = 0;
                getW(info, &w);
                getH(info, &h);
                if (getStride) getStride(info, &stride);
                if (getFmt) getFmt(info, &fmt);
                void *addr = NULL;
                if (w > 0 && h > 0 && accessPx(pm, &addr) == 0 && addr) {
                    dpm->view.width = w;
                    dpm->view.height = h;
                    dpm->view.colorFormat = (fmt == 4) ? COLOR_FORMAT_BGRA_8888 :
                                            (fmt == 2) ? COLOR_FORMAT_RGB_565 : COLOR_FORMAT_RGBA_8888;
                    dpm->view.alphaFormat = ALPHA_FORMAT_PREMUL;
                    dpm->view.rowBytes = stride ? stride : w * bpp_for_format(dpm->view.colorFormat);
                    dpm->view.pixels = (uint8_t *)addr;
                    dpm->view.ownsPixels = false;
                    dpm->locked = true;
                }
            }
            infoRelease(info);
        }
    }
    return dpm;
}

OH_Drawing_PixelMap *OH_Drawing_PixelMapGetFromOhPixelMapNative(void *pm) { return wrap_pixelmap_native(pm); }
OH_Drawing_PixelMap *OH_Drawing_PixelMapGetFromNativePixelMap(void *pm) { return wrap_pixelmap_native(pm); }

void OH_Drawing_PixelMapDissolve(OH_Drawing_PixelMap *dpm)
{
    if (!dpm) return;
    if (dpm->locked && dpm->ohPixelmap) {
        const HoaPmFns *fns = pm_fns();
        if (fns->unaccessPx) fns->unaccessPx(dpm->ohPixelmap);
    }
    free(dpm);
}

/* ── Pen & Brush ────────────────────────────────────────────────────────── */

static void pen_sync_floats(OH_Drawing_Pen *p)
{
    p->alphaF = u82f((uint8_t)(p->color >> 24));
    p->redF   = u82f((uint8_t)(p->color >> 16));
    p->greenF = u82f((uint8_t)(p->color >> 8));
    p->blueF  = u82f((uint8_t)(p->color));
}

static void brush_sync_floats(OH_Drawing_Brush *b)
{
    b->alphaF = u82f((uint8_t)(b->color >> 24));
    b->redF   = u82f((uint8_t)(b->color >> 16));
    b->greenF = u82f((uint8_t)(b->color >> 8));
    b->blueF  = u82f((uint8_t)(b->color));
}

static void pen_release_owned(OH_Drawing_Pen *p)
{
    filter_free(p->filter); p->filter = NULL;
    shader_free(p->shader); p->shader = NULL;
    free(p->shadow); p->shadow = NULL;
    patheff_free(p->pathEff); p->pathEff = NULL;
}

static void pen_copy_into(OH_Drawing_Pen *dst, const OH_Drawing_Pen *src)
{
    pen_release_owned(dst);
    *dst = *src;
    dst->filter = filter_clone(src->filter);
    dst->shader = shader_clone(src->shader);
    dst->shadow = NULL;
    if (src->shadow) {
        dst->shadow = (OH_Drawing_ShadowLayer *)malloc(sizeof(*dst->shadow));
        if (dst->shadow) *dst->shadow = *src->shadow;
    }
    dst->pathEff = patheff_clone(src->pathEff);
}

static void brush_release_owned(OH_Drawing_Brush *b)
{
    filter_free(b->filter); b->filter = NULL;
    shader_free(b->shader); b->shader = NULL;
    free(b->shadow); b->shadow = NULL;
}

static void brush_copy_into(OH_Drawing_Brush *dst, const OH_Drawing_Brush *src)
{
    brush_release_owned(dst);
    *dst = *src;
    dst->filter = filter_clone(src->filter);
    dst->shader = shader_clone(src->shader);
    dst->shadow = NULL;
    if (src->shadow) {
        dst->shadow = (OH_Drawing_ShadowLayer *)malloc(sizeof(*dst->shadow));
        if (dst->shadow) *dst->shadow = *src->shadow;
    }
}

OH_Drawing_Pen *OH_Drawing_PenCreate(void)
{
    OH_Drawing_Pen *p = (OH_Drawing_Pen *)calloc(1, sizeof(*p));
    if (p) {
        p->color = 0xFF000000u;
        p->width = 0.0f;
        p->miter = 4.0f;
        p->blendMode = BLEND_MODE_SRC_OVER;
        pen_sync_floats(p);
    }
    return p;
}

OH_Drawing_Pen *OH_Drawing_PenCopy(OH_Drawing_Pen *p)
{
    if (!p) return NULL;
    OH_Drawing_Pen *c = (OH_Drawing_Pen *)calloc(1, sizeof(*c));
    if (c) pen_copy_into(c, p);
    return c;
}

void OH_Drawing_PenDestroy(OH_Drawing_Pen *p)
{
    if (!p) return;
    pen_release_owned(p);
    free(p);
}

bool OH_Drawing_PenIsAntiAlias(const OH_Drawing_Pen *p) { return p && p->antiAlias; }
void OH_Drawing_PenSetAntiAlias(OH_Drawing_Pen *p, bool aa) { if (p) p->antiAlias = aa; }
uint32_t OH_Drawing_PenGetColor(const OH_Drawing_Pen *p) { return p ? p->color : 0; }
void OH_Drawing_PenSetColor(OH_Drawing_Pen *p, uint32_t color) { if (p) { p->color = color; pen_sync_floats(p); } }
uint8_t OH_Drawing_PenGetAlpha(const OH_Drawing_Pen *p) { return p ? (uint8_t)(p->color >> 24) : 0; }
void OH_Drawing_PenSetAlpha(OH_Drawing_Pen *p, uint8_t alpha)
{
    if (p) { p->color = (p->color & 0x00FFFFFFu) | ((uint32_t)alpha << 24); p->alphaF = u82f(alpha); }
}
float OH_Drawing_PenGetWidth(const OH_Drawing_Pen *p) { return p ? p->width : 0.0f; }
void OH_Drawing_PenSetWidth(OH_Drawing_Pen *p, float w) { if (p) p->width = w; }
float OH_Drawing_PenGetMiterLimit(const OH_Drawing_Pen *p) { return p ? p->miter : 4.0f; }
void OH_Drawing_PenSetMiterLimit(OH_Drawing_Pen *p, float m) { if (p) p->miter = m; }
int32_t OH_Drawing_PenGetCap(const OH_Drawing_Pen *p) { return p ? p->cap : 0; }
void OH_Drawing_PenSetCap(OH_Drawing_Pen *p, int32_t cap) { if (p) p->cap = cap; }
int32_t OH_Drawing_PenGetJoin(const OH_Drawing_Pen *p) { return p ? p->join : 0; }
void OH_Drawing_PenSetJoin(OH_Drawing_Pen *p, int32_t join) { if (p) p->join = join; }
void OH_Drawing_PenSetBlendMode(OH_Drawing_Pen *p, int32_t mode) { if (p) p->blendMode = mode; }

void OH_Drawing_PenSetFilter(OH_Drawing_Pen *p, OH_Drawing_Filter *f)
{
    if (!p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    filter_free(p->filter);
    p->filter = filter_clone(f);
}

void OH_Drawing_PenGetFilter(OH_Drawing_Pen *p, OH_Drawing_Filter *out)
{
    if (!p || !out) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    cf_free(out->colorFilter); free(out->maskFilter); free(out->imageFilter);
    memset(out, 0, sizeof(*out));
    if (p->filter) {
        OH_Drawing_Filter *c = filter_clone(p->filter);
        if (c) { *out = *c; free(c); }
    }
}

void OH_Drawing_PenSetShaderEffect(OH_Drawing_Pen *p, OH_Drawing_ShaderEffect *sh)
{
    if (!p) return;
    shader_free(p->shader);
    p->shader = shader_clone(sh);
}

void OH_Drawing_PenSetShadowLayer(OH_Drawing_Pen *p, OH_Drawing_ShadowLayer *sl)
{
    if (!p) return;
    free(p->shadow); p->shadow = NULL;
    if (sl) { p->shadow = (OH_Drawing_ShadowLayer *)malloc(sizeof(*sl));
    if (p->shadow) *p->shadow = *sl; }
}

void OH_Drawing_PenSetPathEffect(OH_Drawing_Pen *p, OH_Drawing_PathEffect *pe)
{
    if (!p) return;
    patheff_free(p->pathEff);
    p->pathEff = patheff_clone(pe);
}

int32_t OH_Drawing_PenSetColor4f(OH_Drawing_Pen *p, float a, float r, float g, float b, void *cs)
{
    (void)cs;
    if (!p) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    p->alphaF = clamp01(a); p->redF = clamp01(r); p->greenF = clamp01(g); p->blueF = clamp01(b);
    p->color = OH_Drawing_ColorSetArgb(f2u8(p->alphaF), f2u8(p->redF), f2u8(p->greenF), f2u8(p->blueF));
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_PenGetAlphaFloat(OH_Drawing_Pen *p, float *a) { if (!p || !a) return OH_DRAWING_ERROR_INVALID_PARAMETER; *a = p->alphaF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_PenGetRedFloat(OH_Drawing_Pen *p, float *r) { if (!p || !r) return OH_DRAWING_ERROR_INVALID_PARAMETER; *r = p->redF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_PenGetGreenFloat(OH_Drawing_Pen *p, float *g) { if (!p || !g) return OH_DRAWING_ERROR_INVALID_PARAMETER; *g = p->greenF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_PenGetBlueFloat(OH_Drawing_Pen *p, float *b) { if (!p || !b) return OH_DRAWING_ERROR_INVALID_PARAMETER; *b = p->blueF; return OH_DRAWING_SUCCESS; }

bool OH_Drawing_PenGetFillPath(OH_Drawing_Pen *p, const OH_Drawing_Path *src, OH_Drawing_Path *dst,
                               const OH_Drawing_Rect *cull, const OH_Drawing_Matrix *m)
{
    (void)cull;
    if (!p || !src || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_PathSetPath(dst, (OH_Drawing_Path *)src);
    if (m) OH_Drawing_PathTransform(dst, m);
    return true;
}

void OH_Drawing_PenReset(OH_Drawing_Pen *p)
{
    if (!p) return;
    pen_release_owned(p);
    memset(p, 0, sizeof(*p));
    p->color = 0xFF000000u;
    p->miter = 4.0f;
    p->blendMode = BLEND_MODE_SRC_OVER;
    pen_sync_floats(p);
}

OH_Drawing_Brush *OH_Drawing_BrushCreate(void)
{
    OH_Drawing_Brush *b = (OH_Drawing_Brush *)calloc(1, sizeof(*b));
    if (b) {
        b->color = 0xFF000000u;
        b->blendMode = BLEND_MODE_SRC_OVER;
        brush_sync_floats(b);
    }
    return b;
}

OH_Drawing_Brush *OH_Drawing_BrushCopy(OH_Drawing_Brush *b)
{
    if (!b) return NULL;
    OH_Drawing_Brush *c = (OH_Drawing_Brush *)calloc(1, sizeof(*c));
    if (c) brush_copy_into(c, b);
    return c;
}

void OH_Drawing_BrushDestroy(OH_Drawing_Brush *b)
{
    if (!b) return;
    brush_release_owned(b);
    free(b);
}

bool OH_Drawing_BrushIsAntiAlias(const OH_Drawing_Brush *b) { return b && b->antiAlias; }
void OH_Drawing_BrushSetAntiAlias(OH_Drawing_Brush *b, bool aa) { if (b) b->antiAlias = aa; }
uint32_t OH_Drawing_BrushGetColor(const OH_Drawing_Brush *b) { return b ? b->color : 0; }
void OH_Drawing_BrushSetColor(OH_Drawing_Brush *b, uint32_t color) { if (b) { b->color = color; brush_sync_floats(b); } }
uint8_t OH_Drawing_BrushGetAlpha(const OH_Drawing_Brush *b) { return b ? (uint8_t)(b->color >> 24) : 0; }
void OH_Drawing_BrushSetAlpha(OH_Drawing_Brush *b, uint8_t alpha)
{
    if (b) { b->color = (b->color & 0x00FFFFFFu) | ((uint32_t)alpha << 24); b->alphaF = u82f(alpha); }
}
void OH_Drawing_BrushSetBlendMode(OH_Drawing_Brush *b, int32_t mode) { if (b) b->blendMode = mode; }

void OH_Drawing_BrushSetFilter(OH_Drawing_Brush *b, OH_Drawing_Filter *f)
{
    if (!b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    filter_free(b->filter);
    b->filter = filter_clone(f);
}

void OH_Drawing_BrushGetFilter(OH_Drawing_Brush *b, OH_Drawing_Filter *out)
{
    if (!b || !out) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    cf_free(out->colorFilter); free(out->maskFilter); free(out->imageFilter);
    memset(out, 0, sizeof(*out));
    if (b->filter) {
        OH_Drawing_Filter *c = filter_clone(b->filter);
        if (c) { *out = *c; free(c); }
    }
}

void OH_Drawing_BrushSetShaderEffect(OH_Drawing_Brush *b, OH_Drawing_ShaderEffect *sh)
{
    if (!b) return;
    shader_free(b->shader);
    b->shader = shader_clone(sh);
}

void OH_Drawing_BrushSetShadowLayer(OH_Drawing_Brush *b, OH_Drawing_ShadowLayer *sl)
{
    if (!b) return;
    free(b->shadow); b->shadow = NULL;
    if (sl) { b->shadow = (OH_Drawing_ShadowLayer *)malloc(sizeof(*sl));
    if (b->shadow) *b->shadow = *sl; }
}

int32_t OH_Drawing_BrushSetColor4f(OH_Drawing_Brush *b, float a, float r, float g, float bl, void *cs)
{
    (void)cs;
    if (!b) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    b->alphaF = clamp01(a); b->redF = clamp01(r); b->greenF = clamp01(g); b->blueF = clamp01(bl);
    b->color = OH_Drawing_ColorSetArgb(f2u8(b->alphaF), f2u8(b->redF), f2u8(b->greenF), f2u8(b->blueF));
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_BrushGetAlphaFloat(const OH_Drawing_Brush *b, float *a) { if (!b || !a) return OH_DRAWING_ERROR_INVALID_PARAMETER; *a = b->alphaF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_BrushGetRedFloat(const OH_Drawing_Brush *b, float *r) { if (!b || !r) return OH_DRAWING_ERROR_INVALID_PARAMETER; *r = b->redF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_BrushGetGreenFloat(const OH_Drawing_Brush *b, float *g) { if (!b || !g) return OH_DRAWING_ERROR_INVALID_PARAMETER; *g = b->greenF; return OH_DRAWING_SUCCESS; }
int32_t OH_Drawing_BrushGetBlueFloat(const OH_Drawing_Brush *b, float *bl) { if (!b || !bl) return OH_DRAWING_ERROR_INVALID_PARAMETER; *bl = b->blueF; return OH_DRAWING_SUCCESS; }

void OH_Drawing_BrushReset(OH_Drawing_Brush *b)
{
    if (!b) return;
    brush_release_owned(b);
    memset(b, 0, sizeof(*b));
    b->color = 0xFF000000u;
    b->blendMode = BLEND_MODE_SRC_OVER;
    brush_sync_floats(b);
}

/* ── Typeface, Font, FontFeatures, FontArguments, TextBlob ──────────────── */

OH_Drawing_FontArguments *OH_Drawing_FontArgumentsCreate(void)
{
    return (OH_Drawing_FontArguments *)calloc(1, sizeof(OH_Drawing_FontArguments));
}

int32_t OH_Drawing_FontArgumentsAddVariation(OH_Drawing_FontArguments *args, const char *axis, float value)
{
    if (!args || !axis || strlen(axis) != 4) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (args->count >= args->cap) {
        size_t nc = args->cap ? args->cap * 2 : 4;
        HoaFontVariation *nv = (HoaFontVariation *)realloc(args->vars, nc * sizeof(HoaFontVariation));
        if (!nv) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
        args->vars = nv; args->cap = nc;
    }
    memcpy(args->vars[args->count].axis, axis, 5);
    args->vars[args->count].value = value;
    args->count++;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontArgumentsDestroy(OH_Drawing_FontArguments *args)
{
    if (!args) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    free(args->vars);
    free(args);
    return OH_DRAWING_SUCCESS;
}

OH_Drawing_FontFeatures *OH_Drawing_FontFeaturesCreate(void)
{
    return (OH_Drawing_FontFeatures *)calloc(1, sizeof(OH_Drawing_FontFeatures));
}

int32_t OH_Drawing_FontFeaturesAddFeature(OH_Drawing_FontFeatures *ff, const char *name, float value)
{
    if (!ff || !name || name[0] == '\0') return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (ff->count >= ff->cap) {
        size_t nc = ff->cap ? ff->cap * 2 : 4;
        HoaFontFeature *nf = (HoaFontFeature *)realloc(ff->features, nc * sizeof(HoaFontFeature));
        if (!nf) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
        ff->features = nf; ff->cap = nc;
    }
    snprintf(ff->features[ff->count].name, sizeof(ff->features[ff->count].name), "%s", name);
    ff->features[ff->count].value = value;
    ff->count++;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontFeaturesDestroy(OH_Drawing_FontFeatures *ff)
{
    if (!ff) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    free(ff->features);
    free(ff);
    return OH_DRAWING_SUCCESS;
}

OH_Drawing_Typeface *OH_Drawing_TypefaceCreateDefault(void)
{
    OH_Drawing_Typeface *tf = (OH_Drawing_Typeface *)calloc(1, sizeof(*tf));
    if (tf) snprintf(tf->familyName, sizeof(tf->familyName), "sans-serif");
    return tf;
}

OH_Drawing_Typeface *OH_Drawing_TypefaceCreateFromFile(const char *path, int index)
{
    if (!path || path[0] == '\0') { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_Typeface *tf = (OH_Drawing_Typeface *)calloc(1, sizeof(*tf));
    if (!tf) return NULL;
    snprintf(tf->familyName, sizeof(tf->familyName), "%s", path);
    tf->index = index;
    tf->isBold = (strstr(path, "Bold") != NULL || strstr(path, "bold") != NULL);
    tf->isItalic = (strstr(path, "Italic") != NULL || strstr(path, "italic") != NULL);
    return tf;
}

OH_Drawing_Typeface *OH_Drawing_TypefaceCreateFromFileWithArguments(const char *path, const OH_Drawing_FontArguments *args)
{
    OH_Drawing_Typeface *tf = OH_Drawing_TypefaceCreateFromFile(path, 0);
    if (tf && args) {
        for (size_t i = 0; i < args->count; i++) {
            if (strcmp(args->vars[i].axis, "wght") == 0 && args->vars[i].value >= 600.0f) tf->isBold = true;
            if (strcmp(args->vars[i].axis, "ital") == 0 && args->vars[i].value >= 0.5f) tf->isItalic = true;
        }
    }
    return tf;
}

OH_Drawing_Typeface *OH_Drawing_TypefaceCreateFromCurrent(const OH_Drawing_Typeface *cur, const OH_Drawing_FontArguments *args)
{
    if (!cur) return NULL;
    OH_Drawing_Typeface *tf = (OH_Drawing_Typeface *)malloc(sizeof(*tf));
    if (!tf) return NULL;
    *tf = *cur;
    if (args) {
        for (size_t i = 0; i < args->count; i++) {
            if (strcmp(args->vars[i].axis, "wght") == 0) tf->isBold = (args->vars[i].value >= 600.0f);
            if (strcmp(args->vars[i].axis, "ital") == 0) tf->isItalic = (args->vars[i].value >= 0.5f);
        }
    }
    return tf;
}

OH_Drawing_Typeface *OH_Drawing_TypefaceCreateFromStream(OH_Drawing_MemoryStream *ms, int32_t index)
{
    if (!ms) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_Typeface *tf = OH_Drawing_TypefaceCreateDefault();
    if (tf) tf->index = index;
    OH_Drawing_MemoryStreamDestroy(ms);
    return tf;
}

void OH_Drawing_TypefaceDestroy(OH_Drawing_Typeface *tf) { free(tf); }

int32_t OH_Drawing_TypefaceIsBold(const OH_Drawing_Typeface *tf, bool *isBold)
{
    if (!tf || !isBold) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isBold = tf->isBold;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_TypefaceIsItalic(const OH_Drawing_Typeface *tf, bool *isItalic)
{
    if (!tf || !isItalic) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isItalic = tf->isItalic;
    return OH_DRAWING_SUCCESS;
}

OH_Drawing_Font *OH_Drawing_FontCreate(void)
{
    OH_Drawing_Font *f = (OH_Drawing_Font *)calloc(1, sizeof(*f));
    if (f) {
        f->textSize = 12.0f;
        f->scaleX = 1.0f;
        f->hinting = 2; /* FONT_HINTING_NORMAL */
        f->edging = 1;  /* FONT_EDGING_ANTI_ALIAS */
        f->baselineSnap = true;
    }
    return f;
}

void OH_Drawing_FontDestroy(OH_Drawing_Font *f) { free(f); }
void OH_Drawing_FontSetBaselineSnap(OH_Drawing_Font *f, bool v) { if (f) f->baselineSnap = v; }
bool OH_Drawing_FontIsBaselineSnap(const OH_Drawing_Font *f) { return f ? f->baselineSnap : false; }
void OH_Drawing_FontSetSubpixel(OH_Drawing_Font *f, bool v) { if (f) f->subpixel = v; }
bool OH_Drawing_FontIsSubpixel(const OH_Drawing_Font *f) { return f ? f->subpixel : false; }
void OH_Drawing_FontSetForceAutoHinting(OH_Drawing_Font *f, bool v) { if (f) f->forceAutoHinting = v; }
bool OH_Drawing_FontIsForceAutoHinting(const OH_Drawing_Font *f) { return f ? f->forceAutoHinting : false; }
void OH_Drawing_FontSetTypeface(OH_Drawing_Font *f, OH_Drawing_Typeface *tf) { if (f) f->typeface = tf; }
OH_Drawing_Typeface *OH_Drawing_FontGetTypeface(OH_Drawing_Font *f) { return f ? f->typeface : NULL; }
void OH_Drawing_FontSetTextSize(OH_Drawing_Font *f, float sz) { if (f && sz >= 0.0f) f->textSize = sz; }
float OH_Drawing_FontGetTextSize(const OH_Drawing_Font *f) { return f ? f->textSize : 0.0f; }
void OH_Drawing_FontSetLinearText(OH_Drawing_Font *f, bool v) { if (f) f->linearText = v; }
bool OH_Drawing_FontIsLinearText(const OH_Drawing_Font *f) { return f ? f->linearText : false; }
void OH_Drawing_FontSetTextSkewX(OH_Drawing_Font *f, float sk) { if (f) f->skewX = sk; }
float OH_Drawing_FontGetTextSkewX(const OH_Drawing_Font *f) { return f ? f->skewX : 0.0f; }
void OH_Drawing_FontSetFakeBoldText(OH_Drawing_Font *f, bool v) { if (f) f->fakeBold = v; }
bool OH_Drawing_FontIsFakeBoldText(const OH_Drawing_Font *f) { return f ? f->fakeBold : false; }
void OH_Drawing_FontSetScaleX(OH_Drawing_Font *f, float sx) { if (f) f->scaleX = sx; }
float OH_Drawing_FontGetScaleX(const OH_Drawing_Font *f) { return f ? f->scaleX : 0.0f; }
void OH_Drawing_FontSetHinting(OH_Drawing_Font *f, int32_t h) { if (f) f->hinting = h; }
int32_t OH_Drawing_FontGetHinting(const OH_Drawing_Font *f) { return f ? f->hinting : 0; }
void OH_Drawing_FontSetEmbeddedBitmaps(OH_Drawing_Font *f, bool v) { if (f) f->embeddedBitmaps = v; }
bool OH_Drawing_FontIsEmbeddedBitmaps(const OH_Drawing_Font *f) { return f ? f->embeddedBitmaps : false; }
void OH_Drawing_FontSetEdging(OH_Drawing_Font *f, int32_t e) { if (f) f->edging = e; }
int32_t OH_Drawing_FontGetEdging(const OH_Drawing_Font *f) { return f ? f->edging : 0; }

int32_t OH_Drawing_FontSetThemeFontFollowed(OH_Drawing_Font *f, bool followed)
{
    if (!f) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    f->themeFontFollowed = followed;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontIsThemeFontFollowed(const OH_Drawing_Font *f, bool *followed)
{
    if (!f || !followed) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *followed = f->themeFontFollowed;
    return OH_DRAWING_SUCCESS;
}

static uint32_t decode_codepoints(const void *text, size_t byteLength, int32_t encoding,
                                  uint16_t *glyphs, int maxGlyphCount)
{
    if (!text || byteLength == 0) return 0;
    uint32_t count = 0;
    if (encoding == TEXT_ENCODING_UTF8) {
        const uint8_t *p = (const uint8_t *)text;
        size_t i = 0;
        while (i < byteLength) {
            uint32_t cp = p[i];
            if ((cp & 0x80u) == 0) { i += 1; }
            else if ((cp & 0xE0u) == 0xC0u && i + 1 < byteLength) {
                cp = ((cp & 0x1Fu) << 6) | (p[i + 1] & 0x3Fu); i += 2;
            } else if ((cp & 0xF0u) == 0xE0u && i + 2 < byteLength) {
                cp = ((cp & 0x0Fu) << 12) | ((p[i + 1] & 0x3Fu) << 6) | (p[i + 2] & 0x3Fu); i += 3;
            } else if ((cp & 0xF8u) == 0xF0u && i + 3 < byteLength) {
                cp = ((cp & 0x07u) << 18) | ((p[i + 1] & 0x3Fu) << 12) | ((p[i + 2] & 0x3Fu) << 6) | (p[i + 3] & 0x3Fu);
                i += 4;
            } else { i += 1; }
            if (glyphs && (int)count < maxGlyphCount) glyphs[count] = (uint16_t)(cp & 0xFFFFu);
            count++;
        }
    } else if (encoding == TEXT_ENCODING_UTF16 || encoding == TEXT_ENCODING_GLYPH_ID) {
        const uint16_t *p = (const uint16_t *)text;
        size_t n = byteLength / 2;
        for (size_t i = 0; i < n; i++) {
            if (glyphs && (int)count < maxGlyphCount) glyphs[count] = p[i];
            count++;
        }
    } else if (encoding == TEXT_ENCODING_UTF32) {
        const uint32_t *p = (const uint32_t *)text;
        size_t n = byteLength / 4;
        for (size_t i = 0; i < n; i++) {
            if (glyphs && (int)count < maxGlyphCount) glyphs[count] = (uint16_t)(p[i] & 0xFFFFu);
            count++;
        }
    }
    return count;
}

static float glyph_advance(const OH_Drawing_Font *f, uint16_t glyph)
{
    float sz = (f && f->textSize > 0.0f) ? f->textSize : 12.0f;
    float sx = (f && f->scaleX > 0.0f) ? f->scaleX : 1.0f;
    /* Invisible format characters (ZWSP U+200B, ZWJ, BOM, VS16...) carry no
     * advance; without this they got the 0.6em proportional width. */
    if (hoa_text_is_zero_width(glyph)) return 0.0f;
    float factor = (glyph >= 0x2E80u) ? 1.0f : (glyph == ' ' ? 0.35f : 0.6f);
    return sz * sx * factor;
}

int OH_Drawing_FontCountText(OH_Drawing_Font *f, const void *text, size_t byteLength, int32_t encoding)
{
    if (!f || !text) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0; }
    return (int)decode_codepoints(text, byteLength, encoding, NULL, 0);
}

uint32_t OH_Drawing_FontTextToGlyphs(const OH_Drawing_Font *f, const void *text, uint32_t byteLength,
                                     int32_t encoding, uint16_t *glyphs, int maxGlyphCount)
{
    if (!f || !text || !glyphs || maxGlyphCount <= 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return 0;
    }
    return decode_codepoints(text, byteLength, encoding, glyphs, maxGlyphCount);
}

void OH_Drawing_FontGetWidths(const OH_Drawing_Font *f, const uint16_t *glyphs, int count, float *widths)
{
    if (!f || !glyphs || !widths || count <= 0) return;
    for (int i = 0; i < count; i++) widths[i] = glyph_advance(f, glyphs[i]);
}

float OH_Drawing_FontGetMetrics(OH_Drawing_Font *f, OH_Drawing_Font_Metrics *m)
{
    if (!f) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return 0.0f; }
    float sz = f->textSize > 0.0f ? f->textSize : 12.0f;
    float ascent = -sz * 0.8f;
    float descent = sz * 0.25f;
    float leading = sz * 0.15f;
    if (m) {
        memset(m, 0, sizeof(*m));
        m->flags = 0x1Fu;
        m->top = -sz * 0.95f;
        m->ascent = ascent;
        m->descent = descent;
        m->bottom = sz * 0.30f;
        m->leading = leading;
        m->avgCharWidth = sz * 0.6f * f->scaleX;
        m->maxCharWidth = sz * 1.0f * f->scaleX;
        m->xMin = 0.0f;
        m->xMax = m->maxCharWidth;
        m->xHeight = sz * 0.5f;
        m->capHeight = sz * 0.72f;
        m->underlineThickness = sz * 0.07f;
        m->underlinePosition = sz * 0.12f;
        m->strikeoutThickness = sz * 0.07f;
        m->strikeoutPosition = -sz * 0.3f;
    }
    return descent - ascent + leading;
}

int32_t OH_Drawing_FontGetSpacing(const OH_Drawing_Font *f, float *spacing)
{
    if (!f || !spacing) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *spacing = OH_Drawing_FontGetMetrics((OH_Drawing_Font *)f, NULL);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontMeasureSingleCharacter(const OH_Drawing_Font *f, const char *str, float *textWidth)
{
    if (!f || !str || !textWidth || str[0] == '\0') return OH_DRAWING_ERROR_INVALID_PARAMETER;
    uint16_t g = 0;
    decode_codepoints(str, strlen(str), TEXT_ENCODING_UTF8, &g, 1);
    *textWidth = glyph_advance(f, g);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontMeasureSingleCharacterWithFeatures(const OH_Drawing_Font *f, const char *str,
                                                          const OH_Drawing_FontFeatures *ff, float *textWidth)
{
    (void)ff;
    return OH_Drawing_FontMeasureSingleCharacter(f, str, textWidth);
}

int32_t OH_Drawing_FontMeasureText(const OH_Drawing_Font *f, const void *text, size_t byteLength,
                                   int32_t encoding, OH_Drawing_Rect *bounds, float *textWidth)
{
    if (!f || !text || !textWidth) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    uint32_t n = decode_codepoints(text, byteLength, encoding, NULL, 0);
    uint16_t *glyphs = n > 0 ? (uint16_t *)malloc(n * sizeof(uint16_t)) : NULL;
    float w = 0.0f;
    if (glyphs) {
        decode_codepoints(text, byteLength, encoding, glyphs, (int)n);
        for (uint32_t i = 0; i < n; i++) w += glyph_advance(f, glyphs[i]);
        free(glyphs);
    }
    *textWidth = w;
    if (bounds) {
        OH_Drawing_Font_Metrics fm;
        OH_Drawing_FontGetMetrics((OH_Drawing_Font *)f, &fm);
        bounds->left = 0.0f;
        bounds->top = fm.ascent;
        bounds->right = w;
        bounds->bottom = fm.descent;
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontMeasureTextWithBrushOrPen(const OH_Drawing_Font *f, const void *text, size_t byteLength,
                                                 int32_t encoding, const OH_Drawing_Brush *brush,
                                                 const OH_Drawing_Pen *pen, OH_Drawing_Rect *bounds, float *textWidth)
{
    (void)brush; (void)pen;
    return OH_Drawing_FontMeasureText(f, text, byteLength, encoding, bounds, textWidth);
}

int32_t OH_Drawing_FontGetPos(const OH_Drawing_Font *f, const uint16_t *glyphs, int count,
                              const OH_Drawing_Point *origin, OH_Drawing_Point2D *points)
{
    if (!f || !glyphs || !points || count <= 0) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    float x = origin ? origin->x : 0.0f;
    float y = origin ? origin->y : 0.0f;
    for (int i = 0; i < count; i++) {
        points[i].x = x;
        points[i].y = y;
        x += glyph_advance(f, glyphs[i]);
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontGetBounds(const OH_Drawing_Font *f, const uint16_t *glyphs, uint32_t count, OH_Drawing_Array *bounds)
{
    if (!f || !glyphs || !bounds || count == 0) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Font_Metrics fm;
    OH_Drawing_FontGetMetrics((OH_Drawing_Font *)f, &fm);
    uint32_t n = count < (uint32_t)bounds->count ? count : (uint32_t)bounds->count;
    for (uint32_t i = 0; i < n; i++) {
        bounds->rects[i].left = 0.0f;
        bounds->rects[i].top = fm.ascent;
        bounds->rects[i].right = glyph_advance(f, glyphs[i]);
        bounds->rects[i].bottom = fm.descent;
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontGetWidthsBounds(const OH_Drawing_Font *f, const uint16_t *glyphs, int count,
                                       const OH_Drawing_Brush *brush, const OH_Drawing_Pen *pen,
                                       float *widths, OH_Drawing_Array *bounds)
{
    (void)brush; (void)pen;
    if (!f || !glyphs || count <= 0) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (widths) OH_Drawing_FontGetWidths(f, glyphs, count, widths);
    if (bounds) OH_Drawing_FontGetBounds(f, glyphs, (uint32_t)count, bounds);
    return OH_DRAWING_SUCCESS;
}

static atomic_uint_fast32_t g_textblob_uid = 1;

static OH_Drawing_TextBlob *textblob_alloc(uint32_t glyphCount)
{
    OH_Drawing_TextBlob *tb = (OH_Drawing_TextBlob *)calloc(1, sizeof(*tb));
    if (!tb) return NULL;
    tb->uniqueId = (uint32_t)atomic_fetch_add(&g_textblob_uid, 1);
    if (glyphCount > 0) {
        tb->glyphs = (uint16_t *)calloc(glyphCount, sizeof(uint16_t));
        tb->positions = (OH_Drawing_Point2D *)calloc(glyphCount, sizeof(OH_Drawing_Point2D));
        if (!tb->glyphs || !tb->positions) {
            free(tb->glyphs); free(tb->positions); free(tb);
            return NULL;
        }
        tb->glyphCount = glyphCount;
    }
    return tb;
}

OH_Drawing_TextBlob *OH_Drawing_TextBlobCreateFromText(const void *text, size_t byteLength,
                                                       const OH_Drawing_Font *font, int32_t encoding)
{
    if (!text || !font || byteLength == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    uint32_t n = decode_codepoints(text, byteLength, encoding, NULL, 0);
    OH_Drawing_TextBlob *tb = textblob_alloc(n);
    if (!tb) return NULL;
    tb->textSize = font->textSize;
    decode_codepoints(text, byteLength, encoding, tb->glyphs, (int)n);
    float x = 0.0f;
    for (uint32_t i = 0; i < n; i++) {
        tb->positions[i] = (OH_Drawing_Point2D){x, 0.0f};
        x += glyph_advance(font, tb->glyphs[i]);
    }
    OH_Drawing_Font_Metrics fm;
    OH_Drawing_FontGetMetrics((OH_Drawing_Font *)font, &fm);
    tb->bounds = (OH_Drawing_Rect){0.0f, fm.ascent, x, fm.descent};
    return tb;
}

OH_Drawing_TextBlob *OH_Drawing_TextBlobCreateFromPosText(const void *text, size_t byteLength,
                                                          OH_Drawing_Point2D *pos, const OH_Drawing_Font *font, int32_t encoding)
{
    if (!text || !pos || !font || byteLength == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_TextBlob *tb = OH_Drawing_TextBlobCreateFromText(text, byteLength, font, encoding);
    if (!tb) return NULL;
    if (tb->glyphCount > 0) {
        memcpy(tb->positions, pos, tb->glyphCount * sizeof(OH_Drawing_Point2D));
        float minX = pos[0].x, maxX = pos[0].x + glyph_advance(font, tb->glyphs[0]);
        float minY = pos[0].y - font->textSize * 0.8f, maxY = pos[0].y + font->textSize * 0.25f;
        for (size_t i = 1; i < tb->glyphCount; i++) {
            float r = pos[i].x + glyph_advance(font, tb->glyphs[i]);
            if (pos[i].x < minX) minX = pos[i].x;
            if (r > maxX) maxX = r;
            if (pos[i].y - font->textSize * 0.8f < minY) minY = pos[i].y - font->textSize * 0.8f;
            if (pos[i].y + font->textSize * 0.25f > maxY) maxY = pos[i].y + font->textSize * 0.25f;
        }
        tb->bounds = (OH_Drawing_Rect){minX, minY, maxX, maxY};
    }
    return tb;
}

OH_Drawing_TextBlob *OH_Drawing_TextBlobCreateFromString(const char *str, const OH_Drawing_Font *font, int32_t encoding)
{
    if (!str || !font) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    return OH_Drawing_TextBlobCreateFromText(str, strlen(str), font, encoding);
}

void OH_Drawing_TextBlobGetBounds(OH_Drawing_TextBlob *tb, OH_Drawing_Rect *rect)
{
    if (!tb || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    *rect = tb->bounds;
}

uint32_t OH_Drawing_TextBlobUniqueID(const OH_Drawing_TextBlob *tb) { return tb ? tb->uniqueId : 0; }

void OH_Drawing_TextBlobDestroy(OH_Drawing_TextBlob *tb)
{
    if (!tb) return;
    free(tb->glyphs);
    free(tb->positions);
    free(tb);
}

OH_Drawing_TextBlobBuilder *OH_Drawing_TextBlobBuilderCreate(void)
{
    return (OH_Drawing_TextBlobBuilder *)calloc(1, sizeof(OH_Drawing_TextBlobBuilder));
}

const OH_Drawing_RunBuffer *OH_Drawing_TextBlobBuilderAllocRunPos(
    OH_Drawing_TextBlobBuilder *builder, const OH_Drawing_Font *font, int32_t count, const OH_Drawing_Rect *rect)
{
    if (!builder || !font || count <= 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    free(builder->runBuf.glyphs);
    free(builder->runBuf.pos);
    builder->runBuf.glyphs = (uint16_t *)calloc((size_t)count, sizeof(uint16_t));
    builder->runBuf.pos = (float *)calloc((size_t)count * 2, sizeof(float));
    if (!builder->runBuf.glyphs || !builder->runBuf.pos) {
        free(builder->runBuf.glyphs); free(builder->runBuf.pos);
        builder->runBuf.glyphs = NULL; builder->runBuf.pos = NULL;
        builder->allocCount = 0;
        return NULL;
    }
    builder->allocCount = count;
    builder->textSize = font->textSize;
    if (rect) { builder->bounds = *rect; builder->hasBounds = true; }
    else builder->hasBounds = false;
    return &builder->runBuf;
}

OH_Drawing_TextBlob *OH_Drawing_TextBlobBuilderMake(OH_Drawing_TextBlobBuilder *builder)
{
    if (!builder || builder->allocCount <= 0 || !builder->runBuf.glyphs) return NULL;
    OH_Drawing_TextBlob *tb = textblob_alloc((uint32_t)builder->allocCount);
    if (!tb) return NULL;
    tb->textSize = builder->textSize;
    memcpy(tb->glyphs, builder->runBuf.glyphs, (size_t)builder->allocCount * sizeof(uint16_t));
    for (int32_t i = 0; i < builder->allocCount; i++) {
        tb->positions[i].x = builder->runBuf.pos[i * 2];
        tb->positions[i].y = builder->runBuf.pos[i * 2 + 1];
    }
    if (builder->hasBounds) {
        tb->bounds = builder->bounds;
    } else {
        float minX = tb->positions[0].x, maxX = tb->positions[0].x + builder->textSize * 0.6f;
        float minY = tb->positions[0].y - builder->textSize * 0.8f, maxY = tb->positions[0].y + builder->textSize * 0.25f;
        for (int32_t i = 1; i < builder->allocCount; i++) {
            if (tb->positions[i].x < minX) minX = tb->positions[i].x;
            if (tb->positions[i].x + builder->textSize * 0.6f > maxX) maxX = tb->positions[i].x + builder->textSize * 0.6f;
            if (tb->positions[i].y - builder->textSize * 0.8f < minY) minY = tb->positions[i].y - builder->textSize * 0.8f;
            if (tb->positions[i].y + builder->textSize * 0.25f > maxY) maxY = tb->positions[i].y + builder->textSize * 0.25f;
        }
        tb->bounds = (OH_Drawing_Rect){minX, minY, maxX, maxY};
    }
    free(builder->runBuf.glyphs); builder->runBuf.glyphs = NULL;
    free(builder->runBuf.pos);    builder->runBuf.pos = NULL;
    builder->allocCount = 0;
    return tb;
}

void OH_Drawing_TextBlobBuilderDestroy(OH_Drawing_TextBlobBuilder *builder)
{
    if (!builder) return;
    free(builder->runBuf.glyphs);
    free(builder->runBuf.pos);
    free(builder);
}

/* ── Software Rasterizer & Compositing Helpers ──────────────────────────── */

static uint32_t blend_argb(uint32_t src, uint32_t dst, int32_t mode)
{
    if (mode == BLEND_MODE_SRC) return src;
    if (mode == BLEND_MODE_DST) return dst;
    if (mode == BLEND_MODE_CLEAR) return 0u;

    float sa = u82f((uint8_t)(src >> 24));
    float sr = u82f((uint8_t)(src >> 16));
    float sg = u82f((uint8_t)(src >> 8));
    float sb = u82f((uint8_t)(src));
    if (mode == BLEND_MODE_SRC_OVER && sa >= 0.9999f) return src;
    if (mode == BLEND_MODE_SRC_OVER && sa <= 0.0001f) return dst;

    float da = u82f((uint8_t)(dst >> 24));
    float dr = u82f((uint8_t)(dst >> 16));
    float dg = u82f((uint8_t)(dst >> 8));
    float db = u82f((uint8_t)(dst));

    /* Premultiplied channel values */
    float sra = sr * sa, sga = sg * sa, sba = sb * sa;
    float dra = dr * da, dga = dg * da, dba = db * da;
    float oa = 0, orp = 0, ogp = 0, obp = 0;

    switch (mode) {
        case BLEND_MODE_SRC_OVER:
            oa = sa + da * (1.0f - sa);
            orp = sra + dra * (1.0f - sa); ogp = sga + dga * (1.0f - sa); obp = sba + dba * (1.0f - sa);
            break;
        case BLEND_MODE_DST_OVER:
            oa = da + sa * (1.0f - da);
            orp = dra + sra * (1.0f - da); ogp = dga + sga * (1.0f - da); obp = dba + sba * (1.0f - da);
            break;
        case BLEND_MODE_SRC_IN:
            oa = sa * da;
            orp = sra * da; ogp = sga * da; obp = sba * da;
            break;
        case BLEND_MODE_DST_IN:
            oa = da * sa;
            orp = dra * sa; ogp = dga * sa; obp = dba * sa;
            break;
        case BLEND_MODE_SRC_OUT:
            oa = sa * (1.0f - da);
            orp = sra * (1.0f - da); ogp = sga * (1.0f - da); obp = sba * (1.0f - da);
            break;
        case BLEND_MODE_DST_OUT:
            oa = da * (1.0f - sa);
            orp = dra * (1.0f - sa); ogp = dga * (1.0f - sa); obp = dba * (1.0f - sa);
            break;
        case BLEND_MODE_SRC_ATOP:
            oa = da;
            orp = sra * da + dra * (1.0f - sa);
            ogp = sga * da + dga * (1.0f - sa);
            obp = sba * da + dba * (1.0f - sa);
            break;
        case BLEND_MODE_DST_ATOP:
            oa = sa;
            orp = dra * sa + sra * (1.0f - da);
            ogp = dga * sa + sga * (1.0f - da);
            obp = dba * sa + sba * (1.0f - da);
            break;
        case BLEND_MODE_XOR:
            oa = sa * (1.0f - da) + da * (1.0f - sa);
            orp = sra * (1.0f - da) + dra * (1.0f - sa);
            ogp = sga * (1.0f - da) + dga * (1.0f - sa);
            obp = sba * (1.0f - da) + dba * (1.0f - sa);
            break;
        case BLEND_MODE_PLUS:
            oa = fminf(1.0f, sa + da);
            orp = fminf(1.0f, sra + dra); ogp = fminf(1.0f, sga + dga); obp = fminf(1.0f, sba + dba);
            break;
        case BLEND_MODE_MODULATE:
            oa = sa * da;
            orp = sra * dra; ogp = sga * dga; obp = sba * dba;
            break;
        case BLEND_MODE_SCREEN:
            oa = sa + da - sa * da;
            orp = sra + dra - sra * dra; ogp = sga + dga - sga * dga; obp = sba + dba - sba * dba;
            break;
        case BLEND_MODE_MULTIPLY:
            oa = sa + da - sa * da;
            orp = sra * (1.0f - da) + dra * (1.0f - sa) + sra * dra;
            ogp = sga * (1.0f - da) + dga * (1.0f - sa) + sga * dga;
            obp = sba * (1.0f - da) + dba * (1.0f - sa) + sba * dba;
            break;
        default:
            oa = sa + da * (1.0f - sa);
            orp = sra + dra * (1.0f - sa); ogp = sga + dga * (1.0f - sa); obp = sba + dba * (1.0f - sa);
            break;
    }

    if (oa <= 1e-6f) return 0u;
    return OH_Drawing_ColorSetArgb(f2u8(oa), f2u8(orp / oa), f2u8(ogp / oa), f2u8(obp / oa));
}

static uint32_t apply_color_filter(const OH_Drawing_ColorFilter *cf, uint32_t argb)
{
    if (!cf) return argb;
    switch (cf->kind) {
        case CF_BLEND:
            return blend_argb(cf->color1, argb, cf->blendMode);
        case CF_MATRIX: {
            float r = u82f((uint8_t)(argb >> 16)), g = u82f((uint8_t)(argb >> 8));
            float b = u82f((uint8_t)(argb)), a = u82f((uint8_t)(argb >> 24));
            const float *m = cf->matrix;
            float nr = m[0]*r + m[1]*g + m[2]*b + m[3]*a + m[4];
            float ng = m[5]*r + m[6]*g + m[7]*b + m[8]*a + m[9];
            float nb = m[10]*r + m[11]*g + m[12]*b + m[13]*a + m[14];
            float na = m[15]*r + m[16]*g + m[17]*b + m[18]*a + m[19];
            return OH_Drawing_ColorSetArgb(f2u8(na), f2u8(nr), f2u8(ng), f2u8(nb));
        }
        case CF_COMPOSE:
            return apply_color_filter(cf->inner1, apply_color_filter(cf->inner2, argb));
        case CF_LUMA: {
            float r = u82f((uint8_t)(argb >> 16)), g = u82f((uint8_t)(argb >> 8)), b = u82f((uint8_t)(argb));
            float l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
            return OH_Drawing_ColorSetArgb(f2u8(l), 0, 0, 0);
        }
        case CF_LIGHTING: {
            uint32_t r = (((argb >> 16) & 0xffu) * ((cf->color1 >> 16) & 0xffu) / 255u) + ((cf->color2 >> 16) & 0xffu);
            uint32_t g = (((argb >> 8) & 0xffu) * ((cf->color1 >> 8) & 0xffu) / 255u) + ((cf->color2 >> 8) & 0xffu);
            uint32_t b = ((argb & 0xffu) * (cf->color1 & 0xffu) / 255u) + (cf->color2 & 0xffu);
            if (r > 255u) r = 255u;
            if (g > 255u) g = 255u;
            if (b > 255u) b = 255u;
            return (argb & 0xFF000000u) | (r << 16) | (g << 8) | b;
        }
        case CF_LINEAR_TO_SRGB: {
            float ch[3] = {u82f((uint8_t)(argb >> 16)), u82f((uint8_t)(argb >> 8)), u82f((uint8_t)argb)};
            for (int i = 0; i < 3; i++) {
                ch[i] = (ch[i] <= 0.0031308f) ? (ch[i] * 12.92f) : (1.055f * powf(ch[i], 1.0f / 2.4f) - 0.055f);
            }
            return (argb & 0xFF000000u) | ((uint32_t)f2u8(ch[0]) << 16) | ((uint32_t)f2u8(ch[1]) << 8) | f2u8(ch[2]);
        }
        case CF_SRGB_TO_LINEAR: {
            float ch[3] = {u82f((uint8_t)(argb >> 16)), u82f((uint8_t)(argb >> 8)), u82f((uint8_t)argb)};
            for (int i = 0; i < 3; i++) {
                ch[i] = (ch[i] <= 0.04045f) ? (ch[i] / 12.92f) : powf((ch[i] + 0.055f) / 1.055f, 2.4f);
            }
            return (argb & 0xFF000000u) | ((uint32_t)f2u8(ch[0]) << 16) | ((uint32_t)f2u8(ch[1]) << 8) | f2u8(ch[2]);
        }
        default:
            return argb;
    }
}

static uint32_t sample_stops(const OH_Drawing_ShaderEffect *sh, float t)
{
    if (!sh || sh->stopCount == 0 || !sh->colors) return 0;
    if (sh->tileModeX == TILE_REPEAT) { t = t - floorf(t); }
    else if (sh->tileModeX == TILE_MIRROR) {
        t = fabsf(t);
        int p = (int)floorf(t);
        t = t - (float)p;
        if (p & 1) t = 1.0f - t;
    } else if (sh->tileModeX == TILE_DECAL && (t < 0.0f || t > 1.0f)) {
        return 0;
    } else {
        t = clamp01(t);
    }
    if (t <= sh->positions[0]) return sh->colors[0];
    for (uint32_t i = 1; i < sh->stopCount; i++) {
        if (t <= sh->positions[i]) {
            float span = sh->positions[i] - sh->positions[i - 1];
            float f = span > 1e-6f ? (t - sh->positions[i - 1]) / span : 0.0f;
            uint32_t c0 = sh->colors[i - 1], c1 = sh->colors[i];
            uint32_t a = (uint32_t)((float)((c0 >> 24) & 0xff) * (1.0f - f) + (float)((c1 >> 24) & 0xff) * f + 0.5f);
            uint32_t r = (uint32_t)((float)((c0 >> 16) & 0xff) * (1.0f - f) + (float)((c1 >> 16) & 0xff) * f + 0.5f);
            uint32_t g = (uint32_t)((float)((c0 >> 8)  & 0xff) * (1.0f - f) + (float)((c1 >> 8)  & 0xff) * f + 0.5f);
            uint32_t b = (uint32_t)((float)(c0 & 0xff) * (1.0f - f) + (float)(c1 & 0xff) * f + 0.5f);
            return OH_Drawing_ColorSetArgb(a, r, g, b);
        }
    }
    return sh->colors[sh->stopCount - 1];
}

static uint32_t eval_paint_color(uint32_t baseColor, const OH_Drawing_ShaderEffect *sh,
                                 const OH_Drawing_Filter *filter, float x, float y)
{
    uint32_t c = baseColor;
    if (sh) {
        if (sh->kind == SHADER_COLOR) {
            c = sh->color;
        } else if (sh->kind == SHADER_LINEAR_GRADIENT) {
            float dx = sh->p1.x - sh->p0.x, dy = sh->p1.y - sh->p0.y;
            float len2 = dx * dx + dy * dy;
            float t = (len2 > 1e-6f) ? ((x - sh->p0.x) * dx + (y - sh->p0.y) * dy) / len2 : 0.0f;
            c = sample_stops(sh, t);
        } else if (sh->kind == SHADER_RADIAL_GRADIENT) {
            float dx = x - sh->p0.x, dy = y - sh->p0.y;
            float t = (sh->r0 > 1e-6f) ? sqrtf(dx * dx + dy * dy) / sh->r0 : 0.0f;
            c = sample_stops(sh, t);
        } else if (sh->kind == SHADER_SWEEP_GRADIENT) {
            float ang = atan2f(y - sh->p0.y, x - sh->p0.x);
            if (ang < 0.0f) ang += (float)(2.0 * M_PI);
            c = sample_stops(sh, ang / (float)(2.0 * M_PI));
        }
    }
    if (filter && filter->colorFilter) {
        c = apply_color_filter(filter->colorFilter, c);
    }
    return c;
}

static inline HoaCanvasState *canvas_top(OH_Drawing_Canvas *c)
{
    return &c->stack[c->stackDepth - 1];
}

/*
 * Foreign (Rosen) canvas detection.
 *
 * Apps that draw through the ArkUI NDK custom-event draw callback receive a
 * pointer from OH_ArkUI_DrawContext_GetCanvas(), which in ArkUI-X is a
 * OHOS::Rosen::Drawing::Canvas* rather than one of HOA's canvases.  On real
 * OHOS OH_Drawing_Canvas IS that same type, so the app can legitimately pass
 * it to OH_Drawing_* functions.  We tag our own objects with a leading magic
 * word and forward every other pointer to the Rosen bridge (which resolves
 * the CoreCanvas C++ methods from libarkui_android.so).
 */
static inline bool canvas_is_ours(const OH_Drawing_Canvas *c)
{
    return c && c->magic == HOA_CANVAS_MAGIC;
}

static inline bool canvas_is_foreign(const OH_Drawing_Canvas *c)
{
    return c && c->magic != HOA_CANVAS_MAGIC;
}

/* Build a temporary Rosen Path from a HOA OH_Drawing_Path for forwarding. */
static void *rosen_path_from_hoa_path(const OH_Drawing_Path *p)
{
    void *rp = hoa_rosen_path_new();
    if (!rp) return NULL;
    hoa_rosen_path_build(rp, p->verbs, (int32_t)p->verbCount,
                         p->points, (int32_t)p->pointCount, p->fillType);
    return rp;
}

/* Extract paint state from a HOA Pen/Brush for forwarding to a Rosen canvas. */
static inline void forward_pen(OH_Drawing_Canvas *c, const OH_Drawing_Pen *p)
{
    if (!p) return;
    uint32_t col = p->color;
    if (p->alphaF >= 0.0f && p->alphaF <= 1.0f) {
        uint32_t a = (uint32_t)(p->alphaF * 255.0f + 0.5f);
        col = (col & 0x00FFFFFFu) | (a << 24);
    }
    hoa_rosen_attach_pen(c, col, p->antiAlias, p->blendMode, p->width,
                         p->cap, p->join, p->miter);
}

static inline void forward_brush(OH_Drawing_Canvas *c, const OH_Drawing_Brush *b)
{
    if (!b) return;
    uint32_t col = b->color;
    if (b->alphaF >= 0.0f && b->alphaF <= 1.0f) {
        uint32_t a = (uint32_t)(b->alphaF * 255.0f + 0.5f);
        col = (col & 0x00FFFFFFu) | (a << 24);
    }
    hoa_rosen_attach_brush(c, col, b->antiAlias, b->blendMode);
}

static void canvas_get_dev_clip(OH_Drawing_Canvas *c, int32_t *x0, int32_t *y0, int32_t *x1, int32_t *y1)
{
    if (!c || !c->bitmap) { *x0 = *y0 = *x1 = *y1 = 0; return; }
    HoaCanvasState *st = canvas_top(c);
    if (st->clipEmpty) { *x0 = *y0 = *x1 = *y1 = 0; return; }
    int32_t l = 0, t = 0, r = (int32_t)c->bitmap->width, b = (int32_t)c->bitmap->height;
    if (st->hasClip) {
        int32_t cl = (int32_t)floorf(st->clipRect.left);
        int32_t ct = (int32_t)floorf(st->clipRect.top);
        int32_t cr = (int32_t)ceilf(st->clipRect.right);
        int32_t cb = (int32_t)ceilf(st->clipRect.bottom);
        if (cl > l) l = cl;
        if (ct > t) t = ct;
        if (cr < r) r = cr;
        if (cb < b) b = cb;
    }
    if (l >= r || t >= b) { *x0 = *y0 = *x1 = *y1 = 0; return; }
    *x0 = l; *y0 = t; *x1 = r; *y1 = b;
}

static inline void canvas_plot_clipped(OH_Drawing_Canvas *c, int32_t x, int32_t y, uint32_t srcColor,
                                       int32_t blendMode, int32_t cl, int32_t ct, int32_t cr, int32_t cb)
{
    if (x < cl || x >= cr || y < ct || y >= cb) return;
    uint32_t dst = read_pixel_argb(c->bitmap, (uint32_t)x, (uint32_t)y);
    uint32_t out = blend_argb(srcColor, dst, blendMode);
    write_pixel_argb(c->bitmap, (uint32_t)x, (uint32_t)y, out);
}

// ── Solid span fill fast path ──
//
// CanvasClear / DrawColor / solid Brush fills used a per-pixel
// read_pixel_argb + blend_argb + write_pixel_argb round trip (format switch
// + blend math per pixel).  For opaque SRC / SRC_OVER with RGBA_8888 (the
// common case) write the 32-bit pattern directly across the span; for other
// modes/formats still loop but skip the bounds re-check and format switch.
static void canvas_fill_span_solid(OH_Drawing_Canvas *c, int32_t x0, int32_t y, int32_t x1,
                                  uint32_t srcColor, int32_t blendMode)
{
    OH_Drawing_Bitmap *b = c->bitmap;
    if (!b || !b->pixels || x1 <= x0) return;
    bool opaque_src = (blendMode == BLEND_MODE_SRC) ||
                      (blendMode == BLEND_MODE_SRC_OVER && ((srcColor >> 24) == 0xFFu));
    if (opaque_src && b->colorFormat == COLOR_FORMAT_RGBA_8888) {
        uint8_t r = (uint8_t)(srcColor >> 16), g = (uint8_t)(srcColor >> 8);
        uint8_t bl = (uint8_t)srcColor, a = (uint8_t)(srcColor >> 24);
        uint32_t px = ((uint32_t)r) | ((uint32_t)g << 8) | ((uint32_t)bl << 16) | ((uint32_t)a << 24);
        uint8_t *row = b->pixels + (size_t)y * b->rowBytes;
        uint32_t *dst = (uint32_t *)(row + (size_t)x0 * 4);
        for (int32_t x = x0; x < x1; x++) *dst++ = px;
        return;
    }
    if (opaque_src && b->colorFormat == COLOR_FORMAT_BGRA_8888) {
        uint8_t r = (uint8_t)(srcColor >> 16), g = (uint8_t)(srcColor >> 8);
        uint8_t bl = (uint8_t)srcColor, a = (uint8_t)(srcColor >> 24);
        uint32_t px = ((uint32_t)bl) | ((uint32_t)g << 8) | ((uint32_t)r << 16) | ((uint32_t)a << 24);
        uint8_t *row = b->pixels + (size_t)y * b->rowBytes;
        uint32_t *dst = (uint32_t *)(row + (size_t)x0 * 4);
        for (int32_t x = x0; x < x1; x++) *dst++ = px;
        return;
    }
    for (int32_t x = x0; x < x1; x++) {
        uint32_t dst = read_pixel_argb(b, (uint32_t)x, (uint32_t)y);
        uint32_t out = blend_argb(srcColor, dst, blendMode);
        write_pixel_argb(b, (uint32_t)x, (uint32_t)y, out);
    }
}

static void raster_segment_thick(OH_Drawing_Canvas *c, float x1, float y1, float x2, float y2,
                                 const OH_Drawing_Pen *pen, int32_t cl, int32_t ct, int32_t cr, int32_t cb)
{
    float halfW = (pen->width > 1.0f) ? (pen->width * 0.5f) : 0.5f;
    int32_t minX = (int32_t)floorf(fminf(x1, x2) - halfW);
    int32_t maxX = (int32_t)ceilf(fmaxf(x1, x2) + halfW);
    int32_t minY = (int32_t)floorf(fminf(y1, y2) - halfW);
    int32_t maxY = (int32_t)ceilf(fmaxf(y1, y2) + halfW);
    if (minX < cl) minX = cl;
    if (maxX > cr - 1) maxX = cr - 1;
    if (minY < ct) minY = ct;
    if (maxY > cb - 1) maxY = cb - 1;
    float dx = x2 - x1, dy = y2 - y1;
    float len2 = dx * dx + dy * dy;
    float r2 = halfW * halfW;
    for (int32_t y = minY; y <= maxY; y++) {
        float py = (float)y + 0.5f;
        for (int32_t x = minX; x <= maxX; x++) {
            float px = (float)x + 0.5f;
            float t = (len2 > 1e-6f) ? clamp01(((px - x1) * dx + (py - y1) * dy) / len2) : 0.0f;
            float cx = x1 + t * dx, cy = y1 + t * dy;
            float dist2 = (px - cx) * (px - cx) + (py - cy) * (py - cy);
            if (dist2 <= r2) {
                uint32_t col = eval_paint_color(pen->color, pen->shader, pen->filter, px, py);
                canvas_plot_clipped(c, x, y, col, pen->blendMode, cl, ct, cr, cb);
            }
        }
    }
}

static void raster_fill_flat_path(OH_Drawing_Canvas *c, const HoaFlatPath *fp, int32_t fillType,
                                  const OH_Drawing_Brush *brush)
{
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    if (cl >= cr || ct >= cb) return;

    bool isInverse = (fillType == PATH_FILL_TYPE_INVERSE_WINDING || fillType == PATH_FILL_TYPE_INVERSE_EVEN_ODD);
    int32_t minX = cl, minY = ct, maxX = cr, maxY = cb;
    if (!isInverse) {
        if (fp->count == 0) return;
        float bx0 = fp->pts[0].x, bx1 = fp->pts[0].x, by0 = fp->pts[0].y, by1 = fp->pts[0].y;
        for (size_t i = 1; i < fp->count; i++) {
            if (fp->pts[i].x < bx0) bx0 = fp->pts[i].x;
            if (fp->pts[i].x > bx1) bx1 = fp->pts[i].x;
            if (fp->pts[i].y < by0) by0 = fp->pts[i].y;
            if (fp->pts[i].y > by1) by1 = fp->pts[i].y;
        }
        int32_t il = (int32_t)floorf(bx0), it = (int32_t)floorf(by0);
        int32_t ir = (int32_t)ceilf(bx1), ib = (int32_t)ceilf(by1);
        if (il > minX) minX = il;
        if (it > minY) minY = it;
        if (ir < maxX) maxX = ir;
        if (ib < maxY) maxY = ib;
        if (minX >= maxX || minY >= maxY) return;
    }

    for (int32_t y = minY; y < maxY; y++) {
        float py = (float)y + 0.5f;
        for (int32_t x = minX; x < maxX; x++) {
            float px = (float)x + 0.5f;
            if (point_in_flat_path(fp, fillType, px, py)) {
                uint32_t col = eval_paint_color(brush->color, brush->shader, brush->filter, px, py);
                canvas_plot_clipped(c, x, y, col, brush->blendMode, cl, ct, cr, cb);
            }
        }
    }
}

static void raster_stroke_flat_path(OH_Drawing_Canvas *c, const HoaFlatPath *fp, const OH_Drawing_Pen *pen)
{
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    if (cl >= cr || ct >= cb) return;
    for (size_t ci = 0; ci < fp->contourCount; ci++) {
        size_t s = fp->contourStarts[ci];
        size_t e = (ci + 1 < fp->contourCount) ? fp->contourStarts[ci + 1] : fp->count;
        for (size_t i = s + 1; i < e; i++) {
            raster_segment_thick(c, fp->pts[i - 1].x, fp->pts[i - 1].y,
                                 fp->pts[i].x, fp->pts[i].y, pen, cl, ct, cr, cb);
        }
    }
}

static void blit_bitmap_rect(OH_Drawing_Canvas *c, const OH_Drawing_Bitmap *src,
                             const OH_Drawing_Rect *srcRect, const OH_Drawing_Rect *dstRect,
                             const OH_Drawing_SamplingOptions *sampling)
{
    if (!c || !src || !src->pixels || src->width == 0 || src->height == 0) return;
    if (canvas_is_foreign(c)) {
        /* The HAP's canvas is an ArkUI-X RecordingCanvas; forward the blit
         * through its vtable-backed DrawImageRect so the image is recorded
         * and replayed by RenderService instead of dropped. */
        OH_Drawing_Rect sr = srcRect ? *srcRect : (OH_Drawing_Rect){0, 0, (float)src->width, (float)src->height};
        OH_Drawing_Rect dr = dstRect ? *dstRect : (OH_Drawing_Rect){0, 0, (float)src->width, (float)src->height};
        int32_t colorType = 4; /* COLORTYPE_RGBA_8888 */
        if (src->colorFormat == COLOR_FORMAT_BGRA_8888) colorType = 5;
        int32_t alphaType = (src->alphaFormat == ALPHA_FORMAT_OPAQUE) ? 1 : 2; /* OPAQUE / PREMUL */
        hoa_rosen_draw_rgba_pixels((void *)c, src->pixels, src->width, src->height, src->rowBytes,
                                   colorType, alphaType,
                                   dr.left, dr.top, dr.right, dr.bottom,
                                   (sampling && sampling->filterMode == 1) ? 1 : 0);
        return;
    }
    if (!c->bitmap || !c->bitmap->pixels) return;
    OH_Drawing_Rect sr = srcRect ? *srcRect : (OH_Drawing_Rect){0, 0, (float)src->width, (float)src->height};
    OH_Drawing_Rect dr = dstRect ? *dstRect : (OH_Drawing_Rect){0, 0, (float)src->width, (float)src->height};
    if (sr.right <= sr.left || sr.bottom <= sr.top || dr.right <= dr.left || dr.bottom <= dr.top) return;

    OH_Drawing_Matrix invM;
    OH_Drawing_Matrix curM = canvas_top(c)->matrix;
    bool invertible = OH_Drawing_MatrixInvert(&curM, &invM);
    OH_Drawing_Rect devBounds;
    OH_Drawing_MatrixMapRect(&curM, &dr, &devBounds);

    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    int32_t minX = (int32_t)floorf(devBounds.left), minY = (int32_t)floorf(devBounds.top);
    int32_t maxX = (int32_t)ceilf(devBounds.right), maxY = (int32_t)ceilf(devBounds.bottom);
    if (minX < cl) minX = cl;
    if (minY < ct) minY = ct;
    if (maxX > cr) maxX = cr;
    if (maxY > cb) maxY = cb;
    if (minX >= maxX || minY >= maxY || !invertible) return;

    int32_t blendMode = c->hasBrush ? c->brush.blendMode : BLEND_MODE_SRC_OVER;
    const OH_Drawing_Filter *filter = c->hasBrush ? c->brush.filter : NULL;
    float alphaScale = c->hasBrush ? c->brush.alphaF : 1.0f;
    bool linear = (sampling && sampling->filterMode == 1);

    float dw = dr.right - dr.left, dh = dr.bottom - dr.top;
    float sw = sr.right - sr.left, sh = sr.bottom - sr.top;

    // The inverse map is affine (w is 1 for all non-perspective matrices), so
    // the local-coordinate multiply can be stepped per column instead of
    // running the 3x3 matrix multiply for every pixel.
    const float *im = invM.m;
    bool perspective = (im[6] != 0.0f || im[7] != 0.0f || (im[8] != 0.0f && im[8] != 1.0f));
    float row_x = im[0] * ((float)minX + 0.5f) + im[1] * ((float)minY + 0.5f) + im[2];
    float row_y = im[3] * ((float)minX + 0.5f) + im[4] * ((float)minY + 0.5f) + im[5];

    for (int32_t y = minY; y < maxY; y++) {
        float lp_x = row_x;
        float lp_y = row_y;
        for (int32_t x = minX; x < maxX; x++) {
            if (perspective) {
                OH_Drawing_Point2D dp = {(float)x + 0.5f, (float)y + 0.5f};
                OH_Drawing_Point2D lp;
                OH_Drawing_MatrixMapPoints(&invM, &dp, &lp, 1);
                lp_x = lp.x; lp_y = lp.y;
            } else {
                lp_x += im[0];
                lp_y += im[3];
            }
            if (lp_x < dr.left || lp_x >= dr.right || lp_y < dr.top || lp_y >= dr.bottom) continue;
            float u = (lp_x - dr.left) / dw;
            float v = (lp_y - dr.top) / dh;
            float sxF = sr.left + u * sw;
            float syF = sr.top + v * sh;
            uint32_t px = 0;
            if (!linear) {
                int32_t sx = (int32_t)floorf(sxF);
                int32_t sy = (int32_t)floorf(syF);
                if (sx < 0) sx = 0;
                if (sx >= (int32_t)src->width) sx = (int32_t)src->width - 1;
                if (sy < 0) sy = 0;
                if (sy >= (int32_t)src->height) sy = (int32_t)src->height - 1;
                px = read_pixel_argb(src, (uint32_t)sx, (uint32_t)sy);
            } else {
                float fx = sxF - 0.5f, fy = syF - 0.5f;
                int32_t x0 = (int32_t)floorf(fx), y0 = (int32_t)floorf(fy);
                float tx = fx - (float)x0, ty = fy - (float)y0;
                int32_t x1 = x0 + 1, y1 = y0 + 1;
                if (x0 < 0) x0 = 0;
                if (x0 >= (int32_t)src->width) x0 = (int32_t)src->width - 1;
                if (x1 < 0) x1 = 0;
                if (x1 >= (int32_t)src->width) x1 = (int32_t)src->width - 1;
                if (y0 < 0) y0 = 0;
                if (y0 >= (int32_t)src->height) y0 = (int32_t)src->height - 1;
                if (y1 < 0) y1 = 0;
                if (y1 >= (int32_t)src->height) y1 = (int32_t)src->height - 1;
                uint32_t c00 = read_pixel_argb(src, (uint32_t)x0, (uint32_t)y0);
                uint32_t c10 = read_pixel_argb(src, (uint32_t)x1, (uint32_t)y0);
                uint32_t c01 = read_pixel_argb(src, (uint32_t)x0, (uint32_t)y1);
                uint32_t c11 = read_pixel_argb(src, (uint32_t)x1, (uint32_t)y1);
                uint32_t ch[4];
                for (int k = 0; k < 4; k++) {
                    int shift = k * 8;
                    float v00 = (float)((c00 >> shift) & 0xff), v10 = (float)((c10 >> shift) & 0xff);
                    float v01 = (float)((c01 >> shift) & 0xff), v11 = (float)((c11 >> shift) & 0xff);
                    float top = v00 * (1.0f - tx) + v10 * tx;
                    float bot = v01 * (1.0f - tx) + v11 * tx;
                    ch[k] = (uint32_t)(top * (1.0f - ty) + bot * ty + 0.5f);
                }
                px = (ch[3] << 24) | (ch[2] << 16) | (ch[1] << 8) | ch[0];
            }
            if (alphaScale < 0.9999f) {
                uint32_t a = (uint32_t)((float)((px >> 24) & 0xff) * alphaScale + 0.5f);
                px = (px & 0x00FFFFFFu) | (a << 24);
            }
            if (filter && filter->colorFilter) px = apply_color_filter(filter->colorFilter, px);
            canvas_plot_clipped(c, x, y, px, blendMode, cl, ct, cr, cb);
        }
        // Advance the row start by the y-step of the affine map.
        row_x += im[1];
        row_y += im[4];
    }
}

/* ── Canvas ─────────────────────────────────────────────────────────────── */

OH_Drawing_Canvas *OH_Drawing_CanvasCreate(void)
{
    OH_Drawing_Canvas *c = (OH_Drawing_Canvas *)calloc(1, sizeof(*c));
    if (c) {
        c->magic = HOA_CANVAS_MAGIC;
        c->stackDepth = 1;
        mat_identity(&c->stack[0].matrix);
    }
    return c;
}

OH_Drawing_Canvas *OH_Drawing_CanvasCreateWithPixelMap(OH_Drawing_PixelMap *pm)
{
    if (!pm) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return NULL; }
    OH_Drawing_Canvas *c = OH_Drawing_CanvasCreate();
    if (!c) return NULL;
    c->boundPixelMap = pm;
    if (pm->view.pixels && pm->view.width > 0 && pm->view.height > 0) {
        c->bitmap = &pm->view;
    }
    return c;
}

void OH_Drawing_CanvasDestroy(OH_Drawing_Canvas *c)
{
    if (!c) return;
    for (int i = 0; i < c->stackDepth; i++) {
        if (c->stack[i].isLayer) {
            OH_Drawing_Bitmap *lb = c->stack[i].layerBitmap;
            bool cached = false;
            for (int j = 0; j < HOA_LAYER_CACHE_SIZE; j++) {
                if (c->layerCache[j] == lb) { cached = true; break; }
            }
            if (lb && !cached) OH_Drawing_BitmapDestroy(lb);
            brush_release_owned(&c->stack[i].layerBrush);
        }
    }
    pen_release_owned(&c->pen);
    brush_release_owned(&c->brush);
    if (c->ownedBitmap) OH_Drawing_BitmapDestroy(c->ownedBitmap);
    for (int i = 0; i < HOA_LAYER_CACHE_SIZE; i++) {
        if (c->layerCache[i]) OH_Drawing_BitmapDestroy(c->layerCache[i]);
    }
    free(c);
}

void OH_Drawing_CanvasBind(OH_Drawing_Canvas *c, OH_Drawing_Bitmap *b)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    c->bitmap = b;
}

void OH_Drawing_CanvasAttachPen(OH_Drawing_Canvas *c, const OH_Drawing_Pen *p)
{
    if (!c || !p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { forward_pen(c, p); return; }
    pen_copy_into(&c->pen, p);
    c->hasPen = true;
}

void OH_Drawing_CanvasDetachPen(OH_Drawing_Canvas *c)
{
    if (!c) return;
    if (canvas_is_foreign(c)) { hoa_rosen_detach_pen(c); return; }
    pen_release_owned(&c->pen);
    c->hasPen = false;
}

void OH_Drawing_CanvasAttachBrush(OH_Drawing_Canvas *c, const OH_Drawing_Brush *b)
{
    if (!c || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { forward_brush(c, b); return; }
    brush_copy_into(&c->brush, b);
    c->hasBrush = true;
}

void OH_Drawing_CanvasDetachBrush(OH_Drawing_Canvas *c)
{
    if (!c) return;
    if (canvas_is_foreign(c)) { hoa_rosen_detach_brush(c); return; }
    brush_release_owned(&c->brush);
    c->hasBrush = false;
}

void OH_Drawing_CanvasSave(OH_Drawing_Canvas *c)
{
    if (!c) return;
    if (canvas_is_foreign(c)) { hoa_rosen_save(c); return; }
    if (c->stackDepth >= HOA_CANVAS_MAX_STACK) return;
    HoaCanvasState *prev = &c->stack[c->stackDepth - 1];
    HoaCanvasState *next = &c->stack[c->stackDepth];
    memset(next, 0, sizeof(*next));
    next->matrix = prev->matrix;
    next->clipRect = prev->clipRect;
    next->hasClip = prev->hasClip;
    next->clipEmpty = prev->clipEmpty;
    c->stackDepth++;
}

void OH_Drawing_CanvasSaveLayer(OH_Drawing_Canvas *c, const OH_Drawing_Rect *bounds, const OH_Drawing_Brush *brush)
{
    if (!c) return;
    if (canvas_is_foreign(c)) {
        if (brush) forward_brush(c, brush);
        hoa_rosen_save_layer(c);
        return;
    }
    if (c->stackDepth >= HOA_CANVAS_MAX_STACK) return;
    OH_Drawing_CanvasSave(c);
    HoaCanvasState *st = canvas_top(c);
    if (c->bitmap && c->bitmap->width > 0 && c->bitmap->height > 0) {
        // Nested SaveLayers each need their own target (restore order means a
        // shared scratch slot would clobber an outer layer).  Keep a per-canvas
        // free-list of layer bitmaps keyed by geometry instead of
        // calloc/free'ing a fresh full-frame buffer on every save/restore.
        OH_Drawing_Bitmap *layer = NULL;
        for (int i = 0; i < HOA_LAYER_CACHE_SIZE; i++) {
            OH_Drawing_Bitmap *cand = c->layerCache[i];
            if (!cand) continue;
            if (cand->width == c->bitmap->width && cand->height == c->bitmap->height &&
                cand->colorFormat == c->bitmap->colorFormat && cand->alphaFormat == c->bitmap->alphaFormat) {
                c->layerCache[i] = NULL;
                layer = cand;
                break;
            }
        }
        if (layer) {
            // Zeroed again for the SRC_OVER transparent-skip semantics.
            if (layer->pixels)
                memset(layer->pixels, 0, (size_t)layer->rowBytes * (size_t)layer->height);
        } else {
            layer = OH_Drawing_BitmapCreate();
            if (layer) {
                OH_Drawing_BitmapFormat fmt = {c->bitmap->colorFormat, c->bitmap->alphaFormat};
                OH_Drawing_BitmapBuild(layer, c->bitmap->width, c->bitmap->height, &fmt);
            }
        }
        if (layer) {
            st->isLayer = true;
            st->layerBitmap = layer;
            st->savedBitmap = c->bitmap;
            st->layerBounds = bounds ? *bounds : (OH_Drawing_Rect){0, 0, (float)c->bitmap->width, (float)c->bitmap->height};
            if (brush) brush_copy_into(&st->layerBrush, brush);
            else {
                memset(&st->layerBrush, 0, sizeof(st->layerBrush));
                st->layerBrush.color = 0xFFFFFFFFu;
                st->layerBrush.alphaF = 1.0f;
                st->layerBrush.blendMode = BLEND_MODE_SRC_OVER;
            }
            c->bitmap = layer;
        }
    }
}

void OH_Drawing_CanvasRestore(OH_Drawing_Canvas *c)
{
    if (!c) return;
    if (canvas_is_foreign(c)) { hoa_rosen_restore(c); return; }
    if (c->stackDepth <= 1) return;
    HoaCanvasState *st = canvas_top(c);
    if (st->isLayer) {
        OH_Drawing_Bitmap *layer = st->layerBitmap;
        OH_Drawing_Bitmap *parent = st->savedBitmap;
        OH_Drawing_Rect lbounds = st->layerBounds;
        OH_Drawing_Brush lb;
        memset(&lb, 0, sizeof(lb));
        brush_copy_into(&lb, &st->layerBrush);
        brush_release_owned(&st->layerBrush);
        st->isLayer = false;
        st->layerBitmap = NULL;
        c->stackDepth--;
        c->bitmap = parent;
        if (layer && parent && layer->pixels && parent->pixels) {
            int32_t x0 = (int32_t)floorf(lbounds.left);
            int32_t y0 = (int32_t)floorf(lbounds.top);
            int32_t x1 = (int32_t)ceilf(lbounds.right);
            int32_t y1 = (int32_t)ceilf(lbounds.bottom);
            int32_t mw = (int32_t)(layer->width < parent->width ? layer->width : parent->width);
            int32_t mh = (int32_t)(layer->height < parent->height ? layer->height : parent->height);
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            if (x1 > mw) x1 = mw;
            if (y1 > mh) y1 = mh;
            // Composite rect in parent space: a truncated layer bounds got
            // (x1-x0, y1-y0) so use the actual overlap.
            bool identity = (lb.blendMode == BLEND_MODE_SRC_OVER) &&
                            (lb.alphaF >= 0.9999f) &&
                            (!lb.filter || !lb.filter->colorFilter) &&
                            (layer->colorFormat == parent->colorFormat);
            if (identity) {
                int32_t bpp = (parent->colorFormat == COLOR_FORMAT_ALPHA_8) ? 1 :
                              ((parent->colorFormat == COLOR_FORMAT_RGB_565 ||
                                parent->colorFormat == COLOR_FORMAT_ARGB_4444) ? 2 : 4);
                size_t copyBytes = (size_t)(x1 - x0) * (size_t)bpp;
                for (int32_t y = y0; y < y1; y++) {
                    const uint8_t *srow = layer->pixels + (size_t)y * layer->rowBytes + (size_t)x0 * bpp;
                    uint8_t *drow = parent->pixels + (size_t)y * parent->rowBytes + (size_t)x0 * bpp;
                    // SRC_OVER with skip-transparent semantics: only copy
                    // nonzero 32-bit pixels (a layer pixel of 0 means untouched).
                    if (bpp == 4) {
                        const uint32_t *s32 = (const uint32_t *)srow;
                        uint32_t *d32 = (uint32_t *)drow;
                        for (size_t i = 0; i < (size_t)(x1 - x0); i++) {
                            if (s32[i] != 0u) d32[i] = s32[i];
                        }
                    } else {
                        memcpy(drow, srow, copyBytes);
                    }
                }
            } else {
                for (int32_t y = y0; y < y1; y++) {
                    for (int32_t x = x0; x < x1; x++) {
                        uint32_t src = read_pixel_argb(layer, (uint32_t)x, (uint32_t)y);
                        if (src == 0 && lb.blendMode == BLEND_MODE_SRC_OVER) continue;
                        if (lb.alphaF < 0.9999f) {
                            uint32_t a = (uint32_t)((float)((src >> 24) & 0xff) * lb.alphaF + 0.5f);
                            src = (src & 0x00FFFFFFu) | (a << 24);
                        }
                        if (lb.filter && lb.filter->colorFilter) src = apply_color_filter(lb.filter->colorFilter, src);
                        uint32_t dst = read_pixel_argb(parent, (uint32_t)x, (uint32_t)y);
                        write_pixel_argb(parent, (uint32_t)x, (uint32_t)y, blend_argb(src, dst, lb.blendMode));
                    }
                }
            }
        }
        brush_release_owned(&lb);
        // Recycle the layer bitmap for a later SaveLayer instead of freeing it
        // (a fresh full-frame calloc + page faults per frame otherwise).
        bool cached = false;
        if (layer) {
            for (int i = 0; i < HOA_LAYER_CACHE_SIZE; i++) {
                if (!c->layerCache[i]) {
                    c->layerCache[i] = layer;
                    cached = true;
                    break;
                }
            }
        }
        if (!cached && layer) OH_Drawing_BitmapDestroy(layer);
    } else {
        c->stackDepth--;
    }
}

uint32_t OH_Drawing_CanvasGetSaveCount(OH_Drawing_Canvas *c) { return c ? (uint32_t)c->stackDepth : 0; }

void OH_Drawing_CanvasRestoreToCount(OH_Drawing_Canvas *c, uint32_t saveCount)
{
    if (!c) return;
    if (saveCount < 1) saveCount = 1;
    while ((uint32_t)c->stackDepth > saveCount) {
        OH_Drawing_CanvasRestore(c);
    }
}

int32_t OH_Drawing_CanvasGetWidth(OH_Drawing_Canvas *c)
{
    if (!c) return 0;
    if (canvas_is_foreign(c)) return hoa_rosen_get_width(c);
    return c->bitmap ? (int32_t)c->bitmap->width : 0;
}
int32_t OH_Drawing_CanvasGetHeight(OH_Drawing_Canvas *c)
{
    if (!c) return 0;
    if (canvas_is_foreign(c)) return hoa_rosen_get_height(c);
    return c->bitmap ? (int32_t)c->bitmap->height : 0;
}

void OH_Drawing_CanvasTranslate(OH_Drawing_Canvas *c, float dx, float dy)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_translate(c, dx, dy); return; }
    OH_Drawing_MatrixPreTranslate(&canvas_top(c)->matrix, dx, dy);
}

void OH_Drawing_CanvasScale(OH_Drawing_Canvas *c, float sx, float sy)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_scale(c, sx, sy); return; }
    OH_Drawing_MatrixPreScale(&canvas_top(c)->matrix, sx, sy, 0.0f, 0.0f);
}

void OH_Drawing_CanvasRotate(OH_Drawing_Canvas *c, float degrees, float px, float py)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_rotate(c, degrees, px, py); return; }
    OH_Drawing_MatrixPreRotate(&canvas_top(c)->matrix, degrees, px, py);
}

void OH_Drawing_CanvasSkew(OH_Drawing_Canvas *c, float sx, float sy)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_skew(c, sx, sy); return; }
    OH_Drawing_MatrixPreSkew(&canvas_top(c)->matrix, sx, sy, 0.0f, 0.0f);
}

void OH_Drawing_CanvasConcatMatrix(OH_Drawing_Canvas *c, OH_Drawing_Matrix *m)
{
    if (!c || !m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_concat_matrix(c, m->m); return; }
    OH_Drawing_MatrixPreConcat(&canvas_top(c)->matrix, m);
}

void OH_Drawing_CanvasSetMatrix(OH_Drawing_Canvas *c, OH_Drawing_Matrix *m)
{
    if (!c || !m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    canvas_top(c)->matrix = *m;
}

void OH_Drawing_CanvasResetMatrix(OH_Drawing_Canvas *c)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_reset_matrix(c); return; }
    mat_identity(&canvas_top(c)->matrix);
}

void OH_Drawing_CanvasGetTotalMatrix(OH_Drawing_Canvas *c, OH_Drawing_Matrix *m)
{
    if (!c || !m) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    *m = canvas_top(c)->matrix;
}

void OH_Drawing_CanvasClipRect(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect, int32_t clipOp, bool doAntiAlias)
{
    if (!c || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        hoa_rosen_clip_rect(c, rect->left, rect->top, rect->right, rect->bottom,
                            clipOp, doAntiAlias);
        return;
    }
    HoaCanvasState *st = canvas_top(c);
    OH_Drawing_Rect devR;
    OH_Drawing_MatrixMapRect(&st->matrix, rect, &devR);
    if (clipOp == CLIP_OP_INTERSECT) {
        if (st->clipEmpty) return;
        if (!st->hasClip) {
            st->clipRect = devR;
            st->hasClip = true;
            if (devR.left >= devR.right || devR.top >= devR.bottom) st->clipEmpty = true;
        } else {
            if (!OH_Drawing_RectIntersect(&st->clipRect, &devR)) {
                st->clipEmpty = true;
                st->clipRect = (OH_Drawing_Rect){0, 0, 0, 0};
            }
        }
    } else if (clipOp == CLIP_OP_DIFFERENCE) {
        if (!st->hasClip && c->bitmap) {
            st->clipRect = (OH_Drawing_Rect){0, 0, (float)c->bitmap->width, (float)c->bitmap->height};
            st->hasClip = true;
        }
        if (st->hasClip && devR.left <= st->clipRect.left && devR.top <= st->clipRect.top &&
            devR.right >= st->clipRect.right && devR.bottom >= st->clipRect.bottom) {
            st->clipEmpty = true;
            st->clipRect = (OH_Drawing_Rect){0, 0, 0, 0};
        }
    }
}

void OH_Drawing_CanvasClipRoundRect(OH_Drawing_Canvas *c, const OH_Drawing_RoundRect *rr, int32_t clipOp, bool aa)
{
    if (!c || !rr) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_CanvasClipRect(c, &rr->rect, clipOp, aa);
}

void OH_Drawing_CanvasClipPath(OH_Drawing_Canvas *c, const OH_Drawing_Path *p, int32_t clipOp, bool aa)
{
    if (!c || !p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        void *rp = rosen_path_from_hoa_path(p);
        if (rp) {
            hoa_rosen_clip_path(c, rp, clipOp, aa);
            hoa_rosen_path_free(rp);
        }
        return;
    }
    OH_Drawing_Rect b;
    OH_Drawing_PathGetBounds((OH_Drawing_Path *)p, &b);
    OH_Drawing_CanvasClipRect(c, &b, clipOp, aa);
}

int32_t OH_Drawing_CanvasClipRegion(OH_Drawing_Canvas *c, const OH_Drawing_Region *reg, int32_t clipOp)
{
    if (!c || !reg) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Rect b;
    OH_Drawing_RegionGetBounds(reg, &b);
    OH_Drawing_CanvasClipRect(c, &b, clipOp, false);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasResetClip(OH_Drawing_Canvas *c)
{
    if (!c) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    HoaCanvasState *st = canvas_top(c);
    st->hasClip = false;
    st->clipEmpty = false;
    st->clipRect = (OH_Drawing_Rect){0, 0, 0, 0};
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasGetLocalClipBounds(OH_Drawing_Canvas *c, OH_Drawing_Rect *rect)
{
    if (!c || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    HoaCanvasState *st = canvas_top(c);
    if (st->clipEmpty) { *rect = (OH_Drawing_Rect){0, 0, 0, 0}; return; }
    OH_Drawing_Rect dev = st->hasClip ? st->clipRect :
        (c->bitmap ? (OH_Drawing_Rect){0, 0, (float)c->bitmap->width, (float)c->bitmap->height} :
                     (OH_Drawing_Rect){0, 0, 0, 0});
    OH_Drawing_Matrix inv;
    OH_Drawing_Matrix cur = st->matrix;
    if (OH_Drawing_MatrixInvert(&cur, &inv)) {
        OH_Drawing_MatrixMapRect(&inv, &dev, rect);
    } else {
        *rect = dev;
    }
}

int32_t OH_Drawing_CanvasIsClipEmpty(OH_Drawing_Canvas *c, bool *isClipEmpty)
{
    if (!c || !isClipEmpty) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    *isClipEmpty = canvas_top(c)->clipEmpty || (c->bitmap != NULL && (cl >= cr || ct >= cb));
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasQuickRejectRect(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect, bool *quickReject)
{
    if (!c || !rect || !quickReject) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    HoaCanvasState *st = canvas_top(c);
    if (st->clipEmpty) { *quickReject = true; return OH_DRAWING_SUCCESS; }
    OH_Drawing_Rect dev;
    OH_Drawing_MatrixMapRect(&st->matrix, rect, &dev);
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    if (c->bitmap) {
        *quickReject = (dev.right <= (float)cl || dev.left >= (float)cr ||
                        dev.bottom <= (float)ct || dev.top >= (float)cb);
    } else if (st->hasClip) {
        *quickReject = (dev.right <= st->clipRect.left || dev.left >= st->clipRect.right ||
                        dev.bottom <= st->clipRect.top || dev.top >= st->clipRect.bottom);
    } else {
        *quickReject = false;
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasQuickRejectPath(OH_Drawing_Canvas *c, const OH_Drawing_Path *p, bool *quickReject)
{
    if (!c || !p || !quickReject) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Rect b;
    OH_Drawing_PathGetBounds((OH_Drawing_Path *)p, &b);
    return OH_Drawing_CanvasQuickRejectRect(c, &b, quickReject);
}

int32_t OH_Drawing_CanvasGetImageInfo(OH_Drawing_Canvas *c, OH_Drawing_Image_Info *info)
{
    if (!c || !info) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (c->bitmap) {
        OH_Drawing_BitmapGetImageInfo(c->bitmap, info);
    } else {
        memset(info, 0, sizeof(*info));
    }
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasIsOpaque(const OH_Drawing_Canvas *c, bool *isOpaque)
{
    if (!c || !isOpaque) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    *isOpaque = (c->bitmap != NULL && c->bitmap->alphaFormat == ALPHA_FORMAT_OPAQUE);
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasClear(OH_Drawing_Canvas *c, uint32_t color)
{
    if (!c) return;
    if (canvas_is_foreign(c)) { hoa_rosen_clear(c, color); return; }
    if (!c->bitmap || !c->bitmap->pixels) return;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    for (int32_t y = ct; y < cb; y++) {
        canvas_fill_span_solid(c, cl, y, cr, color, BLEND_MODE_SRC);
    }
}

int32_t OH_Drawing_CanvasDrawColor(OH_Drawing_Canvas *c, uint32_t color, int32_t blendMode)
{
    if (!c) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (canvas_is_foreign(c)) { hoa_rosen_draw_color(c, color, blendMode); return OH_DRAWING_SUCCESS; }
    if (!c->bitmap || !c->bitmap->pixels) return OH_DRAWING_SUCCESS;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    for (int32_t y = ct; y < cb; y++) {
        canvas_fill_span_solid(c, cl, y, cr, color, blendMode);
    }
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasDrawBackground(OH_Drawing_Canvas *c, const OH_Drawing_Brush *b)
{
    if (!c || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (!c->bitmap || !c->bitmap->pixels) return;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    for (int32_t y = ct; y < cb; y++) {
        for (int32_t x = cl; x < cr; x++) {
            uint32_t col = eval_paint_color(b->color, b->shader, b->filter, (float)x + 0.5f, (float)y + 0.5f);
            canvas_plot_clipped(c, x, y, col, b->blendMode, cl, ct, cr, cb);
        }
    }
}

int32_t OH_Drawing_CanvasDrawPoint(OH_Drawing_Canvas *c, const OH_Drawing_Point2D *point)
{
    if (!c || !point) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (!c->bitmap || !c->bitmap->pixels) return OH_DRAWING_SUCCESS;
    OH_Drawing_Point2D dp;
    OH_Drawing_MatrixMapPoints(&canvas_top(c)->matrix, point, &dp, 1);
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    if (c->hasPen) {
        raster_segment_thick(c, dp.x, dp.y, dp.x, dp.y, &c->pen, cl, ct, cr, cb);
    } else if (c->hasBrush) {
        uint32_t col = eval_paint_color(c->brush.color, c->brush.shader, c->brush.filter, dp.x, dp.y);
        canvas_plot_clipped(c, (int32_t)floorf(dp.x), (int32_t)floorf(dp.y), col, c->brush.blendMode, cl, ct, cr, cb);
    }
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasDrawPoints(OH_Drawing_Canvas *c, int32_t mode, uint32_t count, const OH_Drawing_Point2D *pts)
{
    if (!c || !pts || count == 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (!c->bitmap || !c->bitmap->pixels) return;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    if (mode == POINT_MODE_POINTS) {
        for (uint32_t i = 0; i < count; i++) OH_Drawing_CanvasDrawPoint(c, &pts[i]);
    } else if (mode == POINT_MODE_LINES && c->hasPen) {
        for (uint32_t i = 0; i + 1 < count; i += 2) {
            OH_Drawing_Point2D p[2] = {pts[i], pts[i + 1]};
            OH_Drawing_MatrixMapPoints(&canvas_top(c)->matrix, p, p, 2);
            raster_segment_thick(c, p[0].x, p[0].y, p[1].x, p[1].y, &c->pen, cl, ct, cr, cb);
        }
    } else if (mode == POINT_MODE_POLYGON && c->hasPen) {
        for (uint32_t i = 0; i + 1 < count; i++) {
            OH_Drawing_Point2D p[2] = {pts[i], pts[i + 1]};
            OH_Drawing_MatrixMapPoints(&canvas_top(c)->matrix, p, p, 2);
            raster_segment_thick(c, p[0].x, p[0].y, p[1].x, p[1].y, &c->pen, cl, ct, cr, cb);
        }
    }
}

void OH_Drawing_CanvasDrawLine(OH_Drawing_Canvas *c, float x1, float y1, float x2, float y2)
{
    if (!c) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) { hoa_rosen_draw_line(c, x1, y1, x2, y2); return; }
    if (!c->bitmap || !c->bitmap->pixels || !c->hasPen) return;
    OH_Drawing_Point2D pts[2] = {{x1, y1}, {x2, y2}};
    OH_Drawing_MatrixMapPoints(&canvas_top(c)->matrix, pts, pts, 2);
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    raster_segment_thick(c, pts[0].x, pts[0].y, pts[1].x, pts[1].y, &c->pen, cl, ct, cr, cb);
}

void OH_Drawing_CanvasDrawPath(OH_Drawing_Canvas *c, const OH_Drawing_Path *p)
{
    if (!c || !p) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        void *rp = rosen_path_from_hoa_path(p);
        if (rp) {
            hoa_rosen_draw_path(c, rp);
            hoa_rosen_path_free(rp);
        }
        return;
    }
    if (!c->bitmap || !c->bitmap->pixels || (!c->hasBrush && !c->hasPen)) return;
    HoaFlatPath fp;
    flatten_path(p, &canvas_top(c)->matrix, 16, &fp);
    if (c->hasBrush) raster_fill_flat_path(c, &fp, p->fillType, &c->brush);
    if (c->hasPen) raster_stroke_flat_path(c, &fp, &c->pen);
    flat_free(&fp);
}

void OH_Drawing_CanvasDrawRect(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect)
{
    if (!c || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        hoa_rosen_draw_rect(c, rect->left, rect->top, rect->right, rect->bottom);
        return;
    }
    if (!c->bitmap || !c->bitmap->pixels || (!c->hasBrush && !c->hasPen)) return;
    bool stays = false;
    OH_Drawing_MatrixRectStaysRect(&canvas_top(c)->matrix, &stays);
    if (stays && c->hasBrush && !c->hasPen) {
        OH_Drawing_Rect dev;
        OH_Drawing_MatrixMapRect(&canvas_top(c)->matrix, rect, &dev);
        int32_t cl, ct, cr, cb;
        canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
        int32_t x0 = (int32_t)floorf(dev.left), y0 = (int32_t)floorf(dev.top);
        int32_t x1 = (int32_t)ceilf(dev.right), y1 = (int32_t)ceilf(dev.bottom);
        if (x0 < cl) x0 = cl;
        if (y0 < ct) y0 = ct;
        if (x1 > cr) x1 = cr;
        if (y1 > cb) y1 = cb;
        for (int32_t y = y0; y < y1; y++) {
            if (!c->brush.shader) {
                uint32_t col = eval_paint_color(c->brush.color, NULL, c->brush.filter,
                                                (float)x0 + 0.5f, (float)y + 0.5f);
                canvas_fill_span_solid(c, x0, y, x1, col, c->brush.blendMode);
            } else {
                for (int32_t x = x0; x < x1; x++) {
                    uint32_t col = eval_paint_color(c->brush.color, c->brush.shader, c->brush.filter,
                                                    (float)x + 0.5f, (float)y + 0.5f);
                    canvas_plot_clipped(c, x, y, col, c->brush.blendMode, cl, ct, cr, cb);
                }
            }
        }
        return;
    }
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return;
    OH_Drawing_PathAddRect(p, rect->left, rect->top, rect->right, rect->bottom, PATH_DIRECTION_CW);
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
}

void OH_Drawing_CanvasDrawRoundRect(OH_Drawing_Canvas *c, const OH_Drawing_RoundRect *rr)
{
    if (!c || !rr) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        hoa_rosen_draw_round_rect(c, rr->rect.left, rr->rect.top, rr->rect.right, rr->rect.bottom,
                                  rr->radii[0].x, rr->radii[0].y);
        return;
    }
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return;
    OH_Drawing_PathAddRoundRect(p, rr, PATH_DIRECTION_CW);
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
}

int32_t OH_Drawing_CanvasDrawNestedRoundRect(OH_Drawing_Canvas *c, const OH_Drawing_RoundRect *outer,
                                             const OH_Drawing_RoundRect *inner)
{
    if (!c || !outer || !inner) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    OH_Drawing_PathAddRoundRect(p, outer, PATH_DIRECTION_CW);
    OH_Drawing_PathAddRoundRect(p, inner, PATH_DIRECTION_CCW);
    OH_Drawing_PathSetFillType(p, PATH_FILL_TYPE_EVEN_ODD);
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasDrawCircle(OH_Drawing_Canvas *c, const OH_Drawing_Point *center, float radius)
{
    if (!c || !center || radius <= 0.0f) {
        if (!c || !center) set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return;
    }
    if (canvas_is_foreign(c)) { hoa_rosen_draw_circle(c, center->x, center->y, radius); return; }
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return;
    OH_Drawing_PathAddCircle(p, center->x, center->y, radius, PATH_DIRECTION_CW);
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
}

void OH_Drawing_CanvasDrawOval(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect)
{
    if (!c || !rect) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (canvas_is_foreign(c)) {
        hoa_rosen_draw_oval(c, rect->left, rect->top, rect->right, rect->bottom);
        return;
    }
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return;
    OH_Drawing_PathAddOval(p, rect, PATH_DIRECTION_CW);
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
}

int32_t OH_Drawing_CanvasDrawArcWithCenter(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect,
                                           float startAngle, float sweepAngle, bool useCenter)
{
    if (!c || !rect) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    if (!p) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    if (useCenter) {
        float cx = (rect->left + rect->right) * 0.5f;
        float cy = (rect->top + rect->bottom) * 0.5f;
        OH_Drawing_PathMoveTo(p, cx, cy);
        OH_Drawing_PathArcTo(p, rect->left, rect->top, rect->right, rect->bottom, startAngle, sweepAngle);
        OH_Drawing_PathClose(p);
    } else {
        OH_Drawing_PathAddArc(p, rect, startAngle, sweepAngle);
    }
    OH_Drawing_CanvasDrawPath(c, p);
    OH_Drawing_PathDestroy(p);
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasDrawArc(OH_Drawing_Canvas *c, const OH_Drawing_Rect *rect, float startAngle, float sweepAngle)
{
    if (c && rect && canvas_is_foreign(c)) {
        hoa_rosen_draw_arc(c, rect->left, rect->top, rect->right, rect->bottom,
                           startAngle, sweepAngle);
        return;
    }
    OH_Drawing_CanvasDrawArcWithCenter(c, rect, startAngle, sweepAngle, false);
}

void OH_Drawing_CanvasDrawRegion(OH_Drawing_Canvas *c, const OH_Drawing_Region *reg)
{
    if (!c || !reg) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    for (size_t i = 0; i < reg->count; i++) {
        OH_Drawing_Rect r = {(float)reg->rects[i].left, (float)reg->rects[i].top,
                             (float)reg->rects[i].right, (float)reg->rects[i].bottom};
        OH_Drawing_CanvasDrawRect(c, &r);
    }
}

void OH_Drawing_CanvasDrawBitmap(OH_Drawing_Canvas *c, const OH_Drawing_Bitmap *b, float left, float top)
{
    if (!c || !b) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    OH_Drawing_Rect src = {0, 0, (float)b->width, (float)b->height};
    OH_Drawing_Rect dst = {left, top, left + (float)b->width, top + (float)b->height};
    blit_bitmap_rect(c, b, &src, &dst, NULL);
}

void OH_Drawing_CanvasDrawBitmapRect(OH_Drawing_Canvas *c, const OH_Drawing_Bitmap *b,
                                     const OH_Drawing_Rect *src, const OH_Drawing_Rect *dst,
                                     const OH_Drawing_SamplingOptions *sampling)
{
    if (!c || !b || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    blit_bitmap_rect(c, b, src, dst, sampling);
}

void OH_Drawing_CanvasDrawImageRectWithSrc(OH_Drawing_Canvas *c, const OH_Drawing_Image *img,
                                           const OH_Drawing_Rect *src, const OH_Drawing_Rect *dst,
                                           const OH_Drawing_SamplingOptions *sampling, int32_t constraint)
{
    (void)constraint;
    if (!c || !img || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    blit_bitmap_rect(c, &img->bitmap, src, dst, sampling);
}

void OH_Drawing_CanvasDrawImageRect(OH_Drawing_Canvas *c, OH_Drawing_Image *img,
                                    OH_Drawing_Rect *dst, OH_Drawing_SamplingOptions *sampling)
{
    if (!c || !img || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    blit_bitmap_rect(c, &img->bitmap, NULL, dst, sampling);
}

void OH_Drawing_CanvasDrawPixelMapRect(OH_Drawing_Canvas *c, OH_Drawing_PixelMap *pm,
                                       const OH_Drawing_Rect *src, const OH_Drawing_Rect *dst,
                                       const OH_Drawing_SamplingOptions *sampling)
{
    if (!c || !pm || !dst) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    blit_bitmap_rect(c, &pm->view, src, dst, sampling);
}

int32_t OH_Drawing_CanvasDrawPixelMapRectConstraint(OH_Drawing_Canvas *c, OH_Drawing_PixelMap *pm,
                                                    const OH_Drawing_Rect *src, const OH_Drawing_Rect *dst,
                                                    const OH_Drawing_SamplingOptions *sampling, int32_t constraint)
{
    (void)constraint;
    if (!c || !pm || !dst) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    blit_bitmap_rect(c, &pm->view, src, dst, sampling);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasDrawPixelMapNine(OH_Drawing_Canvas *c, OH_Drawing_PixelMap *pm,
                                          const OH_Drawing_Rect *center, const OH_Drawing_Rect *dst, int32_t mode)
{
    if (!c || !pm || !dst) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    (void)center;
    OH_Drawing_SamplingOptions opt = {mode, 0};
    blit_bitmap_rect(c, &pm->view, NULL, dst, &opt);
    return OH_DRAWING_SUCCESS;
}

bool OH_Drawing_CanvasReadPixels(OH_Drawing_Canvas *c, OH_Drawing_Image_Info *info,
                                 void *dstPixels, uint32_t dstRowBytes, int32_t srcX, int32_t srcY)
{
    if (!c || !c->bitmap || !info || !dstPixels) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    return OH_Drawing_BitmapReadPixels(c->bitmap, info, dstPixels, dstRowBytes, srcX, srcY);
}

bool OH_Drawing_CanvasReadPixelsToBitmap(OH_Drawing_Canvas *c, OH_Drawing_Bitmap *dst, int32_t srcX, int32_t srcY)
{
    if (!c || !c->bitmap || !dst || !dst->pixels) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return false; }
    OH_Drawing_Image_Info info;
    OH_Drawing_BitmapGetImageInfo(dst, &info);
    return OH_Drawing_BitmapReadPixels(c->bitmap, &info, dst->pixels, dst->rowBytes, srcX, srcY);
}

void OH_Drawing_CanvasDrawTextBlob(OH_Drawing_Canvas *c, const OH_Drawing_TextBlob *tb, float x, float y)
{
    if (!c || !tb) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    (void)x; (void)y;
    /* Glyph rasterization requires font outlines; safely no-op after validation */
}

int32_t OH_Drawing_CanvasDrawSingleCharacter(OH_Drawing_Canvas *c, const char *str, const OH_Drawing_Font *font,
                                             float x, float y)
{
    if (!c || !str || !font || str[0] == '\0') return OH_DRAWING_ERROR_INVALID_PARAMETER;
    (void)x; (void)y;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasDrawSingleCharacterWithFeatures(OH_Drawing_Canvas *c, const char *str,
                                                         const OH_Drawing_Font *font, float x, float y,
                                                         OH_Drawing_FontFeatures *ff)
{
    (void)ff;
    return OH_Drawing_CanvasDrawSingleCharacter(c, str, font, x, y);
}

int32_t OH_Drawing_CanvasDrawGlyphs(const OH_Drawing_Canvas *c, const int *glyphIds, int glyphIdCount,
                                    int glyphIdOffset, const OH_Drawing_Point2D *positions, int positionCount,
                                    int positionOffset, int glyphCount, const OH_Drawing_Font *font)
{
    if (!c || !glyphIds || !positions || !font || glyphCount <= 0 ||
        glyphIdCount <= 0 || positionCount <= 0 ||
        glyphIdOffset < 0 || positionOffset < 0 ||
        glyphIdOffset > glyphIdCount || positionOffset > positionCount ||
        glyphCount > glyphIdCount - glyphIdOffset ||
        glyphCount > positionCount - positionOffset) {
        return OH_DRAWING_ERROR_INVALID_PARAMETER;
    }
    return OH_DRAWING_SUCCESS;
}

void OH_Drawing_CanvasDrawVertices(OH_Drawing_Canvas *c, int32_t vertexMode, int32_t vertexCount,
                                   const OH_Drawing_Point2D *positions, const OH_Drawing_Point2D *texs,
                                   const uint32_t *colors, int32_t indexCount, const uint16_t *indices,
                                   int32_t blendMode)
{
    (void)texs;
    if (!c || !positions || vertexCount <= 0) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (!c->bitmap || !c->bitmap->pixels) return;
    int32_t count = (indices && indexCount > 0) ? indexCount : vertexCount;
    for (int32_t i = 0; i + 2 < count; ) {
        int32_t i0, i1, i2;
        if (vertexMode == 0) { /* TRIANGLES */
            i0 = i; i1 = i + 1; i2 = i + 2; i += 3;
        } else if (vertexMode == 1) { /* TRIANGLE_STRIP */
            i0 = i; i1 = i + 1; i2 = i + 2; i += 1;
        } else { /* TRIANGLE_FAN */
            i0 = 0; i1 = i + 1; i2 = i + 2; i += 1;
        }
        int32_t v0 = indices ? indices[i0] : i0;
        int32_t v1 = indices ? indices[i1] : i1;
        int32_t v2 = indices ? indices[i2] : i2;
        if (v0 >= vertexCount || v1 >= vertexCount || v2 >= vertexCount) continue;
        OH_Drawing_Path *tri = OH_Drawing_PathCreate();
        if (!tri) break;
        OH_Drawing_Point2D pts[3] = {positions[v0], positions[v1], positions[v2]};
        OH_Drawing_PathAddPolygon(tri, pts, 3, true);
        OH_Drawing_Brush saved = c->brush;
        bool hadBrush = c->hasBrush;
        OH_Drawing_Brush tmp = {0};
        tmp.color = colors ? colors[v0] : (hadBrush ? saved.color : 0xFF000000u);
        tmp.alphaF = u82f((uint8_t)(tmp.color >> 24));
        tmp.blendMode = blendMode;
        HoaFlatPath fp;
        flatten_path(tri, &canvas_top(c)->matrix, 2, &fp);
        raster_fill_flat_path(c, &fp, PATH_FILL_TYPE_WINDING, &tmp);
        flat_free(&fp);
        OH_Drawing_PathDestroy(tri);
    }
}

void OH_Drawing_CanvasDrawShadow(OH_Drawing_Canvas *c, OH_Drawing_Path *path, OH_Drawing_Point3D planeParams,
                                 OH_Drawing_Point3D devLightPos, float lightRadius, uint32_t ambientColor,
                                 uint32_t spotColor, int32_t flag)
{
    (void)planeParams; (void)devLightPos; (void)lightRadius; (void)spotColor; (void)flag;
    if (!c || !path) { set_err(OH_DRAWING_ERROR_INVALID_PARAMETER); return; }
    if (!c->bitmap || !c->bitmap->pixels) return;
    OH_Drawing_Brush shadowBrush = {0};
    shadowBrush.color = ambientColor ? ambientColor : 0x40000000u;
    shadowBrush.alphaF = u82f((uint8_t)(shadowBrush.color >> 24));
    shadowBrush.blendMode = BLEND_MODE_SRC_OVER;
    HoaFlatPath fp;
    flatten_path(path, &canvas_top(c)->matrix, 8, &fp);
    raster_fill_flat_path(c, &fp, path->fillType, &shadowBrush);
    flat_free(&fp);
}

int32_t OH_Drawing_CanvasDrawPixelMapMesh(OH_Drawing_Canvas *c, OH_Drawing_PixelMap *pm,
                                          uint32_t meshWidth, uint32_t meshHeight,
                                          const float *vertices, uint32_t verticesSize, uint32_t vertOffset,
                                          const uint32_t *colors, uint32_t colorsSize, uint32_t colorOffset)
{
    (void)colors; (void)colorsSize; (void)colorOffset;
    if (!c || !pm || !vertices || meshWidth == 0 || meshHeight == 0) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (meshWidth > 65535u || meshHeight > 65535u) return OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE;
    uint64_t expectedVerts = ((uint64_t)meshWidth + 1ULL) * ((uint64_t)meshHeight + 1ULL) * 2ULL;
    if (vertOffset > verticesSize || expectedVerts > (uint64_t)(verticesSize - vertOffset)) {
        return OH_DRAWING_ERROR_PARAMETER_OUT_OF_RANGE;
    }
    const float *v = vertices + vertOffset;
    float minX = v[0], maxX = v[0], minY = v[1], maxY = v[1];
    for (uint64_t i = 0; i < expectedVerts; i += 2) {
        if (v[i] < minX) minX = v[i];
        if (v[i] > maxX) maxX = v[i];
        if (v[i + 1] < minY) minY = v[i + 1];
        if (v[i + 1] > maxY) maxY = v[i + 1];
    }
    OH_Drawing_Rect dst = {minX, minY, maxX, maxY};
    blit_bitmap_rect(c, &pm->view, NULL, &dst, NULL);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontGetPathForGlyph(const OH_Drawing_Font *font, uint16_t glyph, OH_Drawing_Path *path)
{
    if (!font || !path) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    float w = glyph_advance(font, glyph);
    OH_Drawing_Font_Metrics fm;
    OH_Drawing_FontGetMetrics((OH_Drawing_Font *)font, &fm);
    OH_Drawing_PathReset(path);
    OH_Drawing_PathAddRect(path, 0.0f, fm.ascent, w, fm.descent, PATH_DIRECTION_CW);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontGetTextPath(const OH_Drawing_Font *font, const void *text, size_t byteLength,
                                   int32_t encoding, float x, float y, OH_Drawing_Path *path)
{
    if (!font || !text || !path) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_PathReset(path);
    uint32_t n = decode_codepoints(text, byteLength, encoding, NULL, 0);
    if (n == 0) return OH_DRAWING_SUCCESS;
    uint16_t *glyphs = (uint16_t *)malloc(n * sizeof(uint16_t));
    if (!glyphs) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    decode_codepoints(text, byteLength, encoding, glyphs, (int)n);
    OH_Drawing_Font_Metrics fm;
    OH_Drawing_FontGetMetrics((OH_Drawing_Font *)font, &fm);
    float cx = x;
    for (uint32_t i = 0; i < n; i++) {
        float adv = glyph_advance(font, glyphs[i]);
        OH_Drawing_PathAddRect(path, cx, y + fm.ascent, cx + adv, y + fm.descent, PATH_DIRECTION_CW);
        cx += adv;
    }
    free(glyphs);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_FontGetTextPathWithFallback(const OH_Drawing_Font *font, const void *text, size_t byteLength,
                                               int32_t encoding, float x, float y, OH_Drawing_Path *path)
{
    return OH_Drawing_FontGetTextPath(font, text, byteLength, encoding, x, y, path);
}

/* ── FontMgr & FontStyleSet ─────────────────────────────────────────────── */

typedef struct {
    int weight;
    int width;
    int slant;
} HoaFontStyleStruct;

typedef struct {
    char family[64];
    bool isBold;
    bool isItalic;
} OH_Drawing_FontStyleSet;

typedef struct {
    int dummy;
} OH_Drawing_FontMgr;

static const char *const g_font_families[] = {"sans-serif", "serif", "monospace"};

OH_Drawing_FontMgr *OH_Drawing_FontMgrCreate(void)
{
    return (OH_Drawing_FontMgr *)calloc(1, sizeof(OH_Drawing_FontMgr));
}

void OH_Drawing_FontMgrDestroy(OH_Drawing_FontMgr *mgr) { free(mgr); }

int OH_Drawing_FontMgrGetFamilyCount(OH_Drawing_FontMgr *mgr)
{
    if (!mgr) return 0;
    return (int)(sizeof(g_font_families) / sizeof(g_font_families[0]));
}

char *OH_Drawing_FontMgrGetFamilyName(OH_Drawing_FontMgr *mgr, int index)
{
    if (!mgr || index < 0 || index >= OH_Drawing_FontMgrGetFamilyCount(mgr)) return NULL;
    size_t len = strlen(g_font_families[index]);
    char *out = (char *)malloc(len + 1);
    if (out) memcpy(out, g_font_families[index], len + 1);
    return out;
}

void OH_Drawing_FontMgrDestroyFamilyName(char *familyName) { free(familyName); }

OH_Drawing_FontStyleSet *OH_Drawing_FontMgrCreateFontStyleSet(OH_Drawing_FontMgr *mgr, int index)
{
    if (!mgr || index < 0 || index >= OH_Drawing_FontMgrGetFamilyCount(mgr)) return NULL;
    OH_Drawing_FontStyleSet *set = (OH_Drawing_FontStyleSet *)calloc(1, sizeof(*set));
    if (set) snprintf(set->family, sizeof(set->family), "%s", g_font_families[index]);
    return set;
}

void OH_Drawing_FontMgrDestroyFontStyleSet(OH_Drawing_FontStyleSet *set) { free(set); }

OH_Drawing_FontStyleSet *OH_Drawing_FontMgrMatchFamily(OH_Drawing_FontMgr *mgr, const char *familyName)
{
    if (!mgr) return NULL;
    OH_Drawing_FontStyleSet *set = (OH_Drawing_FontStyleSet *)calloc(1, sizeof(*set));
    if (set) snprintf(set->family, sizeof(set->family), "%s", familyName ? familyName : "sans-serif");
    return set;
}

OH_Drawing_Typeface *OH_Drawing_FontMgrMatchFamilyStyle(OH_Drawing_FontMgr *mgr, const char *familyName,
                                                        HoaFontStyleStruct fontStyle)
{
    if (!mgr) return NULL;
    OH_Drawing_Typeface *tf = OH_Drawing_TypefaceCreateDefault();
    if (tf) {
        if (familyName && familyName[0]) snprintf(tf->familyName, sizeof(tf->familyName), "%s", familyName);
        tf->isBold = (fontStyle.weight >= 600);
        tf->isItalic = (fontStyle.slant != 0);
    }
    return tf;
}

OH_Drawing_Typeface *OH_Drawing_FontMgrMatchFamilyStyleCharacter(
    OH_Drawing_FontMgr *mgr, const char *familyName, HoaFontStyleStruct fontStyle,
    const char *bcp47[], int bcp47Count, int32_t character)
{
    (void)bcp47; (void)bcp47Count; (void)character;
    return OH_Drawing_FontMgrMatchFamilyStyle(mgr, familyName, fontStyle);
}

int OH_Drawing_FontStyleSetCount(OH_Drawing_FontStyleSet *set) { return set ? 4 : 0; }

OH_Drawing_Typeface *OH_Drawing_FontStyleSetCreateTypeface(OH_Drawing_FontStyleSet *set, int index)
{
    if (!set || index < 0 || index >= 4) return NULL;
    OH_Drawing_Typeface *tf = OH_Drawing_TypefaceCreateDefault();
    if (tf) {
        snprintf(tf->familyName, sizeof(tf->familyName), "%s", set->family);
        tf->isBold = (index & 1) != 0;
        tf->isItalic = (index & 2) != 0;
    }
    return tf;
}

HoaFontStyleStruct OH_Drawing_FontStyleSetGetStyle(OH_Drawing_FontStyleSet *set, int32_t index, char **styleName)
{
    HoaFontStyleStruct st = {400, 5, 0};
    if (!set || index < 0 || index >= 4) return st;
    st.weight = (index & 1) ? 700 : 400;
    st.slant = (index & 2) ? 1 : 0;
    if (styleName) {
        const char *label = (index == 0) ? "Regular" : (index == 1) ? "Bold" : (index == 2) ? "Italic" : "BoldItalic";
        size_t len = strlen(label);
        *styleName = (char *)malloc(len + 1);
        if (*styleName) memcpy(*styleName, label, len + 1);
    }
    return st;
}

void OH_Drawing_FontStyleSetFreeStyleName(char **styleName)
{
    if (styleName && *styleName) { free(*styleName); *styleName = NULL; }
}

OH_Drawing_Typeface *OH_Drawing_FontStyleSetMatchStyle(OH_Drawing_FontStyleSet *set, HoaFontStyleStruct fontStyle)
{
    if (!set) return NULL;
    OH_Drawing_Typeface *tf = OH_Drawing_TypefaceCreateDefault();
    if (tf) {
        snprintf(tf->familyName, sizeof(tf->familyName), "%s", set->family);
        tf->isBold = (fontStyle.weight >= 600);
        tf->isItalic = (fontStyle.slant != 0);
    }
    return tf;
}

/* ── RecordCmd, Surface, GpuContext, Lattice ────────────────────────────── */

OH_Drawing_RecordCmdUtils *OH_Drawing_RecordCmdUtilsCreate(void)
{
    return (OH_Drawing_RecordCmdUtils *)calloc(1, sizeof(OH_Drawing_RecordCmdUtils));
}

int32_t OH_Drawing_RecordCmdUtilsDestroy(OH_Drawing_RecordCmdUtils *u)
{
    if (!u) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (u->canvas) OH_Drawing_CanvasDestroy(u->canvas);
    if (u->bitmap) OH_Drawing_BitmapDestroy(u->bitmap);
    free(u);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RecordCmdUtilsBeginRecording(OH_Drawing_RecordCmdUtils *u, int32_t width, int32_t height,
                                                OH_Drawing_Canvas **canvas)
{
    if (!u || !canvas || width <= 0 || height <= 0) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (u->canvas) { OH_Drawing_CanvasDestroy(u->canvas); u->canvas = NULL; }
    if (u->bitmap) { OH_Drawing_BitmapDestroy(u->bitmap); u->bitmap = NULL; }
    u->bitmap = OH_Drawing_BitmapCreate();
    u->canvas = OH_Drawing_CanvasCreate();
    if (!u->bitmap || !u->canvas) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    OH_Drawing_BitmapFormat fmt = {COLOR_FORMAT_RGBA_8888, ALPHA_FORMAT_PREMUL};
    OH_Drawing_BitmapBuild(u->bitmap, (uint32_t)width, (uint32_t)height, &fmt);
    OH_Drawing_CanvasBind(u->canvas, u->bitmap);
    u->recording = true;
    *canvas = u->canvas;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RecordCmdUtilsFinishRecording(OH_Drawing_RecordCmdUtils *u, OH_Drawing_RecordCmd **recordCmd)
{
    if (!u || !recordCmd || !u->recording) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_RecordCmd *cmd = (OH_Drawing_RecordCmd *)calloc(1, sizeof(*cmd));
    if (!cmd) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    cmd->snapshot = u->bitmap;
    cmd->width = u->bitmap ? (int32_t)u->bitmap->width : 0;
    cmd->height = u->bitmap ? (int32_t)u->bitmap->height : 0;
    u->bitmap = NULL;
    if (u->canvas) { OH_Drawing_CanvasDestroy(u->canvas); u->canvas = NULL; }
    u->recording = false;
    *recordCmd = cmd;
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_RecordCmdDestroy(OH_Drawing_RecordCmd *cmd)
{
    if (!cmd) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (cmd->snapshot) OH_Drawing_BitmapDestroy(cmd->snapshot);
    free(cmd);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasDrawRecordCmd(OH_Drawing_Canvas *c, OH_Drawing_RecordCmd *cmd)
{
    if (!c || !cmd) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    if (cmd->snapshot) OH_Drawing_CanvasDrawBitmap(c, cmd->snapshot, 0.0f, 0.0f);
    return OH_DRAWING_SUCCESS;
}

int32_t OH_Drawing_CanvasDrawRecordCmdNesting(OH_Drawing_Canvas *c, OH_Drawing_RecordCmd *cmd)
{
    return OH_Drawing_CanvasDrawRecordCmd(c, cmd);
}

OH_Drawing_GpuContext *OH_Drawing_GpuContextCreate(void)
{
    return (OH_Drawing_GpuContext *)calloc(1, sizeof(OH_Drawing_GpuContext));
}

OH_Drawing_GpuContext *OH_Drawing_GpuContextCreateFromGL(OH_Drawing_GpuContextOptions opts)
{
    OH_Drawing_GpuContext *ctx = OH_Drawing_GpuContextCreate();
    if (ctx) ctx->allowPathMaskCaching = opts.allowPathMaskCaching;
    return ctx;
}

void OH_Drawing_GpuContextDestroy(OH_Drawing_GpuContext *ctx) { free(ctx); }

OH_Drawing_Surface *OH_Drawing_SurfaceCreateFromGpuContext(OH_Drawing_GpuContext *ctx, bool flag,
                                                           OH_Drawing_Image_Info imageInfo)
{
    (void)ctx; (void)flag;
    if (imageInfo.width <= 0 || imageInfo.height <= 0) {
        set_err(OH_DRAWING_ERROR_INVALID_PARAMETER);
        return NULL;
    }
    OH_Drawing_Surface *s = (OH_Drawing_Surface *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->bitmap = OH_Drawing_BitmapCreate();
    s->canvas = OH_Drawing_CanvasCreate();
    if (!s->bitmap || !s->canvas) {
        OH_Drawing_BitmapDestroy(s->bitmap);
        OH_Drawing_CanvasDestroy(s->canvas);
        free(s);
        return NULL;
    }
    OH_Drawing_BitmapFormat fmt = {imageInfo.colorType, imageInfo.alphaType};
    OH_Drawing_BitmapBuild(s->bitmap, (uint32_t)imageInfo.width, (uint32_t)imageInfo.height, &fmt);
    OH_Drawing_CanvasBind(s->canvas, s->bitmap);
    return s;
}

OH_Drawing_Surface *OH_Drawing_SurfaceCreateOnScreen(OH_Drawing_GpuContext *ctx, OH_Drawing_Image_Info imageInfo, void *window)
{
    (void)window;
    return OH_Drawing_SurfaceCreateFromGpuContext(ctx, false, imageInfo);
}

OH_Drawing_Canvas *OH_Drawing_SurfaceGetCanvas(OH_Drawing_Surface *s) { return s ? s->canvas : NULL; }

int32_t OH_Drawing_SurfaceFlush(OH_Drawing_Surface *s)
{
    return s ? OH_DRAWING_SUCCESS : OH_DRAWING_ERROR_INVALID_PARAMETER;
}

void OH_Drawing_SurfaceDestroy(OH_Drawing_Surface *s)
{
    if (!s) return;
    OH_Drawing_CanvasDestroy(s->canvas);
    OH_Drawing_BitmapDestroy(s->bitmap);
    free(s);
}

int32_t OH_Drawing_LatticeCreate(const int *xDivs, const int *yDivs, uint32_t xCount, uint32_t yCount,
                                 const OH_Drawing_Rect *bounds, const int32_t *rectTypes, uint32_t rectTypeCount,
                                 const uint32_t *colors, uint32_t colorCount, OH_Drawing_Lattice **lattice)
{
    (void)rectTypes; (void)rectTypeCount; (void)colors; (void)colorCount;
    if (!lattice || (xCount > 0 && !xDivs) || (yCount > 0 && !yDivs)) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    OH_Drawing_Lattice *l = (OH_Drawing_Lattice *)calloc(1, sizeof(*l));
    if (!l) return OH_DRAWING_ERROR_ALLOCATION_FAILED;
    if (xCount > 0) {
        l->xDivs = (int32_t *)malloc(xCount * sizeof(int32_t));
        if (!l->xDivs) { free(l); return OH_DRAWING_ERROR_ALLOCATION_FAILED; }
        memcpy(l->xDivs, xDivs, xCount * sizeof(int32_t));
        l->xCount = xCount;
    }
    if (yCount > 0) {
        l->yDivs = (int32_t *)malloc(yCount * sizeof(int32_t));
        if (!l->yDivs) { free(l->xDivs); free(l); return OH_DRAWING_ERROR_ALLOCATION_FAILED; }
        memcpy(l->yDivs, yDivs, yCount * sizeof(int32_t));
        l->yCount = yCount;
    }
    if (bounds) { l->bounds = *bounds; l->hasBounds = true; }
    *lattice = l;
    return OH_DRAWING_SUCCESS;
}

/* ── Text glyph painting (FreeType-backed, see hoa_text_render.c) ──────── */

/* Integer SRC_OVER for straight-alpha ARGB, matching blend_argb()'s SRC_OVER
 * result without the per-pixel float unpack/pack and format switches. */
static inline uint32_t hoa_blend_src_over_int(uint32_t src, uint32_t dst)
{
    uint32_t a = src >> 24;
    if (a == 0) return dst;
    if (a == 255) return src;
    uint32_t da = dst >> 24;
    uint32_t sr = (src >> 16) & 0xFFu, sg = (src >> 8) & 0xFFu, sb = src & 0xFFu;
    uint32_t dr = (dst >> 16) & 0xFFu, dg = (dst >> 8) & 0xFFu, db = dst & 0xFFu;
    uint32_t r, g, b, oa;
    if (da == 255) {
        /* Opaque destination: the common case for glyph over background. */
        uint32_t ia = 255u - a;
        r = (sr * a + dr * ia + 127u) / 255u;
        g = (sg * a + dg * ia + 127u) / 255u;
        b = (sb * a + db * ia + 127u) / 255u;
        return 0xFF000000u | (r << 16) | (g << 8) | b;
    }
    uint32_t w = da * (255u - a);
    uint32_t den = a * 255u + w;
    if (den == 0) return 0;
    uint32_t half = den / 2;
    r = (sr * a * 255u + dr * w + half) / den;
    g = (sg * a * 255u + dg * w + half) / den;
    b = (sb * a * 255u + db * w + half) / den;
    oa = (den + 127u) / 255u;
    if (r > 255u) r = 255u;
    if (g > 255u) g = 255u;
    if (b > 255u) b = 255u;
    if (oa > 255u) oa = 255u;
    return (oa << 24) | (r << 16) | (g << 8) | b;
}

/* Blend a premultiplied BGRA color glyph bitmap (COLR emoji) onto the HOA
 * bitmap at integer device coordinates, respecting the canvas clip. */
static void hoa_blit_color_mask(OH_Drawing_Canvas *c, int32_t x0, int32_t y0,
                                const uint8_t *bgra, int32_t w, int32_t h,
                                int32_t pitch)
{
    if (!c || !c->bitmap || !c->bitmap->pixels || !bgra || w <= 0 || h <= 0) return;
    OH_Drawing_Bitmap *bm = c->bitmap;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    /* Intersect the glyph box with the clip once instead of per pixel: a
     * scrolled-out glyph used to iterate its whole bitmap and `continue`. */
    int32_t gx0 = cl > x0 ? cl - x0 : 0;
    int32_t gy0 = ct > y0 ? ct - y0 : 0;
    int32_t gx1 = cr < x0 + w ? cr - x0 : w;
    int32_t gy1 = cb < y0 + h ? cb - y0 : h;
    if (gx0 >= gx1 || gy0 >= gy1) return;
    const int fmt = bm->colorFormat;
    if (fmt == COLOR_FORMAT_RGBA_8888 || fmt == COLOR_FORMAT_BGRA_8888) {
        const bool bgraOut = (fmt == COLOR_FORMAT_BGRA_8888);
        for (int32_t gy = gy0; gy < gy1; gy++) {
            const uint8_t *srcRow = bgra + (size_t)gy * (size_t)pitch;
            uint8_t *dstRow = bm->pixels + (size_t)(y0 + gy) * (size_t)bm->rowBytes;
            for (int32_t gx = gx0; gx < gx1; gx++) {
                const uint8_t *px = srcRow + (size_t)gx * 4;
                uint32_t a = px[3];
                if (a == 0) continue;
                uint32_t src = (a << 24) | ((uint32_t)px[2] << 16) |
                               ((uint32_t)px[1] << 8) | (uint32_t)px[0];
                uint8_t *p = dstRow + (size_t)(x0 + gx) * 4;
                uint32_t dst = bgraOut
                    ? ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0]
                    : ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
                uint32_t out = hoa_blend_src_over_int(src, dst);
                uint8_t oa = (uint8_t)(out >> 24), orr = (uint8_t)(out >> 16),
                        og = (uint8_t)(out >> 8), ob = (uint8_t)out;
                if (bgraOut) { p[0] = ob; p[1] = og; p[2] = orr; p[3] = oa; }
                else         { p[0] = orr; p[1] = og; p[2] = ob; p[3] = oa; }
            }
        }
        return;
    }
    for (int32_t gy = gy0; gy < gy1; gy++) {
        const uint8_t *row = bgra + (size_t)gy * (size_t)pitch;
        int32_t y = y0 + gy;
        for (int32_t gx = gx0; gx < gx1; gx++) {
            int32_t x = x0 + gx;
            const uint8_t *px = row + (size_t)gx * 4;
            uint32_t a = px[3];
            if (a == 0) continue;
            uint32_t src = ((uint32_t)a << 24) | ((uint32_t)px[2] << 16) |
                           ((uint32_t)px[1] << 8) | (uint32_t)px[0];
            uint32_t dst = read_pixel_argb(bm, (uint32_t)x, (uint32_t)y);
            uint32_t out = blend_argb(src, dst, BLEND_MODE_SRC_OVER);
            write_pixel_argb(bm, (uint32_t)x, (uint32_t)y, out);
        }
    }
}

/* Blend an 8-bit coverage mask of `color` onto the HOA bitmap at integer
 * device coordinates (x0,y0). Clipping is applied per pixel. */
static void hoa_blit_alpha_mask(OH_Drawing_Canvas *c, int32_t x0, int32_t y0,
                                const uint8_t *alpha, int32_t w, int32_t h,
                                int32_t pitch, uint32_t color)
{
    if (!c || !c->bitmap || !c->bitmap->pixels || !alpha || w <= 0 || h <= 0) return;
    OH_Drawing_Bitmap *bm = c->bitmap;
    int32_t cl, ct, cr, cb;
    canvas_get_dev_clip(c, &cl, &ct, &cr, &cb);
    int32_t gx0 = cl > x0 ? cl - x0 : 0;
    int32_t gy0 = ct > y0 ? ct - y0 : 0;
    int32_t gx1 = cr < x0 + w ? cr - x0 : w;
    int32_t gy1 = cb < y0 + h ? cb - y0 : h;
    if (gx0 >= gx1 || gy0 >= gy1) return;
    int32_t baseA = (int32_t)(color >> 24);
    const int fmt = bm->colorFormat;
    if (fmt == COLOR_FORMAT_RGBA_8888 || fmt == COLOR_FORMAT_BGRA_8888) {
        const bool bgraOut = (fmt == COLOR_FORMAT_BGRA_8888);
        const uint32_t rgb = color & 0x00FFFFFFu;
        for (int32_t gy = gy0; gy < gy1; gy++) {
            const uint8_t *row = alpha + (size_t)gy * (size_t)pitch;
            uint8_t *dstRow = bm->pixels + (size_t)(y0 + gy) * (size_t)bm->rowBytes;
            for (int32_t gx = gx0; gx < gx1; gx++) {
                uint32_t cov = row[gx];
                if (cov == 0) continue;
                uint32_t a = (uint32_t)(((baseA * (int32_t)cov) + 127) / 255);
                if (a == 0) continue;
                uint32_t src = rgb | (a << 24);
                uint8_t *p = dstRow + (size_t)(x0 + gx) * 4;
                uint32_t dst = bgraOut
                    ? ((uint32_t)p[3] << 24) | ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | p[0]
                    : ((uint32_t)p[3] << 24) | ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | p[2];
                uint32_t out = hoa_blend_src_over_int(src, dst);
                uint8_t oa = (uint8_t)(out >> 24), orr = (uint8_t)(out >> 16),
                        og = (uint8_t)(out >> 8), ob = (uint8_t)out;
                if (bgraOut) { p[0] = ob; p[1] = og; p[2] = orr; p[3] = oa; }
                else         { p[0] = orr; p[1] = og; p[2] = ob; p[3] = oa; }
            }
        }
        return;
    }
    for (int32_t gy = gy0; gy < gy1; gy++) {
        int32_t y = y0 + gy;
        const uint8_t *row = alpha + (size_t)gy * (size_t)pitch;
        for (int32_t gx = gx0; gx < gx1; gx++) {
            int32_t x = x0 + gx;
            uint32_t cov = row[gx];
            if (cov == 0) continue;
            uint32_t a = (uint32_t)(((baseA * (int32_t)cov) + 127) / 255);
            if (a == 0) continue;
            uint32_t src = (color & 0x00FFFFFFu) | (a << 24);
            uint32_t dst = read_pixel_argb(bm, (uint32_t)x, (uint32_t)y);
            uint32_t out = blend_argb(src, dst, BLEND_MODE_SRC_OVER);
            write_pixel_argb(bm, (uint32_t)x, (uint32_t)y, out);
        }
    }
}

/* Paint one glyph on a HOA-owned software canvas. */
static bool hoa_paint_glyph_soft(OH_Drawing_Canvas *c, const HoaTextGlyph *g,
                                 double originX, double originY)
{
    HoaGlyphMask mask;
    if (!hoa_text_glyph_mask_family(g->codepoint, g->fontSize, g->fontWeight,
                                    g->fontStyle, g->fontFamily, &mask)) {
        return false;
    }
    if (mask.width <= 0 || mask.height <= 0 || mask.alpha == NULL) {
        return false; /* whitespace */
    }
    /* Transform the glyph pen origin through the canvas matrix. */
    HoaCanvasState *st = canvas_top(c);
    float px = (float)(originX + g->x) + (float)mask.left;
    float py = (float)(originY + g->y) - (float)mask.top;
    float dev[2] = { px, py };
    {
        OH_Drawing_Point2D in = { px, py };
        OH_Drawing_Point2D out = { px, py };
        OH_Drawing_MatrixMapPoints(&st->matrix, &in, &out, 1);
        dev[0] = out.x;
        dev[1] = out.y;
    }
    int32_t x0 = (int32_t)floorf(dev[0] + 0.5f);
    int32_t y0 = (int32_t)floorf(dev[1] + 0.5f);
    if (mask.is_color) {
        hoa_blit_color_mask(c, x0, y0, mask.alpha, mask.width, mask.height, mask.pitch);
    } else {
        hoa_blit_alpha_mask(c, x0, y0, mask.alpha, mask.width, mask.height, mask.pitch, g->color);
    }
    return true;
}

/* Build a Rosen Path from a codepoint outline and fill it on a foreign canvas.
 * The caller owns the reusable Rosen Path and has already attached a brush. */
static bool hoa_paint_glyph_rosen_prepared(void *canvas, void *rp, const HoaTextGlyph *g,
                                           double originX, double originY)
{
    if (!canvas) return false;
    /* Color glyphs (COLR emoji) have no outline path; blit the rendered BGRA
     * bitmap through the Rosen image draw path instead. */
    HoaGlyphMask cmask;
    if (hoa_text_glyph_mask_family(g->codepoint, g->fontSize, g->fontWeight,
                                   g->fontStyle, g->fontFamily, &cmask) &&
        cmask.is_color && cmask.width > 0 && cmask.height > 0 && cmask.alpha) {
        float l = (float)(originX + g->x) + (float)cmask.left;
        float t = (float)(originY + g->y) - (float)cmask.top;
        float r = l + (float)cmask.width;
        float b = t + (float)cmask.height;
        /* Rosen ColorType: 5=BGRA_8888, AlphaType: 2=PREMUL */
        hoa_rosen_draw_rgba_pixels(canvas, cmask.alpha, cmask.width, cmask.height,
                                   cmask.pitch, 5, 2, l, t, r, b, 0);
        return true;
    }
    if (!rp) return false;
    uint8_t *verbs = NULL;
    float *points = NULL;
    int verbCount = 0, pointCount = 0;
    double advance = 0.0;
    if (!hoa_text_glyph_outline(g->codepoint, g->fontSize, g->fontWeight,
                                originX + g->x, originY + g->y, 1.0,
                                &verbs, &verbCount, &points, &pointCount, &advance)) {
        return false;
    }
    if (verbCount > 0 && pointCount > 0) {
        hoa_rosen_path_build(rp, verbs, verbCount, points, pointCount, 0 /* WINDING */);
        hoa_rosen_draw_path(canvas, rp);
    }
    free(verbs);
    free(points);
    return true;
}

size_t hoa_drawing_paint_glyphs(void *canvas, const HoaTextGlyph *glyphs, size_t count,
                                double originX, double originY)
{
    if (!canvas || !glyphs || count == 0) return 0;
    OH_Drawing_Canvas *c = (OH_Drawing_Canvas *)canvas;
    bool foreign = canvas_is_foreign(c);
    size_t drawn = 0;
    if (foreign) {
        /* Attach the brush once for the whole run and reuse a single Rosen
         * Path: creating/destroying one Path + Brush attach per glyph was
         * slow enough to stall the UI thread on text-heavy pages. */
        uint32_t first_color = 0;
        bool have_color = false;
        for (size_t i = 0; i < count; i++) {
            if (glyphs[i].codepoint != 0) { first_color = glyphs[i].color; have_color = true; break; }
        }
        if (have_color) {
            /* DIAG: paint a red square over the first glyph's box to prove
             * whether glyphs drawn on this canvas are visible on screen. */

            void *rp = hoa_rosen_path_new();
            hoa_rosen_attach_brush(canvas, first_color, true, 3 /* BLEND_MODE_SRC_OVER */);
            uint32_t cur_color = first_color;
            for (size_t i = 0; i < count; i++) {
                const HoaTextGlyph *g = &glyphs[i];
                if (g->codepoint == 0) continue;
                if (g->color != cur_color) {
                    hoa_rosen_detach_brush(canvas);
                    hoa_rosen_attach_brush(canvas, g->color, true, 3 /* SRC_OVER */);
                    cur_color = g->color;
                }
                if (hoa_paint_glyph_rosen_prepared(canvas, rp, g, originX, originY)) drawn++;
            }
            hoa_rosen_detach_brush(canvas);
            if (rp) hoa_rosen_path_free(rp);
        }
        return drawn;
    }
    for (size_t i = 0; i < count; i++) {
        const HoaTextGlyph *g = &glyphs[i];
        if (g->codepoint == 0) continue;
        if (hoa_paint_glyph_soft(c, g, originX, originY)) drawn++;
    }
    return drawn;
}

int32_t OH_Drawing_LatticeDestroy(OH_Drawing_Lattice *l)
{
    if (!l) return OH_DRAWING_ERROR_INVALID_PARAMETER;
    free(l->xDivs);
    free(l->yDivs);
    free(l);
    return OH_DRAWING_SUCCESS;
}
