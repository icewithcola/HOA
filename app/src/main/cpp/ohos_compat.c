/*
 * libohos_compat.so — centralized OHOS NDK compat symbols for HOA.
 *
 * The OH_ArkUI_* C API is compiled into libarkui_android.so and exported from
 * its dynamic symbol table (see interfaces/native/BUILD.gn
 * ace_static_ndk_export + patch_android_capi_map.py). The entry points below
 * are aarch64 tail-call trampolines into that library: each one loads a
 * resolved pointer from a hidden slot and \`br\`s to it, which preserves every
 * argument register, so the exact prototype does not have to be repeated
 * here. Slots are resolved lazily on first call (and eagerly in a constructor)
 * with dlsym(); unresolved slots fall back to a zero return.
 *
 * Entry points that libarkui_android.so does not export (drag & drop, ANI,
 * SelectedDataDetectorConfig, resource-manager drawables) are implemented
 * locally with their real prototypes.
 *
 * Data symbols (OH_MD_KEY_*) are exported as constant strings.
 *
 * SONAME: libohos_compat.so
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define VISIBLE __attribute__((visibility("default")))

/* Opaque OHOS types referenced by the local prototypes below. */
typedef struct ArkUI_Node *ArkUI_NodeHandle;
typedef struct ArkUI_Context *ArkUI_ContextHandle;
typedef struct ArkUI_NodeContent *ArkUI_NodeContentHandle;
typedef struct ArkUI_DragAction ArkUI_DragAction;
typedef struct ArkUI_DragPreviewOption ArkUI_DragPreviewOption;
typedef struct ArkUI_DragEvent ArkUI_DragEvent;
typedef struct ArkUI_DragAndDropInfo ArkUI_DragAndDropInfo;
typedef struct ArkUI_NodeEvent ArkUI_NodeEvent;
typedef struct ArkUI_SelectedDataDetectorConfig ArkUI_SelectedDataDetectorConfig;
typedef struct ArkUI_DrawableDescriptor ArkUI_DrawableDescriptor;
typedef struct OH_PixelmapNative OH_PixelmapNative;
typedef struct OH_UdmfData OH_UdmfData;
typedef struct OH_UdmfDataLoadParams OH_UdmfDataLoadParams;
typedef struct OH_UdmfGetDataParams OH_UdmfGetDataParams;
typedef struct __ani_env ani_env;
typedef struct __ani_object *ani_object;
typedef union __ani_value ani_value;
typedef int32_t ArkUI_ErrorCode;
typedef int32_t ArkUI_DragResult;
typedef int32_t ArkUI_DropOperation;
typedef int32_t ArkUI_DragStatus;
typedef int32_t ArkUI_PreDragStatus;
typedef int32_t ArkUI_DragPreviewScaleMode;


/* ── Forwarding trampolines into libarkui_android.so ───────────────────── */

#define HOA_FWD_COUNT 1565

/* Hidden slot array: slots[i] holds the resolved target for symbol i. */
__attribute__((visibility("hidden"))) void *hoa_fwd_slots[HOA_FWD_COUNT];

