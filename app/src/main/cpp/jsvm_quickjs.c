/* OpenHarmony JSVM C API backed by a private QuickJS runtime. */
#include "jsvm.h"
#include "quickjs.h"

#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct JSVM_Value__ {
    JSVM_Env env;
    JSValue value;
    JSVM_Value next;
};

struct JSVM_HandleScope__ {
    JSVM_HandleScope parent;
    JSVM_Value values;
    bool escapable;
    bool escaped;
};

struct JSVM_Ref__ {
    JSVM_Env env;
    JSValue value;
    uint32_t count;
    bool weak;
    JSVM_Ref next;
};

struct JSVM_Script__ {
    JSVM_Env env;
    JSValue compiled;
    unsigned retained;
    JSVM_HandleScope scope;
    JSVM_Script next;
};

struct JSVM_Deferred__ {
    JSVM_Env env;
    JSValue functions[2];
    JSVM_Deferred next;
};

struct JSVM_CallbackInfo__ {
    JSVM_Value receiver;
    JSVM_Value target;
    size_t argc;
    JSVM_Value *argv;
    void *data;
};

struct JSVM_VM__ {
    JSRuntime *runtime;
    JSVM_Env environments;
    JSVM_MicrotaskPolicy policy;
    pthread_mutex_t lock;
    pthread_t owner;
    unsigned lock_depth;
    unsigned js_depth;
    size_t memory_limit;
    JSVM_HandlerForPromiseReject promise_reject;
};

struct NativeMetadata;

struct JSVM_Env__ {
    JSVM_VM vm;
    JSContext *context;
    JSVM_Env next;
    struct JSVM_HandleScope__ root;
    JSVM_HandleScope scope;
    JSVM_Ref refs;
    JSVM_Script scripts;
    JSVM_Deferred deferreds;
    JSVM_ExtendedErrorInfo error;
    JSVM_Finalize instance_finalizer;
    void *instance_data;
    void *instance_hint;
    int64_t external_memory;
    JSValue metadata_map;
    struct NativeMetadata *metadata;
};

static void finalize_environment_metadata(JSVM_Env env);
static bool is_external(JSValueConst value);

static JSVM_Status status(JSVM_Env env, JSVM_Status code)
{
    if (env) {
        env->error.errorCode = code;
        env->error.errorMessage = code == JSVM_OK ? NULL :
            code == JSVM_PENDING_EXCEPTION ? "JavaScript exception" : "JSVM operation failed";
    }
    return code;
}

#define REQUIRE(condition) do { if (!(condition)) return JSVM_INVALID_ARG; } while (0)
#define VALUE(v) ((v)->value)
#define VALID(v) ((v) && (v)->env == env)
#define CTX (env->context)

static JSVM_Status js_status(JSVM_Env env, int code)
{
    return status(env, code < 0 ? JSVM_PENDING_EXCEPTION : JSVM_OK);
}

/* Takes ownership of the QuickJS value, including on allocation failure. */
static JSVM_Status capture(JSVM_Env env, JSValue value, JSVM_Value *result)
{
    if (result) *result = NULL;
    if (JS_IsException(value)) return status(env, JSVM_PENDING_EXCEPTION);
    if (!result) {
        JS_FreeValue(CTX, value);
        return status(env, JSVM_OK);
    }
    JSVM_Value handle = malloc(sizeof(*handle));
    if (!handle) {
        JS_FreeValue(CTX, value);
        return status(env, JSVM_GENERIC_FAILURE);
    }
    handle->env = env;
    handle->value = value;
    handle->next = env->scope->values;
    env->scope->values = handle;
    *result = handle;
    return status(env, JSVM_OK);
}

static JSValue construct(JSVM_Env env, const char *name, int argc, JSValueConst *argv);
static JSValue call_method(JSVM_Env env, JSValueConst receiver, const char *name,
                           int argc, JSValueConst *argv);

static void release_values(JSVM_Env env, JSVM_HandleScope scope)
{
    JSVM_Script *link = &env->scripts;
    while (*link) {
        JSVM_Script script = *link;
        if (script->scope != scope) {
            link = &script->next;
        } else if (script->retained) {
            script->scope = NULL;
            link = &script->next;
        } else {
            *link = script->next;
            JS_FreeValue(CTX, script->compiled);
            free(script);
        }
    }
    while (scope->values) {
        JSVM_Value value = scope->values;
        scope->values = value->next;
        JS_FreeValue(CTX, VALUE(value));
        free(value);
    }
}

