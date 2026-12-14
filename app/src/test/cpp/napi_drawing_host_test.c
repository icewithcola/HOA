#define _POSIX_C_SOURCE 200809L

#include <assert.h>
#include <fcntl.h>
#include <limits.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "mock_napi.h"
#include "hoa_deviceinfo_internal.h"

/* ── 1. OH_Drawing_* forward declarations ───────────────────────────────── */

typedef struct OH_Drawing_Canvas OH_Drawing_Canvas;
typedef struct OH_Drawing_Pen OH_Drawing_Pen;
typedef struct OH_Drawing_Brush OH_Drawing_Brush;
typedef struct OH_Drawing_Path OH_Drawing_Path;
typedef struct OH_Drawing_PathIterator OH_Drawing_PathIterator;
typedef struct OH_Drawing_Bitmap OH_Drawing_Bitmap;
typedef struct OH_Drawing_Image OH_Drawing_Image;
typedef struct OH_Drawing_Point OH_Drawing_Point;
typedef struct OH_Drawing_Rect OH_Drawing_Rect;
typedef struct OH_Drawing_Array OH_Drawing_Array;
typedef struct OH_Drawing_RoundRect OH_Drawing_RoundRect;
typedef struct OH_Drawing_Matrix OH_Drawing_Matrix;
typedef struct OH_Drawing_Region OH_Drawing_Region;
typedef struct OH_Drawing_ColorFilter OH_Drawing_ColorFilter;
typedef struct OH_Drawing_MaskFilter OH_Drawing_MaskFilter;
typedef struct OH_Drawing_ImageFilter OH_Drawing_ImageFilter;
typedef struct OH_Drawing_Filter OH_Drawing_Filter;
typedef struct OH_Drawing_ShaderEffect OH_Drawing_ShaderEffect;
typedef struct OH_Drawing_ShadowLayer OH_Drawing_ShadowLayer;
typedef struct OH_Drawing_PathEffect OH_Drawing_PathEffect;
typedef struct OH_Drawing_SamplingOptions OH_Drawing_SamplingOptions;
typedef struct OH_Drawing_Font OH_Drawing_Font;
typedef struct OH_Drawing_Typeface OH_Drawing_Typeface;
typedef struct OH_Drawing_TextBlob OH_Drawing_TextBlob;
typedef struct OH_Drawing_TextBlobBuilder OH_Drawing_TextBlobBuilder;
typedef struct OH_Drawing_FontMgr OH_Drawing_FontMgr;
typedef struct OH_Drawing_FontStyleSet OH_Drawing_FontStyleSet;
typedef struct OH_Drawing_RecordCmdUtils OH_Drawing_RecordCmdUtils;
typedef struct OH_Drawing_RecordCmd OH_Drawing_RecordCmd;
typedef struct OH_Drawing_GpuContext OH_Drawing_GpuContext;
typedef struct OH_Drawing_Surface OH_Drawing_Surface;

typedef struct { float x; float y; } OH_Drawing_Point2D;
typedef OH_Drawing_Point2D OH_Drawing_Corner_Radii;
typedef struct { float x; float y; float z; } OH_Drawing_Point3D;
typedef struct { int32_t width; int32_t height; int32_t colorType; int32_t alphaType; } OH_Drawing_Image_Info;
typedef struct { int32_t colorFormat; int32_t alphaFormat; } OH_Drawing_BitmapFormat;
typedef struct {
    uint32_t flags;
    float top, ascent, descent, bottom, leading;
    float avgCharWidth, maxCharWidth, xMin, xMax, xHeight, capHeight;
    float underlineThickness, underlinePosition, strikeoutThickness, strikeoutPosition;
} OH_Drawing_Font_Metrics;
typedef struct { uint16_t *glyphs; float *pos; char *utf8text; uint32_t *clusters; } OH_Drawing_RunBuffer;
typedef struct { int weight; int width; int slant; } HoaTestFontStyle;

extern int32_t OH_Drawing_ErrorCodeGet(void);
extern void OH_Drawing_ErrorCodeReset(void);
extern uint32_t OH_Drawing_ColorSetArgb(uint32_t a, uint32_t r, uint32_t g, uint32_t b);
extern OH_Drawing_Point *OH_Drawing_PointCreate(float x, float y);
extern void OH_Drawing_PointDestroy(OH_Drawing_Point *);
extern int32_t OH_Drawing_PointGetX(const OH_Drawing_Point *, float *);
extern int32_t OH_Drawing_PointGetY(const OH_Drawing_Point *, float *);
extern int32_t OH_Drawing_PointNegate(OH_Drawing_Point *);
extern int32_t OH_Drawing_PointOffset(OH_Drawing_Point *, float, float);

