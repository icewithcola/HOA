/* Auto-generated OH_Drawing_* stubs for libnative_drawing.so */
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>

void OH_Drawing_AddTextStyleDecoration(void) {}
void OH_Drawing_ClearFontCaches(void) {}
void *OH_Drawing_CopyTextShadow(void) { return calloc(1, 64); }
void *OH_Drawing_CopyTextStyle(void) { return calloc(1, 64); }
void *OH_Drawing_CopyTypographyStyle(void) { return calloc(1, 64); }
void *OH_Drawing_CreateFontCollection(void) { return calloc(1, 64); }
void *OH_Drawing_CreateFontDescriptor(void) { return calloc(1, 64); }
void *OH_Drawing_CreateFontParser(void) { return calloc(1, 64); }
void *OH_Drawing_CreateLineTypography(void) { return calloc(1, 64); }
void *OH_Drawing_CreateSharedFontCollection(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTextShadow(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTextStyle(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTextTab(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTypography(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTypographyHandler(void) { return calloc(1, 64); }
void *OH_Drawing_CreateTypographyStyle(void) { return calloc(1, 64); }
static uint8_t g_global_font_collection[64];

void OH_Drawing_DestroyFontCollection(void *p) { if (p && p != g_global_font_collection) free(p); }
void OH_Drawing_DestroyFontDescriptor(void *p) { free(p); }
void OH_Drawing_DestroyFontDescriptors(void *p) { free(p); }
void OH_Drawing_DestroyFontFullDescriptor(void *p) { free(p); }
void OH_Drawing_DestroyFontFullDescriptors(void *p) { free(p); }
void OH_Drawing_DestroyFontParser(void *p) { free(p); }
void OH_Drawing_DestroyFontVariationAxis(void *p) { free(p); }
void OH_Drawing_DestroyFontVariationInstance(void *p) { free(p); }
void OH_Drawing_DestroyLineMetrics(void *p) { free(p); }
void OH_Drawing_DestroyLineTypography(void *p) { free(p); }
void OH_Drawing_DestroyPositionAndAffinity(void *p) { free(p); }
void OH_Drawing_DestroyRunGlyphAdvances(void *p) { free(p); }
void OH_Drawing_DestroyRunGlyphs(void *p) { free(p); }
void OH_Drawing_DestroyRunImageBounds(void *p) { free(p); }
void OH_Drawing_DestroyRunPositions(void *p) { free(p); }
void OH_Drawing_DestroyRunStringIndices(void *p) { free(p); }
void OH_Drawing_DestroyRuns(void *p) { free(p); }
void OH_Drawing_DestroySystemFontConfigInfo(void *p) { free(p); }
void OH_Drawing_DestroySystemFontFullNames(void *p) { free(p); }
void OH_Drawing_DestroySystemFontList(void *p) { free(p); }
void OH_Drawing_DestroyTextLine(void *p) { free(p); }
void OH_Drawing_DestroyTextLines(void *p) { free(p); }
void OH_Drawing_DestroyTextShadow(void *p) { free(p); }
void OH_Drawing_DestroyTextShadows(void *p) { free(p); }
void OH_Drawing_DestroyTextStyle(void *p) { free(p); }
void OH_Drawing_DestroyTextTab(void *p) { free(p); }
void OH_Drawing_DestroyTypography(void *p) { free(p); }
void OH_Drawing_DestroyTypographyHandler(void *p) { free(p); }
void OH_Drawing_DestroyTypographyStyle(void *p) { free(p); }
void OH_Drawing_DisableFontCollectionFallback(void) {}
void OH_Drawing_DisableFontCollectionSystemFont(void) {}
void *OH_Drawing_FontParserGetFontByName(void) { return NULL; }
void *OH_Drawing_FontParserGetSystemFontList(void) { return NULL; }
intptr_t OH_Drawing_GetAffinityFromPositionAndAffinity(void) { return 0; }
float OH_Drawing_GetBottomFromTextBox(void) { return 0.0f; }
intptr_t OH_Drawing_GetDrawingArraySize(void) { return 0; }
intptr_t OH_Drawing_GetEndFromRange(void) { return 0; }
void *OH_Drawing_GetFontCollectionGlobalInstance(void) { return g_global_font_collection; }
intptr_t OH_Drawing_GetFontCountFromBuffer(void) { return 0; }
intptr_t OH_Drawing_GetFontCountFromFile(void) { return 0; }
void *OH_Drawing_GetFontDescriptorByFullName(void) { return NULL; }
void *OH_Drawing_GetFontFullDescriptorAttributeArray(void) { return NULL; }
intptr_t OH_Drawing_GetFontFullDescriptorAttributeBool(void) { return 0; }
intptr_t OH_Drawing_GetFontFullDescriptorAttributeInt(void) { return 0; }
intptr_t OH_Drawing_GetFontFullDescriptorAttributeString(void) { return 0; }
void *OH_Drawing_GetFontFullDescriptorByFullName(void) { return NULL; }
void *OH_Drawing_GetFontFullDescriptorByIndex(void) { return NULL; }
void *OH_Drawing_GetFontFullDescriptorsFromPath(void) { return NULL; }
void *OH_Drawing_GetFontFullDescriptorsFromStream(void) { return NULL; }
void *OH_Drawing_GetFontPathsByType(void) { return NULL; }
intptr_t OH_Drawing_GetFontUnicodeArrayFromBuffer(void) { return 0; }
intptr_t OH_Drawing_GetFontUnicodeArrayFromFile(void) { return 0; }
intptr_t OH_Drawing_GetFontVariationAxisAttributeDouble(void) { return 0; }
intptr_t OH_Drawing_GetFontVariationAxisAttributeInt(void) { return 0; }
intptr_t OH_Drawing_GetFontVariationAxisAttributeStr(void) { return 0; }
void *OH_Drawing_GetFontVariationAxisByIndex(void) { return NULL; }
intptr_t OH_Drawing_GetFontVariationInstanceAttributeStr(void) { return 0; }
void *OH_Drawing_GetFontVariationInstanceByIndex(void) { return NULL; }
void *OH_Drawing_GetFontVariationInstanceCoordinate(void) { return NULL; }
float OH_Drawing_GetLeftFromTextBox(void) { return 0.0f; }
intptr_t OH_Drawing_GetPositionFromPositionAndAffinity(void) { return 0; }
void *OH_Drawing_GetRangeByArrayIndex(void) { return NULL; }
float OH_Drawing_GetRightFromTextBox(void) { return 0.0f; }
void *OH_Drawing_GetRunByIndex(void) { return NULL; }
void *OH_Drawing_GetRunFont(void) { return NULL; }
void *OH_Drawing_GetRunGlyphAdvanceByIndex(void) { return NULL; }
void *OH_Drawing_GetRunGlyphAdvances(void) { return NULL; }
intptr_t OH_Drawing_GetRunGlyphCount(void) { return 0; }
void *OH_Drawing_GetRunGlyphs(void) { return NULL; }
intptr_t OH_Drawing_GetRunGlyphsByIndex(void) { return 0; }
void *OH_Drawing_GetRunImageBounds(void) { return NULL; }
void *OH_Drawing_GetRunPositions(void) { return NULL; }
void *OH_Drawing_GetRunPositionsByIndex(void) { return NULL; }
void *OH_Drawing_GetRunStringIndices(void) { return NULL; }
intptr_t OH_Drawing_GetRunStringIndicesByIndex(void) { return 0; }
void OH_Drawing_GetRunStringRange(void) {}
intptr_t OH_Drawing_GetRunTextDirection(void) { return 0; }
float OH_Drawing_GetRunTypographicBounds(void) { return 0.0f; }
intptr_t OH_Drawing_GetSizeOfTextBox(void) { return 0; }
intptr_t OH_Drawing_GetStartFromRange(void) { return 0; }
void *OH_Drawing_GetSystemFontConfigInfo(void) { return NULL; }
void *OH_Drawing_GetSystemFontFullNameByIndex(void) { return NULL; }
void *OH_Drawing_GetSystemFontFullNamesByType(void) { return NULL; }
intptr_t OH_Drawing_GetTextDirectionFromTextBox(void) { return 0; }
void *OH_Drawing_GetTextLineByIndex(void) { return NULL; }
intptr_t OH_Drawing_GetTextStyleAttributeDouble(void) { return 0; }
intptr_t OH_Drawing_GetTextStyleAttributeInt(void) { return 0; }
intptr_t OH_Drawing_GetTextTabAlignment(void) { return 0; }
float OH_Drawing_GetTextTabLocation(void) { return 0.0f; }
float OH_Drawing_GetTopFromTextBox(void) { return 0.0f; }
intptr_t OH_Drawing_GetTypographyAttributeBool(void) { return 0; }
intptr_t OH_Drawing_GetTypographyStyleAttributeBool(void) { return 0; }
intptr_t OH_Drawing_GetTypographyStyleAttributeDouble(void) { return 0; }
intptr_t OH_Drawing_GetTypographyStyleAttributeDoubleArray(void) { return 0; }
intptr_t OH_Drawing_GetTypographyStyleAttributeInt(void) { return 0; }
bool OH_Drawing_IsFontSupportedFromBuffer(void) { return false; }
bool OH_Drawing_IsFontSupportedFromPath(void) { return false; }
intptr_t OH_Drawing_LineMetricsGetSize(void) { return 0; }
void *OH_Drawing_LineTypographyCreateLine(void) { return calloc(1, 64); }
intptr_t OH_Drawing_LineTypographyGetLineBreak(void) { return 0; }
void *OH_Drawing_MatchFontDescriptors(void) { return NULL; }
intptr_t OH_Drawing_RegisterFont(void) { return 0; }
intptr_t OH_Drawing_RegisterFontBuffer(void) { return 0; }
intptr_t OH_Drawing_RegisterFontBufferByIndex(void) { return 0; }
intptr_t OH_Drawing_RegisterFontByIndex(void) { return 0; }
intptr_t OH_Drawing_ReleaseArrayBuffer(void) { return 0; }
void OH_Drawing_ReleaseRangeBuffer(void) {}
void OH_Drawing_RemoveTextStyleDecoration(void) {}
void OH_Drawing_RunPaint(void) {}
void OH_Drawing_SetTextHighContrast(void) {}
void OH_Drawing_SetTextShadow(void) {}
intptr_t OH_Drawing_SetTextStyleAttributeDouble(void) { return 0; }
intptr_t OH_Drawing_SetTextStyleAttributeInt(void) { return 0; }
void OH_Drawing_SetTextStyleBackgroundBrush(void) {}
void OH_Drawing_SetTextStyleBackgroundPen(void) {}
void OH_Drawing_SetTextStyleBadgeType(void) {}
void OH_Drawing_SetTextStyleBaseLine(void) {}
void OH_Drawing_SetTextStyleColor(void) {}
void OH_Drawing_SetTextStyleDecoration(void) {}
void OH_Drawing_SetTextStyleDecorationColor(void) {}
void OH_Drawing_SetTextStyleDecorationStyle(void) {}
void OH_Drawing_SetTextStyleDecorationThicknessScale(void) {}
void OH_Drawing_SetTextStyleEllipsis(void) {}
void OH_Drawing_SetTextStyleEllipsisModal(void) {}
void OH_Drawing_SetTextStyleFontFamilies(void) {}
void OH_Drawing_SetTextStyleFontHeight(void) {}
void OH_Drawing_SetTextStyleFontSize(void) {}
void OH_Drawing_SetTextStyleFontStyle(void) {}
void OH_Drawing_SetTextStyleFontStyleStruct(void) {}
void OH_Drawing_SetTextStyleFontWeight(void) {}
void OH_Drawing_SetTextStyleForegroundBrush(void) {}
void OH_Drawing_SetTextStyleForegroundPen(void) {}
void OH_Drawing_SetTextStyleHalfLeading(void) {}
void OH_Drawing_SetTextStyleLetterSpacing(void) {}
void OH_Drawing_SetTextStyleLocale(void) {}
void OH_Drawing_SetTextStyleWordSpacing(void) {}
void OH_Drawing_SetTextUndefinedGlyphDisplay(void) {}
intptr_t OH_Drawing_SetTypographyAttributeBool(void) { return 0; }
intptr_t OH_Drawing_SetTypographyStyleAttributeBool(void) { return 0; }
intptr_t OH_Drawing_SetTypographyStyleAttributeDouble(void) { return 0; }
intptr_t OH_Drawing_SetTypographyStyleAttributeDoubleArray(void) { return 0; }
intptr_t OH_Drawing_SetTypographyStyleAttributeInt(void) { return 0; }
void OH_Drawing_SetTypographyStyleFontStyleStruct(void) {}
void OH_Drawing_SetTypographyStyleTextStrutStyle(void) {}
void OH_Drawing_SetTypographyTextAlign(void) {}
void OH_Drawing_SetTypographyTextAutoSpace(void) {}
void OH_Drawing_SetTypographyTextBreakStrategy(void) {}
void OH_Drawing_SetTypographyTextDirection(void) {}
void OH_Drawing_SetTypographyTextEllipsis(void) {}
void OH_Drawing_SetTypographyTextEllipsisModal(void) {}
void OH_Drawing_SetTypographyTextFontFamily(void) {}
void OH_Drawing_SetTypographyTextFontHeight(void) {}
void OH_Drawing_SetTypographyTextFontSize(void) {}
void OH_Drawing_SetTypographyTextFontStyle(void) {}
void OH_Drawing_SetTypographyTextFontWeight(void) {}
void OH_Drawing_SetTypographyTextHalfLeading(void) {}
void OH_Drawing_SetTypographyTextLineStyleFontFamilies(void) {}
void OH_Drawing_SetTypographyTextLineStyleFontHeight(void) {}
void OH_Drawing_SetTypographyTextLineStyleFontSize(void) {}
void OH_Drawing_SetTypographyTextLineStyleFontStyle(void) {}
void OH_Drawing_SetTypographyTextLineStyleFontWeight(void) {}
void OH_Drawing_SetTypographyTextLineStyleHalfLeading(void) {}
void OH_Drawing_SetTypographyTextLineStyleOnly(void) {}
void OH_Drawing_SetTypographyTextLineStyleSpacingScale(void) {}
void OH_Drawing_SetTypographyTextLocale(void) {}
void OH_Drawing_SetTypographyTextMaxLines(void) {}
void OH_Drawing_SetTypographyTextSplitRatio(void) {}
void OH_Drawing_SetTypographyTextStyle(void) {}
void OH_Drawing_SetTypographyTextTab(void) {}
void OH_Drawing_SetTypographyTextTrailingSpaceOptimized(void) {}
void OH_Drawing_SetTypographyTextUseLineStyle(void) {}
void OH_Drawing_SetTypographyTextWordBreakType(void) {}
void OH_Drawing_SetTypographyVerticalAlignment(void) {}
void *OH_Drawing_TextLineCreateTruncatedLine(void) { return calloc(1, 64); }
void OH_Drawing_TextLineEnumerateCaretOffsets(void) {}
double OH_Drawing_TextLineGetAlignmentOffset(void) { return 0.0; }
double OH_Drawing_TextLineGetGlyphCount(void) { return 0.0; }
void *OH_Drawing_TextLineGetGlyphRuns(void) { return NULL; }
void *OH_Drawing_TextLineGetImageBounds(void) { return NULL; }
double OH_Drawing_TextLineGetOffsetForStringIndex(void) { return 0.0; }
intptr_t OH_Drawing_TextLineGetStringIndexForPosition(void) { return 0; }
void OH_Drawing_TextLineGetTextRange(void) {}
double OH_Drawing_TextLineGetTrailingSpaceWidth(void) { return 0.0; }
double OH_Drawing_TextLineGetTypographicBounds(void) { return 0.0; }
void OH_Drawing_TextLinePaint(void) {}
void OH_Drawing_TextStyleAddFontFeature(void) {}
void OH_Drawing_TextStyleAddFontVariation(void) {}
void OH_Drawing_TextStyleAddFontVariationWithNormalization(void) {}
void OH_Drawing_TextStyleAddShadow(void) {}
void OH_Drawing_TextStyleClearFontFeature(void) {}
void OH_Drawing_TextStyleClearShadows(void) {}
void OH_Drawing_TextStyleDestroyFontFamilies(void) {}
void OH_Drawing_TextStyleDestroyFontFeatures(void) {}
void OH_Drawing_TextStyleGetBackgroundBrush(void) {}
void OH_Drawing_TextStyleGetBackgroundPen(void) {}
intptr_t OH_Drawing_TextStyleGetBaseline(void) { return 0; }
double OH_Drawing_TextStyleGetBaselineShift(void) { return 0.0; }
intptr_t OH_Drawing_TextStyleGetColor(void) { return 0; }
intptr_t OH_Drawing_TextStyleGetDecorationStyle(void) { return 0; }
void *OH_Drawing_TextStyleGetFontFamilies(void) { return NULL; }
intptr_t OH_Drawing_TextStyleGetFontFeatureSize(void) { return 0; }
void *OH_Drawing_TextStyleGetFontFeatures(void) { return NULL; }
double OH_Drawing_TextStyleGetFontHeight(void) { return 0.0; }
bool OH_Drawing_TextStyleGetFontMetrics(void) { return false; }
double OH_Drawing_TextStyleGetFontSize(void) { return 0.0; }
intptr_t OH_Drawing_TextStyleGetFontStyle(void) { return 0; }
intptr_t OH_Drawing_TextStyleGetFontStyleStruct(void) { return 0; }
intptr_t OH_Drawing_TextStyleGetFontWeight(void) { return 0; }
void OH_Drawing_TextStyleGetForegroundBrush(void) {}
void OH_Drawing_TextStyleGetForegroundPen(void) {}
bool OH_Drawing_TextStyleGetHalfLeading(void) { return false; }
double OH_Drawing_TextStyleGetLetterSpacing(void) { return 0.0; }
void *OH_Drawing_TextStyleGetLocale(void) { return NULL; }
intptr_t OH_Drawing_TextStyleGetShadowCount(void) { return 0; }
void *OH_Drawing_TextStyleGetShadowWithIndex(void) { return NULL; }
void *OH_Drawing_TextStyleGetShadows(void) { return NULL; }
double OH_Drawing_TextStyleGetWordSpacing(void) { return 0.0; }
bool OH_Drawing_TextStyleIsAttributeMatched(void) { return false; }
bool OH_Drawing_TextStyleIsEqual(void) { return false; }
bool OH_Drawing_TextStyleIsEqualByFont(void) { return false; }
bool OH_Drawing_TextStyleIsPlaceholder(void) { return false; }
void OH_Drawing_TextStyleSetBackgroundRect(void) {}
void OH_Drawing_TextStyleSetBaselineShift(void) {}
void OH_Drawing_TextStyleSetPlaceholder(void) {}
void OH_Drawing_TypographyDestroyEllipsis(void) {}
void OH_Drawing_TypographyDestroyLineFontMetrics(void) {}
void OH_Drawing_TypographyDestroyTextBox(void) {}
bool OH_Drawing_TypographyDidExceedMaxLines(void) { return false; }
double OH_Drawing_TypographyGetAlphabeticBaseline(void) { return 0.0; }
void *OH_Drawing_TypographyGetCharacterPositionAtCoordinateWithBuffer(void) { return NULL; }
void *OH_Drawing_TypographyGetCharacterRangeForGlyphRangeWithBuffer(void) { return NULL; }
intptr_t OH_Drawing_TypographyGetEffectiveAlignment(void) { return 0; }
void *OH_Drawing_TypographyGetGlyphPositionAtCoordinate(void) { return NULL; }
void *OH_Drawing_TypographyGetGlyphPositionAtCoordinateWithCluster(void) { return NULL; }
void *OH_Drawing_TypographyGetGlyphRangeForCharacterRangeWithBuffer(void) { return NULL; }
double OH_Drawing_TypographyGetHeight(void) { return 0.0; }
double OH_Drawing_TypographyGetIdeographicBaseline(void) { return 0.0; }
float OH_Drawing_TypographyGetIndentsWithIndex(void) { return 0.0f; }
intptr_t OH_Drawing_TypographyGetLineCount(void) { return 0; }
void *OH_Drawing_TypographyGetLineFontMetrics(void) { return NULL; }
double OH_Drawing_TypographyGetLineHeight(void) { return 0.0; }
bool OH_Drawing_TypographyGetLineInfo(void) { return false; }
void *OH_Drawing_TypographyGetLineMetrics(void) { return NULL; }
bool OH_Drawing_TypographyGetLineMetricsAt(void) { return false; }
void *OH_Drawing_TypographyGetLineTextRange(void) { return NULL; }
double OH_Drawing_TypographyGetLineWidth(void) { return 0.0; }
double OH_Drawing_TypographyGetLongestLine(void) { return 0.0; }
double OH_Drawing_TypographyGetLongestLineWithIndent(void) { return 0.0; }
double OH_Drawing_TypographyGetMaxIntrinsicWidth(void) { return 0.0; }
double OH_Drawing_TypographyGetMaxWidth(void) { return 0.0; }
double OH_Drawing_TypographyGetMinIntrinsicWidth(void) { return 0.0; }
void *OH_Drawing_TypographyGetRectsForPlaceholders(void) { return NULL; }
void *OH_Drawing_TypographyGetRectsForRange(void) { return NULL; }
intptr_t OH_Drawing_TypographyGetTextAlign(void) { return 0; }
intptr_t OH_Drawing_TypographyGetTextDirection(void) { return 0; }
void *OH_Drawing_TypographyGetTextEllipsis(void) { return NULL; }
void *OH_Drawing_TypographyGetTextLines(void) { return NULL; }
intptr_t OH_Drawing_TypographyGetTextMaxLines(void) { return 0; }
void *OH_Drawing_TypographyGetTextStyle(void) { return NULL; }
intptr_t OH_Drawing_TypographyGetUnresolvedGlyphsCount(void) { return 0; }
void *OH_Drawing_TypographyGetWordBoundary(void) { return NULL; }
void OH_Drawing_TypographyHandlerAddEncodedText(void) {}
void OH_Drawing_TypographyHandlerAddPlaceholder(void) {}
void OH_Drawing_TypographyHandlerAddSymbol(void) {}
void OH_Drawing_TypographyHandlerAddText(void) {}
void OH_Drawing_TypographyHandlerPopTextStyle(void) {}
void OH_Drawing_TypographyHandlerPushTextStyle(void) {}
bool OH_Drawing_TypographyIsEllipsized(void) { return false; }
bool OH_Drawing_TypographyIsLineUnlimited(void) { return false; }
void OH_Drawing_TypographyLayout(void) {}
intptr_t OH_Drawing_TypographyLayoutWithConstraintsWithBuffer(void) { return 0; }
void OH_Drawing_TypographyMarkDirty(void) {}
void OH_Drawing_TypographyPaint(void) {}
void OH_Drawing_TypographyPaintOnPath(void) {}
void OH_Drawing_TypographySetIndents(void) {}
void OH_Drawing_TypographyStyleDestroyStrutStyle(void) {}
bool OH_Drawing_TypographyStyleEquals(void) { return false; }
intptr_t OH_Drawing_TypographyStyleGetEffectiveAlignment(void) { return 0; }
intptr_t OH_Drawing_TypographyStyleGetFontStyleStruct(void) { return 0; }
void *OH_Drawing_TypographyStyleGetStrutStyle(void) { return NULL; }
bool OH_Drawing_TypographyStyleIsHintEnabled(void) { return false; }
void OH_Drawing_TypographyStyleSetHintsEnabled(void) {}
bool OH_Drawing_TypographyStyleStrutStyleEquals(void) { return false; }
intptr_t OH_Drawing_TypographyTextGetHeightBehavior(void) { return 0; }
bool OH_Drawing_TypographyTextGetLineStyle(void) { return false; }
void OH_Drawing_TypographyTextSetHeightBehavior(void) {}
bool OH_Drawing_TypographyTextlineGetStyleOnly(void) { return false; }
void OH_Drawing_TypographyTextlineStyleDestroyFontFamilies(void) {}
void *OH_Drawing_TypographyTextlineStyleGetFontFamilies(void) { return NULL; }
double OH_Drawing_TypographyTextlineStyleGetFontSize(void) { return 0.0; }
intptr_t OH_Drawing_TypographyTextlineStyleGetFontStyle(void) { return 0; }
intptr_t OH_Drawing_TypographyTextlineStyleGetFontWeight(void) { return 0; }
bool OH_Drawing_TypographyTextlineStyleGetHalfLeading(void) { return false; }
bool OH_Drawing_TypographyTextlineStyleGetHeightOnly(void) { return false; }
double OH_Drawing_TypographyTextlineStyleGetHeightScale(void) { return 0.0; }
double OH_Drawing_TypographyTextlineStyleGetSpacingScale(void) { return 0.0; }
void OH_Drawing_TypographyUpdateDecoration(void) {}
void OH_Drawing_TypographyUpdateDecorationColor(void) {}
void OH_Drawing_TypographyUpdateDecorationStyle(void) {}
void OH_Drawing_TypographyUpdateDecorationThicknessScale(void) {}
void OH_Drawing_TypographyUpdateFontColor(void) {}
void OH_Drawing_TypographyUpdateFontSize(void) {}
intptr_t OH_Drawing_UnregisterFont(void) { return 0; }