static const char *const hoa_fwd_names[HOA_FWD_COUNT] = {
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityDescription",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityFocused",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityGroup",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityLevel",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityOffset",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityOpacity",
    "OH_ArkUI_AccessibilityElementInfoSetAccessibilityText",
    "OH_ArkUI_AccessibilityElementInfoSetBackgroundColor",
    "OH_ArkUI_AccessibilityElementInfoSetBackgroundImage",
    "OH_ArkUI_AccessibilityElementInfoSetBlur",
    "OH_ArkUI_AccessibilityElementInfoSetCheckable",
    "OH_ArkUI_AccessibilityElementInfoSetChecked",
    "OH_ArkUI_AccessibilityElementInfoSetChildNodeIds",
    "OH_ArkUI_AccessibilityElementInfoSetClickable",
    "OH_ArkUI_AccessibilityElementInfoSetComponentIdentifier",
    "OH_ArkUI_AccessibilityElementInfoSetComponentType",
    "OH_ArkUI_AccessibilityElementInfoSetContents",
    "OH_ArkUI_AccessibilityElementInfoSetCurrentItemIndex",
    "OH_ArkUI_AccessibilityElementInfoSetEditable",
    "OH_ArkUI_AccessibilityElementInfoSetElementId",
    "OH_ArkUI_AccessibilityElementInfoSetEnabled",
    "OH_ArkUI_AccessibilityElementInfoSetEndItemIndex",
    "OH_ArkUI_AccessibilityElementInfoSetFocusable",
    "OH_ArkUI_AccessibilityElementInfoSetFocused",
    "OH_ArkUI_AccessibilityElementInfoSetGridInfo",
    "OH_ArkUI_AccessibilityElementInfoSetGridItemInfo",
    "OH_ArkUI_AccessibilityElementInfoSetHintText",
    "OH_ArkUI_AccessibilityElementInfoSetHitTestBehavior",
    "OH_ArkUI_AccessibilityElementInfoSetIsHint",
    "OH_ArkUI_AccessibilityElementInfoSetIsPassword",
    "OH_ArkUI_AccessibilityElementInfoSetItemCount",
    "OH_ArkUI_AccessibilityElementInfoSetLongClickable",
    "OH_ArkUI_AccessibilityElementInfoSetOperationActions",
    "OH_ArkUI_AccessibilityElementInfoSetParentId",
    "OH_ArkUI_AccessibilityElementInfoSetRangeInfo",
    "OH_ArkUI_AccessibilityElementInfoSetScreenRect",
    "OH_ArkUI_AccessibilityElementInfoSetScrollable",
    "OH_ArkUI_AccessibilityElementInfoSetSelected",
    "OH_ArkUI_AccessibilityElementInfoSetSelectedTextEnd",
    "OH_ArkUI_AccessibilityElementInfoSetSelectedTextStart",
    "OH_ArkUI_AccessibilityElementInfoSetStartItemIndex",
    "OH_ArkUI_AccessibilityElementInfoSetVisible",
    "OH_ArkUI_AccessibilityElementInfoSetZIndex",
    "OH_ArkUI_AccessibilityEventSetElementInfo",
    "OH_ArkUI_AccessibilityEventSetEventType",
    "OH_ArkUI_AccessibilityEventSetRequestFocusId",
    "OH_ArkUI_AccessibilityEventSetTextAnnouncedForAccessibility",
    "OH_ArkUI_AccessibilityProviderRegisterCallback",
    "OH_ArkUI_AccessibilityProviderRegisterCallbackWithInstance",
    "OH_ArkUI_AccessibilityProvider_Create",
    "OH_ArkUI_AccessibilityProvider_Dispose",
    "OH_ArkUI_AccessibilityState_Create",
    "OH_ArkUI_AccessibilityState_Dispose",
    "OH_ArkUI_AccessibilityState_GetCheckedState",
    "OH_ArkUI_AccessibilityState_IsDisabled",
    "OH_ArkUI_AccessibilityState_IsSelected",
    "OH_ArkUI_AccessibilityState_SetCheckedState",
    "OH_ArkUI_AccessibilityState_SetDisabled",
    "OH_ArkUI_AccessibilityState_SetSelected",
    "OH_ArkUI_AccessibilityValue_Create",
    "OH_ArkUI_AccessibilityValue_Dispose",
    "OH_ArkUI_AccessibilityValue_GetCurrent",
    "OH_ArkUI_AccessibilityValue_GetMax",
    "OH_ArkUI_AccessibilityValue_GetMin",
    "OH_ArkUI_AccessibilityValue_GetRangeCurrent",
    "OH_ArkUI_AccessibilityValue_GetRangeMax",
    "OH_ArkUI_AccessibilityValue_GetRangeMin",
    "OH_ArkUI_AccessibilityValue_GetText",
    "OH_ArkUI_AccessibilityValue_SetCurrent",
    "OH_ArkUI_AccessibilityValue_SetMax",
    "OH_ArkUI_AccessibilityValue_SetMin",
    "OH_ArkUI_AccessibilityValue_SetRangeCurrent",
    "OH_ArkUI_AccessibilityValue_SetRangeMax",
    "OH_ArkUI_AccessibilityValue_SetRangeMin",
    "OH_ArkUI_AccessibilityValue_SetText",
    "OH_ArkUI_ActiveChildrenInfo_Destroy",
    "OH_ArkUI_ActiveChildrenInfo_GetCount",
    "OH_ArkUI_ActiveChildrenInfo_GetNodeByIndex",
    "OH_ArkUI_AddAndGetAccessibilityElementInfo",
    "OH_ArkUI_AddSupportedUIStates",
    "OH_ArkUI_AlignmentRuleOption_Create",
    "OH_ArkUI_AlignmentRuleOption_Dispose",
    "OH_ArkUI_AlignmentRuleOption_GetBiasHorizontal",
    "OH_ArkUI_AlignmentRuleOption_GetBiasVertical",
    "OH_ArkUI_AlignmentRuleOption_GetBottomAlignment",
    "OH_ArkUI_AlignmentRuleOption_GetBottomId",
    "OH_ArkUI_AlignmentRuleOption_GetCenterAlignmentHorizontal",
    "OH_ArkUI_AlignmentRuleOption_GetCenterAlignmentVertical",
    "OH_ArkUI_AlignmentRuleOption_GetCenterIdHorizontal",
    "OH_ArkUI_AlignmentRuleOption_GetCenterIdVertical",
    "OH_ArkUI_AlignmentRuleOption_GetEndAlignment",
    "OH_ArkUI_AlignmentRuleOption_GetEndId",
    "OH_ArkUI_AlignmentRuleOption_GetStartAlignment",
    "OH_ArkUI_AlignmentRuleOption_GetStartId",
    "OH_ArkUI_AlignmentRuleOption_GetTopAlignment",
    "OH_ArkUI_AlignmentRuleOption_GetTopId",
    "OH_ArkUI_AlignmentRuleOption_SetBiasHorizontal",
    "OH_ArkUI_AlignmentRuleOption_SetBiasVertical",
    "OH_ArkUI_AlignmentRuleOption_SetBottom",
    "OH_ArkUI_AlignmentRuleOption_SetCenterHorizontal",
    "OH_ArkUI_AlignmentRuleOption_SetCenterVertical",
    "OH_ArkUI_AlignmentRuleOption_SetEnd",
    "OH_ArkUI_AlignmentRuleOption_SetStart",
    "OH_ArkUI_AlignmentRuleOption_SetTop",
    "OH_ArkUI_AnimateOption_Create",
    "OH_ArkUI_AnimateOption_Dispose",
    "OH_ArkUI_AnimateOption_GetCurve",
    "OH_ArkUI_AnimateOption_GetDelay",
    "OH_ArkUI_AnimateOption_GetDuration",
    "OH_ArkUI_AnimateOption_GetExpectedFrameRateRange",
    "OH_ArkUI_AnimateOption_GetICurve",
    "OH_ArkUI_AnimateOption_GetIterations",
    "OH_ArkUI_AnimateOption_GetPlayMode",
    "OH_ArkUI_AnimateOption_GetTempo",
    "OH_ArkUI_AnimateOption_SetCurve",
    "OH_ArkUI_AnimateOption_SetDelay",
    "OH_ArkUI_AnimateOption_SetDuration",
    "OH_ArkUI_AnimateOption_SetExpectedFrameRateRange",
    "OH_ArkUI_AnimateOption_SetICurve",
    "OH_ArkUI_AnimateOption_SetIterations",
    "OH_ArkUI_AnimateOption_SetPlayMode",
    "OH_ArkUI_AnimateOption_SetTempo",
    "OH_ArkUI_AnimatorEvent_GetUserData",
    "OH_ArkUI_AnimatorOnFrameEvent_GetUserData",
    "OH_ArkUI_AnimatorOnFrameEvent_GetValue",
    "OH_ArkUI_AnimatorOption_Create",
    "OH_ArkUI_AnimatorOption_Dispose",
    "OH_ArkUI_AnimatorOption_GetBegin",
    "OH_ArkUI_AnimatorOption_GetCurve",
    "OH_ArkUI_AnimatorOption_GetDelay",
    "OH_ArkUI_AnimatorOption_GetDirection",
    "OH_ArkUI_AnimatorOption_GetDuration",
    "OH_ArkUI_AnimatorOption_GetEnd",
    "OH_ArkUI_AnimatorOption_GetExpectedFrameRateRange",
    "OH_ArkUI_AnimatorOption_GetFill",
    "OH_ArkUI_AnimatorOption_GetIterations",
    "OH_ArkUI_AnimatorOption_GetKeyframeCurve",
    "OH_ArkUI_AnimatorOption_GetKeyframeTime",
    "OH_ArkUI_AnimatorOption_GetKeyframeValue",
    "OH_ArkUI_AnimatorOption_RegisterOnCancelCallback",
    "OH_ArkUI_AnimatorOption_RegisterOnFinishCallback",
    "OH_ArkUI_AnimatorOption_RegisterOnFrameCallback",
    "OH_ArkUI_AnimatorOption_RegisterOnRepeatCallback",
    "OH_ArkUI_AnimatorOption_SetBegin",
    "OH_ArkUI_AnimatorOption_SetCurve",
    "OH_ArkUI_AnimatorOption_SetDelay",
    "OH_ArkUI_AnimatorOption_SetDirection",
    "OH_ArkUI_AnimatorOption_SetDuration",
    "OH_ArkUI_AnimatorOption_SetEnd",
    "OH_ArkUI_AnimatorOption_SetExpectedFrameRateRange",
    "OH_ArkUI_AnimatorOption_SetFill",
    "OH_ArkUI_AnimatorOption_SetIterations",
    "OH_ArkUI_AnimatorOption_SetKeyframe",
    "OH_ArkUI_AnimatorOption_SetKeyframeCurve",
    "OH_ArkUI_Animator_Cancel",
    "OH_ArkUI_Animator_Finish",
    "OH_ArkUI_Animator_Pause",
    "OH_ArkUI_Animator_Play",
    "OH_ArkUI_Animator_ResetAnimatorOption",
    "OH_ArkUI_Animator_Reverse",
    "OH_ArkUI_AxisEvent_GetAxisAction",
    "OH_ArkUI_AxisEvent_GetHorizontalAxisValue",
    "OH_ArkUI_AxisEvent_GetPinchAxisScaleValue",
    "OH_ArkUI_AxisEvent_GetScrollStep",
    "OH_ArkUI_AxisEvent_GetVerticalAxisValue",
    "OH_ArkUI_AxisEvent_HasAxis",
    "OH_ArkUI_AxisEvent_SetPropagation",
    "OH_ArkUI_BackgroundColorStyle_Create",
    "OH_ArkUI_BackgroundColorStyle_Destroy",
    "OH_ArkUI_BackgroundColorStyle_GetColor",
    "OH_ArkUI_BackgroundColorStyle_GetRadius",
    "OH_ArkUI_BackgroundColorStyle_SetColor",
    "OH_ArkUI_BackgroundColorStyle_SetRadius",
    "OH_ArkUI_BarrierOption_Create",
    "OH_ArkUI_BarrierOption_Dispose",
    "OH_ArkUI_BarrierOption_GetDirection",
    "OH_ArkUI_BarrierOption_GetId",
    "OH_ArkUI_BarrierOption_GetReferencedId",
    "OH_ArkUI_BarrierOption_GetReferencedIdSize",
    "OH_ArkUI_BarrierOption_SetDirection",
    "OH_ArkUI_BarrierOption_SetId",
    "OH_ArkUI_BarrierOption_SetReferencedId",
    "OH_ArkUI_BaselineOffsetStyle_Create",
    "OH_ArkUI_BaselineOffsetStyle_Destroy",
    "OH_ArkUI_BaselineOffsetStyle_GetBaselineOffset",
    "OH_ArkUI_BaselineOffsetStyle_SetBaselineOffset",
    "OH_ArkUI_ClonedEvent_SetActionType",
    "OH_ArkUI_ClonedEvent_SetChangedFingerId",
    "OH_ArkUI_ClonedEvent_SetChangedGlobalDisplayPosition",
    "OH_ArkUI_ClonedEvent_SetChangedInteractionHand",
    "OH_ArkUI_ClonedEvent_SetChangedScreenPosition",
    "OH_ArkUI_ClonedEvent_SetChangedTouchArea",
    "OH_ArkUI_ClonedEvent_SetChangedWindowPosition",
    "OH_ArkUI_ClonedEvent_SetDeviceId",
    "OH_ArkUI_ClonedEvent_SetEventTime",
    "OH_ArkUI_ClonedEvent_SetFingerIdByIndex",
    "OH_ArkUI_ClonedEvent_SetGlobalDisplayPositionByIndex",
    "OH_ArkUI_ClonedEvent_SetHandleId",
    "OH_ArkUI_ClonedEvent_SetHorizontalAxisScaleValue",
    "OH_ArkUI_ClonedEvent_SetInteractionHandByIndex",
    "OH_ArkUI_ClonedEvent_SetMouseButton",
    "OH_ArkUI_ClonedEvent_SetPinchAxisScaleValue",
    "OH_ArkUI_ClonedEvent_SetPressedButtons",
    "OH_ArkUI_ClonedEvent_SetPressedKeys",
    "OH_ArkUI_ClonedEvent_SetPressedTimeByIndex",
    "OH_ArkUI_ClonedEvent_SetPressure",
    "OH_ArkUI_ClonedEvent_SetPressureByIndex",
    "OH_ArkUI_ClonedEvent_SetRawDeltaX",
    "OH_ArkUI_ClonedEvent_SetRawDeltaY",
    "OH_ArkUI_ClonedEvent_SetRollAngle",
    "OH_ArkUI_ClonedEvent_SetScreenPositionByIndex",
    "OH_ArkUI_ClonedEvent_SetScrollStep",
    "OH_ArkUI_ClonedEvent_SetSourceType",
    "OH_ArkUI_ClonedEvent_SetTargetDisplayId",
    "OH_ArkUI_ClonedEvent_SetTiltAngle",
    "OH_ArkUI_ClonedEvent_SetToolType",
    "OH_ArkUI_ClonedEvent_SetTouchAreaByIndex",
    "OH_ArkUI_ClonedEvent_SetVerticalAxisScaleValue",
    "OH_ArkUI_ClonedEvent_SetWindowPositionByIndex",
    "OH_ArkUI_CoastingAxisEvent_GetDeltaX",
    "OH_ArkUI_CoastingAxisEvent_GetDeltaY",
    "OH_ArkUI_CoastingAxisEvent_GetEventTime",
    "OH_ArkUI_CoastingAxisEvent_GetPhase",
    "OH_ArkUI_CoastingAxisEvent_SetPropagation",
    "OH_ArkUI_ContentTransitionEffect_Create",
    "OH_ArkUI_ConvertToHtml",
    "OH_ArkUI_CreateAccessibilityElementInfo",
    "OH_ArkUI_CreateAccessibilityEventInfo",
    "OH_ArkUI_CreateAsymmetricTransitionEffect",
    "OH_ArkUI_CreateFromNapiDrawable",
    "OH_ArkUI_CreateMovementTransitionEffect",
    "OH_ArkUI_CreateOpacityTransitionEffect",
    "OH_ArkUI_CreateRotationTransitionEffect",
    "OH_ArkUI_CreateScaleTransitionEffect",
    "OH_ArkUI_CreateSnapshotOptions",
    "OH_ArkUI_CreateTranslationTransitionEffect",
    "OH_ArkUI_CrossLanguageOption_Create",
    "OH_ArkUI_CrossLanguageOption_Destroy",
    "OH_ArkUI_CrossLanguageOption_GetAttributeSettingStatus",
    "OH_ArkUI_CrossLanguageOption_GetTreeOperatingStatus",
    "OH_ArkUI_CrossLanguageOption_SetAttributeSettingStatus",
    "OH_ArkUI_CrossLanguageOption_SetTreeOperatingStatus",
    "OH_ArkUI_Curve_CreateCubicBezierCurve",
    "OH_ArkUI_Curve_CreateCurveByType",
    "OH_ArkUI_Curve_CreateCustomCurve",
    "OH_ArkUI_Curve_CreateInterpolatingSpring",
    "OH_ArkUI_Curve_CreateResponsiveSpringMotion",
    "OH_ArkUI_Curve_CreateSpringCurve",
    "OH_ArkUI_Curve_CreateSpringMotion",
    "OH_ArkUI_Curve_CreateStepsCurve",
    "OH_ArkUI_Curve_DisposeCurve",
    "OH_ArkUI_CustomDialog_CloseDialog",
    "OH_ArkUI_CustomDialog_CreateOptions",
    "OH_ArkUI_CustomDialog_DisposeOptions",
    "OH_ArkUI_CustomDialog_GetState",
    "OH_ArkUI_CustomDialog_OpenDialog",
    "OH_ArkUI_CustomDialog_RegisterOnDidAppearCallback",
    "OH_ArkUI_CustomDialog_RegisterOnDidDisappearCallback",
    "OH_ArkUI_CustomDialog_RegisterOnWillAppearCallback",
    "OH_ArkUI_CustomDialog_RegisterOnWillDisappearCallback",
    "OH_ArkUI_CustomDialog_RegisterOnWillDismissCallback",
    "OH_ArkUI_CustomDialog_SetAlignment",
    "OH_ArkUI_CustomDialog_SetAutoCancel",
    "OH_ArkUI_CustomDialog_SetBackgroundBlurStyle",
    "OH_ArkUI_CustomDialog_SetBackgroundBlurStyleOptions",
    "OH_ArkUI_CustomDialog_SetBackgroundColor",
    "OH_ArkUI_CustomDialog_SetBackgroundEffect",
    "OH_ArkUI_CustomDialog_SetBorderColor",
    "OH_ArkUI_CustomDialog_SetBorderStyle",
    "OH_ArkUI_CustomDialog_SetBorderWidth",
    "OH_ArkUI_CustomDialog_SetCornerRadius",
    "OH_ArkUI_CustomDialog_SetCustomShadow",
    "OH_ArkUI_CustomDialog_SetDisplayModeInSubWindow",
    "OH_ArkUI_CustomDialog_SetHeight",
    "OH_ArkUI_CustomDialog_SetHoverModeArea",
    "OH_ArkUI_CustomDialog_SetHoverModeEnabled",
    "OH_ArkUI_CustomDialog_SetImmersiveMode",
    "OH_ArkUI_CustomDialog_SetKeyboardAvoidMode",
    "OH_ArkUI_CustomDialog_SetLevelMode",
    "OH_ArkUI_CustomDialog_SetLevelUniqueId",
    "OH_ArkUI_CustomDialog_SetMask",
    "OH_ArkUI_CustomDialog_SetModalMode",
    "OH_ArkUI_CustomDialog_SetShadow",
    "OH_ArkUI_CustomDialog_SetSubwindowMode",
    "OH_ArkUI_CustomDialog_SetWidth",
    "OH_ArkUI_CustomDialog_UpdateDialog",
    "OH_ArkUI_CustomProperty_Destroy",
    "OH_ArkUI_CustomProperty_GetStringValue",
    "OH_ArkUI_CustomSpanDrawInfo_Create",
    "OH_ArkUI_CustomSpanDrawInfo_Dispose",
    "OH_ArkUI_CustomSpanDrawInfo_GetBaseline",
    "OH_ArkUI_CustomSpanDrawInfo_GetLineBottom",
    "OH_ArkUI_CustomSpanDrawInfo_GetLineTop",
    "OH_ArkUI_CustomSpanDrawInfo_GetXOffset",
    "OH_ArkUI_CustomSpanMeasureInfo_Create",
    "OH_ArkUI_CustomSpanMeasureInfo_Dispose",
    "OH_ArkUI_CustomSpanMeasureInfo_GetFontSize",
    "OH_ArkUI_CustomSpanMetrics_Create",
    "OH_ArkUI_CustomSpanMetrics_Dispose",
    "OH_ArkUI_CustomSpanMetrics_SetHeight",
    "OH_ArkUI_CustomSpanMetrics_SetWidth",
    "OH_ArkUI_CustomSpan_Create",
    "OH_ArkUI_CustomSpan_Destroy",
    "OH_ArkUI_CustomSpan_RegisterOnDrawCallback",
    "OH_ArkUI_CustomSpan_RegisterOnMeasureCallback",
    "OH_ArkUI_DecorationStyleOptions_Create",
    "OH_ArkUI_DecorationStyleOptions_Destroy",
    "OH_ArkUI_DecorationStyleOptions_GetColor",
    "OH_ArkUI_DecorationStyleOptions_GetTextDecorationStyle",
    "OH_ArkUI_DecorationStyleOptions_GetTextDecorationType",
    "OH_ArkUI_DecorationStyleOptions_GetThicknessScale",
    "OH_ArkUI_DecorationStyleOptions_SetColor",
    "OH_ArkUI_DecorationStyleOptions_SetTextDecorationStyle",
    "OH_ArkUI_DecorationStyleOptions_SetTextDecorationType",
    "OH_ArkUI_DecorationStyleOptions_SetThicknessScale",
    "OH_ArkUI_DecorationStyle_Create",
    "OH_ArkUI_DecorationStyle_Destroy",
    "OH_ArkUI_DecorationStyle_GetColor",
    "OH_ArkUI_DecorationStyle_GetEnableMultiType",
    "OH_ArkUI_DecorationStyle_GetTextDecorationStyle",
    "OH_ArkUI_DecorationStyle_GetTextDecorationType",
    "OH_ArkUI_DecorationStyle_GetThicknessScale",
    "OH_ArkUI_DecorationStyle_SetColor",
    "OH_ArkUI_DecorationStyle_SetEnableMultiType",
    "OH_ArkUI_DecorationStyle_SetTextDecorationStyle",
    "OH_ArkUI_DecorationStyle_SetTextDecorationType",
    "OH_ArkUI_DecorationStyle_SetThicknessScale",
    "OH_ArkUI_DestoryAccessibilityElementInfo",
    "OH_ArkUI_DestoryAccessibilityEventInfo",
    "OH_ArkUI_DestroySnapshotOptions",
    "OH_ArkUI_DialogDismissEvent_GetDismissReason",
    "OH_ArkUI_DialogDismissEvent_GetUserData",
    "OH_ArkUI_DialogDismissEvent_SetShouldBlockDismiss",
    "OH_ArkUI_DigitalCrownEvent_GetAction",
    "OH_ArkUI_DigitalCrownEvent_GetAngularVelocity",
    "OH_ArkUI_DigitalCrownEvent_GetDegree",
    "OH_ArkUI_DigitalCrownEvent_GetEventTime",
    "OH_ArkUI_DigitalCrownEvent_SetStopPropagation",
    "OH_ArkUI_DrawContext_GetCanvas",
    "OH_ArkUI_DrawContext_GetSize",
    "OH_ArkUI_DrawableDescriptor_CreateAnimationController",
    "OH_ArkUI_DrawableDescriptor_CreateFromAnimatedPixelMap",
    "OH_ArkUI_DrawableDescriptor_CreateFromPixelMap",
    "OH_ArkUI_DrawableDescriptor_Dispose",
    "OH_ArkUI_DrawableDescriptor_DisposeAnimationController",
    "OH_ArkUI_DrawableDescriptor_GetAnimatedPixelMapArray",
    "OH_ArkUI_DrawableDescriptor_GetAnimatedPixelMapArraySize",
    "OH_ArkUI_DrawableDescriptor_GetAnimationAutoPlay",
    "OH_ArkUI_DrawableDescriptor_GetAnimationDuration",
    "OH_ArkUI_DrawableDescriptor_GetAnimationFrameDurations",
    "OH_ArkUI_DrawableDescriptor_GetAnimationIteration",
    "OH_ArkUI_DrawableDescriptor_GetAnimationStatus",
    "OH_ArkUI_DrawableDescriptor_GetAnimationStopMode",
    "OH_ArkUI_DrawableDescriptor_GetStaticPixelMap",
    "OH_ArkUI_DrawableDescriptor_PauseAnimation",
    "OH_ArkUI_DrawableDescriptor_ResumeAnimation",
    "OH_ArkUI_DrawableDescriptor_SetAnimationAutoPlay",
    "OH_ArkUI_DrawableDescriptor_SetAnimationDuration",
    "OH_ArkUI_DrawableDescriptor_SetAnimationFrameDurations",
    "OH_ArkUI_DrawableDescriptor_SetAnimationIteration",
    "OH_ArkUI_DrawableDescriptor_SetAnimationStopMode",
    "OH_ArkUI_DrawableDescriptor_StartAnimation",
    "OH_ArkUI_DrawableDescriptor_StopAnimation",
    "OH_ArkUI_EmbeddedComponentOption_Create",
    "OH_ArkUI_EmbeddedComponentOption_Dispose",
    "OH_ArkUI_EmbeddedComponentOption_SetOnError",
    "OH_ArkUI_EmbeddedComponentOption_SetOnTerminated",
    "OH_ArkUI_EnableEventPassthrough",
    "OH_ArkUI_FindAccessibilityActionArgumentByKey",
    "OH_ArkUI_FocusActivate",
    "OH_ArkUI_FocusAxisEvent_GetAxisValue",
    "OH_ArkUI_FocusAxisEvent_SetStopPropagation",
    "OH_ArkUI_FocusClear",
    "OH_ArkUI_FocusRequest",
    "OH_ArkUI_FocusSetAutoTransfer",
    "OH_ArkUI_FocusSetKeyProcessingMode",
    "OH_ArkUI_FontConfigs_Create",
    "OH_ArkUI_FontConfigs_Destroy",
    "OH_ArkUI_FontConfigs_GetFontWeightConfigs",
    "OH_ArkUI_FontConfigs_SetFontWeightConfigs",
    "OH_ArkUI_FontWeightConfigs_Create",
    "OH_ArkUI_FontWeightConfigs_Destroy",
    "OH_ArkUI_FontWeightConfigs_GetEnableDeviceFontWeightCategory",
    "OH_ArkUI_FontWeightConfigs_GetEnableVariableFontWeight",
    "OH_ArkUI_FontWeightConfigs_SetEnableDeviceFontWeightCategory",
    "OH_ArkUI_FontWeightConfigs_SetEnableVariableFontWeight",
    "OH_ArkUI_GestureCollectInterceptInfo_GetResponseRecognizers",
    "OH_ArkUI_GestureCollectInterceptInfo_GetTouchRecognizers",
    "OH_ArkUI_GestureCollectInterceptInfo_SetGestureCollectIntervention",
    "OH_ArkUI_GestureEventTargetInfo_IsScrollBegin",
    "OH_ArkUI_GestureEventTargetInfo_IsScrollEnd",
    "OH_ArkUI_GestureEvent_GetActionType",
    "OH_ArkUI_GestureEvent_GetNode",
    "OH_ArkUI_GestureEvent_GetRawInputEvent",
    "OH_ArkUI_GestureInterruptInfo_GetGestureEvent",
    "OH_ArkUI_GestureInterruptInfo_GetRecognizer",
    "OH_ArkUI_GestureInterruptInfo_GetSystemFlag",
    "OH_ArkUI_GestureInterruptInfo_GetSystemRecognizerType",
    "OH_ArkUI_GestureInterruptInfo_GetTouchRecognizers",
    "OH_ArkUI_GestureInterrupter_GetUserData",
    "OH_ArkUI_GestureRecognizer_IsHostBelongsTo",
    "OH_ArkUI_GestureStyle_Create",
    "OH_ArkUI_GestureStyle_Destroy",
    "OH_ArkUI_GestureStyle_RegisterOnClickCallback",
    "OH_ArkUI_GestureStyle_RegisterOnLongPressCallback",
    "OH_ArkUI_GestureStyle_RegisterOnTouchCallback",
    "OH_ArkUI_GetContextByNode",
    "OH_ArkUI_GetContextFromNapiValue",
    "OH_ArkUI_GetDrawableDescriptorFromNapiValue",
    "OH_ArkUI_GetDrawableDescriptorFromResourceNapiValue",
    "OH_ArkUI_GetGestureBindNodeId",
    "OH_ArkUI_GetGestureBindNodeUniqueId",
    "OH_ArkUI_GetGestureEventTargetInfo",
    "OH_ArkUI_GetGestureParam_DirectMask",
    "OH_ArkUI_GetGestureParam_FingerCount",
    "OH_ArkUI_GetGestureParam_angle",
    "OH_ArkUI_GetGestureParam_distance",
    "OH_ArkUI_GetGestureParam_distanceThreshold",
    "OH_ArkUI_GetGestureParam_duration",
    "OH_ArkUI_GetGestureParam_limitFingerCount",
    "OH_ArkUI_GetGestureParam_repeat",
    "OH_ArkUI_GetGestureParam_speed",
    "OH_ArkUI_GetGestureRecognizerEnabled",
    "OH_ArkUI_GetGestureRecognizerState",
    "OH_ArkUI_GetGestureTag",
    "OH_ArkUI_GetNativeAPI",
    "OH_ArkUI_GetNavDestinationId",
    "OH_ArkUI_GetNavDestinationIndex",
    "OH_ArkUI_GetNavDestinationName",
    "OH_ArkUI_GetNavDestinationNameByIndex",
    "OH_ArkUI_GetNavDestinationParam",
    "OH_ArkUI_GetNavDestinationState",
    "OH_ArkUI_GetNavStackLength",
    "OH_ArkUI_GetNavigationId",
    "OH_ArkUI_GetNodeContentFromNapiValue",
    "OH_ArkUI_GetNodeHandleFromNapiValue",
    "OH_ArkUI_GetNodeSnapshot",
    "OH_ArkUI_GetNodeSnapshotSizeLimitation",
    "OH_ArkUI_GetPanGestureDirectionMask",
    "OH_ArkUI_GetResponseRecognizersFromInterruptInfo",
    "OH_ArkUI_GetRouterPageId",
    "OH_ArkUI_GetRouterPageIndex",
    "OH_ArkUI_GetRouterPageName",
    "OH_ArkUI_GetRouterPagePath",
    "OH_ArkUI_GetRouterPageState",
    "OH_ArkUI_GridLayoutOptions_Create",
    "OH_ArkUI_GridLayoutOptions_Dispose",
    "OH_ArkUI_GridLayoutOptions_GetIrregularIndexes",
    "OH_ArkUI_GridLayoutOptions_RegisterGetIrregularSizeByIndexCallback",
    "OH_ArkUI_GridLayoutOptions_RegisterGetRectByIndexCallback",
    "OH_ArkUI_GridLayoutOptions_SetIrregularIndexes",
    "OH_ArkUI_GuidelineOption_Create",
    "OH_ArkUI_GuidelineOption_Dispose",
    "OH_ArkUI_GuidelineOption_GetDirection",
    "OH_ArkUI_GuidelineOption_GetId",
    "OH_ArkUI_GuidelineOption_GetPositionEnd",
    "OH_ArkUI_GuidelineOption_GetPositionStart",
    "OH_ArkUI_GuidelineOption_SetDirection",
    "OH_ArkUI_GuidelineOption_SetId",
    "OH_ArkUI_GuidelineOption_SetPositionEnd",
    "OH_ArkUI_GuidelineOption_SetPositionStart",
    "OH_ArkUI_HostWindowInfo_Destroy",
    "OH_ArkUI_HostWindowInfo_GetName",
    "OH_ArkUI_HoverEvent_IsHovered",
    "OH_ArkUI_ImageAnimatorFrameInfo_CreateFromDrawableDescriptor",
    "OH_ArkUI_ImageAnimatorFrameInfo_CreateFromString",
    "OH_ArkUI_ImageAnimatorFrameInfo_Dispose",
    "OH_ArkUI_ImageAnimatorFrameInfo_GetDuration",
    "OH_ArkUI_ImageAnimatorFrameInfo_GetHeight",
    "OH_ArkUI_ImageAnimatorFrameInfo_GetLeft",
    "OH_ArkUI_ImageAnimatorFrameInfo_GetTop",
    "OH_ArkUI_ImageAnimatorFrameInfo_GetWidth",
    "OH_ArkUI_ImageAnimatorFrameInfo_SetDuration",
    "OH_ArkUI_ImageAnimatorFrameInfo_SetHeight",
    "OH_ArkUI_ImageAnimatorFrameInfo_SetLeft",
    "OH_ArkUI_ImageAnimatorFrameInfo_SetTop",
    "OH_ArkUI_ImageAnimatorFrameInfo_SetWidth",
    "OH_ArkUI_ImageAttachment_Create",
    "OH_ArkUI_ImageAttachment_Destroy",
    "OH_ArkUI_ImageAttachment_GetBorderRadiuses",
    "OH_ArkUI_ImageAttachment_GetColorFilter",
    "OH_ArkUI_ImageAttachment_GetDrawingColorFilter",
    "OH_ArkUI_ImageAttachment_GetMargin",
    "OH_ArkUI_ImageAttachment_GetObjectFit",
    "OH_ArkUI_ImageAttachment_GetPadding",
    "OH_ArkUI_ImageAttachment_GetPixelMap",
    "OH_ArkUI_ImageAttachment_GetResource",
    "OH_ArkUI_ImageAttachment_GetSizeHeight",
    "OH_ArkUI_ImageAttachment_GetSizeWidth",
    "OH_ArkUI_ImageAttachment_GetSupportSvg",
    "OH_ArkUI_ImageAttachment_GetSyncLoad",
    "OH_ArkUI_ImageAttachment_GetVerticalAlign",
    "OH_ArkUI_ImageAttachment_SetBorderRadiuses",
    "OH_ArkUI_ImageAttachment_SetColorFilter",
    "OH_ArkUI_ImageAttachment_SetDrawingColorFilter",
    "OH_ArkUI_ImageAttachment_SetMargin",
    "OH_ArkUI_ImageAttachment_SetObjectFit",
    "OH_ArkUI_ImageAttachment_SetPadding",
    "OH_ArkUI_ImageAttachment_SetPixelMap",
    "OH_ArkUI_ImageAttachment_SetResource",
    "OH_ArkUI_ImageAttachment_SetSizeHeight",
    "OH_ArkUI_ImageAttachment_SetSizeWidth",
    "OH_ArkUI_ImageAttachment_SetSupportSvg",
    "OH_ArkUI_ImageAttachment_SetSyncLoad",
    "OH_ArkUI_ImageAttachment_SetVerticalAlign",
    "OH_ArkUI_InitModuleForArkTSEnv",
    "OH_ArkUI_IsBuiltInGesture",
    "OH_ArkUI_IsGestureRecognizerValid",
    "OH_ArkUI_KeyEvent_Dispatch",
    "OH_ArkUI_KeyEvent_GetKeyCode",
    "OH_ArkUI_KeyEvent_GetKeyIntensionCode",
    "OH_ArkUI_KeyEvent_GetKeySource",
    "OH_ArkUI_KeyEvent_GetKeyText",
    "OH_ArkUI_KeyEvent_GetType",
    "OH_ArkUI_KeyEvent_GetUnicode",
    "OH_ArkUI_KeyEvent_IsCapsLockOn",
    "OH_ArkUI_KeyEvent_IsNumLockOn",
    "OH_ArkUI_KeyEvent_IsScrollLockOn",
    "OH_ArkUI_KeyEvent_SetConsumed",
    "OH_ArkUI_KeyEvent_StopPropagation",
    "OH_ArkUI_KeyframeAnimateOption_Create",
    "OH_ArkUI_KeyframeAnimateOption_Dispose",
    "OH_ArkUI_KeyframeAnimateOption_GetCurve",
    "OH_ArkUI_KeyframeAnimateOption_GetDelay",
    "OH_ArkUI_KeyframeAnimateOption_GetDuration",
    "OH_ArkUI_KeyframeAnimateOption_GetExpectedFrameRate",
    "OH_ArkUI_KeyframeAnimateOption_GetIterations",
    "OH_ArkUI_KeyframeAnimateOption_RegisterOnEventCallback",
    "OH_ArkUI_KeyframeAnimateOption_RegisterOnFinishCallback",
    "OH_ArkUI_KeyframeAnimateOption_SetCurve",
    "OH_ArkUI_KeyframeAnimateOption_SetDelay",
    "OH_ArkUI_KeyframeAnimateOption_SetDuration",
    "OH_ArkUI_KeyframeAnimateOption_SetExpectedFrameRate",
    "OH_ArkUI_KeyframeAnimateOption_SetIterations",
    "OH_ArkUI_LayoutConstraint_Copy",
    "OH_ArkUI_LayoutConstraint_Create",
    "OH_ArkUI_LayoutConstraint_Dispose",
    "OH_ArkUI_LayoutConstraint_GetMaxHeight",
    "OH_ArkUI_LayoutConstraint_GetMaxWidth",
    "OH_ArkUI_LayoutConstraint_GetMinHeight",
    "OH_ArkUI_LayoutConstraint_GetMinWidth",
    "OH_ArkUI_LayoutConstraint_GetPercentReferenceHeight",
    "OH_ArkUI_LayoutConstraint_GetPercentReferenceWidth",
    "OH_ArkUI_LayoutConstraint_SetMaxHeight",
    "OH_ArkUI_LayoutConstraint_SetMaxWidth",
    "OH_ArkUI_LayoutConstraint_SetMinHeight",
    "OH_ArkUI_LayoutConstraint_SetMinWidth",
    "OH_ArkUI_LayoutConstraint_SetPercentReferenceHeight",
    "OH_ArkUI_LayoutConstraint_SetPercentReferenceWidth",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_Create",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_Destroy",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetBaseline",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetBottom",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetEnd",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetFirst",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetStart",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetTextDirection",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetTop",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_GetX",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetBaseline",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetBottom",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetEnd",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetFirst",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetStart",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetTextDirection",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetTop",
    "OH_ArkUI_LeadingMarginSpanDrawInfo_SetX",
    "OH_ArkUI_LetterSpacingStyle_Create",
    "OH_ArkUI_LetterSpacingStyle_Destroy",
    "OH_ArkUI_LetterSpacingStyle_GetLetterSpacing",
    "OH_ArkUI_LetterSpacingStyle_SetLetterSpacing",
    "OH_ArkUI_LineHeightStyle_Create",
    "OH_ArkUI_LineHeightStyle_Destroy",
    "OH_ArkUI_LineHeightStyle_GetLineHeight",
    "OH_ArkUI_LineHeightStyle_GetLineHeightMultiple",
    "OH_ArkUI_LineHeightStyle_SetLineHeight",
    "OH_ArkUI_LineHeightStyle_SetLineHeightMultiple",
    "OH_ArkUI_LineSpacingStyle_Create",
    "OH_ArkUI_LineSpacingStyle_Destroy",
    "OH_ArkUI_LineSpacingStyle_GetLineSpacing",
    "OH_ArkUI_LineSpacingStyle_GetOnlyBetweenLines",
    "OH_ArkUI_LineSpacingStyle_SetLineSpacing",
    "OH_ArkUI_LineSpacingStyle_SetOnlyBetweenLines",
    "OH_ArkUI_ListChildrenMainSizeOption_Create",
    "OH_ArkUI_ListChildrenMainSizeOption_Dispose",
    "OH_ArkUI_ListChildrenMainSizeOption_GetDefaultMainSize",
    "OH_ArkUI_ListChildrenMainSizeOption_GetMainSize",
    "OH_ArkUI_ListChildrenMainSizeOption_Resize",
    "OH_ArkUI_ListChildrenMainSizeOption_SetDefaultMainSize",
    "OH_ArkUI_ListChildrenMainSizeOption_Splice",
    "OH_ArkUI_ListChildrenMainSizeOption_UpdateSize",
    "OH_ArkUI_ListItemSwipeActionItem_Create",
    "OH_ArkUI_ListItemSwipeActionItem_Dispose",
    "OH_ArkUI_ListItemSwipeActionItem_GetActionAreaDistance",
    "OH_ArkUI_ListItemSwipeActionItem_SetActionAreaDistance",
    "OH_ArkUI_ListItemSwipeActionItem_SetContent",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnAction",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnActionWithUserData",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnEnterActionArea",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnEnterActionAreaWithUserData",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnExitActionArea",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnExitActionAreaWithUserData",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnStateChange",
    "OH_ArkUI_ListItemSwipeActionItem_SetOnStateChangeWithUserData",
    "OH_ArkUI_ListItemSwipeActionOption_Create",
    "OH_ArkUI_ListItemSwipeActionOption_Dispose",
    "OH_ArkUI_ListItemSwipeActionOption_GetEdgeEffect",
    "OH_ArkUI_ListItemSwipeActionOption_SetEdgeEffect",
    "OH_ArkUI_ListItemSwipeActionOption_SetEnd",
    "OH_ArkUI_ListItemSwipeActionOption_SetOnOffsetChange",
    "OH_ArkUI_ListItemSwipeActionOption_SetOnOffsetChangeWithUserData",
    "OH_ArkUI_ListItemSwipeActionOption_SetStart",
    "OH_ArkUI_ListItemSwipeAction_Collapse",
    "OH_ArkUI_ListItemSwipeAction_Expand",
    "OH_ArkUI_List_CloseAllSwipeActions",
    "OH_ArkUI_LongPressGesture_GetAllowableMovement",
    "OH_ArkUI_LongPressGesture_SetAllowableMovement",
    "OH_ArkUI_LongPress_GetRepeatCount",
    "OH_ArkUI_MarshallStyledStringDescriptor",
    "OH_ArkUI_Matrix4RotationOptions_Create",
    "OH_ArkUI_Matrix4RotationOptions_Dispose",
    "OH_ArkUI_Matrix4RotationOptions_GetAngle",
    "OH_ArkUI_Matrix4RotationOptions_GetCenterX",
    "OH_ArkUI_Matrix4RotationOptions_GetCenterY",
    "OH_ArkUI_Matrix4RotationOptions_GetX",
    "OH_ArkUI_Matrix4RotationOptions_GetY",
    "OH_ArkUI_Matrix4RotationOptions_GetZ",
    "OH_ArkUI_Matrix4RotationOptions_SetAngle",
    "OH_ArkUI_Matrix4RotationOptions_SetCenterX",
    "OH_ArkUI_Matrix4RotationOptions_SetCenterY",
    "OH_ArkUI_Matrix4RotationOptions_SetX",
    "OH_ArkUI_Matrix4RotationOptions_SetY",
    "OH_ArkUI_Matrix4RotationOptions_SetZ",
    "OH_ArkUI_Matrix4ScaleOptions_Create",
    "OH_ArkUI_Matrix4ScaleOptions_Dispose",
    "OH_ArkUI_Matrix4ScaleOptions_GetCenterX",
    "OH_ArkUI_Matrix4ScaleOptions_GetCenterY",
    "OH_ArkUI_Matrix4ScaleOptions_GetX",
    "OH_ArkUI_Matrix4ScaleOptions_GetY",
    "OH_ArkUI_Matrix4ScaleOptions_GetZ",
    "OH_ArkUI_Matrix4ScaleOptions_SetCenterX",
    "OH_ArkUI_Matrix4ScaleOptions_SetCenterY",
    "OH_ArkUI_Matrix4ScaleOptions_SetX",
    "OH_ArkUI_Matrix4ScaleOptions_SetY",
    "OH_ArkUI_Matrix4ScaleOptions_SetZ",
    "OH_ArkUI_Matrix4TranslationOptions_Create",
    "OH_ArkUI_Matrix4TranslationOptions_Dispose",
    "OH_ArkUI_Matrix4TranslationOptions_GetX",
    "OH_ArkUI_Matrix4TranslationOptions_GetY",
    "OH_ArkUI_Matrix4TranslationOptions_GetZ",
    "OH_ArkUI_Matrix4TranslationOptions_SetX",
    "OH_ArkUI_Matrix4TranslationOptions_SetY",
    "OH_ArkUI_Matrix4TranslationOptions_SetZ",
    "OH_ArkUI_Matrix4_Combine",
    "OH_ArkUI_Matrix4_Copy",
    "OH_ArkUI_Matrix4_CreateByElements",
    "OH_ArkUI_Matrix4_CreateIdentity",
    "OH_ArkUI_Matrix4_Dispose",
    "OH_ArkUI_Matrix4_GetElements",
    "OH_ArkUI_Matrix4_Invert",
    "OH_ArkUI_Matrix4_Rotate",
    "OH_ArkUI_Matrix4_Scale",
    "OH_ArkUI_Matrix4_SetPolyToPoly",
    "OH_ArkUI_Matrix4_Skew",
    "OH_ArkUI_Matrix4_TransformPoint",
    "OH_ArkUI_Matrix4_Translate",
    "OH_ArkUI_MotionPathOptions_Create",
    "OH_ArkUI_MotionPathOptions_Dispose",
    "OH_ArkUI_MotionPathOptions_GetFrom",
    "OH_ArkUI_MotionPathOptions_GetPath",
    "OH_ArkUI_MotionPathOptions_GetRotatable",
    "OH_ArkUI_MotionPathOptions_GetTo",
    "OH_ArkUI_MotionPathOptions_SetFrom",
    "OH_ArkUI_MotionPathOptions_SetPath",
    "OH_ArkUI_MotionPathOptions_SetRotatable",
    "OH_ArkUI_MotionPathOptions_SetTo",
    "OH_ArkUI_MouseEvent_GetMouseAction",
    "OH_ArkUI_MouseEvent_GetMouseButton",
    "OH_ArkUI_MouseEvent_GetPressedButtons",
    "OH_ArkUI_MouseEvent_GetRawDeltaX",
    "OH_ArkUI_MouseEvent_GetRawDeltaY",
    "OH_ArkUI_NativeModule_AdoptChild",
    "OH_ArkUI_NativeModule_AtomicServiceMenuBarSetVisible",
    "OH_ArkUI_NativeModule_ConvertPositionFromWindow",
    "OH_ArkUI_NativeModule_ConvertPositionToWindow",
    "OH_ArkUI_NativeModule_GetErrorMessage",
    "OH_ArkUI_NativeModule_GetNativeAccessibilityProvider",
    "OH_ArkUI_NativeModule_GetPageRootNodeHandleByContext",
    "OH_ArkUI_NativeModule_InvalidateAttributes",
    "OH_ArkUI_NativeModule_IsInRenderState",
    "OH_ArkUI_NativeModule_RegisterCommonAreaApproximateChangeEvent",
    "OH_ArkUI_NativeModule_RegisterCommonEvent",
    "OH_ArkUI_NativeModule_RegisterCommonVisibleAreaApproximateChangeEvent",
    "OH_ArkUI_NativeModule_RemoveAdoptedChild",
    "OH_ArkUI_NativeModule_UnregisterCommonAreaApproximateChangeEvent",
    "OH_ArkUI_NativeModule_UnregisterCommonEvent",
    "OH_ArkUI_NativeModule_UnregisterCommonVisibleAreaApproximateChangeEvent",
    "OH_ArkUI_NodeAdapterEvent_GetHostNode",
    "OH_ArkUI_NodeAdapterEvent_GetItemIndex",
    "OH_ArkUI_NodeAdapterEvent_GetRemovedNode",
    "OH_ArkUI_NodeAdapterEvent_GetType",
    "OH_ArkUI_NodeAdapterEvent_GetUserData",
    "OH_ArkUI_NodeAdapterEvent_SetItem",
    "OH_ArkUI_NodeAdapterEvent_SetNodeId",
    "OH_ArkUI_NodeAdapter_Create",
    "OH_ArkUI_NodeAdapter_Dispose",
    "OH_ArkUI_NodeAdapter_GetAllItems",
    "OH_ArkUI_NodeAdapter_GetTotalNodeCount",
    "OH_ArkUI_NodeAdapter_InsertItem",
    "OH_ArkUI_NodeAdapter_MoveItem",
    "OH_ArkUI_NodeAdapter_RegisterEventReceiver",
    "OH_ArkUI_NodeAdapter_ReloadAllItems",
    "OH_ArkUI_NodeAdapter_ReloadItem",
    "OH_ArkUI_NodeAdapter_RemoveItem",
    "OH_ArkUI_NodeAdapter_SetTotalNodeCount",
    "OH_ArkUI_NodeAdapter_UnregisterEventReceiver",
    "OH_ArkUI_NodeContentEvent_GetEventType",
    "OH_ArkUI_NodeContentEvent_GetNodeContentHandle",
    "OH_ArkUI_NodeContent_AddNode",
    "OH_ArkUI_NodeContent_GetUserData",
    "OH_ArkUI_NodeContent_InsertNode",
    "OH_ArkUI_NodeContent_RegisterCallback",
    "OH_ArkUI_NodeContent_RemoveNode",
    "OH_ArkUI_NodeContent_SetUserData",
    "OH_ArkUI_NodeCustomEvent_GetCustomSpanDrawInfo",
    "OH_ArkUI_NodeCustomEvent_GetCustomSpanMeasureInfo",
    "OH_ArkUI_NodeCustomEvent_GetDrawContextInDraw",
    "OH_ArkUI_NodeCustomEvent_GetEventTargetId",
    "OH_ArkUI_NodeCustomEvent_GetEventType",
    "OH_ArkUI_NodeCustomEvent_GetLayoutConstraintInMeasure",
    "OH_ArkUI_NodeCustomEvent_GetNodeHandle",
    "OH_ArkUI_NodeCustomEvent_GetPositionInLayout",
    "OH_ArkUI_NodeCustomEvent_GetUserData",
    "OH_ArkUI_NodeCustomEvent_SetCustomSpanMetrics",
    "OH_ArkUI_NodeEvent_GetDragEvent",
    "OH_ArkUI_NodeEvent_GetEventType",
    "OH_ArkUI_NodeEvent_GetGestureCollectInterceptInfo",
    "OH_ArkUI_NodeEvent_GetInputEvent",
    "OH_ArkUI_NodeEvent_GetNodeComponentEvent",
    "OH_ArkUI_NodeEvent_GetNodeHandle",
    "OH_ArkUI_NodeEvent_GetNumberValue",
    "OH_ArkUI_NodeEvent_GetPreventableEvent",
    "OH_ArkUI_NodeEvent_GetStringAsyncEvent",
    "OH_ArkUI_NodeEvent_GetStringValue",
    "OH_ArkUI_NodeEvent_GetTargetId",
    "OH_ArkUI_NodeEvent_GetTextChangeEvent",
    "OH_ArkUI_NodeEvent_GetTextEditorOnWillChangeEvent",
    "OH_ArkUI_NodeEvent_GetTouchTestInfo",
    "OH_ArkUI_NodeEvent_GetUserData",
    "OH_ArkUI_NodeEvent_SetReturnNumberValue",
    "OH_ArkUI_NodeUtils_AddCustomProperty",
    "OH_ArkUI_NodeUtils_GetActiveChildrenInfo",
    "OH_ArkUI_NodeUtils_GetAttachedNodeHandleById",
    "OH_ArkUI_NodeUtils_GetChildWithExpandMode",
    "OH_ArkUI_NodeUtils_GetCrossLanguageOption",
    "OH_ArkUI_NodeUtils_GetCurrentPageRootNode",
    "OH_ArkUI_NodeUtils_GetCustomProperty",
    "OH_ArkUI_NodeUtils_GetFirstChildIndexWithoutExpand",
    "OH_ArkUI_NodeUtils_GetLastChildIndexWithoutExpand",
    "OH_ArkUI_NodeUtils_GetLayoutPosition",
    "OH_ArkUI_NodeUtils_GetLayoutPositionInGlobalDisplay",
    "OH_ArkUI_NodeUtils_GetLayoutPositionInScreen",
    "OH_ArkUI_NodeUtils_GetLayoutPositionInWindow",
    "OH_ArkUI_NodeUtils_GetLayoutSize",
    "OH_ArkUI_NodeUtils_GetNodeHandleByUniqueId",
    "OH_ArkUI_NodeUtils_GetNodeType",
    "OH_ArkUI_NodeUtils_GetNodeUniqueId",
    "OH_ArkUI_NodeUtils_GetParentInPageTree",
    "OH_ArkUI_NodeUtils_GetPositionToParent",
    "OH_ArkUI_NodeUtils_GetPositionWithTranslateInScreen",
    "OH_ArkUI_NodeUtils_GetPositionWithTranslateInWindow",
    "OH_ArkUI_NodeUtils_GetWindowInfo",
    "OH_ArkUI_NodeUtils_IsCreatedByNDK",
    "OH_ArkUI_NodeUtils_MoveTo",
    "OH_ArkUI_NodeUtils_RemoveCustomProperty",
    "OH_ArkUI_NodeUtils_SetCrossLanguageOption",
    "OH_ArkUI_NotifyArkTSEnvDestroy",
    "OH_ArkUI_PanGesture_GetDistanceByToolType",
    "OH_ArkUI_PanGesture_GetOffsetX",
    "OH_ArkUI_PanGesture_GetOffsetY",
    "OH_ArkUI_PanGesture_GetVelocity",
    "OH_ArkUI_PanGesture_GetVelocityX",
    "OH_ArkUI_PanGesture_GetVelocityY",
    "OH_ArkUI_PanGesture_SetDistanceMap",
    "OH_ArkUI_ParagraphStyle_Create",
    "OH_ArkUI_ParagraphStyle_Destroy",
    "OH_ArkUI_ParagraphStyle_GetLeadingMarginHeight",
    "OH_ArkUI_ParagraphStyle_GetLeadingMarginPixelMap",
    "OH_ArkUI_ParagraphStyle_GetLeadingMarginWidth",
    "OH_ArkUI_ParagraphStyle_GetMaxLines",
    "OH_ArkUI_ParagraphStyle_GetOverflow",
    "OH_ArkUI_ParagraphStyle_GetParagraphSpacing",
    "OH_ArkUI_ParagraphStyle_GetTextAlign",
    "OH_ArkUI_ParagraphStyle_GetTextDirection",
    "OH_ArkUI_ParagraphStyle_GetTextIndent",
    "OH_ArkUI_ParagraphStyle_GetTextVerticalAlign",
    "OH_ArkUI_ParagraphStyle_GetWordBreak",
    "OH_ArkUI_ParagraphStyle_RegisterOnDrawLeadingMarginCallback",
    "OH_ArkUI_ParagraphStyle_RegisterOnGetLeadingMarginCallback",
    "OH_ArkUI_ParagraphStyle_SetLeadingMarginHeight",
    "OH_ArkUI_ParagraphStyle_SetLeadingMarginPixelMap",
    "OH_ArkUI_ParagraphStyle_SetLeadingMarginWidth",
    "OH_ArkUI_ParagraphStyle_SetMaxLines",
    "OH_ArkUI_ParagraphStyle_SetOverflow",
    "OH_ArkUI_ParagraphStyle_SetParagraphSpacing",
    "OH_ArkUI_ParagraphStyle_SetTextAlign",
    "OH_ArkUI_ParagraphStyle_SetTextDirection",
    "OH_ArkUI_ParagraphStyle_SetTextIndent",
    "OH_ArkUI_ParagraphStyle_SetTextVerticalAlign",
    "OH_ArkUI_ParagraphStyle_SetWordBreak",
    "OH_ArkUI_ParallelInnerGestureEvent_GetConflictRecognizers",
    "OH_ArkUI_ParallelInnerGestureEvent_GetCurrentRecognizer",
    "OH_ArkUI_ParallelInnerGestureEvent_GetUserData",
    "OH_ArkUI_PickerIndicatorStyle_ConfigureBackground",
    "OH_ArkUI_PickerIndicatorStyle_ConfigureDivider",
    "OH_ArkUI_PickerIndicatorStyle_Create",
    "OH_ArkUI_PickerIndicatorStyle_Dispose",
    "OH_ArkUI_PinchGesture_GetCenterX",
    "OH_ArkUI_PinchGesture_GetCenterY",
    "OH_ArkUI_PinchGesture_GetScale",
    "OH_ArkUI_PixelRoundPolicy_Create",
    "OH_ArkUI_PixelRoundPolicy_Dispose",
    "OH_ArkUI_PixelRoundPolicy_GetBottom",
    "OH_ArkUI_PixelRoundPolicy_GetEnd",
    "OH_ArkUI_PixelRoundPolicy_GetStart",
    "OH_ArkUI_PixelRoundPolicy_GetTop",
    "OH_ArkUI_PixelRoundPolicy_SetBottom",
    "OH_ArkUI_PixelRoundPolicy_SetEnd",
    "OH_ArkUI_PixelRoundPolicy_SetStart",
    "OH_ArkUI_PixelRoundPolicy_SetTop",
    "OH_ArkUI_PointerEvent_CreateClonedEvent",
    "OH_ArkUI_PointerEvent_CreateClonedPointerEvent",
    "OH_ArkUI_PointerEvent_CreatePointerEvent",
    "OH_ArkUI_PointerEvent_DestroyClonedEvent",
    "OH_ArkUI_PointerEvent_DestroyClonedPointerEvent",
    "OH_ArkUI_PointerEvent_GetChangedPointerId",
    "OH_ArkUI_PointerEvent_GetCurrentLocalX",
    "OH_ArkUI_PointerEvent_GetCurrentLocalXByIndex",
    "OH_ArkUI_PointerEvent_GetCurrentLocalY",
    "OH_ArkUI_PointerEvent_GetCurrentLocalYByIndex",
    "OH_ArkUI_PointerEvent_GetDisplayX",
    "OH_ArkUI_PointerEvent_GetDisplayXByIndex",
    "OH_ArkUI_PointerEvent_GetDisplayY",
    "OH_ArkUI_PointerEvent_GetDisplayYByIndex",
    "OH_ArkUI_PointerEvent_GetGlobalDisplayX",
    "OH_ArkUI_PointerEvent_GetGlobalDisplayXByIndex",
    "OH_ArkUI_PointerEvent_GetGlobalDisplayY",
    "OH_ArkUI_PointerEvent_GetGlobalDisplayYByIndex",
    "OH_ArkUI_PointerEvent_GetHistoryDisplayX",
    "OH_ArkUI_PointerEvent_GetHistoryDisplayY",
    "OH_ArkUI_PointerEvent_GetHistoryEventTime",
    "OH_ArkUI_PointerEvent_GetHistoryGlobalDisplayX",
    "OH_ArkUI_PointerEvent_GetHistoryGlobalDisplayY",
    "OH_ArkUI_PointerEvent_GetHistoryPointerCount",
    "OH_ArkUI_PointerEvent_GetHistoryPointerId",
    "OH_ArkUI_PointerEvent_GetHistoryPressure",
    "OH_ArkUI_PointerEvent_GetHistorySize",
    "OH_ArkUI_PointerEvent_GetHistoryTiltX",
    "OH_ArkUI_PointerEvent_GetHistoryTiltY",
    "OH_ArkUI_PointerEvent_GetHistoryTouchAreaHeight",
    "OH_ArkUI_PointerEvent_GetHistoryTouchAreaWidth",
    "OH_ArkUI_PointerEvent_GetHistoryWindowX",
    "OH_ArkUI_PointerEvent_GetHistoryWindowY",
    "OH_ArkUI_PointerEvent_GetHistoryX",
    "OH_ArkUI_PointerEvent_GetHistoryY",
    "OH_ArkUI_PointerEvent_GetInteractionHand",
    "OH_ArkUI_PointerEvent_GetInteractionHandByIndex",
    "OH_ArkUI_PointerEvent_GetPointerCount",
    "OH_ArkUI_PointerEvent_GetPointerId",
    "OH_ArkUI_PointerEvent_GetPressedTimeByIndex",
    "OH_ArkUI_PointerEvent_GetPressure",
    "OH_ArkUI_PointerEvent_GetRollAngle",
    "OH_ArkUI_PointerEvent_GetTiltX",
    "OH_ArkUI_PointerEvent_GetTiltY",
    "OH_ArkUI_PointerEvent_GetTouchAreaHeight",
    "OH_ArkUI_PointerEvent_GetTouchAreaWidth",
    "OH_ArkUI_PointerEvent_GetWindowX",
    "OH_ArkUI_PointerEvent_GetWindowXByIndex",
    "OH_ArkUI_PointerEvent_GetWindowY",
    "OH_ArkUI_PointerEvent_GetWindowYByIndex",
    "OH_ArkUI_PointerEvent_GetX",
    "OH_ArkUI_PointerEvent_GetXByIndex",
    "OH_ArkUI_PointerEvent_GetY",
    "OH_ArkUI_PointerEvent_GetYByIndex",
    "OH_ArkUI_PointerEvent_PostClonedEvent",
    "OH_ArkUI_PointerEvent_PostClonedEventWithStrategy",
    "OH_ArkUI_PointerEvent_SetClonedEventActionType",
    "OH_ArkUI_PointerEvent_SetClonedEventChangedFingerId",
    "OH_ArkUI_PointerEvent_SetClonedEventFingerIdByIndex",
    "OH_ArkUI_PointerEvent_SetClonedEventLocalPosition",
    "OH_ArkUI_PointerEvent_SetClonedEventLocalPositionByIndex",
    "OH_ArkUI_PointerEvent_SetInterceptHitTestMode",
    "OH_ArkUI_PointerEvent_SetStopPropagation",
    "OH_ArkUI_PositionEdges_Copy",
    "OH_ArkUI_PositionEdges_Create",
    "OH_ArkUI_PositionEdges_Dispose",
    "OH_ArkUI_PositionEdges_GetBottom",
    "OH_ArkUI_PositionEdges_GetLeft",
    "OH_ArkUI_PositionEdges_GetRight",
    "OH_ArkUI_PositionEdges_GetTop",
    "OH_ArkUI_PositionEdges_SetBottom",
    "OH_ArkUI_PositionEdges_SetLeft",
    "OH_ArkUI_PositionEdges_SetRight",
    "OH_ArkUI_PositionEdges_SetTop",
    "OH_ArkUI_PostAsyncUITask",
    "OH_ArkUI_PostFrameCallback",
    "OH_ArkUI_PostIdleCallback",
    "OH_ArkUI_PostUITask",
    "OH_ArkUI_PostUITaskAndWait",
    "OH_ArkUI_PreventGestureRecognizerBegin",
    "OH_ArkUI_ProgressLinearStyleOption_Create",
    "OH_ArkUI_ProgressLinearStyleOption_Destroy",
    "OH_ArkUI_ProgressLinearStyleOption_GetScanEffectEnabled",
    "OH_ArkUI_ProgressLinearStyleOption_GetSmoothEffectEnabled",
    "OH_ArkUI_ProgressLinearStyleOption_GetStrokeRadius",
    "OH_ArkUI_ProgressLinearStyleOption_GetStrokeWidth",
    "OH_ArkUI_ProgressLinearStyleOption_SetScanEffectEnabled",
    "OH_ArkUI_ProgressLinearStyleOption_SetSmoothEffectEnabled",
    "OH_ArkUI_ProgressLinearStyleOption_SetStrokeRadius",
    "OH_ArkUI_ProgressLinearStyleOption_SetStrokeWidth",
    "OH_ArkUI_QueryModuleInterface",
    "OH_ArkUI_QueryModuleInterfaceByName",
    "OH_ArkUI_RegisterDrawCallbackOnNodeHandle",
    "OH_ArkUI_RegisterLayoutCallbackOnNodeHandle",
    "OH_ArkUI_RegisterSystemColorModeChangeEvent",
    "OH_ArkUI_RegisterSystemFontStyleChangeEvent",
    "OH_ArkUI_RemoveSupportedUIStates",
    "OH_ArkUI_RenderNodeUtils_AddChild",
    "OH_ArkUI_RenderNodeUtils_AddRenderNode",
    "OH_ArkUI_RenderNodeUtils_AttachColorAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_AttachColorProperty",
    "OH_ArkUI_RenderNodeUtils_AttachContentModifier",
    "OH_ArkUI_RenderNodeUtils_AttachFloatAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_AttachFloatProperty",
    "OH_ArkUI_RenderNodeUtils_AttachVector2AnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_AttachVector2Property",
    "OH_ArkUI_RenderNodeUtils_ClearChildren",
    "OH_ArkUI_RenderNodeUtils_ClearRenderNodeChildren",
    "OH_ArkUI_RenderNodeUtils_CreateBlurStyleOption",
    "OH_ArkUI_RenderNodeUtils_CreateCircleShapeOption",
    "OH_ArkUI_RenderNodeUtils_CreateColorAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_CreateColorProperty",
    "OH_ArkUI_RenderNodeUtils_CreateCommandPathOption",
    "OH_ArkUI_RenderNodeUtils_CreateContentModifier",
    "OH_ArkUI_RenderNodeUtils_CreateFloatAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_CreateFloatProperty",
    "OH_ArkUI_RenderNodeUtils_CreateNode",
    "OH_ArkUI_RenderNodeUtils_CreateNodeBorderColorOption",
    "OH_ArkUI_RenderNodeUtils_CreateNodeBorderRadiusOption",
    "OH_ArkUI_RenderNodeUtils_CreateNodeBorderStyleOption",
    "OH_ArkUI_RenderNodeUtils_CreateNodeBorderWidthOption",
    "OH_ArkUI_RenderNodeUtils_CreateRectShapeOption",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromCircleShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromCommandPath",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromOvalShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromRectShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromRoundRectShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromCircleShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromCommandPath",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromOvalShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromRectShape",
    "OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromRoundRectShape",
    "OH_ArkUI_RenderNodeUtils_CreateRoundRectShapeOption",
    "OH_ArkUI_RenderNodeUtils_CreateVector2AnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_CreateVector2Property",
    "OH_ArkUI_RenderNodeUtils_DisposeBlurStyleOption",
    "OH_ArkUI_RenderNodeUtils_DisposeCircleShapeOption",
    "OH_ArkUI_RenderNodeUtils_DisposeColorAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_DisposeColorProperty",
    "OH_ArkUI_RenderNodeUtils_DisposeCommandPathOption",
    "OH_ArkUI_RenderNodeUtils_DisposeContentModifier",
    "OH_ArkUI_RenderNodeUtils_DisposeFloatAnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_DisposeFloatProperty",
    "OH_ArkUI_RenderNodeUtils_DisposeNode",
    "OH_ArkUI_RenderNodeUtils_DisposeNodeBorderColorOption",
    "OH_ArkUI_RenderNodeUtils_DisposeNodeBorderRadiusOption",
    "OH_ArkUI_RenderNodeUtils_DisposeNodeBorderStyleOption",
    "OH_ArkUI_RenderNodeUtils_DisposeNodeBorderWidthOption",
    "OH_ArkUI_RenderNodeUtils_DisposeRectShapeOption",
    "OH_ArkUI_RenderNodeUtils_DisposeRenderNodeClipOption",
    "OH_ArkUI_RenderNodeUtils_DisposeRenderNodeMaskOption",
    "OH_ArkUI_RenderNodeUtils_DisposeRoundRectShapeOption",
    "OH_ArkUI_RenderNodeUtils_DisposeVector2AnimatableProperty",
    "OH_ArkUI_RenderNodeUtils_DisposeVector2Property",
    "OH_ArkUI_RenderNodeUtils_GetBackgroundColor",
    "OH_ArkUI_RenderNodeUtils_GetBorderColor",
    "OH_ArkUI_RenderNodeUtils_GetBorderRadius",
    "OH_ArkUI_RenderNodeUtils_GetBorderStyle",
    "OH_ArkUI_RenderNodeUtils_GetBorderWidth",
    "OH_ArkUI_RenderNodeUtils_GetBounds",
    "OH_ArkUI_RenderNodeUtils_GetChild",
    "OH_ArkUI_RenderNodeUtils_GetChildren",
    "OH_ArkUI_RenderNodeUtils_GetChildrenCount",
    "OH_ArkUI_RenderNodeUtils_GetClipToBounds",
    "OH_ArkUI_RenderNodeUtils_GetClipToFrame",
    "OH_ArkUI_RenderNodeUtils_GetColorAnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_GetColorPropertyValue",
    "OH_ArkUI_RenderNodeUtils_GetFirstChild",
    "OH_ArkUI_RenderNodeUtils_GetFloatAnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_GetFloatPropertyValue",
    "OH_ArkUI_RenderNodeUtils_GetNextSibling",
    "OH_ArkUI_RenderNodeUtils_GetOpacity",
    "OH_ArkUI_RenderNodeUtils_GetPivot",
    "OH_ArkUI_RenderNodeUtils_GetPosition",
    "OH_ArkUI_RenderNodeUtils_GetPreviousSibling",
    "OH_ArkUI_RenderNodeUtils_GetRenderNode",
    "OH_ArkUI_RenderNodeUtils_GetRotation",
    "OH_ArkUI_RenderNodeUtils_GetScale",
    "OH_ArkUI_RenderNodeUtils_GetShadowAlpha",
    "OH_ArkUI_RenderNodeUtils_GetShadowColor",
    "OH_ArkUI_RenderNodeUtils_GetShadowElevation",
    "OH_ArkUI_RenderNodeUtils_GetShadowOffset",
    "OH_ArkUI_RenderNodeUtils_GetShadowRadius",
    "OH_ArkUI_RenderNodeUtils_GetSize",
    "OH_ArkUI_RenderNodeUtils_GetTranslation",
    "OH_ArkUI_RenderNodeUtils_GetVector2AnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_GetVector2PropertyValue",
    "OH_ArkUI_RenderNodeUtils_InsertChildAfter",
    "OH_ArkUI_RenderNodeUtils_Invalidate",
    "OH_ArkUI_RenderNodeUtils_RemoveChild",
    "OH_ArkUI_RenderNodeUtils_RemoveRenderNode",
    "OH_ArkUI_RenderNodeUtils_ResetBackgroundBlurOption",
    "OH_ArkUI_RenderNodeUtils_ResetContentBlurOption",
    "OH_ArkUI_RenderNodeUtils_ResetForegroundBlurOption",
    "OH_ArkUI_RenderNodeUtils_SetBackgroundBlurOption",
    "OH_ArkUI_RenderNodeUtils_SetBackgroundColor",
    "OH_ArkUI_RenderNodeUtils_SetBlurStyleOptionRadius",
    "OH_ArkUI_RenderNodeUtils_SetBorderColor",
    "OH_ArkUI_RenderNodeUtils_SetBorderRadius",
    "OH_ArkUI_RenderNodeUtils_SetBorderStyle",
    "OH_ArkUI_RenderNodeUtils_SetBorderWidth",
    "OH_ArkUI_RenderNodeUtils_SetBounds",
    "OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionCenterX",
    "OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionCenterY",
    "OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionRadius",
    "OH_ArkUI_RenderNodeUtils_SetClip",
    "OH_ArkUI_RenderNodeUtils_SetClipToBounds",
    "OH_ArkUI_RenderNodeUtils_SetClipToFrame",
    "OH_ArkUI_RenderNodeUtils_SetColorAnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_SetColorPropertyValue",
    "OH_ArkUI_RenderNodeUtils_SetCommandPathOptionCommands",
    "OH_ArkUI_RenderNodeUtils_SetContentBlurOption",
    "OH_ArkUI_RenderNodeUtils_SetContentModifierOnDraw",
    "OH_ArkUI_RenderNodeUtils_SetDrawRegion",
    "OH_ArkUI_RenderNodeUtils_SetFloatAnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_SetFloatPropertyValue",
    "OH_ArkUI_RenderNodeUtils_SetForegroundBlurOption",
    "OH_ArkUI_RenderNodeUtils_SetMarkNodeGroup",
    "OH_ArkUI_RenderNodeUtils_SetMask",
    "OH_ArkUI_RenderNodeUtils_SetNodeBorderColorOptionEdgeColor",
    "OH_ArkUI_RenderNodeUtils_SetNodeBorderRadiusOptionCornerRadius",
    "OH_ArkUI_RenderNodeUtils_SetNodeBorderStyleOptionEdgeStyle",
    "OH_ArkUI_RenderNodeUtils_SetNodeBorderWidthOptionEdgeWidth",
    "OH_ArkUI_RenderNodeUtils_SetOpacity",
    "OH_ArkUI_RenderNodeUtils_SetPivot",
    "OH_ArkUI_RenderNodeUtils_SetPosition",
    "OH_ArkUI_RenderNodeUtils_SetRectShapeOptionEdgeValue",
    "OH_ArkUI_RenderNodeUtils_SetRectShapeOptionValue",
    "OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionFillColor",
    "OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionStrokeColor",
    "OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionStrokeWidth",
    "OH_ArkUI_RenderNodeUtils_SetRotation",
    "OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionCornerXY",
    "OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionEdgeValue",
    "OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionValue",
    "OH_ArkUI_RenderNodeUtils_SetScale",
    "OH_ArkUI_RenderNodeUtils_SetShadowAlpha",
    "OH_ArkUI_RenderNodeUtils_SetShadowColor",
    "OH_ArkUI_RenderNodeUtils_SetShadowElevation",
    "OH_ArkUI_RenderNodeUtils_SetShadowOffset",
    "OH_ArkUI_RenderNodeUtils_SetShadowRadius",
    "OH_ArkUI_RenderNodeUtils_SetSize",
    "OH_ArkUI_RenderNodeUtils_SetTransform",
    "OH_ArkUI_RenderNodeUtils_SetTranslation",
    "OH_ArkUI_RenderNodeUtils_SetVector2AnimatablePropertyValue",
    "OH_ArkUI_RenderNodeUtils_SetVector2PropertyValue",
    "OH_ArkUI_RotationGesture_GetAngle",
    "OH_ArkUI_RunTaskInScope",
    "OH_ArkUI_SelectedDragPreviewStyle_Create",
    "OH_ArkUI_SelectedDragPreviewStyle_Dispose",
    "OH_ArkUI_SelectedDragPreviewStyle_GetColor",
    "OH_ArkUI_SelectedDragPreviewStyle_SetColor",
    "OH_ArkUI_SelectionOptions_Create",
    "OH_ArkUI_SelectionOptions_Dispose",
    "OH_ArkUI_SelectionOptions_GetMenuPolicy",
    "OH_ArkUI_SelectionOptions_SetMenuPolicy",
    "OH_ArkUI_SendAccessibilityAsyncEvent",
    "OH_ArkUI_SetArkUIGestureRecognizerDisposeNotify",
    "OH_ArkUI_SetForceDarkConfig",
    "OH_ArkUI_SetGestureRecognizerEnabled",
    "OH_ArkUI_SetGestureRecognizerLimitFingerCount",
    "OH_ArkUI_SetTouchTestDoneCallback",
    "OH_ArkUI_ShadowOptions_Create",
    "OH_ArkUI_ShadowOptions_Destroy",
    "OH_ArkUI_ShadowOptions_GetColor",
    "OH_ArkUI_ShadowOptions_GetFill",
    "OH_ArkUI_ShadowOptions_GetOffsetX",
    "OH_ArkUI_ShadowOptions_GetOffsetY",
    "OH_ArkUI_ShadowOptions_GetRadius",
    "OH_ArkUI_ShadowOptions_GetType",
    "OH_ArkUI_ShadowOptions_SetColor",
    "OH_ArkUI_ShadowOptions_SetFill",
    "OH_ArkUI_ShadowOptions_SetOffsetX",
    "OH_ArkUI_ShadowOptions_SetOffsetY",
    "OH_ArkUI_ShadowOptions_SetRadius",
    "OH_ArkUI_ShadowOptions_SetType",
    "OH_ArkUI_ShowCounterConfig_Create",
    "OH_ArkUI_ShowCounterConfig_Dispose",
    "OH_ArkUI_ShowCounterConfig_GetCounterTextColor",
    "OH_ArkUI_ShowCounterConfig_GetCounterTextOverflowColor",
    "OH_ArkUI_ShowCounterConfig_SetCounterTextColor",
    "OH_ArkUI_ShowCounterConfig_SetCounterTextOverflowColor",
    "OH_ArkUI_SnapshotOptions_SetColorMode",
    "OH_ArkUI_SnapshotOptions_SetDynamicRangeMode",
    "OH_ArkUI_SnapshotOptions_SetScale",
    "OH_ArkUI_SpanStyle_Create",
    "OH_ArkUI_SpanStyle_Destroy",
    "OH_ArkUI_SpanStyle_GetBackgroundColorStyle",
    "OH_ArkUI_SpanStyle_GetBaselineOffsetStyle",
    "OH_ArkUI_SpanStyle_GetCustomSpan",
    "OH_ArkUI_SpanStyle_GetDecorationStyle",
    "OH_ArkUI_SpanStyle_GetGestureStyle",
    "OH_ArkUI_SpanStyle_GetImageAttachment",
    "OH_ArkUI_SpanStyle_GetLength",
    "OH_ArkUI_SpanStyle_GetLetterSpacingStyle",
    "OH_ArkUI_SpanStyle_GetLineHeightStyle",
    "OH_ArkUI_SpanStyle_GetLineSpacingStyle",
    "OH_ArkUI_SpanStyle_GetParagraphStyle",
    "OH_ArkUI_SpanStyle_GetStart",
    "OH_ArkUI_SpanStyle_GetStyledKey",
    "OH_ArkUI_SpanStyle_GetTextShadowStyle",
    "OH_ArkUI_SpanStyle_GetTextStyle",
    "OH_ArkUI_SpanStyle_GetUrlStyle",
    "OH_ArkUI_SpanStyle_GetUserDataSpan",
    "OH_ArkUI_SpanStyle_SetBackgroundColorStyle",
    "OH_ArkUI_SpanStyle_SetBaselineOffsetStyle",
    "OH_ArkUI_SpanStyle_SetCustomSpan",
    "OH_ArkUI_SpanStyle_SetDecorationStyle",
    "OH_ArkUI_SpanStyle_SetGestureStyle",
    "OH_ArkUI_SpanStyle_SetImageAttachment",
    "OH_ArkUI_SpanStyle_SetLength",
    "OH_ArkUI_SpanStyle_SetLetterSpacingStyle",
    "OH_ArkUI_SpanStyle_SetLineHeightStyle",
    "OH_ArkUI_SpanStyle_SetLineSpacingStyle",
    "OH_ArkUI_SpanStyle_SetParagraphStyle",
    "OH_ArkUI_SpanStyle_SetStart",
    "OH_ArkUI_SpanStyle_SetTextShadowStyle",
    "OH_ArkUI_SpanStyle_SetTextStyle",
    "OH_ArkUI_SpanStyle_SetUrlStyle",
    "OH_ArkUI_SpanStyle_SetUserDataSpan",
    "OH_ArkUI_StyledString_AddPlaceholder",
    "OH_ArkUI_StyledString_AddText",
    "OH_ArkUI_StyledString_Create",
    "OH_ArkUI_StyledString_CreateTypography",
    "OH_ArkUI_StyledString_Descriptor_AppendStyledString",
    "OH_ArkUI_StyledString_Descriptor_ClearStyles",
    "OH_ArkUI_StyledString_Descriptor_Create",
    "OH_ArkUI_StyledString_Descriptor_CreateWithCustomSpan",
    "OH_ArkUI_StyledString_Descriptor_CreateWithImageAttachment",
    "OH_ArkUI_StyledString_Descriptor_CreateWithString",
    "OH_ArkUI_StyledString_Descriptor_Destroy",
    "OH_ArkUI_StyledString_Descriptor_FromHtml",
    "OH_ArkUI_StyledString_Descriptor_GetLength",
    "OH_ArkUI_StyledString_Descriptor_GetString",
    "OH_ArkUI_StyledString_Descriptor_GetStyles",
    "OH_ArkUI_StyledString_Descriptor_InsertString",
    "OH_ArkUI_StyledString_Descriptor_InsertStyledString",
    "OH_ArkUI_StyledString_Descriptor_InvalidateCustomSpan",
    "OH_ArkUI_StyledString_Descriptor_IsEqual",
    "OH_ArkUI_StyledString_Descriptor_RemoveString",
    "OH_ArkUI_StyledString_Descriptor_RemoveStyle",
    "OH_ArkUI_StyledString_Descriptor_ReplaceString",
    "OH_ArkUI_StyledString_Descriptor_ReplaceStyle",
    "OH_ArkUI_StyledString_Descriptor_ReplaceStyledString",
    "OH_ArkUI_StyledString_Descriptor_SetStyle",
    "OH_ArkUI_StyledString_Descriptor_SubStyledString",
    "OH_ArkUI_StyledString_Destroy",
    "OH_ArkUI_StyledString_PopTextStyle",
    "OH_ArkUI_StyledString_PushTextStyle",
    "OH_ArkUI_SurfaceCallback_Create",
    "OH_ArkUI_SurfaceCallback_Dispose",
    "OH_ArkUI_SurfaceCallback_SetSurfaceChangedEvent",
    "OH_ArkUI_SurfaceCallback_SetSurfaceCreatedEvent",
    "OH_ArkUI_SurfaceCallback_SetSurfaceDestroyedEvent",
    "OH_ArkUI_SurfaceCallback_SetSurfaceHideEvent",
    "OH_ArkUI_SurfaceCallback_SetSurfaceShowEvent",
    "OH_ArkUI_SurfaceHolder_AddSurfaceCallback",
    "OH_ArkUI_SurfaceHolder_Create",
    "OH_ArkUI_SurfaceHolder_Dispose",
    "OH_ArkUI_SurfaceHolder_GetUserData",
    "OH_ArkUI_SurfaceHolder_RemoveSurfaceCallback",
    "OH_ArkUI_SurfaceHolder_SetSurfaceConfig",
    "OH_ArkUI_SurfaceHolder_SetUserData",
    "OH_ArkUI_SwipeGesture_GetAngle",
    "OH_ArkUI_SwipeGesture_GetVelocity",
    "OH_ArkUI_SwiperArrowStyle_Create",
    "OH_ArkUI_SwiperArrowStyle_Destroy",
    "OH_ArkUI_SwiperArrowStyle_GetArrowColor",
    "OH_ArkUI_SwiperArrowStyle_GetArrowSize",
    "OH_ArkUI_SwiperArrowStyle_GetBackgroundColor",
    "OH_ArkUI_SwiperArrowStyle_GetBackgroundSize",
    "OH_ArkUI_SwiperArrowStyle_GetShowBackground",
    "OH_ArkUI_SwiperArrowStyle_GetShowSidebarMiddle",
    "OH_ArkUI_SwiperArrowStyle_SetArrowColor",
    "OH_ArkUI_SwiperArrowStyle_SetArrowSize",
    "OH_ArkUI_SwiperArrowStyle_SetBackgroundColor",
    "OH_ArkUI_SwiperArrowStyle_SetBackgroundSize",
    "OH_ArkUI_SwiperArrowStyle_SetShowBackground",
    "OH_ArkUI_SwiperArrowStyle_SetShowSidebarMiddle",
    "OH_ArkUI_SwiperDigitIndicator_Create",
    "OH_ArkUI_SwiperDigitIndicator_Destroy",
    "OH_ArkUI_SwiperDigitIndicator_GetBottomPosition",
    "OH_ArkUI_SwiperDigitIndicator_GetEndPosition",
    "OH_ArkUI_SwiperDigitIndicator_GetFontColor",
    "OH_ArkUI_SwiperDigitIndicator_GetFontSize",
    "OH_ArkUI_SwiperDigitIndicator_GetFontWeight",
    "OH_ArkUI_SwiperDigitIndicator_GetIgnoreSizeOfBottom",
    "OH_ArkUI_SwiperDigitIndicator_GetSelectedFontColor",
    "OH_ArkUI_SwiperDigitIndicator_GetSelectedFontSize",
    "OH_ArkUI_SwiperDigitIndicator_GetSelectedFontWeight",
    "OH_ArkUI_SwiperDigitIndicator_GetStartPosition",
    "OH_ArkUI_SwiperDigitIndicator_GetTopPosition",
    "OH_ArkUI_SwiperDigitIndicator_SetBottomPosition",
    "OH_ArkUI_SwiperDigitIndicator_SetEndPosition",
    "OH_ArkUI_SwiperDigitIndicator_SetFontColor",
    "OH_ArkUI_SwiperDigitIndicator_SetFontSize",
    "OH_ArkUI_SwiperDigitIndicator_SetFontWeight",
    "OH_ArkUI_SwiperDigitIndicator_SetIgnoreSizeOfBottom",
    "OH_ArkUI_SwiperDigitIndicator_SetSelectedFontColor",
    "OH_ArkUI_SwiperDigitIndicator_SetSelectedFontSize",
    "OH_ArkUI_SwiperDigitIndicator_SetSelectedFontWeight",
    "OH_ArkUI_SwiperDigitIndicator_SetStartPosition",
    "OH_ArkUI_SwiperDigitIndicator_SetTopPosition",
    "OH_ArkUI_SwiperIndicator_Create",
    "OH_ArkUI_SwiperIndicator_Dispose",
    "OH_ArkUI_SwiperIndicator_GetBottomPosition",
    "OH_ArkUI_SwiperIndicator_GetColor",
    "OH_ArkUI_SwiperIndicator_GetEndPosition",
    "OH_ArkUI_SwiperIndicator_GetIgnoreSizeOfBottom",
    "OH_ArkUI_SwiperIndicator_GetItemHeight",
    "OH_ArkUI_SwiperIndicator_GetItemWidth",
    "OH_ArkUI_SwiperIndicator_GetMask",
    "OH_ArkUI_SwiperIndicator_GetMaxDisplayCount",
    "OH_ArkUI_SwiperIndicator_GetSelectedColor",
    "OH_ArkUI_SwiperIndicator_GetSelectedItemHeight",
    "OH_ArkUI_SwiperIndicator_GetSelectedItemWidth",
    "OH_ArkUI_SwiperIndicator_GetSpace",
    "OH_ArkUI_SwiperIndicator_GetStartPosition",
    "OH_ArkUI_SwiperIndicator_GetTopPosition",
    "OH_ArkUI_SwiperIndicator_SetBottomPosition",
    "OH_ArkUI_SwiperIndicator_SetColor",
    "OH_ArkUI_SwiperIndicator_SetEndPosition",
    "OH_ArkUI_SwiperIndicator_SetIgnoreSizeOfBottom",
    "OH_ArkUI_SwiperIndicator_SetItemHeight",
    "OH_ArkUI_SwiperIndicator_SetItemWidth",
    "OH_ArkUI_SwiperIndicator_SetMask",
    "OH_ArkUI_SwiperIndicator_SetMaxDisplayCount",
    "OH_ArkUI_SwiperIndicator_SetSelectedColor",
    "OH_ArkUI_SwiperIndicator_SetSelectedItemHeight",
    "OH_ArkUI_SwiperIndicator_SetSelectedItemWidth",
    "OH_ArkUI_SwiperIndicator_SetSpace",
    "OH_ArkUI_SwiperIndicator_SetStartPosition",
    "OH_ArkUI_SwiperIndicator_SetTopPosition",
    "OH_ArkUI_Swiper_FakeDragBy",
    "OH_ArkUI_Swiper_FinishAnimation",
    "OH_ArkUI_Swiper_IsFakeDragging",
    "OH_ArkUI_Swiper_ShowNext",
    "OH_ArkUI_Swiper_ShowPrevious",
    "OH_ArkUI_Swiper_StartFakeDrag",
    "OH_ArkUI_Swiper_StopFakeDrag",
    "OH_ArkUI_SystemFontStyleEvent_GetFontSizeScale",
    "OH_ArkUI_SystemFontStyleEvent_GetFontWeightScale",
    "OH_ArkUI_TextCascadePickerRangeContentArray_Create",
    "OH_ArkUI_TextCascadePickerRangeContentArray_Destroy",
    "OH_ArkUI_TextCascadePickerRangeContentArray_SetChildAtIndex",
    "OH_ArkUI_TextCascadePickerRangeContentArray_SetTextAtIndex",
    "OH_ArkUI_TextContentBaseController_Create",
    "OH_ArkUI_TextContentBaseController_DeleteBackward",
    "OH_ArkUI_TextContentBaseController_Dispose",
    "OH_ArkUI_TextContentBaseController_ScrollToVisible",
    "OH_ArkUI_TextController_Create",
    "OH_ArkUI_TextController_Destroy",
    "OH_ArkUI_TextController_SetStyledString",
    "OH_ArkUI_TextDataDetectorConfig_Create",
    "OH_ArkUI_TextDataDetectorConfig_Destroy",
    "OH_ArkUI_TextDataDetectorConfig_GetColor",
    "OH_ArkUI_TextDataDetectorConfig_GetDecorationStyleOptions",
    "OH_ArkUI_TextDataDetectorConfig_GetEnablePreviewMenu",
    "OH_ArkUI_TextDataDetectorConfig_GetTypes",
    "OH_ArkUI_TextDataDetectorConfig_RegisterOnDetectResultUpdateCallback",
    "OH_ArkUI_TextDataDetectorConfig_SetColor",
    "OH_ArkUI_TextDataDetectorConfig_SetDecorationStyleOptions",
    "OH_ArkUI_TextDataDetectorConfig_SetEnablePreviewMenu",
    "OH_ArkUI_TextDataDetectorConfig_SetTypes",
    "OH_ArkUI_TextEditMenuOptions_Create",
    "OH_ArkUI_TextEditMenuOptions_Dispose",
    "OH_ArkUI_TextEditMenuOptions_RegisterOnCreateMenuCallback",
    "OH_ArkUI_TextEditMenuOptions_RegisterOnMenuItemClickCallback",
    "OH_ArkUI_TextEditMenuOptions_RegisterOnPrepareMenuCallback",
    "OH_ArkUI_TextEditorChangeEvent_GetPreviewStyledString",
    "OH_ArkUI_TextEditorChangeEvent_GetRangeBefore",
    "OH_ArkUI_TextEditorChangeEvent_GetReplacementStyledString",
    "OH_ArkUI_TextEditorParagraphStyle_Create",
    "OH_ArkUI_TextEditorParagraphStyle_Destroy",
    "OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginHeight",
    "OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginPixelMap",
    "OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginWidth",
    "OH_ArkUI_TextEditorParagraphStyle_GetLineBreakStrategy",
    "OH_ArkUI_TextEditorParagraphStyle_GetParagraphSpacing",
    "OH_ArkUI_TextEditorParagraphStyle_GetTextAlign",
    "OH_ArkUI_TextEditorParagraphStyle_GetTextDirection",
    "OH_ArkUI_TextEditorParagraphStyle_GetTextVerticalAlign",
    "OH_ArkUI_TextEditorParagraphStyle_GetWordBreak",
    "OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginHeight",
    "OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginPixelMap",
    "OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginWidth",
    "OH_ArkUI_TextEditorParagraphStyle_SetLineBreakStrategy",
    "OH_ArkUI_TextEditorParagraphStyle_SetParagraphSpacing",
    "OH_ArkUI_TextEditorParagraphStyle_SetTextAlign",
    "OH_ArkUI_TextEditorParagraphStyle_SetTextDirection",
    "OH_ArkUI_TextEditorParagraphStyle_SetTextVerticalAlign",
    "OH_ArkUI_TextEditorParagraphStyle_SetWordBreak",
    "OH_ArkUI_TextEditorPlaceholderOptions_Create",
    "OH_ArkUI_TextEditorPlaceholderOptions_Destroy",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetFontColor",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetFontFamily",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetFontSize",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetFontStyle",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetFontWeight",
    "OH_ArkUI_TextEditorPlaceholderOptions_GetValue",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetFontColor",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetFontFamily",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetFontSize",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetFontStyle",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetFontWeight",
    "OH_ArkUI_TextEditorPlaceholderOptions_SetValue",
    "OH_ArkUI_TextEditorSelectionMenuOptions_Create",
    "OH_ArkUI_TextEditorSelectionMenuOptions_Destroy",
    "OH_ArkUI_TextEditorSelectionMenuOptions_GetContentNode",
    "OH_ArkUI_TextEditorSelectionMenuOptions_GetHapticFeedbackMode",
    "OH_ArkUI_TextEditorSelectionMenuOptions_GetMenuType",
    "OH_ArkUI_TextEditorSelectionMenuOptions_GetResponseType",
    "OH_ArkUI_TextEditorSelectionMenuOptions_GetSpanType",
    "OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuAppearCallback",
    "OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuDisappearCallback",
    "OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuHideCallback",
    "OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuShowCallback",
    "OH_ArkUI_TextEditorSelectionMenuOptions_SetContentNode",
    "OH_ArkUI_TextEditorSelectionMenuOptions_SetHapticFeedbackMode",
    "OH_ArkUI_TextEditorSelectionMenuOptions_SetMenuType",
    "OH_ArkUI_TextEditorSelectionMenuOptions_SetResponseType",
    "OH_ArkUI_TextEditorSelectionMenuOptions_SetSpanType",
    "OH_ArkUI_TextEditorStyledStringController_CloseSelectionMenu",
    "OH_ArkUI_TextEditorStyledStringController_Create",
    "OH_ArkUI_TextEditorStyledStringController_DeleteBackward",
    "OH_ArkUI_TextEditorStyledStringController_Destroy",
    "OH_ArkUI_TextEditorStyledStringController_GetCaretOffset",
    "OH_ArkUI_TextEditorStyledStringController_GetCaretRect",
    "OH_ArkUI_TextEditorStyledStringController_GetPreviewText",
    "OH_ArkUI_TextEditorStyledStringController_GetSelection",
    "OH_ArkUI_TextEditorStyledStringController_GetStyledString",
    "OH_ArkUI_TextEditorStyledStringController_GetTypingStyle",
    "OH_ArkUI_TextEditorStyledStringController_IsEditing",
    "OH_ArkUI_TextEditorStyledStringController_ScrollToVisible",
    "OH_ArkUI_TextEditorStyledStringController_SetCaretOffset",
    "OH_ArkUI_TextEditorStyledStringController_SetSelection",
    "OH_ArkUI_TextEditorStyledStringController_SetStyledPlaceholder",
    "OH_ArkUI_TextEditorStyledStringController_SetStyledString",
    "OH_ArkUI_TextEditorStyledStringController_SetTypingParagraphStyle",
    "OH_ArkUI_TextEditorStyledStringController_SetTypingStyle",
    "OH_ArkUI_TextEditorStyledStringController_StopEditing",
    "OH_ArkUI_TextEditorTextStyle_Create",
    "OH_ArkUI_TextEditorTextStyle_Destroy",
    "OH_ArkUI_TextEditorTextStyle_GetDecoration",
    "OH_ArkUI_TextEditorTextStyle_GetFontColor",
    "OH_ArkUI_TextEditorTextStyle_GetFontFamily",
    "OH_ArkUI_TextEditorTextStyle_GetFontFeature",
    "OH_ArkUI_TextEditorTextStyle_GetFontSize",
    "OH_ArkUI_TextEditorTextStyle_GetFontStyle",
    "OH_ArkUI_TextEditorTextStyle_GetFontWeight",
    "OH_ArkUI_TextEditorTextStyle_GetHalfLeading",
    "OH_ArkUI_TextEditorTextStyle_GetLetterSpacing",
    "OH_ArkUI_TextEditorTextStyle_GetLineHeight",
    "OH_ArkUI_TextEditorTextStyle_GetTextBackgroundColor",
    "OH_ArkUI_TextEditorTextStyle_GetTextBackgroundRadius",
    "OH_ArkUI_TextEditorTextStyle_GetTextShadows",
    "OH_ArkUI_TextEditorTextStyle_SetDecoration",
    "OH_ArkUI_TextEditorTextStyle_SetFontColor",
    "OH_ArkUI_TextEditorTextStyle_SetFontFamily",
    "OH_ArkUI_TextEditorTextStyle_SetFontFeature",
    "OH_ArkUI_TextEditorTextStyle_SetFontSize",
    "OH_ArkUI_TextEditorTextStyle_SetFontStyle",
    "OH_ArkUI_TextEditorTextStyle_SetFontWeight",
    "OH_ArkUI_TextEditorTextStyle_SetHalfLeading",
    "OH_ArkUI_TextEditorTextStyle_SetLetterSpacing",
    "OH_ArkUI_TextEditorTextStyle_SetLineHeight",
    "OH_ArkUI_TextEditorTextStyle_SetTextBackgroundColor",
    "OH_ArkUI_TextEditorTextStyle_SetTextBackgroundRadius",
    "OH_ArkUI_TextEditorTextStyle_SetTextShadows",
    "OH_ArkUI_TextLayoutManager_Dispose",
    "OH_ArkUI_TextLayoutManager_GetCharacterPositionAtCoordinate",
    "OH_ArkUI_TextLayoutManager_GetCharacterRangeForGlyphRange",
    "OH_ArkUI_TextLayoutManager_GetGlyphPositionAtCoordinate",
    "OH_ArkUI_TextLayoutManager_GetGlyphRangeForCharacterRange",
    "OH_ArkUI_TextLayoutManager_GetLineCount",
    "OH_ArkUI_TextLayoutManager_GetLineMetrics",
    "OH_ArkUI_TextLayoutManager_GetRectsForRange",
    "OH_ArkUI_TextMarqueeOptions_Create",
    "OH_ArkUI_TextMarqueeOptions_Dispose",
    "OH_ArkUI_TextMarqueeOptions_GetDelay",
    "OH_ArkUI_TextMarqueeOptions_GetFadeout",
    "OH_ArkUI_TextMarqueeOptions_GetFromStart",
    "OH_ArkUI_TextMarqueeOptions_GetLoop",
    "OH_ArkUI_TextMarqueeOptions_GetSpacing",
    "OH_ArkUI_TextMarqueeOptions_GetStart",
    "OH_ArkUI_TextMarqueeOptions_GetStartPolicy",
    "OH_ArkUI_TextMarqueeOptions_GetStep",
    "OH_ArkUI_TextMarqueeOptions_GetUpdatePolicy",
    "OH_ArkUI_TextMarqueeOptions_SetDelay",
    "OH_ArkUI_TextMarqueeOptions_SetFadeout",
    "OH_ArkUI_TextMarqueeOptions_SetFromStart",
    "OH_ArkUI_TextMarqueeOptions_SetLoop",
    "OH_ArkUI_TextMarqueeOptions_SetSpacing",
    "OH_ArkUI_TextMarqueeOptions_SetStart",
    "OH_ArkUI_TextMarqueeOptions_SetStartPolicy",
    "OH_ArkUI_TextMarqueeOptions_SetStep",
    "OH_ArkUI_TextMarqueeOptions_SetUpdatePolicy",
    "OH_ArkUI_TextMenuItemArray_Clear",
    "OH_ArkUI_TextMenuItemArray_Erase",
    "OH_ArkUI_TextMenuItemArray_GetItem",
    "OH_ArkUI_TextMenuItemArray_GetSize",
    "OH_ArkUI_TextMenuItemArray_Insert",
    "OH_ArkUI_TextMenuItem_Create",
    "OH_ArkUI_TextMenuItem_Dispose",
    "OH_ArkUI_TextMenuItem_GetContent",
    "OH_ArkUI_TextMenuItem_GetIcon",
    "OH_ArkUI_TextMenuItem_GetId",
    "OH_ArkUI_TextMenuItem_GetLabelInfo",
    "OH_ArkUI_TextMenuItem_SetContent",
    "OH_ArkUI_TextMenuItem_SetIcon",
    "OH_ArkUI_TextMenuItem_SetId",
    "OH_ArkUI_TextMenuItem_SetLabelInfo",
    "OH_ArkUI_TextPickerRangeContentArray_Create",
    "OH_ArkUI_TextPickerRangeContentArray_Destroy",
    "OH_ArkUI_TextPickerRangeContentArray_SetIconAtIndex",
    "OH_ArkUI_TextPickerRangeContentArray_SetTextAtIndex",
    "OH_ArkUI_TextSelectionMenuOptions_Create",
    "OH_ArkUI_TextSelectionMenuOptions_Dispose",
    "OH_ArkUI_TextSelectionMenuOptions_GetContentNode",
    "OH_ArkUI_TextSelectionMenuOptions_GetHapticFeedbackMode",
    "OH_ArkUI_TextSelectionMenuOptions_GetResponseType",
    "OH_ArkUI_TextSelectionMenuOptions_GetSpanType",
    "OH_ArkUI_TextSelectionMenuOptions_RegisterOnMenuHideCallback",
    "OH_ArkUI_TextSelectionMenuOptions_RegisterOnMenuShowCallback",
    "OH_ArkUI_TextSelectionMenuOptions_SetContentNode",
    "OH_ArkUI_TextSelectionMenuOptions_SetHapticFeedbackMode",
    "OH_ArkUI_TextSelectionMenuOptions_SetResponseType",
    "OH_ArkUI_TextSelectionMenuOptions_SetSpanType",
    "OH_ArkUI_TextShadowStyle_Create",
    "OH_ArkUI_TextShadowStyle_Destroy",
    "OH_ArkUI_TextShadowStyle_GetTextShadow",
    "OH_ArkUI_TextShadowStyle_SetTextShadow",
    "OH_ArkUI_TextStyle_Create",
    "OH_ArkUI_TextStyle_Destroy",
    "OH_ArkUI_TextStyle_GetFontColor",
    "OH_ArkUI_TextStyle_GetFontFamily",
    "OH_ArkUI_TextStyle_GetFontSize",
    "OH_ArkUI_TextStyle_GetFontStyle",
    "OH_ArkUI_TextStyle_GetFontWeight",
    "OH_ArkUI_TextStyle_GetStrokeColor",
    "OH_ArkUI_TextStyle_GetStrokeWidth",
    "OH_ArkUI_TextStyle_GetSuperscript",
    "OH_ArkUI_TextStyle_SetFontColor",
    "OH_ArkUI_TextStyle_SetFontFamily",
    "OH_ArkUI_TextStyle_SetFontSize",
    "OH_ArkUI_TextStyle_SetFontStyle",
    "OH_ArkUI_TextStyle_SetFontWeight",
    "OH_ArkUI_TextStyle_SetStrokeColor",
    "OH_ArkUI_TextStyle_SetStrokeWidth",
    "OH_ArkUI_TextStyle_SetSuperscript",
    "OH_ArkUI_TouchRecognizer_CancelTouch",
    "OH_ArkUI_TouchRecognizer_GetNodeHandle",
    "OH_ArkUI_TouchRecognizer_IsHostBelongsTo",
    "OH_ArkUI_TouchTestInfoItem_GetChildId",
    "OH_ArkUI_TouchTestInfoItem_GetChildRect",
    "OH_ArkUI_TouchTestInfoItem_GetWindowX",
    "OH_ArkUI_TouchTestInfoItem_GetWindowY",
    "OH_ArkUI_TouchTestInfoItem_GetX",
    "OH_ArkUI_TouchTestInfoItem_GetXRelativeToParent",
    "OH_ArkUI_TouchTestInfoItem_GetY",
    "OH_ArkUI_TouchTestInfoItem_GetYRelativeToParent",
    "OH_ArkUI_TouchTestInfo_GetTouchTestInfoList",
    "OH_ArkUI_TouchTestInfo_SetTouchResultId",
    "OH_ArkUI_TouchTestInfo_SetTouchResultStrategy",
    "OH_ArkUI_TransitionEffect_Combine",
    "OH_ArkUI_TransitionEffect_Dispose",
    "OH_ArkUI_TransitionEffect_SetAnimation",
    "OH_ArkUI_UIInputEvent_GetAction",
    "OH_ArkUI_UIInputEvent_GetCoastingAxisEvent",
    "OH_ArkUI_UIInputEvent_GetDeviceId",
    "OH_ArkUI_UIInputEvent_GetEventTargetGlobalPositionX",
    "OH_ArkUI_UIInputEvent_GetEventTargetGlobalPositionY",
    "OH_ArkUI_UIInputEvent_GetEventTargetHeight",
    "OH_ArkUI_UIInputEvent_GetEventTargetPositionX",
    "OH_ArkUI_UIInputEvent_GetEventTargetPositionY",
    "OH_ArkUI_UIInputEvent_GetEventTargetWidth",
    "OH_ArkUI_UIInputEvent_GetEventTime",
    "OH_ArkUI_UIInputEvent_GetLatestStatus",
    "OH_ArkUI_UIInputEvent_GetModifierKeyStates",
    "OH_ArkUI_UIInputEvent_GetPressedKeys",
    "OH_ArkUI_UIInputEvent_GetSourceType",
    "OH_ArkUI_UIInputEvent_GetTargetDisplayId",
    "OH_ArkUI_UIInputEvent_GetToolType",
    "OH_ArkUI_UIInputEvent_GetType",
    "OH_ArkUI_UnmarshallStyledStringDescriptor",
    "OH_ArkUI_UnregisterDrawCallbackOnNodeHandle",
    "OH_ArkUI_UnregisterLayoutCallbackOnNodeHandle",
    "OH_ArkUI_UnregisterSystemColorModeChangeEvent",
    "OH_ArkUI_UnregisterSystemFontStyleChangeEvent",
    "OH_ArkUI_UrlStyle_Create",
    "OH_ArkUI_UrlStyle_Destroy",
    "OH_ArkUI_UrlStyle_GetUrl",
    "OH_ArkUI_UrlStyle_SetUrl",
    "OH_ArkUI_UserDataSpan_Create",
    "OH_ArkUI_UserDataSpan_Destroy",
    "OH_ArkUI_UserDataSpan_GetUserData",
    "OH_ArkUI_UserDataSpan_SetUserData",
    "OH_ArkUI_VisibleAreaEventOptions_Create",
    "OH_ArkUI_VisibleAreaEventOptions_Dispose",
    "OH_ArkUI_VisibleAreaEventOptions_GetExpectedUpdateInterval",
    "OH_ArkUI_VisibleAreaEventOptions_GetMeasureFromViewport",
    "OH_ArkUI_VisibleAreaEventOptions_GetRatios",
    "OH_ArkUI_VisibleAreaEventOptions_SetExpectedUpdateInterval",
    "OH_ArkUI_VisibleAreaEventOptions_SetMeasureFromViewport",
    "OH_ArkUI_VisibleAreaEventOptions_SetRatios",
    "OH_ArkUI_WaterFlowSectionOption_Create",
    "OH_ArkUI_WaterFlowSectionOption_Dispose",
    "OH_ArkUI_WaterFlowSectionOption_GetColumnGap",
    "OH_ArkUI_WaterFlowSectionOption_GetCrossCount",
    "OH_ArkUI_WaterFlowSectionOption_GetItemCount",
    "OH_ArkUI_WaterFlowSectionOption_GetMargin",
    "OH_ArkUI_WaterFlowSectionOption_GetRowGap",
    "OH_ArkUI_WaterFlowSectionOption_GetSize",
    "OH_ArkUI_WaterFlowSectionOption_RegisterGetItemMainSizeCallbackByIndex",
    "OH_ArkUI_WaterFlowSectionOption_RegisterGetItemMainSizeCallbackByIndexWithUserData",
    "OH_ArkUI_WaterFlowSectionOption_SetColumnGap",
    "OH_ArkUI_WaterFlowSectionOption_SetCrossCount",
    "OH_ArkUI_WaterFlowSectionOption_SetItemCount",
    "OH_ArkUI_WaterFlowSectionOption_SetMargin",
    "OH_ArkUI_WaterFlowSectionOption_SetRowGap",
    "OH_ArkUI_WaterFlowSectionOption_SetSize",
    "OH_ArkUI_XComponentSurfaceConfig_Create",
    "OH_ArkUI_XComponentSurfaceConfig_Dispose",
    "OH_ArkUI_XComponentSurfaceConfig_SetIsOpaque",
    "OH_ArkUI_XComponent_Finalize",
    "OH_ArkUI_XComponent_GetNativeWindow",
    "OH_ArkUI_XComponent_Initialize",
    "OH_ArkUI_XComponent_IsInitialized",
    "OH_ArkUI_XComponent_RegisterOnFrameCallback",
    "OH_ArkUI_XComponent_SetAutoInitialize",
    "OH_ArkUI_XComponent_SetExpectedFrameRateRange",
    "OH_ArkUI_XComponent_SetNeedSoftKeyboard",
    "OH_ArkUI_XComponent_StartImageAnalyzer",
    "OH_ArkUI_XComponent_StopImageAnalyzer",
    "OH_ArkUI_XComponent_UnregisterOnFrameCallback",
};

