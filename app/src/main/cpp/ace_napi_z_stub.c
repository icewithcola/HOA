/*
 * libace_napi.z.so stub for HOA.
 *
 * OHOS HAP native .so files link against libace_napi.z.so via DT_NEEDED.
 * This stub re-exports NAPI symbols from libarkui_android.so, which already
 * contains the full NAPI implementation (napi_module_register, etc.).
 *
 * napi_call_threadsafe_function_with_priority is defined here so HAP
 * callers bind to this copy instead of the ArkUI-X implementation, whose
 * EventHandler path is compiled out on Android and always returns
 * napi_generic_failure. The working libuv path is
 * napi_call_threadsafe_function(..., napi_tsfn_nonblocking).
 */

typedef int hoa_napi_status;

enum {
    HOA_NAPI_OK = 0,
    HOA_NAPI_INVALID_ARG = 1
};

enum {
    HOA_NAPI_TSFN_NONBLOCKING = 0
};

extern hoa_napi_status napi_call_threadsafe_function(void *func, void *data, int mode);

hoa_napi_status napi_call_threadsafe_function_with_priority(void *func,
                                                            void *data,
                                                            int priority,
                                                            int is_tail)
{
    (void)is_tail;
    if (func == 0 || priority < 0 || priority > 3) {
        return HOA_NAPI_INVALID_ARG;
    }
    return napi_call_threadsafe_function(func, data, HOA_NAPI_TSFN_NONBLOCKING);
}
