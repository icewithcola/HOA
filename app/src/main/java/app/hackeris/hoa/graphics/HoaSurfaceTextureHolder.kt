package app.hackeris.hoa.graphics

import android.graphics.SurfaceTexture
import android.os.Handler
import android.os.HandlerThread
import android.os.Looper
import android.util.Log
import android.view.Surface
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Holds an Android [SurfaceTexture] and [Surface] for a native `OH_NativeImage` instance
 * and forwards `onFrameAvailable` callbacks back into `libnative_image.so`.
 *
 * Optimizations:
 * - Constructs a detached [SurfaceTexture] when `texName == 0` (e.g. `OH_ConsumerSurface_Create`)
 *   so subsequent `OH_NativeImage_AttachContext` succeeds cleanly without GL context errors.
 * - Registers [SurfaceTexture.OnFrameAvailableListener] lazily only when a native listener is
 *   installed, eliminating idle per-frame Handler messages and JNI roundtrips.
 * - Uses a single shared background [HandlerThread] for frame callbacks to avoid UI-thread
 *   contention and per-instance [Handler] allocations.
 */
class HoaSurfaceTextureHolder @JvmOverloads constructor(
    texName: Int,
    @Volatile private var nativePtr: Long,
    private val surfaceId: Long,
    singleBufferMode: Boolean = false
) : SurfaceTexture.OnFrameAvailableListener {

    val surfaceTexture: SurfaceTexture = if (texName != 0) {
        SurfaceTexture(texName, singleBufferMode)
    } else {
        SurfaceTexture(singleBufferMode)
    }

    val surface: Surface = Surface(surfaceTexture)

    private val released = AtomicBoolean(false)
    @Volatile
    private var listenerEnabled: Boolean = false

    init {
        if (surfaceId != 0L) {
            surfaceMap[surfaceId] = surface
        }
    }

    override fun onFrameAvailable(st: SurfaceTexture?) {
        if (!listenerEnabled || released.get()) {
            return
        }
        val ptr = nativePtr
        if (ptr != 0L) {
            nativeOnFrameAvailable(ptr)
        }
    }

    fun setFrameAvailableListenerEnabled(enabled: Boolean) {
        if (released.get() || listenerEnabled == enabled) {
            return
        }
        listenerEnabled = enabled
        try {
            if (enabled) {
                surfaceTexture.setOnFrameAvailableListener(this, getCallbackHandler())
            } else {
                surfaceTexture.setOnFrameAvailableListener(null)
            }
        } catch (e: Exception) {
            Log.w(TAG, "Failed to update OnFrameAvailableListener (enabled=$enabled)", e)
        }
    }

    fun setDefaultBufferSize(width: Int, height: Int) {
        if (!released.get() && width > 0 && height > 0) {
            surfaceTexture.setDefaultBufferSize(width, height)
        }
    }

    fun release() {
        if (!released.compareAndSet(false, true)) {
            return
        }
        listenerEnabled = false
        nativePtr = 0L
        if (surfaceId != 0L) {
            surfaceMap.remove(surfaceId)
        }
        try {
            surfaceTexture.setOnFrameAvailableListener(null)
        } catch (e: Exception) {
            Log.w(TAG, "Failed to clear OnFrameAvailableListener", e)
        }
        try {
            surface.release()
        } catch (e: Exception) {
            Log.w(TAG, "Failed to release Surface", e)
        }
        try {
            surfaceTexture.release()
        } catch (e: Exception) {
            Log.w(TAG, "Failed to release SurfaceTexture", e)
        }
    }

    companion object {
        private const val TAG = "HOA.NativeImage"
        private val surfaceMap = ConcurrentHashMap<Long, Surface>()

        @Volatile
        private var sharedCallbackHandler: Handler? = null

        private fun getCallbackHandler(): Handler {
            sharedCallbackHandler?.let { return it }
            synchronized(this) {
                sharedCallbackHandler?.let { return it }
                val handler = try {
                    val thread = HandlerThread("HOA-NativeImage")
                    thread.isDaemon = true
                    thread.start()
                    Handler(thread.looper)
                } catch (_: Throwable) {
                    Handler(Looper.getMainLooper())
                }
                sharedCallbackHandler = handler
                return handler
            }
        }

        @JvmStatic
        fun getSurface(surfaceId: Long): Surface? = surfaceMap[surfaceId]

        @JvmStatic
        external fun nativeOnFrameAvailable(nativePtr: Long)
    }
}