static int hoa_fwd_resolved = 0;

__attribute__((visibility("hidden"))) void *hoa_fwd_resolve_slow(void *slot)
{
    /* slot points at hoa_fwd_slots[idx]; the symbol name sits at the same
     * index in hoa_fwd_names, so the caller passes the index in x18... instead
     * we look the name up from the slot address. */
    ptrdiff_t idx = (void **)slot - hoa_fwd_slots;
    if (idx < 0 || idx >= HOA_FWD_COUNT) return NULL;
    void *sym = dlsym(RTLD_DEFAULT, hoa_fwd_names[idx]);
    if (!sym) {
        void *lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_NOLOAD);
        if (lib) sym = dlsym(lib, hoa_fwd_names[idx]);
        if (!lib) {
            lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_LOCAL);
            if (lib) sym = dlsym(lib, hoa_fwd_names[idx]);
        }
    }
    if (sym) {
        /* Never resolve back into this library. */
        Dl_info info;
        if (dladdr(sym, &info) && info.dli_fbase) {
            Dl_info self;
            if (dladdr((void *)hoa_fwd_resolve_slow, &self) && self.dli_fbase == info.dli_fbase) {
                sym = NULL;
            }
        }
    }
    __atomic_store_n(&hoa_fwd_slots[idx], sym, __ATOMIC_RELEASE);
    return sym;
}

