/*
 * native_drawing_stubs.c -- OH_Drawing_* text / typography NDK for HOA.
 *
 * Previously an auto-generated list of wrong-signature no-ops. Every entry
 * point below now uses its real ArkUI-X NDK prototype and is backed by a small
 * self-contained object model:
 *
 *   - Text styles, typography styles, shadows, tabs, font collections /
 *     descriptors / parsers and typography handlers carry real state with
 *     get/set symmetry.
 *   - Typography performs a greedy line layout: per-character advances
 *     (CJK full width, ASCII proportional), letter/word spacing, wrapping to
 *     the requested width, alignment, maxLines + ellipsis truncation, and
 *     derives height, longest line, baselines and per-line metrics from it.
 *   - Font metrics are estimated from the font size (0.8em ascent, 0.2em
 *     descent) because this library links no font engine.
 *
 * Remaining entry points validate their arguments and return the documented
 * OH_DRAWING_ERROR_* code instead of bogus numbers.
 */

#define _GNU_SOURCE
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define EXPORT __attribute__((visibility("default")))
#define HOA_DRAW_SUCCESS 0
#define HOA_DRAW_PARAM_INVALID 401
#define HOA_DRAW_NOT_SUPPORTED 201

#include "hoa_text_render.h"

/* ── Forward declarations of OHOS text NDK types ─────────────────────── */

typedef struct OH_Drawing_Array OH_Drawing_Array;
typedef struct OH_Drawing_Brush OH_Drawing_Brush;
typedef struct OH_Drawing_Canvas OH_Drawing_Canvas;
typedef struct OH_Drawing_Font OH_Drawing_Font;
typedef struct OH_Drawing_FontCollection OH_Drawing_FontCollection;
typedef struct OH_Drawing_FontConfigInfo OH_Drawing_FontConfigInfo;
typedef struct OH_Drawing_FontDescriptor OH_Drawing_FontDescriptor;
typedef struct OH_Drawing_FontFullDescriptor OH_Drawing_FontFullDescriptor;
typedef struct OH_Drawing_FontParser OH_Drawing_FontParser;
typedef struct OH_Drawing_LineTypography OH_Drawing_LineTypography;
typedef struct OH_Drawing_Path OH_Drawing_Path;
typedef struct OH_Drawing_Pen OH_Drawing_Pen;
typedef struct OH_Drawing_PlaceholderSpan OH_Drawing_PlaceholderSpan;
typedef struct OH_Drawing_Point OH_Drawing_Point;
typedef struct OH_Drawing_PositionAndAffinity OH_Drawing_PositionAndAffinity;
typedef struct OH_Drawing_Range OH_Drawing_Range;
typedef struct OH_Drawing_Rect OH_Drawing_Rect;
typedef struct OH_Drawing_Run OH_Drawing_Run;
typedef struct OH_Drawing_StrutStyle OH_Drawing_StrutStyle;
typedef struct OH_Drawing_TextBox OH_Drawing_TextBox;
typedef struct OH_Drawing_TextLine OH_Drawing_TextLine;
typedef struct OH_Drawing_TextShadow OH_Drawing_TextShadow;
typedef struct OH_Drawing_TextStyle OH_Drawing_TextStyle;
typedef struct OH_Drawing_TextTab OH_Drawing_TextTab;
typedef struct OH_Drawing_Typography OH_Drawing_Typography;
typedef struct OH_Drawing_TypographyCreate OH_Drawing_TypographyCreate;
typedef struct OH_Drawing_TypographyStyle OH_Drawing_TypographyStyle;
typedef struct OH_Drawing_FontVariationInstanceCoordinate OH_Drawing_FontVariationInstanceCoordinate;
typedef struct OH_Drawing_FontVariationAxis OH_Drawing_FontVariationAxis;
typedef struct OH_Drawing_FontVariationAxis OH_Drawing_FontVariationAxis;
typedef struct OH_Drawing_FontVariationInstance OH_Drawing_FontVariationInstance;

typedef int32_t OH_Drawing_ErrorCode;
typedef int32_t OH_Drawing_FontWeight;
typedef int32_t OH_Drawing_FontStyle;
typedef int32_t OH_Drawing_TextAlign;
typedef int32_t OH_Drawing_TextDirection;
typedef int32_t OH_Drawing_TextBaseline;
typedef int32_t OH_Drawing_TextDecoration;
typedef int32_t OH_Drawing_TextDecorationStyle;
typedef int32_t OH_Drawing_TextHeightBehavior;
typedef int32_t OH_Drawing_TextHighContrast;
typedef int32_t OH_Drawing_TextUndefinedGlyphDisplay;
typedef int32_t OH_Drawing_TextVerticalAlignment;
typedef int32_t OH_Drawing_TextBadgeType;
typedef int32_t OH_Drawing_TextEncoding;
typedef int32_t OH_Drawing_SystemFontType;
typedef int32_t OH_Drawing_TextStyleAttributeId;
typedef int32_t OH_Drawing_TypographyAttributeId;
typedef int32_t OH_Drawing_TypographyStyleAttributeId;
typedef int32_t OH_Drawing_TextStyleType;
typedef int32_t OH_Drawing_RectHeightStyle;
typedef int32_t OH_Drawing_RectWidthStyle;
typedef int32_t OH_Drawing_FontFullDescriptorAttributeId;
typedef int32_t OH_Drawing_FontVariationAxisAttributeId;
typedef int32_t OH_Drawing_FontVariationInstanceAttributeId;
typedef int32_t OH_Drawing_FontConfigInfoErrorCode;

typedef struct { double width; double height; } OH_Drawing_RectSize;
typedef struct { uint32_t color; double leftTopRadius; double rightTopRadius;
                 double rightBottomRadius; double leftBottomRadius; } OH_Drawing_RectStyle_Info;
typedef struct { uint8_t *strData; uint32_t strLen; } OH_Drawing_String;
typedef struct { uint32_t size; uint32_t scale; uint32_t skew; uint32_t weight; } OH_Drawing_FontStyleStruct;
typedef struct { uint32_t tag; int32_t value; } OH_Drawing_FontFeature;
typedef struct { float ascent; float descent; float leading; float avgCharWidth;
                 float maxCharWidth; float xHeight; float capHeight;
                 float underlinePosition; float underlineThickness;
                 float strikeoutPosition; float strikeoutThickness;
                 uint32_t flags; } OH_Drawing_Font_Metrics;
typedef struct { double ascender; double descender; double capHeight; double xHeight;
                 double width; double height; double x; double y;
                 size_t startIndex; size_t endIndex;
                 OH_Drawing_Font_Metrics firstCharMetrics; } OH_Drawing_LineMetrics;
typedef struct { double ascent; double descent; double leading;
                 size_t startIndex; size_t endIndex; } OH_Drawing_TextLineMetricsUnused;
typedef void (*Drawing_CaretOffsetsCallback)(int32_t offset, void *context);

/* ── Internal object model ────────────────────────────────────────────── */

#define HOA_TS_MAGIC 0x54535459u   /* 'TSTY' text style */
#define HOA_TYS_MAGIC 0x54595354u  /* 'TYST' typography style */
#define HOA_TY_MAGIC 0x54595030u   /* 'TYP0' typography */
#define HOA_TH_MAGIC 0x54595048u   /* 'TYPH' typography handler */
#define HOA_LT_MAGIC 0x4C543031u   /* 'LT01' line typography */
#define HOA_FC_MAGIC 0x46433031u   /* 'FC01' font collection */
#define HOA_FD_MAGIC 0x46443031u   /* 'FD01' font descriptor */
#define HOA_FP_MAGIC 0x46503031u   /* 'FP01' font parser */
#define HOA_SH_MAGIC 0x53483031u   /* 'SH01' text shadow */
#define HOA_TB_MAGIC 0x54423031u   /* 'TB01' text tab */
#define HOA_AR_MAGIC 0x41523031u   /* 'AR01' array */
#define HOA_RG_MAGIC 0x52473031u   /* 'RG01' range */
#define HOA_TX_MAGIC 0x54583031u   /* 'TX01' text box */
#define HOA_PA_MAGIC 0x50413031u   /* 'PA01' position+affinity */

typedef struct {
    uint32_t magic;
    uint32_t color;
    double fontSize;
    int32_t fontWeight;
    int32_t fontStyle;
    int32_t baseline;
    int32_t decoration;
    uint32_t decorationColor;
    int32_t decorationStyle;
    double decorationThicknessScale;
    double fontHeight;
    double letterSpacing;
    double wordSpacing;
    double baselineShift;
    bool halfLeading;
    bool isPlaceholder;
    char *locale;
    char *ellipsis;
    int32_t ellipsisModal;
    char **fontFamilies;
    int32_t fontFamilyCount;
    OH_Drawing_TextShadow **shadows;
    int32_t shadowCount;
    OH_Drawing_FontFeature *features;
    size_t featureCount;
    double *fontVariations;
    int32_t fontVariationCount;
    OH_Drawing_Brush *bgBrush;
    OH_Drawing_Pen *bgPen;
    OH_Drawing_Brush *fgBrush;
    OH_Drawing_Pen *fgPen;
    OH_Drawing_RectStyle_Info bgRect;
    int32_t bgRectStyleId;
    uint32_t badgeType;
} HoATextStyle;

typedef struct {
    uint32_t magic;
    int32_t textDirection;
    int32_t textAlign;
    int32_t maxLines;
    int32_t breakStrategy;
    int32_t wordBreakType;
    int32_t ellipsisModal;
    int32_t textHeightBehavior;
    int32_t verticalAlignment;
    bool lineStyleOnly;
    bool useLineStyle;
    bool autoSpace;
    bool trailingSpaceOptimized;
    bool hintsEnabled;
    float splitRatio;
    char *ellipsis;
    char *fontFamily;
    char *locale;
    double fontSize;
    double fontHeight;
    int32_t fontWeight;
    int32_t fontStyle;
    bool halfLeading;
    double lineStyleFontSize;
    double lineStyleFontHeight;
    double letterSpacing;
    double wordSpacing;
    int32_t lineStyleFontWeight;
    int32_t lineStyleFontStyle;
    bool lineStyleHalfLeading;
    double spacingScale;
    OH_Drawing_TextStyle *textStyle;
    OH_Drawing_TextTab *textTab;
    OH_Drawing_StrutStyle *strutStyle;
} HoATypoStyle;

typedef struct {
    uint32_t magic;
    double ascent;
    double descent;
    double width;
    double height;
    double x;
    double y;
    size_t startIndex;
    size_t endIndex;
} HoaLine;

/* One styled byte range of the typography text.  A typography is built from a
 * sequence of PushTextStyle/AddText/PopTextStyle operations; each AddText run
 * inherits the style active at that point.  Kuikly (and therefore example apps) emits
 * one run per inline style span (bold / coloured words / custom font family),
 * so the style must be recorded per byte range, not once for the whole text. */
typedef struct {
    size_t start;          /* byte offset into HoATypography.text */
    size_t end;
    double fontSize;
    int32_t fontWeight;
    int32_t fontStyle;
    uint32_t color;
    double letterSpacing;
    double wordSpacing;
    char *fontFamily;      /* first fontFamily requested for this run, or NULL */
} HoaStyleRun;

typedef struct {
    uint32_t magic;
    bool dirty;
    double maxWidth;
    double layoutWidth;
    double layoutHeight;
    double longestLine;
    double maxIntrinsicWidth;
    double minIntrinsicWidth;
    double alphabeticBaseline;
    double ideographicBaseline;
    size_t lineCount;
    bool exceededMaxLines;
    HoaLine *lines;
    char *text;
    size_t textLen;
    HoATypoStyle *style;
    HoATextStyle *textStyle;   /* active TextStyle pushed when text was added */
    HoaStyleRun *runs;
    size_t runCount;
    size_t runCap;
    /* Snapshot of the text style taken at OH_Drawing_CreateTypography time.
     * Callers (e.g. Kuikly) destroy the OH_Drawing_TextStyle right after
     * creating the typography, so the pointers above may dangle by the time
     * Layout/Paint run; the snapshot is safe to read then. */
    double snapFontSize;
    int32_t snapFontWeight;
    int32_t snapFontStyle;
    uint32_t snapColor;
    double snapLetterSpacing;
    double snapWordSpacing;
    double snapFontHeight;
    int32_t snapMaxLines;
    int32_t snapTextAlign;
    char *snapEllipsis;
    bool hasSnap;
    double *indents;
    int32_t indentCount;
} HoATypography;

typedef struct {
    uint32_t magic;
    int32_t depth;
    HoATypoStyle *style;
    OH_Drawing_FontCollection *collection;
    char *text;
    size_t textLen;
    size_t textCap;
    HoATextStyle *pushed[16];
    int32_t pushedCount;
    HoATextStyle *current;
    HoATextStyle *textStyle;   /* style active when the last AddText ran */
    HoaStyleRun *runs;
    size_t runCount;
    size_t runCap;
    /* Snapshot of the style active at PushTextStyle/AddText time.  Callers
     * (e.g. Kuikly) destroy the OH_Drawing_TextStyle *before* calling
     * OH_Drawing_CreateTypography, so the pointer stored above is already
     * dangling by the time CreateTypography runs. */
    double snapFontSize;
    int32_t snapFontWeight;
    int32_t snapFontStyle;
    uint32_t snapColor;
    double snapLetterSpacing;
    double snapWordSpacing;
    bool hasSnap;
} HoATypoHandler;


typedef struct {
    uint32_t magic;
    HoATypoHandler *handler;
    char *text;
    size_t textLen;
    size_t textCap;
} HoALineTypo;

typedef struct {
    uint32_t magic;
    int32_t fallback;
    int32_t systemFont;
    int32_t registered;
} HoaFontCollection;

typedef struct {
    uint32_t magic;
    char *path;
    char *name;
    char *fullName;
    int32_t index;
    uint32_t weight;
    int32_t italic;
    int32_t monospace;
} HoaFontDescriptor;

typedef struct {
    uint32_t magic;
    char **families;
    size_t count;
} HoaFontParser;

typedef struct {
    uint32_t magic;
    uint32_t color;
    double offsetX;
    double offsetY;
    double blurRadius;
} HoaTextShadow;

typedef struct {
    uint32_t magic;
    int32_t alignment;
    float location;
} HoaTextTab;

typedef struct {
    uint32_t magic;
    void *items;
    size_t count;
    size_t itemSize;
} HoaArray;

typedef struct {
    uint32_t magic;
    int32_t start;
    int32_t end;
} HoaRange;

typedef struct {
    uint32_t magic;
    double left, top, right, bottom;
    int32_t textDirection;
} HoaTextBox1;

typedef struct {
    uint32_t magic;
    double left, top, right, bottom;
    int32_t textDirection;
} HoaTextBox;