extern OH_Drawing_Rect *OH_Drawing_RectCreate(float l, float t, float r, float b);
extern void OH_Drawing_RectDestroy(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetLeft(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetTop(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetRight(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetBottom(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetWidth(OH_Drawing_Rect *);
extern float OH_Drawing_RectGetHeight(OH_Drawing_Rect *);
extern bool OH_Drawing_RectIntersect(OH_Drawing_Rect *, const OH_Drawing_Rect *);
extern bool OH_Drawing_RectJoin(OH_Drawing_Rect *, const OH_Drawing_Rect *);
extern int32_t OH_Drawing_RectContains(OH_Drawing_Rect *, OH_Drawing_Rect *, bool *);
extern int32_t OH_Drawing_RectInset(OH_Drawing_Rect *, float, float, float, float);
extern int32_t OH_Drawing_RectOffset(OH_Drawing_Rect *, float, float);
extern int32_t OH_Drawing_RectSort(OH_Drawing_Rect *);
extern OH_Drawing_Array *OH_Drawing_RectCreateArray(size_t size);
extern int32_t OH_Drawing_RectGetArraySize(OH_Drawing_Array *, size_t *);
extern int32_t OH_Drawing_RectGetArrayElement(OH_Drawing_Array *, size_t, OH_Drawing_Rect **);
extern int32_t OH_Drawing_RectDestroyArray(OH_Drawing_Array *);

extern OH_Drawing_RoundRect *OH_Drawing_RoundRectCreate(const OH_Drawing_Rect *, float, float);
extern void OH_Drawing_RoundRectSetCorner(OH_Drawing_RoundRect *, int32_t, OH_Drawing_Corner_Radii);
extern OH_Drawing_Corner_Radii OH_Drawing_RoundRectGetCorner(OH_Drawing_RoundRect *, int32_t);
extern int32_t OH_Drawing_RoundRectOffset(OH_Drawing_RoundRect *, float, float);
extern void OH_Drawing_RoundRectDestroy(OH_Drawing_RoundRect *);

extern OH_Drawing_Matrix *OH_Drawing_MatrixCreate(void);
extern OH_Drawing_Matrix *OH_Drawing_MatrixCopy(const OH_Drawing_Matrix *);
extern void OH_Drawing_MatrixDestroy(OH_Drawing_Matrix *);
extern void OH_Drawing_MatrixPreTranslate(OH_Drawing_Matrix *, float, float);
extern void OH_Drawing_MatrixPostScale(OH_Drawing_Matrix *, float, float, float, float);
extern void OH_Drawing_MatrixPreRotate(OH_Drawing_Matrix *, float, float, float);
extern bool OH_Drawing_MatrixInvert(OH_Drawing_Matrix *, OH_Drawing_Matrix *);
extern void OH_Drawing_MatrixMapPoints(const OH_Drawing_Matrix *, const OH_Drawing_Point2D *, OH_Drawing_Point2D *, int);
extern bool OH_Drawing_MatrixMapRect(const OH_Drawing_Matrix *, const OH_Drawing_Rect *, OH_Drawing_Rect *);
extern bool OH_Drawing_MatrixSetRectToRect(OH_Drawing_Matrix *, const OH_Drawing_Rect *, const OH_Drawing_Rect *, int32_t);
extern bool OH_Drawing_MatrixSetPolyToPoly(OH_Drawing_Matrix *, const OH_Drawing_Point2D *, const OH_Drawing_Point2D *, uint32_t);
extern int32_t OH_Drawing_MatrixIsAffine(const OH_Drawing_Matrix *, bool *);
extern int32_t OH_Drawing_MatrixRectStaysRect(const OH_Drawing_Matrix *, bool *);

extern OH_Drawing_Path *OH_Drawing_PathCreate(void);
extern void OH_Drawing_PathDestroy(OH_Drawing_Path *);
extern void OH_Drawing_PathMoveTo(OH_Drawing_Path *, float, float);
extern void OH_Drawing_PathLineTo(OH_Drawing_Path *, float, float);
extern void OH_Drawing_PathQuadTo(OH_Drawing_Path *, float, float, float, float);
extern void OH_Drawing_PathCubicTo(OH_Drawing_Path *, float, float, float, float, float, float);
extern void OH_Drawing_PathClose(OH_Drawing_Path *);
extern void OH_Drawing_PathAddRect(OH_Drawing_Path *, float, float, float, float, int32_t);
extern void OH_Drawing_PathAddCircle(OH_Drawing_Path *, float, float, float, int32_t);
extern void OH_Drawing_PathGetBounds(OH_Drawing_Path *, OH_Drawing_Rect *);
extern float OH_Drawing_PathGetLength(OH_Drawing_Path *, bool);
extern bool OH_Drawing_PathGetPositionTangent(OH_Drawing_Path *, bool, float, OH_Drawing_Point2D *, OH_Drawing_Point2D *);
extern int32_t OH_Drawing_PathGetSegment(OH_Drawing_Path *, bool, float, float, bool, OH_Drawing_Path *, bool *);
extern bool OH_Drawing_PathContains(OH_Drawing_Path *, float, float);
extern bool OH_Drawing_PathBuildFromSvgString(OH_Drawing_Path *, const char *);
extern int32_t OH_Drawing_PathConvertToSvgString(const OH_Drawing_Path *, char *, size_t *);
extern int32_t OH_Drawing_PathIsRect(OH_Drawing_Path *, OH_Drawing_Rect *, bool *);
extern int32_t OH_Drawing_PathInterpolate(OH_Drawing_Path *, OH_Drawing_Path *, float, bool *, OH_Drawing_Path *);
extern int32_t OH_Drawing_PathIteratorCreate(const OH_Drawing_Path *, OH_Drawing_PathIterator **);
extern int32_t OH_Drawing_PathIteratorHasNext(const OH_Drawing_PathIterator *, bool *);
extern int32_t OH_Drawing_PathIteratorNext(OH_Drawing_PathIterator *, OH_Drawing_Point2D *, uint32_t, uint32_t, int32_t *);
extern int32_t OH_Drawing_PathIteratorDestroy(OH_Drawing_PathIterator *);

extern OH_Drawing_Region *OH_Drawing_RegionCreate(void);
extern void OH_Drawing_RegionDestroy(OH_Drawing_Region *);
extern bool OH_Drawing_RegionSetRect(OH_Drawing_Region *, const OH_Drawing_Rect *);
extern bool OH_Drawing_RegionOp(OH_Drawing_Region *, const OH_Drawing_Region *, int32_t);
extern bool OH_Drawing_RegionContains(OH_Drawing_Region *, int32_t, int32_t);
extern int32_t OH_Drawing_RegionGetBounds(const OH_Drawing_Region *, OH_Drawing_Rect *);
extern int32_t OH_Drawing_RegionIsComplex(const OH_Drawing_Region *, bool *);
extern int32_t OH_Drawing_RegionTranslate(OH_Drawing_Region *, int32_t, int32_t);

extern OH_Drawing_Bitmap *OH_Drawing_BitmapCreate(void);
extern void OH_Drawing_BitmapDestroy(OH_Drawing_Bitmap *);
extern void OH_Drawing_BitmapBuild(OH_Drawing_Bitmap *, uint32_t, uint32_t, const OH_Drawing_BitmapFormat *);
extern uint32_t OH_Drawing_BitmapGetWidth(OH_Drawing_Bitmap *);
extern uint32_t OH_Drawing_BitmapGetHeight(OH_Drawing_Bitmap *);
extern void *OH_Drawing_BitmapGetPixels(OH_Drawing_Bitmap *);
extern bool OH_Drawing_BitmapReadPixels(OH_Drawing_Bitmap *, const OH_Drawing_Image_Info *, void *, size_t, int32_t, int32_t);
extern OH_Drawing_Image *OH_Drawing_ImageCreate(void);
extern void OH_Drawing_ImageDestroy(OH_Drawing_Image *);
extern bool OH_Drawing_ImageBuildFromBitmap(OH_Drawing_Image *, OH_Drawing_Bitmap *);
extern int32_t OH_Drawing_ImageGetWidth(OH_Drawing_Image *);

extern OH_Drawing_Pen *OH_Drawing_PenCreate(void);
extern void OH_Drawing_PenDestroy(OH_Drawing_Pen *);
extern void OH_Drawing_PenSetColor(OH_Drawing_Pen *, uint32_t);
extern void OH_Drawing_PenSetWidth(OH_Drawing_Pen *, float);
extern int32_t OH_Drawing_PenSetColor4f(OH_Drawing_Pen *, float, float, float, float, void *);
extern int32_t OH_Drawing_PenGetRedFloat(OH_Drawing_Pen *, float *);
extern OH_Drawing_Brush *OH_Drawing_BrushCreate(void);
extern void OH_Drawing_BrushDestroy(OH_Drawing_Brush *);
extern void OH_Drawing_BrushSetColor(OH_Drawing_Brush *, uint32_t);
extern void OH_Drawing_BrushSetBlendMode(OH_Drawing_Brush *, int32_t);
extern void OH_Drawing_BrushSetShaderEffect(OH_Drawing_Brush *, OH_Drawing_ShaderEffect *);
extern void OH_Drawing_BrushSetFilter(OH_Drawing_Brush *, OH_Drawing_Filter *);
extern OH_Drawing_Filter *OH_Drawing_FilterCreate(void);
extern void OH_Drawing_FilterDestroy(OH_Drawing_Filter *);
extern void OH_Drawing_FilterSetColorFilter(OH_Drawing_Filter *, OH_Drawing_ColorFilter *);
extern OH_Drawing_ColorFilter *OH_Drawing_ColorFilterCreateLuma(void);
extern void OH_Drawing_ColorFilterDestroy(OH_Drawing_ColorFilter *);
extern OH_Drawing_ShaderEffect *OH_Drawing_ShaderEffectCreateLinearGradientWithLocalMatrix(
    const OH_Drawing_Point2D *, const OH_Drawing_Point2D *, const uint32_t *, const float *, uint32_t, int32_t, const OH_Drawing_Matrix *);
extern void OH_Drawing_ShaderEffectDestroy(OH_Drawing_ShaderEffect *);

extern OH_Drawing_Canvas *OH_Drawing_CanvasCreate(void);
extern void OH_Drawing_CanvasDestroy(OH_Drawing_Canvas *);
extern void OH_Drawing_CanvasBind(OH_Drawing_Canvas *, OH_Drawing_Bitmap *);
extern void OH_Drawing_CanvasClear(OH_Drawing_Canvas *, uint32_t);
extern void OH_Drawing_CanvasSave(OH_Drawing_Canvas *);
extern void OH_Drawing_CanvasSaveLayer(OH_Drawing_Canvas *, const OH_Drawing_Rect *, const OH_Drawing_Brush *);
extern void OH_Drawing_CanvasRestore(OH_Drawing_Canvas *);
extern uint32_t OH_Drawing_CanvasGetSaveCount(OH_Drawing_Canvas *);
extern void OH_Drawing_CanvasTranslate(OH_Drawing_Canvas *, float, float);
extern void OH_Drawing_CanvasClipRect(OH_Drawing_Canvas *, const OH_Drawing_Rect *, int32_t, bool);
extern void OH_Drawing_CanvasGetLocalClipBounds(OH_Drawing_Canvas *, OH_Drawing_Rect *);
extern int32_t OH_Drawing_CanvasQuickRejectRect(OH_Drawing_Canvas *, const OH_Drawing_Rect *, bool *);
extern void OH_Drawing_CanvasAttachBrush(OH_Drawing_Canvas *, const OH_Drawing_Brush *);
extern void OH_Drawing_CanvasDetachBrush(OH_Drawing_Canvas *);
extern void OH_Drawing_CanvasAttachPen(OH_Drawing_Canvas *, const OH_Drawing_Pen *);
extern void OH_Drawing_CanvasDetachPen(OH_Drawing_Canvas *);
extern void OH_Drawing_CanvasDrawRect(OH_Drawing_Canvas *, const OH_Drawing_Rect *);
extern void OH_Drawing_CanvasDrawCircle(OH_Drawing_Canvas *, const OH_Drawing_Point *, float);
extern void OH_Drawing_CanvasDrawLine(OH_Drawing_Canvas *, float, float, float, float);
extern void OH_Drawing_CanvasDrawBitmap(OH_Drawing_Canvas *, const OH_Drawing_Bitmap *, float, float);
extern void OH_Drawing_CanvasDrawVertices(OH_Drawing_Canvas *, int32_t, int32_t, const OH_Drawing_Point2D *, const OH_Drawing_Point2D *, const uint32_t *, int32_t, const uint16_t *, int32_t);
extern int32_t OH_Drawing_CanvasDrawGlyphs(const OH_Drawing_Canvas *, const int *, int, int, const OH_Drawing_Point2D *, int, int, int, const OH_Drawing_Font *);
typedef struct OH_Drawing_PixelMap OH_Drawing_PixelMap;
extern OH_Drawing_PixelMap *OH_Drawing_PixelMapGetFromNativePixelMap(void *);
extern void OH_Drawing_PixelMapDissolve(OH_Drawing_PixelMap *);
extern int32_t OH_Drawing_CanvasDrawPixelMapMesh(OH_Drawing_Canvas *, OH_Drawing_PixelMap *, uint32_t, uint32_t, const float *, uint32_t, uint32_t, const uint32_t *, uint32_t, uint32_t);
extern bool OH_Drawing_CanvasReadPixelsToBitmap(OH_Drawing_Canvas *, OH_Drawing_Bitmap *, int32_t, int32_t);

extern OH_Drawing_Font *OH_Drawing_FontCreate(void);
extern void OH_Drawing_FontDestroy(OH_Drawing_Font *);
extern void OH_Drawing_FontSetTextSize(OH_Drawing_Font *, float);
extern int OH_Drawing_FontCountText(OH_Drawing_Font *, const void *, size_t, int32_t);
extern uint32_t OH_Drawing_FontTextToGlyphs(const OH_Drawing_Font *, const void *, uint32_t, int32_t, uint16_t *, int);
extern int32_t OH_Drawing_FontMeasureText(const OH_Drawing_Font *, const void *, size_t, int32_t, OH_Drawing_Rect *, float *);
extern int32_t OH_Drawing_FontGetPathForGlyph(const OH_Drawing_Font *, uint16_t, OH_Drawing_Path *);
extern OH_Drawing_TextBlob *OH_Drawing_TextBlobCreateFromString(const char *, const OH_Drawing_Font *, int32_t);
extern void OH_Drawing_TextBlobGetBounds(OH_Drawing_TextBlob *, OH_Drawing_Rect *);
extern void OH_Drawing_TextBlobDestroy(OH_Drawing_TextBlob *);
extern OH_Drawing_TextBlobBuilder *OH_Drawing_TextBlobBuilderCreate(void);
extern const OH_Drawing_RunBuffer *OH_Drawing_TextBlobBuilderAllocRunPos(OH_Drawing_TextBlobBuilder *, const OH_Drawing_Font *, int32_t, const OH_Drawing_Rect *);
extern OH_Drawing_TextBlob *OH_Drawing_TextBlobBuilderMake(OH_Drawing_TextBlobBuilder *);
extern void OH_Drawing_TextBlobBuilderDestroy(OH_Drawing_TextBlobBuilder *);
extern OH_Drawing_FontMgr *OH_Drawing_FontMgrCreate(void);
extern void OH_Drawing_FontMgrDestroy(OH_Drawing_FontMgr *);
extern int OH_Drawing_FontMgrGetFamilyCount(OH_Drawing_FontMgr *);
extern char *OH_Drawing_FontMgrGetFamilyName(OH_Drawing_FontMgr *, int);
extern void OH_Drawing_FontMgrDestroyFamilyName(char *);
extern OH_Drawing_RecordCmdUtils *OH_Drawing_RecordCmdUtilsCreate(void);
extern int32_t OH_Drawing_RecordCmdUtilsBeginRecording(OH_Drawing_RecordCmdUtils *, int32_t, int32_t, OH_Drawing_Canvas **);
extern int32_t OH_Drawing_RecordCmdUtilsFinishRecording(OH_Drawing_RecordCmdUtils *, OH_Drawing_RecordCmd **);
extern int32_t OH_Drawing_RecordCmdUtilsDestroy(OH_Drawing_RecordCmdUtils *);
extern int32_t OH_Drawing_RecordCmdDestroy(OH_Drawing_RecordCmd *);
extern int32_t OH_Drawing_CanvasDrawRecordCmd(OH_Drawing_Canvas *, OH_Drawing_RecordCmd *);
extern void *OH_Drawing_CreateFontCollection(void);
extern void OH_Drawing_DestroyFontCollection(void *);
extern void *OH_Drawing_GetFontCollectionGlobalInstance(void);

/* ── 2. NAPI shim module init functions (compiled with HOA_NAPI_DISABLE_AUTOREGISTER) ── */

extern napi_value HoaTest_BatteryModuleInit(napi_env env, napi_value exports);
extern napi_value HoaTest_DisplaySyncModuleInit(napi_env env, napi_value exports);
extern napi_value HoaTest_InputModuleInit(napi_env env, napi_value exports);
extern napi_value HoaTest_AppManagerInit(napi_env env, napi_value exports);
extern napi_value HoaTest_WantAgentInit(napi_env env, napi_value exports);
extern napi_value HoaTest_HidebugInit(napi_env env, napi_value exports);
extern napi_value HoaTest_NetworkInit(napi_env env, napi_value exports);
extern napi_value HoaTest_RadioInit(napi_env env, napi_value exports);
extern napi_value HoaTest_SimInit(napi_env env, napi_value exports);

/* Mock DisplaySoloist backing for napi_display_sync.c host testing */
typedef void (*OH_DisplaySoloist_FrameCallback)(long long timestamp, long long targetTimestamp, void *data);
typedef struct { int32_t min, max, expected; } HoaTestSoloistRange;
struct OH_DisplaySoloist {
    OH_DisplaySoloist_FrameCallback cb;
    void *data;
    int started;
    HoaTestSoloistRange range;
};
static struct OH_DisplaySoloist *g_last_soloist = NULL;

struct OH_DisplaySoloist *OH_DisplaySoloist_Create(int use_exclusive_thread)
{
    (void)use_exclusive_thread;
    g_last_soloist = (struct OH_DisplaySoloist *)calloc(1, sizeof(struct OH_DisplaySoloist));
    return g_last_soloist;
}
int32_t OH_DisplaySoloist_Destroy(struct OH_DisplaySoloist *s) { if (s == g_last_soloist) g_last_soloist = NULL; free(s); return 0; }
static int g_reentrant_start_fire = 0;
int32_t OH_DisplaySoloist_Start(struct OH_DisplaySoloist *s, OH_DisplaySoloist_FrameCallback cb, void *data)
{
    if (!s) return -1;
    s->cb = cb; s->data = data; s->started = 1;
    if (g_reentrant_start_fire && cb) {
        cb(11111111LL, 22222222LL, data);
    }
    return 0;
}
int32_t OH_DisplaySoloist_Stop(struct OH_DisplaySoloist *s) { if (s) s->started = 0; return 0; }
int32_t OH_DisplaySoloist_SetExpectedFrameRateRange(struct OH_DisplaySoloist *s, HoaTestSoloistRange *r)
{
    if (!s || !r) return -1;
    s->range = *r;
    return 0;
}

/* ── 3. DeviceInfo & JSVM forward declarations ──────────────────────────── */
extern const char *OH_GetBrand(void);
extern const char *OH_GetProductModel(void);
extern int OH_GetSdkApiVersion(void);
extern int OH_GetDistributionOSApiVersion(void);
extern int32_t OH_JSVM_Init(const void *options);
extern int32_t OH_JSVM_GetVersion(void *env, uint32_t *result);
typedef struct { const char *apiVersion; const char *engine; const char *version; uint32_t cachedDataVersionTag; } JSVM_VMInfo;
extern int32_t OH_JSVM_GetVMInfo(JSVM_VMInfo *result);
extern int32_t OH_JSVM_OpenHandleScope(void *env, void **result);
extern int32_t OH_JSVM_CloseHandleScope(void *env, void *scope);

/* ── NAPI test helpers ──────────────────────────────────────────────────── */

static napi_value call_prop(napi_env env, napi_value obj, const char *name, size_t argc, napi_value *argv)
{
    napi_value fn = NULL, res = NULL;
    assert(napi_get_named_property(env, obj, name, &fn) == napi_ok);
    assert(fn != NULL && fn->type == napi_function);
    assert(napi_call_function(env, obj, fn, argc, argv, &res) == napi_ok);
    return res;
}

static int32_t prop_i32(napi_env env, napi_value obj, const char *name)
{
    napi_value v = NULL;
    int32_t out = 0;
    assert(napi_get_named_property(env, obj, name, &v) == napi_ok);
    assert(napi_get_value_int32(env, v, &out) == napi_ok);
    return out;
}

static int prop_bool(napi_env env, napi_value obj, const char *name)
{
    napi_value v = NULL;
    int out = 0;
    assert(napi_get_named_property(env, obj, name, &v) == napi_ok);
    assert(napi_get_value_bool(env, v, &out) == napi_ok);
    return out;
}

static void prop_str(napi_env env, napi_value obj, const char *name, char *buf, size_t sz)
{
    napi_value v = NULL;
    assert(napi_get_named_property(env, obj, name, &v) == napi_ok);
    assert(napi_get_value_string_utf8(env, v, buf, sz, NULL) == napi_ok);
}

static int near_f(float a, float b) { return fabsf(a - b) < 1e-3f; }

static void write_file_str(const char *path, const char *content)
{
    FILE *fp = fopen(path, "w");
    assert(fp != NULL);
    fputs(content, fp);
    fclose(fp);
}

/* ── Test Suites ────────────────────────────────────────────────────────── */

static void test_drawing_geometry_and_matrix(void)
{
    OH_Drawing_Point *pt = OH_Drawing_PointCreate(3.0f, 4.0f);
    float x = 0, y = 0;
    assert(OH_Drawing_PointNegate(pt) == 0);
    assert(OH_Drawing_PointOffset(pt, 5.0f, 6.0f) == 0);
    assert(OH_Drawing_PointGetX(pt, &x) == 0 && near_f(x, 2.0f));
    assert(OH_Drawing_PointGetY(pt, &y) == 0 && near_f(y, 2.0f));
    OH_Drawing_PointDestroy(pt);

    OH_Drawing_Rect *r1 = OH_Drawing_RectCreate(10, 10, 50, 40);
    OH_Drawing_Rect *r2 = OH_Drawing_RectCreate(20, 20, 60, 50);
    assert(OH_Drawing_RectGetWidth(r1) == 40.0f && OH_Drawing_RectGetHeight(r1) == 30.0f);
    assert(OH_Drawing_RectIntersect(r1, r2));
    assert(near_f(OH_Drawing_RectGetLeft(r1), 20.0f) && near_f(OH_Drawing_RectGetRight(r1), 50.0f));
    assert(OH_Drawing_RectJoin(r1, r2));
    assert(near_f(OH_Drawing_RectGetRight(r1), 60.0f));
    OH_Drawing_RectInset(r1, 2, 2, 2, 2);
    assert(near_f(OH_Drawing_RectGetLeft(r1), 22.0f));
    bool contains = false;
    OH_Drawing_RectContains(r2, r1, &contains);
    assert(contains);
    OH_Drawing_RectDestroy(r1);
    OH_Drawing_RectDestroy(r2);

    OH_Drawing_Array *arr = OH_Drawing_RectCreateArray(2);
    size_t sz = 0;
    OH_Drawing_Rect *elem = NULL;
    assert(OH_Drawing_RectGetArraySize(arr, &sz) == 0 && sz == 2);
    assert(OH_Drawing_RectGetArrayElement(arr, 1, &elem) == 0 && elem != NULL);
    OH_Drawing_RectDestroyArray(arr);

    OH_Drawing_Matrix *m = OH_Drawing_MatrixCreate();
    OH_Drawing_MatrixPreTranslate(m, 10.0f, 20.0f);
    OH_Drawing_MatrixPostScale(m, 2.0f, 2.0f, 0.0f, 0.0f);
    OH_Drawing_Point2D src = {5.0f, 5.0f}, dst = {0};
    OH_Drawing_MatrixMapPoints(m, &src, &dst, 1);
    assert(near_f(dst.x, 30.0f) && near_f(dst.y, 50.0f));
    OH_Drawing_Matrix *inv = OH_Drawing_MatrixCreate();
    assert(OH_Drawing_MatrixInvert(m, inv));
    OH_Drawing_MatrixMapPoints(inv, &dst, &dst, 1);
    assert(near_f(dst.x, 5.0f) && near_f(dst.y, 5.0f));
    bool affine = false, stays = false;
    assert(OH_Drawing_MatrixIsAffine(m, &affine) == 0 && affine);
    assert(OH_Drawing_MatrixRectStaysRect(m, &stays) == 0 && stays);

    /* PolyToPoly 4-point homography / affine test */
    OH_Drawing_Point2D psrc[4] = {{0, 0}, {10, 0}, {10, 10}, {0, 10}};
    OH_Drawing_Point2D pdst[4] = {{10, 20}, {30, 20}, {30, 40}, {10, 40}};
    assert(OH_Drawing_MatrixSetPolyToPoly(m, psrc, pdst, 4));
    OH_Drawing_MatrixMapPoints(m, psrc, pdst, 4);
    assert(near_f(pdst[2].x, 30.0f) && near_f(pdst[2].y, 40.0f));
    OH_Drawing_MatrixDestroy(m);
    OH_Drawing_MatrixDestroy(inv);
}

static void test_drawing_path_and_region(void)
{
    OH_Drawing_Path *p = OH_Drawing_PathCreate();
    OH_Drawing_PathAddRect(p, 0, 0, 100, 50, 0);
    bool is_rect = false;
    OH_Drawing_Rect *bounds = OH_Drawing_RectCreate(0, 0, 0, 0);
    assert(OH_Drawing_PathIsRect(p, bounds, &is_rect) == 0 && is_rect);
    assert(near_f(OH_Drawing_PathGetLength(p, false), 300.0f));
    assert(OH_Drawing_PathContains(p, 50.0f, 25.0f));
    assert(!OH_Drawing_PathContains(p, 150.0f, 25.0f));

    OH_Drawing_Point2D pos = {0}, tanv = {0};
    assert(OH_Drawing_PathGetPositionTangent(p, false, 125.0f, &pos, &tanv));
    assert(near_f(pos.x, 100.0f) && near_f(pos.y, 25.0f));
    assert(near_f(tanv.x, 0.0f) && near_f(tanv.y, 1.0f));

    OH_Drawing_Path *seg = OH_Drawing_PathCreate();
    bool got_seg = false;
    assert(OH_Drawing_PathGetSegment(p, false, 0.0f, 100.0f, true, seg, &got_seg) == 0 && got_seg);
    assert(near_f(OH_Drawing_PathGetLength(seg, false), 100.0f));
    OH_Drawing_PathDestroy(seg);

    char svg[256];
    size_t svg_sz = sizeof(svg);
    assert(OH_Drawing_PathConvertToSvgString(p, svg, &svg_sz) == 0);
    OH_Drawing_Path *p2 = OH_Drawing_PathCreate();
    assert(OH_Drawing_PathBuildFromSvgString(p2, "M10 10 L30 10 L30 30 Z"));
    assert(OH_Drawing_PathContains(p2, 25.0f, 15.0f));
    OH_Drawing_PathDestroy(p2);

    OH_Drawing_PathIterator *it = NULL;
    bool has_next = false;
    assert(OH_Drawing_PathIteratorCreate(p, &it) == 0);
    assert(OH_Drawing_PathIteratorHasNext(it, &has_next) == 0 && has_next);
    OH_Drawing_Point2D pts[4];
    int32_t verb = -1;
    assert(OH_Drawing_PathIteratorNext(it, pts, 4, 0, &verb) == 0 && verb == 0);
    assert(OH_Drawing_PathIteratorNext(it, pts, 4, UINT32_MAX, &verb) == 26200001);
    assert(OH_Drawing_PathIteratorNext(it, pts, 4, 1, &verb) == 26200001);
    OH_Drawing_PathIteratorDestroy(it);
    OH_Drawing_PathDestroy(p);
    OH_Drawing_RectDestroy(bounds);

    /* Region exact boolean algebra */
    OH_Drawing_Region *ra = OH_Drawing_RegionCreate();
    OH_Drawing_Region *rb = OH_Drawing_RegionCreate();
    OH_Drawing_Rect *rA = OH_Drawing_RectCreate(0, 0, 20, 20);
    OH_Drawing_Rect *rB = OH_Drawing_RectCreate(10, 10, 30, 30);
    assert(OH_Drawing_RegionSetRect(ra, rA));
    assert(OH_Drawing_RegionSetRect(rb, rB));
    assert(OH_Drawing_RegionOp(ra, rb, 0)); /* DIFFERENCE */
    assert(OH_Drawing_RegionContains(ra, 5, 5));
    assert(!OH_Drawing_RegionContains(ra, 15, 15));
    bool is_complex = false;
    assert(OH_Drawing_RegionIsComplex(ra, &is_complex) == 0 && is_complex);
    OH_Drawing_RegionTranslate(ra, 100, 100);
    assert(OH_Drawing_RegionContains(ra, 105, 105));
    OH_Drawing_RectDestroy(rA);
    OH_Drawing_RectDestroy(rB);
    OH_Drawing_RegionDestroy(ra);
    OH_Drawing_RegionDestroy(rb);
}

static void test_drawing_canvas_raster_and_fonts(void)
{
    OH_Drawing_Bitmap *bmp = OH_Drawing_BitmapCreate();
    OH_Drawing_BitmapFormat fmt = {4 /* RGBA_8888 */, 2 /* PREMUL */};
    OH_Drawing_BitmapBuild(bmp, 64, 64, &fmt);
    assert(OH_Drawing_BitmapGetWidth(bmp) == 64 && OH_Drawing_BitmapGetHeight(bmp) == 64);

    OH_Drawing_Canvas *c = OH_Drawing_CanvasCreate();
    OH_Drawing_CanvasBind(c, bmp);
    OH_Drawing_CanvasClear(c, 0xFF000000u);

    /* Save + Clip + Translate + DrawRect */
    OH_Drawing_CanvasSave(c);
    OH_Drawing_Rect *clip = OH_Drawing_RectCreate(10, 10, 30, 30);
    OH_Drawing_CanvasClipRect(c, clip, 1 /* INTERSECT */, false);
    OH_Drawing_Brush *br = OH_Drawing_BrushCreate();
    OH_Drawing_BrushSetColor(br, 0xFFFF0000u); /* red */
    OH_Drawing_CanvasAttachBrush(c, br);
    OH_Drawing_Rect *full = OH_Drawing_RectCreate(0, 0, 64, 64);
    OH_Drawing_CanvasDrawRect(c, full);
    OH_Drawing_CanvasRestore(c);
    assert(OH_Drawing_CanvasGetSaveCount(c) == 1);
    OH_Drawing_RectDestroy(clip);
    OH_Drawing_RectDestroy(full);

    uint8_t *px = (uint8_t *)OH_Drawing_BitmapGetPixels(bmp);
    /* Pixel (5,5) outside clip stays black (R=0,A=255) */
    assert(px[(5 * 64 + 5) * 4 + 0] == 0 && px[(5 * 64 + 5) * 4 + 3] == 255);
    /* Pixel (15,15) inside clip is red (R=255,G=0,B=0,A=255) */
    assert(px[(15 * 64 + 15) * 4 + 0] == 255 && px[(15 * 64 + 15) * 4 + 1] == 0);

    /* LinearGradient + ColorFilter + SaveLayer */
    OH_Drawing_Point2D g0 = {0, 0}, g1 = {40, 0};
    uint32_t gcols[2] = {0xFF000000u, 0xFFFFFFFFu};
    OH_Drawing_ShaderEffect *grad = OH_Drawing_ShaderEffectCreateLinearGradientWithLocalMatrix(
        &g0, &g1, gcols, NULL, 2, 0, NULL);
    OH_Drawing_BrushSetShaderEffect(br, grad);
    OH_Drawing_CanvasAttachBrush(c, br);
    OH_Drawing_Rect *gradR = OH_Drawing_RectCreate(0, 40, 40, 50);
    OH_Drawing_CanvasDrawRect(c, gradR);
    OH_Drawing_RectDestroy(gradR);
    assert(px[(45 * 64 + 39) * 4 + 0] > 200);

    /* SaveLayer with 50% alpha brush over red region */
    OH_Drawing_Brush *lb = OH_Drawing_BrushCreate();
    OH_Drawing_BrushSetColor(lb, 0x80FFFFFFu);
    OH_Drawing_Rect *lbounds = OH_Drawing_RectCreate(30, 0, 50, 20);
    OH_Drawing_CanvasSaveLayer(c, lbounds, lb);
    OH_Drawing_BrushSetShaderEffect(br, NULL);
    OH_Drawing_BrushSetColor(br, 0xFF0000FFu); /* blue */
    OH_Drawing_CanvasAttachBrush(c, br);
    OH_Drawing_CanvasDrawRect(c, lbounds);
    OH_Drawing_CanvasRestore(c);
    OH_Drawing_RectDestroy(lbounds);
    assert(px[(10 * 64 + 40) * 4 + 2] > 100); /* blue blended onto black */

    /* ReadPixels format conversion RGBA_8888 -> BGRA_8888 */
    uint8_t bgra[4] = {0};
    OH_Drawing_Image_Info bgraInfo = {1, 1, 5 /* BGRA_8888 */, 2};
    assert(OH_Drawing_BitmapReadPixels(bmp, &bgraInfo, bgra, 4, 15, 15));
    assert(bgra[0] == 0 && bgra[1] == 0 && bgra[2] == 255 && bgra[3] == 255);

    /* RecordCmd capture & replay */
    OH_Drawing_RecordCmdUtils *rcu = OH_Drawing_RecordCmdUtilsCreate();
    OH_Drawing_Canvas *rcCanvas = NULL;
    OH_Drawing_RecordCmd *rcmd = NULL;
    assert(OH_Drawing_RecordCmdUtilsBeginRecording(rcu, 16, 16, &rcCanvas) == 0);
    OH_Drawing_CanvasClear(rcCanvas, 0xFF00FF00u);
    assert(OH_Drawing_RecordCmdUtilsFinishRecording(rcu, &rcmd) == 0);
    assert(OH_Drawing_CanvasDrawRecordCmd(c, rcmd) == 0);
    assert(px[(2 * 64 + 2) * 4 + 1] == 255);
    OH_Drawing_RecordCmdDestroy(rcmd);
    OH_Drawing_RecordCmdUtilsDestroy(rcu);

    /* Bounds & overflow regression checks on DrawGlyphs and DrawPixelMapMesh */
    OH_Drawing_Font *gfont = OH_Drawing_FontCreate();
    int gids[2] = {1, 2};
    OH_Drawing_Point2D gpos[2] = {{0, 0}, {10, 0}};
    assert(OH_Drawing_CanvasDrawGlyphs(c, gids, 2, 0, gpos, 2, 0, 2, gfont) == 0);
    assert(OH_Drawing_CanvasDrawGlyphs(c, gids, 2, INT_MAX, gpos, 2, 0, 1, gfont) == 401);
    assert(OH_Drawing_CanvasDrawGlyphs(c, gids, 2, 0, gpos, 2, INT_MAX, 1, gfont) == 401);
    OH_Drawing_FontDestroy(gfont);

    int dummy_pm = 0;
    OH_Drawing_PixelMap *pm = OH_Drawing_PixelMapGetFromNativePixelMap(&dummy_pm);
    assert(pm != NULL);
    float mesh_v[8] = {0, 0, 10, 0, 0, 10, 10, 10};
    assert(OH_Drawing_CanvasDrawPixelMapMesh(c, pm, UINT32_MAX, 1, mesh_v, 8, 0, NULL, 0, 0) == 26200001);
    assert(OH_Drawing_CanvasDrawPixelMapMesh(c, pm, 1, 1, mesh_v, 8, UINT32_MAX, NULL, 0, 0) == 26200001);
    assert(OH_Drawing_CanvasDrawPixelMapMesh(c, pm, 1, 1, mesh_v, 8, 0, NULL, 0, 0) == 0);
    OH_Drawing_PixelMapDissolve(pm);

    OH_Drawing_ShaderEffectDestroy(grad);
    OH_Drawing_BrushDestroy(lb);
    OH_Drawing_BrushDestroy(br);
    OH_Drawing_CanvasDestroy(c);
    OH_Drawing_BitmapDestroy(bmp);

    /* Font, TextBlob, FontMgr, FontCollection */
    OH_Drawing_Font *font = OH_Drawing_FontCreate();
    OH_Drawing_FontSetTextSize(font, 20.0f);
    assert(OH_Drawing_FontCountText(font, "Hi!", 3, 0) == 3);
    float tw = 0;
    OH_Drawing_Rect *tbounds = OH_Drawing_RectCreate(0, 0, 0, 0);
    assert(OH_Drawing_FontMeasureText(font, "Hello", 5, 0, tbounds, &tw) == 0 && tw > 0.0f);
    OH_Drawing_TextBlob *tb = OH_Drawing_TextBlobCreateFromString("Hello", font, 0);
    OH_Drawing_TextBlobGetBounds(tb, tbounds);
    assert(OH_Drawing_RectGetRight(tbounds) > 0.0f);
    OH_Drawing_RectDestroy(tbounds);
    OH_Drawing_TextBlobDestroy(tb);

    OH_Drawing_TextBlobBuilder *tbb = OH_Drawing_TextBlobBuilderCreate();
    const OH_Drawing_RunBuffer *rb = OH_Drawing_TextBlobBuilderAllocRunPos(tbb, font, 2, NULL);
    assert(rb != NULL);
    rb->glyphs[0] = 'A'; rb->glyphs[1] = 'B';
    rb->pos[0] = 0; rb->pos[1] = 0; rb->pos[2] = 12; rb->pos[3] = 0;
    OH_Drawing_TextBlob *tb2 = OH_Drawing_TextBlobBuilderMake(tbb);
    assert(tb2 != NULL);
    OH_Drawing_TextBlobDestroy(tb2);
    OH_Drawing_TextBlobBuilderDestroy(tbb);
    OH_Drawing_FontDestroy(font);

    OH_Drawing_FontMgr *fm = OH_Drawing_FontMgrCreate();
    assert(OH_Drawing_FontMgrGetFamilyCount(fm) >= 3);
    char *fname = OH_Drawing_FontMgrGetFamilyName(fm, 0);
    assert(fname != NULL && strcmp(fname, "sans-serif") == 0);
    OH_Drawing_FontMgrDestroyFamilyName(fname);
    OH_Drawing_FontMgrDestroy(fm);

    void *fc = OH_Drawing_CreateFontCollection();
    OH_Drawing_DestroyFontCollection(fc);
    assert(OH_Drawing_GetFontCollectionGlobalInstance() != NULL);
    OH_Drawing_DestroyFontCollection(OH_Drawing_GetFontCollectionGlobalInstance());
}

static int g_frame_cb_count = 0;
static long long g_frame_ts = 0;
static napi_value mock_frame_cb(napi_env env, napi_callback_info info)
{
    size_t argc = 1;
    napi_value argv[1] = {0};
    napi_value ts = NULL;
    int64_t v = 0;
    napi_get_cb_info(env, info, &argc, argv, NULL, NULL);
    assert(argc == 1);
    assert(napi_get_named_property(env, argv[0], "timestamp", &ts) == napi_ok);
    assert(napi_get_value_int64(env, ts, &v) == napi_ok);
    g_frame_cb_count++;
    g_frame_ts = v;
    return NULL;
}

static void test_napi_battery_and_displaysync(void)
{
    /* Battery sysfs fixture */
    char tmp_dir[] = "/tmp/hoa_pwr_XXXXXX";
    assert(mkdtemp(tmp_dir) != NULL);
    char bat_dir[256], usb_dir[256], pfile[320];
    snprintf(bat_dir, sizeof(bat_dir), "%s/BAT0", tmp_dir);
    snprintf(usb_dir, sizeof(usb_dir), "%s/USB", tmp_dir);
    assert(mkdir(bat_dir, 0700) == 0);
    assert(mkdir(usb_dir, 0700) == 0);
    snprintf(pfile, sizeof(pfile), "%s/type", bat_dir); write_file_str(pfile, "Battery\n");
    snprintf(pfile, sizeof(pfile), "%s/capacity", bat_dir); write_file_str(pfile, "72\n");
    snprintf(pfile, sizeof(pfile), "%s/status", bat_dir); write_file_str(pfile, "Charging\n");
    snprintf(pfile, sizeof(pfile), "%s/health", bat_dir); write_file_str(pfile, "Good\n");
    snprintf(pfile, sizeof(pfile), "%s/voltage_now", bat_dir); write_file_str(pfile, "4150000\n");
    snprintf(pfile, sizeof(pfile), "%s/temp", bat_dir); write_file_str(pfile, "315\n");
    snprintf(pfile, sizeof(pfile), "%s/current_now", bat_dir); write_file_str(pfile, "1200000\n");
    snprintf(pfile, sizeof(pfile), "%s/charge_full", bat_dir); write_file_str(pfile, "5000000\n");
    snprintf(pfile, sizeof(pfile), "%s/charge_now", bat_dir); write_file_str(pfile, "3600000\n");
    snprintf(pfile, sizeof(pfile), "%s/technology", bat_dir); write_file_str(pfile, "Li-ion\n");
    snprintf(pfile, sizeof(pfile), "%s/type", usb_dir); write_file_str(pfile, "USB\n");
    snprintf(pfile, sizeof(pfile), "%s/online", usb_dir); write_file_str(pfile, "1\n");
    setenv("HOA_POWER_SUPPLY_DIR", tmp_dir, 1);

    napi_env env = mock_napi_create_env();
    napi_value bat_exp = NULL;
    napi_create_object(env, &bat_exp);
    HoaTest_BatteryModuleInit(env, bat_exp);
    assert(prop_i32(env, bat_exp, "batterySOC") == 72);
    assert(prop_i32(env, bat_exp, "chargingStatus") == 1);
    assert(prop_i32(env, bat_exp, "pluggedType") == 2);
    assert(prop_i32(env, bat_exp, "voltage") == 4150000);
    assert(prop_i32(env, bat_exp, "batteryTemperature") == 315);
    assert(prop_i32(env, bat_exp, "nowCurrent") == 1200);
    assert(prop_i32(env, bat_exp, "batteryCapacityLevel") == 3); /* LEVEL_NORMAL */
    char tech[32];
    prop_str(env, bat_exp, "technology", tech, sizeof(tech));
    assert(strcmp(tech, "Li-ion") == 0);

    /* Live update check */
    snprintf(pfile, sizeof(pfile), "%s/capacity", bat_dir); write_file_str(pfile, "100\n");
    snprintf(pfile, sizeof(pfile), "%s/status", bat_dir); write_file_str(pfile, "Full\n");
    assert(prop_i32(env, bat_exp, "batterySOC") == 100);
    assert(prop_i32(env, bat_exp, "chargingStatus") == 3);
    assert(prop_i32(env, bat_exp, "batteryCapacityLevel") == 1); /* LEVEL_FULL */

    napi_value cfg_args[2];
    napi_create_string_utf8(env, "charging_limit", NAPI_AUTO_LENGTH, &cfg_args[0]);
    napi_create_string_utf8(env, "80", NAPI_AUTO_LENGTH, &cfg_args[1]);
    napi_value r = call_prop(env, bat_exp, "setBatteryConfig", 2, cfg_args);
    int32_t rc = -1;
    assert(napi_get_value_int32(env, r, &rc) == napi_ok && rc == 0);
    r = call_prop(env, bat_exp, "isBatteryConfigSupported", 1, cfg_args);
    int sup = 0;
    assert(napi_get_value_bool(env, r, &sup) == napi_ok && sup == 1);
    r = call_prop(env, bat_exp, "getBatteryConfig", 1, cfg_args);
    char cfgv[32];
    assert(napi_get_value_string_utf8(env, r, cfgv, sizeof(cfgv), NULL) == napi_ok && strcmp(cfgv, "80") == 0);

    unsetenv("HOA_POWER_SUPPLY_DIR");

    /* DisplaySync */
    napi_value ds_exp = NULL;
    napi_create_object(env, &ds_exp);
    HoaTest_DisplaySyncModuleInit(env, ds_exp);
    napi_value ds = call_prop(env, ds_exp, "create", 0, NULL);
    assert(ds != NULL);

    napi_value range = NULL, v30 = NULL, v120 = NULL, v60 = NULL;
    napi_create_object(env, &range);
    napi_create_int32(env, 30, &v30);
    napi_create_int32(env, 120, &v120);
    napi_create_int32(env, 60, &v60);
    napi_set_named_property(env, range, "min", v30);
    napi_set_named_property(env, range, "max", v120);
    napi_set_named_property(env, range, "expected", v60);
    call_prop(env, ds, "setExpectedFrameRateRange", 1, &range);
    assert(g_last_soloist != NULL && g_last_soloist->range.expected == 60);

    napi_value on_args[2];
    napi_create_string_utf8(env, "frame", NAPI_AUTO_LENGTH, &on_args[0]);
    napi_create_function(env, "frameCb", NAPI_AUTO_LENGTH, mock_frame_cb, NULL, &on_args[1]);
    call_prop(env, ds, "on", 2, on_args);
    g_reentrant_start_fire = 1;
    call_prop(env, ds, "start", 0, NULL);
    g_reentrant_start_fire = 0;
    mock_napi_pump(env);
    assert(g_frame_cb_count == 1 && g_frame_ts == 11111111LL);
    assert(g_last_soloist->started == 1);
    g_last_soloist->cb(16666666LL, 33333333LL, g_last_soloist->data);
    mock_napi_pump(env);
    assert(g_frame_cb_count == 2 && g_frame_ts == 16666666LL);
    call_prop(env, ds, "off", 2, on_args);
    call_prop(env, ds, "stop", 0, NULL);
    assert(g_last_soloist->started == 0);

    mock_napi_destroy_env(env);
}

static void test_napi_input_ability_and_platform(void)
{
    napi_env env = mock_napi_create_env();

    /* inputDevice */
    napi_value in_exp = NULL;
    napi_create_object(env, &in_exp);
    HoaTest_InputModuleInit(env, in_exp);
    napi_value p_ids = call_prop(env, in_exp, "getDeviceIds", 0, NULL);
    assert(p_ids->is_promise && p_ids->promise_resolved);
    uint32_t id_len = 0;
    assert(napi_get_array_length(env, p_ids->promise_result, &id_len) == napi_ok && id_len == 1);

    napi_value id0 = NULL;
    napi_create_int32(env, 0, &id0);
    napi_value dev_info = call_prop(env, in_exp, "getDeviceInfoSync", 1, &id0);
    char dname[64];
    prop_str(env, dev_info, "name", dname, sizeof(dname));
    assert(strcmp(dname, "hoa-touchscreen") == 0);

    napi_value keys = NULL, k1 = NULL, k2 = NULL;
    napi_create_array_with_length(env, 2, &keys);
    napi_create_int32(env, 2000, &k1);
    napi_create_int32(env, 2001, &k2);
    napi_set_element(env, keys, 0, k1);
    napi_set_element(env, keys, 1, k2);
    napi_value sk_args[2] = {id0, keys};
    napi_value sup_res = call_prop(env, in_exp, "supportKeysSync", 2, sk_args);
    uint32_t sk_len = 0;
    assert(napi_get_array_length(env, sup_res, &sk_len) == napi_ok && sk_len == 2);

    /* appManager */
    napi_value am_exp = NULL;
    napi_create_object(env, &am_exp);
    HoaTest_AppManagerInit(env, am_exp);
    napi_value p_mem = call_prop(env, am_exp, "getAppMemorySize", 0, NULL);
    int32_t mb = 0;
    assert(p_mem->is_promise && p_mem->promise_resolved);
    assert(napi_get_value_int32(env, p_mem->promise_result, &mb) == napi_ok && mb > 0);
    napi_value p_procs = call_prop(env, am_exp, "getRunningProcessInformation", 0, NULL);
    uint32_t proc_len = 0;
    assert(napi_get_array_length(env, p_procs->promise_result, &proc_len) == napi_ok && proc_len == 1);

    /* wantAgent */
    napi_value wa_exp = NULL;
    napi_create_object(env, &wa_exp);
    HoaTest_WantAgentInit(env, wa_exp);
    napi_value wa_info = NULL, want = NULL, wants = NULL, op_t = NULL, bstr = NULL;
    napi_create_object(env, &wa_info);
    napi_create_object(env, &want);
    napi_create_string_utf8(env, "com.example.demo", NAPI_AUTO_LENGTH, &bstr);
    napi_set_named_property(env, want, "bundleName", bstr);
    napi_create_array_with_length(env, 1, &wants);
    napi_set_element(env, wants, 0, want);
    napi_create_int32(env, 1, &op_t);
    napi_set_named_property(env, wa_info, "wants", wants);
    napi_set_named_property(env, wa_info, "operationType", op_t);
    napi_value p_wa = call_prop(env, wa_exp, "getWantAgent", 1, &wa_info);
    assert(p_wa->is_promise && p_wa->promise_resolved);
    napi_value agent = p_wa->promise_result;
    napi_value p_bn = call_prop(env, wa_exp, "getBundleName", 1, &agent);
    char bbuf[64];
    assert(napi_get_value_string_utf8(env, p_bn->promise_result, bbuf, sizeof(bbuf), NULL) == napi_ok);
    assert(strcmp(bbuf, "com.example.demo") == 0);
    napi_value eq_args[2] = {agent, agent};
    napi_value p_eq = call_prop(env, wa_exp, "equal", 2, eq_args);
    int eqb = 0;
    assert(napi_get_value_bool(env, p_eq->promise_result, &eqb) == napi_ok && eqb == 1);
    call_prop(env, wa_exp, "cancel", 1, &agent);
    napi_value trig_args[2] = {agent, wa_info};
    napi_value p_trig = call_prop(env, wa_exp, "trigger", 2, trig_args);
    assert(p_trig->promise_rejected);

    /* hidebug */
    napi_value hd_exp = NULL;
    napi_create_object(env, &hd_exp);
    HoaTest_HidebugInit(env, hd_exp);
    napi_value pss = call_prop(env, hd_exp, "getPss", 0, NULL);
    int64_t pss_kb = -1;
    assert(pss != NULL && pss->type == napi_bigint);
    assert(napi_get_value_int64(env, pss, &pss_kb) == napi_ok && pss_kb >= 0);
    napi_value nmem = call_prop(env, hd_exp, "getAppNativeMemInfo", 0, NULL);
    assert(nmem != NULL);

    /* network with mock /proc/net/route */
    char route_tmp[] = "/tmp/hoa_route_XXXXXX";
    int rfd = mkstemp(route_tmp);
    assert(rfd >= 0);
    close(rfd);
    write_file_str(route_tmp, "Iface\tDestination\tGateway\nrmnet0\t00000000\t0100000A\n");
    setenv("HOA_PROC_NET_ROUTE", route_tmp, 1);
    napi_value net_exp = NULL;
    napi_create_object(env, &net_exp);
    HoaTest_NetworkInit(env, net_exp);
    napi_value p_net = call_prop(env, net_exp, "getType", 0, NULL);
    char ntype[32];
    prop_str(env, p_net->promise_result, "type", ntype, sizeof(ntype));
    assert(strcmp(ntype, "4g") == 0);
    assert(prop_bool(env, p_net->promise_result, "metered") == 1);
    unsetenv("HOA_PROC_NET_ROUTE");
    unlink(route_tmp);

    mock_napi_destroy_env(env);
}

static void test_deviceinfo_and_jsvm(void)
{
    char shm_tmp[] = "/tmp/hoa_di_shm_XXXXXX";
    int fd = mkstemp(shm_tmp);
    assert(fd >= 0);
    close(fd);
    unlink(shm_tmp);

    setenv("HOA_DEVICEINFO_SHM_PATH", shm_tmp, 1);
    assert(strcmp(OH_GetBrand(), "Kagura") == 0);
    assert(OH_GetSdkApiVersion() == 12);

    /* Write seqlock override into SHM */
    fd = open(shm_tmp, O_RDWR);
    assert(fd >= 0);
    void *base = mmap(NULL, HOA_DEVICEINFO_SHM_TOTAL_SIZE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    assert(base != MAP_FAILED);
    HoaDeviceInfoShmSlot *brand_slot = (HoaDeviceInfoShmSlot *)((uint8_t *)base +
        HOA_DEVICEINFO_SHM_HEADER_SIZE + HOA_DI_BRAND * HOA_DEVICEINFO_SHM_SLOT_SIZE);
    brand_slot->seq += 1;
    brand_slot->overridden = 1;
    snprintf(brand_slot->str_value, HOA_DEVICEINFO_STR_MAX, "CustomBrand");
    brand_slot->seq += 1;

    HoaDeviceInfoShmSlot *sdk_slot = (HoaDeviceInfoShmSlot *)((uint8_t *)base +
        HOA_DEVICEINFO_SHM_HEADER_SIZE + HOA_DI_SDK_API_VERSION * HOA_DEVICEINFO_SHM_SLOT_SIZE);
    sdk_slot->seq += 1;
    sdk_slot->overridden = 1;
    sdk_slot->int_value = 14;
    sdk_slot->seq += 1;

    assert(strcmp(OH_GetBrand(), "CustomBrand") == 0);
    assert(OH_GetSdkApiVersion() == 14);
    munmap(base, HOA_DEVICEINFO_SHM_TOTAL_SIZE);
    close(fd);
    unlink(shm_tmp);
    unsetenv("HOA_DEVICEINFO_SHM_PATH");

    assert(OH_JSVM_Init(NULL) == 0);
    uint32_t ver = 0;
    assert(OH_JSVM_GetVersion(NULL, &ver) == 0 && ver == 1);
    JSVM_VMInfo vm_info = {0};
    assert(OH_JSVM_GetVMInfo(&vm_info) == 0 && vm_info.apiVersion != NULL);
    void *scope = NULL;
    assert(OH_JSVM_OpenHandleScope(NULL, &scope) == 0 && scope != NULL);
    assert(OH_JSVM_CloseHandleScope(NULL, scope) == 0);
}

int main(void)
{
    test_drawing_geometry_and_matrix();
    test_drawing_path_and_region();
    test_drawing_canvas_raster_and_fonts();
    test_napi_battery_and_displaysync();
    test_napi_input_ability_and_platform();
    test_deviceinfo_and_jsvm();
    printf("ALL NAPI_DRAWING_HOST_TESTS PASSED\n");
    return 0;
}
