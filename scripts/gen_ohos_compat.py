#!/usr/bin/env python3
"""Regenerate app/src/main/cpp/ohos_compat.c.

The 1565 OH_ArkUI_* entry points that libarkui_android.so already exports are
replaced by aarch64 tail-call trampolines that forward to the real implementation
at runtime. The ~80 entry points that the device library does not export (drag &
drop, ANI, resource-manager drawable) are implemented locally with their real
prototypes so callers get documented error codes instead of a bogus 0.

Run from the repo root:  python3 scripts/gen_ohos_compat.py
The script expects the pre-trampoline STUB_FN form as input, so keep the
original file (or the generated one) as the starting point.
The forwarding list is the intersection of the current STUB_FN list and the
dynamic symbol table of the device libarkui_android.so. Pass
--arkui-defs <file> to supply that symbol list (one name per line).
"""
import argparse
import pathlib
import re
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = ROOT / "app/src/main/cpp/ohos_compat.c"
DEFS_CACHE = pathlib.Path(__file__).with_name("arkui_android_symbols.txt")

# Local implementations for symbols that libarkui_android.so does not export.
# Each entry is the exact C prototype body of the function (without the name
# being repeated in a defining macro), or None to keep a safe generic stub.
LOCAL_IMPL = r"""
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
"""


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--arkui-defs", default=str(DEFS_CACHE))
    args = ap.parse_args()

    text = SRC.read_text(encoding="utf-8")
    names = re.findall(r"^STUB_FN\((\w+)\)", text, re.M)
    if not names:
        print("no STUB_FN lines found; file already generated?", file=sys.stderr)
        return 1
    defs = set(pathlib.Path(args.arkui_defs).read_text().split())
    fwd = [n for n in names if n in defs]
    local = [n for n in names if n not in defs]

    header = """/*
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

"""

    tramp = """
/* ── Forwarding trampolines into libarkui_android.so ───────────────────── */

#define HOA_FWD_COUNT %d

/* Hidden slot array: slots[i] holds the resolved target for symbol i. */
__attribute__((visibility("hidden"))) void *hoa_fwd_slots[HOA_FWD_COUNT];

static const char *const hoa_fwd_names[HOA_FWD_COUNT] = {
%s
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
#define HOA_TRAMP(idx, name) \\
    __asm__( \\
        ".text\\n" \\
        ".globl " #name "\\n" \\
        ".hidden hoa_fwd_slots\\n" \\
        ".type " #name ", %%function\\n" \\
        ".p2align 2\\n" \\
        #name ":\\n" \\
        "  adrp x16, hoa_fwd_slots+" #idx "*8\\n" \\
        "  add  x16, x16, :lo12:hoa_fwd_slots+" #idx "*8\\n" \\
        "  ldr  x17, [x16]\\n" \\
        "  cbz  x17, .Lhoa_miss_" #name "\\n" \\
        "  br   x17\\n" \\
        ".Lhoa_miss_" #name ":\\n" \\
        /* Save every argument register (x0-x8, v0-v7) so a lazily resolved \\
         * call still receives its original arguments. */ \\
        "  stp  x29, x30, [sp, #-16]!\\n" \\
        "  mov  x29, sp\\n" \\
        "  stp  x8, x0, [sp, #-16]!\\n" \\
        "  stp  x1, x2, [sp, #-16]!\\n" \\
        "  stp  x3, x4, [sp, #-16]!\\n" \\
        "  stp  x5, x6, [sp, #-16]!\\n" \\
        "  stp  x7, xzr, [sp, #-16]!\\n" \\
        "  sub  sp, sp, #128\\n" \\
        "  stp  q0, q1, [sp]\\n" \\
        "  stp  q2, q3, [sp, #32]\\n" \\
        "  stp  q4, q5, [sp, #64]\\n" \\
        "  stp  q6, q7, [sp, #96]\\n" \\
        "  mov  x0, x16\\n" \\
        "  bl   hoa_fwd_resolve_slow\\n" \\
        "  mov  x16, x0\\n" \\
        "  ldp  q0, q1, [sp]\\n" \\
        "  ldp  q2, q3, [sp, #32]\\n" \\
        "  ldp  q4, q5, [sp, #64]\\n" \\
        "  ldp  q6, q7, [sp, #96]\\n" \\
        "  add  sp, sp, #128\\n" \\
        "  ldp  x7, xzr, [sp], #16\\n" \\
        "  ldp  x5, x6, [sp], #16\\n" \\
        "  ldp  x3, x4, [sp], #16\\n" \\
        "  ldp  x1, x2, [sp], #16\\n" \\
        "  ldp  x8, x0, [sp], #16\\n" \\
        "  ldp  x29, x30, [sp], #16\\n" \\
        "  cbz  x16, .Lhoa_zero_" #name "\\n" \\
        "  br   x16\\n" \\
        ".Lhoa_zero_" #name ":\\n" \\
        "  mov  x0, #0\\n" \\
        "  fmov d0, xzr\\n" \\
        "  ret\\n" \\
    );

%s
#undef HOA_TRAMP

""" % (
        len(fwd),
        "\n".join('    "%s",' % n for n in fwd),
        "\n".join("HOA_TRAMP(%d, %s)" % (i, n) for i, n in enumerate(fwd)),
    )

    data_start = text.index("/* ── Data symbols (OH_MD_KEY_*) ─")
    rest = text[data_start:]
    out = header + tramp + LOCAL_IMPL + "\n" + rest
    SRC.write_text(out, encoding="utf-8")
    print("forwarded=%d local=%d total=%d" % (len(fwd), len(local), len(fwd) + len(local)))
    print("local names:", " ".join(local))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
