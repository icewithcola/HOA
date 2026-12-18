#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "jsvm.h"

#define OK(call) assert((call) == JSVM_OK)

static JSVM_Value eval(JSVM_Env env, const char *source)
{
    JSVM_Value text, result;
    JSVM_Script script;
    OK(OH_JSVM_CreateStringUtf8(env, source, JSVM_AUTO_LENGTH, &text));
    OK(OH_JSVM_CompileScript(env, text, NULL, 0, false, NULL, &script));
    OK(OH_JSVM_RunScript(env, script, &result));
    return result;
}

static int number(JSVM_Env env, JSVM_Value value)
{
    int32_t n;
    OK(OH_JSVM_GetValueInt32(env, value, &n));
    return n;
}

static JSVM_Value native_add(JSVM_Env env, JSVM_CallbackInfo info)
{
    size_t argc = 2;
    JSVM_Value argv[2], result;
    void *data;
    OK(OH_JSVM_GetCbInfo(env, info, &argc, argv, NULL, &data));
    assert(argc == 2 && *(int *)data == 7);
    OK(OH_JSVM_CreateInt32(env, number(env, argv[0]) + number(env, argv[1]) + *(int *)data, &result));
    return result;
}

static JSVM_Value constructor(JSVM_Env env, JSVM_CallbackInfo info)
{
    JSVM_Value receiver, target, arg;
    size_t argc = 1;
    OK(OH_JSVM_GetCbInfo(env, info, &argc, &arg, &receiver, NULL));
    OK(OH_JSVM_GetNewTarget(env, info, &target));
    assert(target && argc == 1);
    OK(OH_JSVM_SetNamedProperty(env, receiver, "value", arg));
    return receiver;
}

static void finalized(JSVM_Env env, void *data, void *hint)
{
    assert(env && data == hint);
    ++*(int *)data;
}

