/*
 * Copyright (c) 2026 Huawei Device Co., Ltd.
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *     http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

// Fallback definitions for OHOS image/drawing NDK symbols referenced by
// ace_static_ndk on arkui-x Android where image_ndk and text_ndk are absent.

#include "drawing_text_typography.h"
#include "pixelmap_native_impl.h"

OH_PixelmapNative::OH_PixelmapNative(std::shared_ptr<OHOS::Media::PixelMap> pixelMap)
    : pixelmap_(std::move(pixelMap))
{}

OH_PixelmapNative::~OH_PixelmapNative() = default;

std::shared_ptr<OHOS::Media::PixelMap> OH_PixelmapNative::GetInnerPixelmap()
{
    return pixelmap_;
}

extern "C" {

OH_Drawing_TypographyStyle* OH_Drawing_CreateTypographyStyle(void)
{
    return nullptr;
}

void OH_Drawing_DestroyTypographyStyle(OH_Drawing_TypographyStyle*) {}

OH_Drawing_TextStyle* OH_Drawing_CreateTextStyle(void)
{
    return nullptr;
}

void OH_Drawing_DestroyTextStyle(OH_Drawing_TextStyle*) {}

void OH_Drawing_SetTextStyleColor(OH_Drawing_TextStyle*, uint32_t) {}

void OH_Drawing_SetTextStyleFontSize(OH_Drawing_TextStyle*, double) {}

void OH_Drawing_SetTextStyleFontWeight(OH_Drawing_TextStyle*, int) {}

void OH_Drawing_SetTextStyleBaseLine(OH_Drawing_TextStyle*, int) {}

void OH_Drawing_SetTextStyleFontHeight(OH_Drawing_TextStyle*, double) {}

void OH_Drawing_SetTextStyleFontStyle(OH_Drawing_TextStyle*, int) {}

OH_Drawing_TypographyCreate* OH_Drawing_CreateTypographyHandler(
    OH_Drawing_TypographyStyle*, OH_Drawing_FontCollection*)
{
    return nullptr;
}

void OH_Drawing_DestroyTypographyHandler(OH_Drawing_TypographyCreate*) {}

void OH_Drawing_TypographyHandlerPushTextStyle(OH_Drawing_TypographyCreate*, OH_Drawing_TextStyle*) {}

void OH_Drawing_TypographyHandlerAddText(OH_Drawing_TypographyCreate*, const char*) {}

void OH_Drawing_TypographyHandlerPopTextStyle(OH_Drawing_TypographyCreate*) {}

OH_Drawing_Typography* OH_Drawing_CreateTypography(OH_Drawing_TypographyCreate*)
{
    return nullptr;
}

void OH_Drawing_TypographyHandlerAddPlaceholder(
    OH_Drawing_TypographyCreate*, OH_Drawing_PlaceholderSpan*)
{}

size_t OH_Drawing_GetStartFromRange(OH_Drawing_Range*)
{
    return 0;
}

size_t OH_Drawing_GetEndFromRange(OH_Drawing_Range*)
{
    return 0;
}

uint32_t OH_Drawing_TextStyleGetColor(OH_Drawing_TextStyle*)
{
    return 0;
}

OH_Drawing_FontWeight OH_Drawing_TextStyleGetFontWeight(OH_Drawing_TextStyle*)
{
    return FONT_WEIGHT_400;
}

OH_Drawing_FontStyle OH_Drawing_TextStyleGetFontStyle(OH_Drawing_TextStyle*)
{
    return FONT_STYLE_NORMAL;
}

OH_Drawing_TextBaseline OH_Drawing_TextStyleGetBaseline(OH_Drawing_TextStyle*)
{
    return TEXT_BASELINE_ALPHABETIC;
}

double OH_Drawing_TextStyleGetFontSize(OH_Drawing_TextStyle*)
{
    return 0.0;
}

double OH_Drawing_TextStyleGetFontHeight(OH_Drawing_TextStyle*)
{
    return 0.0;
}

} // extern "C"
