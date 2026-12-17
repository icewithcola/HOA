/*
 * hoa_platform_bridge.h -- C <-> Kotlin JSON RPC bridge used by HOA NAPI shims.
 *
 * libhoa_platform_bridge.so is loaded with System.loadLibrary() in every HAP
 * process (JNI_OnLoad captures the JavaVM) and HoaPlatformBridge.init() caches
 * the Kotlin dispatcher class.  NAPI shim libraries link against it and call:
 *
 *   char *res = hoa_bridge_call("avsession", "create", "[\"tag\",\"audio\"]");
 *
 * The Kotlin side answers with a JSON envelope:
 *   {"ok":true,"value":<any>}            on success
 *   {"ok":false,"code":<int>,"message":"..."}   on failure
 *
 * Kotlin can push asynchronous events (any thread) with
 * HoaPlatformBridge.emit(module, event, payload) which is delivered to every
 * subscriber registered through hoa_bridge_subscribe() for that module.
 */
#ifndef HOA_PLATFORM_BRIDGE_H
#define HOA_PLATFORM_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define HOA_BRIDGE_API __attribute__((visibility("default")))

/* Returns 1 when the JVM + Kotlin dispatcher are ready. */
HOA_BRIDGE_API int hoa_bridge_ready(void);

/*
 * Synchronously invokes HoaPlatformBridge.call(module, method, argsJson).
 * Returns a malloc()'d NUL-terminated UTF-8 JSON envelope (caller frees with
 * hoa_bridge_free), or NULL when the bridge is unavailable.
 */
HOA_BRIDGE_API char *hoa_bridge_call(const char *module, const char *method, const char *args_json);
HOA_BRIDGE_API void hoa_bridge_free(char *ptr);

typedef void (*hoa_bridge_event_cb)(const char *module, const char *event,
                                    const char *payload_json, void *user);

/* Returns a subscription id (> 0) or 0 on failure. Callbacks may run on any thread. */
HOA_BRIDGE_API int hoa_bridge_subscribe(const char *module, hoa_bridge_event_cb cb, void *user);
HOA_BRIDGE_API void hoa_bridge_unsubscribe(int id);

#ifdef __cplusplus
}
#endif

#endif /* HOA_PLATFORM_BRIDGE_H */
