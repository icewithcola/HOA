package app.hackeris.hoa.debug

/**
 * JNI bridge into libhoa_debug.so (app/src/main/cpp/hoa_debug_bridge.cpp).
 *
 * `nativeDumpTree` walks the live ArkUI FrameNode tree exposed by
 * `GetArkUIAnyFullNodeAPI` (ArkUIFrameNodeModifier) and returns a JSON document:
 *
 *   {"ok":true,"apiVersion":143,"instanceId":0,"nodeCount":42,"root":{
 *      "type":"Column","uid":12,"rect":[0,0,1080,2400],"visible":true,
 *      "children":[...]}}
 *
 * Must be called on the HAP Activity main thread (the ArkUI UI thread).
 */
object HoaDebugBridge {
    @JvmStatic
    external fun nativeDumpTree(
        instanceId: Int,
        maxDepth: Int,
        includeInvisible: Boolean,
        includeAttrs: Boolean,
        fast: Boolean
    ): String?

    @JvmStatic
    external fun nativeIsAvailable(): Boolean

    @JvmStatic
    external fun nativeApiVersion(): Int
}