/* Eager resolution from a constructor: one dlopen + N dlsym calls, so a .so
 * load pays the cost once instead of on the first call of each API. */
__attribute__((constructor)) static void hoa_fwd_init(void)
{
    void *lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_NOLOAD);
    int have_lib = (lib != NULL);
    if (!lib) lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_LOCAL);
    for (int i = 0; i < HOA_FWD_COUNT; i++) {
        void *sym = NULL;
        if (lib) sym = dlsym(lib, hoa_fwd_names[i]);
        if (!sym) sym = dlsym(RTLD_DEFAULT, hoa_fwd_names[i]);
        if (sym) {
            Dl_info info;
            if (dladdr(sym, &info) && info.dli_fbase) {
                Dl_info self;
                if (dladdr((void *)hoa_fwd_resolve_slow, &self) &&
                    self.dli_fbase == info.dli_fbase) {
                    sym = NULL;
                }
            }
        }
        __atomic_store_n(&hoa_fwd_slots[i], sym, __ATOMIC_RELEASE);
    }
    __atomic_store_n(&hoa_fwd_resolved, 1, __ATOMIC_RELEASE);
    (void)have_lib;
}

/* One trampoline per forwarded symbol. AArch64 tail call: x16/x17 are scratch,
 * everything else (x0-x7 args, v0-v7 float args, x8 indirect result) survives
 * the branch. The slow path resolves the slot once and then tail-calls it. */
#define HOA_TRAMP(idx, name) \
    __asm__( \
        ".text\n" \
        ".globl " #name "\n" \
        ".hidden hoa_fwd_slots\n" \
        ".type " #name ", %function\n" \
        ".p2align 2\n" \
        #name ":\n" \
        "  adrp x16, hoa_fwd_slots+" #idx "*8\n" \
        "  add  x16, x16, :lo12:hoa_fwd_slots+" #idx "*8\n" \
        "  ldr  x17, [x16]\n" \
        "  cbz  x17, .Lhoa_miss_" #name "\n" \
        "  br   x17\n" \
        ".Lhoa_miss_" #name ":\n" \
        /* Save every argument register (x0-x8, v0-v7) so a lazily resolved \
         * call still receives its original arguments. */ \
        "  stp  x29, x30, [sp, #-16]!\n" \
        "  mov  x29, sp\n" \
        "  stp  x8, x0, [sp, #-16]!\n" \
        "  stp  x1, x2, [sp, #-16]!\n" \
        "  stp  x3, x4, [sp, #-16]!\n" \
        "  stp  x5, x6, [sp, #-16]!\n" \
        "  stp  x7, xzr, [sp, #-16]!\n" \
        "  sub  sp, sp, #128\n" \
        "  stp  q0, q1, [sp]\n" \
        "  stp  q2, q3, [sp, #32]\n" \
        "  stp  q4, q5, [sp, #64]\n" \
        "  stp  q6, q7, [sp, #96]\n" \
        "  mov  x0, x16\n" \
        "  bl   hoa_fwd_resolve_slow\n" \
        "  mov  x16, x0\n" \
        "  ldp  q0, q1, [sp]\n" \
        "  ldp  q2, q3, [sp, #32]\n" \
        "  ldp  q4, q5, [sp, #64]\n" \
        "  ldp  q6, q7, [sp, #96]\n" \
        "  add  sp, sp, #128\n" \
        "  ldp  x7, xzr, [sp], #16\n" \
        "  ldp  x5, x6, [sp], #16\n" \
        "  ldp  x3, x4, [sp], #16\n" \
        "  ldp  x1, x2, [sp], #16\n" \
        "  ldp  x8, x0, [sp], #16\n" \
        "  ldp  x29, x30, [sp], #16\n" \
        "  cbz  x16, .Lhoa_zero_" #name "\n" \
        "  br   x16\n" \
        ".Lhoa_zero_" #name ":\n" \
        "  mov  x0, #0\n" \
        "  fmov d0, xzr\n" \
        "  ret\n" \
    );

