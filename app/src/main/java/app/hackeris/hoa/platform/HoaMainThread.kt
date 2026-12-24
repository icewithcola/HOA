package app.hackeris.hoa.platform

import android.os.Handler
import android.os.Looper

/**
 * Native bridge for OHOS FFRT "main queue" semantics.
 *
 * libffrt.z.so's `ffrt_get_main_queue()` must deliver tasks to the Android
 * main thread (which is also the ArkUI/JS thread).  FFI callbacks such as
 * `napi_resolve_deferred` are only legal on that thread, so executing them on
 * a worker pool thread aborts the runtime with
 * "ecma_vm cannot run in multi-thread!".
 */
object HoaMainThread {
    private val handler = Handler(Looper.getMainLooper())

    @JvmStatic
    fun post(runnable: Runnable) {
        handler.post(runnable)
    }

    /** Executes one native FFRT task on the main thread. */
    @JvmStatic
    external fun nativeRun(ptr: Long)

    class NativeRunnable(private val ptr: Long) : Runnable {
        override fun run() {
            nativeRun(ptr)
        }
    }
}
