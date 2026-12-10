package app.hackeris.hoa.graphics

import android.graphics.SurfaceTexture
import android.os.Handler
import android.os.Looper
import android.util.Log
import android.view.Surface
import java.util.concurrent.ConcurrentHashMap

/**
 * Holds an Android [SurfaceTexture] and [Surface] for a native `OH_NativeImage` instance
 * and forwards `onFrameAvailable` callbacks back into `libnative_image.so`.
 */
class HoaSurfaceTextureHolder(
    texName: Int,
    @Volatile private var nativePtr: Long,
    private val surfaceId: Long
) : SurfaceTexture.OnFrameAvailableListener {

    val surfaceTexture: SurfaceTexture = SurfaceTexture(texName)
    val surface: Surface = Surface(surfaceTexture)

    init {
        if (surfaceId != 0L) {
            surfaceMap[surfaceId] = surface
        }
        surfaceTexture.setOnFrameAvailableListener(this, Handler(Looper.getMainLooper()))
    }

    override fun onFrameAvailable(st: SurfaceTexture?) {
        val ptr = nativePtr
        if (ptr != 0L) {
            nativeOnFrameAvailable(ptr)
        }
    }

    fun setDefaultBufferSize(width: Int, height: Int) {
        if (width > 0 && height > 0) {
            surfaceTexture.setDefaultBufferSize(width, height)
        }
    }

    fun release() {
        nativePtr = 0L
        if (surfaceId != 0L) {
            surfaceMap.remove(surfaceId)
        }
        try {
            surface.release()
        } catch (e: Exception) {
            Log.w(TAG, "Failed to release Surface", e)
        }
        try {
            surfaceTexture.setOnFrameAvailableListener(null)
        } catch (e: Exception) {
            Log.w(TAG, "Failed to clear OnFrameAvailableListener", e)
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

        @JvmStatic
        fun getSurface(surfaceId: Long): Surface? = surfaceMap[surfaceId]

        @JvmStatic
        external fun nativeOnFrameAvailable(nativePtr: Long)
    }
}