HOA_TRAMP(0, OH_ArkUI_AccessibilityElementInfoSetAccessibilityDescription)
HOA_TRAMP(1, OH_ArkUI_AccessibilityElementInfoSetAccessibilityFocused)
HOA_TRAMP(2, OH_ArkUI_AccessibilityElementInfoSetAccessibilityGroup)
HOA_TRAMP(3, OH_ArkUI_AccessibilityElementInfoSetAccessibilityLevel)
HOA_TRAMP(4, OH_ArkUI_AccessibilityElementInfoSetAccessibilityOffset)
HOA_TRAMP(5, OH_ArkUI_AccessibilityElementInfoSetAccessibilityOpacity)
HOA_TRAMP(6, OH_ArkUI_AccessibilityElementInfoSetAccessibilityText)
HOA_TRAMP(7, OH_ArkUI_AccessibilityElementInfoSetBackgroundColor)
HOA_TRAMP(8, OH_ArkUI_AccessibilityElementInfoSetBackgroundImage)
HOA_TRAMP(9, OH_ArkUI_AccessibilityElementInfoSetBlur)
HOA_TRAMP(10, OH_ArkUI_AccessibilityElementInfoSetCheckable)
HOA_TRAMP(11, OH_ArkUI_AccessibilityElementInfoSetChecked)
HOA_TRAMP(12, OH_ArkUI_AccessibilityElementInfoSetChildNodeIds)
HOA_TRAMP(13, OH_ArkUI_AccessibilityElementInfoSetClickable)
HOA_TRAMP(14, OH_ArkUI_AccessibilityElementInfoSetComponentIdentifier)
HOA_TRAMP(15, OH_ArkUI_AccessibilityElementInfoSetComponentType)
HOA_TRAMP(16, OH_ArkUI_AccessibilityElementInfoSetContents)
HOA_TRAMP(17, OH_ArkUI_AccessibilityElementInfoSetCurrentItemIndex)
HOA_TRAMP(18, OH_ArkUI_AccessibilityElementInfoSetEditable)
HOA_TRAMP(19, OH_ArkUI_AccessibilityElementInfoSetElementId)
HOA_TRAMP(20, OH_ArkUI_AccessibilityElementInfoSetEnabled)
HOA_TRAMP(21, OH_ArkUI_AccessibilityElementInfoSetEndItemIndex)
HOA_TRAMP(22, OH_ArkUI_AccessibilityElementInfoSetFocusable)
HOA_TRAMP(23, OH_ArkUI_AccessibilityElementInfoSetFocused)
HOA_TRAMP(24, OH_ArkUI_AccessibilityElementInfoSetGridInfo)
HOA_TRAMP(25, OH_ArkUI_AccessibilityElementInfoSetGridItemInfo)
HOA_TRAMP(26, OH_ArkUI_AccessibilityElementInfoSetHintText)
HOA_TRAMP(27, OH_ArkUI_AccessibilityElementInfoSetHitTestBehavior)
HOA_TRAMP(28, OH_ArkUI_AccessibilityElementInfoSetIsHint)
HOA_TRAMP(29, OH_ArkUI_AccessibilityElementInfoSetIsPassword)
HOA_TRAMP(30, OH_ArkUI_AccessibilityElementInfoSetItemCount)
HOA_TRAMP(31, OH_ArkUI_AccessibilityElementInfoSetLongClickable)
HOA_TRAMP(32, OH_ArkUI_AccessibilityElementInfoSetOperationActions)
HOA_TRAMP(33, OH_ArkUI_AccessibilityElementInfoSetParentId)
HOA_TRAMP(34, OH_ArkUI_AccessibilityElementInfoSetRangeInfo)
HOA_TRAMP(35, OH_ArkUI_AccessibilityElementInfoSetScreenRect)
HOA_TRAMP(36, OH_ArkUI_AccessibilityElementInfoSetScrollable)
HOA_TRAMP(37, OH_ArkUI_AccessibilityElementInfoSetSelected)
HOA_TRAMP(38, OH_ArkUI_AccessibilityElementInfoSetSelectedTextEnd)
HOA_TRAMP(39, OH_ArkUI_AccessibilityElementInfoSetSelectedTextStart)
HOA_TRAMP(40, OH_ArkUI_AccessibilityElementInfoSetStartItemIndex)
HOA_TRAMP(41, OH_ArkUI_AccessibilityElementInfoSetVisible)
HOA_TRAMP(42, OH_ArkUI_AccessibilityElementInfoSetZIndex)
HOA_TRAMP(43, OH_ArkUI_AccessibilityEventSetElementInfo)
HOA_TRAMP(44, OH_ArkUI_AccessibilityEventSetEventType)
HOA_TRAMP(45, OH_ArkUI_AccessibilityEventSetRequestFocusId)
HOA_TRAMP(46, OH_ArkUI_AccessibilityEventSetTextAnnouncedForAccessibility)
HOA_TRAMP(47, OH_ArkUI_AccessibilityProviderRegisterCallback)
HOA_TRAMP(48, OH_ArkUI_AccessibilityProviderRegisterCallbackWithInstance)
HOA_TRAMP(49, OH_ArkUI_AccessibilityProvider_Create)
HOA_TRAMP(50, OH_ArkUI_AccessibilityProvider_Dispose)
HOA_TRAMP(51, OH_ArkUI_AccessibilityState_Create)
HOA_TRAMP(52, OH_ArkUI_AccessibilityState_Dispose)
HOA_TRAMP(53, OH_ArkUI_AccessibilityState_GetCheckedState)
HOA_TRAMP(54, OH_ArkUI_AccessibilityState_IsDisabled)
HOA_TRAMP(55, OH_ArkUI_AccessibilityState_IsSelected)
HOA_TRAMP(56, OH_ArkUI_AccessibilityState_SetCheckedState)
HOA_TRAMP(57, OH_ArkUI_AccessibilityState_SetDisabled)
HOA_TRAMP(58, OH_ArkUI_AccessibilityState_SetSelected)
HOA_TRAMP(59, OH_ArkUI_AccessibilityValue_Create)
HOA_TRAMP(60, OH_ArkUI_AccessibilityValue_Dispose)
HOA_TRAMP(61, OH_ArkUI_AccessibilityValue_GetCurrent)
HOA_TRAMP(62, OH_ArkUI_AccessibilityValue_GetMax)
HOA_TRAMP(63, OH_ArkUI_AccessibilityValue_GetMin)
HOA_TRAMP(64, OH_ArkUI_AccessibilityValue_GetRangeCurrent)
HOA_TRAMP(65, OH_ArkUI_AccessibilityValue_GetRangeMax)
HOA_TRAMP(66, OH_ArkUI_AccessibilityValue_GetRangeMin)
HOA_TRAMP(67, OH_ArkUI_AccessibilityValue_GetText)
HOA_TRAMP(68, OH_ArkUI_AccessibilityValue_SetCurrent)
HOA_TRAMP(69, OH_ArkUI_AccessibilityValue_SetMax)
HOA_TRAMP(70, OH_ArkUI_AccessibilityValue_SetMin)
HOA_TRAMP(71, OH_ArkUI_AccessibilityValue_SetRangeCurrent)
HOA_TRAMP(72, OH_ArkUI_AccessibilityValue_SetRangeMax)
HOA_TRAMP(73, OH_ArkUI_AccessibilityValue_SetRangeMin)
HOA_TRAMP(74, OH_ArkUI_AccessibilityValue_SetText)
HOA_TRAMP(75, OH_ArkUI_ActiveChildrenInfo_Destroy)
HOA_TRAMP(76, OH_ArkUI_ActiveChildrenInfo_GetCount)
HOA_TRAMP(77, OH_ArkUI_ActiveChildrenInfo_GetNodeByIndex)
HOA_TRAMP(78, OH_ArkUI_AddAndGetAccessibilityElementInfo)
HOA_TRAMP(79, OH_ArkUI_AddSupportedUIStates)
HOA_TRAMP(80, OH_ArkUI_AlignmentRuleOption_Create)
HOA_TRAMP(81, OH_ArkUI_AlignmentRuleOption_Dispose)
HOA_TRAMP(82, OH_ArkUI_AlignmentRuleOption_GetBiasHorizontal)
HOA_TRAMP(83, OH_ArkUI_AlignmentRuleOption_GetBiasVertical)
HOA_TRAMP(84, OH_ArkUI_AlignmentRuleOption_GetBottomAlignment)
HOA_TRAMP(85, OH_ArkUI_AlignmentRuleOption_GetBottomId)
HOA_TRAMP(86, OH_ArkUI_AlignmentRuleOption_GetCenterAlignmentHorizontal)
HOA_TRAMP(87, OH_ArkUI_AlignmentRuleOption_GetCenterAlignmentVertical)
HOA_TRAMP(88, OH_ArkUI_AlignmentRuleOption_GetCenterIdHorizontal)
HOA_TRAMP(89, OH_ArkUI_AlignmentRuleOption_GetCenterIdVertical)
HOA_TRAMP(90, OH_ArkUI_AlignmentRuleOption_GetEndAlignment)
HOA_TRAMP(91, OH_ArkUI_AlignmentRuleOption_GetEndId)
HOA_TRAMP(92, OH_ArkUI_AlignmentRuleOption_GetStartAlignment)
HOA_TRAMP(93, OH_ArkUI_AlignmentRuleOption_GetStartId)
HOA_TRAMP(94, OH_ArkUI_AlignmentRuleOption_GetTopAlignment)
HOA_TRAMP(95, OH_ArkUI_AlignmentRuleOption_GetTopId)
HOA_TRAMP(96, OH_ArkUI_AlignmentRuleOption_SetBiasHorizontal)
HOA_TRAMP(97, OH_ArkUI_AlignmentRuleOption_SetBiasVertical)
HOA_TRAMP(98, OH_ArkUI_AlignmentRuleOption_SetBottom)
HOA_TRAMP(99, OH_ArkUI_AlignmentRuleOption_SetCenterHorizontal)
HOA_TRAMP(100, OH_ArkUI_AlignmentRuleOption_SetCenterVertical)
HOA_TRAMP(101, OH_ArkUI_AlignmentRuleOption_SetEnd)
HOA_TRAMP(102, OH_ArkUI_AlignmentRuleOption_SetStart)
HOA_TRAMP(103, OH_ArkUI_AlignmentRuleOption_SetTop)
HOA_TRAMP(104, OH_ArkUI_AnimateOption_Create)
HOA_TRAMP(105, OH_ArkUI_AnimateOption_Dispose)
HOA_TRAMP(106, OH_ArkUI_AnimateOption_GetCurve)
HOA_TRAMP(107, OH_ArkUI_AnimateOption_GetDelay)
HOA_TRAMP(108, OH_ArkUI_AnimateOption_GetDuration)
HOA_TRAMP(109, OH_ArkUI_AnimateOption_GetExpectedFrameRateRange)
HOA_TRAMP(110, OH_ArkUI_AnimateOption_GetICurve)
HOA_TRAMP(111, OH_ArkUI_AnimateOption_GetIterations)
HOA_TRAMP(112, OH_ArkUI_AnimateOption_GetPlayMode)
HOA_TRAMP(113, OH_ArkUI_AnimateOption_GetTempo)
HOA_TRAMP(114, OH_ArkUI_AnimateOption_SetCurve)
HOA_TRAMP(115, OH_ArkUI_AnimateOption_SetDelay)
HOA_TRAMP(116, OH_ArkUI_AnimateOption_SetDuration)
HOA_TRAMP(117, OH_ArkUI_AnimateOption_SetExpectedFrameRateRange)
HOA_TRAMP(118, OH_ArkUI_AnimateOption_SetICurve)
HOA_TRAMP(119, OH_ArkUI_AnimateOption_SetIterations)
HOA_TRAMP(120, OH_ArkUI_AnimateOption_SetPlayMode)
HOA_TRAMP(121, OH_ArkUI_AnimateOption_SetTempo)
HOA_TRAMP(122, OH_ArkUI_AnimatorEvent_GetUserData)
HOA_TRAMP(123, OH_ArkUI_AnimatorOnFrameEvent_GetUserData)
HOA_TRAMP(124, OH_ArkUI_AnimatorOnFrameEvent_GetValue)
HOA_TRAMP(125, OH_ArkUI_AnimatorOption_Create)
HOA_TRAMP(126, OH_ArkUI_AnimatorOption_Dispose)
HOA_TRAMP(127, OH_ArkUI_AnimatorOption_GetBegin)
HOA_TRAMP(128, OH_ArkUI_AnimatorOption_GetCurve)
HOA_TRAMP(129, OH_ArkUI_AnimatorOption_GetDelay)
HOA_TRAMP(130, OH_ArkUI_AnimatorOption_GetDirection)
HOA_TRAMP(131, OH_ArkUI_AnimatorOption_GetDuration)
HOA_TRAMP(132, OH_ArkUI_AnimatorOption_GetEnd)
HOA_TRAMP(133, OH_ArkUI_AnimatorOption_GetExpectedFrameRateRange)
HOA_TRAMP(134, OH_ArkUI_AnimatorOption_GetFill)
HOA_TRAMP(135, OH_ArkUI_AnimatorOption_GetIterations)
HOA_TRAMP(136, OH_ArkUI_AnimatorOption_GetKeyframeCurve)
HOA_TRAMP(137, OH_ArkUI_AnimatorOption_GetKeyframeTime)
HOA_TRAMP(138, OH_ArkUI_AnimatorOption_GetKeyframeValue)
HOA_TRAMP(139, OH_ArkUI_AnimatorOption_RegisterOnCancelCallback)
HOA_TRAMP(140, OH_ArkUI_AnimatorOption_RegisterOnFinishCallback)
HOA_TRAMP(141, OH_ArkUI_AnimatorOption_RegisterOnFrameCallback)
HOA_TRAMP(142, OH_ArkUI_AnimatorOption_RegisterOnRepeatCallback)
HOA_TRAMP(143, OH_ArkUI_AnimatorOption_SetBegin)
HOA_TRAMP(144, OH_ArkUI_AnimatorOption_SetCurve)
HOA_TRAMP(145, OH_ArkUI_AnimatorOption_SetDelay)
HOA_TRAMP(146, OH_ArkUI_AnimatorOption_SetDirection)
HOA_TRAMP(147, OH_ArkUI_AnimatorOption_SetDuration)
HOA_TRAMP(148, OH_ArkUI_AnimatorOption_SetEnd)
HOA_TRAMP(149, OH_ArkUI_AnimatorOption_SetExpectedFrameRateRange)
HOA_TRAMP(150, OH_ArkUI_AnimatorOption_SetFill)
HOA_TRAMP(151, OH_ArkUI_AnimatorOption_SetIterations)
HOA_TRAMP(152, OH_ArkUI_AnimatorOption_SetKeyframe)
HOA_TRAMP(153, OH_ArkUI_AnimatorOption_SetKeyframeCurve)
HOA_TRAMP(154, OH_ArkUI_Animator_Cancel)
HOA_TRAMP(155, OH_ArkUI_Animator_Finish)
HOA_TRAMP(156, OH_ArkUI_Animator_Pause)
HOA_TRAMP(157, OH_ArkUI_Animator_Play)
HOA_TRAMP(158, OH_ArkUI_Animator_ResetAnimatorOption)
HOA_TRAMP(159, OH_ArkUI_Animator_Reverse)
HOA_TRAMP(160, OH_ArkUI_AxisEvent_GetAxisAction)
HOA_TRAMP(161, OH_ArkUI_AxisEvent_GetHorizontalAxisValue)
HOA_TRAMP(162, OH_ArkUI_AxisEvent_GetPinchAxisScaleValue)
HOA_TRAMP(163, OH_ArkUI_AxisEvent_GetScrollStep)
HOA_TRAMP(164, OH_ArkUI_AxisEvent_GetVerticalAxisValue)
HOA_TRAMP(165, OH_ArkUI_AxisEvent_HasAxis)
HOA_TRAMP(166, OH_ArkUI_AxisEvent_SetPropagation)
HOA_TRAMP(167, OH_ArkUI_BackgroundColorStyle_Create)
HOA_TRAMP(168, OH_ArkUI_BackgroundColorStyle_Destroy)
HOA_TRAMP(169, OH_ArkUI_BackgroundColorStyle_GetColor)
HOA_TRAMP(170, OH_ArkUI_BackgroundColorStyle_GetRadius)
HOA_TRAMP(171, OH_ArkUI_BackgroundColorStyle_SetColor)
HOA_TRAMP(172, OH_ArkUI_BackgroundColorStyle_SetRadius)
HOA_TRAMP(173, OH_ArkUI_BarrierOption_Create)
HOA_TRAMP(174, OH_ArkUI_BarrierOption_Dispose)
HOA_TRAMP(175, OH_ArkUI_BarrierOption_GetDirection)
HOA_TRAMP(176, OH_ArkUI_BarrierOption_GetId)
HOA_TRAMP(177, OH_ArkUI_BarrierOption_GetReferencedId)
HOA_TRAMP(178, OH_ArkUI_BarrierOption_GetReferencedIdSize)
HOA_TRAMP(179, OH_ArkUI_BarrierOption_SetDirection)
HOA_TRAMP(180, OH_ArkUI_BarrierOption_SetId)
HOA_TRAMP(181, OH_ArkUI_BarrierOption_SetReferencedId)
HOA_TRAMP(182, OH_ArkUI_BaselineOffsetStyle_Create)
HOA_TRAMP(183, OH_ArkUI_BaselineOffsetStyle_Destroy)
HOA_TRAMP(184, OH_ArkUI_BaselineOffsetStyle_GetBaselineOffset)
HOA_TRAMP(185, OH_ArkUI_BaselineOffsetStyle_SetBaselineOffset)
HOA_TRAMP(186, OH_ArkUI_ClonedEvent_SetActionType)
HOA_TRAMP(187, OH_ArkUI_ClonedEvent_SetChangedFingerId)
HOA_TRAMP(188, OH_ArkUI_ClonedEvent_SetChangedGlobalDisplayPosition)
HOA_TRAMP(189, OH_ArkUI_ClonedEvent_SetChangedInteractionHand)
HOA_TRAMP(190, OH_ArkUI_ClonedEvent_SetChangedScreenPosition)
HOA_TRAMP(191, OH_ArkUI_ClonedEvent_SetChangedTouchArea)
HOA_TRAMP(192, OH_ArkUI_ClonedEvent_SetChangedWindowPosition)
HOA_TRAMP(193, OH_ArkUI_ClonedEvent_SetDeviceId)
HOA_TRAMP(194, OH_ArkUI_ClonedEvent_SetEventTime)
HOA_TRAMP(195, OH_ArkUI_ClonedEvent_SetFingerIdByIndex)
HOA_TRAMP(196, OH_ArkUI_ClonedEvent_SetGlobalDisplayPositionByIndex)
HOA_TRAMP(197, OH_ArkUI_ClonedEvent_SetHandleId)
HOA_TRAMP(198, OH_ArkUI_ClonedEvent_SetHorizontalAxisScaleValue)
HOA_TRAMP(199, OH_ArkUI_ClonedEvent_SetInteractionHandByIndex)
HOA_TRAMP(200, OH_ArkUI_ClonedEvent_SetMouseButton)
HOA_TRAMP(201, OH_ArkUI_ClonedEvent_SetPinchAxisScaleValue)
HOA_TRAMP(202, OH_ArkUI_ClonedEvent_SetPressedButtons)
HOA_TRAMP(203, OH_ArkUI_ClonedEvent_SetPressedKeys)
HOA_TRAMP(204, OH_ArkUI_ClonedEvent_SetPressedTimeByIndex)
HOA_TRAMP(205, OH_ArkUI_ClonedEvent_SetPressure)
HOA_TRAMP(206, OH_ArkUI_ClonedEvent_SetPressureByIndex)
HOA_TRAMP(207, OH_ArkUI_ClonedEvent_SetRawDeltaX)
HOA_TRAMP(208, OH_ArkUI_ClonedEvent_SetRawDeltaY)
HOA_TRAMP(209, OH_ArkUI_ClonedEvent_SetRollAngle)
HOA_TRAMP(210, OH_ArkUI_ClonedEvent_SetScreenPositionByIndex)
HOA_TRAMP(211, OH_ArkUI_ClonedEvent_SetScrollStep)
HOA_TRAMP(212, OH_ArkUI_ClonedEvent_SetSourceType)
HOA_TRAMP(213, OH_ArkUI_ClonedEvent_SetTargetDisplayId)
HOA_TRAMP(214, OH_ArkUI_ClonedEvent_SetTiltAngle)
HOA_TRAMP(215, OH_ArkUI_ClonedEvent_SetToolType)
HOA_TRAMP(216, OH_ArkUI_ClonedEvent_SetTouchAreaByIndex)
HOA_TRAMP(217, OH_ArkUI_ClonedEvent_SetVerticalAxisScaleValue)
HOA_TRAMP(218, OH_ArkUI_ClonedEvent_SetWindowPositionByIndex)
HOA_TRAMP(219, OH_ArkUI_CoastingAxisEvent_GetDeltaX)
HOA_TRAMP(220, OH_ArkUI_CoastingAxisEvent_GetDeltaY)
HOA_TRAMP(221, OH_ArkUI_CoastingAxisEvent_GetEventTime)
HOA_TRAMP(222, OH_ArkUI_CoastingAxisEvent_GetPhase)
HOA_TRAMP(223, OH_ArkUI_CoastingAxisEvent_SetPropagation)
HOA_TRAMP(224, OH_ArkUI_ContentTransitionEffect_Create)
HOA_TRAMP(225, OH_ArkUI_ConvertToHtml)
HOA_TRAMP(226, OH_ArkUI_CreateAccessibilityElementInfo)
HOA_TRAMP(227, OH_ArkUI_CreateAccessibilityEventInfo)
HOA_TRAMP(228, OH_ArkUI_CreateAsymmetricTransitionEffect)
HOA_TRAMP(229, OH_ArkUI_CreateFromNapiDrawable)
HOA_TRAMP(230, OH_ArkUI_CreateMovementTransitionEffect)
HOA_TRAMP(231, OH_ArkUI_CreateOpacityTransitionEffect)
HOA_TRAMP(232, OH_ArkUI_CreateRotationTransitionEffect)
HOA_TRAMP(233, OH_ArkUI_CreateScaleTransitionEffect)
HOA_TRAMP(234, OH_ArkUI_CreateSnapshotOptions)
HOA_TRAMP(235, OH_ArkUI_CreateTranslationTransitionEffect)
HOA_TRAMP(236, OH_ArkUI_CrossLanguageOption_Create)
HOA_TRAMP(237, OH_ArkUI_CrossLanguageOption_Destroy)
HOA_TRAMP(238, OH_ArkUI_CrossLanguageOption_GetAttributeSettingStatus)
HOA_TRAMP(239, OH_ArkUI_CrossLanguageOption_GetTreeOperatingStatus)
HOA_TRAMP(240, OH_ArkUI_CrossLanguageOption_SetAttributeSettingStatus)
HOA_TRAMP(241, OH_ArkUI_CrossLanguageOption_SetTreeOperatingStatus)
HOA_TRAMP(242, OH_ArkUI_Curve_CreateCubicBezierCurve)
HOA_TRAMP(243, OH_ArkUI_Curve_CreateCurveByType)
HOA_TRAMP(244, OH_ArkUI_Curve_CreateCustomCurve)
HOA_TRAMP(245, OH_ArkUI_Curve_CreateInterpolatingSpring)
HOA_TRAMP(246, OH_ArkUI_Curve_CreateResponsiveSpringMotion)
HOA_TRAMP(247, OH_ArkUI_Curve_CreateSpringCurve)
HOA_TRAMP(248, OH_ArkUI_Curve_CreateSpringMotion)
HOA_TRAMP(249, OH_ArkUI_Curve_CreateStepsCurve)
HOA_TRAMP(250, OH_ArkUI_Curve_DisposeCurve)
HOA_TRAMP(251, OH_ArkUI_CustomDialog_CloseDialog)
HOA_TRAMP(252, OH_ArkUI_CustomDialog_CreateOptions)
HOA_TRAMP(253, OH_ArkUI_CustomDialog_DisposeOptions)
HOA_TRAMP(254, OH_ArkUI_CustomDialog_GetState)
HOA_TRAMP(255, OH_ArkUI_CustomDialog_OpenDialog)
HOA_TRAMP(256, OH_ArkUI_CustomDialog_RegisterOnDidAppearCallback)
HOA_TRAMP(257, OH_ArkUI_CustomDialog_RegisterOnDidDisappearCallback)
HOA_TRAMP(258, OH_ArkUI_CustomDialog_RegisterOnWillAppearCallback)
HOA_TRAMP(259, OH_ArkUI_CustomDialog_RegisterOnWillDisappearCallback)
HOA_TRAMP(260, OH_ArkUI_CustomDialog_RegisterOnWillDismissCallback)
HOA_TRAMP(261, OH_ArkUI_CustomDialog_SetAlignment)
HOA_TRAMP(262, OH_ArkUI_CustomDialog_SetAutoCancel)
HOA_TRAMP(263, OH_ArkUI_CustomDialog_SetBackgroundBlurStyle)
HOA_TRAMP(264, OH_ArkUI_CustomDialog_SetBackgroundBlurStyleOptions)
HOA_TRAMP(265, OH_ArkUI_CustomDialog_SetBackgroundColor)
HOA_TRAMP(266, OH_ArkUI_CustomDialog_SetBackgroundEffect)
HOA_TRAMP(267, OH_ArkUI_CustomDialog_SetBorderColor)
HOA_TRAMP(268, OH_ArkUI_CustomDialog_SetBorderStyle)
HOA_TRAMP(269, OH_ArkUI_CustomDialog_SetBorderWidth)
HOA_TRAMP(270, OH_ArkUI_CustomDialog_SetCornerRadius)
HOA_TRAMP(271, OH_ArkUI_CustomDialog_SetCustomShadow)
HOA_TRAMP(272, OH_ArkUI_CustomDialog_SetDisplayModeInSubWindow)
HOA_TRAMP(273, OH_ArkUI_CustomDialog_SetHeight)
HOA_TRAMP(274, OH_ArkUI_CustomDialog_SetHoverModeArea)
HOA_TRAMP(275, OH_ArkUI_CustomDialog_SetHoverModeEnabled)
HOA_TRAMP(276, OH_ArkUI_CustomDialog_SetImmersiveMode)
HOA_TRAMP(277, OH_ArkUI_CustomDialog_SetKeyboardAvoidMode)
HOA_TRAMP(278, OH_ArkUI_CustomDialog_SetLevelMode)
HOA_TRAMP(279, OH_ArkUI_CustomDialog_SetLevelUniqueId)
HOA_TRAMP(280, OH_ArkUI_CustomDialog_SetMask)
HOA_TRAMP(281, OH_ArkUI_CustomDialog_SetModalMode)
HOA_TRAMP(282, OH_ArkUI_CustomDialog_SetShadow)
HOA_TRAMP(283, OH_ArkUI_CustomDialog_SetSubwindowMode)
HOA_TRAMP(284, OH_ArkUI_CustomDialog_SetWidth)
HOA_TRAMP(285, OH_ArkUI_CustomDialog_UpdateDialog)
HOA_TRAMP(286, OH_ArkUI_CustomProperty_Destroy)
HOA_TRAMP(287, OH_ArkUI_CustomProperty_GetStringValue)
HOA_TRAMP(288, OH_ArkUI_CustomSpanDrawInfo_Create)
HOA_TRAMP(289, OH_ArkUI_CustomSpanDrawInfo_Dispose)
HOA_TRAMP(290, OH_ArkUI_CustomSpanDrawInfo_GetBaseline)
HOA_TRAMP(291, OH_ArkUI_CustomSpanDrawInfo_GetLineBottom)
HOA_TRAMP(292, OH_ArkUI_CustomSpanDrawInfo_GetLineTop)
HOA_TRAMP(293, OH_ArkUI_CustomSpanDrawInfo_GetXOffset)
HOA_TRAMP(294, OH_ArkUI_CustomSpanMeasureInfo_Create)
HOA_TRAMP(295, OH_ArkUI_CustomSpanMeasureInfo_Dispose)
HOA_TRAMP(296, OH_ArkUI_CustomSpanMeasureInfo_GetFontSize)
HOA_TRAMP(297, OH_ArkUI_CustomSpanMetrics_Create)
HOA_TRAMP(298, OH_ArkUI_CustomSpanMetrics_Dispose)
HOA_TRAMP(299, OH_ArkUI_CustomSpanMetrics_SetHeight)
HOA_TRAMP(300, OH_ArkUI_CustomSpanMetrics_SetWidth)
HOA_TRAMP(301, OH_ArkUI_CustomSpan_Create)
HOA_TRAMP(302, OH_ArkUI_CustomSpan_Destroy)
HOA_TRAMP(303, OH_ArkUI_CustomSpan_RegisterOnDrawCallback)
HOA_TRAMP(304, OH_ArkUI_CustomSpan_RegisterOnMeasureCallback)
HOA_TRAMP(305, OH_ArkUI_DecorationStyleOptions_Create)
HOA_TRAMP(306, OH_ArkUI_DecorationStyleOptions_Destroy)
HOA_TRAMP(307, OH_ArkUI_DecorationStyleOptions_GetColor)
HOA_TRAMP(308, OH_ArkUI_DecorationStyleOptions_GetTextDecorationStyle)
HOA_TRAMP(309, OH_ArkUI_DecorationStyleOptions_GetTextDecorationType)
HOA_TRAMP(310, OH_ArkUI_DecorationStyleOptions_GetThicknessScale)
HOA_TRAMP(311, OH_ArkUI_DecorationStyleOptions_SetColor)
HOA_TRAMP(312, OH_ArkUI_DecorationStyleOptions_SetTextDecorationStyle)
HOA_TRAMP(313, OH_ArkUI_DecorationStyleOptions_SetTextDecorationType)
HOA_TRAMP(314, OH_ArkUI_DecorationStyleOptions_SetThicknessScale)
HOA_TRAMP(315, OH_ArkUI_DecorationStyle_Create)
HOA_TRAMP(316, OH_ArkUI_DecorationStyle_Destroy)
HOA_TRAMP(317, OH_ArkUI_DecorationStyle_GetColor)
HOA_TRAMP(318, OH_ArkUI_DecorationStyle_GetEnableMultiType)
HOA_TRAMP(319, OH_ArkUI_DecorationStyle_GetTextDecorationStyle)
HOA_TRAMP(320, OH_ArkUI_DecorationStyle_GetTextDecorationType)
HOA_TRAMP(321, OH_ArkUI_DecorationStyle_GetThicknessScale)
HOA_TRAMP(322, OH_ArkUI_DecorationStyle_SetColor)
HOA_TRAMP(323, OH_ArkUI_DecorationStyle_SetEnableMultiType)
HOA_TRAMP(324, OH_ArkUI_DecorationStyle_SetTextDecorationStyle)
HOA_TRAMP(325, OH_ArkUI_DecorationStyle_SetTextDecorationType)
HOA_TRAMP(326, OH_ArkUI_DecorationStyle_SetThicknessScale)
HOA_TRAMP(327, OH_ArkUI_DestoryAccessibilityElementInfo)
HOA_TRAMP(328, OH_ArkUI_DestoryAccessibilityEventInfo)
HOA_TRAMP(329, OH_ArkUI_DestroySnapshotOptions)
HOA_TRAMP(330, OH_ArkUI_DialogDismissEvent_GetDismissReason)
HOA_TRAMP(331, OH_ArkUI_DialogDismissEvent_GetUserData)
HOA_TRAMP(332, OH_ArkUI_DialogDismissEvent_SetShouldBlockDismiss)
HOA_TRAMP(333, OH_ArkUI_DigitalCrownEvent_GetAction)
HOA_TRAMP(334, OH_ArkUI_DigitalCrownEvent_GetAngularVelocity)
HOA_TRAMP(335, OH_ArkUI_DigitalCrownEvent_GetDegree)
HOA_TRAMP(336, OH_ArkUI_DigitalCrownEvent_GetEventTime)
HOA_TRAMP(337, OH_ArkUI_DigitalCrownEvent_SetStopPropagation)
HOA_TRAMP(338, OH_ArkUI_DrawContext_GetCanvas)
HOA_TRAMP(339, OH_ArkUI_DrawContext_GetSize)
HOA_TRAMP(340, OH_ArkUI_DrawableDescriptor_CreateAnimationController)
HOA_TRAMP(341, OH_ArkUI_DrawableDescriptor_CreateFromAnimatedPixelMap)
HOA_TRAMP(342, OH_ArkUI_DrawableDescriptor_CreateFromPixelMap)
HOA_TRAMP(343, OH_ArkUI_DrawableDescriptor_Dispose)
HOA_TRAMP(344, OH_ArkUI_DrawableDescriptor_DisposeAnimationController)
HOA_TRAMP(345, OH_ArkUI_DrawableDescriptor_GetAnimatedPixelMapArray)
HOA_TRAMP(346, OH_ArkUI_DrawableDescriptor_GetAnimatedPixelMapArraySize)
HOA_TRAMP(347, OH_ArkUI_DrawableDescriptor_GetAnimationAutoPlay)
HOA_TRAMP(348, OH_ArkUI_DrawableDescriptor_GetAnimationDuration)
HOA_TRAMP(349, OH_ArkUI_DrawableDescriptor_GetAnimationFrameDurations)
HOA_TRAMP(350, OH_ArkUI_DrawableDescriptor_GetAnimationIteration)
HOA_TRAMP(351, OH_ArkUI_DrawableDescriptor_GetAnimationStatus)
HOA_TRAMP(352, OH_ArkUI_DrawableDescriptor_GetAnimationStopMode)
HOA_TRAMP(353, OH_ArkUI_DrawableDescriptor_GetStaticPixelMap)
HOA_TRAMP(354, OH_ArkUI_DrawableDescriptor_PauseAnimation)
HOA_TRAMP(355, OH_ArkUI_DrawableDescriptor_ResumeAnimation)
HOA_TRAMP(356, OH_ArkUI_DrawableDescriptor_SetAnimationAutoPlay)
HOA_TRAMP(357, OH_ArkUI_DrawableDescriptor_SetAnimationDuration)
HOA_TRAMP(358, OH_ArkUI_DrawableDescriptor_SetAnimationFrameDurations)
HOA_TRAMP(359, OH_ArkUI_DrawableDescriptor_SetAnimationIteration)
HOA_TRAMP(360, OH_ArkUI_DrawableDescriptor_SetAnimationStopMode)
HOA_TRAMP(361, OH_ArkUI_DrawableDescriptor_StartAnimation)
HOA_TRAMP(362, OH_ArkUI_DrawableDescriptor_StopAnimation)
HOA_TRAMP(363, OH_ArkUI_EmbeddedComponentOption_Create)
HOA_TRAMP(364, OH_ArkUI_EmbeddedComponentOption_Dispose)
HOA_TRAMP(365, OH_ArkUI_EmbeddedComponentOption_SetOnError)
HOA_TRAMP(366, OH_ArkUI_EmbeddedComponentOption_SetOnTerminated)
HOA_TRAMP(367, OH_ArkUI_EnableEventPassthrough)
HOA_TRAMP(368, OH_ArkUI_FindAccessibilityActionArgumentByKey)
HOA_TRAMP(369, OH_ArkUI_FocusActivate)
HOA_TRAMP(370, OH_ArkUI_FocusAxisEvent_GetAxisValue)
HOA_TRAMP(371, OH_ArkUI_FocusAxisEvent_SetStopPropagation)
HOA_TRAMP(372, OH_ArkUI_FocusClear)
HOA_TRAMP(373, OH_ArkUI_FocusRequest)
HOA_TRAMP(374, OH_ArkUI_FocusSetAutoTransfer)
HOA_TRAMP(375, OH_ArkUI_FocusSetKeyProcessingMode)
HOA_TRAMP(376, OH_ArkUI_FontConfigs_Create)
HOA_TRAMP(377, OH_ArkUI_FontConfigs_Destroy)
HOA_TRAMP(378, OH_ArkUI_FontConfigs_GetFontWeightConfigs)
HOA_TRAMP(379, OH_ArkUI_FontConfigs_SetFontWeightConfigs)
HOA_TRAMP(380, OH_ArkUI_FontWeightConfigs_Create)
HOA_TRAMP(381, OH_ArkUI_FontWeightConfigs_Destroy)
HOA_TRAMP(382, OH_ArkUI_FontWeightConfigs_GetEnableDeviceFontWeightCategory)
HOA_TRAMP(383, OH_ArkUI_FontWeightConfigs_GetEnableVariableFontWeight)
HOA_TRAMP(384, OH_ArkUI_FontWeightConfigs_SetEnableDeviceFontWeightCategory)
HOA_TRAMP(385, OH_ArkUI_FontWeightConfigs_SetEnableVariableFontWeight)
HOA_TRAMP(386, OH_ArkUI_GestureCollectInterceptInfo_GetResponseRecognizers)
HOA_TRAMP(387, OH_ArkUI_GestureCollectInterceptInfo_GetTouchRecognizers)
HOA_TRAMP(388, OH_ArkUI_GestureCollectInterceptInfo_SetGestureCollectIntervention)
HOA_TRAMP(389, OH_ArkUI_GestureEventTargetInfo_IsScrollBegin)
HOA_TRAMP(390, OH_ArkUI_GestureEventTargetInfo_IsScrollEnd)
HOA_TRAMP(391, OH_ArkUI_GestureEvent_GetActionType)
HOA_TRAMP(392, OH_ArkUI_GestureEvent_GetNode)
HOA_TRAMP(393, OH_ArkUI_GestureEvent_GetRawInputEvent)
HOA_TRAMP(394, OH_ArkUI_GestureInterruptInfo_GetGestureEvent)
HOA_TRAMP(395, OH_ArkUI_GestureInterruptInfo_GetRecognizer)
HOA_TRAMP(396, OH_ArkUI_GestureInterruptInfo_GetSystemFlag)
HOA_TRAMP(397, OH_ArkUI_GestureInterruptInfo_GetSystemRecognizerType)
HOA_TRAMP(398, OH_ArkUI_GestureInterruptInfo_GetTouchRecognizers)
HOA_TRAMP(399, OH_ArkUI_GestureInterrupter_GetUserData)
HOA_TRAMP(400, OH_ArkUI_GestureRecognizer_IsHostBelongsTo)
HOA_TRAMP(401, OH_ArkUI_GestureStyle_Create)
HOA_TRAMP(402, OH_ArkUI_GestureStyle_Destroy)
HOA_TRAMP(403, OH_ArkUI_GestureStyle_RegisterOnClickCallback)
HOA_TRAMP(404, OH_ArkUI_GestureStyle_RegisterOnLongPressCallback)
HOA_TRAMP(405, OH_ArkUI_GestureStyle_RegisterOnTouchCallback)
HOA_TRAMP(406, OH_ArkUI_GetContextByNode)
HOA_TRAMP(407, OH_ArkUI_GetContextFromNapiValue)
HOA_TRAMP(408, OH_ArkUI_GetDrawableDescriptorFromNapiValue)
HOA_TRAMP(409, OH_ArkUI_GetDrawableDescriptorFromResourceNapiValue)
HOA_TRAMP(410, OH_ArkUI_GetGestureBindNodeId)
HOA_TRAMP(411, OH_ArkUI_GetGestureBindNodeUniqueId)
HOA_TRAMP(412, OH_ArkUI_GetGestureEventTargetInfo)
HOA_TRAMP(413, OH_ArkUI_GetGestureParam_DirectMask)
HOA_TRAMP(414, OH_ArkUI_GetGestureParam_FingerCount)
HOA_TRAMP(415, OH_ArkUI_GetGestureParam_angle)
HOA_TRAMP(416, OH_ArkUI_GetGestureParam_distance)
HOA_TRAMP(417, OH_ArkUI_GetGestureParam_distanceThreshold)
HOA_TRAMP(418, OH_ArkUI_GetGestureParam_duration)
HOA_TRAMP(419, OH_ArkUI_GetGestureParam_limitFingerCount)
HOA_TRAMP(420, OH_ArkUI_GetGestureParam_repeat)
HOA_TRAMP(421, OH_ArkUI_GetGestureParam_speed)
HOA_TRAMP(422, OH_ArkUI_GetGestureRecognizerEnabled)
HOA_TRAMP(423, OH_ArkUI_GetGestureRecognizerState)
HOA_TRAMP(424, OH_ArkUI_GetGestureTag)
HOA_TRAMP(425, OH_ArkUI_GetNativeAPI)
HOA_TRAMP(426, OH_ArkUI_GetNavDestinationId)
HOA_TRAMP(427, OH_ArkUI_GetNavDestinationIndex)
HOA_TRAMP(428, OH_ArkUI_GetNavDestinationName)
HOA_TRAMP(429, OH_ArkUI_GetNavDestinationNameByIndex)
HOA_TRAMP(430, OH_ArkUI_GetNavDestinationParam)
HOA_TRAMP(431, OH_ArkUI_GetNavDestinationState)
HOA_TRAMP(432, OH_ArkUI_GetNavStackLength)
HOA_TRAMP(433, OH_ArkUI_GetNavigationId)
HOA_TRAMP(434, OH_ArkUI_GetNodeContentFromNapiValue)
HOA_TRAMP(435, OH_ArkUI_GetNodeHandleFromNapiValue)
HOA_TRAMP(436, OH_ArkUI_GetNodeSnapshot)
HOA_TRAMP(437, OH_ArkUI_GetNodeSnapshotSizeLimitation)
HOA_TRAMP(438, OH_ArkUI_GetPanGestureDirectionMask)
HOA_TRAMP(439, OH_ArkUI_GetResponseRecognizersFromInterruptInfo)
HOA_TRAMP(440, OH_ArkUI_GetRouterPageId)
HOA_TRAMP(441, OH_ArkUI_GetRouterPageIndex)
HOA_TRAMP(442, OH_ArkUI_GetRouterPageName)
HOA_TRAMP(443, OH_ArkUI_GetRouterPagePath)
HOA_TRAMP(444, OH_ArkUI_GetRouterPageState)
HOA_TRAMP(445, OH_ArkUI_GridLayoutOptions_Create)
HOA_TRAMP(446, OH_ArkUI_GridLayoutOptions_Dispose)
HOA_TRAMP(447, OH_ArkUI_GridLayoutOptions_GetIrregularIndexes)
HOA_TRAMP(448, OH_ArkUI_GridLayoutOptions_RegisterGetIrregularSizeByIndexCallback)
HOA_TRAMP(449, OH_ArkUI_GridLayoutOptions_RegisterGetRectByIndexCallback)
HOA_TRAMP(450, OH_ArkUI_GridLayoutOptions_SetIrregularIndexes)
HOA_TRAMP(451, OH_ArkUI_GuidelineOption_Create)
HOA_TRAMP(452, OH_ArkUI_GuidelineOption_Dispose)
HOA_TRAMP(453, OH_ArkUI_GuidelineOption_GetDirection)
HOA_TRAMP(454, OH_ArkUI_GuidelineOption_GetId)
HOA_TRAMP(455, OH_ArkUI_GuidelineOption_GetPositionEnd)
HOA_TRAMP(456, OH_ArkUI_GuidelineOption_GetPositionStart)
HOA_TRAMP(457, OH_ArkUI_GuidelineOption_SetDirection)
HOA_TRAMP(458, OH_ArkUI_GuidelineOption_SetId)
HOA_TRAMP(459, OH_ArkUI_GuidelineOption_SetPositionEnd)
HOA_TRAMP(460, OH_ArkUI_GuidelineOption_SetPositionStart)
HOA_TRAMP(461, OH_ArkUI_HostWindowInfo_Destroy)
HOA_TRAMP(462, OH_ArkUI_HostWindowInfo_GetName)
HOA_TRAMP(463, OH_ArkUI_HoverEvent_IsHovered)
HOA_TRAMP(464, OH_ArkUI_ImageAnimatorFrameInfo_CreateFromDrawableDescriptor)
HOA_TRAMP(465, OH_ArkUI_ImageAnimatorFrameInfo_CreateFromString)
HOA_TRAMP(466, OH_ArkUI_ImageAnimatorFrameInfo_Dispose)
HOA_TRAMP(467, OH_ArkUI_ImageAnimatorFrameInfo_GetDuration)
HOA_TRAMP(468, OH_ArkUI_ImageAnimatorFrameInfo_GetHeight)
HOA_TRAMP(469, OH_ArkUI_ImageAnimatorFrameInfo_GetLeft)
HOA_TRAMP(470, OH_ArkUI_ImageAnimatorFrameInfo_GetTop)
HOA_TRAMP(471, OH_ArkUI_ImageAnimatorFrameInfo_GetWidth)
HOA_TRAMP(472, OH_ArkUI_ImageAnimatorFrameInfo_SetDuration)
HOA_TRAMP(473, OH_ArkUI_ImageAnimatorFrameInfo_SetHeight)
HOA_TRAMP(474, OH_ArkUI_ImageAnimatorFrameInfo_SetLeft)
HOA_TRAMP(475, OH_ArkUI_ImageAnimatorFrameInfo_SetTop)
HOA_TRAMP(476, OH_ArkUI_ImageAnimatorFrameInfo_SetWidth)
HOA_TRAMP(477, OH_ArkUI_ImageAttachment_Create)
HOA_TRAMP(478, OH_ArkUI_ImageAttachment_Destroy)
HOA_TRAMP(479, OH_ArkUI_ImageAttachment_GetBorderRadiuses)
HOA_TRAMP(480, OH_ArkUI_ImageAttachment_GetColorFilter)
HOA_TRAMP(481, OH_ArkUI_ImageAttachment_GetDrawingColorFilter)
HOA_TRAMP(482, OH_ArkUI_ImageAttachment_GetMargin)
HOA_TRAMP(483, OH_ArkUI_ImageAttachment_GetObjectFit)
HOA_TRAMP(484, OH_ArkUI_ImageAttachment_GetPadding)
HOA_TRAMP(485, OH_ArkUI_ImageAttachment_GetPixelMap)
HOA_TRAMP(486, OH_ArkUI_ImageAttachment_GetResource)
HOA_TRAMP(487, OH_ArkUI_ImageAttachment_GetSizeHeight)
HOA_TRAMP(488, OH_ArkUI_ImageAttachment_GetSizeWidth)
HOA_TRAMP(489, OH_ArkUI_ImageAttachment_GetSupportSvg)
HOA_TRAMP(490, OH_ArkUI_ImageAttachment_GetSyncLoad)
HOA_TRAMP(491, OH_ArkUI_ImageAttachment_GetVerticalAlign)
HOA_TRAMP(492, OH_ArkUI_ImageAttachment_SetBorderRadiuses)
HOA_TRAMP(493, OH_ArkUI_ImageAttachment_SetColorFilter)
HOA_TRAMP(494, OH_ArkUI_ImageAttachment_SetDrawingColorFilter)
HOA_TRAMP(495, OH_ArkUI_ImageAttachment_SetMargin)
HOA_TRAMP(496, OH_ArkUI_ImageAttachment_SetObjectFit)
HOA_TRAMP(497, OH_ArkUI_ImageAttachment_SetPadding)
HOA_TRAMP(498, OH_ArkUI_ImageAttachment_SetPixelMap)
HOA_TRAMP(499, OH_ArkUI_ImageAttachment_SetResource)
HOA_TRAMP(500, OH_ArkUI_ImageAttachment_SetSizeHeight)
HOA_TRAMP(501, OH_ArkUI_ImageAttachment_SetSizeWidth)
HOA_TRAMP(502, OH_ArkUI_ImageAttachment_SetSupportSvg)
HOA_TRAMP(503, OH_ArkUI_ImageAttachment_SetSyncLoad)
HOA_TRAMP(504, OH_ArkUI_ImageAttachment_SetVerticalAlign)
HOA_TRAMP(505, OH_ArkUI_InitModuleForArkTSEnv)
HOA_TRAMP(506, OH_ArkUI_IsBuiltInGesture)
HOA_TRAMP(507, OH_ArkUI_IsGestureRecognizerValid)
HOA_TRAMP(508, OH_ArkUI_KeyEvent_Dispatch)
HOA_TRAMP(509, OH_ArkUI_KeyEvent_GetKeyCode)
HOA_TRAMP(510, OH_ArkUI_KeyEvent_GetKeyIntensionCode)
HOA_TRAMP(511, OH_ArkUI_KeyEvent_GetKeySource)
HOA_TRAMP(512, OH_ArkUI_KeyEvent_GetKeyText)
HOA_TRAMP(513, OH_ArkUI_KeyEvent_GetType)
HOA_TRAMP(514, OH_ArkUI_KeyEvent_GetUnicode)
HOA_TRAMP(515, OH_ArkUI_KeyEvent_IsCapsLockOn)
HOA_TRAMP(516, OH_ArkUI_KeyEvent_IsNumLockOn)
HOA_TRAMP(517, OH_ArkUI_KeyEvent_IsScrollLockOn)
HOA_TRAMP(518, OH_ArkUI_KeyEvent_SetConsumed)
HOA_TRAMP(519, OH_ArkUI_KeyEvent_StopPropagation)
HOA_TRAMP(520, OH_ArkUI_KeyframeAnimateOption_Create)
HOA_TRAMP(521, OH_ArkUI_KeyframeAnimateOption_Dispose)
HOA_TRAMP(522, OH_ArkUI_KeyframeAnimateOption_GetCurve)
HOA_TRAMP(523, OH_ArkUI_KeyframeAnimateOption_GetDelay)
HOA_TRAMP(524, OH_ArkUI_KeyframeAnimateOption_GetDuration)
HOA_TRAMP(525, OH_ArkUI_KeyframeAnimateOption_GetExpectedFrameRate)
HOA_TRAMP(526, OH_ArkUI_KeyframeAnimateOption_GetIterations)
HOA_TRAMP(527, OH_ArkUI_KeyframeAnimateOption_RegisterOnEventCallback)
HOA_TRAMP(528, OH_ArkUI_KeyframeAnimateOption_RegisterOnFinishCallback)
HOA_TRAMP(529, OH_ArkUI_KeyframeAnimateOption_SetCurve)
HOA_TRAMP(530, OH_ArkUI_KeyframeAnimateOption_SetDelay)
HOA_TRAMP(531, OH_ArkUI_KeyframeAnimateOption_SetDuration)
HOA_TRAMP(532, OH_ArkUI_KeyframeAnimateOption_SetExpectedFrameRate)
HOA_TRAMP(533, OH_ArkUI_KeyframeAnimateOption_SetIterations)
HOA_TRAMP(534, OH_ArkUI_LayoutConstraint_Copy)
HOA_TRAMP(535, OH_ArkUI_LayoutConstraint_Create)
HOA_TRAMP(536, OH_ArkUI_LayoutConstraint_Dispose)
HOA_TRAMP(537, OH_ArkUI_LayoutConstraint_GetMaxHeight)
HOA_TRAMP(538, OH_ArkUI_LayoutConstraint_GetMaxWidth)
HOA_TRAMP(539, OH_ArkUI_LayoutConstraint_GetMinHeight)
HOA_TRAMP(540, OH_ArkUI_LayoutConstraint_GetMinWidth)
HOA_TRAMP(541, OH_ArkUI_LayoutConstraint_GetPercentReferenceHeight)
HOA_TRAMP(542, OH_ArkUI_LayoutConstraint_GetPercentReferenceWidth)
HOA_TRAMP(543, OH_ArkUI_LayoutConstraint_SetMaxHeight)
HOA_TRAMP(544, OH_ArkUI_LayoutConstraint_SetMaxWidth)
HOA_TRAMP(545, OH_ArkUI_LayoutConstraint_SetMinHeight)
HOA_TRAMP(546, OH_ArkUI_LayoutConstraint_SetMinWidth)
HOA_TRAMP(547, OH_ArkUI_LayoutConstraint_SetPercentReferenceHeight)
HOA_TRAMP(548, OH_ArkUI_LayoutConstraint_SetPercentReferenceWidth)
HOA_TRAMP(549, OH_ArkUI_LeadingMarginSpanDrawInfo_Create)
HOA_TRAMP(550, OH_ArkUI_LeadingMarginSpanDrawInfo_Destroy)
HOA_TRAMP(551, OH_ArkUI_LeadingMarginSpanDrawInfo_GetBaseline)
HOA_TRAMP(552, OH_ArkUI_LeadingMarginSpanDrawInfo_GetBottom)
HOA_TRAMP(553, OH_ArkUI_LeadingMarginSpanDrawInfo_GetEnd)
HOA_TRAMP(554, OH_ArkUI_LeadingMarginSpanDrawInfo_GetFirst)
HOA_TRAMP(555, OH_ArkUI_LeadingMarginSpanDrawInfo_GetStart)
HOA_TRAMP(556, OH_ArkUI_LeadingMarginSpanDrawInfo_GetTextDirection)
HOA_TRAMP(557, OH_ArkUI_LeadingMarginSpanDrawInfo_GetTop)
HOA_TRAMP(558, OH_ArkUI_LeadingMarginSpanDrawInfo_GetX)
HOA_TRAMP(559, OH_ArkUI_LeadingMarginSpanDrawInfo_SetBaseline)
HOA_TRAMP(560, OH_ArkUI_LeadingMarginSpanDrawInfo_SetBottom)
HOA_TRAMP(561, OH_ArkUI_LeadingMarginSpanDrawInfo_SetEnd)
HOA_TRAMP(562, OH_ArkUI_LeadingMarginSpanDrawInfo_SetFirst)
HOA_TRAMP(563, OH_ArkUI_LeadingMarginSpanDrawInfo_SetStart)
HOA_TRAMP(564, OH_ArkUI_LeadingMarginSpanDrawInfo_SetTextDirection)
HOA_TRAMP(565, OH_ArkUI_LeadingMarginSpanDrawInfo_SetTop)
HOA_TRAMP(566, OH_ArkUI_LeadingMarginSpanDrawInfo_SetX)
HOA_TRAMP(567, OH_ArkUI_LetterSpacingStyle_Create)
HOA_TRAMP(568, OH_ArkUI_LetterSpacingStyle_Destroy)
HOA_TRAMP(569, OH_ArkUI_LetterSpacingStyle_GetLetterSpacing)
HOA_TRAMP(570, OH_ArkUI_LetterSpacingStyle_SetLetterSpacing)
HOA_TRAMP(571, OH_ArkUI_LineHeightStyle_Create)
HOA_TRAMP(572, OH_ArkUI_LineHeightStyle_Destroy)
HOA_TRAMP(573, OH_ArkUI_LineHeightStyle_GetLineHeight)
HOA_TRAMP(574, OH_ArkUI_LineHeightStyle_GetLineHeightMultiple)
HOA_TRAMP(575, OH_ArkUI_LineHeightStyle_SetLineHeight)
HOA_TRAMP(576, OH_ArkUI_LineHeightStyle_SetLineHeightMultiple)
HOA_TRAMP(577, OH_ArkUI_LineSpacingStyle_Create)
HOA_TRAMP(578, OH_ArkUI_LineSpacingStyle_Destroy)
HOA_TRAMP(579, OH_ArkUI_LineSpacingStyle_GetLineSpacing)
HOA_TRAMP(580, OH_ArkUI_LineSpacingStyle_GetOnlyBetweenLines)
HOA_TRAMP(581, OH_ArkUI_LineSpacingStyle_SetLineSpacing)
HOA_TRAMP(582, OH_ArkUI_LineSpacingStyle_SetOnlyBetweenLines)
HOA_TRAMP(583, OH_ArkUI_ListChildrenMainSizeOption_Create)
HOA_TRAMP(584, OH_ArkUI_ListChildrenMainSizeOption_Dispose)
HOA_TRAMP(585, OH_ArkUI_ListChildrenMainSizeOption_GetDefaultMainSize)
HOA_TRAMP(586, OH_ArkUI_ListChildrenMainSizeOption_GetMainSize)
HOA_TRAMP(587, OH_ArkUI_ListChildrenMainSizeOption_Resize)
HOA_TRAMP(588, OH_ArkUI_ListChildrenMainSizeOption_SetDefaultMainSize)
HOA_TRAMP(589, OH_ArkUI_ListChildrenMainSizeOption_Splice)
HOA_TRAMP(590, OH_ArkUI_ListChildrenMainSizeOption_UpdateSize)
HOA_TRAMP(591, OH_ArkUI_ListItemSwipeActionItem_Create)
HOA_TRAMP(592, OH_ArkUI_ListItemSwipeActionItem_Dispose)
HOA_TRAMP(593, OH_ArkUI_ListItemSwipeActionItem_GetActionAreaDistance)
HOA_TRAMP(594, OH_ArkUI_ListItemSwipeActionItem_SetActionAreaDistance)
HOA_TRAMP(595, OH_ArkUI_ListItemSwipeActionItem_SetContent)
HOA_TRAMP(596, OH_ArkUI_ListItemSwipeActionItem_SetOnAction)
HOA_TRAMP(597, OH_ArkUI_ListItemSwipeActionItem_SetOnActionWithUserData)
HOA_TRAMP(598, OH_ArkUI_ListItemSwipeActionItem_SetOnEnterActionArea)
HOA_TRAMP(599, OH_ArkUI_ListItemSwipeActionItem_SetOnEnterActionAreaWithUserData)
HOA_TRAMP(600, OH_ArkUI_ListItemSwipeActionItem_SetOnExitActionArea)
HOA_TRAMP(601, OH_ArkUI_ListItemSwipeActionItem_SetOnExitActionAreaWithUserData)
HOA_TRAMP(602, OH_ArkUI_ListItemSwipeActionItem_SetOnStateChange)
HOA_TRAMP(603, OH_ArkUI_ListItemSwipeActionItem_SetOnStateChangeWithUserData)
HOA_TRAMP(604, OH_ArkUI_ListItemSwipeActionOption_Create)
HOA_TRAMP(605, OH_ArkUI_ListItemSwipeActionOption_Dispose)
HOA_TRAMP(606, OH_ArkUI_ListItemSwipeActionOption_GetEdgeEffect)
HOA_TRAMP(607, OH_ArkUI_ListItemSwipeActionOption_SetEdgeEffect)
HOA_TRAMP(608, OH_ArkUI_ListItemSwipeActionOption_SetEnd)
HOA_TRAMP(609, OH_ArkUI_ListItemSwipeActionOption_SetOnOffsetChange)
HOA_TRAMP(610, OH_ArkUI_ListItemSwipeActionOption_SetOnOffsetChangeWithUserData)
HOA_TRAMP(611, OH_ArkUI_ListItemSwipeActionOption_SetStart)
HOA_TRAMP(612, OH_ArkUI_ListItemSwipeAction_Collapse)
HOA_TRAMP(613, OH_ArkUI_ListItemSwipeAction_Expand)
HOA_TRAMP(614, OH_ArkUI_List_CloseAllSwipeActions)
HOA_TRAMP(615, OH_ArkUI_LongPressGesture_GetAllowableMovement)
HOA_TRAMP(616, OH_ArkUI_LongPressGesture_SetAllowableMovement)
HOA_TRAMP(617, OH_ArkUI_LongPress_GetRepeatCount)
HOA_TRAMP(618, OH_ArkUI_MarshallStyledStringDescriptor)
HOA_TRAMP(619, OH_ArkUI_Matrix4RotationOptions_Create)
HOA_TRAMP(620, OH_ArkUI_Matrix4RotationOptions_Dispose)
HOA_TRAMP(621, OH_ArkUI_Matrix4RotationOptions_GetAngle)
HOA_TRAMP(622, OH_ArkUI_Matrix4RotationOptions_GetCenterX)
HOA_TRAMP(623, OH_ArkUI_Matrix4RotationOptions_GetCenterY)
HOA_TRAMP(624, OH_ArkUI_Matrix4RotationOptions_GetX)
HOA_TRAMP(625, OH_ArkUI_Matrix4RotationOptions_GetY)
HOA_TRAMP(626, OH_ArkUI_Matrix4RotationOptions_GetZ)
HOA_TRAMP(627, OH_ArkUI_Matrix4RotationOptions_SetAngle)
HOA_TRAMP(628, OH_ArkUI_Matrix4RotationOptions_SetCenterX)
HOA_TRAMP(629, OH_ArkUI_Matrix4RotationOptions_SetCenterY)
HOA_TRAMP(630, OH_ArkUI_Matrix4RotationOptions_SetX)
HOA_TRAMP(631, OH_ArkUI_Matrix4RotationOptions_SetY)
HOA_TRAMP(632, OH_ArkUI_Matrix4RotationOptions_SetZ)
HOA_TRAMP(633, OH_ArkUI_Matrix4ScaleOptions_Create)
HOA_TRAMP(634, OH_ArkUI_Matrix4ScaleOptions_Dispose)
HOA_TRAMP(635, OH_ArkUI_Matrix4ScaleOptions_GetCenterX)
HOA_TRAMP(636, OH_ArkUI_Matrix4ScaleOptions_GetCenterY)
HOA_TRAMP(637, OH_ArkUI_Matrix4ScaleOptions_GetX)
HOA_TRAMP(638, OH_ArkUI_Matrix4ScaleOptions_GetY)
HOA_TRAMP(639, OH_ArkUI_Matrix4ScaleOptions_GetZ)
HOA_TRAMP(640, OH_ArkUI_Matrix4ScaleOptions_SetCenterX)
HOA_TRAMP(641, OH_ArkUI_Matrix4ScaleOptions_SetCenterY)
HOA_TRAMP(642, OH_ArkUI_Matrix4ScaleOptions_SetX)
HOA_TRAMP(643, OH_ArkUI_Matrix4ScaleOptions_SetY)
HOA_TRAMP(644, OH_ArkUI_Matrix4ScaleOptions_SetZ)
HOA_TRAMP(645, OH_ArkUI_Matrix4TranslationOptions_Create)
HOA_TRAMP(646, OH_ArkUI_Matrix4TranslationOptions_Dispose)
HOA_TRAMP(647, OH_ArkUI_Matrix4TranslationOptions_GetX)
HOA_TRAMP(648, OH_ArkUI_Matrix4TranslationOptions_GetY)
HOA_TRAMP(649, OH_ArkUI_Matrix4TranslationOptions_GetZ)
HOA_TRAMP(650, OH_ArkUI_Matrix4TranslationOptions_SetX)
HOA_TRAMP(651, OH_ArkUI_Matrix4TranslationOptions_SetY)
HOA_TRAMP(652, OH_ArkUI_Matrix4TranslationOptions_SetZ)
HOA_TRAMP(653, OH_ArkUI_Matrix4_Combine)
HOA_TRAMP(654, OH_ArkUI_Matrix4_Copy)
HOA_TRAMP(655, OH_ArkUI_Matrix4_CreateByElements)
HOA_TRAMP(656, OH_ArkUI_Matrix4_CreateIdentity)
HOA_TRAMP(657, OH_ArkUI_Matrix4_Dispose)
HOA_TRAMP(658, OH_ArkUI_Matrix4_GetElements)
HOA_TRAMP(659, OH_ArkUI_Matrix4_Invert)
HOA_TRAMP(660, OH_ArkUI_Matrix4_Rotate)
HOA_TRAMP(661, OH_ArkUI_Matrix4_Scale)
HOA_TRAMP(662, OH_ArkUI_Matrix4_SetPolyToPoly)
HOA_TRAMP(663, OH_ArkUI_Matrix4_Skew)
HOA_TRAMP(664, OH_ArkUI_Matrix4_TransformPoint)
HOA_TRAMP(665, OH_ArkUI_Matrix4_Translate)
HOA_TRAMP(666, OH_ArkUI_MotionPathOptions_Create)
HOA_TRAMP(667, OH_ArkUI_MotionPathOptions_Dispose)
HOA_TRAMP(668, OH_ArkUI_MotionPathOptions_GetFrom)
HOA_TRAMP(669, OH_ArkUI_MotionPathOptions_GetPath)
HOA_TRAMP(670, OH_ArkUI_MotionPathOptions_GetRotatable)
HOA_TRAMP(671, OH_ArkUI_MotionPathOptions_GetTo)
HOA_TRAMP(672, OH_ArkUI_MotionPathOptions_SetFrom)
HOA_TRAMP(673, OH_ArkUI_MotionPathOptions_SetPath)
HOA_TRAMP(674, OH_ArkUI_MotionPathOptions_SetRotatable)
HOA_TRAMP(675, OH_ArkUI_MotionPathOptions_SetTo)
HOA_TRAMP(676, OH_ArkUI_MouseEvent_GetMouseAction)
HOA_TRAMP(677, OH_ArkUI_MouseEvent_GetMouseButton)
HOA_TRAMP(678, OH_ArkUI_MouseEvent_GetPressedButtons)
HOA_TRAMP(679, OH_ArkUI_MouseEvent_GetRawDeltaX)
HOA_TRAMP(680, OH_ArkUI_MouseEvent_GetRawDeltaY)
HOA_TRAMP(681, OH_ArkUI_NativeModule_AdoptChild)
HOA_TRAMP(682, OH_ArkUI_NativeModule_AtomicServiceMenuBarSetVisible)
HOA_TRAMP(683, OH_ArkUI_NativeModule_ConvertPositionFromWindow)
HOA_TRAMP(684, OH_ArkUI_NativeModule_ConvertPositionToWindow)
HOA_TRAMP(685, OH_ArkUI_NativeModule_GetErrorMessage)
HOA_TRAMP(686, OH_ArkUI_NativeModule_GetNativeAccessibilityProvider)
HOA_TRAMP(687, OH_ArkUI_NativeModule_GetPageRootNodeHandleByContext)
HOA_TRAMP(688, OH_ArkUI_NativeModule_InvalidateAttributes)
HOA_TRAMP(689, OH_ArkUI_NativeModule_IsInRenderState)
HOA_TRAMP(690, OH_ArkUI_NativeModule_RegisterCommonAreaApproximateChangeEvent)
HOA_TRAMP(691, OH_ArkUI_NativeModule_RegisterCommonEvent)
HOA_TRAMP(692, OH_ArkUI_NativeModule_RegisterCommonVisibleAreaApproximateChangeEvent)
HOA_TRAMP(693, OH_ArkUI_NativeModule_RemoveAdoptedChild)
HOA_TRAMP(694, OH_ArkUI_NativeModule_UnregisterCommonAreaApproximateChangeEvent)
HOA_TRAMP(695, OH_ArkUI_NativeModule_UnregisterCommonEvent)
HOA_TRAMP(696, OH_ArkUI_NativeModule_UnregisterCommonVisibleAreaApproximateChangeEvent)
HOA_TRAMP(697, OH_ArkUI_NodeAdapterEvent_GetHostNode)
HOA_TRAMP(698, OH_ArkUI_NodeAdapterEvent_GetItemIndex)
HOA_TRAMP(699, OH_ArkUI_NodeAdapterEvent_GetRemovedNode)
HOA_TRAMP(700, OH_ArkUI_NodeAdapterEvent_GetType)
HOA_TRAMP(701, OH_ArkUI_NodeAdapterEvent_GetUserData)
HOA_TRAMP(702, OH_ArkUI_NodeAdapterEvent_SetItem)
HOA_TRAMP(703, OH_ArkUI_NodeAdapterEvent_SetNodeId)
HOA_TRAMP(704, OH_ArkUI_NodeAdapter_Create)
HOA_TRAMP(705, OH_ArkUI_NodeAdapter_Dispose)
HOA_TRAMP(706, OH_ArkUI_NodeAdapter_GetAllItems)
HOA_TRAMP(707, OH_ArkUI_NodeAdapter_GetTotalNodeCount)
HOA_TRAMP(708, OH_ArkUI_NodeAdapter_InsertItem)
HOA_TRAMP(709, OH_ArkUI_NodeAdapter_MoveItem)
HOA_TRAMP(710, OH_ArkUI_NodeAdapter_RegisterEventReceiver)
HOA_TRAMP(711, OH_ArkUI_NodeAdapter_ReloadAllItems)
HOA_TRAMP(712, OH_ArkUI_NodeAdapter_ReloadItem)
HOA_TRAMP(713, OH_ArkUI_NodeAdapter_RemoveItem)
HOA_TRAMP(714, OH_ArkUI_NodeAdapter_SetTotalNodeCount)
HOA_TRAMP(715, OH_ArkUI_NodeAdapter_UnregisterEventReceiver)
HOA_TRAMP(716, OH_ArkUI_NodeContentEvent_GetEventType)
HOA_TRAMP(717, OH_ArkUI_NodeContentEvent_GetNodeContentHandle)
HOA_TRAMP(718, OH_ArkUI_NodeContent_AddNode)
HOA_TRAMP(719, OH_ArkUI_NodeContent_GetUserData)
HOA_TRAMP(720, OH_ArkUI_NodeContent_InsertNode)
HOA_TRAMP(721, OH_ArkUI_NodeContent_RegisterCallback)
HOA_TRAMP(722, OH_ArkUI_NodeContent_RemoveNode)
HOA_TRAMP(723, OH_ArkUI_NodeContent_SetUserData)
HOA_TRAMP(724, OH_ArkUI_NodeCustomEvent_GetCustomSpanDrawInfo)
HOA_TRAMP(725, OH_ArkUI_NodeCustomEvent_GetCustomSpanMeasureInfo)
HOA_TRAMP(726, OH_ArkUI_NodeCustomEvent_GetDrawContextInDraw)
HOA_TRAMP(727, OH_ArkUI_NodeCustomEvent_GetEventTargetId)
HOA_TRAMP(728, OH_ArkUI_NodeCustomEvent_GetEventType)
HOA_TRAMP(729, OH_ArkUI_NodeCustomEvent_GetLayoutConstraintInMeasure)
HOA_TRAMP(730, OH_ArkUI_NodeCustomEvent_GetNodeHandle)
HOA_TRAMP(731, OH_ArkUI_NodeCustomEvent_GetPositionInLayout)
HOA_TRAMP(732, OH_ArkUI_NodeCustomEvent_GetUserData)
HOA_TRAMP(733, OH_ArkUI_NodeCustomEvent_SetCustomSpanMetrics)
HOA_TRAMP(734, OH_ArkUI_NodeEvent_GetDragEvent)
HOA_TRAMP(735, OH_ArkUI_NodeEvent_GetEventType)
HOA_TRAMP(736, OH_ArkUI_NodeEvent_GetGestureCollectInterceptInfo)
HOA_TRAMP(737, OH_ArkUI_NodeEvent_GetInputEvent)
HOA_TRAMP(738, OH_ArkUI_NodeEvent_GetNodeComponentEvent)
HOA_TRAMP(739, OH_ArkUI_NodeEvent_GetNodeHandle)
HOA_TRAMP(740, OH_ArkUI_NodeEvent_GetNumberValue)
HOA_TRAMP(741, OH_ArkUI_NodeEvent_GetPreventableEvent)
HOA_TRAMP(742, OH_ArkUI_NodeEvent_GetStringAsyncEvent)
HOA_TRAMP(743, OH_ArkUI_NodeEvent_GetStringValue)
HOA_TRAMP(744, OH_ArkUI_NodeEvent_GetTargetId)
HOA_TRAMP(745, OH_ArkUI_NodeEvent_GetTextChangeEvent)
HOA_TRAMP(746, OH_ArkUI_NodeEvent_GetTextEditorOnWillChangeEvent)
HOA_TRAMP(747, OH_ArkUI_NodeEvent_GetTouchTestInfo)
HOA_TRAMP(748, OH_ArkUI_NodeEvent_GetUserData)
HOA_TRAMP(749, OH_ArkUI_NodeEvent_SetReturnNumberValue)
HOA_TRAMP(750, OH_ArkUI_NodeUtils_AddCustomProperty)
HOA_TRAMP(751, OH_ArkUI_NodeUtils_GetActiveChildrenInfo)
HOA_TRAMP(752, OH_ArkUI_NodeUtils_GetAttachedNodeHandleById)
HOA_TRAMP(753, OH_ArkUI_NodeUtils_GetChildWithExpandMode)
HOA_TRAMP(754, OH_ArkUI_NodeUtils_GetCrossLanguageOption)
HOA_TRAMP(755, OH_ArkUI_NodeUtils_GetCurrentPageRootNode)
HOA_TRAMP(756, OH_ArkUI_NodeUtils_GetCustomProperty)
HOA_TRAMP(757, OH_ArkUI_NodeUtils_GetFirstChildIndexWithoutExpand)
HOA_TRAMP(758, OH_ArkUI_NodeUtils_GetLastChildIndexWithoutExpand)
HOA_TRAMP(759, OH_ArkUI_NodeUtils_GetLayoutPosition)
HOA_TRAMP(760, OH_ArkUI_NodeUtils_GetLayoutPositionInGlobalDisplay)
HOA_TRAMP(761, OH_ArkUI_NodeUtils_GetLayoutPositionInScreen)
HOA_TRAMP(762, OH_ArkUI_NodeUtils_GetLayoutPositionInWindow)
HOA_TRAMP(763, OH_ArkUI_NodeUtils_GetLayoutSize)
HOA_TRAMP(764, OH_ArkUI_NodeUtils_GetNodeHandleByUniqueId)
HOA_TRAMP(765, OH_ArkUI_NodeUtils_GetNodeType)
HOA_TRAMP(766, OH_ArkUI_NodeUtils_GetNodeUniqueId)
HOA_TRAMP(767, OH_ArkUI_NodeUtils_GetParentInPageTree)
HOA_TRAMP(768, OH_ArkUI_NodeUtils_GetPositionToParent)
HOA_TRAMP(769, OH_ArkUI_NodeUtils_GetPositionWithTranslateInScreen)
HOA_TRAMP(770, OH_ArkUI_NodeUtils_GetPositionWithTranslateInWindow)
HOA_TRAMP(771, OH_ArkUI_NodeUtils_GetWindowInfo)
HOA_TRAMP(772, OH_ArkUI_NodeUtils_IsCreatedByNDK)
HOA_TRAMP(773, OH_ArkUI_NodeUtils_MoveTo)
HOA_TRAMP(774, OH_ArkUI_NodeUtils_RemoveCustomProperty)
HOA_TRAMP(775, OH_ArkUI_NodeUtils_SetCrossLanguageOption)
HOA_TRAMP(776, OH_ArkUI_NotifyArkTSEnvDestroy)
HOA_TRAMP(777, OH_ArkUI_PanGesture_GetDistanceByToolType)
HOA_TRAMP(778, OH_ArkUI_PanGesture_GetOffsetX)
HOA_TRAMP(779, OH_ArkUI_PanGesture_GetOffsetY)
HOA_TRAMP(780, OH_ArkUI_PanGesture_GetVelocity)
HOA_TRAMP(781, OH_ArkUI_PanGesture_GetVelocityX)
HOA_TRAMP(782, OH_ArkUI_PanGesture_GetVelocityY)
HOA_TRAMP(783, OH_ArkUI_PanGesture_SetDistanceMap)
HOA_TRAMP(784, OH_ArkUI_ParagraphStyle_Create)
HOA_TRAMP(785, OH_ArkUI_ParagraphStyle_Destroy)
HOA_TRAMP(786, OH_ArkUI_ParagraphStyle_GetLeadingMarginHeight)
HOA_TRAMP(787, OH_ArkUI_ParagraphStyle_GetLeadingMarginPixelMap)
HOA_TRAMP(788, OH_ArkUI_ParagraphStyle_GetLeadingMarginWidth)
HOA_TRAMP(789, OH_ArkUI_ParagraphStyle_GetMaxLines)
HOA_TRAMP(790, OH_ArkUI_ParagraphStyle_GetOverflow)
HOA_TRAMP(791, OH_ArkUI_ParagraphStyle_GetParagraphSpacing)
HOA_TRAMP(792, OH_ArkUI_ParagraphStyle_GetTextAlign)
HOA_TRAMP(793, OH_ArkUI_ParagraphStyle_GetTextDirection)
HOA_TRAMP(794, OH_ArkUI_ParagraphStyle_GetTextIndent)
HOA_TRAMP(795, OH_ArkUI_ParagraphStyle_GetTextVerticalAlign)
HOA_TRAMP(796, OH_ArkUI_ParagraphStyle_GetWordBreak)
HOA_TRAMP(797, OH_ArkUI_ParagraphStyle_RegisterOnDrawLeadingMarginCallback)
HOA_TRAMP(798, OH_ArkUI_ParagraphStyle_RegisterOnGetLeadingMarginCallback)
HOA_TRAMP(799, OH_ArkUI_ParagraphStyle_SetLeadingMarginHeight)
HOA_TRAMP(800, OH_ArkUI_ParagraphStyle_SetLeadingMarginPixelMap)
HOA_TRAMP(801, OH_ArkUI_ParagraphStyle_SetLeadingMarginWidth)
HOA_TRAMP(802, OH_ArkUI_ParagraphStyle_SetMaxLines)
HOA_TRAMP(803, OH_ArkUI_ParagraphStyle_SetOverflow)
HOA_TRAMP(804, OH_ArkUI_ParagraphStyle_SetParagraphSpacing)
HOA_TRAMP(805, OH_ArkUI_ParagraphStyle_SetTextAlign)
HOA_TRAMP(806, OH_ArkUI_ParagraphStyle_SetTextDirection)
HOA_TRAMP(807, OH_ArkUI_ParagraphStyle_SetTextIndent)
HOA_TRAMP(808, OH_ArkUI_ParagraphStyle_SetTextVerticalAlign)
HOA_TRAMP(809, OH_ArkUI_ParagraphStyle_SetWordBreak)
HOA_TRAMP(810, OH_ArkUI_ParallelInnerGestureEvent_GetConflictRecognizers)
HOA_TRAMP(811, OH_ArkUI_ParallelInnerGestureEvent_GetCurrentRecognizer)
HOA_TRAMP(812, OH_ArkUI_ParallelInnerGestureEvent_GetUserData)
HOA_TRAMP(813, OH_ArkUI_PickerIndicatorStyle_ConfigureBackground)
HOA_TRAMP(814, OH_ArkUI_PickerIndicatorStyle_ConfigureDivider)
HOA_TRAMP(815, OH_ArkUI_PickerIndicatorStyle_Create)
HOA_TRAMP(816, OH_ArkUI_PickerIndicatorStyle_Dispose)
HOA_TRAMP(817, OH_ArkUI_PinchGesture_GetCenterX)
HOA_TRAMP(818, OH_ArkUI_PinchGesture_GetCenterY)
HOA_TRAMP(819, OH_ArkUI_PinchGesture_GetScale)
HOA_TRAMP(820, OH_ArkUI_PixelRoundPolicy_Create)
HOA_TRAMP(821, OH_ArkUI_PixelRoundPolicy_Dispose)
HOA_TRAMP(822, OH_ArkUI_PixelRoundPolicy_GetBottom)
HOA_TRAMP(823, OH_ArkUI_PixelRoundPolicy_GetEnd)
HOA_TRAMP(824, OH_ArkUI_PixelRoundPolicy_GetStart)
HOA_TRAMP(825, OH_ArkUI_PixelRoundPolicy_GetTop)
HOA_TRAMP(826, OH_ArkUI_PixelRoundPolicy_SetBottom)
HOA_TRAMP(827, OH_ArkUI_PixelRoundPolicy_SetEnd)
HOA_TRAMP(828, OH_ArkUI_PixelRoundPolicy_SetStart)
HOA_TRAMP(829, OH_ArkUI_PixelRoundPolicy_SetTop)
HOA_TRAMP(830, OH_ArkUI_PointerEvent_CreateClonedEvent)
HOA_TRAMP(831, OH_ArkUI_PointerEvent_CreateClonedPointerEvent)
HOA_TRAMP(832, OH_ArkUI_PointerEvent_CreatePointerEvent)
HOA_TRAMP(833, OH_ArkUI_PointerEvent_DestroyClonedEvent)
HOA_TRAMP(834, OH_ArkUI_PointerEvent_DestroyClonedPointerEvent)
HOA_TRAMP(835, OH_ArkUI_PointerEvent_GetChangedPointerId)
HOA_TRAMP(836, OH_ArkUI_PointerEvent_GetCurrentLocalX)
HOA_TRAMP(837, OH_ArkUI_PointerEvent_GetCurrentLocalXByIndex)
HOA_TRAMP(838, OH_ArkUI_PointerEvent_GetCurrentLocalY)
HOA_TRAMP(839, OH_ArkUI_PointerEvent_GetCurrentLocalYByIndex)
HOA_TRAMP(840, OH_ArkUI_PointerEvent_GetDisplayX)
HOA_TRAMP(841, OH_ArkUI_PointerEvent_GetDisplayXByIndex)
HOA_TRAMP(842, OH_ArkUI_PointerEvent_GetDisplayY)
HOA_TRAMP(843, OH_ArkUI_PointerEvent_GetDisplayYByIndex)
HOA_TRAMP(844, OH_ArkUI_PointerEvent_GetGlobalDisplayX)
HOA_TRAMP(845, OH_ArkUI_PointerEvent_GetGlobalDisplayXByIndex)
HOA_TRAMP(846, OH_ArkUI_PointerEvent_GetGlobalDisplayY)
HOA_TRAMP(847, OH_ArkUI_PointerEvent_GetGlobalDisplayYByIndex)
HOA_TRAMP(848, OH_ArkUI_PointerEvent_GetHistoryDisplayX)
HOA_TRAMP(849, OH_ArkUI_PointerEvent_GetHistoryDisplayY)
HOA_TRAMP(850, OH_ArkUI_PointerEvent_GetHistoryEventTime)
HOA_TRAMP(851, OH_ArkUI_PointerEvent_GetHistoryGlobalDisplayX)
HOA_TRAMP(852, OH_ArkUI_PointerEvent_GetHistoryGlobalDisplayY)
HOA_TRAMP(853, OH_ArkUI_PointerEvent_GetHistoryPointerCount)
HOA_TRAMP(854, OH_ArkUI_PointerEvent_GetHistoryPointerId)
HOA_TRAMP(855, OH_ArkUI_PointerEvent_GetHistoryPressure)
HOA_TRAMP(856, OH_ArkUI_PointerEvent_GetHistorySize)
HOA_TRAMP(857, OH_ArkUI_PointerEvent_GetHistoryTiltX)
HOA_TRAMP(858, OH_ArkUI_PointerEvent_GetHistoryTiltY)
HOA_TRAMP(859, OH_ArkUI_PointerEvent_GetHistoryTouchAreaHeight)
HOA_TRAMP(860, OH_ArkUI_PointerEvent_GetHistoryTouchAreaWidth)
HOA_TRAMP(861, OH_ArkUI_PointerEvent_GetHistoryWindowX)
HOA_TRAMP(862, OH_ArkUI_PointerEvent_GetHistoryWindowY)
HOA_TRAMP(863, OH_ArkUI_PointerEvent_GetHistoryX)
HOA_TRAMP(864, OH_ArkUI_PointerEvent_GetHistoryY)
HOA_TRAMP(865, OH_ArkUI_PointerEvent_GetInteractionHand)
HOA_TRAMP(866, OH_ArkUI_PointerEvent_GetInteractionHandByIndex)
HOA_TRAMP(867, OH_ArkUI_PointerEvent_GetPointerCount)
HOA_TRAMP(868, OH_ArkUI_PointerEvent_GetPointerId)
HOA_TRAMP(869, OH_ArkUI_PointerEvent_GetPressedTimeByIndex)
HOA_TRAMP(870, OH_ArkUI_PointerEvent_GetPressure)
HOA_TRAMP(871, OH_ArkUI_PointerEvent_GetRollAngle)
HOA_TRAMP(872, OH_ArkUI_PointerEvent_GetTiltX)
HOA_TRAMP(873, OH_ArkUI_PointerEvent_GetTiltY)
HOA_TRAMP(874, OH_ArkUI_PointerEvent_GetTouchAreaHeight)
HOA_TRAMP(875, OH_ArkUI_PointerEvent_GetTouchAreaWidth)
HOA_TRAMP(876, OH_ArkUI_PointerEvent_GetWindowX)
HOA_TRAMP(877, OH_ArkUI_PointerEvent_GetWindowXByIndex)
HOA_TRAMP(878, OH_ArkUI_PointerEvent_GetWindowY)
HOA_TRAMP(879, OH_ArkUI_PointerEvent_GetWindowYByIndex)
HOA_TRAMP(880, OH_ArkUI_PointerEvent_GetX)
HOA_TRAMP(881, OH_ArkUI_PointerEvent_GetXByIndex)
HOA_TRAMP(882, OH_ArkUI_PointerEvent_GetY)
HOA_TRAMP(883, OH_ArkUI_PointerEvent_GetYByIndex)
HOA_TRAMP(884, OH_ArkUI_PointerEvent_PostClonedEvent)
HOA_TRAMP(885, OH_ArkUI_PointerEvent_PostClonedEventWithStrategy)
HOA_TRAMP(886, OH_ArkUI_PointerEvent_SetClonedEventActionType)
HOA_TRAMP(887, OH_ArkUI_PointerEvent_SetClonedEventChangedFingerId)
HOA_TRAMP(888, OH_ArkUI_PointerEvent_SetClonedEventFingerIdByIndex)
HOA_TRAMP(889, OH_ArkUI_PointerEvent_SetClonedEventLocalPosition)
HOA_TRAMP(890, OH_ArkUI_PointerEvent_SetClonedEventLocalPositionByIndex)
HOA_TRAMP(891, OH_ArkUI_PointerEvent_SetInterceptHitTestMode)
HOA_TRAMP(892, OH_ArkUI_PointerEvent_SetStopPropagation)
HOA_TRAMP(893, OH_ArkUI_PositionEdges_Copy)
HOA_TRAMP(894, OH_ArkUI_PositionEdges_Create)
HOA_TRAMP(895, OH_ArkUI_PositionEdges_Dispose)
HOA_TRAMP(896, OH_ArkUI_PositionEdges_GetBottom)
HOA_TRAMP(897, OH_ArkUI_PositionEdges_GetLeft)
HOA_TRAMP(898, OH_ArkUI_PositionEdges_GetRight)
HOA_TRAMP(899, OH_ArkUI_PositionEdges_GetTop)
HOA_TRAMP(900, OH_ArkUI_PositionEdges_SetBottom)
HOA_TRAMP(901, OH_ArkUI_PositionEdges_SetLeft)
HOA_TRAMP(902, OH_ArkUI_PositionEdges_SetRight)
HOA_TRAMP(903, OH_ArkUI_PositionEdges_SetTop)
HOA_TRAMP(904, OH_ArkUI_PostAsyncUITask)
HOA_TRAMP(905, OH_ArkUI_PostFrameCallback)
HOA_TRAMP(906, OH_ArkUI_PostIdleCallback)
HOA_TRAMP(907, OH_ArkUI_PostUITask)
HOA_TRAMP(908, OH_ArkUI_PostUITaskAndWait)
HOA_TRAMP(909, OH_ArkUI_PreventGestureRecognizerBegin)
HOA_TRAMP(910, OH_ArkUI_ProgressLinearStyleOption_Create)
HOA_TRAMP(911, OH_ArkUI_ProgressLinearStyleOption_Destroy)
HOA_TRAMP(912, OH_ArkUI_ProgressLinearStyleOption_GetScanEffectEnabled)
HOA_TRAMP(913, OH_ArkUI_ProgressLinearStyleOption_GetSmoothEffectEnabled)
HOA_TRAMP(914, OH_ArkUI_ProgressLinearStyleOption_GetStrokeRadius)
HOA_TRAMP(915, OH_ArkUI_ProgressLinearStyleOption_GetStrokeWidth)
HOA_TRAMP(916, OH_ArkUI_ProgressLinearStyleOption_SetScanEffectEnabled)
HOA_TRAMP(917, OH_ArkUI_ProgressLinearStyleOption_SetSmoothEffectEnabled)
HOA_TRAMP(918, OH_ArkUI_ProgressLinearStyleOption_SetStrokeRadius)
HOA_TRAMP(919, OH_ArkUI_ProgressLinearStyleOption_SetStrokeWidth)
HOA_TRAMP(920, OH_ArkUI_QueryModuleInterface)
HOA_TRAMP(921, OH_ArkUI_QueryModuleInterfaceByName)
HOA_TRAMP(922, OH_ArkUI_RegisterDrawCallbackOnNodeHandle)
HOA_TRAMP(923, OH_ArkUI_RegisterLayoutCallbackOnNodeHandle)
HOA_TRAMP(924, OH_ArkUI_RegisterSystemColorModeChangeEvent)
HOA_TRAMP(925, OH_ArkUI_RegisterSystemFontStyleChangeEvent)
HOA_TRAMP(926, OH_ArkUI_RemoveSupportedUIStates)
HOA_TRAMP(927, OH_ArkUI_RenderNodeUtils_AddChild)
HOA_TRAMP(928, OH_ArkUI_RenderNodeUtils_AddRenderNode)
HOA_TRAMP(929, OH_ArkUI_RenderNodeUtils_AttachColorAnimatableProperty)
HOA_TRAMP(930, OH_ArkUI_RenderNodeUtils_AttachColorProperty)
HOA_TRAMP(931, OH_ArkUI_RenderNodeUtils_AttachContentModifier)
HOA_TRAMP(932, OH_ArkUI_RenderNodeUtils_AttachFloatAnimatableProperty)
HOA_TRAMP(933, OH_ArkUI_RenderNodeUtils_AttachFloatProperty)
HOA_TRAMP(934, OH_ArkUI_RenderNodeUtils_AttachVector2AnimatableProperty)
HOA_TRAMP(935, OH_ArkUI_RenderNodeUtils_AttachVector2Property)
HOA_TRAMP(936, OH_ArkUI_RenderNodeUtils_ClearChildren)
HOA_TRAMP(937, OH_ArkUI_RenderNodeUtils_ClearRenderNodeChildren)
HOA_TRAMP(938, OH_ArkUI_RenderNodeUtils_CreateBlurStyleOption)
HOA_TRAMP(939, OH_ArkUI_RenderNodeUtils_CreateCircleShapeOption)
HOA_TRAMP(940, OH_ArkUI_RenderNodeUtils_CreateColorAnimatableProperty)
HOA_TRAMP(941, OH_ArkUI_RenderNodeUtils_CreateColorProperty)
HOA_TRAMP(942, OH_ArkUI_RenderNodeUtils_CreateCommandPathOption)
HOA_TRAMP(943, OH_ArkUI_RenderNodeUtils_CreateContentModifier)
HOA_TRAMP(944, OH_ArkUI_RenderNodeUtils_CreateFloatAnimatableProperty)
HOA_TRAMP(945, OH_ArkUI_RenderNodeUtils_CreateFloatProperty)
HOA_TRAMP(946, OH_ArkUI_RenderNodeUtils_CreateNode)
HOA_TRAMP(947, OH_ArkUI_RenderNodeUtils_CreateNodeBorderColorOption)
HOA_TRAMP(948, OH_ArkUI_RenderNodeUtils_CreateNodeBorderRadiusOption)
HOA_TRAMP(949, OH_ArkUI_RenderNodeUtils_CreateNodeBorderStyleOption)
HOA_TRAMP(950, OH_ArkUI_RenderNodeUtils_CreateNodeBorderWidthOption)
HOA_TRAMP(951, OH_ArkUI_RenderNodeUtils_CreateRectShapeOption)
HOA_TRAMP(952, OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromCircleShape)
HOA_TRAMP(953, OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromCommandPath)
HOA_TRAMP(954, OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromOvalShape)
HOA_TRAMP(955, OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromRectShape)
HOA_TRAMP(956, OH_ArkUI_RenderNodeUtils_CreateRenderNodeClipOptionFromRoundRectShape)
HOA_TRAMP(957, OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromCircleShape)
HOA_TRAMP(958, OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromCommandPath)
HOA_TRAMP(959, OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromOvalShape)
HOA_TRAMP(960, OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromRectShape)
HOA_TRAMP(961, OH_ArkUI_RenderNodeUtils_CreateRenderNodeMaskOptionFromRoundRectShape)
HOA_TRAMP(962, OH_ArkUI_RenderNodeUtils_CreateRoundRectShapeOption)
HOA_TRAMP(963, OH_ArkUI_RenderNodeUtils_CreateVector2AnimatableProperty)
HOA_TRAMP(964, OH_ArkUI_RenderNodeUtils_CreateVector2Property)
HOA_TRAMP(965, OH_ArkUI_RenderNodeUtils_DisposeBlurStyleOption)
HOA_TRAMP(966, OH_ArkUI_RenderNodeUtils_DisposeCircleShapeOption)
HOA_TRAMP(967, OH_ArkUI_RenderNodeUtils_DisposeColorAnimatableProperty)
HOA_TRAMP(968, OH_ArkUI_RenderNodeUtils_DisposeColorProperty)
HOA_TRAMP(969, OH_ArkUI_RenderNodeUtils_DisposeCommandPathOption)
HOA_TRAMP(970, OH_ArkUI_RenderNodeUtils_DisposeContentModifier)
HOA_TRAMP(971, OH_ArkUI_RenderNodeUtils_DisposeFloatAnimatableProperty)
HOA_TRAMP(972, OH_ArkUI_RenderNodeUtils_DisposeFloatProperty)
HOA_TRAMP(973, OH_ArkUI_RenderNodeUtils_DisposeNode)
HOA_TRAMP(974, OH_ArkUI_RenderNodeUtils_DisposeNodeBorderColorOption)
HOA_TRAMP(975, OH_ArkUI_RenderNodeUtils_DisposeNodeBorderRadiusOption)
HOA_TRAMP(976, OH_ArkUI_RenderNodeUtils_DisposeNodeBorderStyleOption)
HOA_TRAMP(977, OH_ArkUI_RenderNodeUtils_DisposeNodeBorderWidthOption)
HOA_TRAMP(978, OH_ArkUI_RenderNodeUtils_DisposeRectShapeOption)
HOA_TRAMP(979, OH_ArkUI_RenderNodeUtils_DisposeRenderNodeClipOption)
HOA_TRAMP(980, OH_ArkUI_RenderNodeUtils_DisposeRenderNodeMaskOption)
HOA_TRAMP(981, OH_ArkUI_RenderNodeUtils_DisposeRoundRectShapeOption)
HOA_TRAMP(982, OH_ArkUI_RenderNodeUtils_DisposeVector2AnimatableProperty)
HOA_TRAMP(983, OH_ArkUI_RenderNodeUtils_DisposeVector2Property)
HOA_TRAMP(984, OH_ArkUI_RenderNodeUtils_GetBackgroundColor)
HOA_TRAMP(985, OH_ArkUI_RenderNodeUtils_GetBorderColor)
HOA_TRAMP(986, OH_ArkUI_RenderNodeUtils_GetBorderRadius)
HOA_TRAMP(987, OH_ArkUI_RenderNodeUtils_GetBorderStyle)
HOA_TRAMP(988, OH_ArkUI_RenderNodeUtils_GetBorderWidth)
HOA_TRAMP(989, OH_ArkUI_RenderNodeUtils_GetBounds)
HOA_TRAMP(990, OH_ArkUI_RenderNodeUtils_GetChild)
HOA_TRAMP(991, OH_ArkUI_RenderNodeUtils_GetChildren)
HOA_TRAMP(992, OH_ArkUI_RenderNodeUtils_GetChildrenCount)
HOA_TRAMP(993, OH_ArkUI_RenderNodeUtils_GetClipToBounds)
HOA_TRAMP(994, OH_ArkUI_RenderNodeUtils_GetClipToFrame)
HOA_TRAMP(995, OH_ArkUI_RenderNodeUtils_GetColorAnimatablePropertyValue)
HOA_TRAMP(996, OH_ArkUI_RenderNodeUtils_GetColorPropertyValue)
HOA_TRAMP(997, OH_ArkUI_RenderNodeUtils_GetFirstChild)
HOA_TRAMP(998, OH_ArkUI_RenderNodeUtils_GetFloatAnimatablePropertyValue)
HOA_TRAMP(999, OH_ArkUI_RenderNodeUtils_GetFloatPropertyValue)
HOA_TRAMP(1000, OH_ArkUI_RenderNodeUtils_GetNextSibling)
HOA_TRAMP(1001, OH_ArkUI_RenderNodeUtils_GetOpacity)
HOA_TRAMP(1002, OH_ArkUI_RenderNodeUtils_GetPivot)
HOA_TRAMP(1003, OH_ArkUI_RenderNodeUtils_GetPosition)
HOA_TRAMP(1004, OH_ArkUI_RenderNodeUtils_GetPreviousSibling)
HOA_TRAMP(1005, OH_ArkUI_RenderNodeUtils_GetRenderNode)
HOA_TRAMP(1006, OH_ArkUI_RenderNodeUtils_GetRotation)
HOA_TRAMP(1007, OH_ArkUI_RenderNodeUtils_GetScale)
HOA_TRAMP(1008, OH_ArkUI_RenderNodeUtils_GetShadowAlpha)
HOA_TRAMP(1009, OH_ArkUI_RenderNodeUtils_GetShadowColor)
HOA_TRAMP(1010, OH_ArkUI_RenderNodeUtils_GetShadowElevation)
HOA_TRAMP(1011, OH_ArkUI_RenderNodeUtils_GetShadowOffset)
HOA_TRAMP(1012, OH_ArkUI_RenderNodeUtils_GetShadowRadius)
HOA_TRAMP(1013, OH_ArkUI_RenderNodeUtils_GetSize)
HOA_TRAMP(1014, OH_ArkUI_RenderNodeUtils_GetTranslation)
HOA_TRAMP(1015, OH_ArkUI_RenderNodeUtils_GetVector2AnimatablePropertyValue)
HOA_TRAMP(1016, OH_ArkUI_RenderNodeUtils_GetVector2PropertyValue)
HOA_TRAMP(1017, OH_ArkUI_RenderNodeUtils_InsertChildAfter)
HOA_TRAMP(1018, OH_ArkUI_RenderNodeUtils_Invalidate)
HOA_TRAMP(1019, OH_ArkUI_RenderNodeUtils_RemoveChild)
HOA_TRAMP(1020, OH_ArkUI_RenderNodeUtils_RemoveRenderNode)
HOA_TRAMP(1021, OH_ArkUI_RenderNodeUtils_ResetBackgroundBlurOption)
HOA_TRAMP(1022, OH_ArkUI_RenderNodeUtils_ResetContentBlurOption)
HOA_TRAMP(1023, OH_ArkUI_RenderNodeUtils_ResetForegroundBlurOption)
HOA_TRAMP(1024, OH_ArkUI_RenderNodeUtils_SetBackgroundBlurOption)
HOA_TRAMP(1025, OH_ArkUI_RenderNodeUtils_SetBackgroundColor)
HOA_TRAMP(1026, OH_ArkUI_RenderNodeUtils_SetBlurStyleOptionRadius)
HOA_TRAMP(1027, OH_ArkUI_RenderNodeUtils_SetBorderColor)
HOA_TRAMP(1028, OH_ArkUI_RenderNodeUtils_SetBorderRadius)
HOA_TRAMP(1029, OH_ArkUI_RenderNodeUtils_SetBorderStyle)
HOA_TRAMP(1030, OH_ArkUI_RenderNodeUtils_SetBorderWidth)
HOA_TRAMP(1031, OH_ArkUI_RenderNodeUtils_SetBounds)
HOA_TRAMP(1032, OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionCenterX)
HOA_TRAMP(1033, OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionCenterY)
HOA_TRAMP(1034, OH_ArkUI_RenderNodeUtils_SetCircleShapeOptionRadius)
HOA_TRAMP(1035, OH_ArkUI_RenderNodeUtils_SetClip)
HOA_TRAMP(1036, OH_ArkUI_RenderNodeUtils_SetClipToBounds)
HOA_TRAMP(1037, OH_ArkUI_RenderNodeUtils_SetClipToFrame)
HOA_TRAMP(1038, OH_ArkUI_RenderNodeUtils_SetColorAnimatablePropertyValue)
HOA_TRAMP(1039, OH_ArkUI_RenderNodeUtils_SetColorPropertyValue)
HOA_TRAMP(1040, OH_ArkUI_RenderNodeUtils_SetCommandPathOptionCommands)
HOA_TRAMP(1041, OH_ArkUI_RenderNodeUtils_SetContentBlurOption)
HOA_TRAMP(1042, OH_ArkUI_RenderNodeUtils_SetContentModifierOnDraw)
HOA_TRAMP(1043, OH_ArkUI_RenderNodeUtils_SetDrawRegion)
HOA_TRAMP(1044, OH_ArkUI_RenderNodeUtils_SetFloatAnimatablePropertyValue)
HOA_TRAMP(1045, OH_ArkUI_RenderNodeUtils_SetFloatPropertyValue)
HOA_TRAMP(1046, OH_ArkUI_RenderNodeUtils_SetForegroundBlurOption)
HOA_TRAMP(1047, OH_ArkUI_RenderNodeUtils_SetMarkNodeGroup)
HOA_TRAMP(1048, OH_ArkUI_RenderNodeUtils_SetMask)
HOA_TRAMP(1049, OH_ArkUI_RenderNodeUtils_SetNodeBorderColorOptionEdgeColor)
HOA_TRAMP(1050, OH_ArkUI_RenderNodeUtils_SetNodeBorderRadiusOptionCornerRadius)
HOA_TRAMP(1051, OH_ArkUI_RenderNodeUtils_SetNodeBorderStyleOptionEdgeStyle)
HOA_TRAMP(1052, OH_ArkUI_RenderNodeUtils_SetNodeBorderWidthOptionEdgeWidth)
HOA_TRAMP(1053, OH_ArkUI_RenderNodeUtils_SetOpacity)
HOA_TRAMP(1054, OH_ArkUI_RenderNodeUtils_SetPivot)
HOA_TRAMP(1055, OH_ArkUI_RenderNodeUtils_SetPosition)
HOA_TRAMP(1056, OH_ArkUI_RenderNodeUtils_SetRectShapeOptionEdgeValue)
HOA_TRAMP(1057, OH_ArkUI_RenderNodeUtils_SetRectShapeOptionValue)
HOA_TRAMP(1058, OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionFillColor)
HOA_TRAMP(1059, OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionStrokeColor)
HOA_TRAMP(1060, OH_ArkUI_RenderNodeUtils_SetRenderNodeMaskOptionStrokeWidth)
HOA_TRAMP(1061, OH_ArkUI_RenderNodeUtils_SetRotation)
HOA_TRAMP(1062, OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionCornerXY)
HOA_TRAMP(1063, OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionEdgeValue)
HOA_TRAMP(1064, OH_ArkUI_RenderNodeUtils_SetRoundRectShapeOptionValue)
HOA_TRAMP(1065, OH_ArkUI_RenderNodeUtils_SetScale)
HOA_TRAMP(1066, OH_ArkUI_RenderNodeUtils_SetShadowAlpha)
HOA_TRAMP(1067, OH_ArkUI_RenderNodeUtils_SetShadowColor)
HOA_TRAMP(1068, OH_ArkUI_RenderNodeUtils_SetShadowElevation)
HOA_TRAMP(1069, OH_ArkUI_RenderNodeUtils_SetShadowOffset)
HOA_TRAMP(1070, OH_ArkUI_RenderNodeUtils_SetShadowRadius)
HOA_TRAMP(1071, OH_ArkUI_RenderNodeUtils_SetSize)
HOA_TRAMP(1072, OH_ArkUI_RenderNodeUtils_SetTransform)
HOA_TRAMP(1073, OH_ArkUI_RenderNodeUtils_SetTranslation)
HOA_TRAMP(1074, OH_ArkUI_RenderNodeUtils_SetVector2AnimatablePropertyValue)
HOA_TRAMP(1075, OH_ArkUI_RenderNodeUtils_SetVector2PropertyValue)
HOA_TRAMP(1076, OH_ArkUI_RotationGesture_GetAngle)
HOA_TRAMP(1077, OH_ArkUI_RunTaskInScope)
HOA_TRAMP(1078, OH_ArkUI_SelectedDragPreviewStyle_Create)
HOA_TRAMP(1079, OH_ArkUI_SelectedDragPreviewStyle_Dispose)
HOA_TRAMP(1080, OH_ArkUI_SelectedDragPreviewStyle_GetColor)
HOA_TRAMP(1081, OH_ArkUI_SelectedDragPreviewStyle_SetColor)
HOA_TRAMP(1082, OH_ArkUI_SelectionOptions_Create)
HOA_TRAMP(1083, OH_ArkUI_SelectionOptions_Dispose)
HOA_TRAMP(1084, OH_ArkUI_SelectionOptions_GetMenuPolicy)
HOA_TRAMP(1085, OH_ArkUI_SelectionOptions_SetMenuPolicy)
HOA_TRAMP(1086, OH_ArkUI_SendAccessibilityAsyncEvent)
HOA_TRAMP(1087, OH_ArkUI_SetArkUIGestureRecognizerDisposeNotify)
HOA_TRAMP(1088, OH_ArkUI_SetForceDarkConfig)
HOA_TRAMP(1089, OH_ArkUI_SetGestureRecognizerEnabled)
HOA_TRAMP(1090, OH_ArkUI_SetGestureRecognizerLimitFingerCount)
HOA_TRAMP(1091, OH_ArkUI_SetTouchTestDoneCallback)
HOA_TRAMP(1092, OH_ArkUI_ShadowOptions_Create)
HOA_TRAMP(1093, OH_ArkUI_ShadowOptions_Destroy)
HOA_TRAMP(1094, OH_ArkUI_ShadowOptions_GetColor)
HOA_TRAMP(1095, OH_ArkUI_ShadowOptions_GetFill)
HOA_TRAMP(1096, OH_ArkUI_ShadowOptions_GetOffsetX)
HOA_TRAMP(1097, OH_ArkUI_ShadowOptions_GetOffsetY)
HOA_TRAMP(1098, OH_ArkUI_ShadowOptions_GetRadius)
HOA_TRAMP(1099, OH_ArkUI_ShadowOptions_GetType)
HOA_TRAMP(1100, OH_ArkUI_ShadowOptions_SetColor)
HOA_TRAMP(1101, OH_ArkUI_ShadowOptions_SetFill)
HOA_TRAMP(1102, OH_ArkUI_ShadowOptions_SetOffsetX)
HOA_TRAMP(1103, OH_ArkUI_ShadowOptions_SetOffsetY)
HOA_TRAMP(1104, OH_ArkUI_ShadowOptions_SetRadius)
HOA_TRAMP(1105, OH_ArkUI_ShadowOptions_SetType)
HOA_TRAMP(1106, OH_ArkUI_ShowCounterConfig_Create)
HOA_TRAMP(1107, OH_ArkUI_ShowCounterConfig_Dispose)
HOA_TRAMP(1108, OH_ArkUI_ShowCounterConfig_GetCounterTextColor)
HOA_TRAMP(1109, OH_ArkUI_ShowCounterConfig_GetCounterTextOverflowColor)
HOA_TRAMP(1110, OH_ArkUI_ShowCounterConfig_SetCounterTextColor)
HOA_TRAMP(1111, OH_ArkUI_ShowCounterConfig_SetCounterTextOverflowColor)
HOA_TRAMP(1112, OH_ArkUI_SnapshotOptions_SetColorMode)
HOA_TRAMP(1113, OH_ArkUI_SnapshotOptions_SetDynamicRangeMode)
HOA_TRAMP(1114, OH_ArkUI_SnapshotOptions_SetScale)
HOA_TRAMP(1115, OH_ArkUI_SpanStyle_Create)
HOA_TRAMP(1116, OH_ArkUI_SpanStyle_Destroy)
HOA_TRAMP(1117, OH_ArkUI_SpanStyle_GetBackgroundColorStyle)
HOA_TRAMP(1118, OH_ArkUI_SpanStyle_GetBaselineOffsetStyle)
HOA_TRAMP(1119, OH_ArkUI_SpanStyle_GetCustomSpan)
HOA_TRAMP(1120, OH_ArkUI_SpanStyle_GetDecorationStyle)
HOA_TRAMP(1121, OH_ArkUI_SpanStyle_GetGestureStyle)
HOA_TRAMP(1122, OH_ArkUI_SpanStyle_GetImageAttachment)
HOA_TRAMP(1123, OH_ArkUI_SpanStyle_GetLength)
HOA_TRAMP(1124, OH_ArkUI_SpanStyle_GetLetterSpacingStyle)
HOA_TRAMP(1125, OH_ArkUI_SpanStyle_GetLineHeightStyle)
HOA_TRAMP(1126, OH_ArkUI_SpanStyle_GetLineSpacingStyle)
HOA_TRAMP(1127, OH_ArkUI_SpanStyle_GetParagraphStyle)
HOA_TRAMP(1128, OH_ArkUI_SpanStyle_GetStart)
HOA_TRAMP(1129, OH_ArkUI_SpanStyle_GetStyledKey)
HOA_TRAMP(1130, OH_ArkUI_SpanStyle_GetTextShadowStyle)
HOA_TRAMP(1131, OH_ArkUI_SpanStyle_GetTextStyle)
HOA_TRAMP(1132, OH_ArkUI_SpanStyle_GetUrlStyle)
HOA_TRAMP(1133, OH_ArkUI_SpanStyle_GetUserDataSpan)
HOA_TRAMP(1134, OH_ArkUI_SpanStyle_SetBackgroundColorStyle)
HOA_TRAMP(1135, OH_ArkUI_SpanStyle_SetBaselineOffsetStyle)
HOA_TRAMP(1136, OH_ArkUI_SpanStyle_SetCustomSpan)
HOA_TRAMP(1137, OH_ArkUI_SpanStyle_SetDecorationStyle)
HOA_TRAMP(1138, OH_ArkUI_SpanStyle_SetGestureStyle)
HOA_TRAMP(1139, OH_ArkUI_SpanStyle_SetImageAttachment)
HOA_TRAMP(1140, OH_ArkUI_SpanStyle_SetLength)
HOA_TRAMP(1141, OH_ArkUI_SpanStyle_SetLetterSpacingStyle)
HOA_TRAMP(1142, OH_ArkUI_SpanStyle_SetLineHeightStyle)
HOA_TRAMP(1143, OH_ArkUI_SpanStyle_SetLineSpacingStyle)
HOA_TRAMP(1144, OH_ArkUI_SpanStyle_SetParagraphStyle)
HOA_TRAMP(1145, OH_ArkUI_SpanStyle_SetStart)
HOA_TRAMP(1146, OH_ArkUI_SpanStyle_SetTextShadowStyle)
HOA_TRAMP(1147, OH_ArkUI_SpanStyle_SetTextStyle)
HOA_TRAMP(1148, OH_ArkUI_SpanStyle_SetUrlStyle)
HOA_TRAMP(1149, OH_ArkUI_SpanStyle_SetUserDataSpan)
HOA_TRAMP(1150, OH_ArkUI_StyledString_AddPlaceholder)
HOA_TRAMP(1151, OH_ArkUI_StyledString_AddText)
HOA_TRAMP(1152, OH_ArkUI_StyledString_Create)
HOA_TRAMP(1153, OH_ArkUI_StyledString_CreateTypography)
HOA_TRAMP(1154, OH_ArkUI_StyledString_Descriptor_AppendStyledString)
HOA_TRAMP(1155, OH_ArkUI_StyledString_Descriptor_ClearStyles)
HOA_TRAMP(1156, OH_ArkUI_StyledString_Descriptor_Create)
HOA_TRAMP(1157, OH_ArkUI_StyledString_Descriptor_CreateWithCustomSpan)
HOA_TRAMP(1158, OH_ArkUI_StyledString_Descriptor_CreateWithImageAttachment)
HOA_TRAMP(1159, OH_ArkUI_StyledString_Descriptor_CreateWithString)
HOA_TRAMP(1160, OH_ArkUI_StyledString_Descriptor_Destroy)
HOA_TRAMP(1161, OH_ArkUI_StyledString_Descriptor_FromHtml)
HOA_TRAMP(1162, OH_ArkUI_StyledString_Descriptor_GetLength)
HOA_TRAMP(1163, OH_ArkUI_StyledString_Descriptor_GetString)
HOA_TRAMP(1164, OH_ArkUI_StyledString_Descriptor_GetStyles)
HOA_TRAMP(1165, OH_ArkUI_StyledString_Descriptor_InsertString)
HOA_TRAMP(1166, OH_ArkUI_StyledString_Descriptor_InsertStyledString)
HOA_TRAMP(1167, OH_ArkUI_StyledString_Descriptor_InvalidateCustomSpan)
HOA_TRAMP(1168, OH_ArkUI_StyledString_Descriptor_IsEqual)
HOA_TRAMP(1169, OH_ArkUI_StyledString_Descriptor_RemoveString)
HOA_TRAMP(1170, OH_ArkUI_StyledString_Descriptor_RemoveStyle)
HOA_TRAMP(1171, OH_ArkUI_StyledString_Descriptor_ReplaceString)
HOA_TRAMP(1172, OH_ArkUI_StyledString_Descriptor_ReplaceStyle)
HOA_TRAMP(1173, OH_ArkUI_StyledString_Descriptor_ReplaceStyledString)
HOA_TRAMP(1174, OH_ArkUI_StyledString_Descriptor_SetStyle)
HOA_TRAMP(1175, OH_ArkUI_StyledString_Descriptor_SubStyledString)
HOA_TRAMP(1176, OH_ArkUI_StyledString_Destroy)
HOA_TRAMP(1177, OH_ArkUI_StyledString_PopTextStyle)
HOA_TRAMP(1178, OH_ArkUI_StyledString_PushTextStyle)
HOA_TRAMP(1179, OH_ArkUI_SurfaceCallback_Create)
HOA_TRAMP(1180, OH_ArkUI_SurfaceCallback_Dispose)
HOA_TRAMP(1181, OH_ArkUI_SurfaceCallback_SetSurfaceChangedEvent)
HOA_TRAMP(1182, OH_ArkUI_SurfaceCallback_SetSurfaceCreatedEvent)
HOA_TRAMP(1183, OH_ArkUI_SurfaceCallback_SetSurfaceDestroyedEvent)
HOA_TRAMP(1184, OH_ArkUI_SurfaceCallback_SetSurfaceHideEvent)
HOA_TRAMP(1185, OH_ArkUI_SurfaceCallback_SetSurfaceShowEvent)
HOA_TRAMP(1186, OH_ArkUI_SurfaceHolder_AddSurfaceCallback)
HOA_TRAMP(1187, OH_ArkUI_SurfaceHolder_Create)
HOA_TRAMP(1188, OH_ArkUI_SurfaceHolder_Dispose)
HOA_TRAMP(1189, OH_ArkUI_SurfaceHolder_GetUserData)
HOA_TRAMP(1190, OH_ArkUI_SurfaceHolder_RemoveSurfaceCallback)
HOA_TRAMP(1191, OH_ArkUI_SurfaceHolder_SetSurfaceConfig)
HOA_TRAMP(1192, OH_ArkUI_SurfaceHolder_SetUserData)
HOA_TRAMP(1193, OH_ArkUI_SwipeGesture_GetAngle)
HOA_TRAMP(1194, OH_ArkUI_SwipeGesture_GetVelocity)
HOA_TRAMP(1195, OH_ArkUI_SwiperArrowStyle_Create)
HOA_TRAMP(1196, OH_ArkUI_SwiperArrowStyle_Destroy)
HOA_TRAMP(1197, OH_ArkUI_SwiperArrowStyle_GetArrowColor)
HOA_TRAMP(1198, OH_ArkUI_SwiperArrowStyle_GetArrowSize)
HOA_TRAMP(1199, OH_ArkUI_SwiperArrowStyle_GetBackgroundColor)
HOA_TRAMP(1200, OH_ArkUI_SwiperArrowStyle_GetBackgroundSize)
HOA_TRAMP(1201, OH_ArkUI_SwiperArrowStyle_GetShowBackground)
HOA_TRAMP(1202, OH_ArkUI_SwiperArrowStyle_GetShowSidebarMiddle)
HOA_TRAMP(1203, OH_ArkUI_SwiperArrowStyle_SetArrowColor)
HOA_TRAMP(1204, OH_ArkUI_SwiperArrowStyle_SetArrowSize)
HOA_TRAMP(1205, OH_ArkUI_SwiperArrowStyle_SetBackgroundColor)
HOA_TRAMP(1206, OH_ArkUI_SwiperArrowStyle_SetBackgroundSize)
HOA_TRAMP(1207, OH_ArkUI_SwiperArrowStyle_SetShowBackground)
HOA_TRAMP(1208, OH_ArkUI_SwiperArrowStyle_SetShowSidebarMiddle)
HOA_TRAMP(1209, OH_ArkUI_SwiperDigitIndicator_Create)
HOA_TRAMP(1210, OH_ArkUI_SwiperDigitIndicator_Destroy)
HOA_TRAMP(1211, OH_ArkUI_SwiperDigitIndicator_GetBottomPosition)
HOA_TRAMP(1212, OH_ArkUI_SwiperDigitIndicator_GetEndPosition)
HOA_TRAMP(1213, OH_ArkUI_SwiperDigitIndicator_GetFontColor)
HOA_TRAMP(1214, OH_ArkUI_SwiperDigitIndicator_GetFontSize)
HOA_TRAMP(1215, OH_ArkUI_SwiperDigitIndicator_GetFontWeight)
HOA_TRAMP(1216, OH_ArkUI_SwiperDigitIndicator_GetIgnoreSizeOfBottom)
HOA_TRAMP(1217, OH_ArkUI_SwiperDigitIndicator_GetSelectedFontColor)
HOA_TRAMP(1218, OH_ArkUI_SwiperDigitIndicator_GetSelectedFontSize)
HOA_TRAMP(1219, OH_ArkUI_SwiperDigitIndicator_GetSelectedFontWeight)
HOA_TRAMP(1220, OH_ArkUI_SwiperDigitIndicator_GetStartPosition)
HOA_TRAMP(1221, OH_ArkUI_SwiperDigitIndicator_GetTopPosition)
HOA_TRAMP(1222, OH_ArkUI_SwiperDigitIndicator_SetBottomPosition)
HOA_TRAMP(1223, OH_ArkUI_SwiperDigitIndicator_SetEndPosition)
HOA_TRAMP(1224, OH_ArkUI_SwiperDigitIndicator_SetFontColor)
HOA_TRAMP(1225, OH_ArkUI_SwiperDigitIndicator_SetFontSize)
HOA_TRAMP(1226, OH_ArkUI_SwiperDigitIndicator_SetFontWeight)
HOA_TRAMP(1227, OH_ArkUI_SwiperDigitIndicator_SetIgnoreSizeOfBottom)
HOA_TRAMP(1228, OH_ArkUI_SwiperDigitIndicator_SetSelectedFontColor)
HOA_TRAMP(1229, OH_ArkUI_SwiperDigitIndicator_SetSelectedFontSize)
HOA_TRAMP(1230, OH_ArkUI_SwiperDigitIndicator_SetSelectedFontWeight)
HOA_TRAMP(1231, OH_ArkUI_SwiperDigitIndicator_SetStartPosition)
HOA_TRAMP(1232, OH_ArkUI_SwiperDigitIndicator_SetTopPosition)
HOA_TRAMP(1233, OH_ArkUI_SwiperIndicator_Create)
HOA_TRAMP(1234, OH_ArkUI_SwiperIndicator_Dispose)
HOA_TRAMP(1235, OH_ArkUI_SwiperIndicator_GetBottomPosition)
HOA_TRAMP(1236, OH_ArkUI_SwiperIndicator_GetColor)
HOA_TRAMP(1237, OH_ArkUI_SwiperIndicator_GetEndPosition)
HOA_TRAMP(1238, OH_ArkUI_SwiperIndicator_GetIgnoreSizeOfBottom)
HOA_TRAMP(1239, OH_ArkUI_SwiperIndicator_GetItemHeight)
HOA_TRAMP(1240, OH_ArkUI_SwiperIndicator_GetItemWidth)
HOA_TRAMP(1241, OH_ArkUI_SwiperIndicator_GetMask)
HOA_TRAMP(1242, OH_ArkUI_SwiperIndicator_GetMaxDisplayCount)
HOA_TRAMP(1243, OH_ArkUI_SwiperIndicator_GetSelectedColor)
HOA_TRAMP(1244, OH_ArkUI_SwiperIndicator_GetSelectedItemHeight)
HOA_TRAMP(1245, OH_ArkUI_SwiperIndicator_GetSelectedItemWidth)
HOA_TRAMP(1246, OH_ArkUI_SwiperIndicator_GetSpace)
HOA_TRAMP(1247, OH_ArkUI_SwiperIndicator_GetStartPosition)
HOA_TRAMP(1248, OH_ArkUI_SwiperIndicator_GetTopPosition)
HOA_TRAMP(1249, OH_ArkUI_SwiperIndicator_SetBottomPosition)
HOA_TRAMP(1250, OH_ArkUI_SwiperIndicator_SetColor)
HOA_TRAMP(1251, OH_ArkUI_SwiperIndicator_SetEndPosition)
HOA_TRAMP(1252, OH_ArkUI_SwiperIndicator_SetIgnoreSizeOfBottom)
HOA_TRAMP(1253, OH_ArkUI_SwiperIndicator_SetItemHeight)
HOA_TRAMP(1254, OH_ArkUI_SwiperIndicator_SetItemWidth)
HOA_TRAMP(1255, OH_ArkUI_SwiperIndicator_SetMask)
HOA_TRAMP(1256, OH_ArkUI_SwiperIndicator_SetMaxDisplayCount)
HOA_TRAMP(1257, OH_ArkUI_SwiperIndicator_SetSelectedColor)
HOA_TRAMP(1258, OH_ArkUI_SwiperIndicator_SetSelectedItemHeight)
HOA_TRAMP(1259, OH_ArkUI_SwiperIndicator_SetSelectedItemWidth)
HOA_TRAMP(1260, OH_ArkUI_SwiperIndicator_SetSpace)
HOA_TRAMP(1261, OH_ArkUI_SwiperIndicator_SetStartPosition)
HOA_TRAMP(1262, OH_ArkUI_SwiperIndicator_SetTopPosition)
HOA_TRAMP(1263, OH_ArkUI_Swiper_FakeDragBy)
HOA_TRAMP(1264, OH_ArkUI_Swiper_FinishAnimation)
HOA_TRAMP(1265, OH_ArkUI_Swiper_IsFakeDragging)
HOA_TRAMP(1266, OH_ArkUI_Swiper_ShowNext)
HOA_TRAMP(1267, OH_ArkUI_Swiper_ShowPrevious)
HOA_TRAMP(1268, OH_ArkUI_Swiper_StartFakeDrag)
HOA_TRAMP(1269, OH_ArkUI_Swiper_StopFakeDrag)
HOA_TRAMP(1270, OH_ArkUI_SystemFontStyleEvent_GetFontSizeScale)
HOA_TRAMP(1271, OH_ArkUI_SystemFontStyleEvent_GetFontWeightScale)
HOA_TRAMP(1272, OH_ArkUI_TextCascadePickerRangeContentArray_Create)
HOA_TRAMP(1273, OH_ArkUI_TextCascadePickerRangeContentArray_Destroy)
HOA_TRAMP(1274, OH_ArkUI_TextCascadePickerRangeContentArray_SetChildAtIndex)
HOA_TRAMP(1275, OH_ArkUI_TextCascadePickerRangeContentArray_SetTextAtIndex)
HOA_TRAMP(1276, OH_ArkUI_TextContentBaseController_Create)
HOA_TRAMP(1277, OH_ArkUI_TextContentBaseController_DeleteBackward)
HOA_TRAMP(1278, OH_ArkUI_TextContentBaseController_Dispose)
HOA_TRAMP(1279, OH_ArkUI_TextContentBaseController_ScrollToVisible)
HOA_TRAMP(1280, OH_ArkUI_TextController_Create)
HOA_TRAMP(1281, OH_ArkUI_TextController_Destroy)
HOA_TRAMP(1282, OH_ArkUI_TextController_SetStyledString)
HOA_TRAMP(1283, OH_ArkUI_TextDataDetectorConfig_Create)
HOA_TRAMP(1284, OH_ArkUI_TextDataDetectorConfig_Destroy)
HOA_TRAMP(1285, OH_ArkUI_TextDataDetectorConfig_GetColor)
HOA_TRAMP(1286, OH_ArkUI_TextDataDetectorConfig_GetDecorationStyleOptions)
HOA_TRAMP(1287, OH_ArkUI_TextDataDetectorConfig_GetEnablePreviewMenu)
HOA_TRAMP(1288, OH_ArkUI_TextDataDetectorConfig_GetTypes)
HOA_TRAMP(1289, OH_ArkUI_TextDataDetectorConfig_RegisterOnDetectResultUpdateCallback)
HOA_TRAMP(1290, OH_ArkUI_TextDataDetectorConfig_SetColor)
HOA_TRAMP(1291, OH_ArkUI_TextDataDetectorConfig_SetDecorationStyleOptions)
HOA_TRAMP(1292, OH_ArkUI_TextDataDetectorConfig_SetEnablePreviewMenu)
HOA_TRAMP(1293, OH_ArkUI_TextDataDetectorConfig_SetTypes)
HOA_TRAMP(1294, OH_ArkUI_TextEditMenuOptions_Create)
HOA_TRAMP(1295, OH_ArkUI_TextEditMenuOptions_Dispose)
HOA_TRAMP(1296, OH_ArkUI_TextEditMenuOptions_RegisterOnCreateMenuCallback)
HOA_TRAMP(1297, OH_ArkUI_TextEditMenuOptions_RegisterOnMenuItemClickCallback)
HOA_TRAMP(1298, OH_ArkUI_TextEditMenuOptions_RegisterOnPrepareMenuCallback)
HOA_TRAMP(1299, OH_ArkUI_TextEditorChangeEvent_GetPreviewStyledString)
HOA_TRAMP(1300, OH_ArkUI_TextEditorChangeEvent_GetRangeBefore)
HOA_TRAMP(1301, OH_ArkUI_TextEditorChangeEvent_GetReplacementStyledString)
HOA_TRAMP(1302, OH_ArkUI_TextEditorParagraphStyle_Create)
HOA_TRAMP(1303, OH_ArkUI_TextEditorParagraphStyle_Destroy)
HOA_TRAMP(1304, OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginHeight)
HOA_TRAMP(1305, OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginPixelMap)
HOA_TRAMP(1306, OH_ArkUI_TextEditorParagraphStyle_GetLeadingMarginWidth)
HOA_TRAMP(1307, OH_ArkUI_TextEditorParagraphStyle_GetLineBreakStrategy)
HOA_TRAMP(1308, OH_ArkUI_TextEditorParagraphStyle_GetParagraphSpacing)
HOA_TRAMP(1309, OH_ArkUI_TextEditorParagraphStyle_GetTextAlign)
HOA_TRAMP(1310, OH_ArkUI_TextEditorParagraphStyle_GetTextDirection)
HOA_TRAMP(1311, OH_ArkUI_TextEditorParagraphStyle_GetTextVerticalAlign)
HOA_TRAMP(1312, OH_ArkUI_TextEditorParagraphStyle_GetWordBreak)
HOA_TRAMP(1313, OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginHeight)
HOA_TRAMP(1314, OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginPixelMap)
HOA_TRAMP(1315, OH_ArkUI_TextEditorParagraphStyle_SetLeadingMarginWidth)
HOA_TRAMP(1316, OH_ArkUI_TextEditorParagraphStyle_SetLineBreakStrategy)
HOA_TRAMP(1317, OH_ArkUI_TextEditorParagraphStyle_SetParagraphSpacing)
HOA_TRAMP(1318, OH_ArkUI_TextEditorParagraphStyle_SetTextAlign)
HOA_TRAMP(1319, OH_ArkUI_TextEditorParagraphStyle_SetTextDirection)
HOA_TRAMP(1320, OH_ArkUI_TextEditorParagraphStyle_SetTextVerticalAlign)
HOA_TRAMP(1321, OH_ArkUI_TextEditorParagraphStyle_SetWordBreak)
HOA_TRAMP(1322, OH_ArkUI_TextEditorPlaceholderOptions_Create)
HOA_TRAMP(1323, OH_ArkUI_TextEditorPlaceholderOptions_Destroy)
HOA_TRAMP(1324, OH_ArkUI_TextEditorPlaceholderOptions_GetFontColor)
HOA_TRAMP(1325, OH_ArkUI_TextEditorPlaceholderOptions_GetFontFamily)
HOA_TRAMP(1326, OH_ArkUI_TextEditorPlaceholderOptions_GetFontSize)
HOA_TRAMP(1327, OH_ArkUI_TextEditorPlaceholderOptions_GetFontStyle)
HOA_TRAMP(1328, OH_ArkUI_TextEditorPlaceholderOptions_GetFontWeight)
HOA_TRAMP(1329, OH_ArkUI_TextEditorPlaceholderOptions_GetValue)
HOA_TRAMP(1330, OH_ArkUI_TextEditorPlaceholderOptions_SetFontColor)
HOA_TRAMP(1331, OH_ArkUI_TextEditorPlaceholderOptions_SetFontFamily)
HOA_TRAMP(1332, OH_ArkUI_TextEditorPlaceholderOptions_SetFontSize)
HOA_TRAMP(1333, OH_ArkUI_TextEditorPlaceholderOptions_SetFontStyle)
HOA_TRAMP(1334, OH_ArkUI_TextEditorPlaceholderOptions_SetFontWeight)
HOA_TRAMP(1335, OH_ArkUI_TextEditorPlaceholderOptions_SetValue)
HOA_TRAMP(1336, OH_ArkUI_TextEditorSelectionMenuOptions_Create)
HOA_TRAMP(1337, OH_ArkUI_TextEditorSelectionMenuOptions_Destroy)
HOA_TRAMP(1338, OH_ArkUI_TextEditorSelectionMenuOptions_GetContentNode)
HOA_TRAMP(1339, OH_ArkUI_TextEditorSelectionMenuOptions_GetHapticFeedbackMode)
HOA_TRAMP(1340, OH_ArkUI_TextEditorSelectionMenuOptions_GetMenuType)
HOA_TRAMP(1341, OH_ArkUI_TextEditorSelectionMenuOptions_GetResponseType)
HOA_TRAMP(1342, OH_ArkUI_TextEditorSelectionMenuOptions_GetSpanType)
HOA_TRAMP(1343, OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuAppearCallback)
HOA_TRAMP(1344, OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuDisappearCallback)
HOA_TRAMP(1345, OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuHideCallback)
HOA_TRAMP(1346, OH_ArkUI_TextEditorSelectionMenuOptions_RegisterOnMenuShowCallback)
HOA_TRAMP(1347, OH_ArkUI_TextEditorSelectionMenuOptions_SetContentNode)
HOA_TRAMP(1348, OH_ArkUI_TextEditorSelectionMenuOptions_SetHapticFeedbackMode)
HOA_TRAMP(1349, OH_ArkUI_TextEditorSelectionMenuOptions_SetMenuType)
HOA_TRAMP(1350, OH_ArkUI_TextEditorSelectionMenuOptions_SetResponseType)
HOA_TRAMP(1351, OH_ArkUI_TextEditorSelectionMenuOptions_SetSpanType)
HOA_TRAMP(1352, OH_ArkUI_TextEditorStyledStringController_CloseSelectionMenu)
HOA_TRAMP(1353, OH_ArkUI_TextEditorStyledStringController_Create)
HOA_TRAMP(1354, OH_ArkUI_TextEditorStyledStringController_DeleteBackward)
HOA_TRAMP(1355, OH_ArkUI_TextEditorStyledStringController_Destroy)
HOA_TRAMP(1356, OH_ArkUI_TextEditorStyledStringController_GetCaretOffset)
HOA_TRAMP(1357, OH_ArkUI_TextEditorStyledStringController_GetCaretRect)
HOA_TRAMP(1358, OH_ArkUI_TextEditorStyledStringController_GetPreviewText)
HOA_TRAMP(1359, OH_ArkUI_TextEditorStyledStringController_GetSelection)
HOA_TRAMP(1360, OH_ArkUI_TextEditorStyledStringController_GetStyledString)
HOA_TRAMP(1361, OH_ArkUI_TextEditorStyledStringController_GetTypingStyle)
HOA_TRAMP(1362, OH_ArkUI_TextEditorStyledStringController_IsEditing)
HOA_TRAMP(1363, OH_ArkUI_TextEditorStyledStringController_ScrollToVisible)
HOA_TRAMP(1364, OH_ArkUI_TextEditorStyledStringController_SetCaretOffset)
HOA_TRAMP(1365, OH_ArkUI_TextEditorStyledStringController_SetSelection)
HOA_TRAMP(1366, OH_ArkUI_TextEditorStyledStringController_SetStyledPlaceholder)
HOA_TRAMP(1367, OH_ArkUI_TextEditorStyledStringController_SetStyledString)
HOA_TRAMP(1368, OH_ArkUI_TextEditorStyledStringController_SetTypingParagraphStyle)
HOA_TRAMP(1369, OH_ArkUI_TextEditorStyledStringController_SetTypingStyle)
HOA_TRAMP(1370, OH_ArkUI_TextEditorStyledStringController_StopEditing)
HOA_TRAMP(1371, OH_ArkUI_TextEditorTextStyle_Create)
HOA_TRAMP(1372, OH_ArkUI_TextEditorTextStyle_Destroy)
HOA_TRAMP(1373, OH_ArkUI_TextEditorTextStyle_GetDecoration)
HOA_TRAMP(1374, OH_ArkUI_TextEditorTextStyle_GetFontColor)
HOA_TRAMP(1375, OH_ArkUI_TextEditorTextStyle_GetFontFamily)
HOA_TRAMP(1376, OH_ArkUI_TextEditorTextStyle_GetFontFeature)
HOA_TRAMP(1377, OH_ArkUI_TextEditorTextStyle_GetFontSize)
HOA_TRAMP(1378, OH_ArkUI_TextEditorTextStyle_GetFontStyle)
HOA_TRAMP(1379, OH_ArkUI_TextEditorTextStyle_GetFontWeight)
HOA_TRAMP(1380, OH_ArkUI_TextEditorTextStyle_GetHalfLeading)
HOA_TRAMP(1381, OH_ArkUI_TextEditorTextStyle_GetLetterSpacing)
HOA_TRAMP(1382, OH_ArkUI_TextEditorTextStyle_GetLineHeight)
HOA_TRAMP(1383, OH_ArkUI_TextEditorTextStyle_GetTextBackgroundColor)
HOA_TRAMP(1384, OH_ArkUI_TextEditorTextStyle_GetTextBackgroundRadius)
HOA_TRAMP(1385, OH_ArkUI_TextEditorTextStyle_GetTextShadows)
HOA_TRAMP(1386, OH_ArkUI_TextEditorTextStyle_SetDecoration)
HOA_TRAMP(1387, OH_ArkUI_TextEditorTextStyle_SetFontColor)
HOA_TRAMP(1388, OH_ArkUI_TextEditorTextStyle_SetFontFamily)
HOA_TRAMP(1389, OH_ArkUI_TextEditorTextStyle_SetFontFeature)
HOA_TRAMP(1390, OH_ArkUI_TextEditorTextStyle_SetFontSize)
HOA_TRAMP(1391, OH_ArkUI_TextEditorTextStyle_SetFontStyle)
HOA_TRAMP(1392, OH_ArkUI_TextEditorTextStyle_SetFontWeight)
HOA_TRAMP(1393, OH_ArkUI_TextEditorTextStyle_SetHalfLeading)
HOA_TRAMP(1394, OH_ArkUI_TextEditorTextStyle_SetLetterSpacing)
HOA_TRAMP(1395, OH_ArkUI_TextEditorTextStyle_SetLineHeight)
HOA_TRAMP(1396, OH_ArkUI_TextEditorTextStyle_SetTextBackgroundColor)
HOA_TRAMP(1397, OH_ArkUI_TextEditorTextStyle_SetTextBackgroundRadius)
HOA_TRAMP(1398, OH_ArkUI_TextEditorTextStyle_SetTextShadows)
HOA_TRAMP(1399, OH_ArkUI_TextLayoutManager_Dispose)
HOA_TRAMP(1400, OH_ArkUI_TextLayoutManager_GetCharacterPositionAtCoordinate)
HOA_TRAMP(1401, OH_ArkUI_TextLayoutManager_GetCharacterRangeForGlyphRange)
HOA_TRAMP(1402, OH_ArkUI_TextLayoutManager_GetGlyphPositionAtCoordinate)
HOA_TRAMP(1403, OH_ArkUI_TextLayoutManager_GetGlyphRangeForCharacterRange)
HOA_TRAMP(1404, OH_ArkUI_TextLayoutManager_GetLineCount)
HOA_TRAMP(1405, OH_ArkUI_TextLayoutManager_GetLineMetrics)
HOA_TRAMP(1406, OH_ArkUI_TextLayoutManager_GetRectsForRange)
HOA_TRAMP(1407, OH_ArkUI_TextMarqueeOptions_Create)
HOA_TRAMP(1408, OH_ArkUI_TextMarqueeOptions_Dispose)
HOA_TRAMP(1409, OH_ArkUI_TextMarqueeOptions_GetDelay)
HOA_TRAMP(1410, OH_ArkUI_TextMarqueeOptions_GetFadeout)
HOA_TRAMP(1411, OH_ArkUI_TextMarqueeOptions_GetFromStart)
HOA_TRAMP(1412, OH_ArkUI_TextMarqueeOptions_GetLoop)
HOA_TRAMP(1413, OH_ArkUI_TextMarqueeOptions_GetSpacing)
HOA_TRAMP(1414, OH_ArkUI_TextMarqueeOptions_GetStart)
HOA_TRAMP(1415, OH_ArkUI_TextMarqueeOptions_GetStartPolicy)
HOA_TRAMP(1416, OH_ArkUI_TextMarqueeOptions_GetStep)
HOA_TRAMP(1417, OH_ArkUI_TextMarqueeOptions_GetUpdatePolicy)
HOA_TRAMP(1418, OH_ArkUI_TextMarqueeOptions_SetDelay)
HOA_TRAMP(1419, OH_ArkUI_TextMarqueeOptions_SetFadeout)
HOA_TRAMP(1420, OH_ArkUI_TextMarqueeOptions_SetFromStart)
HOA_TRAMP(1421, OH_ArkUI_TextMarqueeOptions_SetLoop)
HOA_TRAMP(1422, OH_ArkUI_TextMarqueeOptions_SetSpacing)
HOA_TRAMP(1423, OH_ArkUI_TextMarqueeOptions_SetStart)
HOA_TRAMP(1424, OH_ArkUI_TextMarqueeOptions_SetStartPolicy)
HOA_TRAMP(1425, OH_ArkUI_TextMarqueeOptions_SetStep)
HOA_TRAMP(1426, OH_ArkUI_TextMarqueeOptions_SetUpdatePolicy)
HOA_TRAMP(1427, OH_ArkUI_TextMenuItemArray_Clear)
HOA_TRAMP(1428, OH_ArkUI_TextMenuItemArray_Erase)
HOA_TRAMP(1429, OH_ArkUI_TextMenuItemArray_GetItem)
HOA_TRAMP(1430, OH_ArkUI_TextMenuItemArray_GetSize)
HOA_TRAMP(1431, OH_ArkUI_TextMenuItemArray_Insert)
HOA_TRAMP(1432, OH_ArkUI_TextMenuItem_Create)
HOA_TRAMP(1433, OH_ArkUI_TextMenuItem_Dispose)
HOA_TRAMP(1434, OH_ArkUI_TextMenuItem_GetContent)
HOA_TRAMP(1435, OH_ArkUI_TextMenuItem_GetIcon)
HOA_TRAMP(1436, OH_ArkUI_TextMenuItem_GetId)
HOA_TRAMP(1437, OH_ArkUI_TextMenuItem_GetLabelInfo)
HOA_TRAMP(1438, OH_ArkUI_TextMenuItem_SetContent)
HOA_TRAMP(1439, OH_ArkUI_TextMenuItem_SetIcon)
HOA_TRAMP(1440, OH_ArkUI_TextMenuItem_SetId)
HOA_TRAMP(1441, OH_ArkUI_TextMenuItem_SetLabelInfo)
HOA_TRAMP(1442, OH_ArkUI_TextPickerRangeContentArray_Create)
HOA_TRAMP(1443, OH_ArkUI_TextPickerRangeContentArray_Destroy)
HOA_TRAMP(1444, OH_ArkUI_TextPickerRangeContentArray_SetIconAtIndex)
HOA_TRAMP(1445, OH_ArkUI_TextPickerRangeContentArray_SetTextAtIndex)
HOA_TRAMP(1446, OH_ArkUI_TextSelectionMenuOptions_Create)
HOA_TRAMP(1447, OH_ArkUI_TextSelectionMenuOptions_Dispose)
HOA_TRAMP(1448, OH_ArkUI_TextSelectionMenuOptions_GetContentNode)
HOA_TRAMP(1449, OH_ArkUI_TextSelectionMenuOptions_GetHapticFeedbackMode)
HOA_TRAMP(1450, OH_ArkUI_TextSelectionMenuOptions_GetResponseType)
HOA_TRAMP(1451, OH_ArkUI_TextSelectionMenuOptions_GetSpanType)
HOA_TRAMP(1452, OH_ArkUI_TextSelectionMenuOptions_RegisterOnMenuHideCallback)
HOA_TRAMP(1453, OH_ArkUI_TextSelectionMenuOptions_RegisterOnMenuShowCallback)
HOA_TRAMP(1454, OH_ArkUI_TextSelectionMenuOptions_SetContentNode)
HOA_TRAMP(1455, OH_ArkUI_TextSelectionMenuOptions_SetHapticFeedbackMode)
HOA_TRAMP(1456, OH_ArkUI_TextSelectionMenuOptions_SetResponseType)
HOA_TRAMP(1457, OH_ArkUI_TextSelectionMenuOptions_SetSpanType)
HOA_TRAMP(1458, OH_ArkUI_TextShadowStyle_Create)
HOA_TRAMP(1459, OH_ArkUI_TextShadowStyle_Destroy)
HOA_TRAMP(1460, OH_ArkUI_TextShadowStyle_GetTextShadow)
HOA_TRAMP(1461, OH_ArkUI_TextShadowStyle_SetTextShadow)
HOA_TRAMP(1462, OH_ArkUI_TextStyle_Create)
HOA_TRAMP(1463, OH_ArkUI_TextStyle_Destroy)
HOA_TRAMP(1464, OH_ArkUI_TextStyle_GetFontColor)
HOA_TRAMP(1465, OH_ArkUI_TextStyle_GetFontFamily)
HOA_TRAMP(1466, OH_ArkUI_TextStyle_GetFontSize)
HOA_TRAMP(1467, OH_ArkUI_TextStyle_GetFontStyle)
HOA_TRAMP(1468, OH_ArkUI_TextStyle_GetFontWeight)
HOA_TRAMP(1469, OH_ArkUI_TextStyle_GetStrokeColor)
HOA_TRAMP(1470, OH_ArkUI_TextStyle_GetStrokeWidth)
HOA_TRAMP(1471, OH_ArkUI_TextStyle_GetSuperscript)
HOA_TRAMP(1472, OH_ArkUI_TextStyle_SetFontColor)
HOA_TRAMP(1473, OH_ArkUI_TextStyle_SetFontFamily)
HOA_TRAMP(1474, OH_ArkUI_TextStyle_SetFontSize)
HOA_TRAMP(1475, OH_ArkUI_TextStyle_SetFontStyle)
HOA_TRAMP(1476, OH_ArkUI_TextStyle_SetFontWeight)
HOA_TRAMP(1477, OH_ArkUI_TextStyle_SetStrokeColor)
HOA_TRAMP(1478, OH_ArkUI_TextStyle_SetStrokeWidth)
HOA_TRAMP(1479, OH_ArkUI_TextStyle_SetSuperscript)
HOA_TRAMP(1480, OH_ArkUI_TouchRecognizer_CancelTouch)
HOA_TRAMP(1481, OH_ArkUI_TouchRecognizer_GetNodeHandle)
HOA_TRAMP(1482, OH_ArkUI_TouchRecognizer_IsHostBelongsTo)
HOA_TRAMP(1483, OH_ArkUI_TouchTestInfoItem_GetChildId)
HOA_TRAMP(1484, OH_ArkUI_TouchTestInfoItem_GetChildRect)
HOA_TRAMP(1485, OH_ArkUI_TouchTestInfoItem_GetWindowX)
HOA_TRAMP(1486, OH_ArkUI_TouchTestInfoItem_GetWindowY)
HOA_TRAMP(1487, OH_ArkUI_TouchTestInfoItem_GetX)
HOA_TRAMP(1488, OH_ArkUI_TouchTestInfoItem_GetXRelativeToParent)
HOA_TRAMP(1489, OH_ArkUI_TouchTestInfoItem_GetY)
HOA_TRAMP(1490, OH_ArkUI_TouchTestInfoItem_GetYRelativeToParent)
HOA_TRAMP(1491, OH_ArkUI_TouchTestInfo_GetTouchTestInfoList)
HOA_TRAMP(1492, OH_ArkUI_TouchTestInfo_SetTouchResultId)
HOA_TRAMP(1493, OH_ArkUI_TouchTestInfo_SetTouchResultStrategy)
HOA_TRAMP(1494, OH_ArkUI_TransitionEffect_Combine)
HOA_TRAMP(1495, OH_ArkUI_TransitionEffect_Dispose)
HOA_TRAMP(1496, OH_ArkUI_TransitionEffect_SetAnimation)
HOA_TRAMP(1497, OH_ArkUI_UIInputEvent_GetAction)
HOA_TRAMP(1498, OH_ArkUI_UIInputEvent_GetCoastingAxisEvent)
HOA_TRAMP(1499, OH_ArkUI_UIInputEvent_GetDeviceId)
HOA_TRAMP(1500, OH_ArkUI_UIInputEvent_GetEventTargetGlobalPositionX)
HOA_TRAMP(1501, OH_ArkUI_UIInputEvent_GetEventTargetGlobalPositionY)
HOA_TRAMP(1502, OH_ArkUI_UIInputEvent_GetEventTargetHeight)
HOA_TRAMP(1503, OH_ArkUI_UIInputEvent_GetEventTargetPositionX)
HOA_TRAMP(1504, OH_ArkUI_UIInputEvent_GetEventTargetPositionY)
HOA_TRAMP(1505, OH_ArkUI_UIInputEvent_GetEventTargetWidth)
HOA_TRAMP(1506, OH_ArkUI_UIInputEvent_GetEventTime)
HOA_TRAMP(1507, OH_ArkUI_UIInputEvent_GetLatestStatus)
HOA_TRAMP(1508, OH_ArkUI_UIInputEvent_GetModifierKeyStates)
HOA_TRAMP(1509, OH_ArkUI_UIInputEvent_GetPressedKeys)
HOA_TRAMP(1510, OH_ArkUI_UIInputEvent_GetSourceType)
HOA_TRAMP(1511, OH_ArkUI_UIInputEvent_GetTargetDisplayId)
HOA_TRAMP(1512, OH_ArkUI_UIInputEvent_GetToolType)
HOA_TRAMP(1513, OH_ArkUI_UIInputEvent_GetType)
HOA_TRAMP(1514, OH_ArkUI_UnmarshallStyledStringDescriptor)
HOA_TRAMP(1515, OH_ArkUI_UnregisterDrawCallbackOnNodeHandle)
HOA_TRAMP(1516, OH_ArkUI_UnregisterLayoutCallbackOnNodeHandle)
HOA_TRAMP(1517, OH_ArkUI_UnregisterSystemColorModeChangeEvent)
HOA_TRAMP(1518, OH_ArkUI_UnregisterSystemFontStyleChangeEvent)
HOA_TRAMP(1519, OH_ArkUI_UrlStyle_Create)
HOA_TRAMP(1520, OH_ArkUI_UrlStyle_Destroy)
HOA_TRAMP(1521, OH_ArkUI_UrlStyle_GetUrl)
HOA_TRAMP(1522, OH_ArkUI_UrlStyle_SetUrl)
HOA_TRAMP(1523, OH_ArkUI_UserDataSpan_Create)
HOA_TRAMP(1524, OH_ArkUI_UserDataSpan_Destroy)
HOA_TRAMP(1525, OH_ArkUI_UserDataSpan_GetUserData)
HOA_TRAMP(1526, OH_ArkUI_UserDataSpan_SetUserData)
HOA_TRAMP(1527, OH_ArkUI_VisibleAreaEventOptions_Create)
HOA_TRAMP(1528, OH_ArkUI_VisibleAreaEventOptions_Dispose)
HOA_TRAMP(1529, OH_ArkUI_VisibleAreaEventOptions_GetExpectedUpdateInterval)
HOA_TRAMP(1530, OH_ArkUI_VisibleAreaEventOptions_GetMeasureFromViewport)
HOA_TRAMP(1531, OH_ArkUI_VisibleAreaEventOptions_GetRatios)
HOA_TRAMP(1532, OH_ArkUI_VisibleAreaEventOptions_SetExpectedUpdateInterval)
HOA_TRAMP(1533, OH_ArkUI_VisibleAreaEventOptions_SetMeasureFromViewport)
HOA_TRAMP(1534, OH_ArkUI_VisibleAreaEventOptions_SetRatios)
HOA_TRAMP(1535, OH_ArkUI_WaterFlowSectionOption_Create)
HOA_TRAMP(1536, OH_ArkUI_WaterFlowSectionOption_Dispose)
HOA_TRAMP(1537, OH_ArkUI_WaterFlowSectionOption_GetColumnGap)
HOA_TRAMP(1538, OH_ArkUI_WaterFlowSectionOption_GetCrossCount)
HOA_TRAMP(1539, OH_ArkUI_WaterFlowSectionOption_GetItemCount)
HOA_TRAMP(1540, OH_ArkUI_WaterFlowSectionOption_GetMargin)
HOA_TRAMP(1541, OH_ArkUI_WaterFlowSectionOption_GetRowGap)
HOA_TRAMP(1542, OH_ArkUI_WaterFlowSectionOption_GetSize)
HOA_TRAMP(1543, OH_ArkUI_WaterFlowSectionOption_RegisterGetItemMainSizeCallbackByIndex)
HOA_TRAMP(1544, OH_ArkUI_WaterFlowSectionOption_RegisterGetItemMainSizeCallbackByIndexWithUserData)
HOA_TRAMP(1545, OH_ArkUI_WaterFlowSectionOption_SetColumnGap)
HOA_TRAMP(1546, OH_ArkUI_WaterFlowSectionOption_SetCrossCount)
HOA_TRAMP(1547, OH_ArkUI_WaterFlowSectionOption_SetItemCount)
HOA_TRAMP(1548, OH_ArkUI_WaterFlowSectionOption_SetMargin)
HOA_TRAMP(1549, OH_ArkUI_WaterFlowSectionOption_SetRowGap)
HOA_TRAMP(1550, OH_ArkUI_WaterFlowSectionOption_SetSize)
HOA_TRAMP(1551, OH_ArkUI_XComponentSurfaceConfig_Create)
HOA_TRAMP(1552, OH_ArkUI_XComponentSurfaceConfig_Dispose)
HOA_TRAMP(1553, OH_ArkUI_XComponentSurfaceConfig_SetIsOpaque)
HOA_TRAMP(1554, OH_ArkUI_XComponent_Finalize)
HOA_TRAMP(1555, OH_ArkUI_XComponent_GetNativeWindow)
HOA_TRAMP(1556, OH_ArkUI_XComponent_Initialize)
HOA_TRAMP(1557, OH_ArkUI_XComponent_IsInitialized)
HOA_TRAMP(1558, OH_ArkUI_XComponent_RegisterOnFrameCallback)
HOA_TRAMP(1559, OH_ArkUI_XComponent_SetAutoInitialize)
HOA_TRAMP(1560, OH_ArkUI_XComponent_SetExpectedFrameRateRange)
HOA_TRAMP(1561, OH_ArkUI_XComponent_SetNeedSoftKeyboard)
HOA_TRAMP(1562, OH_ArkUI_XComponent_StartImageAnalyzer)
HOA_TRAMP(1563, OH_ArkUI_XComponent_StopImageAnalyzer)
HOA_TRAMP(1564, OH_ArkUI_XComponent_UnregisterOnFrameCallback)
#undef HOA_TRAMP