int main(void)
{
    JSVM_VMInfo info;
    OK(OH_JSVM_Init(NULL));
    OK(OH_JSVM_GetVMInfo(&info));
    assert(!strcmp(info.engine, "QuickJS") && !strcmp(info.version, "2026-06-04"));

    JSVM_VM vm;
    JSVM_Env env, other;
    JSVM_HandleScope outer;
    OK(OH_JSVM_CreateVM(NULL, &vm));
    OK(OH_JSVM_CreateEnv(vm, 0, NULL, &env));
    OK(OH_JSVM_CreateEnv(vm, 0, NULL, &other));
    OK(OH_JSVM_OpenHandleScope(env, &outer));

    assert(number(env, eval(env, "let x=21; x*2")) == 42);
    bool undefined;
    OK(OH_JSVM_IsUndefined(other, eval(other, "globalThis.x"), &undefined));
    assert(undefined);

    JSVM_Value global, fn;
    int offset = 7;
    JSVM_CallbackStruct callback = { native_add, &offset };
    OK(OH_JSVM_GetGlobal(env, &global));
    OK(OH_JSVM_CreateFunction(env, "add", JSVM_AUTO_LENGTH, &callback, &fn));
    OK(OH_JSVM_SetNamedProperty(env, global, "add", fn));
    assert(number(env, eval(env, "add(20,15)")) == 42);

    JSVM_CallbackStruct ctor = { constructor, NULL };
    JSVM_Value klass;
    OK(OH_JSVM_DefineClass(env, "Box", JSVM_AUTO_LENGTH, &ctor, 0, NULL, &klass));
    OK(OH_JSVM_SetNamedProperty(env, global, "Box", klass));
    assert(number(env, eval(env, "new Box(42).value")) == 42);

    JSVM_Value escaped;
    JSVM_EscapableHandleScope inner;
    OK(OH_JSVM_OpenEscapableHandleScope(env, &inner));
    JSVM_Value object = eval(env, "({a:42})");
    JSVM_Ref reference;
    OK(OH_JSVM_CreateReference(env, object, 1, &reference));
    OK(OH_JSVM_EscapeHandle(env, inner, object, &escaped));
    assert(OH_JSVM_EscapeHandle(env, inner, object, &escaped) == JSVM_ESCAPE_CALLED_TWICE);
    OK(OH_JSVM_CloseEscapableHandleScope(env, inner));
    JSVM_Value value;
    OK(OH_JSVM_GetNamedProperty(env, escaped, "a", &value));
    assert(number(env, value) == 42);
    OK(OH_JSVM_GetReferenceValue(env, reference, &value));
    bool equal;
    OK(OH_JSVM_StrictEquals(env, escaped, value, &equal));
    assert(equal);
    OK(OH_JSVM_DeleteReference(env, reference));

    JSVM_Value promise;
    JSVM_Deferred deferred;
    OK(OH_JSVM_CreatePromise(env, &deferred, &promise));
    OK(OH_JSVM_SetNamedProperty(env, global, "promise", promise));
    eval(env, "globalThis.answer=0; promise.then(v=>answer=v)");
    OK(OH_JSVM_CreateInt32(env, 42, &value));
    OK(OH_JSVM_ResolveDeferred(env, deferred, value));
    OK(OH_JSVM_PerformMicrotaskCheckpoint(vm));
    assert(number(env, eval(env, "answer")) == 42);

    JSVM_Value buffer, array;
    void *data;
    OK(OH_JSVM_CreateArraybuffer(env, 16, &data, &buffer));
    OK(OH_JSVM_CreateTypedarray(env, JSVM_UINT32_ARRAY, 2, buffer, 4, &array));
    OK(OH_JSVM_SetNamedProperty(env, global, "array", array));
    eval(env, "array[0]=42");
    assert(((uint32_t *)data)[1] == 42);
    size_t length, byteOffset;
    void *arrayData;
    OK(OH_JSVM_GetTypedarrayInfo(env, array, NULL, &length, &arrayData, NULL, &byteOffset));
    assert(length == 2 && byteOffset == 4 && arrayData == (uint8_t *)data + 4);

    JSVM_Value text;
    const char16_t utf16[] = { 0x4e2d, 0xd83d, 0xde00, 0 };
    char16_t actual[4];
    OK(OH_JSVM_CreateStringUtf16(env, utf16, 3, &text));
    OK(OH_JSVM_GetValueStringUtf16(env, text, actual, 4, &length));
    assert(length == 3 && !memcmp(utf16, actual, sizeof(utf16)));

    JSVM_Script script;
    OK(OH_JSVM_CreateStringUtf8(env, "1 +", JSVM_AUTO_LENGTH, &text));
    assert(OH_JSVM_CompileScript(env, text, NULL, 0, false, NULL, &script) == JSVM_PENDING_EXCEPTION);
    bool pending;
    OK(OH_JSVM_IsExceptionPending(env, &pending));
    assert(pending);
    OK(OH_JSVM_GetAndClearLastException(env, &value));

    JSVM_HandleScope scriptScope;
    OK(OH_JSVM_OpenHandleScope(env, &scriptScope));
    OK(OH_JSVM_CreateStringUtf8(env, "x+21", JSVM_AUTO_LENGTH, &text));
    OK(OH_JSVM_CompileScript(env, text, NULL, 0, false, NULL, &script));
    OK(OH_JSVM_RetainScript(env, script));
    OK(OH_JSVM_CloseHandleScope(env, scriptScope));
    OK(OH_JSVM_RunScript(env, script, &value));
    assert(number(env, value) == 42);
    OK(OH_JSVM_RunScript(env, script, &value));
    assert(number(env, value) == 42);
    OK(OH_JSVM_ReleaseScript(env, script));

    int finalizer_count = 0;
    JSVM_HandleScope scope;
    OK(OH_JSVM_OpenHandleScope(env, &scope));
    OK(OH_JSVM_CreateObject(env, &object));
    JSVM_Ref weak;
    OK(OH_JSVM_Wrap(env, object, &finalizer_count, finalized, &finalizer_count, &weak));
    void *wrapped;
    OK(OH_JSVM_Unwrap(env, object, &wrapped));
    assert(wrapped == &finalizer_count);
    OK(OH_JSVM_CloseHandleScope(env, scope));
    OK(OH_JSVM_MemoryPressureNotification(env, JSVM_MEMORY_PRESSURE_LEVEL_CRITICAL));
    assert(finalizer_count == 1);
    OK(OH_JSVM_GetReferenceValue(env, weak, &value));
    assert(value == NULL);
    OK(OH_JSVM_DeleteReference(env, weak));

    OK(OH_JSVM_CloseHandleScope(env, outer));
    OK(OH_JSVM_DestroyEnv(other));
    OK(OH_JSVM_DestroyVM(vm));
    puts("JSVM QuickJS host tests passed");
    return 0;
}
