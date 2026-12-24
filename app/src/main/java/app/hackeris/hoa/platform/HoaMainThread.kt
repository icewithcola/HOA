package app.hackeris.hoa.platform

import android.os.Handler
import android.os.Looper

/**
 * Native bridge for OHOS FFRT "main queue" semantics.
 *
 * libffrt.z.so's `ffrt_get_main_queue()` must deliver tasks to the Android
 * main thread (which is also the ArkUI/JS thread). FFI callbacks such as
 * `napi_resolve_deferred` are only legal there, so running them on a worker
 * pool thread aborts the runtime with
 * "ecma_vm cannot run in multi-thread!".
 */
object HoaMainThread {
    private val handler = Handler(Looper.getMainLooper())

    @JvmStatic
    fun post(runnable: Runnable) {
        handler.post(runnable)
    }

    /** Binds this class to the native side using the app class loader. */
    @JvmStatic
    fun install() {
        nativeBind(HoaMainThread::class.java, NativeRunnable::class.java)
    }

    @JvmStatic
    private external fun nativeBind(mainClazz: Class<*>, runnableClass: Class<*>)

    @JvmStatic
    external fun nativeRun(ptr: Long)

    class NativeRunnable(private val ptr: Long) : Runnable {
        override fun run() {
            HoaMainThread.nativeRun(ptr)
        }
    }
}
