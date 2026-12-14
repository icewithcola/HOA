/*
 * jsvm_stub.c -- OHOS libjsvm.so stub for HOA.
 *
 * Exports the standard OpenHarmony JSVM C NDK entry points (OH_JSVM_*)
 * so dependent .so files (e.g. libkuikly.so) can load cleanly.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-JSVM"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#else
#define LOGW(...) ((void)0)
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef int32_t JSVM_Status;
#define JSVM_OK 0
#define JSVM_GENERIC_FAILURE 1

typedef void *JSVM_VM;
typedef void *JSVM_VMScope;
typedef void *JSVM_Env;
typedef void *JSVM_EnvScope;
typedef void *JSVM_Value;
typedef void *JSVM_Ref;
typedef void *JSVM_HandleScope;
typedef void *JSVM_EscapableHandleScope;
typedef void *JSVM_CallbackInfo;
typedef void *JSVM_Deferred;
typedef void *JSVM_Script;
typedef void *JSVM_Data;
typedef int32_t JSVM_ValueType;
typedef int32_t JSVM_TypedarrayType;
typedef int32_t JSVM_KeyCollectionMode;
typedef int32_t JSVM_KeyConversion;
typedef int32_t JSVM_MicrotaskPolicy;
typedef int32_t JSVM_MemoryPressureLevel;
typedef int32_t JSVM_CacheType;
typedef int32_t JSVM_CompileMode;

typedef struct JSVM_VMInfo {
    const char *apiVersion;
    const char *engine;
    const char *version;
    uint32_t cachedDataVersionTag;
} JSVM_VMInfo;

typedef struct JSVM_ExtendedErrorInfo {
    const char *errorMessage;
    void *engineReserved;
    uint32_t engineErrorCode;
    JSVM_Status errorCode;
} JSVM_ExtendedErrorInfo;

typedef struct JSVM_HeapStatistics {
    size_t totalHeapSize;
    size_t totalHeapSizeExecutable;
    size_t totalPhysicalSize;
    size_t totalAvailableSize;
    size_t usedHeapSize;
    size_t heapSizeLimit;
    size_t mallocedMemory;
    size_t externalMemory;
    size_t peakMallocedMemory;
    size_t numberOfNativeContexts;
    size_t numberOfDetachedContexts;
    size_t totalGlobalHandlesSize;
    size_t usedGlobalHandlesSize;
} JSVM_HeapStatistics;

typedef struct JSVM_TypeTag {
    uint64_t lower;
    uint64_t upper;
} JSVM_TypeTag;

typedef void (*JSVM_Finalize)(JSVM_Env env, void *finalizeData, void *finalizeHint);
typedef void (*JSVM_HandlerForOOMError)(const char *location, const char *detail, bool isHeapOOM);
typedef void (*JSVM_HandlerForFatalError)(const char *location, const char *message);
typedef void (*JSVM_HandlerForPromiseReject)(JSVM_Env env, int32_t event, JSVM_Value promise, JSVM_Value value);

#define JSVM_STUB_RET(name, ret_val, sig, ...) \
    JSVM_Status name sig {                     \
        (void)0;                               \
        __VA_ARGS__;                           \
        LOGW("%s: stub called", #name);        \
        return (ret_val);                      \
    }

#define JSVM_STUB_FAIL(name, sig, ...) \
    JSVM_STUB_RET(name, JSVM_GENERIC_FAILURE, sig, __VA_ARGS__)

#define JSVM_STUB_OK(name, sig, ...) \
    JSVM_STUB_RET(name, JSVM_OK, sig, __VA_ARGS__)

/* VM & Env lifecycle */
JSVM_STUB_OK(OH_JSVM_Init, (const void *options), (void)options)
JSVM_STUB_FAIL(OH_JSVM_CreateVM, (const void *options, JSVM_VM *result), (void)options; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_DestroyVM, (JSVM_VM vm), (void)vm)
JSVM_STUB_OK(OH_JSVM_OpenVMScope, (JSVM_VM vm, JSVM_VMScope *result), (void)vm; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_CloseVMScope, (JSVM_VM vm, JSVM_VMScope scope), (void)vm; (void)scope)
JSVM_STUB_FAIL(OH_JSVM_CreateEnv, (JSVM_VM vm, size_t propertyCount, const void *properties, JSVM_Env *result),
               (void)vm; (void)propertyCount; (void)properties; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateEnvFromSnapshot, (JSVM_VM vm, size_t index, JSVM_Env *result),
               (void)vm; (void)index; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_DestroyEnv, (JSVM_Env env), (void)env)