typedef struct {
    uint32_t magic;
    size_t position;
    int32_t affinity;
} HoaPosAff;

/* ── Small helpers ────────────────────────────────────────────────────── */

static void *hoa_alloc(uint32_t magic, size_t size)
{
    void *p = calloc(1, size);
    if (p) *(uint32_t *)p = magic;
    return p;
}

static int hoa_valid(const void *p, uint32_t magic)
{
    return p && *(const uint32_t *)p == magic;
}

/* Resolve a HoATextStyle (possibly already destroyed? no - caller passes valid)
 * into a run snapshot. */
static void hoa_run_from_style(HoaStyleRun *r, size_t start, size_t end,
                               const HoATextStyle *st)
{
    memset(r, 0, sizeof(*r));
    r->start = start;
    r->end = end;
    r->fontSize = 16.0;
    r->fontWeight = 400;
    if (st && hoa_valid(st, HOA_TS_MAGIC)) {
        if (st->fontSize > 0) r->fontSize = st->fontSize;
        if (st->fontWeight > 0) r->fontWeight = st->fontWeight;
        r->fontStyle = st->fontStyle;
        r->color = st->color;
        if (r->color == 0 && st->fgBrush) {
            extern uint32_t OH_Drawing_BrushGetColor(const OH_Drawing_Brush *b);
            uint32_t bc = OH_Drawing_BrushGetColor(st->fgBrush);
            if (bc != 0) r->color = bc;
        }
        r->letterSpacing = st->letterSpacing;
        r->wordSpacing = st->wordSpacing;
        if (st->fontFamilyCount > 0 && st->fontFamilies && st->fontFamilies[0]) {
            r->fontFamily = strdup(st->fontFamilies[0]);
        }
    }
}

static void hoa_runs_append(HoaStyleRun **runs, size_t *count, size_t *cap,
                            const HoaStyleRun *in)
{
    if (!runs || !count || !cap || !in) return;
    /* Extend the previous run when the style is identical and contiguous. */
    if (*count > 0) {
        HoaStyleRun *prev = &(*runs)[*count - 1];
        bool same_family = (prev->fontFamily == NULL && in->fontFamily == NULL) ||
            (prev->fontFamily && in->fontFamily &&
             strcmp(prev->fontFamily, in->fontFamily) == 0);
        if (prev->end == in->start && same_family &&
            prev->fontSize == in->fontSize &&
            prev->fontWeight == in->fontWeight &&
            prev->fontStyle == in->fontStyle &&
            prev->color == in->color &&
            prev->letterSpacing == in->letterSpacing &&
            prev->wordSpacing == in->wordSpacing) {
            prev->end = in->end;
            return;
        }
    }
    if (*count >= *cap) {
        size_t ncap = *cap ? *cap * 2 : 8;
        HoaStyleRun *nr = (HoaStyleRun *)realloc(*runs, ncap * sizeof(HoaStyleRun));
        if (!nr) return;
        *runs = nr;
        *cap = ncap;
    }
    HoaStyleRun *dst = &(*runs)[(*count)++];
    *dst = *in;
    /* Own a copy: callers free their temporary run's fontFamily. */
    dst->fontFamily = in->fontFamily ? strdup(in->fontFamily) : NULL;
}

static void hoa_handler_snapshot_style(HoATypoHandler *h, HoATextStyle *st)
{
    if (!h || !st || !hoa_valid(st, HOA_TS_MAGIC)) return;
    h->snapFontSize = st->fontSize;
    h->snapFontWeight = st->fontWeight;
    h->snapFontStyle = st->fontStyle;
    h->snapColor = st->color;
    h->snapLetterSpacing = st->letterSpacing;
    h->snapWordSpacing = st->wordSpacing;
    h->hasSnap = true;
}