/* ── Locally implemented entry points (absent from libarkui_android.so) ──
 *
 * These OH_ArkUI_* APIs are declared by the OHOS NDK headers but are not
 * compiled into the Android build of libarkui_android.so (drag & drop uses the
 * OHOS-only UDMF runtime, the ANI helpers need the ArkTS ANI runtime, and
 * SelectedDataDetectorConfig has no public implementation in the tree).
 * They keep their real prototypes and return the documented error code so a
 * HAP that calls them gets a defined result instead of a bogus NULL/0.
 */

#define HOA_NOT_SUPPORTED 17100001 /* ARKUI_ERROR_CODE_DRAG_DROP_OPERATION_NOT_ALLOWED-ish */
#define HOA_ARKUI_PARAM_INVALID 401
#define HOA_ARKUI_NOT_SUPPORTED 106102

typedef struct HoaDragPreviewOption {
    int32_t magic;
    uint32_t badgeNumber;
    int32_t scaleMode;
    bool badgeEnabled;
    bool shadowEnabled;
    bool radiusEnabled;
    bool liftAnimationEnabled;
} HoaDragPreviewOption;

typedef struct HoaDragAction {
    int32_t magic;
    void *context;
    void *node;
    void *data;
    void *dataLoadParams;
    HoaDragPreviewOption *previewOption;
    int32_t pointerId;
    float touchX;
    float touchY;
    void *udmfPixelmaps;
    void (*listener)(void *, void *);
    void *listenerUserData;
    bool listenerRegistered;
} HoaDragAction;

