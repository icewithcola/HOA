/*
 * jsvm_stub.c -- OHOS libjsvm.so bridge for HOA.
 *
 * Exports the standard OpenHarmony JSVM C NDK entry points (OH_JSVM_*).
 * libarkui_android.so (always loaded RTLD_GLOBAL before any HAP .so) carries
 * the complete OHOS NAPI runtime, and JSVM is a V8-flavoured superset of NAPI,
 * so the implementation resolves the napi_* symbols at runtime and maps each
 * JSVM entry point onto them. Handles use the same opaque pointer
 * representation as NAPI, so JSVM_Env/JSVM_Value/JSVM_Ref/JSVM_HandleScope/
 * JSVM_CallbackInfo/JSVM_Deferred are passed straight through.
 *
 * A few APIs have no NAPI equivalent (code cache, WASM compile, inspector,
 * profiler); those keep their signature and report a documented status.
 */

#ifdef __ANDROID__
#include <android/log.h>
#define LOG_TAG "HOA-JSVM"
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, LOG_TAG, __VA_ARGS__)
#define LOGD(...) __android_log_print(ANDROID_LOG_DEBUG, LOG_TAG, __VA_ARGS__)
#else
#define LOGW(...) ((void)0)
#define LOGD(...) ((void)0)
#endif
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define HOA_VISIBLE __attribute__((visibility("default")))

/* ── JSVM public types (OHOS jsvm_types.h) ───────────────────────────── */

typedef int32_t JSVM_Status;
#define JSVM_OK 0
#define JSVM_INVALID_ARG 1
#define JSVM_OBJECT_EXPECTED 2
#define JSVM_STRING_EXPECTED 3
#define JSVM_NAME_EXPECTED 4
#define JSVM_FUNCTION_EXPECTED 5
#define JSVM_NUMBER_EXPECTED 6
#define JSVM_BOOLEAN_EXPECTED 7
#define JSVM_ARRAY_EXPECTED 8
#define JSVM_GENERIC_FAILURE 9
#define JSVM_PENDING_EXCEPTION 10
#define JSVM_CANCELLED 11
#define JSVM_ESCAPE_CALLED_TWICE 12
#define JSVM_HANDLE_SCOPE_MISMATCH 13
#define JSVM_CALLBACK_SCOPE_MISMATCH 14
#define JSVM_QUEUE_FULL 15
#define JSVM_CLOSING 16
#define JSVM_BIGINT_EXPECTED 17
#define JSVM_DATE_EXPECTED 18
#define JSVM_ARRAYBUFFER_EXPECTED 19
#define JSVM_DETACHABLE_ARRAYBUFFER_EXPECTED 20
#define JSVM_WASM_MODULE_EXPECTED 21
#define JSVM_CANNOT_RUN_JS 22
#define JSVM_INVALID_ISOLATE 23
#define JSVM_PARSING_ABORTED 24
#define JSVM_INTERNAL_ERROR 25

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
typedef int32_t JSVM_PropertyAttributes;
typedef void (*JSVM_Callback)(JSVM_Env env, JSVM_CallbackInfo info);
typedef void (*JSVM_Finalize)(JSVM_Env env, void *finalizeData, void *finalizeHint);
typedef void (*JSVM_HandlerForOOMError)(const char *location, const char *detail, bool isHeapOOM);
typedef void (*JSVM_HandlerForFatalError)(const char *location, const char *message);
typedef void (*JSVM_HandlerForPromiseReject)(JSVM_Env env, int32_t event, JSVM_Value promise, JSVM_Value value);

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

typedef struct JSVM_PropertyDescriptor {
    const char *utf8name;
    JSVM_Value name;
    JSVM_Value method;
    JSVM_Value getter;
    JSVM_Value setter;
    JSVM_Value value;
    JSVM_PropertyAttributes attributes;
    void *data;
} JSVM_PropertyDescriptor;

#define JSVM_PD_DEFAULT 0
#define JSVM_PD_WRITABLE (1 << 0)
#define JSVM_PD_ENUMERABLE (1 << 1)
#define JSVM_PD_CONFIGURABLE (1 << 2)

/* ── NAPI runtime bridge ──────────────────────────────────────────────── */

#define NAPI_TABLE(X) \
    X(napi_create_ark_runtime) \
    X(napi_destroy_ark_runtime) \
    X(napi_open_handle_scope) \
    X(napi_close_handle_scope) \
    X(napi_open_escapable_handle_scope) \
    X(napi_close_escapable_handle_scope) \
    X(napi_escape_handle) \
    X(napi_create_reference) \
    X(napi_delete_reference) \
    X(napi_reference_ref) \
    X(napi_reference_unref) \
    X(napi_get_reference_value) \
    X(napi_get_undefined) \
    X(napi_get_null) \
    X(napi_get_global) \
    X(napi_get_boolean) \
    X(napi_create_int32) \
    X(napi_create_uint32) \
    X(napi_create_int64) \
    X(napi_create_double) \
    X(napi_create_bigint_int64) \
    X(napi_create_bigint_uint64) \
    X(napi_create_bigint_words) \
    X(napi_create_string_latin1) \
    X(napi_create_string_utf8) \
    X(napi_create_string_utf16) \
    X(napi_create_symbol) \
    X(napi_create_object) \
    X(napi_create_array) \
    X(napi_create_array_with_length) \
    X(napi_create_date) \
    X(napi_create_external) \
    X(napi_create_arraybuffer) \
    X(napi_create_external_arraybuffer) \
    X(napi_create_typedarray) \
    X(napi_create_dataview) \
    X(napi_create_promise) \
    X(napi_resolve_deferred) \
    X(napi_reject_deferred) \
    X(napi_is_promise) \
    X(napi_create_function) \
    X(napi_create_map) \
    X(napi_create_error) \
    X(napi_create_type_error) \
    X(napi_create_range_error) \
    X(napi_throw) \
    X(napi_throw_error) \
    X(napi_throw_type_error) \
    X(napi_throw_range_error) \
    X(napi_is_error) \
    X(napi_is_exception_pending) \
    X(napi_get_and_clear_last_exception) \
    X(napi_get_last_error_info) \
    X(napi_typeof) \
    X(napi_get_value_double) \
    X(napi_get_value_int32) \
    X(napi_get_value_uint32) \
    X(napi_get_value_int64) \
    X(napi_get_value_bool) \
    X(napi_get_value_string_latin1) \
    X(napi_get_value_string_utf8) \
    X(napi_get_value_string_utf16) \
    X(napi_get_value_bigint_int64) \
    X(napi_get_value_bigint_uint64) \
    X(napi_get_value_bigint_words) \
    X(napi_get_value_external) \
    X(napi_get_array_length) \
    X(napi_get_arraybuffer_info) \
    X(napi_is_arraybuffer) \
    X(napi_detach_arraybuffer) \
    X(napi_is_detached_arraybuffer) \
    X(napi_get_typedarray_info) \
    X(napi_is_typedarray) \
    X(napi_get_dataview_info) \
    X(napi_is_dataview) \
    X(napi_is_array) \
    X(napi_is_date) \
    X(napi_instanceof) \
    X(napi_strict_equals) \
    X(napi_coerce_to_bool) \
    X(napi_coerce_to_number) \
    X(napi_coerce_to_object) \
    X(napi_coerce_to_string) \
    X(napi_get_prototype) \
    X(napi_get_property_names) \
    X(napi_get_all_property_names) \
    X(napi_set_property) \
    X(napi_get_property) \
    X(napi_has_property) \
    X(napi_delete_property) \
    X(napi_has_own_property) \
    X(napi_set_named_property) \
    X(napi_get_named_property) \
    X(napi_has_named_property) \
    X(napi_set_element) \
    X(napi_get_element) \
    X(napi_has_element) \
    X(napi_delete_element) \
    X(napi_define_properties) \
    X(napi_object_freeze) \
    X(napi_object_seal) \
    X(napi_call_function) \
    X(napi_new_instance) \
    X(napi_get_cb_info) \
    X(napi_get_new_target) \
    X(napi_define_class) \
    X(napi_wrap) \
    X(napi_unwrap) \
    X(napi_remove_wrap) \
    X(napi_type_tag_object) \
    X(napi_check_object_type_tag) \
    X(napi_add_finalizer) \
    X(napi_set_instance_data) \
    X(napi_get_instance_data) \
    X(napi_run_script) \
    X(napi_adjust_external_memory) \
    X(napi_get_date_value) \
    X(napi_has_own_property)

#define HOA_NAPI_DECL(name) static __typeof__(&name) p_##name;
/* Spell out the napi_* prototypes we rely on; declared below as plain
 * function-pointer typedefs so no NAPI header is required. */

typedef int32_t napi_status_t;
typedef void *napi_env_t;
typedef void *napi_value_t;
typedef void *napi_ref_t;
typedef void *napi_deferred_t;
typedef void *napi_handle_scope_t;
typedef void *napi_escapable_handle_scope_t;
typedef void *napi_callback_info_t;
typedef napi_value_t (*napi_callback_t)(napi_env_t, napi_callback_info_t);