JSVM_Status OH_JSVM_Init(const JSVM_InitOptions *options)
{
    (void)options;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CreateVM(const JSVM_CreateVMOptions *options, JSVM_VM *result)
{
    REQUIRE(result);
    *result = NULL;
    if (options && (options->snapshotBlobData || options->isForSnapshotting))
        return JSVM_GENERIC_FAILURE;
    JSVM_VM vm = calloc(1, sizeof(*vm));
    if (!vm) return JSVM_GENERIC_FAILURE;
    vm->runtime = JS_NewRuntime();
    if (!vm->runtime) {
        free(vm);
        return JSVM_GENERIC_FAILURE;
    }
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&vm->lock, &attr);
    pthread_mutexattr_destroy(&attr);
    vm->policy = JSVM_MICROTASK_AUTO;
    if (options && options->maxOldGenerationSize) {
        vm->memory_limit = options->maxOldGenerationSize;
        JS_SetMemoryLimit(vm->runtime, vm->memory_limit);
    }
    *result = vm;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CreateEnv(JSVM_VM vm, size_t propertyCount,
                            const JSVM_PropertyDescriptor *properties, JSVM_Env *result)
{
    REQUIRE(vm && result && (!propertyCount || properties));
    *result = NULL;
    JSVM_Env env = calloc(1, sizeof(*env));
    if (!env) return JSVM_GENERIC_FAILURE;
    env->context = JS_NewContext(vm->runtime);
    if (!CTX) {
        free(env);
        return JSVM_GENERIC_FAILURE;
    }
    env->vm = vm;
    env->metadata_map = JS_UNDEFINED;
    env->scope = &env->root;
    env->next = vm->environments;
    vm->environments = env;
    JS_SetContextOpaque(CTX, env);
    if (propertyCount) {
        JSVM_Value global;
        JSVM_Status code = OH_JSVM_GetGlobal(env, &global);
        if (code == JSVM_OK) code = OH_JSVM_DefineProperties(env, global, propertyCount, properties);
        if (code != JSVM_OK) {
            OH_JSVM_DestroyEnv(env);
            return code;
        }
    }
    *result = env;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_DestroyEnv(JSVM_Env env)
{
    REQUIRE(env);
    JSVM_Env *link = &env->vm->environments;
    while (*link && *link != env) link = &(*link)->next;
    if (!*link) return JSVM_INVALID_ARG;
    *link = env->next;
    if (env->instance_finalizer)
        env->instance_finalizer(env, env->instance_data, env->instance_hint);
    while (env->refs) OH_JSVM_DeleteReference(env, env->refs);
    while (env->scripts) {
        JSVM_Script script = env->scripts;
        env->scripts = script->next;
        JS_FreeValue(CTX, script->compiled);
        free(script);
    }
    while (env->deferreds) {
        JSVM_Deferred deferred = env->deferreds;
        env->deferreds = deferred->next;
        JS_FreeValue(CTX, deferred->functions[0]);
        JS_FreeValue(CTX, deferred->functions[1]);
        free(deferred);
    }
    while (env->scope != &env->root)
        OH_JSVM_CloseHandleScope(env, env->scope);
    release_values(env, &env->root);
    finalize_environment_metadata(env);
    JS_SetContextOpaque(CTX, NULL);
    JS_FreeContext(CTX);
    free(env);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_DestroyVM(JSVM_VM vm)
{
    REQUIRE(vm);
    while (vm->environments) OH_JSVM_DestroyEnv(vm->environments);
    JS_FreeRuntime(vm->runtime);
    pthread_mutex_destroy(&vm->lock);
    free(vm);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetVM(JSVM_Env env, JSVM_VM *result)
{
    REQUIRE(env && result);
    *result = env->vm;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_OpenVMScope(JSVM_VM vm, JSVM_VMScope *result)
{
    REQUIRE(vm && result);
    *result = (JSVM_VMScope)vm;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CloseVMScope(JSVM_VM vm, JSVM_VMScope scope)
{
    REQUIRE(vm && scope == (JSVM_VMScope)vm);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_OpenEnvScope(JSVM_Env env, JSVM_EnvScope *result)
{
    REQUIRE(env && result);
    *result = (JSVM_EnvScope)env;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CloseEnvScope(JSVM_Env env, JSVM_EnvScope scope)
{
    REQUIRE(env && scope == (JSVM_EnvScope)env);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_OpenHandleScope(JSVM_Env env, JSVM_HandleScope *result)
{
    REQUIRE(env && result);
    *result = calloc(1, sizeof(**result));
    if (!*result) return JSVM_GENERIC_FAILURE;
    (*result)->parent = env->scope;
    env->scope = *result;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CloseHandleScope(JSVM_Env env, JSVM_HandleScope scope)
{
    REQUIRE(env && scope);
    if (env->scope != scope || !scope->parent) return JSVM_HANDLE_SCOPE_MISMATCH;
    release_values(env, scope);
    env->scope = scope->parent;
    free(scope);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_OpenEscapableHandleScope(JSVM_Env env, JSVM_EscapableHandleScope *result)
{
    REQUIRE(result);
    JSVM_HandleScope scope;
    JSVM_Status code = OH_JSVM_OpenHandleScope(env, &scope);
    *result = NULL;
    if (code == JSVM_OK) {
        scope->escapable = true;
        *result = (JSVM_EscapableHandleScope)scope;
    }
    return code;
}

JSVM_Status OH_JSVM_CloseEscapableHandleScope(JSVM_Env env, JSVM_EscapableHandleScope scope)
{
    return OH_JSVM_CloseHandleScope(env, (JSVM_HandleScope)scope);
}

JSVM_Status OH_JSVM_EscapeHandle(JSVM_Env env, JSVM_EscapableHandleScope handle,
                               JSVM_Value escapee, JSVM_Value *result)
{
    REQUIRE(env && handle && VALID(escapee) && result);
    JSVM_HandleScope scope = (JSVM_HandleScope)handle;
    if (env->scope != scope || !scope->escapable) return JSVM_HANDLE_SCOPE_MISMATCH;
    if (scope->escaped) return JSVM_ESCAPE_CALLED_TWICE;
    env->scope = scope->parent;
    JSVM_Status code = capture(env, JS_DupValue(CTX, VALUE(escapee)), result);
    env->scope = scope;
    if (code == JSVM_OK) scope->escaped = true;
    return code;
}

JSVM_Status OH_JSVM_CreateReference(JSVM_Env env, JSVM_Value value, uint32_t count, JSVM_Ref *result)
{
    REQUIRE(env && VALID(value) && result);
    *result = calloc(1, sizeof(**result));
    if (!*result) return JSVM_GENERIC_FAILURE;
    (*result)->env = env;
    JSValue v = VALUE(value);
    (*result)->weak = count == 0 && (JS_IsObject(v) || JS_IsSymbol(v));
    (*result)->value = (*result)->weak ? construct(env, "WeakRef", 1, &v) : JS_DupValue(CTX, v);
    if (JS_IsException((*result)->value)) {
        free(*result);
        *result = NULL;
        return JSVM_PENDING_EXCEPTION;
    }
    (*result)->count = count;
    (*result)->next = env->refs;
    env->refs = *result;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_DeleteReference(JSVM_Env env, JSVM_Ref ref)
{
    REQUIRE(env && ref && ref->env == env);
    JSVM_Ref *link = &env->refs;
    while (*link && *link != ref) link = &(*link)->next;
    if (!*link) return JSVM_INVALID_ARG;
    *link = ref->next;
    JS_FreeValue(CTX, ref->value);
    free(ref);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_ReferenceRef(JSVM_Env env, JSVM_Ref ref, uint32_t *result)
{
    REQUIRE(env && ref && ref->env == env && ref->count < UINT32_MAX);
    if (!ref->count && ref->weak) {
        JSValue value = call_method(env, ref->value, "deref", 0, NULL);
        if (JS_IsException(value)) return JSVM_PENDING_EXCEPTION;
        JS_FreeValue(CTX, ref->value);
        ref->value = value;
        ref->weak = false;
    }
    ++ref->count;
    if (result) *result = ref->count;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_ReferenceUnref(JSVM_Env env, JSVM_Ref ref, uint32_t *result)
{
    REQUIRE(env && ref && ref->env == env && ref->count);
    if (ref->count == 1 && (JS_IsObject(ref->value) || JS_IsSymbol(ref->value))) {
        JSValue weak = construct(env, "WeakRef", 1, &ref->value);
        if (JS_IsException(weak)) return JSVM_PENDING_EXCEPTION;
        JS_FreeValue(CTX, ref->value);
        ref->value = weak;
        ref->weak = true;
    }
    --ref->count;
    if (result) *result = ref->count;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetReferenceValue(JSVM_Env env, JSVM_Ref ref, JSVM_Value *result)
{
    REQUIRE(env && ref && ref->env == env && result);
    JSValue value = ref->weak ? call_method(env, ref->value, "deref", 0, NULL)
                             : JS_DupValue(CTX, ref->value);
    if (ref->weak && JS_IsUndefined(value)) {
        *result = NULL;
        return JSVM_OK;
    }
    return capture(env, value, result);
}

JSVM_Status OH_JSVM_CompileScriptWithOrigin(JSVM_Env env, JSVM_Value source,
    const uint8_t *cache, size_t cacheSize, bool eager, bool *cacheRejected,
    JSVM_ScriptOrigin *origin, JSVM_Script *result)
{
    (void)eager;
    REQUIRE(env && VALID(source) && result);
    *result = NULL;
    if (cacheRejected) *cacheRejected = cache && cacheSize;
    if (!JS_IsString(VALUE(source))) return JSVM_STRING_EXPECTED;
    size_t length;
    const char *text = JS_ToCStringLen(CTX, &length, VALUE(source));
    if (!text) return JSVM_PENDING_EXCEPTION;
    JSValue compiled = JS_Eval(CTX, text, length, origin && origin->resourceName ?
                               origin->resourceName : "<jsvm>", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    JS_FreeCString(CTX, text);
    if (JS_IsException(compiled)) return status(env, JSVM_PENDING_EXCEPTION);
    JSVM_Script script = calloc(1, sizeof(*script));
    if (!script) {
        JS_FreeValue(CTX, compiled);
        return JSVM_GENERIC_FAILURE;
    }
    script->env = env;
    script->compiled = compiled;
    script->scope = env->scope;
    script->next = env->scripts;
    env->scripts = script;
    *result = script;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CompileScript(JSVM_Env env, JSVM_Value source,
    const uint8_t *cache, size_t cacheSize, bool eager, bool *cacheRejected, JSVM_Script *result)
{
    return OH_JSVM_CompileScriptWithOrigin(env, source, cache, cacheSize, eager, cacheRejected, NULL, result);
}

JSVM_Status OH_JSVM_CompileScriptWithOptions(JSVM_Env env, JSVM_Value script,
    size_t optionCount, JSVM_CompileOptions options[], JSVM_Script *result)
{
    REQUIRE(!optionCount || options);
    JSVM_ScriptOrigin *origin = NULL;
    JSVM_CodeCache *cache = NULL;
    bool *cacheRejected = NULL;
    bool eager = false;
    for (size_t i = 0; i < optionCount; ++i) {
        switch (options[i].id) {
        case JSVM_COMPILE_MODE:
            eager = options[i].content.num == JSVM_COMPILE_MODE_EAGER_COMPILE;
            break;
        case JSVM_COMPILE_SCRIPT_ORIGIN:
            origin = options[i].content.ptr;
            break;
        case JSVM_COMPILE_CODE_CACHE:
            cache = options[i].content.ptr;
            break;
        case JSVM_COMPILE_CODE_CACHE_REJECTED:
            cacheRejected = options[i].content.ptr;
            break;
        default:
            return JSVM_GENERIC_FAILURE;
        }
    }
    return OH_JSVM_CompileScriptWithOrigin(env, script, cache ? cache->cache : NULL,
        cache ? cache->length : 0, eager, cacheRejected, origin, result);
}

JSVM_Status OH_JSVM_RetainScript(JSVM_Env env, JSVM_Script script)
{
    REQUIRE(env && script && script->env == env && !script->retained);
    script->retained = 1;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_ReleaseScript(JSVM_Env env, JSVM_Script script)
{
    REQUIRE(env && script && script->env == env && script->retained);
    script->retained = 0;
    if (script->scope) return JSVM_OK;
    JSVM_Script *link = &env->scripts;
    while (*link && *link != script) link = &(*link)->next;
    if (!*link) return JSVM_INVALID_ARG;
    *link = script->next;
    JS_FreeValue(CTX, script->compiled);
    free(script);
    return JSVM_OK;
}

static JSVM_Status finish_js_call(JSVM_Env env, JSValue value, JSVM_Value *result)
{
    JSVM_Status code = capture(env, value, result);
    if (--env->vm->js_depth == 0 && code == JSVM_OK && env->vm->policy == JSVM_MICROTASK_AUTO)
        code = OH_JSVM_PerformMicrotaskCheckpoint(env->vm);
    return code;
}

JSVM_Status OH_JSVM_RunScript(JSVM_Env env, JSVM_Script script, JSVM_Value *result)
{
    REQUIRE(env && script && script->env == env);
    ++env->vm->js_depth;
    return finish_js_call(env, JS_EvalFunction(CTX, JS_DupValue(CTX, script->compiled)), result);
}

JSVM_Status OH_JSVM_PumpMessageLoop(JSVM_VM vm, bool *result)
{
    REQUIRE(vm && result);
    JSContext *context = NULL;
    int code = JS_ExecutePendingJob(vm->runtime, &context);
    *result = code > 0;
    return code < 0 ? JSVM_PENDING_EXCEPTION : JSVM_OK;
}

JSVM_Status OH_JSVM_PerformMicrotaskCheckpoint(JSVM_VM vm)
{
    REQUIRE(vm);
    ++vm->js_depth;
    JSVM_Status code = JSVM_OK;
    while (JS_IsJobPending(vm->runtime)) {
        JSContext *context = NULL;
        if (JS_ExecutePendingJob(vm->runtime, &context) < 0) {
            code = JSVM_PENDING_EXCEPTION;
            break;
        }
    }
    --vm->js_depth;
    return code;
}

JSVM_Status OH_JSVM_SetMicrotaskPolicy(JSVM_VM vm, JSVM_MicrotaskPolicy policy)
{
    REQUIRE(vm && (policy == JSVM_MICROTASK_AUTO || policy == JSVM_MICROTASK_EXPLICIT));
    vm->policy = policy;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetVersion(JSVM_Env env, uint32_t *result)
{
    (void)env;
    REQUIRE(result);
    *result = JSVM_VERSION;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetVMInfo(JSVM_VMInfo *result)
{
    REQUIRE(result);
    *result = (JSVM_VMInfo){ JSVM_VERSION, "QuickJS", "2026-06-04", 0 };
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetLastErrorInfo(JSVM_Env env, const JSVM_ExtendedErrorInfo **result)
{
    REQUIRE(env && result);
    *result = &env->error;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_IsExceptionPending(JSVM_Env env, bool *result)
{
    REQUIRE(env && result);
    *result = JS_HasException(CTX);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetAndClearLastException(JSVM_Env env, JSVM_Value *result)
{
    REQUIRE(env && result);
    return capture(env, JS_HasException(CTX) ? JS_GetException(CTX) : JS_UNDEFINED, result);
}

JSVM_Status OH_JSVM_Throw(JSVM_Env env, JSVM_Value error)
{
    REQUIRE(env && VALID(error));
    JS_Throw(CTX, JS_DupValue(CTX, VALUE(error)));
    return JSVM_OK;
}

#define NEW_VALUE(name, expression) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value *result) { \
    REQUIRE(env && result); return capture(env, expression, result); \
}
NEW_VALUE(GetUndefined, JS_UNDEFINED)
NEW_VALUE(GetNull, JS_NULL)
NEW_VALUE(GetGlobal, JS_GetGlobalObject(CTX))
NEW_VALUE(CreateObject, JS_NewObject(CTX))
NEW_VALUE(CreateArray, JS_NewArray(CTX))

#define NEW_NUMBER(name, type, expression) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, type value, JSVM_Value *result) { \
    REQUIRE(env && result); return capture(env, expression, result); \
}
NEW_NUMBER(GetBoolean, bool, JS_NewBool(CTX, value))
NEW_NUMBER(CreateInt32, int32_t, JS_NewInt32(CTX, value))
NEW_NUMBER(CreateUint32, uint32_t, JS_NewUint32(CTX, value))
NEW_NUMBER(CreateInt64, int64_t, JS_NewInt64(CTX, value))
NEW_NUMBER(CreateDouble, double, JS_NewFloat64(CTX, value))
NEW_NUMBER(CreateBigintInt64, int64_t, JS_NewBigInt64(CTX, value))
NEW_NUMBER(CreateBigintUint64, uint64_t, JS_NewBigUint64(CTX, value))
NEW_NUMBER(CreateDate, double, JS_NewDate(CTX, value))

JSVM_Status OH_JSVM_CreateArrayWithLength(JSVM_Env env, size_t length, JSVM_Value *result)
{
    REQUIRE(env && result && length <= UINT32_MAX);
    JSValue array = JS_NewArray(CTX);
    if (JS_IsException(array)) return JSVM_PENDING_EXCEPTION;
    if (JS_SetPropertyStr(CTX, array, "length", JS_NewUint32(CTX, length)) < 0) {
        JS_FreeValue(CTX, array);
        return JSVM_PENDING_EXCEPTION;
    }
    return capture(env, array, result);
}

JSVM_Status OH_JSVM_CreateStringUtf8(JSVM_Env env, const char *str, size_t length, JSVM_Value *result)
{
    REQUIRE(env && str && result);
    return capture(env, JS_NewStringLen(CTX, str, length == SIZE_MAX ? strlen(str) : length), result);
}

JSVM_Status OH_JSVM_GetValueStringUtf8(JSVM_Env env, JSVM_Value value, char *buf,
                                     size_t bufsize, size_t *result)
{
    REQUIRE(env && VALID(value) && (buf || result));
    if (!JS_IsString(VALUE(value))) return JSVM_STRING_EXPECTED;
    size_t len;
    const char *str = JS_ToCStringLen(CTX, &len, VALUE(value));
    if (!str) return JSVM_PENDING_EXCEPTION;
    if (buf) {
        size_t full = len;
        len = bufsize ? (len < bufsize ? len : bufsize - 1) : 0;
        while (len && len < full && ((unsigned char)str[len] & 0xc0) == 0x80) --len;
        if (bufsize) {
            memcpy(buf, str, len);
            buf[len] = '\0';
        }
    }
    JS_FreeCString(CTX, str);
    if (result) *result = len;
    return JSVM_OK;
}

#define GET_NUMBER(name, type, convert) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value value, type *result) { \
    REQUIRE(env && VALID(value) && result); \
    if (!JS_IsNumber(VALUE(value))) return JSVM_NUMBER_EXPECTED; \
    return js_status(env, convert(CTX, result, VALUE(value))); \
}
GET_NUMBER(GetValueInt32, int32_t, JS_ToInt32)
GET_NUMBER(GetValueUint32, uint32_t, JS_ToUint32)
GET_NUMBER(GetValueInt64, int64_t, JS_ToInt64)
GET_NUMBER(GetValueDouble, double, JS_ToFloat64)

JSVM_Status OH_JSVM_GetValueBool(JSVM_Env env, JSVM_Value value, bool *result)
{
    REQUIRE(env && VALID(value) && result);
    if (!JS_IsBool(VALUE(value))) return JSVM_BOOLEAN_EXPECTED;
    *result = JS_ToBool(CTX, VALUE(value));
    return JSVM_OK;
}

#define PREDICATE(name, expression) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value value, bool *result) { \
    REQUIRE(env && VALID(value) && result); \
    int answer = (expression); \
    if (answer < 0) return JSVM_PENDING_EXCEPTION; \
    *result = answer != 0; return JSVM_OK; \
}
PREDICATE(IsUndefined, JS_IsUndefined(VALUE(value)))
PREDICATE(IsNull, JS_IsNull(VALUE(value)))
PREDICATE(IsNullOrUndefined, JS_IsNull(VALUE(value)) || JS_IsUndefined(VALUE(value)))
PREDICATE(IsBoolean, JS_IsBool(VALUE(value)))
PREDICATE(IsNumber, JS_IsNumber(VALUE(value)))
PREDICATE(IsString, JS_IsString(VALUE(value)))
PREDICATE(IsSymbol, JS_IsSymbol(VALUE(value)))
PREDICATE(IsObject, JS_IsObject(VALUE(value)) && !is_external(VALUE(value)))
PREDICATE(IsFunction, JS_IsFunction(CTX, VALUE(value)))
PREDICATE(IsCallable, JS_IsFunction(CTX, VALUE(value)))
PREDICATE(IsConstructor, JS_IsConstructor(CTX, VALUE(value)))
PREDICATE(IsBigInt, JS_IsBigInt(CTX, VALUE(value)))
PREDICATE(IsArray, JS_IsArray(CTX, VALUE(value)))
PREDICATE(IsError, JS_IsError(CTX, VALUE(value)))

JSVM_Status OH_JSVM_Typeof(JSVM_Env env, JSVM_Value value, JSVM_ValueType *result)
{
    REQUIRE(env && VALID(value) && result);
    JSValue v = VALUE(value);
    if (JS_IsUndefined(v)) *result = JSVM_UNDEFINED;
    else if (JS_IsNull(v)) *result = JSVM_NULL;
    else if (JS_IsBool(v)) *result = JSVM_BOOLEAN;
    else if (JS_IsNumber(v)) *result = JSVM_NUMBER;
    else if (JS_IsString(v)) *result = JSVM_STRING;
    else if (JS_IsSymbol(v)) *result = JSVM_SYMBOL;
    else if (JS_IsBigInt(CTX, v)) *result = JSVM_BIGINT;
    else if (is_external(v)) *result = JSVM_EXTERNAL;
    else if (JS_IsFunction(CTX, v)) *result = JSVM_FUNCTION;
    else *result = JSVM_OBJECT;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_StrictEquals(JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs, bool *result)
{
    REQUIRE(env && VALID(lhs) && VALID(rhs) && result);
    *result = JS_StrictEq(CTX, VALUE(lhs), VALUE(rhs));
    return JSVM_OK;
}

JSVM_Status OH_JSVM_Instanceof(JSVM_Env env, JSVM_Value object, JSVM_Value constructor, bool *result)
{
    REQUIRE(env && VALID(object) && VALID(constructor) && result);
    int code = JS_IsInstanceOf(CTX, VALUE(object), VALUE(constructor));
    if (code < 0) return JSVM_PENDING_EXCEPTION;
    *result = code;
    return JSVM_OK;
}

static JSValue builtin(JSVM_Env env, const char *name)
{
    JSValue global = JS_GetGlobalObject(CTX);
    JSValue value = JS_GetPropertyStr(CTX, global, name);
    JS_FreeValue(CTX, global);
    return value;
}

static JSValue construct(JSVM_Env env, const char *name, int argc, JSValueConst *argv)
{
    JSValue constructor = builtin(env, name);
    if (JS_IsException(constructor)) return constructor;
    JSValue result = JS_CallConstructor(CTX, constructor, argc, argv);
    JS_FreeValue(CTX, constructor);
    return result;
}

static JSValue call_method(JSVM_Env env, JSValueConst receiver, const char *name,
                           int argc, JSValueConst *argv)
{
    JSValue method = JS_GetPropertyStr(CTX, receiver, name);
    if (JS_IsException(method)) return method;
    JSValue result = JS_Call(CTX, method, receiver, argc, argv);
    JS_FreeValue(CTX, method);
    return result;
}

static int instance_of(JSVM_Env env, JSValueConst value, const char *name)
{
    if (!JS_IsObject(value)) return 0;
    JSValue constructor = builtin(env, name);
    if (JS_IsException(constructor)) return -1;
    int result = JS_IsInstanceOf(CTX, value, constructor);
    JS_FreeValue(CTX, constructor);
    return result;
}

NEW_VALUE(CreateMap, construct(env, "Map", 0, NULL))
NEW_VALUE(CreateSet, construct(env, "Set", 0, NULL))
PREDICATE(IsMap, instance_of(env, VALUE(value), "Map"))
PREDICATE(IsSet, instance_of(env, VALUE(value), "Set"))
PREDICATE(IsDate, instance_of(env, VALUE(value), "Date"))
PREDICATE(IsRegExp, instance_of(env, VALUE(value), "RegExp"))
PREDICATE(IsPromise, instance_of(env, VALUE(value), "Promise"))
PREDICATE(IsArraybuffer, instance_of(env, VALUE(value), "ArrayBuffer"))
PREDICATE(IsDataview, instance_of(env, VALUE(value), "DataView"))

JSVM_Status OH_JSVM_CreateSymbol(JSVM_Env env, JSVM_Value description, JSVM_Value *result)
{
    REQUIRE(env && (!description || VALID(description)) && result);
    JSValue constructor = builtin(env, "Symbol");
    JSValue arg = description ? VALUE(description) : JS_UNDEFINED;
    JSValue symbol = JS_Call(CTX, constructor, JS_UNDEFINED, description ? 1 : 0, &arg);
    JS_FreeValue(CTX, constructor);
    return capture(env, symbol, result);
}

JSVM_Status OH_JSVM_SymbolFor(JSVM_Env env, const char *description, size_t length, JSVM_Value *result)
{
    REQUIRE(env && description && result);
    JSValue symbol = builtin(env, "Symbol");
    JSValue arg = JS_NewStringLen(CTX, description, length == SIZE_MAX ? strlen(description) : length);
    JSValue value = call_method(env, symbol, "for", 1, &arg);
    JS_FreeValue(CTX, arg);
    JS_FreeValue(CTX, symbol);
    return capture(env, value, result);
}

#define SYMBOL_PROPERTY(name, key) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value *result) { \
    REQUIRE(env && result); JSValue symbol = builtin(env, "Symbol"); \
    JSValue value = JS_GetPropertyStr(CTX, symbol, key); JS_FreeValue(CTX, symbol); \
    return capture(env, value, result); \
}
SYMBOL_PROPERTY(GetSymbolIterator, "iterator")
SYMBOL_PROPERTY(GetSymbolAsyncIterator, "asyncIterator")
SYMBOL_PROPERTY(GetSymbolHasInstance, "hasInstance")
SYMBOL_PROPERTY(GetSymbolIsConcatSpreadable, "isConcatSpreadable")
SYMBOL_PROPERTY(GetSymbolMatch, "match")
SYMBOL_PROPERTY(GetSymbolReplace, "replace")
SYMBOL_PROPERTY(GetSymbolSearch, "search")
SYMBOL_PROPERTY(GetSymbolSplit, "split")
SYMBOL_PROPERTY(GetSymbolToPrimitive, "toPrimitive")
SYMBOL_PROPERTY(GetSymbolUnscopables, "unscopables")
SYMBOL_PROPERTY(GetSymbolToStringTag, "toStringTag")

JSVM_Status OH_JSVM_CreateRegExp(JSVM_Env env, JSVM_Value value, JSVM_RegExpFlags flags, JSVM_Value *result)
{
    REQUIRE(env && VALID(value) && result);
    if (flags & JSVM_REGEXP_LINEAR) return JSVM_GENERIC_FAILURE;
    const char options[] = "gimyus dv";
    char buf[10];
    size_t n = 0;
    for (unsigned i = 0; i < sizeof(options) - 1; ++i)
        if ((flags & (1u << i)) && options[i] != ' ') buf[n++] = options[i];
    JSValue args[] = { VALUE(value), JS_NewStringLen(CTX, buf, n) };
    JSValue regex = construct(env, "RegExp", 2, args);
    JS_FreeValue(CTX, args[1]);
    return capture(env, regex, result);
}

JSVM_Status OH_JSVM_GetDateValue(JSVM_Env env, JSVM_Value value, double *result)
{
    REQUIRE(env && VALID(value) && result);
    if (instance_of(env, VALUE(value), "Date") != 1) return JSVM_DATE_EXPECTED;
    JSValue number = call_method(env, VALUE(value), "getTime", 0, NULL);
    if (JS_IsException(number)) return JSVM_PENDING_EXCEPTION;
    int code = JS_ToFloat64(CTX, result, number);
    JS_FreeValue(CTX, number);
    return js_status(env, code);
}

JSVM_Status OH_JSVM_GetNamedProperty(JSVM_Env env, JSVM_Value object, const char *name, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && name && result);
    return capture(env, JS_GetPropertyStr(CTX, VALUE(object), name), result);
}

JSVM_Status OH_JSVM_SetNamedProperty(JSVM_Env env, JSVM_Value object, const char *name, JSVM_Value value)
{
    REQUIRE(env && VALID(object) && name && VALID(value));
    return js_status(env, JS_SetPropertyStr(CTX, VALUE(object), name, JS_DupValue(CTX, VALUE(value))));
}

JSVM_Status OH_JSVM_GetElement(JSVM_Env env, JSVM_Value object, uint32_t index, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && result);
    return capture(env, JS_GetPropertyUint32(CTX, VALUE(object), index), result);
}

JSVM_Status OH_JSVM_SetElement(JSVM_Env env, JSVM_Value object, uint32_t index, JSVM_Value value)
{
    REQUIRE(env && VALID(object) && VALID(value));
    return js_status(env, JS_SetPropertyUint32(CTX, VALUE(object), index, JS_DupValue(CTX, VALUE(value))));
}

JSVM_Status OH_JSVM_GetProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && VALID(key) && result);
    JSAtom atom = JS_ValueToAtom(CTX, VALUE(key));
    if (atom == JS_ATOM_NULL) return JSVM_PENDING_EXCEPTION;
    JSValue value = JS_GetProperty(CTX, VALUE(object), atom);
    JS_FreeAtom(CTX, atom);
    return capture(env, value, result);
}

JSVM_Status OH_JSVM_SetProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key, JSVM_Value value)
{
    REQUIRE(env && VALID(object) && VALID(key) && VALID(value));
    JSAtom atom = JS_ValueToAtom(CTX, VALUE(key));
    if (atom == JS_ATOM_NULL) return JSVM_PENDING_EXCEPTION;
    int code = JS_SetProperty(CTX, VALUE(object), atom, JS_DupValue(CTX, VALUE(value)));
    JS_FreeAtom(CTX, atom);
    return js_status(env, code);
}

static JSVM_Status property_test(JSVM_Env env, JSVM_Value object, JSAtom atom,
                                 bool *result, bool own, bool remove)
{
    if (atom == JS_ATOM_NULL) return JSVM_PENDING_EXCEPTION;
    int code = remove ? JS_DeleteProperty(CTX, VALUE(object), atom, 0) :
        own ? JS_GetOwnProperty(CTX, NULL, VALUE(object), atom) :
        JS_HasProperty(CTX, VALUE(object), atom);
    JS_FreeAtom(CTX, atom);
    if (code < 0) return JSVM_PENDING_EXCEPTION;
    *result = code != 0;
    return JSVM_OK;
}

#define KEY_TEST(name, own, remove) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value object, JSVM_Value key, bool *result) { \
    REQUIRE(env && VALID(object) && VALID(key) && result); \
    return property_test(env, object, JS_ValueToAtom(CTX, VALUE(key)), result, own, remove); \
}
KEY_TEST(HasProperty, false, false)
KEY_TEST(HasOwnProperty, true, false)
KEY_TEST(DeleteProperty, false, true)

JSVM_Status OH_JSVM_HasNamedProperty(JSVM_Env env, JSVM_Value object, const char *name, bool *result)
{
    REQUIRE(env && VALID(object) && name && result);
    return property_test(env, object, JS_NewAtom(CTX, name), result, false, false);
}

#define INDEX_TEST(name, remove) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value object, uint32_t index, bool *result) { \
    REQUIRE(env && VALID(object) && result); \
    return property_test(env, object, JS_NewAtomUInt32(CTX, index), result, false, remove); \
}
INDEX_TEST(HasElement, false)
INDEX_TEST(DeleteElement, true)

JSVM_Status OH_JSVM_GetArrayLength(JSVM_Env env, JSVM_Value value, uint32_t *result)
{
    REQUIRE(env && VALID(value) && result);
    if (JS_IsArray(CTX, VALUE(value)) != 1) return JSVM_ARRAY_EXPECTED;
    JSValue length = JS_GetPropertyStr(CTX, VALUE(value), "length");
    int code = JS_ToUint32(CTX, result, length);
    JS_FreeValue(CTX, length);
    return js_status(env, code);
}

JSVM_Status OH_JSVM_GetPrototype(JSVM_Env env, JSVM_Value object, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && result);
    return capture(env, JS_GetPrototype(CTX, VALUE(object)), result);
}

JSVM_Status OH_JSVM_ObjectGetPrototypeOf(JSVM_Env env, JSVM_Value object, JSVM_Value *result)
{
    return OH_JSVM_GetPrototype(env, object, result);
}

JSVM_Status OH_JSVM_ObjectSetPrototypeOf(JSVM_Env env, JSVM_Value object, JSVM_Value prototype)
{
    REQUIRE(env && VALID(object) && VALID(prototype));
    return js_status(env, JS_SetPrototype(CTX, VALUE(object), VALUE(prototype)));
}

static JSVM_Status object_method(JSVM_Env env, JSVM_Value object, const char *method)
{
    JSValue constructor = builtin(env, "Object");
    JSValue arg = VALUE(object);
    JSValue result = call_method(env, constructor, method, 1, &arg);
    JS_FreeValue(CTX, constructor);
    return capture(env, result, NULL);
}

JSVM_Status OH_JSVM_ObjectFreeze(JSVM_Env env, JSVM_Value object)
{
    REQUIRE(env && VALID(object));
    return object_method(env, object, "freeze");
}

JSVM_Status OH_JSVM_ObjectSeal(JSVM_Env env, JSVM_Value object)
{
    REQUIRE(env && VALID(object));
    return object_method(env, object, "seal");
}

JSVM_Status OH_JSVM_GetPropertyNames(JSVM_Env env, JSVM_Value object, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && result);
    const char source[] = "(o)=>{let a=[];for(let k in o)a.push(k);return a}";
    JSValue helper = JS_Eval(CTX, source, sizeof(source) - 1,
                             "<jsvm>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(helper)) return JSVM_PENDING_EXCEPTION;
    JSValue arg = VALUE(object);
    JSValue array = JS_Call(CTX, helper, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(CTX, helper);
    return capture(env, array, result);
}

JSVM_Status OH_JSVM_CoerceToString(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    REQUIRE(env && VALID(value) && result);
    return capture(env, JS_ToString(CTX, VALUE(value)), result);
}

static JSVM_Status coerce(JSVM_Env env, JSVM_Value value, const char *name, JSVM_Value *result)
{
    JSValue function = builtin(env, name);
    JSValue arg = VALUE(value);
    JSValue output = JS_Call(CTX, function, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(CTX, function);
    return capture(env, output, result);
}

#define COERCE(name, builtinName) \
JSVM_Status OH_JSVM_##name(JSVM_Env env, JSVM_Value value, JSVM_Value *result) { \
    REQUIRE(env && VALID(value) && result); return coerce(env, value, builtinName, result); \
}
COERCE(CoerceToNumber, "Number")
COERCE(CoerceToBool, "Boolean")
COERCE(CoerceToBigInt, "BigInt")
COERCE(CoerceToObject, "Object")

JSVM_Status OH_JSVM_JsonParse(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    REQUIRE(env && VALID(value) && result);
    size_t length;
    const char *str = JS_ToCStringLen(CTX, &length, VALUE(value));
    if (!str) return JSVM_PENDING_EXCEPTION;
    JSValue parsed = JS_ParseJSON(CTX, str, length, "<json>");
    JS_FreeCString(CTX, str);
    return capture(env, parsed, result);
}

JSVM_Status OH_JSVM_JsonStringify(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    REQUIRE(env && VALID(value) && result);
    return capture(env, JS_JSONStringify(CTX, VALUE(value), JS_UNDEFINED, JS_UNDEFINED), result);
}

/* Native callbacks own their copied descriptor in a QuickJS object. */
static JSClassID callback_class;
static pthread_once_t callback_class_once = PTHREAD_ONCE_INIT;

static void callback_finalizer(JSRuntime *runtime, JSValue value)
{
    (void)runtime;
    free(JS_GetOpaque(value, callback_class));
}

static void init_callback_class(void)
{
    JS_NewClassID(&callback_class);
}

static JSValue native_callback(JSContext *context, JSValueConst receiver, int argc,
                               JSValueConst *argv, int magic, JSValue *data)
{
    JSVM_Env env = JS_GetContextOpaque(context);
    JSVM_Callback cb = JS_GetOpaque(data[0], callback_class);
    if (!env || !cb) return JS_ThrowInternalError(context, "Invalid JSVM callback");
    JSVM_HandleScope scope;
    if (OH_JSVM_OpenHandleScope(env, &scope) != JSVM_OK) return JS_ThrowOutOfMemory(context);
    JSValueConst target = JS_UNDEFINED;
    if (magic && argc > 0) {
        target = argv[0];
        --argc;
        ++argv;
    }
    JSVM_Value *args = argc ? calloc(argc, sizeof(*args)) : NULL;
    JSValue output = JS_EXCEPTION;
    struct JSVM_CallbackInfo__ info = { .argc = argc, .argv = args, .data = cb->data };
    if ((argc && !args) || capture(env, JS_DupValue(context, receiver), &info.receiver) != JSVM_OK)
        goto cleanup;
    if (!JS_IsUndefined(target) && capture(env, JS_DupValue(context, target), &info.target) != JSVM_OK)
        goto cleanup;
    for (int i = 0; i < argc; ++i)
        if (capture(env, JS_DupValue(context, argv[i]), &args[i]) != JSVM_OK) goto cleanup;
    JSVM_Value returned = cb->callback(env, &info);
    if (JS_HasException(context)) output = JS_EXCEPTION;
    else output = returned && VALID(returned) ? JS_DupValue(context, VALUE(returned)) : JS_UNDEFINED;
cleanup:
    free(args);
    OH_JSVM_CloseHandleScope(env, scope);
    if (JS_IsException(output) && !JS_HasException(context)) return JS_ThrowOutOfMemory(context);
    return output;
}

static JSValue make_native_function(JSVM_Env env, const char *name, size_t length, JSVM_Callback cb, bool constructor)
{
    if (!cb || !cb->callback) return JS_ThrowTypeError(CTX, "Missing native callback");
    pthread_once(&callback_class_once, init_callback_class);
    if (!JS_IsRegisteredClass(env->vm->runtime, callback_class)) {
        const JSClassDef def = { .class_name = "JSVMCallback", .finalizer = callback_finalizer };
        if (JS_NewClass(env->vm->runtime, callback_class, &def) < 0) return JS_ThrowOutOfMemory(CTX);
    }
    JSValue holder = JS_NewObjectClass(CTX, callback_class);
    if (JS_IsException(holder)) return holder;
    JSVM_Callback copy = malloc(sizeof(*copy));
    if (!copy) {
        JS_FreeValue(CTX, holder);
        return JS_ThrowOutOfMemory(CTX);
    }
    *copy = *cb;
    JS_SetOpaque(holder, copy);
    JSValue function = JS_NewCFunctionData(CTX, native_callback, 0, constructor, 1, &holder);
    JS_FreeValue(CTX, holder);
    if (name && !JS_IsException(function)) {
        JSValue string = JS_NewStringLen(CTX, name, length == SIZE_MAX ? strlen(name) : length);
        if (JS_DefinePropertyValueStr(CTX, function, "name", string, JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeValue(CTX, function);
            return JS_EXCEPTION;
        }
    }
    return function;
}

static JSValue make_function(JSVM_Env env, const char *name, size_t length, JSVM_Callback cb)
{
    return make_native_function(env, name, length, cb, false);
}

JSVM_Status OH_JSVM_CreateFunction(JSVM_Env env, const char *name, size_t length,
                                  JSVM_Callback cb, JSVM_Value *result)
{
    REQUIRE(env && cb && result);
    return capture(env, make_function(env, name, length, cb), result);
}

JSVM_Status OH_JSVM_GetCbInfo(JSVM_Env env, JSVM_CallbackInfo info, size_t *argc,
                             JSVM_Value *argv, JSVM_Value *thisArg, void **data)
{
    REQUIRE(env && info && (!argv || argc));
    if (argc) {
        size_t capacity = *argc;
        if (argv) {
            size_t i = 0;
            for (; i < capacity && i < info->argc; ++i) argv[i] = info->argv[i];
            for (; i < capacity; ++i) {
                JSVM_Status code = OH_JSVM_GetUndefined(env, &argv[i]);
                if (code != JSVM_OK) return code;
            }
        }
        *argc = info->argc;
    }
    if (thisArg) *thisArg = info->receiver;
    if (data) *data = info->data;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetNewTarget(JSVM_Env env, JSVM_CallbackInfo info, JSVM_Value *result)
{
    REQUIRE(env && info && result);
    *result = info->target;
    return JSVM_OK;
}

static JSVM_Status invoke(JSVM_Env env, JSVM_Value receiver, JSVM_Value function,
                          size_t argc, const JSVM_Value *argv, JSVM_Value *result, bool constructor)
{
    REQUIRE(env && VALID(function) && (!receiver || VALID(receiver)) &&
            argc <= INT_MAX && (!argc || argv));
    JSValue *args = argc ? malloc(argc * sizeof(*args)) : NULL;
    if (argc && !args) return JSVM_GENERIC_FAILURE;
    for (size_t i = 0; i < argc; ++i) {
        if (!VALID(argv[i])) {
            free(args);
            return JSVM_INVALID_ARG;
        }
        args[i] = VALUE(argv[i]);
    }
    ++env->vm->js_depth;
    JSValue output = constructor ? JS_CallConstructor(CTX, VALUE(function), argc, args) :
        JS_Call(CTX, VALUE(function), receiver ? VALUE(receiver) : JS_UNDEFINED, argc, args);
    free(args);
    return finish_js_call(env, output, result);
}

JSVM_Status OH_JSVM_CallFunction(JSVM_Env env, JSVM_Value receiver, JSVM_Value function,
                                size_t argc, const JSVM_Value *argv, JSVM_Value *result)
{
    return invoke(env, receiver, function, argc, argv, result, false);
}

JSVM_Status OH_JSVM_NewInstance(JSVM_Env env, JSVM_Value constructor, size_t argc,
                               const JSVM_Value *argv, JSVM_Value *result)
{
    return invoke(env, NULL, constructor, argc, argv, result, true);
}

JSVM_Status OH_JSVM_DefineProperties(JSVM_Env env, JSVM_Value object, size_t count,
                                    const JSVM_PropertyDescriptor *properties)
{
    REQUIRE(env && VALID(object) && (!count || properties));
    for (size_t i = 0; i < count; ++i) {
        const JSVM_PropertyDescriptor *p = &properties[i];
        REQUIRE(p->utf8name || VALID(p->name));
        JSAtom atom = p->utf8name ? JS_NewAtom(CTX, p->utf8name) : JS_ValueToAtom(CTX, VALUE(p->name));
        if (atom == JS_ATOM_NULL) return JSVM_PENDING_EXCEPTION;
        int flags;
        /* JSVM and QuickJS assign different bits to writable/configurable. */
        flags = JS_PROP_THROW;
        if (p->attributes & JSVM_WRITABLE) flags |= JS_PROP_WRITABLE;
        if (p->attributes & JSVM_ENUMERABLE) flags |= JS_PROP_ENUMERABLE;
        if (p->attributes & JSVM_CONFIGURABLE) flags |= JS_PROP_CONFIGURABLE;
        int code;
        if (p->getter || p->setter) {
            JSValue getter = p->getter ? make_function(env, NULL, 0, p->getter) : JS_UNDEFINED;
            if (JS_IsException(getter)) {
                JS_FreeAtom(CTX, atom);
                return JSVM_PENDING_EXCEPTION;
            }
            JSValue setter = p->setter ? make_function(env, NULL, 0, p->setter) : JS_UNDEFINED;
            if (JS_IsException(setter)) {
                JS_FreeValue(CTX, getter);
                JS_FreeAtom(CTX, atom);
                return JSVM_PENDING_EXCEPTION;
            }
            code = JS_DefinePropertyGetSet(CTX, VALUE(object), atom, getter, setter, flags);
        } else {
            JSValue value = p->method ? make_function(env, p->utf8name, SIZE_MAX, p->method) :
                p->value && VALID(p->value) ? JS_DupValue(CTX, VALUE(p->value)) : JS_UNDEFINED;
            if (JS_IsException(value)) {
                JS_FreeAtom(CTX, atom);
                return JSVM_PENDING_EXCEPTION;
            }
            code = JS_DefinePropertyValue(CTX, VALUE(object), atom, value, flags);
        }
        JS_FreeAtom(CTX, atom);
        if (code < 0) return JSVM_PENDING_EXCEPTION;
    }
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CreatePromise(JSVM_Env env, JSVM_Deferred *deferred, JSVM_Value *promise)
{
    REQUIRE(env && deferred && promise);
    *deferred = NULL;
    JSVM_Deferred d = calloc(1, sizeof(*d));
    if (!d) return JSVM_GENERIC_FAILURE;
    JSValue value = JS_NewPromiseCapability(CTX, d->functions);
    if (JS_IsException(value)) {
        free(d);
        return JSVM_PENDING_EXCEPTION;
    }
    JSVM_Status code = capture(env, value, promise);
    if (code != JSVM_OK) {
        JS_FreeValue(CTX, d->functions[0]);
        JS_FreeValue(CTX, d->functions[1]);
        free(d);
        return code;
    }
    d->env = env;
    d->next = env->deferreds;
    env->deferreds = d;
    *deferred = d;
    return JSVM_OK;
}

static JSVM_Status settle(JSVM_Env env, JSVM_Deferred deferred, JSVM_Value value, int reject)
{
    REQUIRE(env && deferred && deferred->env == env && VALID(value));
    JSVM_Deferred *link = &env->deferreds;
    while (*link && *link != deferred) link = &(*link)->next;
    if (!*link) return JSVM_INVALID_ARG;
    JSValue arg = VALUE(value);
    JSValue result = JS_Call(CTX, deferred->functions[reject], JS_UNDEFINED, 1, &arg);
    *link = deferred->next;
    JS_FreeValue(CTX, deferred->functions[0]);
    JS_FreeValue(CTX, deferred->functions[1]);
    free(deferred);
    return capture(env, result, NULL);
}

JSVM_Status OH_JSVM_ResolveDeferred(JSVM_Env env, JSVM_Deferred deferred, JSVM_Value value)
{
    return settle(env, deferred, value, 0);
}

JSVM_Status OH_JSVM_RejectDeferred(JSVM_Env env, JSVM_Deferred deferred, JSVM_Value value)
{
    return settle(env, deferred, value, 1);
}

JSVM_Status OH_JSVM_PromiseRegisterHandler(JSVM_Env env, JSVM_Value promise,
              JSVM_Value fulfilled, JSVM_Value rejected, JSVM_Value *result)
{
    REQUIRE(env && VALID(promise) && (!fulfilled || VALID(fulfilled)) && (!rejected || VALID(rejected)));
    JSValue args[] = { fulfilled ? VALUE(fulfilled) : JS_UNDEFINED, rejected ? VALUE(rejected) : JS_UNDEFINED };
    return capture(env, call_method(env, VALUE(promise), "then", 2, args), result);
}

JSVM_Status OH_JSVM_SetInstanceData(JSVM_Env env, void *data, JSVM_Finalize cb, void *hint)
{
    REQUIRE(env);
    env->instance_data = data;
    env->instance_finalizer = cb;
    env->instance_hint = hint;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetInstanceData(JSVM_Env env, void **data)
{
    REQUIRE(env && data);
    *data = env->instance_data;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_MemoryPressureNotification(JSVM_Env env, JSVM_MemoryPressureLevel level)
{
    REQUIRE(env);
    if (level != JSVM_MEMORY_PRESSURE_LEVEL_NONE) JS_RunGC(env->vm->runtime);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetHeapStatistics(JSVM_VM vm, JSVM_HeapStatistics *result)
{
    REQUIRE(vm && result);
    JSMemoryUsage usage;
    JS_ComputeMemoryUsage(vm->runtime, &usage);
    memset(result, 0, sizeof(*result));
    result->totalHeapSize = usage.malloc_size;
    result->usedHeapSize = usage.memory_used_size;
    result->mallocedMemory = usage.malloc_size;
    result->heapSizeLimit = vm->memory_limit;
    for (JSVM_Env env = vm->environments; env; env = env->next) {
        ++result->numberOfNativeContexts;
        result->externalMemory += env->external_memory;
    }
    return JSVM_OK;
}

JSVM_Status OH_JSVM_AdjustExternalMemory(JSVM_Env env, int64_t change, int64_t *result)
{
    REQUIRE(env && result);
    if (change > 0 && env->external_memory > INT64_MAX - change) return JSVM_INVALID_ARG;
    if (change < 0 && change < -env->external_memory) env->external_memory = 0;
    else env->external_memory += change;
    *result = env->external_memory;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_AcquireLock(JSVM_Env env)
{
    REQUIRE(env);
    JSVM_VM vm = env->vm;
    if (pthread_mutex_lock(&vm->lock)) return JSVM_GENERIC_FAILURE;
    vm->owner = pthread_self();
    ++vm->lock_depth;
    JS_UpdateStackTop(vm->runtime);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_ReleaseLock(JSVM_Env env)
{
    REQUIRE(env);
    JSVM_VM vm = env->vm;
    if (!vm->lock_depth || !pthread_equal(vm->owner, pthread_self())) return JSVM_INVALID_ARG;
    --vm->lock_depth;
    return pthread_mutex_unlock(&vm->lock) ? JSVM_GENERIC_FAILURE : JSVM_OK;
}

JSVM_Status OH_JSVM_IsLocked(JSVM_Env env, bool *result)
{
    REQUIRE(env && result);
    JSVM_VM vm = env->vm;
    *result = vm->lock_depth && pthread_equal(vm->owner, pthread_self());
    return JSVM_OK;
}

/* QuickJS accepts UTF-8 encoded surrogate code units (CESU-8). This preserves
 * lone JavaScript UTF-16 surrogates as well as supplementary characters. */
static JSVM_Status create_code_units(JSVM_Env env, const void *str, size_t length,
                                    bool utf16, JSVM_Value *result)
{
    if (length > (SIZE_MAX - 1) / 3) return JSVM_INVALID_ARG;
    char *buffer = malloc(length * 3 + 1);
    if (!buffer) return JSVM_GENERIC_FAILURE;
    size_t n = 0;
    for (size_t i = 0; i < length; ++i) {
        unsigned unit = utf16 ? ((const char16_t *)str)[i] : ((const unsigned char *)str)[i];
        if (unit < 0x80) buffer[n++] = unit;
        else if (unit < 0x800) {
            buffer[n++] = 0xc0 | (unit >> 6);
            buffer[n++] = 0x80 | (unit & 63);
        } else {
            buffer[n++] = 0xe0 | (unit >> 12);
            buffer[n++] = 0x80 | ((unit >> 6) & 63);
            buffer[n++] = 0x80 | (unit & 63);
        }
    }
    buffer[n] = 0;
    JSVM_Status code = capture(env, JS_NewStringLen(CTX, buffer, n), result);
    free(buffer);
    return code;
}

JSVM_Status OH_JSVM_CreateStringLatin1(JSVM_Env env, const char *str, size_t length, JSVM_Value *result)
{
    REQUIRE(env && str && result);
    return create_code_units(env, str, length == SIZE_MAX ? strlen(str) : length, false, result);
}

JSVM_Status OH_JSVM_CreateStringUtf16(JSVM_Env env, const char16_t *str, size_t length, JSVM_Value *result)
{
    REQUIRE(env && str && result);
    if (length == SIZE_MAX) {
        length = 0;
        while (str[length]) ++length;
    }
    return create_code_units(env, str, length, true, result);
}

static JSVM_Status get_code_units(JSVM_Env env, JSVM_Value value, void *buf, size_t size,
                                 size_t *result, bool utf16)
{
    REQUIRE(env && VALID(value) && (buf || result));
    if (!JS_IsString(VALUE(value))) return JSVM_STRING_EXPECTED;
    size_t length;
    const unsigned char *str = (const unsigned char *)JS_ToCStringLen2(CTX, &length, VALUE(value), true);
    if (!str) return JSVM_PENDING_EXCEPTION;
    size_t i = 0, n = 0;
    while (i < length && (!buf || (size && n < size - 1))) {
        unsigned unit = str[i++];
        if (unit >= 0xe0) {
            unit &= 15;
            unit = (unit << 6) | (str[i++] & 63);
            unit = (unit << 6) | (str[i++] & 63);
        } else if (unit >= 0xc0) {
            unit &= 31;
            unit = (unit << 6) | (str[i++] & 63);
        }
        if (buf) {
            if (utf16) ((char16_t *)buf)[n] = unit;
            else ((unsigned char *)buf)[n] = unit;
        }
        ++n;
    }
    if (buf && size) {
        if (utf16) ((char16_t *)buf)[n] = 0;
        else ((char *)buf)[n] = 0;
    }
    JS_FreeCString(CTX, (const char *)str);
    if (result) *result = n;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetValueStringLatin1(JSVM_Env env, JSVM_Value value, char *buf,
                                        size_t size, size_t *result)
{
    return get_code_units(env, value, buf, size, result, false);
}

JSVM_Status OH_JSVM_GetValueStringUtf16(JSVM_Env env, JSVM_Value value, char16_t *buf,
                                       size_t size, size_t *result)
{
    return get_code_units(env, value, buf, size, result, true);
}

JSVM_Status OH_JSVM_CreateExternalStringLatin1(JSVM_Env env, char *str, size_t length,
                    JSVM_Finalize cb, void *hint, JSVM_Value *result, bool *copied)
{
    JSVM_Status code = OH_JSVM_CreateStringLatin1(env, str, length, result);
    if (code == JSVM_OK) {
        if (copied) *copied = true;
        if (cb) cb(env, str, hint);
    }
    return code;
}

JSVM_Status OH_JSVM_CreateExternalStringUtf16(JSVM_Env env, char16_t *str, size_t length,
                    JSVM_Finalize cb, void *hint, JSVM_Value *result, bool *copied)
{
    JSVM_Status code = OH_JSVM_CreateStringUtf16(env, str, length, result);
    if (code == JSVM_OK) {
        if (copied) *copied = true;
        if (cb) cb(env, str, hint);
    }
    return code;
}

JSVM_Status OH_JSVM_CreateArraybuffer(JSVM_Env env, size_t length, void **data, JSVM_Value *result)
{
    REQUIRE(env && result);
    JSValue arg = JS_NewInt64(CTX, length);
    JSValue buffer = construct(env, "ArrayBuffer", 1, &arg);
    if (JS_IsException(buffer)) return JSVM_PENDING_EXCEPTION;
    if (data) *data = JS_GetArrayBuffer(CTX, &length, buffer);
    return capture(env, buffer, result);
}

JSVM_Status OH_JSVM_GetArraybufferInfo(JSVM_Env env, JSVM_Value buffer, void **data, size_t *length)
{
    REQUIRE(env && VALID(buffer));
    size_t size = 0;
    void *bytes = JS_GetArrayBuffer(CTX, &size, VALUE(buffer));
    if (JS_HasException(CTX)) return JSVM_PENDING_EXCEPTION;
    if (data) *data = bytes;
    if (length) *length = size;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_DetachArraybuffer(JSVM_Env env, JSVM_Value buffer)
{
    REQUIRE(env && VALID(buffer));
    if (instance_of(env, VALUE(buffer), "ArrayBuffer") != 1) return JSVM_ARRAYBUFFER_EXPECTED;
    JS_DetachArrayBuffer(CTX, VALUE(buffer));
    return JSVM_OK;
}

JSVM_Status OH_JSVM_IsDetachedArraybuffer(JSVM_Env env, JSVM_Value buffer, bool *result)
{
    REQUIRE(env && VALID(buffer) && result);
    *result = false;
    if (instance_of(env, VALUE(buffer), "ArrayBuffer") != 1) return JSVM_OK;
    size_t length;
    JS_GetArrayBuffer(CTX, &length, VALUE(buffer));
    if (JS_HasException(CTX)) {
        JS_FreeValue(CTX, JS_GetException(CTX));
        *result = true;
    }
    return JSVM_OK;
}

static const char *const typed_names[] = {
    "Int8Array", "Uint8Array", "Uint8ClampedArray", "Int16Array", "Uint16Array",
    "Int32Array", "Uint32Array", "Float32Array", "Float64Array", "BigInt64Array", "BigUint64Array"
};

static int typed_type(JSVM_Env env, JSValueConst value)
{
    for (size_t i = 0; i < sizeof(typed_names) / sizeof(typed_names[0]); ++i)
        if (instance_of(env, value, typed_names[i]) == 1) return i;
    return -1;
}

PREDICATE(IsTypedarray, typed_type(env, VALUE(value)) >= 0)

JSVM_Status OH_JSVM_CreateTypedarray(JSVM_Env env, JSVM_TypedarrayType type, size_t length,
                               JSVM_Value buffer, size_t offset, JSVM_Value *result)
{
    REQUIRE(env && VALID(buffer) && result && (unsigned)type < sizeof(typed_names) / sizeof(typed_names[0]));
    JSValue args[] = { VALUE(buffer), JS_NewInt64(CTX, offset), JS_NewInt64(CTX, length) };
    return capture(env, construct(env, typed_names[type], 3, args), result);
}

JSVM_Status OH_JSVM_GetTypedarrayInfo(JSVM_Env env, JSVM_Value value, JSVM_TypedarrayType *type,
                        size_t *length, void **data, JSVM_Value *buffer, size_t *offset)
{
    REQUIRE(env && VALID(value));
    int kind = typed_type(env, VALUE(value));
    if (kind < 0) return JSVM_INVALID_ARG;
    size_t byteOffset, byteLength, elementSize;
    JSValue array = JS_GetTypedArrayBuffer(CTX, VALUE(value), &byteOffset, &byteLength, &elementSize);
    if (JS_IsException(array)) return JSVM_PENDING_EXCEPTION;
    if (data) {
        size_t size;
        uint8_t *bytes = JS_GetArrayBuffer(CTX, &size, array);
        *data = bytes ? bytes + byteOffset : NULL;
    }
    if (type) *type = kind;
    if (length) *length = byteLength / elementSize;
    if (offset) *offset = byteOffset;
    return capture(env, array, buffer);
}

JSVM_Status OH_JSVM_CreateDataview(JSVM_Env env, size_t length, JSVM_Value buffer,
                                 size_t offset, JSVM_Value *result)
{
    REQUIRE(env && VALID(buffer) && result);
    JSValue args[] = { VALUE(buffer), JS_NewInt64(CTX, offset), JS_NewInt64(CTX, length) };
    return capture(env, construct(env, "DataView", 3, args), result);
}

JSVM_Status OH_JSVM_GetDataviewInfo(JSVM_Env env, JSVM_Value value, size_t *length,
                                   void **data, JSVM_Value *buffer, size_t *offset)
{
    REQUIRE(env && VALID(value));
    if (instance_of(env, VALUE(value), "DataView") != 1) return JSVM_INVALID_ARG;
    JSValue byteLength = JS_GetPropertyStr(CTX, VALUE(value), "byteLength");
    JSValue byteOffset = JS_GetPropertyStr(CTX, VALUE(value), "byteOffset");
    uint64_t len, off;
    int code = JS_ToIndex(CTX, &len, byteLength);
    if (!code) code = JS_ToIndex(CTX, &off, byteOffset);
    JS_FreeValue(CTX, byteLength);
    JS_FreeValue(CTX, byteOffset);
    if (code) return JSVM_PENDING_EXCEPTION;
    JSValue array = JS_GetPropertyStr(CTX, VALUE(value), "buffer");
    if (JS_IsException(array)) return JSVM_PENDING_EXCEPTION;
    if (data) {
        size_t size;
        uint8_t *bytes = JS_GetArrayBuffer(CTX, &size, array);
        *data = bytes ? bytes + off : NULL;
    }
    if (length) *length = len;
    if (offset) *offset = off;
    return capture(env, array, buffer);
}

static JSVM_Status create_error(JSVM_Env env, JSVM_Value code, JSVM_Value message,
                               const char *name, JSVM_Value *result)
{
    REQUIRE(env && (!code || VALID(code)) && VALID(message) && result);
    JSValue argument = VALUE(message);
    JSValue error = construct(env, name, 1, &argument);
    if (!JS_IsException(error) && code &&
        JS_SetPropertyStr(CTX, error, "code", JS_DupValue(CTX, VALUE(code))) < 0) {
        JS_FreeValue(CTX, error);
        return JSVM_PENDING_EXCEPTION;
    }
    return capture(env, error, result);
}

#define ERROR_API(name) \
JSVM_Status OH_JSVM_Create##name(JSVM_Env env, JSVM_Value code, JSVM_Value message, JSVM_Value *result) { \
    return create_error(env, code, message, #name, result); \
} \
JSVM_Status OH_JSVM_Throw##name(JSVM_Env env, const char *code, const char *message) { \
    REQUIRE(env && message); \
    JSVM_Value c = NULL, m, error; \
    JSVM_Status st = OH_JSVM_CreateStringUtf8(env, message, SIZE_MAX, &m); \
    if (st == JSVM_OK && code) st = OH_JSVM_CreateStringUtf8(env, code, SIZE_MAX, &c); \
    if (st == JSVM_OK) st = create_error(env, c, m, #name, &error); \
    if (st == JSVM_OK) st = OH_JSVM_Throw(env, error); return st; \
}
ERROR_API(Error)
ERROR_API(TypeError)
ERROR_API(RangeError)
ERROR_API(SyntaxError)

JSVM_Status OH_JSVM_CreateProxy(JSVM_Env env, JSVM_Value target, JSVM_Value handler, JSVM_Value *result)
{
    REQUIRE(env && VALID(target) && VALID(handler) && result);
    JSValue args[] = { VALUE(target), VALUE(handler) };
    return capture(env, construct(env, "Proxy", 2, args), result);
}

JSVM_Status OH_JSVM_Equals(JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs, bool *result)
{
    REQUIRE(env && VALID(lhs) && VALID(rhs) && result);
    const char source[] = "(a,b)=>a==b";
    JSValue fn = JS_Eval(CTX, source, sizeof(source) - 1, "<jsvm>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(fn)) return JSVM_PENDING_EXCEPTION;
    JSValue args[] = { VALUE(lhs), VALUE(rhs) };
    JSValue value = JS_Call(CTX, fn, JS_UNDEFINED, 2, args);
    JS_FreeValue(CTX, fn);
    if (JS_IsException(value)) return JSVM_PENDING_EXCEPTION;
    *result = JS_ToBool(CTX, value);
    JS_FreeValue(CTX, value);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_DefineClass(JSVM_Env env, const char *name, size_t length, JSVM_Callback constructor,
                               size_t count, const JSVM_PropertyDescriptor *properties, JSVM_Value *result)
{
    REQUIRE(env && name && constructor && result && (!count || properties));
    JSValue native = make_native_function(env, NULL, 0, constructor, true);
    if (JS_IsException(native)) return JSVM_PENDING_EXCEPTION;
    const char source[] = "(native)=>function(...args){return native.call(this,new.target,...args)}";
    JSValue factory = JS_Eval(CTX, source, sizeof(source) - 1, "<jsvm>", JS_EVAL_TYPE_GLOBAL);
    JSValue function = JS_IsException(factory) ? JS_EXCEPTION :
        JS_Call(CTX, factory, JS_UNDEFINED, 1, &native);
    JS_FreeValue(CTX, factory);
    JS_FreeValue(CTX, native);
    if (JS_IsException(function)) return JSVM_PENDING_EXCEPTION;
    JSValue string = JS_NewStringLen(CTX, name, length == SIZE_MAX ? strlen(name) : length);
    if (JS_DefinePropertyValueStr(CTX, function, "name", string, JS_PROP_CONFIGURABLE) < 0) {
        JS_FreeValue(CTX, function);
        return JSVM_PENDING_EXCEPTION;
    }
    JSVM_Value klass, prototype;
    JSVM_Status code = capture(env, function, &klass);
    if (code == JSVM_OK) code = OH_JSVM_GetNamedProperty(env, klass, "prototype", &prototype);
    for (size_t i = 0; code == JSVM_OK && i < count; ++i)
        code = OH_JSVM_DefineProperties(env, properties[i].attributes & JSVM_STATIC ? klass : prototype,
                                      1, &properties[i]);
    if (code == JSVM_OK) *result = klass;
    return code;
}

JSVM_Status OH_JSVM_DefineClassWithOptions(JSVM_Env env, const char *name, size_t length,
              JSVM_Callback constructor, size_t count, const JSVM_PropertyDescriptor *properties,
              JSVM_Value parent, size_t optionCount, JSVM_DefineClassOptions options[], JSVM_Value *result)
{
    (void)options;
    REQUIRE(!parent || VALID(parent));
    if (optionCount) return JSVM_GENERIC_FAILURE;
    JSVM_Status code = OH_JSVM_DefineClass(env, name, length, constructor, count, properties, result);
    if (code == JSVM_OK && parent) {
        JSVM_Value proto, parentProto;
        code = OH_JSVM_GetNamedProperty(env, *result, "prototype", &proto);
        if (code == JSVM_OK) code = OH_JSVM_GetNamedProperty(env, parent, "prototype", &parentProto);
        if (code == JSVM_OK) code = OH_JSVM_ObjectSetPrototypeOf(env, proto, parentProto);
        if (code == JSVM_OK) code = OH_JSVM_ObjectSetPrototypeOf(env, *result, parent);
    }
    return code;
}

JSVM_Status OH_JSVM_CreateFunctionWithScript(JSVM_Env env, const char *name, size_t length,
                      size_t argc, const JSVM_Value *argv, JSVM_Value script, JSVM_Value *result)
{
    REQUIRE(env && VALID(script) && result && argc < INT_MAX && (!argc || argv));
    JSValue *args = malloc((argc + 1) * sizeof(*args));
    if (!args) return JSVM_GENERIC_FAILURE;
    for (size_t i = 0; i < argc; ++i) {
        if (!VALID(argv[i])) {
            free(args);
            return JSVM_INVALID_ARG;
        }
        args[i] = VALUE(argv[i]);
    }
    args[argc] = VALUE(script);
    JSValue function = construct(env, "Function", argc + 1, args);
    free(args);
    if (!JS_IsException(function) && name) {
        JSValue string = JS_NewStringLen(CTX, name, length == SIZE_MAX ? strlen(name) : length);
        if (JS_DefinePropertyValueStr(CTX, function, "name", string, JS_PROP_CONFIGURABLE) < 0) {
            JS_FreeValue(CTX, function);
            return JSVM_PENDING_EXCEPTION;
        }
    }
    return capture(env, function, result);
}

JSVM_Status OH_JSVM_CreateBigintWords(JSVM_Env env, int sign, size_t count,
                                    const uint64_t *words, JSVM_Value *result)
{
    REQUIRE(env && result && (!count || words) && count < (SIZE_MAX - 3) / 16);
    while (count && !words[count - 1]) --count;
    if (!count) return OH_JSVM_CreateBigintUint64(env, 0, result);
    char *hex = malloc(count * 16 + 3);
    if (!hex) return JSVM_GENERIC_FAILURE;
    static const char digits[] = "0123456789abcdef";
    hex[0] = '0';
    hex[1] = 'x';
    for (size_t i = 0; i < count; ++i) {
        uint64_t word = words[count - 1 - i];
        for (unsigned j = 0; j < 16; ++j)
            hex[2 + 16 * i + j] = digits[(word >> (60 - 4 * j)) & 15];
    }
    hex[2 + count * 16] = 0;
    JSValue arg = JS_NewStringLen(CTX, hex, count * 16 + 2);
    free(hex);
    JSValue fn = builtin(env, "BigInt");
    JSValue number = JS_Call(CTX, fn, JS_UNDEFINED, 1, &arg);
    JS_FreeValue(CTX, arg);
    JS_FreeValue(CTX, fn);
    if (sign && !JS_IsException(number)) {
        const char source[] = "x=>-x";
        JSValue neg = JS_Eval(CTX, source, sizeof(source) - 1, "<jsvm>", JS_EVAL_TYPE_GLOBAL);
        JSValue out = JS_Call(CTX, neg, JS_UNDEFINED, 1, &number);
        JS_FreeValue(CTX, neg);
        JS_FreeValue(CTX, number);
        number = out;
    }
    return capture(env, number, result);
}

JSVM_Status OH_JSVM_GetValueBigintWords(JSVM_Env env, JSVM_Value value, int *sign,
                                     size_t *count, uint64_t *words)
{
    REQUIRE(env && VALID(value) && count);
    if (!JS_IsBigInt(CTX, VALUE(value))) return JSVM_BIGINT_EXPECTED;
    JSValue radix = JS_NewInt32(CTX, 16);
    JSValue hex = call_method(env, VALUE(value), "toString", 1, &radix);
    if (JS_IsException(hex)) return JSVM_PENDING_EXCEPTION;
    size_t len;
    const char *str = JS_ToCStringLen(CTX, &len, hex);
    JS_FreeValue(CTX, hex);
    if (!str) return JSVM_PENDING_EXCEPTION;
    bool negative = len && str[0] == '-';
    if (sign) *sign = negative;
    size_t digits = len - negative;
    size_t needed = (digits + 15) / 16;
    if (digits == 1 && str[negative] == '0') needed = 0;
    if (words) {
        size_t limit = *count < needed ? *count : needed;
        for (size_t i = 0; i < limit; ++i) {
            uint64_t word = 0;
            for (size_t j = 0; j < 16 && i * 16 + j < digits; ++j) {
                char c = str[len - 1 - i * 16 - j];
                word |= (uint64_t)(c <= '9' ? c - '0' : c - 'a' + 10) << (4 * j);
            }
            words[i] = word;
        }
    }
    *count = needed;
    JS_FreeCString(CTX, str);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_GetValueBigintUint64(JSVM_Env env, JSVM_Value value, uint64_t *result, bool *lossless)
{
    REQUIRE(result && lossless);
    uint64_t word = 0;
    size_t count = 1;
    int sign;
    JSVM_Status code = OH_JSVM_GetValueBigintWords(env, value, &sign, &count, &word);
    if (code == JSVM_OK) {
        *result = sign ? 0 - word : word;
        *lossless = !sign && count <= 1;
    }
    return code;
}

JSVM_Status OH_JSVM_GetValueBigintInt64(JSVM_Env env, JSVM_Value value, int64_t *result, bool *lossless)
{
    REQUIRE(result && lossless);
    uint64_t word = 0;
    size_t count = 1;
    int sign;
    JSVM_Status code = OH_JSVM_GetValueBigintWords(env, value, &sign, &count, &word);
    if (code == JSVM_OK) {
        uint64_t bits = sign ? 0 - word : word;
        memcpy(result, &bits, sizeof(bits));
        *lossless = count <= 1 && word <= (uint64_t)INT64_MAX + sign;
    }
    return code;
}

typedef struct NativeFinalizer {
    JSVM_Finalize callback;
    void *data;
    void *hint;
    struct NativeFinalizer *next;
} NativeFinalizer;

typedef struct NativeMetadata {
    JSVM_Env env;
    struct NativeMetadata *next;
    NativeFinalizer *finalizers;
    NativeFinalizer *wrap;
    JSVM_TypeTag tag;
    bool has_tag;
    bool external;
} NativeMetadata;

static JSClassID metadata_class;
static pthread_once_t metadata_class_once = PTHREAD_ONCE_INIT;

static void run_finalizers(NativeMetadata *metadata)
{
    while (metadata->finalizers) {
        NativeFinalizer *f = metadata->finalizers;
        metadata->finalizers = f->next;
        if (f->callback) f->callback(metadata->env, f->data, f->hint);
        free(f);
    }
    if (metadata->wrap) {
        NativeFinalizer *f = metadata->wrap;
        metadata->wrap = NULL;
        if (f->callback) f->callback(metadata->env, f->data, f->hint);
        free(f);
    }
}

static void metadata_finalizer(JSRuntime *runtime, JSValue value)
{
    (void)runtime;
    NativeMetadata *metadata = JS_GetOpaque(value, metadata_class);
    if (!metadata) return;
    if (metadata->env) {
        NativeMetadata **link = &metadata->env->metadata;
        while (*link && *link != metadata) link = &(*link)->next;
        if (*link) *link = metadata->next;
        run_finalizers(metadata);
    }
    free(metadata);
}

static void finalize_environment_metadata(JSVM_Env env)
{
    while (env->metadata) {
        NativeMetadata *metadata = env->metadata;
        env->metadata = metadata->next;
        run_finalizers(metadata);
        metadata->env = NULL;
    }
    JS_FreeValue(CTX, env->metadata_map);
}

static void init_metadata_class(void)
{
    JS_NewClassID(&metadata_class);
}

static JSValue metadata_holder(JSVM_Env env, bool external, NativeMetadata **out)
{
    pthread_once(&metadata_class_once, init_metadata_class);
    if (!JS_IsRegisteredClass(env->vm->runtime, metadata_class)) {
        const JSClassDef def = { .class_name = "JSVMNative", .finalizer = metadata_finalizer };
        if (JS_NewClass(env->vm->runtime, metadata_class, &def) < 0) return JS_ThrowOutOfMemory(CTX);
    }
    JSValue holder = JS_NewObjectClass(CTX, metadata_class);
    if (JS_IsException(holder)) return holder;
    NativeMetadata *metadata = calloc(1, sizeof(*metadata));
    if (!metadata) {
        JS_FreeValue(CTX, holder);
        return JS_ThrowOutOfMemory(CTX);
    }
    metadata->external = external;
    metadata->env = env;
    metadata->next = env->metadata;
    env->metadata = metadata;
    JS_SetOpaque(holder, metadata);
    *out = metadata;
    return holder;
}

static bool is_external(JSValueConst value)
{
    NativeMetadata *metadata = metadata_class ? JS_GetOpaque(value, metadata_class) : NULL;
    return metadata && metadata->external;
}

static NativeMetadata *object_metadata(JSVM_Env env, JSVM_Value value, bool create)
{
    if (!JS_IsObject(VALUE(value))) return NULL;
    if (is_external(VALUE(value))) return JS_GetOpaque(VALUE(value), metadata_class);
    if (JS_IsUndefined(env->metadata_map)) {
        if (!create) return NULL;
        env->metadata_map = construct(env, "WeakMap", 0, NULL);
        if (JS_IsException(env->metadata_map)) {
            env->metadata_map = JS_UNDEFINED;
            return NULL;
        }
    }
    JSValue key = VALUE(value);
    JSValue holder = call_method(env, env->metadata_map, "get", 1, &key);
    if (JS_IsException(holder)) return NULL;
    NativeMetadata *metadata = metadata_class ? JS_GetOpaque(holder, metadata_class) : NULL;
    JS_FreeValue(CTX, holder);
    if (metadata || !create) return metadata;
    holder = metadata_holder(env, false, &metadata);
    if (JS_IsException(holder)) return NULL;
    JSValue args[] = { key, holder };
    JSValue output = call_method(env, env->metadata_map, "set", 2, args);
    JS_FreeValue(CTX, holder);
    if (JS_IsException(output)) return NULL;
    JS_FreeValue(CTX, output);
    return metadata;
}

static NativeFinalizer *new_finalizer(void *data, JSVM_Finalize cb, void *hint)
{
    NativeFinalizer *f = calloc(1, sizeof(*f));
    if (f) {
        f->data = data;
        f->callback = cb;
        f->hint = hint;
    }
    return f;
}

JSVM_Status OH_JSVM_CreateExternal(JSVM_Env env, void *data, JSVM_Finalize cb, void *hint, JSVM_Value *result)
{
    REQUIRE(env && result);
    NativeMetadata *metadata;
    JSValue holder = metadata_holder(env, true, &metadata);
    if (JS_IsException(holder)) return JSVM_PENDING_EXCEPTION;
    metadata->wrap = new_finalizer(data, cb, hint);
    if (!metadata->wrap) {
        JS_FreeValue(CTX, holder);
        return JSVM_GENERIC_FAILURE;
    }
    return capture(env, holder, result);
}

JSVM_Status OH_JSVM_GetValueExternal(JSVM_Env env, JSVM_Value value, void **result)
{
    REQUIRE(env && VALID(value) && result && is_external(VALUE(value)));
    NativeMetadata *metadata = JS_GetOpaque(VALUE(value), metadata_class);
    if (!metadata->wrap) return JSVM_INVALID_ARG;
    *result = metadata->wrap->data;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_Wrap(JSVM_Env env, JSVM_Value object, void *data,
                        JSVM_Finalize cb, void *hint, JSVM_Ref *result)
{
    REQUIRE(env && VALID(object));
    NativeMetadata *metadata = object_metadata(env, object, true);
    if (!metadata || metadata->wrap) return JSVM_INVALID_ARG;
    NativeFinalizer *f = new_finalizer(data, cb, hint);
    if (!f) return JSVM_GENERIC_FAILURE;
    if (result) {
        JSVM_Status code = OH_JSVM_CreateReference(env, object, 0, result);
        if (code != JSVM_OK) {
            free(f);
            return code;
        }
    }
    metadata->wrap = f;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_Unwrap(JSVM_Env env, JSVM_Value object, void **result)
{
    REQUIRE(env && VALID(object) && result);
    NativeMetadata *metadata = object_metadata(env, object, false);
    if (!metadata || !metadata->wrap) return JSVM_INVALID_ARG;
    *result = metadata->wrap->data;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_RemoveWrap(JSVM_Env env, JSVM_Value object, void **result)
{
    REQUIRE(env && VALID(object) && result);
    NativeMetadata *metadata = object_metadata(env, object, false);
    if (!metadata || !metadata->wrap) return JSVM_INVALID_ARG;
    *result = metadata->wrap->data;
    free(metadata->wrap);
    metadata->wrap = NULL;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_AddFinalizer(JSVM_Env env, JSVM_Value object, void *data, JSVM_Finalize cb,
                                void *hint, JSVM_Ref *result)
{
    REQUIRE(env && VALID(object) && cb);
    NativeMetadata *metadata = object_metadata(env, object, true);
    if (!metadata) return JSVM_INVALID_ARG;
    NativeFinalizer *f = new_finalizer(data, cb, hint);
    if (!f) return JSVM_GENERIC_FAILURE;
    if (result) {
        JSVM_Status code = OH_JSVM_CreateReference(env, object, 0, result);
        if (code != JSVM_OK) {
            free(f);
            return code;
        }
    }
    f->next = metadata->finalizers;
    metadata->finalizers = f;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_TypeTagObject(JSVM_Env env, JSVM_Value value, const JSVM_TypeTag *tag)
{
    REQUIRE(env && VALID(value) && tag);
    NativeMetadata *metadata = object_metadata(env, value, true);
    if (!metadata || metadata->has_tag) return JSVM_INVALID_ARG;
    metadata->tag = *tag;
    metadata->has_tag = true;
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CheckObjectTypeTag(JSVM_Env env, JSVM_Value value, const JSVM_TypeTag *tag, bool *result)
{
    REQUIRE(env && VALID(value) && tag && result);
    NativeMetadata *metadata = object_metadata(env, value, false);
    *result = metadata && metadata->has_tag &&
        metadata->tag.lower == tag->lower && metadata->tag.upper == tag->upper;
    return JSVM_OK;
}

PREDICATE(IsBigIntObject, instance_of(env, VALUE(value), "BigInt"))
PREDICATE(IsBooleanObject, instance_of(env, VALUE(value), "Boolean"))
PREDICATE(IsNumberObject, instance_of(env, VALUE(value), "Number"))
PREDICATE(IsStringObject, instance_of(env, VALUE(value), "String"))
PREDICATE(IsSymbolObject, instance_of(env, VALUE(value), "Symbol"))

JSVM_Status OH_JSVM_CreatePrivate(JSVM_Env env, JSVM_Value description, JSVM_Data *result)
{
    REQUIRE(env && (!description || VALID(description)) && result);
    JSVM_Value key;
    JSVM_Status code = capture(env, construct(env, "WeakMap", 0, NULL), &key);
    *result = code == JSVM_OK ? (JSVM_Data)key : NULL;
    return code;
}

JSVM_Status OH_JSVM_SetPrivate(JSVM_Env env, JSVM_Value object, JSVM_Data key, JSVM_Value value)
{
    JSVM_Value map = (JSVM_Value)key;
    REQUIRE(env && VALID(object) && VALID(map) && VALID(value));
    JSValue args[] = { VALUE(object), VALUE(value) };
    return capture(env, call_method(env, VALUE(map), "set", 2, args), NULL);
}

JSVM_Status OH_JSVM_GetPrivate(JSVM_Env env, JSVM_Value object, JSVM_Data key, JSVM_Value *result)
{
    JSVM_Value map = (JSVM_Value)key;
    REQUIRE(env && VALID(object) && VALID(map) && result);
    JSValue arg = VALUE(object);
    return capture(env, call_method(env, VALUE(map), "get", 1, &arg), result);
}

JSVM_Status OH_JSVM_DeletePrivate(JSVM_Env env, JSVM_Value object, JSVM_Data key)
{
    JSVM_Value map = (JSVM_Value)key;
    REQUIRE(env && VALID(object) && VALID(map));
    JSValue arg = VALUE(object);
    return capture(env, call_method(env, VALUE(map), "delete", 1, &arg), NULL);
}

JSVM_Status OH_JSVM_CreateDataReference(JSVM_Env env, JSVM_Data data, uint32_t count, JSVM_Ref *result)
{
    return OH_JSVM_CreateReference(env, (JSVM_Value)data, count, result);
}

JSVM_Status OH_JSVM_GetReferenceData(JSVM_Env env, JSVM_Ref ref, JSVM_Data *result)
{
    REQUIRE(result);
    JSVM_Value value;
    JSVM_Status code = OH_JSVM_GetReferenceValue(env, ref, &value);
    *result = code == JSVM_OK ? (JSVM_Data)value : NULL;
    return code;
}

JSVM_Status OH_JSVM_GetAllPropertyNames(JSVM_Env env, JSVM_Value object,
                        JSVM_KeyCollectionMode mode, JSVM_KeyFilter filter,
                        JSVM_KeyConversion conversion, JSVM_Value *result)
{
    REQUIRE(env && VALID(object) && result);
    const char source[] =
        "(o,m,f,c)=>{const a=[],seen=new Set();do{for(const k of Reflect.ownKeys(o)){"
        "if(seen.has(k))continue;seen.add(k);"
        "const d=Object.getOwnPropertyDescriptor(o,k);"
        "if((f&1)&&!d.writable||(f&2)&&!d.enumerable||(f&4)&&!d.configurable)continue;"
        "if(typeof k==='symbol'){if(!(f&16))a.push(k)}"
        "else if(!(f&8)){const n=Number(k);a.push(c===0&&n>=0&&n<4294967295&&"
        "Number.isInteger(n)&&String(n)===k?n:k)}}"
        "o=m===0?Object.getPrototypeOf(o):null}while(o!==null);return a}";
    JSValue function = JS_Eval(CTX, source, sizeof(source) - 1, "<jsvm>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(function)) return JSVM_PENDING_EXCEPTION;
    JSValue args[] = { VALUE(object), JS_NewInt32(CTX, mode), JS_NewInt32(CTX, filter), JS_NewInt32(CTX, conversion) };
    JSValue array = JS_Call(CTX, function, JS_UNDEFINED, 4, args);
    JS_FreeValue(CTX, function);
    return capture(env, array, result);
}

JSVM_Status OH_JSVM_AllocateArrayBufferBackingStoreData(size_t length, JSVM_InitializedFlag initialized, void **data)
{
    REQUIRE(length && data);
    *data = initialized == JSVM_ZERO_INITIALIZED ? calloc(1, length) : malloc(length);
    return *data ? JSVM_OK : JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_FreeArrayBufferBackingStoreData(void *data)
{
    free(data);
    return JSVM_OK;
}

static void free_backing_store(JSRuntime *rt, void *opaque, void *pointer)
{
    (void)rt;
    (void)pointer;
    free(opaque);
}

JSVM_Status OH_JSVM_CreateArrayBufferFromBackingStoreData(JSVM_Env env, void *data, size_t size,
                        size_t offset, size_t length, JSVM_Value *result)
{
    REQUIRE(env && data && size && length && offset <= size && length <= size - offset && result);
    return capture(env, JS_NewArrayBuffer(CTX, (uint8_t *)data + offset, length,
                                          free_backing_store, data, false), result);
}

JSVM_Status OH_JSVM_IsWasmModuleObject(JSVM_Env env, JSVM_Value value, bool *result)
{
    REQUIRE(env && VALID(value) && result);
    *result = false;
    return JSVM_OK;
}

/* Engine-specific interfaces without a QuickJS equivalent. Keep the public
 * symbols available and report failure instead of silently reporting success. */
JSVM_Status OH_JSVM_IsProxy(JSVM_Env env, JSVM_Value value, bool* isProxy)
{
    (void)env;
    (void)value;
    (void)isProxy;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_ProxyGetTarget(JSVM_Env env, JSVM_Value value, JSVM_Value* result)
{
    (void)env;
    (void)value;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CreateEnvFromSnapshot(JSVM_VM vm, size_t index, JSVM_Env* result)
{
    (void)vm;
    (void)index;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CreateCodeCache(JSVM_Env env, JSVM_Script script, const uint8_t** data, size_t* length)
{
    (void)env;
    (void)script;
    (void)data;
    (void)length;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_AddHandlerForGC(JSVM_VM vm, JSVM_CBTriggerTimeForGC triggerTime, JSVM_HandlerForGC handler, JSVM_GCType gcType, void* userData)
{
    (void)vm;
    (void)triggerTime;
    (void)handler;
    (void)gcType;
    (void)userData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_RemoveHandlerForGC(JSVM_VM vm, JSVM_CBTriggerTimeForGC triggerTime, JSVM_HandlerForGC handler, void* userData)
{
    (void)vm;
    (void)triggerTime;
    (void)handler;
    (void)userData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_SetHandlerForOOMError(JSVM_VM vm, JSVM_HandlerForOOMError handler)
{
    (void)vm;
    (void)handler;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_SetDebugOption(JSVM_Env env, JSVM_DebugOption debugOption, bool isEnabled)
{
    (void)env;
    (void)debugOption;
    (void)isEnabled;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_SetHandlerForFatalError(JSVM_VM vm, JSVM_HandlerForFatalError handler)
{
    (void)vm;
    (void)handler;
    return JSVM_GENERIC_FAILURE;
}

static void promise_rejection(JSContext *context, JSValueConst promise, JSValueConst reason,
                              JS_BOOL handled, void *opaque)
{
    JSVM_VM vm = opaque;
    JSVM_Env env = JS_GetContextOpaque(context);
    if (!env || !vm->promise_reject) return;
    JSVM_HandleScope scope;
    if (OH_JSVM_OpenHandleScope(env, &scope) != JSVM_OK) return;
    JSValue info = JS_NewObject(context);
    if (!JS_IsException(info) &&
        JS_SetPropertyStr(context, info, "promise", JS_DupValue(context, promise)) >= 0 &&
        JS_SetPropertyStr(context, info, "value", JS_DupValue(context, reason)) >= 0) {
        JSVM_Value handle;
        if (capture(env, JS_DupValue(context, info), &handle) == JSVM_OK)
            vm->promise_reject(env, handled ? JSVM_PROMISE_ADD_HANDLER_AFTER_REJECTED
                                           : JSVM_PROMISE_REJECT_WITH_NO_HANDLER, handle);
    }
    JS_FreeValue(context, info);
    OH_JSVM_CloseHandleScope(env, scope);
}

JSVM_Status OH_JSVM_SetHandlerForPromiseReject(JSVM_VM vm, JSVM_HandlerForPromiseReject handler)
{
    REQUIRE(vm);
    vm->promise_reject = handler;
    JS_SetHostPromiseRejectionTracker(vm->runtime, handler ? promise_rejection : NULL, vm);
    return JSVM_OK;
}

JSVM_Status OH_JSVM_CreateSnapshot(JSVM_VM vm, size_t contextCount, const JSVM_Env* contexts, const char** blobData, size_t* blobSize)
{
    (void)vm;
    (void)contextCount;
    (void)contexts;
    (void)blobData;
    (void)blobSize;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_StartCpuProfiler(JSVM_VM vm, JSVM_CpuProfiler* result)
{
    (void)vm;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_StopCpuProfiler(JSVM_VM vm, JSVM_CpuProfiler profiler, JSVM_OutputStream stream, void* streamData)
{
    (void)vm;
    (void)profiler;
    (void)stream;
    (void)streamData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_TakeHeapSnapshot(JSVM_VM vm, JSVM_OutputStream stream, void* streamData)
{
    (void)vm;
    (void)stream;
    (void)streamData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_TakeRawHeapSnapshot(JSVM_VM vm, JSVM_OutputStream stream, void *streamData)
{
    (void)vm;
    (void)stream;
    (void)streamData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_SetHeapThresholdCallback(JSVM_VM vm, uint64_t threshold, JSVM_HandlerForHeapThreshold callback, void *data)
{
    (void)vm;
    (void)threshold;
    (void)callback;
    (void)data;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_ClearHeapThresholdCallback(JSVM_VM vm, uint64_t threshold, JSVM_HandlerForHeapThreshold callback, void *data)
{
    (void)vm;
    (void)threshold;
    (void)callback;
    (void)data;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_OpenInspector(JSVM_Env env, const char* host, uint16_t port)
{
    (void)env;
    (void)host;
    (void)port;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CloseInspector(JSVM_Env env)
{
    (void)env;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_WaitForDebugger(JSVM_Env env, bool breakNextLine)
{
    (void)env;
    (void)breakNextLine;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_DefineClassWithPropertyHandler(JSVM_Env env, const char* utf8name, size_t length, JSVM_Callback constructor, size_t propertyCount, const JSVM_PropertyDescriptor* properties, JSVM_PropertyHandlerCfg propertyHandlerCfg, JSVM_Callback callAsFunctionCallback, JSVM_Value* result)
{
    (void)env;
    (void)utf8name;
    (void)length;
    (void)constructor;
    (void)propertyCount;
    (void)properties;
    (void)propertyHandlerCfg;
    (void)callAsFunctionCallback;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_OpenInspectorWithName(JSVM_Env env, int pid, const char* name)
{
    (void)env;
    (void)pid;
    (void)name;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CompileWasmModule(JSVM_Env env, const uint8_t* wasmBytecode, size_t wasmBytecodeLength, const uint8_t* cacheData, size_t cacheDataLength, bool* cacheRejected, JSVM_Value* wasmModule)
{
    (void)env;
    (void)wasmBytecode;
    (void)wasmBytecodeLength;
    (void)cacheData;
    (void)cacheDataLength;
    (void)cacheRejected;
    (void)wasmModule;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CompileWasmFunction(JSVM_Env env, JSVM_Value wasmModule, uint32_t functionIndex, JSVM_WasmOptLevel optLevel)
{
    (void)env;
    (void)wasmModule;
    (void)functionIndex;
    (void)optLevel;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_CreateWasmCache(JSVM_Env env, JSVM_Value wasmModule, const uint8_t** data, size_t* length)
{
    (void)env;
    (void)wasmModule;
    (void)data;
    (void)length;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_ReleaseCache(JSVM_Env env, const uint8_t* cacheData, JSVM_CacheType cacheType)
{
    (void)env;
    (void)cacheData;
    (void)cacheType;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_TraceStart(size_t count, const JSVM_TraceCategory* categories, const char* tag, size_t eventsCount)
{
    (void)count;
    (void)categories;
    (void)tag;
    (void)eventsCount;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_TraceStop(JSVM_OutputStream stream, void* streamData)
{
    (void)stream;
    (void)streamData;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_BackgroundDeserialize(JSVM_VM vm, JSVM_CodeCache cacheData, JSVM_DeserializeResult* result)
{
    (void)vm;
    (void)cacheData;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_Status OH_JSVM_ReleaseDeserializeResult(JSVM_DeserializeResult result)
{
    (void)result;
    return JSVM_GENERIC_FAILURE;
}


/* Retain the additional names exported by HOA's original compatibility library.
 * The current public OpenHarmony header uses the singular microtask API and
 * GetDateValue. The other legacy engine-specific operations remain unsupported. */
JSVM_EXTERN JSVM_Status OH_JSVM_SetMicrotasksPolicy(JSVM_VM vm, JSVM_MicrotaskPolicy policy)
{
    return OH_JSVM_SetMicrotaskPolicy(vm, policy);
}

JSVM_EXTERN JSVM_Status OH_JSVM_GetMicrotasksPolicy(JSVM_VM vm, JSVM_MicrotaskPolicy *policy)
{
    REQUIRE(vm && policy);
    *policy = vm->policy;
    return JSVM_OK;
}

JSVM_EXTERN JSVM_Status OH_JSVM_GetValueDate(JSVM_Env env, JSVM_Value value, double *result)
{
    return OH_JSVM_GetDateValue(env, value, result);
}

JSVM_EXTERN JSVM_Status OH_JSVM_CreateExternalArraybuffer(JSVM_Env env, void *data, size_t length,
                                     JSVM_Finalize cb, void *hint, JSVM_Value *result)
{
    (void)env;
    (void)data;
    (void)length;
    (void)cb;
    (void)hint;
    if (result) *result = NULL;
    return JSVM_GENERIC_FAILURE;
}

JSVM_EXTERN JSVM_Status OH_JSVM_GetHeapObjectStatistics(JSVM_VM vm, void *result)
{
    (void)vm;
    (void)result;
    return JSVM_GENERIC_FAILURE;
}

JSVM_EXTERN JSVM_Status OH_JSVM_OpenDataChannel(JSVM_Env env, JSVM_Data *result)
{
    (void)env;
    if (result) *result = NULL;
    return JSVM_GENERIC_FAILURE;
}

JSVM_EXTERN JSVM_Status OH_JSVM_CloseDataChannel(JSVM_Env env, JSVM_Data channel)
{
    (void)env;
    (void)channel;
    return JSVM_GENERIC_FAILURE;
}

JSVM_EXTERN void OH_JSVM_FatalError(const char *location, size_t locationLen,
                                  const char *message, size_t messageLen)
{
    fprintf(stderr, "HOA-JSVM fatal error: %.*s: %.*s\n",
            (int)(locationLen > INT_MAX ? INT_MAX : locationLen), location ? location : "",
            (int)(messageLen > INT_MAX ? INT_MAX : messageLen), message ? message : "");
}