#define HOA_DRAG_PREVIEW_MAGIC 0x44505631 /* 'DPV1' */
#define HOA_DRAG_ACTION_MAGIC 0x44414331  /* 'DAC1' */

static HoaDragPreviewOption *hoa_preview_option(void *option)
{
    HoaDragPreviewOption *o = (HoaDragPreviewOption *)option;
    if (!o || o->magic != HOA_DRAG_PREVIEW_MAGIC) return NULL;
    return o;
}

static HoaDragAction *hoa_drag_action(void *action)
{
    HoaDragAction *a = (HoaDragAction *)action;
    if (!a || a->magic != HOA_DRAG_ACTION_MAGIC) return NULL;
    return a;
}

/* The drag-and-drop engine is not part of the Android ArkUI build, so every
 * drag API validates its arguments and reports "not supported" rather than
 * pretending the operation succeeded. */

VISIBLE int32_t OH_ArkUI_AllowNodeAllDropDataTypes(ArkUI_NodeHandle node)
{
    return node ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_CancelDataLoading(ArkUI_ContextHandle uiContext, const char *key)
{
    return (uiContext && key) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE ArkUI_DragAction *OH_ArkUI_CreateDragActionWithContext(ArkUI_ContextHandle uiContext)
{
    if (!uiContext) return NULL;
    HoaDragAction *a = (HoaDragAction *)calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->magic = HOA_DRAG_ACTION_MAGIC;
    a->context = uiContext;
    return (ArkUI_DragAction *)a;
}

VISIBLE ArkUI_DragAction *OH_ArkUI_CreateDragActionWithNode(ArkUI_NodeHandle node)
{
    if (!node) return NULL;
    HoaDragAction *a = (HoaDragAction *)calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->magic = HOA_DRAG_ACTION_MAGIC;
    a->node = node;
    return (ArkUI_DragAction *)a;
}

VISIBLE ArkUI_DragPreviewOption *OH_ArkUI_CreateDragPreviewOption(void)
{
    HoaDragPreviewOption *o = (HoaDragPreviewOption *)calloc(1, sizeof(*o));
    if (!o) return NULL;
    o->magic = HOA_DRAG_PREVIEW_MAGIC;
    o->scaleMode = 0;
    return (ArkUI_DragPreviewOption *)o;
}

VISIBLE void OH_ArkUI_DragPreviewOption_Dispose(ArkUI_DragPreviewOption *option)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return;
    o->magic = 0;
    free(o);
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetBadgeNumber(
    ArkUI_DragPreviewOption *option, uint32_t forcedNumber)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->badgeNumber = forcedNumber;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetDefaultAnimationBeforeLiftingEnabled(
    ArkUI_DragPreviewOption *option, bool enabled)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->liftAnimationEnabled = enabled;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetDefaultRadiusEnabled(
    ArkUI_DragPreviewOption *option, bool enabled)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->radiusEnabled = enabled;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetDefaultShadowEnabled(
    ArkUI_DragPreviewOption *option, bool enabled)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->shadowEnabled = enabled;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetNumberBadgeEnabled(
    ArkUI_DragPreviewOption *option, bool enabled)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->badgeEnabled = enabled;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragPreviewOption_SetScaleMode(
    ArkUI_DragPreviewOption *option, ArkUI_DragPreviewScaleMode scaleMode)
{
    HoaDragPreviewOption *o = hoa_preview_option(option);
    if (!o) return HOA_ARKUI_PARAM_INVALID;
    o->scaleMode = (int32_t)scaleMode;
    return 0;
}

VISIBLE void OH_ArkUI_DragAction_Dispose(ArkUI_DragAction *dragAction)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a) return;
    a->magic = 0;
    free(a);
}