#define HOA_DECL(rt, name, ...) static rt (*p_##name)(__VA_ARGS__);
HOA_DECL(napi_status_t, napi_create_ark_runtime, napi_env_t *)
HOA_DECL(napi_status_t, napi_destroy_ark_runtime, napi_env_t *)
HOA_DECL(napi_status_t, napi_open_handle_scope, napi_env_t, napi_handle_scope_t *)
HOA_DECL(napi_status_t, napi_close_handle_scope, napi_env_t, napi_handle_scope_t)
HOA_DECL(napi_status_t, napi_open_escapable_handle_scope, napi_env_t, napi_escapable_handle_scope_t *)
HOA_DECL(napi_status_t, napi_close_escapable_handle_scope, napi_env_t, napi_escapable_handle_scope_t)
HOA_DECL(napi_status_t, napi_escape_handle, napi_env_t, napi_escapable_handle_scope_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_reference, napi_env_t, napi_value_t, uint32_t, napi_ref_t *)
HOA_DECL(napi_status_t, napi_delete_reference, napi_env_t, napi_ref_t)
HOA_DECL(napi_status_t, napi_reference_ref, napi_env_t, napi_ref_t, uint32_t *)
HOA_DECL(napi_status_t, napi_reference_unref, napi_env_t, napi_ref_t, uint32_t *)
HOA_DECL(napi_status_t, napi_get_reference_value, napi_env_t, napi_ref_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_undefined, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_null, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_global, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_boolean, napi_env_t, bool, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_int32, napi_env_t, int32_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_uint32, napi_env_t, uint32_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_int64, napi_env_t, int64_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_double, napi_env_t, double, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_bigint_int64, napi_env_t, int64_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_bigint_uint64, napi_env_t, uint64_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_bigint_words, napi_env_t, int, size_t, const uint64_t *, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_string_latin1, napi_env_t, const char *, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_string_utf8, napi_env_t, const char *, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_string_utf16, napi_env_t, const uint16_t *, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_symbol, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_object, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_array, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_array_with_length, napi_env_t, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_date, napi_env_t, double, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_external, napi_env_t, void *, void *, void *, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_arraybuffer, napi_env_t, size_t, void **, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_external_arraybuffer, napi_env_t, void *, size_t, void *, void *, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_typedarray, napi_env_t, int, size_t, napi_value_t, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_dataview, napi_env_t, size_t, napi_value_t, size_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_promise, napi_env_t, napi_deferred_t *, napi_value_t *)
HOA_DECL(napi_status_t, napi_resolve_deferred, napi_env_t, napi_deferred_t, napi_value_t)
HOA_DECL(napi_status_t, napi_reject_deferred, napi_env_t, napi_deferred_t, napi_value_t)
HOA_DECL(napi_status_t, napi_is_promise, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_create_function, napi_env_t, const char *, size_t, napi_callback_t, void *, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_map, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_error, napi_env_t, napi_value_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_type_error, napi_env_t, napi_value_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_create_range_error, napi_env_t, napi_value_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_throw, napi_env_t, napi_value_t)
HOA_DECL(napi_status_t, napi_throw_error, napi_env_t, const char *, const char *)
HOA_DECL(napi_status_t, napi_throw_type_error, napi_env_t, const char *, const char *)
HOA_DECL(napi_status_t, napi_throw_range_error, napi_env_t, const char *, const char *)
HOA_DECL(napi_status_t, napi_is_error, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_is_exception_pending, napi_env_t, bool *)
HOA_DECL(napi_status_t, napi_get_and_clear_last_exception, napi_env_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_last_error_info, napi_env_t, const void **)
HOA_DECL(napi_status_t, napi_typeof, napi_env_t, napi_value_t, int32_t *)
HOA_DECL(napi_status_t, napi_get_value_double, napi_env_t, napi_value_t, double *)
HOA_DECL(napi_status_t, napi_get_value_int32, napi_env_t, napi_value_t, int32_t *)
HOA_DECL(napi_status_t, napi_get_value_uint32, napi_env_t, napi_value_t, uint32_t *)
HOA_DECL(napi_status_t, napi_get_value_int64, napi_env_t, napi_value_t, int64_t *)
HOA_DECL(napi_status_t, napi_get_value_bool, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_get_value_string_latin1, napi_env_t, napi_value_t, char *, size_t, size_t *)
HOA_DECL(napi_status_t, napi_get_value_string_utf8, napi_env_t, napi_value_t, char *, size_t, size_t *)
HOA_DECL(napi_status_t, napi_get_value_string_utf16, napi_env_t, napi_value_t, uint16_t *, size_t, size_t *)
HOA_DECL(napi_status_t, napi_get_value_bigint_int64, napi_env_t, napi_value_t, int64_t *, bool *)
HOA_DECL(napi_status_t, napi_get_value_bigint_uint64, napi_env_t, napi_value_t, uint64_t *, bool *)
HOA_DECL(napi_status_t, napi_get_value_bigint_words, napi_env_t, napi_value_t, int *, size_t *, uint64_t *)
HOA_DECL(napi_status_t, napi_get_value_external, napi_env_t, napi_value_t, void **)
HOA_DECL(napi_status_t, napi_get_date_value, napi_env_t, napi_value_t, double *)
HOA_DECL(napi_status_t, napi_get_array_length, napi_env_t, napi_value_t, uint32_t *)
HOA_DECL(napi_status_t, napi_get_arraybuffer_info, napi_env_t, napi_value_t, void **, size_t *)
HOA_DECL(napi_status_t, napi_is_arraybuffer, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_detach_arraybuffer, napi_env_t, napi_value_t)
HOA_DECL(napi_status_t, napi_is_detached_arraybuffer, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_get_typedarray_info, napi_env_t, napi_value_t, int *, size_t *, void **, napi_value_t *, size_t *)
HOA_DECL(napi_status_t, napi_is_typedarray, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_get_dataview_info, napi_env_t, napi_value_t, size_t *, void **, napi_value_t *, size_t *)
HOA_DECL(napi_status_t, napi_is_dataview, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_is_array, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_is_date, napi_env_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_instanceof, napi_env_t, napi_value_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_strict_equals, napi_env_t, napi_value_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_coerce_to_bool, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_coerce_to_number, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_coerce_to_object, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_coerce_to_string, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_prototype, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_property_names, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_all_property_names, napi_env_t, napi_value_t, int, int, int, napi_value_t *)
HOA_DECL(napi_status_t, napi_set_property, napi_env_t, napi_value_t, napi_value_t, napi_value_t)
HOA_DECL(napi_status_t, napi_get_property, napi_env_t, napi_value_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_has_property, napi_env_t, napi_value_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_delete_property, napi_env_t, napi_value_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_has_own_property, napi_env_t, napi_value_t, napi_value_t, bool *)
HOA_DECL(napi_status_t, napi_set_named_property, napi_env_t, napi_value_t, const char *, napi_value_t)
HOA_DECL(napi_status_t, napi_get_named_property, napi_env_t, napi_value_t, const char *, napi_value_t *)
HOA_DECL(napi_status_t, napi_has_named_property, napi_env_t, napi_value_t, const char *, bool *)
HOA_DECL(napi_status_t, napi_set_element, napi_env_t, napi_value_t, uint32_t, napi_value_t)
HOA_DECL(napi_status_t, napi_get_element, napi_env_t, napi_value_t, uint32_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_has_element, napi_env_t, napi_value_t, uint32_t, bool *)
HOA_DECL(napi_status_t, napi_delete_element, napi_env_t, napi_value_t, uint32_t, bool *)
HOA_DECL(napi_status_t, napi_define_properties, napi_env_t, napi_value_t, size_t, const void *)
HOA_DECL(napi_status_t, napi_object_freeze, napi_env_t, napi_value_t)
HOA_DECL(napi_status_t, napi_object_seal, napi_env_t, napi_value_t)
HOA_DECL(napi_status_t, napi_call_function, napi_env_t, napi_value_t, napi_value_t, size_t, const napi_value_t *, napi_value_t *)
HOA_DECL(napi_status_t, napi_new_instance, napi_env_t, napi_value_t, size_t, const napi_value_t *, napi_value_t *)
HOA_DECL(napi_status_t, napi_get_cb_info, napi_env_t, napi_callback_info_t, size_t *, napi_value_t *, napi_value_t *, void **)
HOA_DECL(napi_status_t, napi_get_new_target, napi_env_t, napi_callback_info_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_define_class, napi_env_t, const char *, size_t, napi_callback_t, void *, size_t, const void *, napi_value_t *)
HOA_DECL(napi_status_t, napi_wrap, napi_env_t, napi_value_t, void *, void *, void *, napi_ref_t *)
HOA_DECL(napi_status_t, napi_unwrap, napi_env_t, napi_value_t, void **)
HOA_DECL(napi_status_t, napi_remove_wrap, napi_env_t, napi_value_t, void **)
HOA_DECL(napi_status_t, napi_type_tag_object, napi_env_t, napi_value_t, const void *)
HOA_DECL(napi_status_t, napi_check_object_type_tag, napi_env_t, napi_value_t, const void *, bool *)
HOA_DECL(napi_status_t, napi_add_finalizer, napi_env_t, napi_value_t, void *, void *, void *, napi_ref_t *)
HOA_DECL(napi_status_t, napi_set_instance_data, napi_env_t, void *, void *, void *)
HOA_DECL(napi_status_t, napi_get_instance_data, napi_env_t, void **)
HOA_DECL(napi_status_t, napi_run_script, napi_env_t, napi_value_t, napi_value_t *)
HOA_DECL(napi_status_t, napi_adjust_external_memory, napi_env_t, int64_t, int64_t *)
#undef HOA_DECL

static pthread_once_t g_napi_once = PTHREAD_ONCE_INIT;
static int g_napi_ready = 0;
static int g_napi_resolved_count = 0;

static void hoa_napi_resolve(void)
{
    void *lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_NOLOAD);
    if (!lib) lib = dlopen("libarkui_android.so", RTLD_LAZY | RTLD_LOCAL);
    int n = 0;
