package app.hackeris.hoa.graphics

import android.graphics.SurfaceTexture
import android.os.Handler
import android.os.Looper
import android.util.Log

/**
 * Holds an Android [SurfaceTexture] for a native `OH_NativeImage` instance
 * and forwards `onFrameAvailable` callbacks back into `libnative_image.so`.
 */
class HoaSurfaceTextureHolder(
    texName: Int,
    @Volatile private var nativePtr: Long
) : SurfaceTexture.OnFrameAvailableListener {

    val surfaceTexture: SurfaceTexture = SurfaceTexture(texName)

    init {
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

        @JvmStatic
        external fun nativeOnFrameAvailable(nativePtr: Long)
    }
}