VISIBLE int32_t OH_ArkUI_DragAction_SetPointerId(ArkUI_DragAction *dragAction, int32_t pointer)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a) return HOA_ARKUI_PARAM_INVALID;
    if (pointer < 0) return HOA_ARKUI_PARAM_INVALID;
    a->pointerId = pointer;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetTouchPointX(ArkUI_DragAction *dragAction, float x)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a) return HOA_ARKUI_PARAM_INVALID;
    a->touchX = x;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetTouchPointY(ArkUI_DragAction *dragAction, float y)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a) return HOA_ARKUI_PARAM_INVALID;
    a->touchY = y;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetData(ArkUI_DragAction *dragAction, OH_UdmfData *data)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a || !data) return HOA_ARKUI_PARAM_INVALID;
    a->data = data;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetDataLoadParams(
    ArkUI_DragAction *dragAction, OH_UdmfDataLoadParams *dataLoadParams)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a || !dataLoadParams) return HOA_ARKUI_PARAM_INVALID;
    a->dataLoadParams = dataLoadParams;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetDragPreviewOption(
    ArkUI_DragAction *dragAction, ArkUI_DragPreviewOption *option)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a || !hoa_preview_option(option)) return HOA_ARKUI_PARAM_INVALID;
    a->previewOption = (HoaDragPreviewOption *)option;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_SetPixelMaps(
    ArkUI_DragAction *dragAction, OH_PixelmapNative *pixelmapArray[], int32_t size)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a || !pixelmapArray || size <= 0) return HOA_ARKUI_PARAM_INVALID;
    a->udmfPixelmaps = (void *)pixelmapArray;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragAction_RegisterStatusListener(
    ArkUI_DragAction *dragAction, void *userData,
    void (*listener)(ArkUI_DragAndDropInfo *dragAndDropInfo, void *userData));
VISIBLE int32_t OH_ArkUI_DragAction_RegisterStatusListener(
    ArkUI_DragAction *dragAction, void *userData,
    void (*listener)(ArkUI_DragAndDropInfo *dragAndDropInfo, void *userData))
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a || !listener) return HOA_ARKUI_PARAM_INVALID;
    a->listener = (void (*)(void *, void *))listener;
    a->listenerUserData = userData;
    a->listenerRegistered = true;
    return 0;
}

VISIBLE void OH_ArkUI_DragAction_UnregisterStatusListener(ArkUI_DragAction *dragAction)
{
    HoaDragAction *a = hoa_drag_action(dragAction);
    if (!a) return;
    a->listener = NULL;
    a->listenerUserData = NULL;
    a->listenerRegistered = false;
}

VISIBLE ArkUI_DragEvent *OH_ArkUI_DragAndDropInfo_GetDragEvent(
    ArkUI_DragAndDropInfo *dragAndDropInfo)
{
    (void)dragAndDropInfo;
    return NULL;
}

VISIBLE ArkUI_DragStatus OH_ArkUI_DragAndDropInfo_GetDragStatus(
    ArkUI_DragAndDropInfo *dragAndDropInfo)
{
    (void)dragAndDropInfo;
    return (ArkUI_DragStatus)0;
}

VISIBLE int32_t OH_ArkUI_DisableDropDataPrefetchOnNode(ArkUI_NodeHandle node, bool disabled)
{
    (void)disabled;
    return node ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DisallowNodeAnyDropDataTypes(ArkUI_NodeHandle node)
{
    return node ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_EnableDropDisallowedBadge(ArkUI_ContextHandle uiContext, bool enabled)
{
    (void)enabled;
    return uiContext ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NotifyDisableDefaultDropAnimation(int32_t requestIdentity, bool disable)
{
    (void)requestIdentity;
    (void)disable;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_NotifyDragEndPendingDone(int32_t requestIdentify)
{
    (void)requestIdentify;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_NotifyDragResult(int32_t requestIdentify, ArkUI_DragResult result)
{
    (void)requestIdentify;
    (void)result;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_NotifySuggestedDropOperation(
    int32_t requestIdentity, ArkUI_DropOperation operation)
{
    (void)requestIdentity;
    (void)operation;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_SetDragEventStrictReportWithContext(
    ArkUI_ContextHandle uiContext, bool enabled)
{
    (void)enabled;
    return uiContext ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_SetDragEventStrictReportWithNode(ArkUI_NodeHandle node, bool enabled)
{
    (void)enabled;
    return node ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_SetNodeAllowedDropDataTypes(
    ArkUI_NodeHandle node, const char *typesArray[], int32_t count)
{
    if (!node || !typesArray || count <= 0) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_SetNodeDragPreview(ArkUI_NodeHandle node, OH_PixelmapNative *preview)
{
    if (!node || !preview) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_SetNodeDragPreviewOption(
    ArkUI_NodeHandle node, ArkUI_DragPreviewOption *option)
{
    if (!node || !hoa_preview_option(option)) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_SetNodeDraggable(ArkUI_NodeHandle node, bool enabled)
{
    (void)enabled;
    return node ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_StartDrag(ArkUI_DragAction *dragAction)
{
    return hoa_drag_action(dragAction) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE ArkUI_PreDragStatus OH_ArkUI_NodeEvent_GetPreDragStatus(ArkUI_NodeEvent *nodeEvent)
{
    (void)nodeEvent;
    return (ArkUI_PreDragStatus)0;
}

/* DragEvent accessors: the engine never constructs a drag event on Android, so
 * every getter null-checks and returns a zeroed result. */

VISIBLE int32_t OH_ArkUI_DragEvent_DisableDefaultDropAnimation(ArkUI_DragEvent *event, bool disable)
{
    (void)disable;
    return event ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDataTypeCount(ArkUI_DragEvent *event, int32_t *count)
{
    if (!event || !count) return HOA_ARKUI_PARAM_INVALID;
    *count = 0;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDataTypes(
    ArkUI_DragEvent *event, char *eventTypeArray[], int32_t length, int32_t maxStrLen)
{
    (void)eventTypeArray;
    (void)length;
    (void)maxStrLen;
    return event ? 0 : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDisplayId(ArkUI_DragEvent *event, int32_t *displayId)
{
    if (!event || !displayId) return HOA_ARKUI_PARAM_INVALID;
    *displayId = 0;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDragResult(ArkUI_DragEvent *event, ArkUI_DragResult *result)
{
    if (!event || !result) return HOA_ARKUI_PARAM_INVALID;
    *result = (ArkUI_DragResult)0;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDragSource(
    ArkUI_DragEvent *event, char *bundleName, int32_t length)
{
    if (!event || !bundleName || length <= 0) return HOA_ARKUI_PARAM_INVALID;
    bundleName[0] = '\0';
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetDropOperation(
    ArkUI_DragEvent *event, ArkUI_DropOperation *operation)
{
    if (!event || !operation) return HOA_ARKUI_PARAM_INVALID;
    *operation = (ArkUI_DropOperation)0;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetModifierKeyStates(ArkUI_DragEvent *event, uint64_t *keys)
{
    if (!event || !keys) return HOA_ARKUI_PARAM_INVALID;
    *keys = 0;
    return 0;
}

VISIBLE float OH_ArkUI_DragEvent_GetPreviewRectHeight(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetPreviewRectWidth(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetPreviewTouchPointX(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetPreviewTouchPointY(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointXToDisplay(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointXToGlobalDisplay(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointXToWindow(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointYToDisplay(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointYToGlobalDisplay(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetTouchPointYToWindow(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetVelocity(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetVelocityX(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE float OH_ArkUI_DragEvent_GetVelocityY(ArkUI_DragEvent *event)
{
    (void)event;
    return 0.0f;
}

VISIBLE int32_t OH_ArkUI_DragEvent_GetUdmfData(ArkUI_DragEvent *event, OH_UdmfData *data)
{
    (void)data;
    return event ? 0 : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_IsRemote(ArkUI_DragEvent *event, bool *isRemote)
{
    if (!event || !isRemote) return HOA_ARKUI_PARAM_INVALID;
    *isRemote = false;
    return 0;
}

VISIBLE int32_t OH_ArkUI_DragEvent_RequestDragEndPending(
    ArkUI_DragEvent *event, int32_t *requestIdentify)
{
    (void)requestIdentify;
    return event ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_SetData(ArkUI_DragEvent *event, OH_UdmfData *data)
{
    if (!event || !data) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_DragEvent_SetDataLoadParams(
    ArkUI_DragEvent *event, OH_UdmfDataLoadParams *dataLoadParams)
{
    if (!event || !dataLoadParams) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

VISIBLE int32_t OH_ArkUI_DragEvent_SetDragResult(
    ArkUI_DragEvent *event, ArkUI_DragResult result)
{
    (void)result;
    return event ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_SetSuggestedDropOperation(
    ArkUI_DragEvent *event, ArkUI_DropOperation dropOperation)
{
    (void)dropOperation;
    return event ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_DragEvent_StartDataLoading(
    ArkUI_DragEvent *event, OH_UdmfGetDataParams *options, char *key, unsigned int keyLen)
{
    if (!event || !options || !key || keyLen == 0) return HOA_ARKUI_PARAM_INVALID;
    return HOA_ARKUI_NOT_SUPPORTED;
}

/* ANI helpers require the ArkTS ANI runtime, which does not exist on Android. */

VISIBLE int32_t OH_ArkUI_NativeModule_GetContextFromAniValue(
    ani_env *env, ani_object value, ArkUI_ContextHandle *context)
{
    if (context) *context = NULL;
    return (env && value && context) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NativeModule_GetDrawableDescriptorFromAniValue(
    ani_env *env, ani_object drawable, ArkUI_DrawableDescriptor **drawableDescriptor)
{
    if (drawableDescriptor) *drawableDescriptor = NULL;
    return (env && drawable && drawableDescriptor) ? HOA_ARKUI_NOT_SUPPORTED
                                                  : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NativeModule_GetDrawableDescriptorFromResourceAniValue(
    ani_env *env, ani_object resource, ArkUI_DrawableDescriptor **drawableDescriptor)
{
    if (drawableDescriptor) *drawableDescriptor = NULL;
    return (env && resource && drawableDescriptor) ? HOA_ARKUI_NOT_SUPPORTED
                                                  : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NativeModule_GetNavDestinationAniParam(
    ArkUI_NodeHandle node, ani_env *env, ani_value *param)
{
    (void)param;
    return (node && env) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NativeModule_GetNodeContentFromAniValue(
    ani_env *env, ani_object nodeContent, ArkUI_NodeContentHandle *content)
{
    if (content) *content = NULL;
    return (env && nodeContent && content) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

VISIBLE int32_t OH_ArkUI_NativeModule_GetNodeHandleFromAniValue(
    ani_env *env, ani_object value, ArkUI_NodeHandle *handle)
{
    if (handle) *handle = NULL;
    return (env && value && handle) ? HOA_ARKUI_NOT_SUPPORTED : HOA_ARKUI_PARAM_INVALID;
}

/* SelectedDataDetectorConfig: no implementation exists in the ArkUI tree; the
 * struct is a vector<uint32_t> of detector types. Implemented as an own C
 * struct with get/set symmetry so callers can round-trip the type list. */

typedef struct HoaDataDetectorConfig {
    int32_t magic;
    uint32_t *types;
    int32_t count;
} HoaDataDetectorConfig;

#define HOA_DATADETECTOR_MAGIC 0x44444331 /* 'DDC1' */

static HoaDataDetectorConfig *hoa_dd_config(void *config)
{
    HoaDataDetectorConfig *c = (HoaDataDetectorConfig *)config;
    if (!c || c->magic != HOA_DATADETECTOR_MAGIC) return NULL;
    return c;
}

VISIBLE ArkUI_SelectedDataDetectorConfig *OH_ArkUI_SelectedDataDetectorConfig_Create(void)
{
    HoaDataDetectorConfig *c = (HoaDataDetectorConfig *)calloc(1, sizeof(*c));
    if (!c) return NULL;
    c->magic = HOA_DATADETECTOR_MAGIC;
    return (ArkUI_SelectedDataDetectorConfig *)c;
}

VISIBLE void OH_ArkUI_SelectedDataDetectorConfig_Dispose(
    ArkUI_SelectedDataDetectorConfig *config)
{
    HoaDataDetectorConfig *c = hoa_dd_config(config);
    if (!c) return;
    free(c->types);
    c->types = NULL;
    c->count = 0;
    c->magic = 0;
    free(c);
}

VISIBLE int32_t OH_ArkUI_SelectedDataDetectorConfig_SetTypes(
    ArkUI_SelectedDataDetectorConfig *config, uint32_t types[], int32_t length)
{
    HoaDataDetectorConfig *c = hoa_dd_config(config);
    if (!c || length < 0 || (length > 0 && !types)) return HOA_ARKUI_PARAM_INVALID;
    uint32_t *copy = NULL;
    if (length > 0) {
        copy = (uint32_t *)malloc((size_t)length * sizeof(uint32_t));
        if (!copy) return HOA_ARKUI_PARAM_INVALID;
        memcpy(copy, types, (size_t)length * sizeof(uint32_t));
    }
    free(c->types);
    c->types = copy;
    c->count = length;
    return 0;
}

VISIBLE int32_t OH_ArkUI_SelectedDataDetectorConfig_GetTypes(
    ArkUI_SelectedDataDetectorConfig *config, uint32_t types[], int32_t length)
{
    HoaDataDetectorConfig *c = hoa_dd_config(config);
    if (!c || length < 0 || (length > 0 && !types)) return HOA_ARKUI_PARAM_INVALID;
    int32_t n = c->count < length ? c->count : length;
    if (n > 0 && c->types) memcpy(types, c->types, (size_t)n * sizeof(uint32_t));
    return n;
}

/* OH_ArkUI_GetModuleInterface is a macro on OHOS (native_interface.h) that
 * expands to OH_ArkUI_QueryModuleInterfaceByName; keep a linkable symbol so a
 * HAP that took its address still resolves. */

VISIBLE void *OH_ArkUI_GetModuleInterface(int32_t type, int32_t version)
{
    /* Real implementation lives in libarkui_android.so; a direct trampoline is
     * not possible here because OH_ArkUI_GetNativeAPI is itself forwarded. */
    typedef void *(*fn_t)(int32_t, int32_t);
    fn_t fn = (fn_t)dlsym(RTLD_DEFAULT, "OH_ArkUI_GetNativeAPI");
    if (!fn) {
        void *lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_NOLOAD);
        if (!lib) lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_LOCAL);
        if (lib) fn = (fn_t)dlsym(lib, "OH_ArkUI_GetNativeAPI");
    }
    return fn ? fn(type, version) : NULL;
}

/* ResMgr drawable descriptor: HOA does not decode resources.index here. */

VISIBLE int32_t OH_ResourceManager_GetDrawableDescriptorByName(
    const void *mgr, const char *resName, ArkUI_DrawableDescriptor **drawableDescriptor,
    uint32_t density, uint32_t type)
{
    (void)density;
    (void)type;
    if (drawableDescriptor) *drawableDescriptor = NULL;
    if (!mgr || !resName || !drawableDescriptor) return 401;
    return 9001004; /* ERROR_CODE_RES_NOT_FOUND_BY_NAME */
}

/* ── Data symbols (OH_MD_KEY_*) ───────────────────────────────────────── */
__attribute__((visibility("default"))) const char *OH_MD_KEY_AAC_IS_ADTS = "OH_MD_KEY_AAC_IS_ADTS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ALBUM = "OH_MD_KEY_ALBUM";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ALBUM_ARTIST = "OH_MD_KEY_ALBUM_ARTIST";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ALTITUDE = "OH_MD_KEY_ALTITUDE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ARTIST = "OH_MD_KEY_ARTIST";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_COMPRESSION_LEVEL = "OH_MD_KEY_AUDIO_COMPRESSION_LEVEL";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_OBJECT_BITRATE = "OH_MD_KEY_AUDIO_OBJECT_BITRATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_OBJECT_NUMBER = "OH_MD_KEY_AUDIO_OBJECT_NUMBER";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_SAMPLE_FORMAT = "OH_MD_KEY_AUDIO_SAMPLE_FORMAT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_SOUNDBED_BITRATE = "OH_MD_KEY_AUDIO_SOUNDBED_BITRATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_SOUNDBED_LAYOUT = "OH_MD_KEY_AUDIO_SOUNDBED_LAYOUT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_VIVID_METADATA = "OH_MD_KEY_AUDIO_VIVID_METADATA";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUDIO_VIVID_SIGNAL_FORMAT = "OH_MD_KEY_AUDIO_VIVID_SIGNAL_FORMAT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUD_CHANNEL_COUNT = "OH_MD_KEY_AUD_CHANNEL_COUNT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_AUD_SAMPLE_RATE = "OH_MD_KEY_AUD_SAMPLE_RATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_BITRATE = "OH_MD_KEY_BITRATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_BITS_PER_CODED_SAMPLE = "OH_MD_KEY_BITS_PER_CODED_SAMPLE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_BLOCK_ALIGN = "OH_MD_KEY_BLOCK_ALIGN";
__attribute__((visibility("default"))) const char *OH_MD_KEY_BUFFER_DURATION = "OH_MD_KEY_BUFFER_DURATION";
__attribute__((visibility("default"))) const char *OH_MD_KEY_BUFFER_SKIP_SAMPLES_INFO = "OH_MD_KEY_BUFFER_SKIP_SAMPLES_INFO";
__attribute__((visibility("default"))) const char *OH_MD_KEY_CHANNEL_LAYOUT = "OH_MD_KEY_CHANNEL_LAYOUT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_CODEC_CONFIG = "OH_MD_KEY_CODEC_CONFIG";
__attribute__((visibility("default"))) const char *OH_MD_KEY_CODEC_MIME = "OH_MD_KEY_CODEC_MIME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_COLOR_PRIMARIES = "OH_MD_KEY_COLOR_PRIMARIES";
__attribute__((visibility("default"))) const char *OH_MD_KEY_COMMENT = "OH_MD_KEY_COMMENT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_COMPLIANCE_LEVEL = "OH_MD_KEY_COMPLIANCE_LEVEL";
__attribute__((visibility("default"))) const char *OH_MD_KEY_COPYRIGHT = "OH_MD_KEY_COPYRIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_CREATION_TIME = "OH_MD_KEY_CREATION_TIME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_DATE = "OH_MD_KEY_DATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_DECODING_TIMESTAMP = "OH_MD_KEY_DECODING_TIMESTAMP";
__attribute__((visibility("default"))) const char *OH_MD_KEY_DESCRIPTION = "OH_MD_KEY_DESCRIPTION";
__attribute__((visibility("default"))) const char *OH_MD_KEY_DURATION = "OH_MD_KEY_DURATION";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ENABLE_BUFFER_SKIP_SAMPLES = "OH_MD_KEY_ENABLE_BUFFER_SKIP_SAMPLES";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ENABLE_MOOV_FRONT = "OH_MD_KEY_ENABLE_MOOV_FRONT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ENABLE_SYNC_MODE = "OH_MD_KEY_ENABLE_SYNC_MODE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_FRAME_RATE = "OH_MD_KEY_FRAME_RATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_GENRE = "OH_MD_KEY_GENRE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_HDR_TYPE = "OH_MD_KEY_HDR_TYPE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_HEIGHT = "OH_MD_KEY_HEIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_IDENTIFICATION_HEADER = "OH_MD_KEY_IDENTIFICATION_HEADER";
__attribute__((visibility("default"))) const char *OH_MD_KEY_I_FRAME_INTERVAL = "OH_MD_KEY_I_FRAME_INTERVAL";
__attribute__((visibility("default"))) const char *OH_MD_KEY_LANGUAGE = "OH_MD_KEY_LANGUAGE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_LATITUDE = "OH_MD_KEY_LATITUDE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_LONGITUDE = "OH_MD_KEY_LONGITUDE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_LYRICS = "OH_MD_KEY_LYRICS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_MATRIX_COEFFICIENTS = "OH_MD_KEY_MATRIX_COEFFICIENTS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_MAX_BITRATE = "OH_MD_KEY_MAX_BITRATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_MAX_INPUT_SIZE = "OH_MD_KEY_MAX_INPUT_SIZE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_PIXEL_FORMAT = "OH_MD_KEY_PIXEL_FORMAT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_PROFILE = "OH_MD_KEY_PROFILE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_QUALITY = "OH_MD_KEY_QUALITY";
__attribute__((visibility("default"))) const char *OH_MD_KEY_RANGE_FLAG = "OH_MD_KEY_RANGE_FLAG";
__attribute__((visibility("default"))) const char *OH_MD_KEY_REFERENCE_TRACK_IDS = "OH_MD_KEY_REFERENCE_TRACK_IDS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_REQUEST_I_FRAME = "OH_MD_KEY_REQUEST_I_FRAME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_ROTATION = "OH_MD_KEY_ROTATION";
__attribute__((visibility("default"))) const char *OH_MD_KEY_SBR = "OH_MD_KEY_SBR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_SCALING_MODE = "OH_MD_KEY_SCALING_MODE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_SETUP_HEADER = "OH_MD_KEY_SETUP_HEADER";
__attribute__((visibility("default"))) const char *OH_MD_KEY_SQR_FACTOR = "OH_MD_KEY_SQR_FACTOR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_START_TIME = "OH_MD_KEY_START_TIME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TITLE = "OH_MD_KEY_TITLE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRACK_COUNT = "OH_MD_KEY_TRACK_COUNT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRACK_DESCRIPTION = "OH_MD_KEY_TRACK_DESCRIPTION";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRACK_REFERENCE_TYPE = "OH_MD_KEY_TRACK_REFERENCE_TYPE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRACK_START_TIME = "OH_MD_KEY_TRACK_START_TIME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRACK_TYPE = "OH_MD_KEY_TRACK_TYPE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_TRANSFER_CHARACTERISTICS = "OH_MD_KEY_TRANSFER_CHARACTERISTICS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_CROP_BOTTOM = "OH_MD_KEY_VIDEO_CROP_BOTTOM";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_CROP_LEFT = "OH_MD_KEY_VIDEO_CROP_LEFT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_CROP_RIGHT = "OH_MD_KEY_VIDEO_CROP_RIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_CROP_TOP = "OH_MD_KEY_VIDEO_CROP_TOP";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_BLANK_FRAME_ON_SHUTDOWN = "OH_MD_KEY_VIDEO_DECODER_BLANK_FRAME_ON_SHUTDOWN";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_MODE = "OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_MODE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_RATIO = "OH_MD_KEY_VIDEO_DECODER_FRAME_RETENTION_RATIO";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_OUTPUT_COLOR_SPACE = "OH_MD_KEY_VIDEO_DECODER_OUTPUT_COLOR_SPACE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_OUTPUT_ENABLE_VRR = "OH_MD_KEY_VIDEO_DECODER_OUTPUT_ENABLE_VRR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_DECODER_SPEED = "OH_MD_KEY_VIDEO_DECODER_SPEED";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENABLE_LOW_LATENCY = "OH_MD_KEY_VIDEO_ENABLE_LOW_LATENCY";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_B_FRAME = "OH_MD_KEY_VIDEO_ENCODER_ENABLE_B_FRAME";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_PTS_BASED_RATECONTROL = "OH_MD_KEY_VIDEO_ENCODER_ENABLE_PTS_BASED_RATECONTROL";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_ENABLE_TEMPORAL_SCALABILITY = "OH_MD_KEY_VIDEO_ENCODER_ENABLE_TEMPORAL_SCALABILITY";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_LTR_FRAME_COUNT = "OH_MD_KEY_VIDEO_ENCODER_LTR_FRAME_COUNT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_MAX_B_FRAMES = "OH_MD_KEY_VIDEO_ENCODER_MAX_B_FRAMES";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_MSE = "OH_MD_KEY_VIDEO_ENCODER_MSE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_MARK_LTR = "OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_MARK_LTR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_USE_LTR = "OH_MD_KEY_VIDEO_ENCODER_PER_FRAME_USE_LTR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_BOTTOM = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_BOTTOM";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_LEFT = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_LEFT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_RIGHT = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_RIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_TOP = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_CROP_TOP";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_HEIGHT = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_HEIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_WIDTH = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_DOWNSAMPLING_WIDTH";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_PREPROC_DROP_TO_FRAME_RATE = "OH_MD_KEY_VIDEO_ENCODER_PREPROC_DROP_TO_FRAME_RATE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_QP_AVERAGE = "OH_MD_KEY_VIDEO_ENCODER_QP_AVERAGE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_QP_MAX = "OH_MD_KEY_VIDEO_ENCODER_QP_MAX";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_QP_MIN = "OH_MD_KEY_VIDEO_ENCODER_QP_MIN";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_FRAME_AFTER = "OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_FRAME_AFTER";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_MAX_COUNT = "OH_MD_KEY_VIDEO_ENCODER_REPEAT_PREVIOUS_MAX_COUNT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_ROI_PARAMS = "OH_MD_KEY_VIDEO_ENCODER_ROI_PARAMS";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_REFERENCE_MODE = "OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_REFERENCE_MODE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_SIZE = "OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_GOP_SIZE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_LAYER_ID = "OH_MD_KEY_VIDEO_ENCODER_TEMPORAL_LAYER_ID";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_ENCODE_BITRATE_MODE = "OH_MD_KEY_VIDEO_ENCODE_BITRATE_MODE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_IS_HDR_VIVID = "OH_MD_KEY_VIDEO_IS_HDR_VIVID";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_NATIVE_BUFFER_FORMAT = "OH_MD_KEY_VIDEO_NATIVE_BUFFER_FORMAT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_PER_FRAME_IS_LTR = "OH_MD_KEY_VIDEO_PER_FRAME_IS_LTR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_PER_FRAME_POC = "OH_MD_KEY_VIDEO_PER_FRAME_POC";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_PIC_HEIGHT = "OH_MD_KEY_VIDEO_PIC_HEIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_PIC_WIDTH = "OH_MD_KEY_VIDEO_PIC_WIDTH";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_SAR = "OH_MD_KEY_VIDEO_SAR";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_SLICE_HEIGHT = "OH_MD_KEY_VIDEO_SLICE_HEIGHT";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_STRIDE = "OH_MD_KEY_VIDEO_STRIDE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_VIDEO_TRANSFORM_TYPE = "OH_MD_KEY_VIDEO_TRANSFORM_TYPE";
__attribute__((visibility("default"))) const char *OH_MD_KEY_WIDTH = "OH_MD_KEY_WIDTH";