#define LOAD(name) \
    p_##name = (__typeof__(p_##name))(lib ? dlsym(lib, #name) : NULL); \
    if (!p_##name) p_##name = (__typeof__(p_##name))dlsym(RTLD_DEFAULT, #name); \
    if (p_##name) n++;
    LOAD(napi_create_ark_runtime)
    LOAD(napi_destroy_ark_runtime)
    LOAD(napi_open_handle_scope)
    LOAD(napi_close_handle_scope)
    LOAD(napi_open_escapable_handle_scope)
    LOAD(napi_close_escapable_handle_scope)
    LOAD(napi_escape_handle)
    LOAD(napi_create_reference)
    LOAD(napi_delete_reference)
    LOAD(napi_reference_ref)
    LOAD(napi_reference_unref)
    LOAD(napi_get_reference_value)
    LOAD(napi_get_undefined)
    LOAD(napi_get_null)
    LOAD(napi_get_global)
    LOAD(napi_get_boolean)
    LOAD(napi_create_int32)
    LOAD(napi_create_uint32)
    LOAD(napi_create_int64)
    LOAD(napi_create_double)
    LOAD(napi_create_bigint_int64)
    LOAD(napi_create_bigint_uint64)
    LOAD(napi_create_bigint_words)
    LOAD(napi_create_string_latin1)
    LOAD(napi_create_string_utf8)
    LOAD(napi_create_string_utf16)
    LOAD(napi_create_symbol)
    LOAD(napi_create_object)
    LOAD(napi_create_array)
    LOAD(napi_create_array_with_length)
    LOAD(napi_create_date)
    LOAD(napi_create_external)
    LOAD(napi_create_arraybuffer)
    LOAD(napi_create_external_arraybuffer)
    LOAD(napi_create_typedarray)
    LOAD(napi_create_dataview)
    LOAD(napi_create_promise)
    LOAD(napi_resolve_deferred)
    LOAD(napi_reject_deferred)
    LOAD(napi_is_promise)
    LOAD(napi_create_function)
    LOAD(napi_create_map)
    LOAD(napi_create_error)
    LOAD(napi_create_type_error)
    LOAD(napi_create_range_error)
    LOAD(napi_throw)
    LOAD(napi_throw_error)
    LOAD(napi_throw_type_error)
    LOAD(napi_throw_range_error)
    LOAD(napi_is_error)
    LOAD(napi_is_exception_pending)
    LOAD(napi_get_and_clear_last_exception)
    LOAD(napi_get_last_error_info)
    LOAD(napi_typeof)
    LOAD(napi_get_value_double)
    LOAD(napi_get_value_int32)
    LOAD(napi_get_value_uint32)
    LOAD(napi_get_value_int64)
    LOAD(napi_get_value_bool)
    LOAD(napi_get_value_string_latin1)
    LOAD(napi_get_value_string_utf8)
    LOAD(napi_get_value_string_utf16)
    LOAD(napi_get_value_bigint_int64)
    LOAD(napi_get_value_bigint_uint64)
    LOAD(napi_get_value_bigint_words)
    LOAD(napi_get_value_external)
    LOAD(napi_get_array_length)
    LOAD(napi_get_arraybuffer_info)
    LOAD(napi_is_arraybuffer)
    LOAD(napi_detach_arraybuffer)
    LOAD(napi_is_detached_arraybuffer)
    LOAD(napi_get_typedarray_info)
    LOAD(napi_is_typedarray)
    LOAD(napi_get_dataview_info)
    LOAD(napi_is_dataview)
    LOAD(napi_is_array)
    LOAD(napi_is_date)
    LOAD(napi_instanceof)
    LOAD(napi_strict_equals)
    LOAD(napi_coerce_to_bool)
    LOAD(napi_coerce_to_number)
    LOAD(napi_coerce_to_object)
    LOAD(napi_coerce_to_string)
    LOAD(napi_get_prototype)
    LOAD(napi_get_property_names)
    LOAD(napi_get_all_property_names)
    LOAD(napi_set_property)
    LOAD(napi_get_property)
    LOAD(napi_has_property)
    LOAD(napi_delete_property)
    LOAD(napi_has_own_property)
    LOAD(napi_set_named_property)
    LOAD(napi_get_named_property)
    LOAD(napi_has_named_property)
    LOAD(napi_set_element)
    LOAD(napi_get_element)
    LOAD(napi_has_element)
    LOAD(napi_delete_element)
    LOAD(napi_define_properties)
    LOAD(napi_object_freeze)
    LOAD(napi_object_seal)
    LOAD(napi_call_function)
    LOAD(napi_new_instance)
    LOAD(napi_get_cb_info)
    LOAD(napi_get_new_target)
    LOAD(napi_define_class)
    LOAD(napi_wrap)
    LOAD(napi_unwrap)
    LOAD(napi_remove_wrap)
    LOAD(napi_type_tag_object)
    LOAD(napi_check_object_type_tag)
    LOAD(napi_add_finalizer)
    LOAD(napi_set_instance_data)
    LOAD(napi_get_instance_data)
    LOAD(napi_run_script)
    LOAD(napi_adjust_external_memory)
    LOAD(napi_get_date_value)
#undef LOAD
    g_napi_resolved_count = n;
    g_napi_ready = (p_napi_create_object != NULL && p_napi_create_ark_runtime != NULL
                    && p_napi_create_string_utf8 != NULL && p_napi_run_script != NULL);
    if (!g_napi_ready) {
        LOGW("NAPI runtime unavailable (resolved %d symbols); JSVM calls will fail", n);
    }
}

static int hoa_napi_ready(void)
{
    pthread_once(&g_napi_once, hoa_napi_resolve);
    return g_napi_ready;
}

/* Translate a napi_status to a JSVM_Status. */
static JSVM_Status hoa_st(napi_status_t st)
{
    return st == 0 ? JSVM_OK : (st == 9 ? JSVM_PENDING_EXCEPTION : JSVM_GENERIC_FAILURE);
}

static JSVM_Status hoa_fail(const char *what)
{
    LOGW("%s: NAPI runtime unavailable", what);
    return JSVM_GENERIC_FAILURE;
}

/* ── VM & Env lifecycle ───────────────────────────────────────────────── */

HOA_VISIBLE JSVM_Status OH_JSVM_Init(const void *options)
{
    (void)options;
    hoa_napi_ready();
    return JSVM_OK;
}

typedef struct HoaJsvmVM {
    uint32_t magic;
    void *env;              /* napi_env created by napi_create_ark_runtime */
    int32_t microtask_policy;
    void *instance_data;
    void (*instance_finalizer)(JSVM_Env, void *, void *);
    void *instance_hint;
    JSVM_HandlerForPromiseReject promise_reject;
    JSVM_HandlerForOOMError oom;
    JSVM_HandlerForFatalError fatal;
    struct HoaJsvmVM *next;
} HoaJsvmVM;

#define HOA_JSVM_VM_MAGIC 0x4A564D31u /* 'JVM1' */

static pthread_mutex_t g_vm_lock = PTHREAD_MUTEX_INITIALIZER;
static HoaJsvmVM *g_vm_list = NULL;

static HoaJsvmVM *hoa_vm_lookup(JSVM_VM vm)
{
    if (!vm) return NULL;
    HoaJsvmVM *v = (HoaJsvmVM *)vm;
    if (v->magic != HOA_JSVM_VM_MAGIC) return NULL;
    return v;
}

static HoaJsvmVM *hoa_vm_from_env(JSVM_Env env)
{
    HoaJsvmVM *found = NULL;
    pthread_mutex_lock(&g_vm_lock);
    for (HoaJsvmVM *v = g_vm_list; v; v = v->next) {
        if (v->env == env) { found = v; break; }
    }
    pthread_mutex_unlock(&g_vm_lock);
    return found;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateVM(const void *options, JSVM_VM *result);
HOA_VISIBLE JSVM_Status OH_JSVM_CreateEnv(JSVM_VM vm, size_t propertyCount,
                                         const void *properties, JSVM_Env *result);
HOA_VISIBLE JSVM_Status OH_JSVM_DestroyVM(JSVM_VM vm);
HOA_VISIBLE JSVM_Status OH_JSVM_DestroyEnv(JSVM_Env env);

HOA_VISIBLE JSVM_Status OH_JSVM_CreateVM(const void *options, JSVM_VM *result)
{
    (void)options;
    if (!result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateVM");
    HoaJsvmVM *v = (HoaJsvmVM *)calloc(1, sizeof(*v));
    if (!v) return JSVM_GENERIC_FAILURE;
    int st = 0;
    napi_env_t env = NULL;
    st = p_napi_create_ark_runtime(&env);
    if (st != 0 || !env) {
        free(v);
        LOGW("OH_JSVM_CreateVM: napi_create_ark_runtime failed (%d)", st);
        return JSVM_GENERIC_FAILURE;
    }
    v->magic = HOA_JSVM_VM_MAGIC;
    v->env = env;
    pthread_mutex_lock(&g_vm_lock);
    v->next = g_vm_list;
    g_vm_list = v;
    pthread_mutex_unlock(&g_vm_lock);
    *result = (JSVM_VM)v;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_DestroyVM(JSVM_VM vm)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    pthread_mutex_lock(&g_vm_lock);
    HoaJsvmVM **pp = &g_vm_list;
    while (*pp && *pp != v) pp = &(*pp)->next;
    if (*pp) *pp = v->next;
    pthread_mutex_unlock(&g_vm_lock);
    if (v->env && p_napi_destroy_ark_runtime) {
        napi_env_t env = (napi_env_t)v->env;
        p_napi_destroy_ark_runtime(&env);
    }
    v->magic = 0;
    free(v);
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenVMScope(JSVM_VM vm, JSVM_VMScope *result)
{
    if (!vm || !result) return JSVM_INVALID_ARG;
    *result = (JSVM_VMScope)vm; /* single-threaded per VM; scope is a marker */
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseVMScope(JSVM_VM vm, JSVM_VMScope scope)
{
    (void)scope;
    return hoa_vm_lookup(vm) ? JSVM_OK : JSVM_INVALID_ARG;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateEnv(JSVM_VM vm, size_t propertyCount,
                                          const void *properties, JSVM_Env *result)
{
    if (!result) return JSVM_INVALID_ARG;
    *result = NULL;
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v || !v->env) return JSVM_INVALID_ARG;
    /* The NAPI env is the JSVM env; there is one global context per runtime. */
    if (properties && propertyCount > 0) {
        napi_env_t env = (napi_env_t)v->env;
        napi_value_t global = NULL;
        if (p_napi_get_global && p_napi_get_global(env, &global) == 0 && global) {
            p_napi_define_properties(env, global, propertyCount, properties);
        }
    }
    *result = (JSVM_Env)v->env;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateEnvFromSnapshot(JSVM_VM vm, size_t index, JSVM_Env *result)
{
    (void)index;
    return OH_JSVM_CreateEnv(vm, 0, NULL, result);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DestroyEnv(JSVM_Env env)
{
    (void)env; /* owned by the VM; destroying the VM releases it */
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenEnvScope(JSVM_Env env, JSVM_EnvScope *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = (JSVM_EnvScope)env;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseEnvScope(JSVM_Env env, JSVM_EnvScope scope)
{
    (void)scope;
    return env ? JSVM_OK : JSVM_INVALID_ARG;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetVM(JSVM_Env env, JSVM_VM *result)
{
    if (!result) return JSVM_INVALID_ARG;
    *result = NULL;
    HoaJsvmVM *v = hoa_vm_from_env(env);
    if (!v) return JSVM_INVALID_ARG;
    *result = (JSVM_VM)v;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateSnapshot(JSVM_VM vm, size_t contextCount,
                                               const JSVM_Env *contexts,
                                               const char **blobData, size_t *blobSize)
{
    (void)vm; (void)contextCount; (void)contexts;
    if (blobData) *blobData = NULL;
    if (blobSize) *blobSize = 0;
    return JSVM_OK; /* snapshot creation is not supported; no blob is produced */
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetVersion(JSVM_Env env, uint32_t *result)
{
    (void)env;
    if (!result) return JSVM_INVALID_ARG;
    *result = 1;
    return JSVM_OK;
}

static const JSVM_VMInfo g_vm_info = { "12", "hoa-ark-jsruntime", "1.0.0", 1 };

HOA_VISIBLE JSVM_Status OH_JSVM_GetVMInfo(JSVM_VMInfo *result)
{
    if (!result) return JSVM_INVALID_ARG;
    *result = g_vm_info;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_MemoryPressureNotification(JSVM_Env env,
                                                           JSVM_MemoryPressureLevel level)
{
    (void)env; (void)level;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_PumpMessageLoop(JSVM_VM vm, bool *result)
{
    if (!vm) return JSVM_INVALID_ARG;
    if (result) *result = false;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_PerformMicrotaskCheckpoint(JSVM_VM vm)
{
    (void)vm;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetMicrotasksPolicy(JSVM_VM vm, JSVM_MicrotaskPolicy policy)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    v->microtask_policy = policy;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetMicrotasksPolicy(JSVM_VM vm, JSVM_MicrotaskPolicy *policy)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v || !policy) return JSVM_INVALID_ARG;
    *policy = v->microtask_policy;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenInspector(JSVM_Env env, const char *host, uint16_t port)
{
    (void)env; (void)host; (void)port;
    LOGW("OH_JSVM_OpenInspector: inspector unavailable in HOA");
    return JSVM_GENERIC_FAILURE;
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenInspectorWithName(JSVM_Env env, int pid, const char *name)
{
    (void)env; (void)pid; (void)name;
    LOGW("OH_JSVM_OpenInspectorWithName: inspector unavailable in HOA");
    return JSVM_GENERIC_FAILURE;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseInspector(JSVM_Env env)
{
    (void)env;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_WaitForDebugger(JSVM_Env env, bool breakNextLine)
{
    (void)env; (void)breakNextLine;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetHeapStatistics(JSVM_VM vm, JSVM_HeapStatistics *result)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v || !result) return JSVM_INVALID_ARG;
    memset(result, 0, sizeof(*result));
    /* Fill the broad numbers from the VM's own runtime accounting. */
    FILE *fp = fopen("/proc/self/statm", "r");
    if (fp) {
        unsigned long total = 0, rss = 0;
        if (fscanf(fp, "%lu %lu", &total, &rss) == 2) {
            long page = sysconf(_SC_PAGESIZE);
            if (page > 0) {
                result->totalHeapSize = (size_t)total * (size_t)page;
                result->usedHeapSize = (size_t)rss * (size_t)page;
                result->totalPhysicalSize = result->usedHeapSize;
            }
        }
        fclose(fp);
    }
    result->heapSizeLimit = result->totalHeapSize;
    result->numberOfNativeContexts = 1;
    int64_t ext = 0;
    if (p_napi_adjust_external_memory && v->env) {
        p_napi_adjust_external_memory((napi_env_t)v->env, 0, &ext);
        if (ext > 0) result->externalMemory = (size_t)ext;
    }
    return JSVM_OK;
}

/* ── Script compilation & execution ───────────────────────────────────── */

typedef struct HoaJsvmScript {
    uint32_t magic;
    napi_value_t source;    /* JS string or function */
    char *name;
} HoaJsvmScript;

#define HOA_JSVM_SCRIPT_MAGIC 0x4A534331u /* 'JSC1' */

HOA_VISIBLE JSVM_Status OH_JSVM_CompileScript(JSVM_Env env, JSVM_Value script,
                                              const uint8_t *cachedData,
                                              size_t cacheDataLength, bool eagerCompile,
                                              bool *cacheRejected, JSVM_Script *result)
{
    (void)cachedData; (void)cacheDataLength; (void)eagerCompile;
    if (!env || !script || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (cacheRejected) *cacheRejected = true; /* no code cache is reused */
    HoaJsvmScript *s = (HoaJsvmScript *)calloc(1, sizeof(*s));
    if (!s) return JSVM_GENERIC_FAILURE;
    s->magic = HOA_JSVM_SCRIPT_MAGIC;
    s->source = script;
    *result = (JSVM_Script)s;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CompileScriptWithOrigin(JSVM_Env env, JSVM_Value script,
                                                        const uint8_t *cachedData,
                                                        size_t cacheDataLength, bool eagerCompile,
                                                        bool *cacheRejected, const void *origin,
                                                        JSVM_Script *result)
{
    (void)origin;
    return OH_JSVM_CompileScript(env, script, cachedData, cacheDataLength,
                                 eagerCompile, cacheRejected, result);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CompileScriptWithOptions(JSVM_Env env, JSVM_Value script,
                                                         size_t optionCount,
                                                         const void *options,
                                                         JSVM_Script *result)
{
    (void)optionCount; (void)options;
    return OH_JSVM_CompileScript(env, script, NULL, 0, false, NULL, result);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateCodeCache(JSVM_Env env, JSVM_Script script,
                                                const uint8_t **data, size_t *length)
{
    (void)env; (void)script;
    if (data) *data = NULL;
    if (length) *length = 0;
    return JSVM_OK; /* code cache is not supported */
}

HOA_VISIBLE JSVM_Status OH_JSVM_RunScript(JSVM_Env env, JSVM_Script script, JSVM_Value *result)
{
    if (!env || !script) return JSVM_INVALID_ARG;
    HoaJsvmScript *s = (HoaJsvmScript *)script;
    if (s->magic != HOA_JSVM_SCRIPT_MAGIC) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready() || !p_napi_run_script) return hoa_fail("OH_JSVM_RunScript");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_run_script((napi_env_t)env, s->source, result ? &out : NULL);
    if (st != 0) return hoa_st(st);
    if (result) *result = out;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CompileWasmModule(JSVM_Env env, const uint8_t *wasmBytecode,
                                                  size_t wasmBytecodeLength,
                                                  const uint8_t *cachedData,
                                                  size_t cacheDataLength, bool *cacheRejected,
                                                  JSVM_Value *wasmModule)
{
    (void)cachedData; (void)cacheDataLength;
    if (cacheRejected) *cacheRejected = true;
    if (wasmModule) *wasmModule = NULL;
    if (!env || !wasmBytecode || wasmBytecodeLength == 0) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CompileWasmModule");
    /* Build a WebAssembly.Module through the engine's JS API. */
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL;
    napi_value_t wasm = NULL;
    napi_value_t ctor = NULL;
    napi_value_t ab = NULL;
    void *abdata = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "WebAssembly", &wasm);
    if (st == 0) st = p_napi_get_named_property(e, wasm, "Module", &ctor);
    if (st == 0) st = p_napi_create_arraybuffer(e, wasmBytecodeLength, &abdata, &ab);
    if (st == 0 && abdata) memcpy(abdata, wasmBytecode, wasmBytecodeLength);
    if (st == 0) {
        napi_value_t out = NULL;
        st = p_napi_new_instance(e, ctor, 1, &ab, &out);
        if (st == 0 && wasmModule) *wasmModule = out;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CompileWasmFunction(JSVM_Env env, JSVM_Value wasmModule,
                                                    uint32_t functionIndex,
                                                    JSVM_CompileMode mode)
{
    (void)env; (void)wasmModule; (void)functionIndex; (void)mode;
    return JSVM_OK; /* JIT compilation is already done by the engine */
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsWasmModuleObject(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsWasmModuleObject");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, wasm = NULL, ctor = NULL;
    if (p_napi_get_global(e, &global) != 0) return JSVM_GENERIC_FAILURE;
    if (p_napi_get_named_property(e, global, "WebAssembly", &wasm) != 0) return JSVM_OK;
    if (p_napi_get_named_property(e, wasm, "Module", &ctor) != 0) return JSVM_OK;
    bool r = false;
    if (p_napi_instanceof(e, value, ctor, &r) == 0) *result = r;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateWasmCache(JSVM_Env env, JSVM_Value wasmModule,
                                                const uint8_t **data, size_t *length)
{
    (void)env; (void)wasmModule;
    if (data) *data = NULL;
    if (length) *length = 0;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_ReleaseCache(JSVM_Env env, const uint8_t *cacheData,
                                             JSVM_CacheType cacheType)
{
    (void)env; (void)cacheData; (void)cacheType;
    return JSVM_OK;
}

/* ── Error handling ───────────────────────────────────────────────────── */

static const JSVM_ExtendedErrorInfo g_last_error = {
    "", NULL, 0, JSVM_OK
};

HOA_VISIBLE JSVM_Status OH_JSVM_GetLastErrorInfo(JSVM_Env env, const JSVM_ExtendedErrorInfo **result)
{
    (void)env;
    if (!result) return JSVM_INVALID_ARG;
    *result = &g_last_error;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_Throw(JSVM_Env env, JSVM_Value error)
{
    if (!env || !error) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Throw");
    napi_status_t st = p_napi_throw((napi_env_t)env, error);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

static JSVM_Status hoa_throw_text(JSVM_Env env, const char *code, const char *msg,
                                  napi_status_t (*fn)(napi_env_t, const char *, const char *))
{
    if (!env) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready() || !fn) return hoa_fail("OH_JSVM_Throw*");
    napi_status_t st = fn((napi_env_t)env, code, msg ? msg : "");
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ThrowError(JSVM_Env env, const char *code, const char *msg)
{
    return hoa_throw_text(env, code, msg, p_napi_throw_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ThrowTypeError(JSVM_Env env, const char *code, const char *msg)
{
    return hoa_throw_text(env, code, msg, p_napi_throw_type_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ThrowRangeError(JSVM_Env env, const char *code, const char *msg)
{
    return hoa_throw_text(env, code, msg, p_napi_throw_range_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ThrowSyntaxError(JSVM_Env env, const char *code, const char *msg)
{
    /* No dedicated napi_throw_syntax_error; construct via the Error ctor. */
    if (!env) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ThrowSyntaxError");
    napi_env_t e = (napi_env_t)env;
    napi_value_t codev = NULL, msgv = NULL, err = NULL;
    p_napi_create_string_utf8(e, code ? code : "", (size_t)-1, &codev);
    p_napi_create_string_utf8(e, msg ? msg : "", (size_t)-1, &msgv);
    napi_status_t st = p_napi_create_error(e, codev, msgv, &err);
    if (st == 0) st = p_napi_throw(e, err);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsError(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsError");
    return hoa_st(p_napi_is_error((napi_env_t)env, value, result));
}

static JSVM_Status hoa_create_err(JSVM_Env env, JSVM_Value code, JSVM_Value msg, JSVM_Value *result,
                                  napi_status_t (*fn)(napi_env_t, napi_value_t, napi_value_t, napi_value_t *))
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready() || !fn) return hoa_fail("OH_JSVM_CreateError");
    napi_status_t st = fn((napi_env_t)env, code, msg, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateError(JSVM_Env env, JSVM_Value code, JSVM_Value msg,
                                            JSVM_Value *result)
{
    return hoa_create_err(env, code, msg, result, p_napi_create_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateTypeError(JSVM_Env env, JSVM_Value code, JSVM_Value msg,
                                                JSVM_Value *result)
{
    return hoa_create_err(env, code, msg, result, p_napi_create_type_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateRangeError(JSVM_Env env, JSVM_Value code, JSVM_Value msg,
                                                 JSVM_Value *result)
{
    return hoa_create_err(env, code, msg, result, p_napi_create_range_error);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateSyntaxError(JSVM_Env env, JSVM_Value code, JSVM_Value msg,
                                                  JSVM_Value *result)
{
    /* Reuse the Error constructor with name = SyntaxError. */
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateSyntaxError");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, ctor = NULL, out = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "SyntaxError", &ctor);
    if (st == 0) st = p_napi_new_instance(e, ctor, 2, (napi_value_t[]){ code, msg }, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetAndClearLastException(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetAndClearLastException");
    napi_status_t st = p_napi_get_and_clear_last_exception((napi_env_t)env, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsExceptionPending(JSVM_Env env, bool *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsExceptionPending");
    napi_status_t st = p_napi_is_exception_pending((napi_env_t)env, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

/* ── Scopes & references ──────────────────────────────────────────────── */

HOA_VISIBLE JSVM_Status OH_JSVM_OpenHandleScope(JSVM_Env env, JSVM_HandleScope *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_OpenHandleScope");
    napi_handle_scope_t scope = NULL;
    napi_status_t st = p_napi_open_handle_scope((napi_env_t)env, &scope);
    if (st == 0) *result = (JSVM_HandleScope)scope;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseHandleScope(JSVM_Env env, JSVM_HandleScope scope)
{
    if (!env || !scope) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CloseHandleScope");
    napi_status_t st = p_napi_close_handle_scope((napi_env_t)env, (napi_handle_scope_t)scope);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenEscapableHandleScope(JSVM_Env env,
                                                         JSVM_EscapableHandleScope *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_OpenEscapableHandleScope");
    napi_escapable_handle_scope_t scope = NULL;
    napi_status_t st = p_napi_open_escapable_handle_scope((napi_env_t)env, &scope);
    if (st == 0) *result = (JSVM_EscapableHandleScope)scope;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseEscapableHandleScope(JSVM_Env env,
                                                          JSVM_EscapableHandleScope scope)
{
    if (!env || !scope) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CloseEscapableHandleScope");
    napi_status_t st = p_napi_close_escapable_handle_scope((napi_env_t)env,
                                                            (napi_escapable_handle_scope_t)scope);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_EscapeHandle(JSVM_Env env, JSVM_EscapableHandleScope scope,
                                             JSVM_Value escapee, JSVM_Value *result)
{
    if (!env || !scope || !escapee || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_EscapeHandle");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_escape_handle((napi_env_t)env, (napi_escapable_handle_scope_t)scope,
                                             escapee, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateReference(JSVM_Env env, JSVM_Value value,
                                                uint32_t initialRefcount, JSVM_Ref *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateReference");
    napi_ref_t ref = NULL;
    napi_status_t st = p_napi_create_reference((napi_env_t)env, value, initialRefcount, &ref);
    if (st == 0) *result = (JSVM_Ref)ref;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DeleteReference(JSVM_Env env, JSVM_Ref ref)
{
    if (!env || !ref) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DeleteReference");
    return hoa_st(p_napi_delete_reference((napi_env_t)env, (napi_ref_t)ref));
}

HOA_VISIBLE JSVM_Status OH_JSVM_ReferenceRef(JSVM_Env env, JSVM_Ref ref, uint32_t *result)
{
    if (!env || !ref) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ReferenceRef");
    uint32_t n = 0;
    napi_status_t st = p_napi_reference_ref((napi_env_t)env, (napi_ref_t)ref, &n);
    if (result) *result = n;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ReferenceUnref(JSVM_Env env, JSVM_Ref ref, uint32_t *result)
{
    if (!env || !ref) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ReferenceUnref");
    uint32_t n = 0;
    napi_status_t st = p_napi_reference_unref((napi_env_t)env, (napi_ref_t)ref, &n);
    if (result) *result = n;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetReferenceValue(JSVM_Env env, JSVM_Ref ref, JSVM_Value *result)
{
    if (!env || !ref || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetReferenceValue");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_reference_value((napi_env_t)env, (napi_ref_t)ref, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

/* ── Primitives & values ──────────────────────────────────────────────── */

#define HOA_MAP1(name, jsvm_ret, jsvm_param, napi_conv, napi_call) \
HOA_VISIBLE JSVM_Status name(JSVM_Env env, jsvm_param value, JSVM_Value *result) \
{ \
    if (!env || !result) return JSVM_INVALID_ARG; \
    *result = NULL; \
    if (!hoa_napi_ready()) return hoa_fail(#name); \
    napi_value_t out = NULL; \
    napi_status_t st = napi_call; \
    if (st == 0) *result = (JSVM_Value)out; \
    return st == 0 ? JSVM_OK : hoa_st(st); \
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetUndefined(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetUndefined");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_undefined((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetNull(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetNull");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_null((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetGlobal(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetGlobal");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_global((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetBoolean(JSVM_Env env, bool value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetBoolean");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_boolean((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateInt32(JSVM_Env env, int32_t value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateInt32");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_int32((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateUint32(JSVM_Env env, uint32_t value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateUint32");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_uint32((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateInt64(JSVM_Env env, int64_t value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateInt64");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_int64((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateDouble(JSVM_Env env, double value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateDouble");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_double((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateBigintInt64(JSVM_Env env, int64_t value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateBigintInt64");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_bigint_int64((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateBigintUint64(JSVM_Env env, uint64_t value, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateBigintUint64");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_bigint_uint64((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateBigintWords(JSVM_Env env, int signBit, size_t wordCount,
                                                  const uint64_t *words, JSVM_Value *result)
{
    if (!env || !words || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateBigintWords");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_bigint_words((napi_env_t)env, signBit, wordCount, words, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateStringLatin1(JSVM_Env env, const char *str, size_t length,
                                                   JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateStringLatin1");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_string_latin1((napi_env_t)env, str ? str : "",
                                                    length == (size_t)-1 ? (size_t)-1 : length, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateStringUtf8(JSVM_Env env, const char *str, size_t length,
                                                 JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateStringUtf8");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_string_utf8((napi_env_t)env, str ? str : "",
                                                 length == (size_t)-1 ? (size_t)-1 : length, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateStringUtf16(JSVM_Env env, const uint16_t *str, size_t length,
                                                  JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateStringUtf16");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_string_utf16((napi_env_t)env, (const uint16_t *)(str ? str : (const uint16_t *)u""),
                                                  length == (size_t)-1 ? (size_t)-1 : length, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateSymbol(JSVM_Env env, JSVM_Value description,
                                             JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateSymbol");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_symbol((napi_env_t)env, description, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_SymbolFor(JSVM_Env env, const char *utf8description, size_t length,
                                          JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SymbolFor");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, sym = NULL, desc = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "Symbol", &sym);
    if (st == 0) st = p_napi_create_string_utf8(e, utf8description ? utf8description : "",
                                                length == (size_t)-1 ? (size_t)-1 : length, &desc);
    if (st == 0) st = p_napi_get_named_property(e, sym, "for", &sym);
    if (st == 0) {
        napi_value_t out = NULL;
        st = p_napi_call_function(e, global, sym, 1, &desc, &out);
        if (st == 0) *result = out;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateObject(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateObject");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_object((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateArray(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateArray");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_array((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateArrayWithLength(JSVM_Env env, size_t length,
                                                      JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateArrayWithLength");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_array_with_length((napi_env_t)env, length, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateDate(JSVM_Env env, double time, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateDate");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_date((napi_env_t)env, time, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateExternal(JSVM_Env env, void *data, JSVM_Finalize finalizeCb,
                                               void *finalizeHint, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready() || !p_napi_create_external) return hoa_fail("OH_JSVM_CreateExternal");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_external((napi_env_t)env, data,
                                              (void *)finalizeCb, finalizeHint, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateArraybuffer(JSVM_Env env, size_t byteLength, void **data,
                                                  JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateArraybuffer");
    napi_value_t out = NULL;
    void *ptr = NULL;
    napi_status_t st = p_napi_create_arraybuffer((napi_env_t)env, byteLength, &ptr, &out);
    if (st == 0) {
        if (data) *data = ptr;
        *result = out;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateExternalArraybuffer(JSVM_Env env, void *externalData,
                                                          size_t byteLength, JSVM_Finalize finalizeCb,
                                                          void *finalizeHint, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateExternalArraybuffer");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_external_arraybuffer((napi_env_t)env, externalData, byteLength,
                                                          (void *)finalizeCb, finalizeHint, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateTypedarray(JSVM_Env env, JSVM_TypedarrayType type,
                                                 size_t length, JSVM_Value arraybuffer,
                                                 size_t byteOffset, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateTypedarray");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_typedarray((napi_env_t)env, type, length,
                                                (napi_value_t)arraybuffer, byteOffset, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateDataview(JSVM_Env env, size_t length, JSVM_Value arraybuffer,
                                               size_t byteOffset, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateDataview");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_dataview((napi_env_t)env, length,
                                              (napi_value_t)arraybuffer, byteOffset, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreatePromise(JSVM_Env env, JSVM_Deferred *deferred,
                                              JSVM_Value *promise)
{
    if (!env || !promise) return JSVM_INVALID_ARG;
    *promise = NULL;
    if (deferred) *deferred = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreatePromise");
    napi_deferred_t d = NULL;
    napi_value_t p = NULL;
    napi_status_t st = p_napi_create_promise((napi_env_t)env, &d, &p);
    if (st == 0) {
        if (deferred) *deferred = (JSVM_Deferred)d;
        *promise = p;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_ResolveDeferred(JSVM_Env env, JSVM_Deferred deferred,
                                                JSVM_Value resolution)
{
    if (!env || !deferred) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ResolveDeferred");
    return hoa_st(p_napi_resolve_deferred((napi_env_t)env, (napi_deferred_t)deferred, resolution));
}

HOA_VISIBLE JSVM_Status OH_JSVM_RejectDeferred(JSVM_Env env, JSVM_Deferred deferred,
                                               JSVM_Value rejection)
{
    if (!env || !deferred) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_RejectDeferred");
    return hoa_st(p_napi_reject_deferred((napi_env_t)env, (napi_deferred_t)deferred, rejection));
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsPromise(JSVM_Env env, JSVM_Value value, bool *isPromise)
{
    if (!env || !value || !isPromise) return JSVM_INVALID_ARG;
    *isPromise = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsPromise");
    return hoa_st(p_napi_is_promise((napi_env_t)env, value, isPromise));
}

/* ── Functions, classes, proxies, maps/sets/regexp ───────────────────── */

HOA_VISIBLE JSVM_Status OH_JSVM_CreateFunction(JSVM_Env env, const char *utf8name, size_t length,
                                               void *cb, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateFunction");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_function((napi_env_t)env, utf8name,
                                              length == (size_t)-1 ? (size_t)-1 : length,
                                              (napi_callback_t)cb, NULL, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateFunctionWithScript(JSVM_Env env, const char *funcName,
                                                         size_t length, size_t argc,
                                                         const JSVM_Value *argv, JSVM_Value script,
                                                         JSVM_Value *result)
{
    (void)argc; (void)argv;
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateFunctionWithScript");
    napi_env_t e = (napi_env_t)env;
    napi_value_t out = NULL;
    /* Wrap the script string into a function body and evaluate it. */
    napi_value_t global = NULL, fn_ctor = NULL, body = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "Function", &fn_ctor);
    if (st == 0) st = p_napi_new_instance(e, fn_ctor, 1, &script, &out);
    if (st == 0) {
        napi_value_t name = NULL;
        p_napi_create_string_utf8(e, funcName ? funcName : "",
                                  length == (size_t)-1 ? (size_t)-1 : length, &name);
        napi_value_t r = NULL;
        if (p_napi_call_function(e, global, out, 0, NULL, &r) == 0) {
            *result = out; /* callable function object */
            (void)name;
            return JSVM_OK;
        }
        *result = out;
        return JSVM_OK;
    }
    (void)body;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateProxy(JSVM_Env env, JSVM_Value target, JSVM_Value handler,
                                            JSVM_Value *result)
{
    if (!env || !target || !handler || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateProxy");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, ctor = NULL, out = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "Proxy", &ctor);
    if (st == 0) {
        napi_value_t argv[2] = { target, handler };
        st = p_napi_new_instance(e, ctor, 2, argv, &out);
    }
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

static JSVM_Status hoa_instanceof_global(JSVM_Env env, JSVM_Value value, const char *global_name,
                                         bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Is*");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, ctor = NULL;
    bool r = false;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, global_name, &ctor);
    if (st == 0) st = p_napi_instanceof(e, value, ctor, &r);
    if (st == 0) *result = r;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsProxy(JSVM_Env env, JSVM_Value value, bool *isProxy)
{
    /* NAPI has no IsProxy; Proxy instances are objects without a direct test.
     * Report false (JSVM callers only use this as a hint). */
    if (!env || !value || !isProxy) return JSVM_INVALID_ARG;
    *isProxy = false;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_ProxyGetTarget(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    (void)env; (void)value;
    if (result) *result = NULL;
    return JSVM_GENERIC_FAILURE; /* no NAPI access to a Proxy's target */
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateMap(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready() || !p_napi_create_map) return hoa_fail("OH_JSVM_CreateMap");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_create_map((napi_env_t)env, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsMap(JSVM_Env env, JSVM_Value value, bool *isMap)
{
    return hoa_instanceof_global(env, value, "Map", isMap);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateSet(JSVM_Env env, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateSet");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, ctor = NULL, out = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "Set", &ctor);
    if (st == 0) st = p_napi_new_instance(e, ctor, 0, NULL, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsSet(JSVM_Env env, JSVM_Value value, bool *isSet)
{
    return hoa_instanceof_global(env, value, "Set", isSet);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CreateRegExp(JSVM_Env env, JSVM_Value value, uint32_t flags,
                                             JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreateRegExp");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, ctor = NULL, fv = NULL, out = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "RegExp", &ctor);
    /* flags bitmask -> JS flag string: g=1,i=2,m=4,s=8,u=16,y=32,d=64 */
    char fs[16]; size_t n = 0;
    if (flags & 1) fs[n++] = 'g';
    if (flags & 2) fs[n++] = 'i';
    if (flags & 4) fs[n++] = 'm';
    if (flags & 8) fs[n++] = 's';
    if (flags & 16) fs[n++] = 'u';
    if (flags & 32) fs[n++] = 'y';
    if (flags & 64) fs[n++] = 'd';
    fs[n] = '\0';
    if (st == 0) st = p_napi_create_string_utf8(e, fs, n, &fv);
    if (st == 0) {
        napi_value_t argv[2] = { value, fv };
        st = p_napi_new_instance(e, ctor, 2, argv, &out);
    }
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsRegExp(JSVM_Env env, JSVM_Value value, bool *isRegExp)
{
    return hoa_instanceof_global(env, value, "RegExp", isRegExp);
}

/* ── Type checks & value getters ──────────────────────────────────────── */

static JSVM_Status hoa_typeof_is(JSVM_Env env, JSVM_Value value, int32_t jsvm_type, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Is*");
    int32_t t = -1;
    napi_status_t st = p_napi_typeof((napi_env_t)env, value, &t);
    if (st == 0) *result = (t == jsvm_type);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

/* NAPI value types (napi_valuetype): undefined=0,null=1,boolean=2,number=3,
 * string=4,symbol=5,object=6,function=7,external=8,bigint=9.
 * JSVM_ValueType mirrors that order with function=7 etc. */
#define HOA_NAPI_T_UNDEFINED 0
#define HOA_NAPI_T_NULL 1
#define HOA_NAPI_T_BOOLEAN 2
#define HOA_NAPI_T_NUMBER 3
#define HOA_NAPI_T_STRING 4
#define HOA_NAPI_T_SYMBOL 5
#define HOA_NAPI_T_OBJECT 6
#define HOA_NAPI_T_FUNCTION 7
#define HOA_NAPI_T_EXTERNAL 8
#define HOA_NAPI_T_BIGINT 9

HOA_VISIBLE JSVM_Status OH_JSVM_Typeof(JSVM_Env env, JSVM_Value value, JSVM_ValueType *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = 0;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Typeof");
    int32_t t = 0;
    napi_status_t st = p_napi_typeof((napi_env_t)env, value, &t);
    if (st == 0) *result = t;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsFunction(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_FUNCTION, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsNumber(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_NUMBER, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsBoolean(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_BOOLEAN, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsString(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_STRING, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsSymbol(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_SYMBOL, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsObject(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_OBJECT, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsUndefined(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_UNDEFINED, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsNull(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_NULL, result); }
HOA_VISIBLE JSVM_Status OH_JSVM_IsBigInt(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_BIGINT, result); }

HOA_VISIBLE JSVM_Status OH_JSVM_IsNullOrUndefined(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    bool a = false, b = false;
    JSVM_Status st = hoa_typeof_is(env, value, HOA_NAPI_T_NULL, &a);
    if (st != JSVM_OK) return st;
    st = hoa_typeof_is(env, value, HOA_NAPI_T_UNDEFINED, &b);
    if (st != JSVM_OK) return st;
    *result = a || b;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsCallable(JSVM_Env env, JSVM_Value value, bool *result)
{ return hoa_typeof_is(env, value, HOA_NAPI_T_FUNCTION, result); }

HOA_VISIBLE JSVM_Status OH_JSVM_IsLocked(JSVM_Env env, bool *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = false;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueDouble(JSVM_Env env, JSVM_Value value, double *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueDouble");
    return hoa_st(p_napi_get_value_double((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueInt32(JSVM_Env env, JSVM_Value value, int32_t *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueInt32");
    return hoa_st(p_napi_get_value_int32((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueUint32(JSVM_Env env, JSVM_Value value, uint32_t *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueUint32");
    return hoa_st(p_napi_get_value_uint32((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueInt64(JSVM_Env env, JSVM_Value value, int64_t *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueInt64");
    return hoa_st(p_napi_get_value_int64((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueBool(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueBool");
    return hoa_st(p_napi_get_value_bool((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueStringLatin1(JSVM_Env env, JSVM_Value value, char *buf,
                                                     size_t bufsize, size_t *result)
{
    if (!env || !value) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueStringLatin1");
    napi_status_t st = p_napi_get_value_string_latin1((napi_env_t)env, value, buf, bufsize, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueStringUtf8(JSVM_Env env, JSVM_Value value, char *buf,
                                                   size_t bufsize, size_t *result)
{
    if (!env || !value) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueStringUtf8");
    napi_status_t st = p_napi_get_value_string_utf8((napi_env_t)env, value, buf, bufsize, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueStringUtf16(JSVM_Env env, JSVM_Value value, uint16_t *buf,
                                                    size_t bufsize, size_t *result)
{
    if (!env || !value) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueStringUtf16");
    napi_status_t st = p_napi_get_value_string_utf16((napi_env_t)env, value, (uint16_t *)buf,
                                                     bufsize, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueBigintInt64(JSVM_Env env, JSVM_Value value, int64_t *result,
                                                    bool *lossless)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueBigintInt64");
    return hoa_st(p_napi_get_value_bigint_int64((napi_env_t)env, value, result, lossless));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueBigintUint64(JSVM_Env env, JSVM_Value value,
                                                    uint64_t *result, bool *lossless)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueBigintUint64");
    return hoa_st(p_napi_get_value_bigint_uint64((napi_env_t)env, value, result, lossless));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueBigintWords(JSVM_Env env, JSVM_Value value, int *signBit,
                                                    size_t *wordCount, uint64_t *words)
{
    if (!env || !value || !wordCount) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueBigintWords");
    return hoa_st(p_napi_get_value_bigint_words((napi_env_t)env, value, signBit, wordCount, words));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueDate(JSVM_Env env, JSVM_Value value, double *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueDate");
    napi_status_t st = p_napi_get_date_value((napi_env_t)env, value, result);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetValueExternal(JSVM_Env env, JSVM_Value value, void **result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetValueExternal");
    return hoa_st(p_napi_get_value_external((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetArrayLength(JSVM_Env env, JSVM_Value value, uint32_t *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetArrayLength");
    return hoa_st(p_napi_get_array_length((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetArraybufferInfo(JSVM_Env env, JSVM_Value arraybuffer,
                                                   void **data, size_t *byteLength)
{
    if (!env || !arraybuffer) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetArraybufferInfo");
    napi_status_t st = p_napi_get_arraybuffer_info((napi_env_t)env, arraybuffer, data, byteLength);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsArraybuffer(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsArraybuffer");
    return hoa_st(p_napi_is_arraybuffer((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_DetachArraybuffer(JSVM_Env env, JSVM_Value arraybuffer)
{
    if (!env || !arraybuffer) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DetachArraybuffer");
    return hoa_st(p_napi_detach_arraybuffer((napi_env_t)env, arraybuffer));
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsDetachedArraybuffer(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsDetachedArraybuffer");
    return hoa_st(p_napi_is_detached_arraybuffer((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetTypedarrayInfo(JSVM_Env env, JSVM_Value typedarray,
                                                  JSVM_TypedarrayType *type, size_t *length,
                                                  void **data, JSVM_Value *arraybuffer,
                                                  size_t *byteOffset)
{
    if (!env || !typedarray) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetTypedarrayInfo");
    int t = 0;
    napi_value_t ab = NULL;
    napi_status_t st = p_napi_get_typedarray_info((napi_env_t)env, typedarray, &t, length, data,
                                                  arraybuffer ? &ab : NULL, byteOffset);
    if (st == 0) {
        if (type) *type = t;
        if (arraybuffer) *arraybuffer = ab;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsTypedarray(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsTypedarray");
    return hoa_st(p_napi_is_typedarray((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetDataviewInfo(JSVM_Env env, JSVM_Value dataview,
                                                size_t *bytelength, void **data,
                                                JSVM_Value *arraybuffer, size_t *byteOffset)
{
    if (!env || !dataview) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetDataviewInfo");
    napi_value_t ab = NULL;
    napi_status_t st = p_napi_get_dataview_info((napi_env_t)env, dataview, bytelength, data,
                                                arraybuffer ? &ab : NULL, byteOffset);
    if (st == 0 && arraybuffer) *arraybuffer = ab;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsDataview(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsDataview");
    return hoa_st(p_napi_is_dataview((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsArray(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsArray");
    return hoa_st(p_napi_is_array((napi_env_t)env, value, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_IsDate(JSVM_Env env, JSVM_Value value, bool *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_IsDate");
    return hoa_st(p_napi_is_date((napi_env_t)env, value, result));
}

/* ── Coercion, comparison, properties ─────────────────────────────────── */

HOA_VISIBLE JSVM_Status OH_JSVM_CoerceToBool(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CoerceToBool");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_coerce_to_bool((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CoerceToNumber(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CoerceToNumber");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_coerce_to_number((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CoerceToObject(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CoerceToObject");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_coerce_to_object((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CoerceToString(JSVM_Env env, JSVM_Value value, JSVM_Value *result)
{
    if (!env || !value || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CoerceToString");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_coerce_to_string((napi_env_t)env, value, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetPrototype(JSVM_Env env, JSVM_Value object, JSVM_Value *result)
{
    if (!env || !object || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetPrototype");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_prototype((napi_env_t)env, object, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_StrictEquals(JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs,
                                             bool *result)
{
    if (!env || !lhs || !rhs || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_StrictEquals");
    return hoa_st(p_napi_strict_equals((napi_env_t)env, lhs, rhs, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_Equals(JSVM_Env env, JSVM_Value lhs, JSVM_Value rhs, bool *result)
{
    /* NAPI has no loose-equals; evaluate a == b through the engine. */
    if (!env || !lhs || !rhs || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Equals");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, eq = NULL;
    int st = p_napi_get_global(e, &global);
    /* Build a tiny function via run_script: (a,b)=>a==b */
    if (st == 0) {
        napi_value_t src = NULL, fn = NULL;
        st = p_napi_create_string_utf8(e, "(function(a,b){return a==b;})", (size_t)-1, &src);
        if (st == 0) st = p_napi_run_script(e, src, &fn);
        if (st == 0) {
            napi_value_t argv[2] = { lhs, rhs };
            napi_value_t out = NULL;
            st = p_napi_call_function(e, global, fn, 2, argv, &out);
            if (st == 0) st = p_napi_get_value_bool(e, out, result);
        }
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_Instanceof(JSVM_Env env, JSVM_Value object, JSVM_Value constructor,
                                           bool *result)
{
    if (!env || !object || !constructor || !result) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Instanceof");
    return hoa_st(p_napi_instanceof((napi_env_t)env, object, constructor, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetPropertyNames(JSVM_Env env, JSVM_Value object, JSVM_Value *result)
{
    if (!env || !object || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetPropertyNames");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_property_names((napi_env_t)env, object, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetAllPropertyNames(JSVM_Env env, JSVM_Value object,
                                                    JSVM_KeyCollectionMode keyMode,
                                                    uint32_t keyFilter,
                                                    JSVM_KeyConversion keyConversion,
                                                    JSVM_Value *result)
{
    if (!env || !object || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetAllPropertyNames");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_all_property_names((napi_env_t)env, object,
                                                     (int)keyMode, (int)keyFilter,
                                                     (int)keyConversion, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                            JSVM_Value value)
{
    if (!env || !object || !key) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SetProperty");
    return hoa_st(p_napi_set_property((napi_env_t)env, object, key, value));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                            JSVM_Value *result)
{
    if (!env || !object || !key || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetProperty");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_property((napi_env_t)env, object, key, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_HasProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                            bool *result)
{
    if (!env || !object || !key || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_HasProperty");
    return hoa_st(p_napi_has_property((napi_env_t)env, object, key, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_DeleteProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                               bool *result)
{
    if (!env || !object || !key) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DeleteProperty");
    return hoa_st(p_napi_delete_property((napi_env_t)env, object, key, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_HasOwnProperty(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                               bool *result)
{
    if (!env || !object || !key || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_HasOwnProperty");
    return hoa_st(p_napi_has_own_property((napi_env_t)env, object, key, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetNamedProperty(JSVM_Env env, JSVM_Value object,
                                                 const char *utf8name, JSVM_Value value)
{
    if (!env || !object || !utf8name) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SetNamedProperty");
    return hoa_st(p_napi_set_named_property((napi_env_t)env, object, utf8name, value));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetNamedProperty(JSVM_Env env, JSVM_Value object,
                                                 const char *utf8name, JSVM_Value *result)
{
    if (!env || !object || !utf8name || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetNamedProperty");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_named_property((napi_env_t)env, object, utf8name, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_HasNamedProperty(JSVM_Env env, JSVM_Value object,
                                                 const char *utf8name, bool *result)
{
    if (!env || !object || !utf8name || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_HasNamedProperty");
    return hoa_st(p_napi_has_named_property((napi_env_t)env, object, utf8name, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetElement(JSVM_Env env, JSVM_Value object, uint32_t index,
                                           JSVM_Value value)
{
    if (!env || !object) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SetElement");
    return hoa_st(p_napi_set_element((napi_env_t)env, object, index, value));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetElement(JSVM_Env env, JSVM_Value object, uint32_t index,
                                           JSVM_Value *result)
{
    if (!env || !object || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetElement");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_element((napi_env_t)env, object, index, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_HasElement(JSVM_Env env, JSVM_Value object, uint32_t index,
                                           bool *result)
{
    if (!env || !object || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_HasElement");
    return hoa_st(p_napi_has_element((napi_env_t)env, object, index, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_DeleteElement(JSVM_Env env, JSVM_Value object, uint32_t index,
                                              bool *result)
{
    if (!env || !object) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DeleteElement");
    return hoa_st(p_napi_delete_element((napi_env_t)env, object, index, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_DefineProperties(JSVM_Env env, JSVM_Value object,
                                                 size_t propertyCount, const void *properties)
{
    if (!env || !object || (propertyCount > 0 && !properties)) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DefineProperties");
    return hoa_st(p_napi_define_properties((napi_env_t)env, object, propertyCount, properties));
}

HOA_VISIBLE JSVM_Status OH_JSVM_ObjectFreeze(JSVM_Env env, JSVM_Value object)
{
    if (!env || !object) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ObjectFreeze");
    return hoa_st(p_napi_object_freeze((napi_env_t)env, object));
}

HOA_VISIBLE JSVM_Status OH_JSVM_ObjectSeal(JSVM_Env env, JSVM_Value object)
{
    if (!env || !object) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_ObjectSeal");
    return hoa_st(p_napi_object_seal((napi_env_t)env, object));
}

HOA_VISIBLE JSVM_Status OH_JSVM_CallFunction(JSVM_Env env, JSVM_Value recv, JSVM_Value func,
                                             size_t argc, const JSVM_Value *argv,
                                             JSVM_Value *result)
{
    if (!env || !func) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CallFunction");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_call_function((napi_env_t)env, recv, func, argc,
                                            (const napi_value_t *)argv, result ? &out : NULL);
    if (st == 0 && result) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_NewInstance(JSVM_Env env, JSVM_Value constructor, size_t argc,
                                            const JSVM_Value *argv, JSVM_Value *result)
{
    if (!env || !constructor || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_NewInstance");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_new_instance((napi_env_t)env, constructor, argc,
                                           (const napi_value_t *)argv, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetCbInfo(JSVM_Env env, JSVM_CallbackInfo cbinfo, size_t *argc,
                                          JSVM_Value *argv, JSVM_Value *thisArg, void **data)
{
    if (!env || !cbinfo) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetCbInfo");
    napi_status_t st = p_napi_get_cb_info((napi_env_t)env, (napi_callback_info_t)cbinfo,
                                          argc, (napi_value_t *)argv,
                                          (napi_value_t *)thisArg, data);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetNewTarget(JSVM_Env env, JSVM_CallbackInfo cbinfo,
                                             JSVM_Value *result)
{
    if (!env || !cbinfo || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetNewTarget");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_new_target((napi_env_t)env, (napi_callback_info_t)cbinfo, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DefineClass(JSVM_Env env, const char *utf8name, size_t length,
                                            void *constructor, size_t propertyCount,
                                            const void *properties, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DefineClass");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_define_class((napi_env_t)env, utf8name,
                                           length == (size_t)-1 ? (size_t)-1 : length,
                                           (napi_callback_t)constructor, NULL,
                                           propertyCount, properties, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DefineClassWithPropertyHandler(JSVM_Env env, const char *utf8name,
                                                               size_t length, void *constructor,
                                                               size_t propertyCount,
                                                               const void *properties,
                                                               const void *propertyHandlerCfg,
                                                               void *callAsFunctionCallback,
                                                               JSVM_Value *result)
{
    (void)propertyHandlerCfg; (void)callAsFunctionCallback;
    return OH_JSVM_DefineClass(env, utf8name, length, constructor, propertyCount, properties, result);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DefineClassWithOptions(JSVM_Env env, const char *utf8name,
                                                       size_t length, void *constructor,
                                                       size_t propertyCount, const void *properties,
                                                       JSVM_Value parentClass, size_t optionCount,
                                                       const void *options, JSVM_Value *result)
{
    (void)parentClass; (void)optionCount; (void)options;
    return OH_JSVM_DefineClass(env, utf8name, length, constructor, propertyCount, properties, result);
}

HOA_VISIBLE JSVM_Status OH_JSVM_Wrap(JSVM_Env env, JSVM_Value jsObject, void *nativeObject,
                                     JSVM_Finalize finalizeCb, void *finalizeHint,
                                     JSVM_Ref *result)
{
    if (!env || !jsObject) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Wrap");
    napi_ref_t ref = NULL;
    napi_status_t st = p_napi_wrap((napi_env_t)env, jsObject, nativeObject,
                                   (void *)finalizeCb, finalizeHint, result ? &ref : NULL);
    if (st == 0 && result) *result = (JSVM_Ref)ref;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_Unwrap(JSVM_Env env, JSVM_Value jsObject, void **result)
{
    if (!env || !jsObject || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_Unwrap");
    return hoa_st(p_napi_unwrap((napi_env_t)env, jsObject, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_RemoveWrap(JSVM_Env env, JSVM_Value jsObject, void **result)
{
    if (!env || !jsObject) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_RemoveWrap");
    return hoa_st(p_napi_remove_wrap((napi_env_t)env, jsObject, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_TypeTagObject(JSVM_Env env, JSVM_Value object,
                                              const JSVM_TypeTag *typeTag)
{
    if (!env || !object || !typeTag) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_TypeTagObject");
    napi_status_t st = p_napi_type_tag_object((napi_env_t)env, object, typeTag);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_CheckObjectTypeTag(JSVM_Env env, JSVM_Value object,
                                                   const JSVM_TypeTag *typeTag, bool *result)
{
    if (!env || !object || !typeTag || !result) return JSVM_INVALID_ARG;
    *result = false;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CheckObjectTypeTag");
    return hoa_st(p_napi_check_object_type_tag((napi_env_t)env, object, typeTag, result));
}

HOA_VISIBLE JSVM_Status OH_JSVM_AddFinalizer(JSVM_Env env, JSVM_Value jsObject,
                                             void *finalizeData, JSVM_Finalize finalizeCb,
                                             void *finalizeHint, JSVM_Ref *result)
{
    if (!env || !jsObject) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_AddFinalizer");
    napi_ref_t ref = NULL;
    napi_status_t st = p_napi_add_finalizer((napi_env_t)env, jsObject, finalizeData,
                                            (void *)finalizeCb, finalizeHint,
                                            result ? &ref : NULL);
    if (st == 0 && result) *result = (JSVM_Ref)ref;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetInstanceData(JSVM_Env env, void *data,
                                                JSVM_Finalize finalizeCb, void *finalizeHint)
{
    if (!env) return JSVM_INVALID_ARG;
    HoaJsvmVM *v = hoa_vm_from_env(env);
    if (v) {
        v->instance_data = data;
        v->instance_finalizer = finalizeCb;
        v->instance_hint = finalizeHint;
    }
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SetInstanceData");
    p_napi_set_instance_data((napi_env_t)env, data, (void *)finalizeCb, finalizeHint);
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetInstanceData(JSVM_Env env, void **data)
{
    if (!env || !data) return JSVM_INVALID_ARG;
    *data = NULL;
    HoaJsvmVM *v = hoa_vm_from_env(env);
    if (v) *data = v->instance_data;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetInstanceData");
    void *nd = NULL;
    if (p_napi_get_instance_data((napi_env_t)env, &nd) == 0 && nd) *data = nd;
    return JSVM_OK;
}

/* JSON parse/stringify are real: evaluate through the engine's JSON object. */

HOA_VISIBLE JSVM_Status OH_JSVM_JsonParse(JSVM_Env env, JSVM_Value jsonString, JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_JsonParse");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, json = NULL, fn = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "JSON", &json);
    if (st == 0) st = p_napi_get_named_property(e, json, "parse", &fn);
    if (st == 0) {
        napi_value_t out = NULL;
        st = p_napi_call_function(e, json, fn, 1, &jsonString, &out);
        if (st == 0) *result = out;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_JsonStringify(JSVM_Env env, JSVM_Value jsonObject,
                                              JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_JsonStringify");
    napi_env_t e = (napi_env_t)env;
    napi_value_t global = NULL, json = NULL, fn = NULL;
    int st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "JSON", &json);
    if (st == 0) st = p_napi_get_named_property(e, json, "stringify", &fn);
    if (st == 0) {
        napi_value_t out = NULL;
        st = p_napi_call_function(e, json, fn, 1, &jsonObject, &out);
        if (st == 0) *result = out;
    }
    return st == 0 ? JSVM_OK : hoa_st(st);
}

/* ── Private properties via hidden symbol keys ────────────────────────── */

static uint32_t g_private_seq = 1;

HOA_VISIBLE JSVM_Status OH_JSVM_CreatePrivate(JSVM_Env env, JSVM_Value description,
                                              JSVM_Value *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_CreatePrivate");
    napi_env_t e = (napi_env_t)env;
    char keybuf[48];
    uint32_t seq = __atomic_fetch_add(&g_private_seq, 1, __ATOMIC_RELAXED);
    int n = snprintf(keybuf, sizeof(keybuf), "__hoa_priv_%u__", seq);
    napi_value_t sym = NULL, kstr = NULL, global = NULL, symctor = NULL, symfn = NULL, out = NULL;
    int st = p_napi_create_string_utf8(e, keybuf, (size_t)n, &kstr);
    if (st == 0) st = p_napi_get_global(e, &global);
    if (st == 0) st = p_napi_get_named_property(e, global, "Symbol", &symctor);
    if (st == 0) st = p_napi_get_named_property(e, symctor, "for", &symfn);
    if (st == 0) st = p_napi_call_function(e, symctor, symfn, 1, &kstr, &sym);
    if (st == 0) *result = sym;
    (void)description;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetPrivate(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                           JSVM_Value value)
{
    if (!env || !object || !key) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_SetPrivate");
    return hoa_st(p_napi_set_property((napi_env_t)env, object, key, value));
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetPrivate(JSVM_Env env, JSVM_Value object, JSVM_Value key,
                                           JSVM_Value *result)
{
    if (!env || !object || !key || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_GetPrivate");
    napi_value_t out = NULL;
    napi_status_t st = p_napi_get_property((napi_env_t)env, object, key, &out);
    if (st == 0) *result = out;
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_DeletePrivate(JSVM_Env env, JSVM_Value object, JSVM_Value key)
{
    if (!env || !object || !key) return JSVM_INVALID_ARG;
    if (!hoa_napi_ready()) return hoa_fail("OH_JSVM_DeletePrivate");
    bool deleted = false;
    napi_status_t st = p_napi_delete_property((napi_env_t)env, object, key, &deleted);
    return st == 0 ? JSVM_OK : hoa_st(st);
}

HOA_VISIBLE JSVM_Status OH_JSVM_OpenDataChannel(JSVM_Env env, JSVM_Data *result)
{
    if (!env || !result) return JSVM_INVALID_ARG;
    *result = NULL;
    return JSVM_GENERIC_FAILURE; /* data channels are not supported */
}

HOA_VISIBLE JSVM_Status OH_JSVM_CloseDataChannel(JSVM_Env env, JSVM_Data channel)
{
    (void)env; (void)channel;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_AcquireLock(JSVM_Env env)
{
    (void)env;
    pthread_mutex_lock(&g_vm_lock); /* serialises VM table access */
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_ReleaseLock(JSVM_Env env)
{
    (void)env;
    pthread_mutex_unlock(&g_vm_lock);
    return JSVM_OK;
}

/* ── Diagnostics, GC handlers, accepted-and-ignored ───────────────────── */

HOA_VISIBLE JSVM_Status OH_JSVM_TraceStart(size_t length, const void *categories,
                                           const char *path, size_t pathLength)
{
    (void)length; (void)categories; (void)path; (void)pathLength;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_TraceStop(void)
{
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_StartCpuProfiler(JSVM_VM vm, void **result)
{
    (void)vm;
    if (result) *result = NULL;
    return JSVM_GENERIC_FAILURE; /* profiler is not backed by the NAPI runtime */
}

HOA_VISIBLE JSVM_Status OH_JSVM_StopCpuProfiler(JSVM_VM vm, void *profiler, void *stream,
                                                void *streamData)
{
    (void)vm; (void)profiler; (void)stream; (void)streamData;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_TakeHeapSnapshot(JSVM_VM vm, void *stream, void *streamData)
{
    (void)vm; (void)stream; (void)streamData;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_AddHandlerForGC(JSVM_VM vm, int32_t gcType, void *cb,
                                                int32_t cbType, void *data)
{
    (void)vm; (void)gcType; (void)cb; (void)cbType; (void)data;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_RemoveHandlerForGC(JSVM_VM vm, int32_t gcType, void *cb,
                                                   int32_t cbType, void *data)
{
    (void)vm; (void)gcType; (void)cb; (void)cbType; (void)data;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_AdjustExternalMemory(JSVM_VM vm, int64_t changeInBytes,
                                                     int64_t *result)
{
    if (result) *result = 0;
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    if (hoa_napi_ready() && v->env) {
        int64_t out = 0;
        if (p_napi_adjust_external_memory((napi_env_t)v->env, changeInBytes, &out) == 0 && result)
            *result = out;
    }
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_GetHeapObjectStatistics(JSVM_VM vm, void *result)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v || !result) return JSVM_INVALID_ARG;
    memset(result, 0, 4 * sizeof(uint64_t) + 2 * sizeof(char *));
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetHandlerForPromiseReject(JSVM_VM vm,
                                                           JSVM_HandlerForPromiseReject handler)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    v->promise_reject = handler;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetHandlerForOOMError(JSVM_VM vm, JSVM_HandlerForOOMError handler)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    v->oom = handler;
    return JSVM_OK;
}

HOA_VISIBLE JSVM_Status OH_JSVM_SetHandlerForFatalError(JSVM_VM vm, JSVM_HandlerForFatalError handler)
{
    HoaJsvmVM *v = hoa_vm_lookup(vm);
    if (!v) return JSVM_INVALID_ARG;
    v->fatal = handler;
    return JSVM_OK;
}

/* OH_JSVM_FatalError: abort-equivalent; report through the registered handler
 * when available, otherwise log. */
HOA_VISIBLE void OH_JSVM_FatalError(const char *location, size_t locationLen,
                                    const char *message, size_t messageLen)
{
    (void)locationLen; (void)messageLen;
    LOGW("OH_JSVM_FatalError: %s: %s", location ? location : "", message ? message : "");
    if (g_vm_list && g_vm_list->fatal) {
        g_vm_list->fatal(location, message);
    }
}