JSVM_STUB_OK(OH_JSVM_OpenEnvScope, (JSVM_Env env, JSVM_EnvScope *result), (void)env; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_CloseEnvScope, (JSVM_Env env, JSVM_EnvScope scope), (void)env; (void)scope)
JSVM_STUB_FAIL(OH_JSVM_GetVM, (JSVM_Env env, JSVM_VM *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateSnapshot, (JSVM_VM vm, size_t contextCount, const JSVM_Env *contexts, const char **blobData, size_t *blobSize),
               (void)vm; (void)contextCount; (void)contexts; if (blobData) *blobData = NULL; if (blobSize) *blobSize = 0)
JSVM_STUB_OK(OH_JSVM_GetVersion, (JSVM_Env env, uint32_t *result), (void)env; if (result) *result = 1)
static const JSVM_VMInfo g_jsvm_vm_info = {"12", "hoa-jsvm-stub", "0.1.0", 1};
JSVM_STUB_OK(OH_JSVM_GetVMInfo, (JSVM_VMInfo *result), if (result) *result = g_jsvm_vm_info)
JSVM_STUB_OK(OH_JSVM_MemoryPressureNotification, (JSVM_Env env, JSVM_MemoryPressureLevel level), (void)env; (void)level)
JSVM_STUB_OK(OH_JSVM_PumpMessageLoop, (JSVM_VM vm, bool *result), (void)vm; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_PerformMicrotaskCheckpoint, (JSVM_VM vm), (void)vm)
JSVM_STUB_OK(OH_JSVM_SetMicrotasksPolicy, (JSVM_VM vm, JSVM_MicrotaskPolicy policy), (void)vm; (void)policy)
JSVM_STUB_OK(OH_JSVM_GetMicrotasksPolicy, (JSVM_VM vm, JSVM_MicrotaskPolicy *policy), (void)vm; if (policy) *policy = 0)
JSVM_STUB_FAIL(OH_JSVM_OpenInspector, (JSVM_Env env, const char *host, uint16_t port), (void)env; (void)host; (void)port)
JSVM_STUB_FAIL(OH_JSVM_OpenInspectorWithName, (JSVM_Env env, int pid, const char *name), (void)env; (void)pid; (void)name)
JSVM_STUB_OK(OH_JSVM_CloseInspector, (JSVM_Env env), (void)env)
JSVM_STUB_OK(OH_JSVM_WaitForDebugger, (JSVM_Env env, bool breakNextLine), (void)env; (void)breakNextLine)
JSVM_STUB_FAIL(OH_JSVM_GetHeapStatistics, (JSVM_VM vm, JSVM_HeapStatistics *result), (void)vm; (void)result)

/* Script compilation & execution */
JSVM_STUB_FAIL(OH_JSVM_CompileScript, (JSVM_Env env, JSVM_Value script, const uint8_t *cachedData, size_t cacheDataLength, bool eagerCompile, bool *cacheRejected, JSVM_Script *result),
               (void)env; (void)script; (void)cachedData; (void)cacheDataLength; (void)eagerCompile; if (cacheRejected) *cacheRejected = true; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CompileScriptWithOrigin, (JSVM_Env env, JSVM_Value script, const uint8_t *cachedData, size_t cacheDataLength, bool eagerCompile, bool *cacheRejected, const void *origin, JSVM_Script *result),
               (void)env; (void)script; (void)cachedData; (void)cacheDataLength; (void)eagerCompile; if (cacheRejected) *cacheRejected = true; (void)origin; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CompileScriptWithOptions, (JSVM_Env env, JSVM_Value script, size_t optionCount, const void *options, JSVM_Script *result),
               (void)env; (void)script; (void)optionCount; (void)options; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateCodeCache, (JSVM_Env env, JSVM_Script script, const uint8_t **data, size_t *length),
               (void)env; (void)script; if (data) *data = NULL; if (length) *length = 0)
JSVM_STUB_FAIL(OH_JSVM_RunScript, (JSVM_Env env, JSVM_Script script, JSVM_Value *result),
               (void)env; (void)script; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CompileWasmModule, (JSVM_Env env, const uint8_t *wasmBytecode, size_t wasmBytecodeLength, const uint8_t *cachedData, size_t cacheDataLength, bool *cacheRejected, JSVM_Value *wasmModule),
               (void)env; (void)wasmBytecode; (void)wasmBytecodeLength; (void)cachedData; (void)cacheDataLength; if (cacheRejected) *cacheRejected = true; if (wasmModule) *wasmModule = NULL)
JSVM_STUB_FAIL(OH_JSVM_CompileWasmFunction, (JSVM_Env env, JSVM_Value wasmModule, uint32_t functionIndex, JSVM_CompileMode mode),
               (void)env; (void)wasmModule; (void)functionIndex; (void)mode)
JSVM_STUB_OK(OH_JSVM_IsWasmModuleObject, (JSVM_Env env, JSVM_Value value, bool *result),
             (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_CreateWasmCache, (JSVM_Env env, JSVM_Value wasmModule, const uint8_t **data, size_t *length),
               (void)env; (void)wasmModule; if (data) *data = NULL; if (length) *length = 0)
JSVM_STUB_OK(OH_JSVM_ReleaseCache, (JSVM_Env env, const uint8_t *cacheData, JSVM_CacheType cacheType),
             (void)env; (void)cacheData; (void)cacheType)

/* Error handling */
static const JSVM_ExtendedErrorInfo g_jsvm_err_info = {
    "JSVM runtime not backed in HOA", NULL, 0, JSVM_GENERIC_FAILURE
};
JSVM_STUB_OK(OH_JSVM_GetLastErrorInfo, (JSVM_Env env, const JSVM_ExtendedErrorInfo **result),
             (void)env; if (result) *result = &g_jsvm_err_info)
JSVM_STUB_FAIL(OH_JSVM_Throw, (JSVM_Env env, JSVM_Value error), (void)env; (void)error)
JSVM_STUB_FAIL(OH_JSVM_ThrowError, (JSVM_Env env, const char *code, const char *msg), (void)env; (void)code; (void)msg)
JSVM_STUB_FAIL(OH_JSVM_ThrowTypeError, (JSVM_Env env, const char *code, const char *msg), (void)env; (void)code; (void)msg)
JSVM_STUB_FAIL(OH_JSVM_ThrowRangeError, (JSVM_Env env, const char *code, const char *msg), (void)env; (void)code; (void)msg)
JSVM_STUB_FAIL(OH_JSVM_ThrowSyntaxError, (JSVM_Env env, const char *code, const char *msg), (void)env; (void)code; (void)msg)
JSVM_STUB_OK(OH_JSVM_IsError, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_CreateError, (JSVM_Env env, JSVM_Value code, JSVM_Value msg, JSVM_Value *result),
               (void)env; (void)code; (void)msg; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateTypeError, (JSVM_Env env, JSVM_Value code, JSVM_Value msg, JSVM_Value *result),
               (void)env; (void)code; (void)msg; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateRangeError, (JSVM_Env env, JSVM_Value code, JSVM_Value msg, JSVM_Value *result),
               (void)env; (void)code; (void)msg; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateSyntaxError, (JSVM_Env env, JSVM_Value code, JSVM_Value msg, JSVM_Value *result),
               (void)env; (void)code; (void)msg; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetAndClearLastException, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_IsExceptionPending, (JSVM_Env env, bool *result), (void)env; if (result) *result = false)
void OH_JSVM_FatalError(const char *location, size_t locationLen, const char *message, size_t messageLen)
{
    (void)location;
    (void)locationLen;
    (void)message;
    (void)messageLen;
    LOGW("OH_JSVM_FatalError: %s: %s", location ? location : "", message ? message : "");
}

/* Scopes & References */
JSVM_STUB_OK(OH_JSVM_OpenHandleScope, (JSVM_Env env, JSVM_HandleScope *result), (void)env; if (result) *result = (JSVM_HandleScope)(uintptr_t)1)
JSVM_STUB_OK(OH_JSVM_CloseHandleScope, (JSVM_Env env, JSVM_HandleScope scope), (void)env; (void)scope)
JSVM_STUB_OK(OH_JSVM_OpenEscapableHandleScope, (JSVM_Env env, JSVM_EscapableHandleScope *result), (void)env; if (result) *result = (JSVM_EscapableHandleScope)(uintptr_t)1)
JSVM_STUB_OK(OH_JSVM_CloseEscapableHandleScope, (JSVM_Env env, JSVM_EscapableHandleScope scope), (void)env; (void)scope)
JSVM_STUB_FAIL(OH_JSVM_EscapeHandle, (JSVM_Env env, JSVM_EscapableHandleScope scope, JSVM_Value escapee, JSVM_Value *result),
               (void)env; (void)scope; (void)escapee; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateReference, (JSVM_Env env, JSVM_Value value, uint32_t initialRefcount, JSVM_Ref *result),
               (void)env; (void)value; (void)initialRefcount; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_DeleteReference, (JSVM_Env env, JSVM_Ref ref), (void)env; (void)ref)
JSVM_STUB_FAIL(OH_JSVM_ReferenceRef, (JSVM_Env env, JSVM_Ref ref, uint32_t *result), (void)env; (void)ref; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_ReferenceUnref, (JSVM_Env env, JSVM_Ref ref, uint32_t *result), (void)env; (void)ref; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetReferenceValue, (JSVM_Env env, JSVM_Ref ref, JSVM_Value *result), (void)env; (void)ref; if (result) *result = NULL)

/* Primitives & Values */
JSVM_STUB_FAIL(OH_JSVM_GetUndefined, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetNull, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetGlobal, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetBoolean, (JSVM_Env env, bool value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateInt32, (JSVM_Env env, int32_t value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateUint32, (JSVM_Env env, uint32_t value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateInt64, (JSVM_Env env, int64_t value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateDouble, (JSVM_Env env, double value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateBigintInt64, (JSVM_Env env, int64_t value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateBigintUint64, (JSVM_Env env, uint64_t value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateBigintWords, (JSVM_Env env, int signBit, size_t wordCount, const uint64_t *words, JSVM_Value *result),
               (void)env; (void)signBit; (void)wordCount; (void)words; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateStringLatin1, (JSVM_Env env, const char *str, size_t length, JSVM_Value *result),
               (void)env; (void)str; (void)length; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateStringUtf8, (JSVM_Env env, const char *str, size_t length, JSVM_Value *result),
               (void)env; (void)str; (void)length; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateStringUtf16, (JSVM_Env env, const uint16_t *str, size_t length, JSVM_Value *result),
               (void)env; (void)str; (void)length; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateSymbol, (JSVM_Env env, JSVM_Value description, JSVM_Value *result),
               (void)env; (void)description; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_SymbolFor, (JSVM_Env env, const char *utf8description, size_t length, JSVM_Value *result),
               (void)env; (void)utf8description; (void)length; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateObject, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateArray, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateArrayWithLength, (JSVM_Env env, size_t length, JSVM_Value *result),
               (void)env; (void)length; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateDate, (JSVM_Env env, double time, JSVM_Value *result),
               (void)env; (void)time; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateExternal, (JSVM_Env env, void *data, JSVM_Finalize finalizeCb, void *finalizeHint, JSVM_Value *result),
               (void)env; (void)data; (void)finalizeCb; (void)finalizeHint; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateArraybuffer, (JSVM_Env env, size_t byteLength, void **data, JSVM_Value *result),
               (void)env; (void)byteLength; if (data) *data = NULL; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateExternalArraybuffer, (JSVM_Env env, void *externalData, size_t byteLength, JSVM_Finalize finalizeCb, void *finalizeHint, JSVM_Value *result),
               (void)env; (void)externalData; (void)byteLength; (void)finalizeCb; (void)finalizeHint; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateTypedarray, (JSVM_Env env, JSVM_TypedarrayType type, size_t length, JSVM_Value arraybuffer, size_t byteOffset, JSVM_Value *result),
               (void)env; (void)type; (void)length; (void)arraybuffer; (void)byteOffset; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateDataview, (JSVM_Env env, size_t length, JSVM_Value arraybuffer, size_t byteOffset, JSVM_Value *result),
               (void)env; (void)length; (void)arraybuffer; (void)byteOffset; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreatePromise, (JSVM_Env env, JSVM_Deferred *deferred, JSVM_Value *promise),
               (void)env; if (deferred) *deferred = NULL; if (promise) *promise = NULL)
JSVM_STUB_FAIL(OH_JSVM_ResolveDeferred, (JSVM_Env env, JSVM_Deferred deferred, JSVM_Value resolution),
               (void)env; (void)deferred; (void)resolution)
JSVM_STUB_FAIL(OH_JSVM_RejectDeferred, (JSVM_Env env, JSVM_Deferred deferred, JSVM_Value rejection),
               (void)env; (void)deferred; (void)rejection)
JSVM_STUB_OK(OH_JSVM_IsPromise, (JSVM_Env env, JSVM_Value value, bool *isPromise),
             (void)env; (void)value; if (isPromise) *isPromise = false)
JSVM_STUB_FAIL(OH_JSVM_CreateFunction, (JSVM_Env env, const char *utf8name, size_t length, void *cb, JSVM_Value *result),
               (void)env; (void)utf8name; (void)length; (void)cb; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateFunctionWithScript, (JSVM_Env env, const char *funcName, size_t length, size_t argc, const JSVM_Value *argv, JSVM_Value script, JSVM_Value *result),
               (void)env; (void)funcName; (void)length; (void)argc; (void)argv; (void)script; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateProxy, (JSVM_Env env, JSVM_Value target, JSVM_Value handler, JSVM_Value *result),
               (void)env; (void)target; (void)handler; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_IsProxy, (JSVM_Env env, JSVM_Value value, bool *isProxy),
             (void)env; (void)value; if (isProxy) *isProxy = false)
JSVM_STUB_FAIL(OH_JSVM_ProxyGetTarget, (JSVM_Env env, JSVM_Value value, JSVM_Value *result),
               (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CreateMap, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_IsMap, (JSVM_Env env, JSVM_Value value, bool *isMap), (void)env; (void)value; if (isMap) *isMap = false)
JSVM_STUB_FAIL(OH_JSVM_CreateSet, (JSVM_Env env, JSVM_Value *result), (void)env; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_IsSet, (JSVM_Env env, JSVM_Value value, bool *isSet), (void)env; (void)value; if (isSet) *isSet = false)
JSVM_STUB_FAIL(OH_JSVM_CreateRegExp, (JSVM_Env env, JSVM_Value value, uint32_t flags, JSVM_Value *result),
               (void)env; (void)value; (void)flags; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_IsRegExp, (JSVM_Env env, JSVM_Value value, bool *isRegExp), (void)env; (void)value; if (isRegExp) *isRegExp = false)

/* Type checks & Value getters */
JSVM_STUB_FAIL(OH_JSVM_Typeof, (JSVM_Env env, JSVM_Value value, JSVM_ValueType *result),
               (void)env; (void)value; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueDouble, (JSVM_Env env, JSVM_Value value, double *result),
               (void)env; (void)value; if (result) *result = 0.0)
JSVM_STUB_FAIL(OH_JSVM_GetValueInt32, (JSVM_Env env, JSVM_Value value, int32_t *result),
               (void)env; (void)value; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueUint32, (JSVM_Env env, JSVM_Value value, uint32_t *result),
               (void)env; (void)value; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueInt64, (JSVM_Env env, JSVM_Value value, int64_t *result),
               (void)env; (void)value; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueBool, (JSVM_Env env, JSVM_Value value, bool *result),
               (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_GetValueStringLatin1, (JSVM_Env env, JSVM_Value value, char *buf, size_t bufsize, size_t *result),
               (void)env; (void)value; if (buf && bufsize) buf[0] = '\0'; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueStringUtf8, (JSVM_Env env, JSVM_Value value, char *buf, size_t bufsize, size_t *result),
               (void)env; (void)value; if (buf && bufsize) buf[0] = '\0'; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueStringUtf16, (JSVM_Env env, JSVM_Value value, uint16_t *buf, size_t bufsize, size_t *result),
               (void)env; (void)value; if (buf && bufsize) buf[0] = 0; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetValueBigintInt64, (JSVM_Env env, JSVM_Value value, int64_t *result, bool *lossless),
               (void)env; (void)value; if (result) *result = 0; if (lossless) *lossless = false)
JSVM_STUB_FAIL(OH_JSVM_GetValueBigintUint64, (JSVM_Env env, JSVM_Value value, uint64_t *result, bool *lossless),
               (void)env; (void)value; if (result) *result = 0; if (lossless) *lossless = false)
JSVM_STUB_FAIL(OH_JSVM_GetValueBigintWords, (JSVM_Env env, JSVM_Value value, int *signBit, size_t *wordCount, uint64_t *words),
               (void)env; (void)value; if (signBit) *signBit = 0; if (wordCount) *wordCount = 0; (void)words)
JSVM_STUB_FAIL(OH_JSVM_GetValueDate, (JSVM_Env env, JSVM_Value value, double *result),
               (void)env; (void)value; if (result) *result = 0.0)
JSVM_STUB_FAIL(OH_JSVM_GetValueExternal, (JSVM_Env env, JSVM_Value value, void **result),
               (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetArrayLength, (JSVM_Env env, JSVM_Value value, uint32_t *result),
               (void)env; (void)value; if (result) *result = 0)
JSVM_STUB_FAIL(OH_JSVM_GetArraybufferInfo, (JSVM_Env env, JSVM_Value arraybuffer, void **data, size_t *byteLength),
               (void)env; (void)arraybuffer; if (data) *data = NULL; if (byteLength) *byteLength = 0)
JSVM_STUB_OK(OH_JSVM_IsArraybuffer, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_DetachArraybuffer, (JSVM_Env env, JSVM_Value arraybuffer), (void)env; (void)arraybuffer)
JSVM_STUB_OK(OH_JSVM_IsDetachedArraybuffer, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_GetTypedarrayInfo, (JSVM_Env env, JSVM_Value typedarray, JSVM_TypedarrayType *type, size_t *length, void **data, JSVM_Value *arraybuffer, size_t *byteOffset),
               (void)env; (void)typedarray; if (type) *type = 0; if (length) *length = 0; if (data) *data = NULL; if (arraybuffer) *arraybuffer = NULL; if (byteOffset) *byteOffset = 0)
JSVM_STUB_OK(OH_JSVM_IsTypedarray, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_GetDataviewInfo, (JSVM_Env env, JSVM_Value dataview, size_t *bytelength, void **data, JSVM_Value *arraybuffer, size_t *byteOffset),
               (void)env; (void)dataview; if (bytelength) *bytelength = 0; if (data) *data = NULL; if (arraybuffer) *arraybuffer = NULL; if (byteOffset) *byteOffset = 0)
JSVM_STUB_OK(OH_JSVM_IsDataview, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsArray, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsDate, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsFunction, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsNumber, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsBoolean, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsString, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsSymbol, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsObject, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsUndefined, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = true)
JSVM_STUB_OK(OH_JSVM_IsNull, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsNullOrUndefined, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = true)
JSVM_STUB_OK(OH_JSVM_IsBigInt, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsLocked, (JSVM_Env env, bool *result), (void)env; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_IsCallable, (JSVM_Env env, JSVM_Value value, bool *result), (void)env; (void)value; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_CoerceToBool, (JSVM_Env env, JSVM_Value value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CoerceToNumber, (JSVM_Env env, JSVM_Value value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CoerceToObject, (JSVM_Env env, JSVM_Value value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_CoerceToString, (JSVM_Env env, JSVM_Value value, JSVM_Value *result), (void)env; (void)value; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetPrototype, (JSVM_Env env, JSVM_Value object, JSVM_Value *result), (void)env; (void)object; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_StrictEquals, (JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs, bool *result), (void)env; (void)lhs; (void)rhs; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_Equals, (JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs, bool *result), (void)env; (void)lhs; (void)rhs; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_Instanceof, (JSVM_Env env, JSVM_Value object, JSVM_Value constructor, bool *result), (void)env; (void)object; (void)constructor; if (result) *result = false)

/* Properties, Objects, Functions, Classes */
JSVM_STUB_FAIL(OH_JSVM_GetPropertyNames, (JSVM_Env env, JSVM_Value object, JSVM_Value *result), (void)env; (void)object; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetAllPropertyNames, (JSVM_Env env, JSVM_Value object, JSVM_KeyCollectionMode keyMode, uint32_t keyFilter, JSVM_KeyConversion keyConversion, JSVM_Value *result),
               (void)env; (void)object; (void)keyMode; (void)keyFilter; (void)keyConversion; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_SetProperty, (JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value value), (void)env; (void)object; (void)key; (void)value)
JSVM_STUB_FAIL(OH_JSVM_GetProperty, (JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value *result), (void)env; (void)object; (void)key; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_HasProperty, (JSVM_Env env, JSVM_Value object, JSVM_Value key, bool *result), (void)env; (void)object; (void)key; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_DeleteProperty, (JSVM_Env env, JSVM_Value object, JSVM_Value key, bool *result), (void)env; (void)object; (void)key; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_HasOwnProperty, (JSVM_Env env, JSVM_Value object, JSVM_Value key, bool *result), (void)env; (void)object; (void)key; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_SetNamedProperty, (JSVM_Env env, JSVM_Value object, const char *utf8name, JSVM_Value value), (void)env; (void)object; (void)utf8name; (void)value)
JSVM_STUB_FAIL(OH_JSVM_GetNamedProperty, (JSVM_Env env, JSVM_Value object, const char *utf8name, JSVM_Value *result), (void)env; (void)object; (void)utf8name; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_HasNamedProperty, (JSVM_Env env, JSVM_Value object, const char *utf8name, bool *result), (void)env; (void)object; (void)utf8name; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_SetElement, (JSVM_Env env, JSVM_Value object, uint32_t index, JSVM_Value value), (void)env; (void)object; (void)index; (void)value)
JSVM_STUB_FAIL(OH_JSVM_GetElement, (JSVM_Env env, JSVM_Value object, uint32_t index, JSVM_Value *result), (void)env; (void)object; (void)index; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_HasElement, (JSVM_Env env, JSVM_Value object, uint32_t index, bool *result), (void)env; (void)object; (void)index; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_DeleteElement, (JSVM_Env env, JSVM_Value object, uint32_t index, bool *result), (void)env; (void)object; (void)index; if (result) *result = false)
JSVM_STUB_FAIL(OH_JSVM_DefineProperties, (JSVM_Env env, JSVM_Value object, size_t propertyCount, const void *properties), (void)env; (void)object; (void)propertyCount; (void)properties)
JSVM_STUB_OK(OH_JSVM_ObjectFreeze, (JSVM_Env env, JSVM_Value object), (void)env; (void)object)
JSVM_STUB_OK(OH_JSVM_ObjectSeal, (JSVM_Env env, JSVM_Value object), (void)env; (void)object)
JSVM_STUB_FAIL(OH_JSVM_CallFunction, (JSVM_Env env, JSVM_Value recv, JSVM_Value func, size_t argc, const JSVM_Value *argv, JSVM_Value *result),
               (void)env; (void)recv; (void)func; (void)argc; (void)argv; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_NewInstance, (JSVM_Env env, JSVM_Value constructor, size_t argc, const JSVM_Value *argv, JSVM_Value *result),
               (void)env; (void)constructor; (void)argc; (void)argv; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetCbInfo, (JSVM_Env env, JSVM_CallbackInfo cbinfo, size_t *argc, JSVM_Value *argv, JSVM_Value *thisArg, void **data),
               (void)env; (void)cbinfo; if (argc) *argc = 0; (void)argv; if (thisArg) *thisArg = NULL; if (data) *data = NULL)
JSVM_STUB_FAIL(OH_JSVM_GetNewTarget, (JSVM_Env env, JSVM_CallbackInfo cbinfo, JSVM_Value *result), (void)env; (void)cbinfo; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_DefineClass, (JSVM_Env env, const char *utf8name, size_t length, void *constructor, size_t propertyCount, const void *properties, JSVM_Value *result),
               (void)env; (void)utf8name; (void)length; (void)constructor; (void)propertyCount; (void)properties; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_DefineClassWithPropertyHandler, (JSVM_Env env, const char *utf8name, size_t length, void *constructor, size_t propertyCount, const void *properties, const void *propertyHandlerCfg, void *callAsFunctionCallback, JSVM_Value *result),
               (void)env; (void)utf8name; (void)length; (void)constructor; (void)propertyCount; (void)properties; (void)propertyHandlerCfg; (void)callAsFunctionCallback; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_DefineClassWithOptions, (JSVM_Env env, const char *utf8name, size_t length, void *constructor, size_t propertyCount, const void *properties, JSVM_Value parentClass, size_t optionCount, const void *options, JSVM_Value *result),
               (void)env; (void)utf8name; (void)length; (void)constructor; (void)propertyCount; (void)properties; (void)parentClass; (void)optionCount; (void)options; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_Wrap, (JSVM_Env env, JSVM_Value jsObject, void *nativeObject, JSVM_Finalize finalizeCb, void *finalizeHint, JSVM_Ref *result),
               (void)env; (void)jsObject; (void)nativeObject; (void)finalizeCb; (void)finalizeHint; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_Unwrap, (JSVM_Env env, JSVM_Value jsObject, void **result), (void)env; (void)jsObject; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_RemoveWrap, (JSVM_Env env, JSVM_Value jsObject, void **result), (void)env; (void)jsObject; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_TypeTagObject, (JSVM_Env env, JSVM_Value object, const JSVM_TypeTag *typeTag), (void)env; (void)object; (void)typeTag)
JSVM_STUB_OK(OH_JSVM_CheckObjectTypeTag, (JSVM_Env env, JSVM_Value object, const JSVM_TypeTag *typeTag, bool *result), (void)env; (void)object; (void)typeTag; if (result) *result = false)
JSVM_STUB_OK(OH_JSVM_AddFinalizer, (JSVM_Env env, JSVM_Value jsObject, void *finalizeData, JSVM_Finalize finalizeCb, void *finalizeHint, JSVM_Ref *result),
             (void)env; (void)jsObject; (void)finalizeData; (void)finalizeCb; (void)finalizeHint; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_SetInstanceData, (JSVM_Env env, void *data, JSVM_Finalize finalizeCb, void *finalizeHint),
             (void)env; (void)data; (void)finalizeCb; (void)finalizeHint)
JSVM_STUB_FAIL(OH_JSVM_GetInstanceData, (JSVM_Env env, void **data), (void)env; if (data) *data = NULL)
JSVM_STUB_FAIL(OH_JSVM_JsonParse, (JSVM_Env env, JSVM_Value jsonString, JSVM_Value *result), (void)env; (void)jsonString; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_JsonStringify, (JSVM_Env env, JSVM_Value jsonObject, JSVM_Value *result), (void)env; (void)jsonObject; if (result) *result = NULL)

/* Private properties, DataChannel, Lock, Profiler, GC & Handlers */
JSVM_STUB_FAIL(OH_JSVM_CreatePrivate, (JSVM_Env env, JSVM_Value description, JSVM_Value *result), (void)env; (void)description; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_SetPrivate, (JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value value), (void)env; (void)object; (void)key; (void)value)
JSVM_STUB_FAIL(OH_JSVM_GetPrivate, (JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value *result), (void)env; (void)object; (void)key; if (result) *result = NULL)
JSVM_STUB_FAIL(OH_JSVM_DeletePrivate, (JSVM_Env env, JSVM_Value object, JSVM_Value key), (void)env; (void)object; (void)key)
JSVM_STUB_FAIL(OH_JSVM_OpenDataChannel, (JSVM_Env env, JSVM_Data *result), (void)env; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_CloseDataChannel, (JSVM_Env env, JSVM_Data channel), (void)env; (void)channel)
JSVM_STUB_OK(OH_JSVM_AcquireLock, (JSVM_Env env), (void)env)
JSVM_STUB_OK(OH_JSVM_ReleaseLock, (JSVM_Env env), (void)env)
JSVM_STUB_OK(OH_JSVM_TraceStart, (size_t length, const void *categories, const char *path, size_t pathLength),
             (void)length; (void)categories; (void)path; (void)pathLength)
JSVM_STUB_OK(OH_JSVM_TraceStop, (void), (void)0)
JSVM_STUB_OK(OH_JSVM_StartCpuProfiler, (JSVM_VM vm, void **result), (void)vm; if (result) *result = NULL)
JSVM_STUB_OK(OH_JSVM_StopCpuProfiler, (JSVM_VM vm, void *profiler, void *stream, void *streamData),
             (void)vm; (void)profiler; (void)stream; (void)streamData)
JSVM_STUB_OK(OH_JSVM_TakeHeapSnapshot, (JSVM_VM vm, void *stream, void *streamData), (void)vm; (void)stream; (void)streamData)
JSVM_STUB_OK(OH_JSVM_AddHandlerForGC, (JSVM_VM vm, int32_t gcType, void *cb, int32_t cbType, void *data),
             (void)vm; (void)gcType; (void)cb; (void)cbType; (void)data)
JSVM_STUB_OK(OH_JSVM_RemoveHandlerForGC, (JSVM_VM vm, int32_t gcType, void *cb, int32_t cbType, void *data),
             (void)vm; (void)gcType; (void)cb; (void)cbType; (void)data)
JSVM_STUB_OK(OH_JSVM_AdjustExternalMemory, (JSVM_VM vm, int64_t changeInBytes, int64_t *result),
             (void)vm; (void)changeInBytes; if (result) *result = 0)
JSVM_STUB_OK(OH_JSVM_GetHeapObjectStatistics, (JSVM_VM vm, void *result), (void)vm; (void)result)
JSVM_STUB_OK(OH_JSVM_SetHandlerForPromiseReject, (JSVM_VM vm, JSVM_HandlerForPromiseReject handler), (void)vm; (void)handler)
JSVM_STUB_OK(OH_JSVM_SetHandlerForOOMError, (JSVM_VM vm, JSVM_HandlerForOOMError handler), (void)vm; (void)handler)
JSVM_STUB_OK(OH_JSVM_SetHandlerForFatalError, (JSVM_VM vm, JSVM_HandlerForFatalError handler), (void)vm; (void)handler)