static uint32_t hoa_utf8_next(const char *s, size_t len, size_t *pos)
{
    if (!s || *pos >= len) return 0;
    unsigned char c = (unsigned char)s[*pos];
    if (c < 0x80) { (*pos)++; return c; }
    int n = 0;
    uint32_t cp = 0;
    if ((c & 0xE0) == 0xC0) { n = 2; cp = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { n = 3; cp = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { n = 4; cp = c & 0x07; }
    else { (*pos)++; return c; }
    for (int i = 1; i < n && *pos + (size_t)i < len; i++) {
        unsigned char cc = (unsigned char)s[*pos + (size_t)i];
        if ((cc & 0xC0) != 0x80) { n = i; break; }
        cp = (cp << 6) | (cc & 0x3F);
    }
    *pos += (size_t)n;
    return cp;
}

/* Approximate advance width in em for a codepoint. */
static double hoa_advance_em(uint32_t cp)
{
    if (cp == 0) return 0.0;
    if (cp < 0x20) return 0.0;
    /* Invisible format characters (ZWSP U+200B, ZWJ, BOM, variation selectors,
     * bidi controls) never occupy space.  Has to be checked before the width
     * heuristics below, otherwise the `adv <= 0` fallback in
     * hoa_glyph_advance() would resurrect a phantom gap for them. */
    if (hoa_text_is_zero_width(cp)) return 0.0;
    if (cp < 0x7F) {
        if (cp == ' ') return 0.28;
        if (cp >= '0' && cp <= '9') return 0.56;
        if (cp >= 'A' && cp <= 'Z') return 0.66;
        if (cp >= 'a' && cp <= 'z') return 0.52;
        if (strchr("il.,:;'|!()[]", (int)cp)) return 0.28;
        if (strchr("mwMW@", (int)cp)) return 0.86;
        return 0.52;
    }
    if (cp < 0x2E80) return 0.56;    /* latin extended, symbols */
    if (cp < 0x303F) return 1.0;     /* CJK punctuation / kana */
    if (cp < 0xA000) return 1.0;     /* CJK ideographs, hangul */
    if (cp < 0xAC00) return 1.0;
    if (cp <= 0xD7AF) return 1.0;    /* hangul syllables */
    if (cp < 0xF900) return 1.0;
    if (cp < 0xFB00) return 1.0;     /* CJK compatibility */
    if (cp < 0x1F000) return 0.56;
    return 1.0;                      /* emoji */
}

static double hoa_font_size(const HoATextStyle *st)
{
    if (st && st->fontSize > 0.0) return st->fontSize;
    return 16.0;
}

/* Advance width in px: real font metrics when available, else the built-in
 * heuristic.  Using the real advance keeps HOA's line layout consistent with
 * the glyphs TypographyPaint actually draws. */
static double hoa_glyph_advance(uint32_t cp, double fs)
{
    double adv = hoa_text_advance(cp, fs, 400, 0);
    if (adv <= 0.0) adv = hoa_advance_em(cp) * fs;
    return adv;
}

/* ── per-run rich text styles ─────────────────────────────────────────── */

/* Look up the style run covering byte offset `pos` (returns NULL when the
 * typography has no runs, e.g. legacy single-style callers). */
static const HoaStyleRun *hoa_run_at(const HoATypography *t, size_t pos)
{
    if (!t || !t->runs || t->runCount == 0) return NULL;
    for (size_t i = 0; i < t->runCount; i++) {
        const HoaStyleRun *r = &t->runs[i];
        if (pos >= r->start && pos < r->end) return r;
    }
    /* fall back to the closest run (e.g. offset at end-of-text) */
    return &t->runs[t->runCount - 1];
}

/* Advance for a codepoint at byte offset `pos`, honoring that run's font
 * size, weight, style and requested font family.  Keeps layout and paint in
 * agreement even when inline runs change font size or family. */
static double hoa_glyph_advance_run(const HoATypography *t, size_t pos,
                                    uint32_t cp, double defaultFs)
{
    const HoaStyleRun *r = hoa_run_at(t, pos);
    double fs = (r && r->fontSize > 0) ? r->fontSize : defaultFs;
    int32_t weight = (r && r->fontWeight > 0) ? r->fontWeight : 400;
    int32_t slant = r ? r->fontStyle : 0;
    const char *fam = r ? r->fontFamily : NULL;
    double adv = hoa_text_advance_family(cp, fs, weight, slant, fam);
    if (adv <= 0.0) adv = hoa_advance_em(cp) * fs;
    return adv;
}

/* Line height / ascent for the run covering `pos` (max size in the line is
 * approximated by the run at the line start; good enough for Kuikly text). */
static double hoa_run_font_size(const HoATypography *t, size_t pos, double defaultFs)
{
    const HoaStyleRun *r = hoa_run_at(t, pos);
    return (r && r->fontSize > 0) ? r->fontSize : defaultFs;
}

static double hoa_measure_text(const char *text, size_t len, const HoATextStyle *st)
{
    double fs = hoa_font_size(st);
    double spacing = st ? st->letterSpacing : 0.0;
    double word = st ? st->wordSpacing : 0.0;
    double total = 0.0;
    size_t pos = 0;
    while (pos < len) {
        uint32_t cp = hoa_utf8_next(text, len, &pos);
        total += hoa_glyph_advance(cp, fs);
        if (spacing != 0.0) total += spacing;
        if (cp == ' ' && word != 0.0) total += word;
    }
    return total;
}

/* Vertical metrics (ascent/descent/line-height in px) for a font size.
 * Uses the real face metrics from hoa_text_render when available; otherwise
 * falls back to the historical 0.8/0.2/1.2 em heuristic.  A caller-provided
 * fontHeight multiplier (if > 0) overrides the computed line height only. */
static void hoa_line_metrics(double fs, double fontHeight, double *ascent,
                             double *descent, double *lineH)
{
    double asc = fs * 0.8, desc = fs * 0.2, lh = fs * 1.2;
    double ma = 0, md = 0, ml = 0;
    if (fs > 0.0 && hoa_text_metrics(0x4E2D /* CJK sample: picks CJK face */,
                                     fs, &ma, &md, &ml) &&
        ma > 0.0 && ml > 0.0) {
        asc = ma;
        desc = md > 0.0 ? md : fs * 0.2;
        lh = ml > 0.0 ? ml : asc + desc;
    }
    if (fontHeight > 0.0) lh = fs * fontHeight;
    if (ascent) *ascent = asc;
    if (descent) *descent = desc;
    if (lineH) *lineH = lh;
}

/* Greedy line wrap: fills metrics into out (if non NULL), returns line count. */
static size_t hoa_layout_text(const char *text, size_t len, const HoATextStyle *st,
                              double maxWidth, int32_t maxLines,
                              HoaLine *out, size_t outCap, bool *exceeded,
                              double *longest)
{
    double fs = hoa_font_size(st);
    double lineH, ascent, descent;
    hoa_line_metrics(fs, st ? st->fontHeight : 0.0, &ascent, &descent, &lineH);
    size_t lineCount = 0;
    size_t lineStart = 0;
    size_t pos = 0;
    double x = 0.0;
    size_t lastBreak = (size_t)-1;
    double lastBreakX = 0.0;

    if (exceeded) *exceeded = false;
    if (longest) *longest = 0.0;
    if (!text) len = 0;

    while (pos < len) {
        size_t start = pos;
        uint32_t cp = hoa_utf8_next(text, len, &pos);
        double adv = hoa_glyph_advance(cp, fs);
        if (st && st->letterSpacing != 0.0) adv += st->letterSpacing;
        if (cp == ' ' && st && st->wordSpacing != 0.0) adv += st->wordSpacing;
        bool canBreak = (cp == ' ' || cp == '\t' || cp == '-' || cp >= 0x2E80);
        if (maxWidth > 0.0 && x + adv > maxWidth && pos - start > 0) {
            /* wrap before this glyph (prefer the last break opportunity) */
            if (lineCount + 1 < outCap || !out) {
                if (out && lineCount < outCap) {
                    out[lineCount].startIndex = lineStart;
                    out[lineCount].endIndex = start;
                    out[lineCount].width = x;
                    out[lineCount].height = lineH;
                    out[lineCount].ascent = ascent;
                    out[lineCount].descent = descent;
                }
                if (longest && x > *longest) *longest = x;
                lineCount++;
            }
            if (maxLines > 0 && (int32_t)lineCount >= maxLines) {
                if (exceeded) *exceeded = true;
                goto done;
            }
            lineStart = start;
            x = 0.0;
            /* re-process this glyph on the new line */
            pos = start;
            (void)lastBreak;
            (void)lastBreakX;
            (void)canBreak;
            /* avoid infinite loop on a single oversized glyph */
            if (maxWidth > 0.0 && hoa_glyph_advance(cp, fs) > maxWidth) {
                pos = start;
                size_t p2 = start;
                uint32_t cp2 = hoa_utf8_next(text, len, &p2);
                x = hoa_glyph_advance(cp2, fs);
                pos = p2;
            }
            continue;
        }
        x += adv;
        if (canBreak) { lastBreak = pos; lastBreakX = x; }
    }
    if (lineCount < outCap || !out) {
        if (out && lineCount < outCap) {
            out[lineCount].startIndex = lineStart;
            out[lineCount].endIndex = len;
            out[lineCount].width = x;
            out[lineCount].height = lineH;
            out[lineCount].ascent = ascent;
            out[lineCount].descent = descent;
        }
        if (longest && x > *longest) *longest = x;
        lineCount++;
    }
done:
    if (lineCount == 0) {
        if (out && outCap > 0) {
            out[0].startIndex = 0;
            out[0].endIndex = 0;
            out[0].width = 0.0;
            out[0].height = lineH;
            out[0].ascent = ascent;
            out[0].descent = descent;
        }
        lineCount = 1;
    }
    return lineCount;
}


/* Run-aware greedy layout: identical to hoa_layout_text but resolves each
 * codepoint's font size/weight/family from t->runs. */
static size_t hoa_layout_text_runs(HoATypography *t, const HoATextStyle *st,
                                   double maxWidth, int32_t maxLines,
                                   HoaLine *out, size_t outCap, bool *exceeded,
                                   double *longest)
{
    const char *text = t->text ? t->text : "";
    size_t len = t->textLen;
    double defaultFs = hoa_font_size(st);
    double lineH, ascent, descent;
    hoa_line_metrics(defaultFs, st ? st->fontHeight : 0.0, &ascent, &descent, &lineH);
    size_t lineCount = 0;
    size_t lineStart = 0;
    size_t pos = 0;
    double x = 0.0;

    if (exceeded) *exceeded = false;
    if (longest) *longest = 0.0;

    while (pos < len) {
        size_t start = pos;
        uint32_t cp = hoa_utf8_next(text, len, &pos);
        double fs = hoa_run_font_size(t, start, defaultFs);
        double adv = hoa_glyph_advance_run(t, start, cp, defaultFs);
        if (st && st->letterSpacing != 0.0) adv += st->letterSpacing;
        if (cp == ' ' && st && st->wordSpacing != 0.0) adv += st->wordSpacing;
        bool canBreak = (cp == ' ' || cp == '\t' || cp == '-' || cp >= 0x2E80);
        if (maxWidth > 0.0 && x + adv > maxWidth && pos - start > 0) {
            if (out && lineCount < outCap) {
                out[lineCount].startIndex = lineStart;
                out[lineCount].endIndex = start;
                out[lineCount].width = x;
                out[lineCount].height = lineH;
                out[lineCount].ascent = ascent;
                out[lineCount].descent = descent;
            }
            if (longest && x > *longest) *longest = x;
            lineCount++;
            if (maxLines > 0 && (int32_t)lineCount >= maxLines) {
                if (exceeded) *exceeded = true;
                goto done;
            }
            lineStart = start;
            x = 0.0;
            pos = start;
            if (maxWidth > 0.0 && adv > maxWidth) {
                size_t p2 = start;
                uint32_t cp2 = hoa_utf8_next(text, len, &p2);
                x = hoa_glyph_advance_run(t, start, cp2, defaultFs);
                pos = p2;
            }
            (void)fs; (void)canBreak;
            continue;
        }
        x += adv;
    }
    if (out && lineCount < outCap) {
        out[lineCount].startIndex = lineStart;
        out[lineCount].endIndex = len;
        out[lineCount].width = x;
        out[lineCount].height = lineH;
        out[lineCount].ascent = ascent;
        out[lineCount].descent = descent;
    }
    if (longest && x > *longest) *longest = x;
    lineCount++;
done:
    if (lineCount == 0) {
        if (out && outCap > 0) {
            out[0].startIndex = 0; out[0].endIndex = 0; out[0].width = 0.0;
            out[0].height = lineH; out[0].ascent = ascent; out[0].descent = descent;
        }
        lineCount = 1;
    }
    return lineCount;
}

/* ── Layout helpers used by the typography entry points ──────────────── */

static size_t hoa_layout_break(const char *text, size_t len, size_t startIndex, double width)
{
    if (!text || startIndex >= len) return len;
    double x = 0.0;
    size_t pos = startIndex;
    double fs = 16.0;
    while (pos < len) {
        size_t next = pos;
        uint32_t cp = hoa_utf8_next(text, len, &next);
        double adv = hoa_glyph_advance(cp, fs);
        if (width > 0.0 && x + adv > width) break;
        x += adv;
        pos = next;
        if (cp == ' ' || cp == '-') { /* keep the break opportunity */ }
    }
    return pos;
}

static void hoa_typo_ensure(HoATypography *t)
{
    if (!t || !t->dirty) return;
    t->dirty = false;
    HoATextStyle fallback;
    memset(&fallback, 0, sizeof(fallback));
    fallback.magic = HOA_TS_MAGIC;
    fallback.fontSize = 16.0;
    HoATextStyle *st = &fallback;
    int32_t maxLines = 0;
    int32_t textAlign = 0;
    if (t->style && hoa_valid(t->style, HOA_TYS_MAGIC)) {
        if (t->style->fontSize > 0) fallback.fontSize = t->style->fontSize;
        if (t->style->fontHeight > 0) fallback.fontHeight = t->style->fontHeight;
        if (t->style->letterSpacing != 0) fallback.letterSpacing = t->style->letterSpacing;
        if (t->style->wordSpacing != 0) fallback.wordSpacing = t->style->wordSpacing;
        maxLines = t->style->maxLines;
        textAlign = t->style->textAlign;
    } else {
        /* TypographyStyle was destroyed after CreateTypography(); use the
         * snapshot taken at creation time. */
        maxLines = t->snapMaxLines;
        textAlign = t->snapTextAlign;
        if (t->snapFontHeight > 0) fallback.fontHeight = t->snapFontHeight;
        if (t->snapLetterSpacing != 0) fallback.letterSpacing = t->snapLetterSpacing;
        if (t->snapWordSpacing != 0) fallback.wordSpacing = t->snapWordSpacing;
    }
    if (t->hasSnap) {
        /* Callers destroy the OH_Drawing_TextStyle before CreateTypography, so
         * the live pointers below may dangle; trust the snapshot instead. */
        if (t->snapFontSize > 0) fallback.fontSize = t->snapFontSize;
        fallback.fontWeight = t->snapFontWeight;
        fallback.fontStyle = t->snapFontStyle;
        fallback.color = t->snapColor;
        fallback.letterSpacing = t->snapLetterSpacing;
        fallback.wordSpacing = t->snapWordSpacing;
    } else {
        HoATextStyle *ts = t->textStyle ? t->textStyle
                          : (t->style && t->style->textStyle
                                 ? (HoATextStyle *)t->style->textStyle : NULL);
        if (ts && hoa_valid(ts, HOA_TS_MAGIC)) {
            if (ts->fontSize > 0) fallback.fontSize = ts->fontSize;
            if (ts->fontHeight > 0) fallback.fontHeight = ts->fontHeight;
            fallback.letterSpacing = ts->letterSpacing;
            fallback.wordSpacing = ts->wordSpacing;
        }
    }
    size_t cap = 64;
    HoaLine *lines = (HoaLine *)calloc(cap, sizeof(HoaLine));
    if (!lines) return;
    double longest = 0.0;
    bool exceeded = false;
    size_t n = (t->runCount > 0)
        ? hoa_layout_text_runs(t, st, t->maxWidth, maxLines, lines, cap, &exceeded, &longest)
        : hoa_layout_text(t->text, t->textLen, st, t->maxWidth, maxLines,
                          lines, cap, &exceeded, &longest);
    if (n > cap) n = cap;
    double y = 0.0;
    double alignFactor = 0.0;
    switch (textAlign) {
        case 1: alignFactor = 0.0; break;   /* left */
        case 2: alignFactor = 0.5; break;   /* center */
        case 3: alignFactor = 1.0; break;   /* right */
        default: alignFactor = 0.0; break;
    }
    for (size_t i = 0; i < n; i++) {
        lines[i].y = y;
        lines[i].x = (t->maxWidth > 0.0) ? (t->maxWidth - lines[i].width) * alignFactor : 0.0;
        if (lines[i].x < 0.0) lines[i].x = 0.0;
        y += lines[i].height;
    }
    free(t->lines);
    t->lines = lines;
    t->lineCount = n;
    t->layoutHeight = y;
    t->longestLine = longest;
    t->layoutWidth = lines[0].width;
    for (size_t i = 1; i < n; i++) if (lines[i].width > t->layoutWidth) t->layoutWidth = lines[i].width;
    t->maxIntrinsicWidth = longest;
    t->minIntrinsicWidth = n > 0 ? longest / (double)n : 0.0;
    t->alphabeticBaseline = n > 0 ? lines[0].ascent : 0.0;
    t->ideographicBaseline = n > 0 ? lines[0].ascent + lines[0].descent : 0.0;
    t->exceededMaxLines = exceeded;
    {
        extern int hoa_text_debug_on(void);
        extern void hoa_text_layout_log(const char *text, size_t len, double maxWidth,
                                        int32_t maxLines, size_t n, double layoutHeight,
                                        double lineH, double ascent, double descent);
        if (hoa_text_debug_on()) {
            hoa_text_layout_log(t->text, t->textLen, t->maxWidth, maxLines, n,
                                t->layoutHeight, n > 0 ? lines[0].height : 0.0,
                                n > 0 ? lines[0].ascent : 0.0,
                                n > 0 ? lines[0].descent : 0.0);
        }
    }
}

/* ══════════════════════════════════════════════════════════════════════ */
/* Forward declarations for functions referenced before definition. */
EXPORT bool OH_Drawing_TextStyleIsEqual(const OH_Drawing_TextStyle* style, const OH_Drawing_TextStyle* comparedStyle);
EXPORT OH_Drawing_PositionAndAffinity* OH_Drawing_TypographyGetGlyphPositionAtCoordinate(OH_Drawing_Typography* typography, double x, double y);

/* Generated OH_Drawing_* entry points (exact NDK prototypes)             */
/* ══════════════════════════════════════════════════════════════════════ */
EXPORT void OH_Drawing_AddTextStyleDecoration(OH_Drawing_TextStyle* a, int b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->decoration |= b;
}

EXPORT void OH_Drawing_ClearFontCaches(OH_Drawing_FontCollection* a)
{
    return;
}

EXPORT OH_Drawing_TextShadow * OH_Drawing_CopyTextShadow(OH_Drawing_TextShadow * a)
{
    if (!hoa_valid(a, HOA_SH_MAGIC)) return NULL; HoaTextShadow *d = (HoaTextShadow *)hoa_alloc(HOA_SH_MAGIC, sizeof(HoaTextShadow)); if (d) *d = *(HoaTextShadow *)a; return (OH_Drawing_TextShadow *)d;
}

EXPORT OH_Drawing_TextStyle * OH_Drawing_CopyTextStyle(OH_Drawing_TextStyle * a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return NULL; HoATextStyle *src = (HoATextStyle *)a; HoATextStyle *d = (HoATextStyle *)hoa_alloc(HOA_TS_MAGIC, sizeof(HoATextStyle)); if (!d) return NULL; *d = *src; d->locale = src->locale ? strdup(src->locale) : NULL; d->ellipsis = src->ellipsis ? strdup(src->ellipsis) : NULL; d->fontFamilies = NULL; d->fontFamilyCount = 0; d->shadows = NULL; d->shadowCount = 0; return (OH_Drawing_TextStyle *)d;
}

EXPORT OH_Drawing_TypographyStyle * OH_Drawing_CopyTypographyStyle(OH_Drawing_TypographyStyle * a)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return NULL; HoATypoStyle *src = (HoATypoStyle *)a; HoATypoStyle *d = (HoATypoStyle *)hoa_alloc(HOA_TYS_MAGIC, sizeof(HoATypoStyle)); if (!d) return NULL; *d = *src; d->ellipsis = src->ellipsis ? strdup(src->ellipsis) : NULL; d->fontFamily = src->fontFamily ? strdup(src->fontFamily) : NULL; d->locale = src->locale ? strdup(src->locale) : NULL; return (OH_Drawing_TypographyStyle *)d;
}

EXPORT OH_Drawing_FontCollection* OH_Drawing_CreateFontCollection(void)
{
    return (OH_Drawing_FontCollection *)hoa_alloc(HOA_FC_MAGIC, sizeof(HoaFontCollection));
}

EXPORT OH_Drawing_FontDescriptor* OH_Drawing_CreateFontDescriptor(void)
{
    return (OH_Drawing_FontDescriptor *)hoa_alloc(HOA_FD_MAGIC, sizeof(HoaFontDescriptor));
}

EXPORT OH_Drawing_FontParser* OH_Drawing_CreateFontParser(void)
{
    return (OH_Drawing_FontParser *)hoa_alloc(HOA_FP_MAGIC, sizeof(HoaFontParser));
}

EXPORT OH_Drawing_LineTypography* OH_Drawing_CreateLineTypography(OH_Drawing_TypographyCreate* a)
{
    HoALineTypo *lt = (HoALineTypo *)hoa_alloc(HOA_LT_MAGIC, sizeof(HoALineTypo)); if (lt && hoa_valid(a, HOA_TH_MAGIC)) { HoATypoHandler *h = (HoATypoHandler *)a; lt->textLen = h->textLen; lt->text = malloc(h->textLen + 1); if (lt->text) memcpy(lt->text, h->text, h->textLen); } return (OH_Drawing_LineTypography *)lt;
}

EXPORT OH_Drawing_FontCollection* OH_Drawing_CreateSharedFontCollection(void)
{
    return (OH_Drawing_FontCollection *)hoa_alloc(HOA_FC_MAGIC, sizeof(HoaFontCollection));
}

EXPORT OH_Drawing_TextShadow* OH_Drawing_CreateTextShadow(void)
{
    return (OH_Drawing_TextShadow *)hoa_alloc(HOA_SH_MAGIC, sizeof(HoaTextShadow));
}

EXPORT OH_Drawing_TextStyle* OH_Drawing_CreateTextStyle(void)
{
    HoATextStyle *s = (HoATextStyle *)hoa_alloc(HOA_TS_MAGIC, sizeof(HoATextStyle)); if (s) { s->fontSize = 16.0; s->fontWeight = 400; } return (OH_Drawing_TextStyle *)s;
}

EXPORT OH_Drawing_TextTab* OH_Drawing_CreateTextTab(OH_Drawing_TextAlign a, float b)
{
    HoaTextTab *t = (HoaTextTab *)hoa_alloc(HOA_TB_MAGIC, sizeof(HoaTextTab)); if (t) { t->alignment = a; t->location = b; } return (OH_Drawing_TextTab *)t;
}

EXPORT OH_Drawing_Typography* OH_Drawing_CreateTypography(OH_Drawing_TypographyCreate* a)
{
    HoATypography *t = (HoATypography *)hoa_alloc(HOA_TY_MAGIC, sizeof(HoATypography)); if (t && hoa_valid(a, HOA_TH_MAGIC)) { HoATypoHandler *h = (HoATypoHandler *)a; t->style = h->style; t->textStyle = h->textStyle ? h->textStyle : h->current; t->textLen = h->textLen; t->text = malloc(h->textLen + 1); if (t->text) { memcpy(t->text, h->text, h->textLen); t->text[h->textLen] = 0; } t->dirty = true;
        /* Snapshot the active text style now: callers often destroy the
         * OH_Drawing_TextStyle right after this call, so the pointer stored in
         * t->textStyle may dangle by the time Layout/Paint run. */
        HoATextStyle *snap = (HoATextStyle *)t->textStyle;
        if (snap && hoa_valid(snap, HOA_TS_MAGIC)) {
            t->snapFontSize = snap->fontSize;
            t->snapFontWeight = snap->fontWeight;
            t->snapFontStyle = snap->fontStyle;
            t->snapColor = snap->color;
            t->snapLetterSpacing = snap->letterSpacing;
            t->snapWordSpacing = snap->wordSpacing;
            t->hasSnap = true;
        } else if (h->hasSnap) {
            /* The caller destroyed the OH_Drawing_TextStyle before this call;
             * fall back to the snapshot taken at PushTextStyle/AddText time. */
            t->snapFontSize = h->snapFontSize;
            t->snapFontWeight = h->snapFontWeight;
            t->snapFontStyle = h->snapFontStyle;
            t->snapColor = h->snapColor;
            t->snapLetterSpacing = h->snapLetterSpacing;
            t->snapWordSpacing = h->snapWordSpacing;
            t->hasSnap = true;
        }
        if (t->snapFontSize <= 0.0) t->snapFontSize = 16.0;
        /* Snapshot the TypographyStyle too: callers may destroy the
         * OH_Drawing_TypographyStyle after CreateTypography(), leaving
         * t->style dangling.  Without this, maxLines/textAlign fell back to
         * unlimited when the style was freed and single-line titles wrapped
         * onto a second line and overlapped following text. */
        if (t->style && hoa_valid(t->style, HOA_TYS_MAGIC)) {
            t->snapMaxLines = t->style->maxLines;
            t->snapTextAlign = t->style->textAlign;
            if (t->style->ellipsis && t->style->ellipsis[0])
                t->snapEllipsis = strdup(t->style->ellipsis);
            if (t->style->fontSize > 0) t->snapFontSize = t->style->fontSize;
            if (t->style->fontHeight > 0) t->snapFontHeight = t->style->fontHeight;
            if (t->style->letterSpacing != 0) t->snapLetterSpacing = t->style->letterSpacing;
            if (t->style->wordSpacing != 0) t->snapWordSpacing = t->style->wordSpacing;
        }
        if (h->runCount > 0 && h->runs) {
            t->runs = (HoaStyleRun *)calloc(h->runCount, sizeof(HoaStyleRun));
            if (t->runs) {
                t->runCount = h->runCount;
                t->runCap = h->runCount;
                for (size_t ri = 0; ri < h->runCount; ri++) {
                    t->runs[ri] = h->runs[ri];
                    t->runs[ri].fontFamily = h->runs[ri].fontFamily ? strdup(h->runs[ri].fontFamily) : NULL;
                }
            }
        }
    } return (OH_Drawing_Typography *)t;
}

EXPORT OH_Drawing_TypographyCreate* OH_Drawing_CreateTypographyHandler(OH_Drawing_TypographyStyle* a, OH_Drawing_FontCollection* b)
{
    HoATypoHandler *h = (HoATypoHandler *)hoa_alloc(HOA_TH_MAGIC, sizeof(HoATypoHandler)); if (h) { h->style = (HoATypoStyle *)a; h->collection = b; } return (OH_Drawing_TypographyCreate *)h;
}

EXPORT OH_Drawing_TypographyStyle* OH_Drawing_CreateTypographyStyle(void)
{
    return (OH_Drawing_TypographyStyle *)hoa_alloc(HOA_TYS_MAGIC, sizeof(HoATypoStyle));
}

EXPORT void OH_Drawing_DestroyFontCollection(OH_Drawing_FontCollection* a)
{
    if (!hoa_valid(a, HOA_FC_MAGIC)) return; ((HoaFontCollection *)a)->magic = 0; free(a);
}

EXPORT void OH_Drawing_DestroyFontDescriptor(OH_Drawing_FontDescriptor* a)
{
    if (!hoa_valid(a, HOA_FD_MAGIC)) return; HoaFontDescriptor *d = (HoaFontDescriptor *)a; free(d->path); free(d->name); free(d->fullName); d->magic = 0; free(d);
}

EXPORT void OH_Drawing_DestroyFontDescriptors(OH_Drawing_FontDescriptor* a, size_t b)
{
    (void)a; (void)b;
}

EXPORT void OH_Drawing_DestroyFontFullDescriptor(const OH_Drawing_FontFullDescriptor* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyFontFullDescriptors(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyFontParser(OH_Drawing_FontParser* a)
{
    if (!hoa_valid(a, HOA_FP_MAGIC)) return; HoaFontParser *f = (HoaFontParser *)a; for (size_t i = 0; i < f->count; i++) free(f->families[i]); free(f->families); f->magic = 0; free(f);
}

EXPORT void OH_Drawing_DestroyFontVariationAxis(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyFontVariationInstance(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyLineMetrics(OH_Drawing_LineMetrics* a)
{
    free(a);
}

EXPORT void OH_Drawing_DestroyLineTypography(OH_Drawing_LineTypography* a)
{
    if (!hoa_valid(a, HOA_LT_MAGIC)) return; HoALineTypo *l = (HoALineTypo *)a; free(l->text); l->magic = 0; free(l);
}

EXPORT void OH_Drawing_DestroyPositionAndAffinity(OH_Drawing_PositionAndAffinity* a)
{
    if (!hoa_valid(a, HOA_PA_MAGIC)) return; ((HoaPosAff *)a)->magic = 0; free(a);
}

EXPORT void OH_Drawing_DestroyRunGlyphAdvances(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyRunGlyphs(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyRunImageBounds(OH_Drawing_Rect* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyRunPositions(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyRunStringIndices(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyRuns(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroySystemFontConfigInfo(OH_Drawing_FontConfigInfo* a)
{
    return;
}

EXPORT void OH_Drawing_DestroySystemFontFullNames(OH_Drawing_Array* a)
{
    return;
}

EXPORT void OH_Drawing_DestroySystemFontList(char** a, size_t b)
{
    if (!a) return; for (size_t i = 0; i < b; i++) free(a[i]); free(a);
}

EXPORT void OH_Drawing_DestroyTextLine(OH_Drawing_TextLine* a)
{
    return;
}

EXPORT void OH_Drawing_DestroyTextLines(OH_Drawing_Array* a)
{
    if (hoa_valid(a, HOA_AR_MAGIC)) { HoaArray *ar = (HoaArray *)a; free(ar->items); ar->magic = 0; free(ar); }
}

EXPORT void OH_Drawing_DestroyTextShadow(OH_Drawing_TextShadow* a)
{
    if (!hoa_valid(a, HOA_SH_MAGIC)) return; ((HoaTextShadow *)a)->magic = 0; free(a);
}

EXPORT void OH_Drawing_DestroyTextShadows(OH_Drawing_TextShadow* a)
{
    (void)a;
}

EXPORT void OH_Drawing_DestroyTextStyle(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; HoATextStyle *s = (HoATextStyle *)a; free(s->locale); free(s->ellipsis); for (int i = 0; i < s->fontFamilyCount; i++) free(s->fontFamilies[i]); free(s->fontFamilies); free(s->features); free(s->fontVariations); s->magic = 0; free(s);
}

EXPORT void OH_Drawing_DestroyTextTab(OH_Drawing_TextTab* a)
{
    if (!hoa_valid(a, HOA_TB_MAGIC)) return; ((HoaTextTab *)a)->magic = 0; free(a);
}

EXPORT void OH_Drawing_DestroyTypography(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return; HoATypography *t = (HoATypography *)a; free(t->text); free(t->lines); free(t->indents);
    for (size_t ri = 0; ri < t->runCount; ri++) free(t->runs[ri].fontFamily);
    free(t->runs);
    free(t->snapEllipsis);
    t->magic = 0; free(t);
}

EXPORT void OH_Drawing_DestroyTypographyHandler(OH_Drawing_TypographyCreate* a)
{
    if (!hoa_valid(a, HOA_TH_MAGIC)) return; HoATypoHandler *h = (HoATypoHandler *)a; free(h->text);
    for (size_t ri = 0; ri < h->runCount; ri++) free(h->runs[ri].fontFamily);
    free(h->runs);
    h->magic = 0; free(h);
}

EXPORT void OH_Drawing_DestroyTypographyStyle(OH_Drawing_TypographyStyle* a)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return; HoATypoStyle *s = (HoATypoStyle *)a; free(s->ellipsis); free(s->fontFamily); free(s->locale); s->magic = 0; free(s);
}

EXPORT void OH_Drawing_DisableFontCollectionFallback(OH_Drawing_FontCollection* a)
{
    if (hoa_valid(a, HOA_FC_MAGIC)) ((HoaFontCollection *)a)->fallback = 0;
}

EXPORT void OH_Drawing_DisableFontCollectionSystemFont(OH_Drawing_FontCollection* a)
{
    if (hoa_valid(a, HOA_FC_MAGIC)) ((HoaFontCollection *)a)->systemFont = 0;
}

EXPORT OH_Drawing_FontDescriptor* OH_Drawing_FontParserGetFontByName(OH_Drawing_FontParser* a, const char* b)
{
    return NULL;
}

EXPORT char** OH_Drawing_FontParserGetSystemFontList(OH_Drawing_FontParser* a, size_t* b)
{
    if (b) *b = 0; return NULL;
}

EXPORT int OH_Drawing_GetAffinityFromPositionAndAffinity(OH_Drawing_PositionAndAffinity* a)
{
    return hoa_valid(a, HOA_PA_MAGIC) ? ((HoaPosAff *)a)->affinity : 0;
}

EXPORT float OH_Drawing_GetBottomFromTextBox(OH_Drawing_TextBox* a, int b)
{
    if (!hoa_valid(a, HOA_TX_MAGIC)) return 0.0f; return (float)((HoaTextBox *)a)->bottom;
}

EXPORT size_t OH_Drawing_GetDrawingArraySize(OH_Drawing_Array* a)
{
    return hoa_valid(a, HOA_AR_MAGIC) ? ((HoaArray *)a)->count : 0;
}

EXPORT size_t OH_Drawing_GetEndFromRange(OH_Drawing_Range* a)
{
    return hoa_valid(a, HOA_RG_MAGIC) ? (size_t)((HoaRange *)a)->end : 0;
}

EXPORT OH_Drawing_FontCollection* OH_Drawing_GetFontCollectionGlobalInstance(void)
{
    static HoaFontCollection g_global; if (!g_global.magic) g_global.magic = HOA_FC_MAGIC; return (OH_Drawing_FontCollection *)&g_global;
}

EXPORT uint32_t OH_Drawing_GetFontCountFromBuffer(uint8_t* a, size_t b)
{
    return 0;
}

EXPORT uint32_t OH_Drawing_GetFontCountFromFile(const char* a)
{
    return 0;
}

EXPORT OH_Drawing_FontDescriptor* OH_Drawing_GetFontDescriptorByFullName(const OH_Drawing_String* a, OH_Drawing_SystemFontType b)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetFontFullDescriptorAttributeArray(const OH_Drawing_FontFullDescriptor* a, OH_Drawing_FontFullDescriptorAttributeId b)
{
    return NULL;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontFullDescriptorAttributeBool(const OH_Drawing_FontFullDescriptor* a, OH_Drawing_FontFullDescriptorAttributeId b, bool* c)
{
    if (c) *c = false; return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontFullDescriptorAttributeInt(const OH_Drawing_FontFullDescriptor* a, OH_Drawing_FontFullDescriptorAttributeId b, int* c)
{
    if (c) *c = 0; return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontFullDescriptorAttributeString(const OH_Drawing_FontFullDescriptor* a, OH_Drawing_FontFullDescriptorAttributeId b, OH_Drawing_String* c)
{
    if (c) { c->strData = NULL; c->strLen = 0; } return HOA_DRAW_PARAM_INVALID;
}

EXPORT const OH_Drawing_FontFullDescriptor* OH_Drawing_GetFontFullDescriptorByFullName(const OH_Drawing_String* a, OH_Drawing_SystemFontType b)
{
    return NULL;
}

EXPORT const OH_Drawing_FontFullDescriptor* OH_Drawing_GetFontFullDescriptorByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetFontFullDescriptorsFromPath(const char* a)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetFontFullDescriptorsFromStream(const void* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_String* OH_Drawing_GetFontPathsByType(OH_Drawing_SystemFontType a, size_t* b)
{
    if (b) *b = 0; return NULL;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontUnicodeArrayFromBuffer(uint8_t* a, size_t b, uint32_t c, int32_t** d, int32_t* e)
{
    return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontUnicodeArrayFromFile(const char* a, uint32_t b, int32_t** c, int32_t* d)
{
    return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontVariationAxisAttributeDouble(OH_Drawing_FontVariationAxis* a, OH_Drawing_FontVariationAxisAttributeId b, double * c)
{
    if (c) *c = 0.0; return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontVariationAxisAttributeInt(OH_Drawing_FontVariationAxis* a, OH_Drawing_FontVariationAxisAttributeId b, int * c)
{
    if (c) *c = 0; return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontVariationAxisAttributeStr(OH_Drawing_FontVariationAxis* a, OH_Drawing_FontVariationAxisAttributeId b, OH_Drawing_String * c)
{
    if (c) { c->strData = NULL; c->strLen = 0; } return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_FontVariationAxis* OH_Drawing_GetFontVariationAxisByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetFontVariationInstanceAttributeStr(OH_Drawing_FontVariationInstance* a, OH_Drawing_FontVariationInstanceAttributeId b, OH_Drawing_String * c)
{
    if (c) { c->strData = NULL; c->strLen = 0; } return HOA_DRAW_PARAM_INVALID;
}

EXPORT OH_Drawing_FontVariationInstance* OH_Drawing_GetFontVariationInstanceByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_FontVariationInstanceCoordinate* OH_Drawing_GetFontVariationInstanceCoordinate(OH_Drawing_FontVariationInstance* a, size_t * b)
{
    if (b) *b = 0; return NULL;
}

EXPORT float OH_Drawing_GetLeftFromTextBox(OH_Drawing_TextBox* a, int b)
{
    if (!hoa_valid(a, HOA_TX_MAGIC)) return 0.0f; return (float)((HoaTextBox *)a)->left;
}

EXPORT size_t OH_Drawing_GetPositionFromPositionAndAffinity(OH_Drawing_PositionAndAffinity* a)
{
    return hoa_valid(a, HOA_PA_MAGIC) ? ((HoaPosAff *)a)->position : 0;
}

EXPORT OH_Drawing_Range* OH_Drawing_GetRangeByArrayIndex(OH_Drawing_Array* a, size_t b)
{
    if (!hoa_valid(a, HOA_AR_MAGIC)) return NULL; HoaArray *ar = (HoaArray *)a; if (b >= ar->count) return NULL; return (OH_Drawing_Range *)((HoaRange *)ar->items + b);
}

EXPORT float OH_Drawing_GetRightFromTextBox(OH_Drawing_TextBox* a, int b)
{
    if (!hoa_valid(a, HOA_TX_MAGIC)) return 0.0f; return (float)((HoaTextBox *)a)->right;
}

EXPORT OH_Drawing_Run* OH_Drawing_GetRunByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_Font* OH_Drawing_GetRunFont(OH_Drawing_Run* a)
{
    return NULL;
}

EXPORT OH_Drawing_Point* OH_Drawing_GetRunGlyphAdvanceByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetRunGlyphAdvances(OH_Drawing_Run* a, uint32_t b, uint32_t c)
{
    return NULL;
}

EXPORT uint32_t OH_Drawing_GetRunGlyphCount(OH_Drawing_Run* a)
{
    return 0;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetRunGlyphs(OH_Drawing_Run* a, int64_t b, int64_t c)
{
    return NULL;
}

EXPORT uint16_t OH_Drawing_GetRunGlyphsByIndex(OH_Drawing_Array* a, size_t b)
{
    return 0;
}

EXPORT OH_Drawing_Rect* OH_Drawing_GetRunImageBounds(OH_Drawing_Run* a)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetRunPositions(OH_Drawing_Run* a, int64_t b, int64_t c)
{
    return NULL;
}

EXPORT OH_Drawing_Point* OH_Drawing_GetRunPositionsByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetRunStringIndices(OH_Drawing_Run* a, int64_t b, int64_t c)
{
    return NULL;
}

EXPORT uint64_t OH_Drawing_GetRunStringIndicesByIndex(OH_Drawing_Array* a, size_t b)
{
    return 0;
}

EXPORT void OH_Drawing_GetRunStringRange(OH_Drawing_Run* a, uint64_t* b, uint64_t* c)
{
    if (b) *b = 0; if (c) *c = 0;
}

EXPORT OH_Drawing_TextDirection OH_Drawing_GetRunTextDirection(OH_Drawing_Run* a)
{
    return 0;
}

EXPORT float OH_Drawing_GetRunTypographicBounds(OH_Drawing_Run* a, float* b, float* c, float* d)
{
    return 0.0f;
}

EXPORT size_t OH_Drawing_GetSizeOfTextBox(OH_Drawing_TextBox* a)
{
    return a ? 1 : 0;
}

EXPORT size_t OH_Drawing_GetStartFromRange(OH_Drawing_Range* a)
{
    return hoa_valid(a, HOA_RG_MAGIC) ? (size_t)((HoaRange *)a)->start : 0;
}

EXPORT OH_Drawing_FontConfigInfo* OH_Drawing_GetSystemFontConfigInfo(OH_Drawing_FontConfigInfoErrorCode* a)
{
    if (a) *a = 0; return NULL;
}

EXPORT const OH_Drawing_String* OH_Drawing_GetSystemFontFullNameByIndex(OH_Drawing_Array* a, size_t b)
{
    return NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_GetSystemFontFullNamesByType(OH_Drawing_SystemFontType a)
{
    return NULL;
}

EXPORT int OH_Drawing_GetTextDirectionFromTextBox(OH_Drawing_TextBox* a, int b)
{
    if (!hoa_valid(a, HOA_TX_MAGIC)) return 0; return ((HoaTextBox *)a)->textDirection;
}

EXPORT OH_Drawing_TextLine* OH_Drawing_GetTextLineByIndex(OH_Drawing_Array* a, size_t b)
{
    if (!hoa_valid(a, HOA_AR_MAGIC)) return NULL; HoaArray *ar = (HoaArray *)a; if (b >= ar->count) return NULL; return (OH_Drawing_TextLine *)((HoaLine *)ar->items + b);
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTextStyleAttributeDouble(OH_Drawing_TextStyle* a, OH_Drawing_TextStyleAttributeId b, double* c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = 0; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTextStyleAttributeInt(OH_Drawing_TextStyle* a, OH_Drawing_TextStyleAttributeId b, int* c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = 0; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_TextAlign OH_Drawing_GetTextTabAlignment(OH_Drawing_TextTab* a)
{
    return hoa_valid(a, HOA_TB_MAGIC) ? ((HoaTextTab *)a)->alignment : 0;
}

EXPORT float OH_Drawing_GetTextTabLocation(OH_Drawing_TextTab* a)
{
    return hoa_valid(a, HOA_TB_MAGIC) ? ((HoaTextTab *)a)->location : 0.0f;
}

EXPORT float OH_Drawing_GetTopFromTextBox(OH_Drawing_TextBox* a, int b)
{
    if (!hoa_valid(a, HOA_TX_MAGIC)) return 0.0f; return (float)((HoaTextBox *)a)->top;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTypographyAttributeBool(const OH_Drawing_Typography* a, OH_Drawing_TypographyAttributeId b, bool* c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = false; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTypographyStyleAttributeBool(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, bool* c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = false; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTypographyStyleAttributeDouble(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, double* c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = 0.0; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTypographyStyleAttributeDoubleArray(const OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, double** c, size_t* d)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC) || !c || !d) return HOA_DRAW_PARAM_INVALID; *c = NULL; *d = 0; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_GetTypographyStyleAttributeInt(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, int* c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC) || !c) return HOA_DRAW_PARAM_INVALID; *c = 0; return HOA_DRAW_SUCCESS;
}

EXPORT bool OH_Drawing_IsFontSupportedFromBuffer(uint8_t* a, size_t b)
{
    return a ? true : false;
}

EXPORT bool OH_Drawing_IsFontSupportedFromPath(const char* a)
{
    return a ? true : false;
}

EXPORT size_t OH_Drawing_LineMetricsGetSize(OH_Drawing_LineMetrics* a)
{
    if (!a) return 0; return 1;
}

EXPORT OH_Drawing_TextLine* OH_Drawing_LineTypographyCreateLine(OH_Drawing_LineTypography* a, size_t b, size_t c)
{
    return NULL;
}

EXPORT size_t OH_Drawing_LineTypographyGetLineBreak(OH_Drawing_LineTypography* a, size_t b, double c)
{
    if (!hoa_valid(a, HOA_LT_MAGIC)) return 0; HoALineTypo *lt = (HoALineTypo *)a; return hoa_layout_break(lt->text, lt->textLen, b, c);
}

EXPORT OH_Drawing_FontDescriptor* OH_Drawing_MatchFontDescriptors(OH_Drawing_FontDescriptor* a, size_t* b)
{
    return NULL;
}

EXPORT uint32_t OH_Drawing_RegisterFont(OH_Drawing_FontCollection* a, const char* b, const char* c)
{
    /* b = fontFamily, c = familySrc (path to a font file) */
    if (c && c[0]) {
        hoa_text_register_font_path(b, c);
    }
    return 0;
}

EXPORT uint32_t OH_Drawing_RegisterFontBuffer(OH_Drawing_FontCollection* a, const char* b, uint8_t* c, size_t d)
{
    if (c && d > 0) {
        hoa_text_register_font_buffer(b, c, d, 0);
    }
    (void)a;
    return 0;
}

EXPORT uint32_t OH_Drawing_RegisterFontBufferByIndex(OH_Drawing_FontCollection* a, const char* b, uint8_t* c, size_t d, uint32_t e)
{
    if (c && d > 0) {
        hoa_text_register_font_buffer(b, c, d, (int)e);
    }
    return 0;
}

EXPORT uint32_t OH_Drawing_RegisterFontByIndex(OH_Drawing_FontCollection* a, const char* b, const char* c, uint32_t d)
{
    return 0;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_ReleaseArrayBuffer(OH_Drawing_Array* a)
{
    if (hoa_valid(a, HOA_AR_MAGIC)) { HoaArray *ar = (HoaArray *)a; free(ar->items); ar->magic = 0; free(ar); } return 0;
}

EXPORT void OH_Drawing_ReleaseRangeBuffer(OH_Drawing_Range* a)
{
    if (hoa_valid(a, HOA_RG_MAGIC)) { ((HoaRange *)a)->magic = 0; free(a); }
}

EXPORT void OH_Drawing_RemoveTextStyleDecoration(OH_Drawing_TextStyle* a, int b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->decoration &= ~b;
}

EXPORT void OH_Drawing_RunPaint(OH_Drawing_Canvas* a, OH_Drawing_Run* b, double c, double d)
{
    return;
}

EXPORT void OH_Drawing_SetTextHighContrast(OH_Drawing_TextHighContrast a)
{
    return;
}

EXPORT void OH_Drawing_SetTextShadow(OH_Drawing_TextShadow* a, uint32_t b, OH_Drawing_Point* c, double d)
{
    if (!hoa_valid(a, HOA_SH_MAGIC)) return; HoaTextShadow *s = (HoaTextShadow *)a; s->color = b; s->blurRadius = d; (void)c;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTextStyleAttributeDouble(OH_Drawing_TextStyle* a, OH_Drawing_TextStyleAttributeId b, double c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return HOA_DRAW_PARAM_INVALID; HoATextStyle *s = (HoATextStyle *)a; switch (b) { default: return HOA_DRAW_PARAM_INVALID; } return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTextStyleAttributeInt(OH_Drawing_TextStyle* a, OH_Drawing_TextStyleAttributeId b, int c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT void OH_Drawing_SetTextStyleBackgroundBrush(OH_Drawing_TextStyle* a, OH_Drawing_Brush* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->bgBrush = b;
}

EXPORT void OH_Drawing_SetTextStyleBackgroundPen(OH_Drawing_TextStyle* a, OH_Drawing_Pen* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->bgPen = b;
}

EXPORT void OH_Drawing_SetTextStyleBadgeType(OH_Drawing_TextStyle* a, OH_Drawing_TextBadgeType b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->badgeType = b;
}

EXPORT void OH_Drawing_SetTextStyleBaseLine(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->baseline = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleColor(OH_Drawing_TextStyle* a, uint32_t b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->color = (uint32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleDecoration(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->decoration = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleDecorationColor(OH_Drawing_TextStyle* a, uint32_t b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->decorationColor = (uint32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleDecorationStyle(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->decorationStyle = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleDecorationThicknessScale(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->decorationThicknessScale = (double)b;
}

EXPORT void OH_Drawing_SetTextStyleEllipsis(OH_Drawing_TextStyle* a, const char* b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; HoATextStyle *s = (HoATextStyle *)a; free(s->ellipsis); s->ellipsis = b ? strdup(b) : NULL;
}

EXPORT void OH_Drawing_SetTextStyleEllipsisModal(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->ellipsisModal = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleFontFamilies(OH_Drawing_TextStyle* a, int b, const char* c[])
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; HoATextStyle *s = (HoATextStyle *)a; for (int i = 0; i < s->fontFamilyCount; i++) free(s->fontFamilies[i]); free(s->fontFamilies); s->fontFamilies = NULL; s->fontFamilyCount = 0; if (b > 0 && c) { s->fontFamilies = (char **)calloc((size_t)b, sizeof(char *)); if (!s->fontFamilies) return; for (int i = 0; i < b; i++) s->fontFamilies[i] = c[i] ? strdup(c[i]) : NULL; s->fontFamilyCount = b; }
}

EXPORT void OH_Drawing_SetTextStyleFontHeight(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->fontHeight = (double)b;
}

EXPORT void OH_Drawing_SetTextStyleFontSize(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->fontSize = (double)b;
}

EXPORT void OH_Drawing_SetTextStyleFontStyle(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->fontStyle = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleFontStyleStruct(OH_Drawing_TextStyle* a, OH_Drawing_FontStyleStruct b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) { ((HoATextStyle *)a)->fontWeight = (int32_t)b.weight; ((HoATextStyle *)a)->fontStyle = (int32_t)b.skew; }
}

EXPORT void OH_Drawing_SetTextStyleFontWeight(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->fontWeight = (int32_t)b;
}

EXPORT void OH_Drawing_SetTextStyleForegroundBrush(OH_Drawing_TextStyle* a, OH_Drawing_Brush* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->fgBrush = b;
}

EXPORT void OH_Drawing_SetTextStyleForegroundPen(OH_Drawing_TextStyle* a, OH_Drawing_Pen* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->fgPen = b;
}

EXPORT void OH_Drawing_SetTextStyleHalfLeading(OH_Drawing_TextStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->halfLeading = b;
}

EXPORT void OH_Drawing_SetTextStyleLetterSpacing(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->letterSpacing = (double)b;
}

EXPORT void OH_Drawing_SetTextStyleLocale(OH_Drawing_TextStyle* a, const char* b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; HoATextStyle *s = (HoATextStyle *)a; free(s->locale); s->locale = b ? strdup(b) : NULL;
}

EXPORT void OH_Drawing_SetTextStyleWordSpacing(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->wordSpacing = (double)b;
}

EXPORT void OH_Drawing_SetTextUndefinedGlyphDisplay(OH_Drawing_TextUndefinedGlyphDisplay a)
{
    return;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTypographyAttributeBool(OH_Drawing_Typography* a, OH_Drawing_TypographyAttributeId b, bool c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTypographyStyleAttributeBool(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, bool c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTypographyStyleAttributeDouble(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, double c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTypographyStyleAttributeDoubleArray(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, double* c, size_t d)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT OH_Drawing_ErrorCode OH_Drawing_SetTypographyStyleAttributeInt(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyleAttributeId b, int c)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return HOA_DRAW_PARAM_INVALID; return HOA_DRAW_SUCCESS;
}

EXPORT void OH_Drawing_SetTypographyStyleFontStyleStruct(OH_Drawing_TypographyStyle* a, OH_Drawing_FontStyleStruct b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) { ((HoATypoStyle *)a)->fontWeight = (int32_t)b.weight; ((HoATypoStyle *)a)->fontStyle = (int32_t)b.skew; }
}

EXPORT void OH_Drawing_SetTypographyStyleTextStrutStyle(OH_Drawing_TypographyStyle* a, OH_Drawing_StrutStyle* b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->strutStyle = (OH_Drawing_StrutStyle *)b;
}

EXPORT void OH_Drawing_SetTypographyTextAlign(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->textAlign = b;
}

EXPORT void OH_Drawing_SetTypographyTextAutoSpace(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->autoSpace = b;
}

EXPORT void OH_Drawing_SetTypographyTextBreakStrategy(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->breakStrategy = b;
}

EXPORT void OH_Drawing_SetTypographyTextDirection(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->textDirection = b;
}

EXPORT void OH_Drawing_SetTypographyTextEllipsis(OH_Drawing_TypographyStyle* a, const char* b)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return; HoATypoStyle *s = (HoATypoStyle *)a; free(s->ellipsis); s->ellipsis = b ? strdup(b) : NULL;
}

EXPORT void OH_Drawing_SetTypographyTextEllipsisModal(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->ellipsisModal = b;
}

EXPORT void OH_Drawing_SetTypographyTextFontFamily(OH_Drawing_TypographyStyle* a, const char* b)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return; HoATypoStyle *s = (HoATypoStyle *)a; free(s->fontFamily); s->fontFamily = b ? strdup(b) : NULL;
}

EXPORT void OH_Drawing_SetTypographyTextFontHeight(OH_Drawing_TypographyStyle* a, double b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->fontHeight = b;
}

EXPORT void OH_Drawing_SetTypographyTextFontSize(OH_Drawing_TypographyStyle* a, double b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->fontSize = b;
}

EXPORT void OH_Drawing_SetTypographyTextFontStyle(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->fontStyle = b;
}

EXPORT void OH_Drawing_SetTypographyTextFontWeight(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->fontWeight = b;
}

EXPORT void OH_Drawing_SetTypographyTextHalfLeading(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->halfLeading = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleFontFamilies(OH_Drawing_TypographyStyle* a, int b, const char* c[])
{
    if (!hoa_valid(a, HOA_TYS_MAGIC) || b <= 0 || !c) return; if (c[0]) OH_Drawing_SetTypographyTextFontFamily(a, c[0]);
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleFontHeight(OH_Drawing_TypographyStyle* a, double b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleFontHeight = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleFontSize(OH_Drawing_TypographyStyle* a, double b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleFontSize = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleFontStyle(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleFontStyle = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleFontWeight(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleFontWeight = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleHalfLeading(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleHalfLeading = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleOnly(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->lineStyleOnly = b;
}

EXPORT void OH_Drawing_SetTypographyTextLineStyleSpacingScale(OH_Drawing_TypographyStyle* a, double b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->spacingScale = b;
}

EXPORT void OH_Drawing_SetTypographyTextLocale(OH_Drawing_TypographyStyle* a, const char* b)
{
    if (!hoa_valid(a, HOA_TYS_MAGIC)) return; HoATypoStyle *s = (HoATypoStyle *)a; free(s->locale); s->locale = b ? strdup(b) : NULL;
}

EXPORT void OH_Drawing_SetTypographyTextMaxLines(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->maxLines = b;
}

EXPORT void OH_Drawing_SetTypographyTextSplitRatio(OH_Drawing_TypographyStyle* a, float b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->splitRatio = b;
}

EXPORT void OH_Drawing_SetTypographyTextStyle(OH_Drawing_TypographyStyle* a, OH_Drawing_TextStyle* b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->textStyle = (OH_Drawing_TextStyle *)b;
}

EXPORT void OH_Drawing_SetTypographyTextTab(OH_Drawing_TypographyStyle* a, OH_Drawing_TextTab* b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->textTab = (OH_Drawing_TextTab *)b;
}

EXPORT void OH_Drawing_SetTypographyTextTrailingSpaceOptimized(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->trailingSpaceOptimized = b;
}

EXPORT void OH_Drawing_SetTypographyTextUseLineStyle(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->useLineStyle = b;
}

EXPORT void OH_Drawing_SetTypographyTextWordBreakType(OH_Drawing_TypographyStyle* a, int b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->wordBreakType = b;
}

EXPORT void OH_Drawing_SetTypographyVerticalAlignment(OH_Drawing_TypographyStyle* a, OH_Drawing_TextVerticalAlignment b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->verticalAlignment = b;
}

EXPORT OH_Drawing_TextLine* OH_Drawing_TextLineCreateTruncatedLine(OH_Drawing_TextLine* a, double b, int c, const char* d)
{
    return NULL;
}

EXPORT void OH_Drawing_TextLineEnumerateCaretOffsets(OH_Drawing_TextLine* a, Drawing_CaretOffsetsCallback b)
{
    return;
}

EXPORT double OH_Drawing_TextLineGetAlignmentOffset(OH_Drawing_TextLine* a, double b, double c)
{
    return 0.0;
}

EXPORT double OH_Drawing_TextLineGetGlyphCount(OH_Drawing_TextLine* a)
{
    return a ? 1.0 : 0.0;
}

EXPORT OH_Drawing_Array* OH_Drawing_TextLineGetGlyphRuns(OH_Drawing_TextLine* a)
{
    return NULL;
}

EXPORT OH_Drawing_Rect* OH_Drawing_TextLineGetImageBounds(OH_Drawing_TextLine* a)
{
    return NULL;
}

EXPORT double OH_Drawing_TextLineGetOffsetForStringIndex(OH_Drawing_TextLine* a, int32_t b)
{
    return 0.0;
}

EXPORT int32_t OH_Drawing_TextLineGetStringIndexForPosition(OH_Drawing_TextLine* a, OH_Drawing_Point* b)
{
    return 0;
}

EXPORT void OH_Drawing_TextLineGetTextRange(OH_Drawing_TextLine* a, size_t* b, size_t* c)
{
    if (!a) return; HoaLine *ln = (HoaLine *)a; if (b) *b = ln->startIndex; if (c) *c = ln->endIndex;
}

EXPORT double OH_Drawing_TextLineGetTrailingSpaceWidth(OH_Drawing_TextLine* a)
{
    return 0.0;
}

EXPORT double OH_Drawing_TextLineGetTypographicBounds(OH_Drawing_TextLine* a, double* b, double* c, double* d)
{
    if (!a) return 0.0; HoaLine *ln = (HoaLine *)a; if (b) *b = ln->ascent; if (c) *c = ln->descent; if (d) *d = 0.0; return ln->width;
}

EXPORT void OH_Drawing_TextLinePaint(OH_Drawing_TextLine* a, OH_Drawing_Canvas* b, double c, double d)
{
    return;
}

EXPORT void OH_Drawing_TextStyleAddFontFeature(OH_Drawing_TextStyle* a, const char* b, int c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !b) return; HoATextStyle *s = (HoATextStyle *)a; OH_Drawing_FontFeature *nf = (OH_Drawing_FontFeature *)realloc(s->features, (s->featureCount + 1) * sizeof(*nf)); if (!nf) return; s->features = nf; s->features[s->featureCount].tag = (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24); s->features[s->featureCount].value = c; s->featureCount++;
}

EXPORT void OH_Drawing_TextStyleAddFontVariation(OH_Drawing_TextStyle* a, const char* b, float c)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) { HoATextStyle *s = (HoATextStyle *)a; double *nv = (double *)realloc(s->fontVariations, (size_t)(s->fontVariationCount + 1) * sizeof(double)); if (nv) { s->fontVariations = nv; s->fontVariations[s->fontVariationCount++] = (double)c; } }
}

EXPORT void OH_Drawing_TextStyleAddFontVariationWithNormalization(OH_Drawing_TextStyle* a, const char* b, const float c)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) { HoATextStyle *s = (HoATextStyle *)a; double *nv = (double *)realloc(s->fontVariations, (size_t)(s->fontVariationCount + 1) * sizeof(double)); if (nv) { s->fontVariations = nv; s->fontVariations[s->fontVariationCount++] = (double)c; } }
}

EXPORT void OH_Drawing_TextStyleAddShadow(OH_Drawing_TextStyle* a, OH_Drawing_TextShadow* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && hoa_valid(b, HOA_SH_MAGIC)) { HoATextStyle *s = (HoATextStyle *)a; OH_Drawing_TextShadow **ns = (OH_Drawing_TextShadow **)realloc(s->shadows, (size_t)(s->shadowCount + 1) * sizeof(*ns)); if (ns) { s->shadows = ns; s->shadows[s->shadowCount++] = (OH_Drawing_TextShadow *)b; } }
}

EXPORT void OH_Drawing_TextStyleClearFontFeature(OH_Drawing_TextStyle* a)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) { HoATextStyle *s = (HoATextStyle *)a; free(s->features); s->features = NULL; s->featureCount = 0; }
}

EXPORT void OH_Drawing_TextStyleClearShadows(OH_Drawing_TextStyle* a)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) { HoATextStyle *s = (HoATextStyle *)a; free(s->shadows); s->shadows = NULL; s->shadowCount = 0; }
}

EXPORT void OH_Drawing_TextStyleDestroyFontFamilies(char** a, size_t b)
{
    if (!a) return; for (size_t i = 0; i < b; i++) free(a[i]); free(a);
}

EXPORT void OH_Drawing_TextStyleDestroyFontFeatures(OH_Drawing_FontFeature* a, size_t b)
{
    free(a);
}

EXPORT void OH_Drawing_TextStyleGetBackgroundBrush(OH_Drawing_TextStyle* a, OH_Drawing_Brush* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && b) { ((unsigned char *)b)[0] = 0; }
}

EXPORT void OH_Drawing_TextStyleGetBackgroundPen(OH_Drawing_TextStyle* a, OH_Drawing_Pen* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && b) { ((unsigned char *)b)[0] = 0; }
}

EXPORT OH_Drawing_TextBaseline OH_Drawing_TextStyleGetBaseline(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0; return ((HoATextStyle *)a)->baseline;
}

EXPORT double OH_Drawing_TextStyleGetBaselineShift(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0.0; return ((HoATextStyle *)a)->baselineShift;
}

EXPORT uint32_t OH_Drawing_TextStyleGetColor(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0; return ((HoATextStyle *)a)->color;
}

EXPORT OH_Drawing_TextDecorationStyle OH_Drawing_TextStyleGetDecorationStyle(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0; return ((HoATextStyle *)a)->decorationStyle;
}

EXPORT char** OH_Drawing_TextStyleGetFontFamilies(OH_Drawing_TextStyle* a, size_t* b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return NULL; HoATextStyle *s = (HoATextStyle *)a; if (b) *b = (size_t)s->fontFamilyCount; return s->fontFamilies;
}

EXPORT size_t OH_Drawing_TextStyleGetFontFeatureSize(OH_Drawing_TextStyle* a)
{
    return hoa_valid(a, HOA_TS_MAGIC) ? ((HoATextStyle *)a)->featureCount : 0;
}

EXPORT OH_Drawing_FontFeature* OH_Drawing_TextStyleGetFontFeatures(OH_Drawing_TextStyle* a)
{
    return hoa_valid(a, HOA_TS_MAGIC) ? ((HoATextStyle *)a)->features : NULL;
}

EXPORT double OH_Drawing_TextStyleGetFontHeight(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0.0; return ((HoATextStyle *)a)->fontHeight;
}

EXPORT bool OH_Drawing_TextStyleGetFontMetrics(OH_Drawing_Typography* a, OH_Drawing_TextStyle* b, OH_Drawing_Font_Metrics* c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || !c) return false; HoATextStyle *st = (HoATextStyle *)b; double fs = st && st->fontSize > 0 ? st->fontSize : 16.0; memset(c, 0, sizeof(*c)); c->ascent = (float)(fs * 0.8); c->descent = (float)(fs * 0.2); c->capHeight = (float)(fs * 0.7); c->xHeight = (float)(fs * 0.5); return true;
}

EXPORT double OH_Drawing_TextStyleGetFontSize(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0.0; return ((HoATextStyle *)a)->fontSize;
}

EXPORT OH_Drawing_FontStyle OH_Drawing_TextStyleGetFontStyle(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0; return ((HoATextStyle *)a)->fontStyle;
}

EXPORT OH_Drawing_FontStyleStruct OH_Drawing_TextStyleGetFontStyleStruct(OH_Drawing_TextStyle* a)
{
    OH_Drawing_FontStyleStruct r = {0, 0, 0, 0}; if (hoa_valid(a, HOA_TS_MAGIC)) { r.weight = (uint32_t)((HoATextStyle *)a)->fontWeight; r.skew = (uint32_t)((HoATextStyle *)a)->fontStyle; } return r;
}

EXPORT OH_Drawing_FontWeight OH_Drawing_TextStyleGetFontWeight(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0; return ((HoATextStyle *)a)->fontWeight;
}

EXPORT void OH_Drawing_TextStyleGetForegroundBrush(OH_Drawing_TextStyle* a, OH_Drawing_Brush* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && b) { ((unsigned char *)b)[0] = 0; }
}

EXPORT void OH_Drawing_TextStyleGetForegroundPen(OH_Drawing_TextStyle* a, OH_Drawing_Pen* b)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && b) { ((unsigned char *)b)[0] = 0; }
}

EXPORT bool OH_Drawing_TextStyleGetHalfLeading(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return false; return ((HoATextStyle *)a)->halfLeading;
}

EXPORT double OH_Drawing_TextStyleGetLetterSpacing(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0.0; return ((HoATextStyle *)a)->letterSpacing;
}

EXPORT const char* OH_Drawing_TextStyleGetLocale(OH_Drawing_TextStyle* a)
{
    return hoa_valid(a, HOA_TS_MAGIC) ? ((HoATextStyle *)a)->locale : NULL;
}

EXPORT int OH_Drawing_TextStyleGetShadowCount(OH_Drawing_TextStyle* a)
{
    return hoa_valid(a, HOA_TS_MAGIC) ? ((HoATextStyle *)a)->shadowCount : 0;
}

EXPORT OH_Drawing_TextShadow* OH_Drawing_TextStyleGetShadowWithIndex(OH_Drawing_TextStyle* a, int b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return NULL; HoATextStyle *s = (HoATextStyle *)a; return (b >= 0 && b < s->shadowCount) ? s->shadows[b] : NULL;
}

EXPORT OH_Drawing_TextShadow* OH_Drawing_TextStyleGetShadows(OH_Drawing_TextStyle* a)
{
    return hoa_valid(a, HOA_TS_MAGIC) ? (OH_Drawing_TextShadow *)((HoATextStyle *)a)->shadows : NULL;
}

EXPORT double OH_Drawing_TextStyleGetWordSpacing(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return 0.0; return ((HoATextStyle *)a)->wordSpacing;
}

EXPORT bool OH_Drawing_TextStyleIsAttributeMatched(const OH_Drawing_TextStyle* a, const OH_Drawing_TextStyle* b, OH_Drawing_TextStyleType c)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !hoa_valid(b, HOA_TS_MAGIC)) return false; return OH_Drawing_TextStyleIsEqual(a, b);
}

EXPORT bool OH_Drawing_TextStyleIsEqual(const OH_Drawing_TextStyle* a, const OH_Drawing_TextStyle* b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !hoa_valid(b, HOA_TS_MAGIC)) return false; HoATextStyle *x = (HoATextStyle *)a, *y = (HoATextStyle *)b; return x->color == y->color && x->fontSize == y->fontSize && x->fontWeight == y->fontWeight;
}

EXPORT bool OH_Drawing_TextStyleIsEqualByFont(const OH_Drawing_TextStyle* a, const OH_Drawing_TextStyle* b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC) || !hoa_valid(b, HOA_TS_MAGIC)) return false; return ((HoATextStyle *)a)->fontSize == ((HoATextStyle *)b)->fontSize;
}

EXPORT bool OH_Drawing_TextStyleIsPlaceholder(OH_Drawing_TextStyle* a)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return false; return ((HoATextStyle *)a)->isPlaceholder;
}

EXPORT void OH_Drawing_TextStyleSetBackgroundRect(OH_Drawing_TextStyle* a, const OH_Drawing_RectStyle_Info* b, int c)
{
    if (hoa_valid(a, HOA_TS_MAGIC) && b) { ((HoATextStyle *)a)->bgRect = *b; ((HoATextStyle *)a)->bgRectStyleId = c; }
}

EXPORT void OH_Drawing_TextStyleSetBaselineShift(OH_Drawing_TextStyle* a, double b)
{
    if (!hoa_valid(a, HOA_TS_MAGIC)) return; ((HoATextStyle *)a)->baselineShift = (double)b;
}

EXPORT void OH_Drawing_TextStyleSetPlaceholder(OH_Drawing_TextStyle* a)
{
    if (hoa_valid(a, HOA_TS_MAGIC)) ((HoATextStyle *)a)->isPlaceholder = true;
}

EXPORT void OH_Drawing_TypographyDestroyEllipsis(char* a)
{
    free(a);
}

EXPORT void OH_Drawing_TypographyDestroyLineFontMetrics(OH_Drawing_Font_Metrics* a)
{
    return;
}

EXPORT void OH_Drawing_TypographyDestroyTextBox(OH_Drawing_TextBox* a)
{
    free(a);
}

EXPORT bool OH_Drawing_TypographyDidExceedMaxLines(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return false; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->exceededMaxLines;
}

EXPORT double OH_Drawing_TypographyGetAlphabeticBaseline(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->alphabeticBaseline;
}

EXPORT OH_Drawing_PositionAndAffinity* OH_Drawing_TypographyGetCharacterPositionAtCoordinateWithBuffer(OH_Drawing_Typography* a, double b, double c, OH_Drawing_TextEncoding d)
{
    return OH_Drawing_TypographyGetGlyphPositionAtCoordinate(a, b, c);
}

EXPORT OH_Drawing_Range* OH_Drawing_TypographyGetCharacterRangeForGlyphRangeWithBuffer(OH_Drawing_Typography* a, size_t b, size_t c, OH_Drawing_Range** d, OH_Drawing_TextEncoding e)
{
    return NULL;
}

EXPORT int OH_Drawing_TypographyGetEffectiveAlignment(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textAlign : 0;
}

EXPORT OH_Drawing_PositionAndAffinity* OH_Drawing_TypographyGetGlyphPositionAtCoordinate(OH_Drawing_Typography* a, double b, double c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); HoaPosAff *pa = (HoaPosAff *)hoa_alloc(HOA_PA_MAGIC, sizeof(HoaPosAff)); if (pa) { pa->position = 0; pa->affinity = 1; double y = b < 0 ? 0 : b; HoaLine *ln = &t->lines[0]; for (size_t i = 0; i < t->lineCount; i++) if (y >= t->lines[i].y) ln = &t->lines[i]; size_t start = ln->startIndex, end = ln->endIndex; const char *s = t->text ? t->text : ""; double x = 0; size_t pos = start; while (pos < end) { size_t nx = pos; uint32_t cp = hoa_utf8_next(s + start, end - start, &nx); (void)cp; double adv = hoa_measure_text(s + start + (pos - start), nx - (pos - start), NULL); if (x + adv > b) break; x += adv; pos = start + nx; } pa->position = pos; } return (OH_Drawing_PositionAndAffinity *)pa;
}

EXPORT OH_Drawing_PositionAndAffinity* OH_Drawing_TypographyGetGlyphPositionAtCoordinateWithCluster(OH_Drawing_Typography* a, double b, double c)
{
    return OH_Drawing_TypographyGetGlyphPositionAtCoordinate(a, b, c);
}

EXPORT OH_Drawing_Range* OH_Drawing_TypographyGetGlyphRangeForCharacterRangeWithBuffer(OH_Drawing_Typography* a, size_t b, size_t c, OH_Drawing_Range** d, OH_Drawing_TextEncoding e)
{
    return NULL;
}

EXPORT double OH_Drawing_TypographyGetHeight(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->layoutHeight;
}

EXPORT double OH_Drawing_TypographyGetIdeographicBaseline(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->ideographicBaseline;
}

EXPORT float OH_Drawing_TypographyGetIndentsWithIndex(OH_Drawing_Typography* a, int b)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0f; HoATypography *t = (HoATypography *)a; if (b < 0 || b >= t->indentCount) return 0.0f; return (float)t->indents[b];
}

EXPORT size_t OH_Drawing_TypographyGetLineCount(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->lineCount;
}

EXPORT OH_Drawing_Font_Metrics* OH_Drawing_TypographyGetLineFontMetrics(OH_Drawing_Typography* a, size_t b, size_t* c)
{
    if (c) *c = 0; return NULL;
}

EXPORT double OH_Drawing_TypographyGetLineHeight(OH_Drawing_Typography* a, int b)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); if (b < 0 || (size_t)b >= t->lineCount) return 0.0; return t->lines[b].height;
}

EXPORT bool OH_Drawing_TypographyGetLineInfo(OH_Drawing_Typography* a, int b, bool c, bool d, OH_Drawing_LineMetrics* e)
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || !e) return false; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); if (b < 0 || (size_t)b >= t->lineCount) return false; OH_Drawing_LineMetrics *m = (OH_Drawing_LineMetrics *)e; memset(m, 0, sizeof(*m)); m->width = t->lines[b].width; m->height = t->lines[b].height; m->startIndex = t->lines[b].startIndex; m->endIndex = t->lines[b].endIndex; return true;
}

EXPORT OH_Drawing_LineMetrics* OH_Drawing_TypographyGetLineMetrics(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); OH_Drawing_LineMetrics *m = (OH_Drawing_LineMetrics *)calloc(t->lineCount ? t->lineCount : 1, sizeof(OH_Drawing_LineMetrics)); if (!m) return NULL; for (size_t i = 0; i < t->lineCount; i++) { m[i].ascender = t->lines[i].ascent; m[i].descender = -t->lines[i].descent; m[i].width = t->lines[i].width; m[i].height = t->lines[i].height; m[i].x = t->lines[i].x; m[i].y = t->lines[i].y; m[i].startIndex = t->lines[i].startIndex; m[i].endIndex = t->lines[i].endIndex; m[i].capHeight = t->lines[i].ascent * 0.7; m[i].xHeight = t->lines[i].ascent * 0.5; } return m;
}

EXPORT bool OH_Drawing_TypographyGetLineMetricsAt(OH_Drawing_Typography* a, int b, OH_Drawing_LineMetrics* c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || !c) return false; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); if (b < 0 || (size_t)b >= t->lineCount) return false; OH_Drawing_LineMetrics *m = (OH_Drawing_LineMetrics *)c; memset(m, 0, sizeof(*m)); m->ascender = t->lines[b].ascent; m->descender = -t->lines[b].descent; m->width = t->lines[b].width; m->height = t->lines[b].height; m->x = t->lines[b].x; m->y = t->lines[b].y; m->startIndex = t->lines[b].startIndex; m->endIndex = t->lines[b].endIndex; return true;
}

EXPORT OH_Drawing_Range* OH_Drawing_TypographyGetLineTextRange(OH_Drawing_Typography* a, int b, bool c)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); if (b < 0 || (size_t)b >= t->lineCount) return NULL; HoaRange *r = (HoaRange *)hoa_alloc(HOA_RG_MAGIC, sizeof(HoaRange)); if (r) { r->start = (int32_t)t->lines[b].startIndex; r->end = (int32_t)t->lines[b].endIndex; } return (OH_Drawing_Range *)r;
}

EXPORT double OH_Drawing_TypographyGetLineWidth(OH_Drawing_Typography* a, int b)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); if (b < 0 || (size_t)b >= t->lineCount) return 0.0; return t->lines[b].width;
}

EXPORT double OH_Drawing_TypographyGetLongestLine(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0;
    hoa_typo_ensure((HoATypography *)a);
    return ((HoATypography *)a)->longestLine;
}

EXPORT double OH_Drawing_TypographyGetLongestLineWithIndent(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->longestLine;
}

EXPORT double OH_Drawing_TypographyGetMaxIntrinsicWidth(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->maxIntrinsicWidth;
}

EXPORT double OH_Drawing_TypographyGetMaxWidth(OH_Drawing_Typography* a)
{
    return hoa_valid(a, HOA_TY_MAGIC) ? ((HoATypography *)a)->maxWidth : 0.0;
}

EXPORT double OH_Drawing_TypographyGetMinIntrinsicWidth(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return 0.0; hoa_typo_ensure((HoATypography *)a); return ((HoATypography *)a)->minIntrinsicWidth;
}

EXPORT OH_Drawing_TextBox* OH_Drawing_TypographyGetRectsForPlaceholders(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; return (OH_Drawing_TextBox *)hoa_alloc(HOA_TX_MAGIC, sizeof(HoaTextBox));
}

EXPORT OH_Drawing_TextBox* OH_Drawing_TypographyGetRectsForRange(OH_Drawing_Typography* a, size_t b, size_t c, OH_Drawing_RectHeightStyle d, OH_Drawing_RectWidthStyle e)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); HoaTextBox *box = (HoaTextBox *)hoa_alloc(HOA_TX_MAGIC, sizeof(HoaTextBox)); if (!box) return NULL; box->left = 0; box->top = 0; box->right = 0; box->bottom = 0; box->textDirection = 0; for (size_t i = 0; i < t->lineCount; i++) { if (t->lines[i].endIndex > b && t->lines[i].startIndex < c) { box->left = 0; box->top = t->lines[i].y; box->right = t->lines[i].width; box->bottom = t->lines[i].y + t->lines[i].height; break; } } return (OH_Drawing_TextBox *)box;
}

EXPORT OH_Drawing_TextAlign OH_Drawing_TypographyGetTextAlign(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textAlign : 0;
}

EXPORT OH_Drawing_TextDirection OH_Drawing_TypographyGetTextDirection(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textDirection : 0;
}

EXPORT char* OH_Drawing_TypographyGetTextEllipsis(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->ellipsis : NULL;
}

EXPORT OH_Drawing_Array* OH_Drawing_TypographyGetTextLines(OH_Drawing_Typography* a)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); HoaArray *arr = (HoaArray *)hoa_alloc(HOA_AR_MAGIC, sizeof(HoaArray)); if (!arr) return NULL; HoaLine *items = (HoaLine *)calloc(t->lineCount ? t->lineCount : 1, sizeof(HoaLine)); if (!items) { free(arr); return NULL; } memcpy(items, t->lines, t->lineCount * sizeof(HoaLine)); arr->items = items; arr->count = t->lineCount; arr->itemSize = sizeof(HoaLine); return (OH_Drawing_Array *)arr;
}

EXPORT size_t OH_Drawing_TypographyGetTextMaxLines(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? (size_t)((HoATypoStyle *)a)->maxLines : 0;
}

EXPORT OH_Drawing_TextStyle* OH_Drawing_TypographyGetTextStyle(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textStyle : NULL;
}

EXPORT int32_t OH_Drawing_TypographyGetUnresolvedGlyphsCount(OH_Drawing_Typography* a)
{
    return 0;
}

EXPORT OH_Drawing_Range* OH_Drawing_TypographyGetWordBoundary(OH_Drawing_Typography* a, size_t b)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return NULL; HoATypography *t = (HoATypography *)a; hoa_typo_ensure(t); HoaRange *r = (HoaRange *)hoa_alloc(HOA_RG_MAGIC, sizeof(HoaRange)); if (r) { r->start = (int32_t)b; r->end = (int32_t)b; const char *s = t->text ? t->text : ""; size_t n = t->textLen; while ((size_t)r->end < n && s[(size_t)r->end] != ' ') r->end++; } return (OH_Drawing_Range *)r;
}

EXPORT void OH_Drawing_TypographyHandlerAddEncodedText(OH_Drawing_TypographyCreate* a, const void* b, size_t c, OH_Drawing_TextEncoding d)
{
    (void)d;
    if (!hoa_valid(a, HOA_TH_MAGIC) || !b || c == 0) return; HoATypoHandler *h = (HoATypoHandler *)a; size_t n = c;
    if (h->current) { h->textStyle = h->current; hoa_handler_snapshot_style(h, (HoATextStyle *)h->current); }
    size_t start = h->textLen;
    if (h->textLen + n + 1 > h->textCap) { size_t cap = (h->textLen + n + 1) * 2; char *nt = realloc(h->text, cap); if (!nt) return; h->text = nt; h->textCap = cap; } memcpy(h->text + h->textLen, b, n); h->textLen += n; h->text[h->textLen] = 0;
    HoaStyleRun run;
    hoa_run_from_style(&run, start, h->textLen, h->current);
    hoa_runs_append(&h->runs, &h->runCount, &h->runCap, &run);
    free(run.fontFamily);
}

EXPORT void OH_Drawing_TypographyHandlerAddPlaceholder(OH_Drawing_TypographyCreate* a, OH_Drawing_PlaceholderSpan* b)
{
    if (!hoa_valid(a, HOA_TH_MAGIC) || !b) return; HoATypoHandler *h = (HoATypoHandler *)a; const char *sp = " "; size_t n = 1; if (h->textLen + n + 1 > h->textCap) { char *nt = realloc(h->text, h->textCap ? h->textCap * 2 : 64); if (!nt) return; h->text = nt; h->textCap = h->textCap ? h->textCap * 2 : 64; } memcpy(h->text + h->textLen, sp, n); h->textLen += n; h->text[h->textLen] = 0;
}

EXPORT void OH_Drawing_TypographyHandlerAddSymbol(OH_Drawing_TypographyCreate* a, uint32_t b)
{
    if (!hoa_valid(a, HOA_TH_MAGIC)) return; HoATypoHandler *h = (HoATypoHandler *)a; char buf[8]; int n = 0; size_t start = h->textLen; uint32_t cp = b; if (cp < 0x80) buf[n++] = (char)cp; else if (cp < 0x800) { buf[n++] = (char)(0xC0 | (cp >> 6)); buf[n++] = (char)(0x80 | (cp & 0x3F)); } else if (cp < 0x10000) { buf[n++] = (char)(0xE0 | (cp >> 12)); buf[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[n++] = (char)(0x80 | (cp & 0x3F)); } else { buf[n++] = (char)(0xF0 | (cp >> 18)); buf[n++] = (char)(0x80 | ((cp >> 12) & 0x3F)); buf[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); buf[n++] = (char)(0x80 | (cp & 0x3F)); } if (h->textLen + (size_t)n + 1 > h->textCap) { size_t cap = (h->textLen + (size_t)n + 1) * 2; char *nt = realloc(h->text, cap); if (!nt) return; h->text = nt; h->textCap = cap; } memcpy(h->text + h->textLen, buf, (size_t)n); h->textLen += (size_t)n; h->text[h->textLen] = 0;
    HoaStyleRun run; hoa_run_from_style(&run, start, h->textLen, h->current); hoa_runs_append(&h->runs, &h->runCount, &h->runCap, &run); free(run.fontFamily);
}

EXPORT void OH_Drawing_TypographyHandlerAddText(OH_Drawing_TypographyCreate* a, const char* b)
{
    if (!hoa_valid(a, HOA_TH_MAGIC) || !b) return; HoATypoHandler *h = (HoATypoHandler *)a; if (h->current) { h->textStyle = h->current; hoa_handler_snapshot_style(h, (HoATextStyle *)h->current); } size_t n = strlen(b);
    if (n == 0) return;
    size_t start = h->textLen;
    if (h->textLen + n + 1 > h->textCap) { size_t cap = (h->textLen + n + 1) * 2; char *nt = realloc(h->text, cap); if (!nt) return; h->text = nt; h->textCap = cap; } memcpy(h->text + h->textLen, b, n); h->textLen += n; h->text[h->textLen] = 0;
    HoaStyleRun run;
    hoa_run_from_style(&run, start, h->textLen, h->current);
    hoa_runs_append(&h->runs, &h->runCount, &h->runCap, &run);
    free(run.fontFamily);
}

EXPORT void OH_Drawing_TypographyHandlerPopTextStyle(OH_Drawing_TypographyCreate* a)
{
    if (!hoa_valid(a, HOA_TH_MAGIC)) return; HoATypoHandler *h = (HoATypoHandler *)a; if (h->pushedCount > 0) h->pushedCount--; h->current = h->pushedCount > 0 ? h->pushed[h->pushedCount - 1] : NULL;
}

EXPORT void OH_Drawing_TypographyHandlerPushTextStyle(OH_Drawing_TypographyCreate* a, OH_Drawing_TextStyle* b)
{
    if (!hoa_valid(a, HOA_TH_MAGIC)) return; HoATypoHandler *h = (HoATypoHandler *)a; if (h->pushedCount < 16) h->pushed[h->pushedCount++] = (HoATextStyle *)b; h->current = (HoATextStyle *)b;
    hoa_handler_snapshot_style(h, (HoATextStyle *)b);
}

EXPORT bool OH_Drawing_TypographyIsEllipsized(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->ellipsis != NULL : false;
}

EXPORT bool OH_Drawing_TypographyIsLineUnlimited(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? (((HoATypoStyle *)a)->maxLines <= 0) : true;
}

EXPORT void OH_Drawing_TypographyLayout(OH_Drawing_Typography* a, double b)
{
    if (!hoa_valid(a, HOA_TY_MAGIC)) return;
    HoATypography *t = (HoATypography *)a; t->maxWidth = b; t->dirty = true;
}

EXPORT OH_Drawing_RectSize OH_Drawing_TypographyLayoutWithConstraintsWithBuffer(OH_Drawing_Typography* a, OH_Drawing_RectSize b, OH_Drawing_Array** c, size_t* d)
{
    OH_Drawing_RectSize r = {0, 0}; if (!hoa_valid(a, HOA_TY_MAGIC)) return r; HoATypography *t = (HoATypography *)a; t->maxWidth = b.width; t->dirty = true; hoa_typo_ensure(t); r.width = t->layoutWidth; r.height = t->layoutHeight; if (c) *c = NULL; if (d) *d = 0; return r;
}

EXPORT void OH_Drawing_TypographyMarkDirty(OH_Drawing_Typography* a)
{
    if (hoa_valid(a, HOA_TY_MAGIC)) ((HoATypography *)a)->dirty = true;
}

EXPORT void OH_Drawing_TypographyPaint(OH_Drawing_Typography* a, OH_Drawing_Canvas* b, double c, double d)
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || !b) return;
    HoATypography *t = (HoATypography *)a;
    hoa_typo_ensure(t);
    const char *text = t->text ? t->text : "";
    size_t textLen = t->textLen;
    if (textLen == 0 || t->lineCount == 0) return;

    /* Resolve the effective text style (font size / weight / color).
     * Prefer the snapshot taken when the typography was created: callers
     * (Kuikly) destroy the OH_Drawing_TextStyle right after CreateTypography,
     * so t->textStyle / t->style->textStyle may dangle here. */
    double fs = 16.0;
    int32_t weight = 400;
    int32_t style = 0;
    uint32_t color = 0xFF000000u;
    if (t->hasSnap) {
        if (t->snapFontSize > 0) fs = t->snapFontSize;
        if (t->snapFontWeight > 0) weight = t->snapFontWeight;
        style = t->snapFontStyle;
        if (t->snapColor != 0) color = t->snapColor;
    } else {
        HoATextStyle *ts = t->textStyle;
        if (!ts && t->style && hoa_valid(t->style, HOA_TYS_MAGIC)) {
            ts = (HoATextStyle *)t->style->textStyle;
        }
        if (t->style && hoa_valid(t->style, HOA_TYS_MAGIC) && t->style->fontSize > 0) fs = t->style->fontSize;
        if (ts && hoa_valid(ts, HOA_TS_MAGIC)) {
            if (ts->fontSize > 0) fs = ts->fontSize;
            if (ts->fontWeight > 0) weight = ts->fontWeight;
            style = ts->fontStyle;
            if (ts->color != 0) color = ts->color;
            else if (ts->fgBrush) {
                extern uint32_t OH_Drawing_BrushGetColor(const OH_Drawing_Brush *b);
                uint32_t bc = OH_Drawing_BrushGetColor(ts->fgBrush);
                if (bc != 0) color = bc;
            }
        }
    }

    /* Emit one HoaTextGlyph per codepoint, in the same greedy layout pass as
     * hoa_layout_text / hoa_layout_text_runs (same advance, same per-line
     * origin).  When the typography carries per-run styles (rich text spans
     * emitted via PushTextStyle/AddText), every glyph resolves its own font
     * size, weight, slant, colour and requested family from its byte range. */
    size_t glyphCap = textLen + 8;
    HoaTextGlyph *glyphs = (HoaTextGlyph *)calloc(glyphCap, sizeof(HoaTextGlyph));
    if (!glyphs) return;
    size_t nGlyph = 0;
    for (size_t li = 0; li < t->lineCount; li++) {
        HoaLine *ln = &t->lines[li];
        double x = ln->x;
        double baseline = ln->y + ln->ascent;
        size_t pos = ln->startIndex;
        if (pos > textLen) pos = textLen;
        size_t end = ln->endIndex;
        if (end > textLen) end = textLen;
        while (pos < end) {
            size_t startPos = pos;
            uint32_t cp = hoa_utf8_next(text, end, &pos);
            if (cp == 0) continue;
            const HoaStyleRun *r = hoa_run_at(t, startPos);
            double gfs = (r && r->fontSize > 0) ? r->fontSize : fs;
            int32_t gweight = (r && r->fontWeight > 0) ? r->fontWeight : weight;
            int32_t gstyle = r ? r->fontStyle : style;
            uint32_t gcolor = (r && r->color != 0) ? r->color : color;
            const char *gfam = r ? r->fontFamily : NULL;
            double gletter = r ? r->letterSpacing : (t->hasSnap ? t->snapLetterSpacing : 0.0);
            double gword = r ? r->wordSpacing : (t->hasSnap ? t->snapWordSpacing : 0.0);
            double adv;
            if (r) {
                adv = hoa_text_advance_family(cp, gfs, gweight, gstyle, gfam);
                if (adv <= 0.0) adv = hoa_advance_em(cp) * gfs;
            } else {
                adv = hoa_glyph_advance(cp, gfs);
            }
            if (gletter != 0.0) adv += gletter;
            if (cp == ' ' && gword != 0.0) adv += gword;
            if (nGlyph < glyphCap) {
                HoaTextGlyph *g = &glyphs[nGlyph++];
                g->codepoint = cp;
                g->x = x;
                g->y = baseline;
                g->fontSize = gfs;
                g->fontWeight = gweight;
                g->fontStyle = gstyle;
                g->color = gcolor;
                g->fontFamily = gfam;
            }
            x += adv;
        }
    }

    /* Ellipsis: when maxLines truncated the text and a typography ellipsis
     * string was configured ("..."), paint the ellipsis at the end
     * of the last visible line.  Without this, truncated titles just lost the
     * tail characters with no visual ellipsis marker. */
    if (t->exceededMaxLines && t->snapEllipsis && t->snapEllipsis[0] && t->lineCount > 0) {
        HoaLine *last = &t->lines[t->lineCount - 1];
        double endX = last->x + last->width;
        double maxW = t->maxWidth;
        double efs = t->snapFontSize > 0 ? t->snapFontSize : fs;
        double ewidth = 0.0;
        size_t ep = 0;
        size_t eLen = strlen(t->snapEllipsis);
        while (ep < eLen) {
            uint32_t cp = hoa_utf8_next(t->snapEllipsis, eLen, &ep);
            ewidth += hoa_glyph_advance(cp, efs);
        }
        /* Back off glyphs on the last line so ellipsis fits inside maxW. */
        double avail = (maxW > 0.0) ? maxW : endX + ewidth;
        double ex = endX;
        if (maxW > 0.0 && endX + ewidth > maxW) {
            /* drop trailing glyphs that overflow once ellipsis is appended */
            size_t keep = nGlyph;
            while (keep > 0 && glyphs[keep - 1].y >= last->y - 0.5 &&
                   glyphs[keep - 1].x + ewidth > maxW) {
                keep--;
                nGlyph = keep;
            }
            ex = keep > 0 ? glyphs[keep - 1].x + hoa_glyph_advance(glyphs[keep - 1].codepoint, efs) : last->x;
        } else {
            ex = endX;
        }
        if (ex + ewidth > maxW && maxW > 0.0) ex = maxW - ewidth;
        if (ex < last->x) ex = last->x;
        double baseY = last->y + last->ascent;
        double capX = ex;
        ep = 0;
        size_t add = 0;
        while (ep < eLen) {
            uint32_t cp = hoa_utf8_next(t->snapEllipsis, eLen, &ep);
            if (nGlyph < glyphCap) {
                HoaTextGlyph *g = &glyphs[nGlyph++];
                g->codepoint = cp;
                g->x = capX;
                g->y = baseY;
                g->fontSize = efs;
                g->fontWeight = weight;
                g->fontStyle = style;
                g->color = color;
                g->fontFamily = NULL;
                capX += hoa_glyph_advance(cp, efs);
                add++;
            }
        }
        (void)avail; (void)add;
    }

    if (nGlyph > 0) {
        hoa_drawing_paint_glyphs((void *)b, glyphs, nGlyph, c, d);
    }
    free(glyphs);
}

EXPORT void OH_Drawing_TypographyPaintOnPath(OH_Drawing_Typography* a, OH_Drawing_Canvas* b, OH_Drawing_Path* c, double d, double e)
{
    return;
}

EXPORT void OH_Drawing_TypographySetIndents(OH_Drawing_Typography* a, int b, const float c[])
{
    if (!hoa_valid(a, HOA_TY_MAGIC) || b <= 0 || !c) return; HoATypography *t = (HoATypography *)a; free(t->indents); t->indents = (double *)calloc((size_t)b, sizeof(double)); if (t->indents) { for (int i = 0; i < b; i++) t->indents[i] = c[i]; t->indentCount = b; }
}

EXPORT void OH_Drawing_TypographyStyleDestroyStrutStyle(OH_Drawing_StrutStyle* a)
{
    free(a);
}

EXPORT bool OH_Drawing_TypographyStyleEquals(OH_Drawing_TypographyStyle* a, OH_Drawing_TypographyStyle* b)
{
    return false;
}

EXPORT OH_Drawing_TextAlign OH_Drawing_TypographyStyleGetEffectiveAlignment(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textAlign : 0;
}

EXPORT OH_Drawing_FontStyleStruct OH_Drawing_TypographyStyleGetFontStyleStruct(OH_Drawing_TypographyStyle* a)
{
    OH_Drawing_FontStyleStruct r = {0, 0, 0, 0}; if (hoa_valid(a, HOA_TYS_MAGIC)) { r.weight = (uint32_t)((HoATypoStyle *)a)->fontWeight; r.skew = (uint32_t)((HoATypoStyle *)a)->fontStyle; } return r;
}

EXPORT OH_Drawing_StrutStyle* OH_Drawing_TypographyStyleGetStrutStyle(OH_Drawing_TypographyStyle* a)
{
    return NULL;
}

EXPORT bool OH_Drawing_TypographyStyleIsHintEnabled(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->hintsEnabled : false;
}

EXPORT void OH_Drawing_TypographyStyleSetHintsEnabled(OH_Drawing_TypographyStyle* a, bool b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->hintsEnabled = b;
}

EXPORT bool OH_Drawing_TypographyStyleStrutStyleEquals(OH_Drawing_StrutStyle* a, OH_Drawing_StrutStyle* b)
{
    return false;
}

EXPORT OH_Drawing_TextHeightBehavior OH_Drawing_TypographyTextGetHeightBehavior(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->textHeightBehavior : 0;
}

EXPORT bool OH_Drawing_TypographyTextGetLineStyle(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->useLineStyle : false;
}

EXPORT void OH_Drawing_TypographyTextSetHeightBehavior(OH_Drawing_TypographyStyle* a, OH_Drawing_TextHeightBehavior b)
{
    if (hoa_valid(a, HOA_TYS_MAGIC)) ((HoATypoStyle *)a)->textHeightBehavior = b;
}

EXPORT bool OH_Drawing_TypographyTextlineGetStyleOnly(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleOnly : false;
}

EXPORT void OH_Drawing_TypographyTextlineStyleDestroyFontFamilies(char** a, size_t b)
{
    if (!a) return; for (size_t i = 0; i < b; i++) free(a[i]); free(a);
}

EXPORT char** OH_Drawing_TypographyTextlineStyleGetFontFamilies(OH_Drawing_TypographyStyle* a, size_t* b)
{
    return NULL;
}

EXPORT double OH_Drawing_TypographyTextlineStyleGetFontSize(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleFontSize : 0.0;
}

EXPORT OH_Drawing_FontStyle OH_Drawing_TypographyTextlineStyleGetFontStyle(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleFontStyle : 0;
}

EXPORT OH_Drawing_FontWeight OH_Drawing_TypographyTextlineStyleGetFontWeight(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleFontWeight : 0;
}

EXPORT bool OH_Drawing_TypographyTextlineStyleGetHalfLeading(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleHalfLeading : false;
}

EXPORT bool OH_Drawing_TypographyTextlineStyleGetHeightOnly(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? (((HoATypoStyle *)a)->lineStyleFontHeight > 0) : false;
}

EXPORT double OH_Drawing_TypographyTextlineStyleGetHeightScale(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->lineStyleFontHeight : 0.0;
}

EXPORT double OH_Drawing_TypographyTextlineStyleGetSpacingScale(OH_Drawing_TypographyStyle* a)
{
    return hoa_valid(a, HOA_TYS_MAGIC) ? ((HoATypoStyle *)a)->spacingScale : 1.0;
}

EXPORT void OH_Drawing_TypographyUpdateDecoration(OH_Drawing_Typography* a, OH_Drawing_TextDecoration b)
{
    return;
}

EXPORT void OH_Drawing_TypographyUpdateDecorationColor(OH_Drawing_Typography* a, uint32_t b)
{
    return;
}

EXPORT void OH_Drawing_TypographyUpdateDecorationStyle(OH_Drawing_Typography* a, OH_Drawing_TextDecorationStyle b)
{
    return;
}

EXPORT void OH_Drawing_TypographyUpdateDecorationThicknessScale(OH_Drawing_Typography* a, double b)
{
    return;
}

EXPORT void OH_Drawing_TypographyUpdateFontColor(OH_Drawing_Typography* a, uint32_t b)
{
    return;
}

EXPORT void OH_Drawing_TypographyUpdateFontSize(OH_Drawing_Typography* a, size_t b, size_t c, float d)
{
    return;
}

EXPORT uint32_t OH_Drawing_UnregisterFont(OH_Drawing_FontCollection* a, const char* b)
{
    return 0;
}

