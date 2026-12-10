package app.hackeris.hoa.display

import android.content.Context
import android.view.Surface
import android.view.WindowManager

object HoaDisplayBridge {
    fun init(context: Context) {
        try {
            val dm = context.resources.displayMetrics
            var refreshRate = 60
            var rotation = 0
            try {
                val wm = context.getSystemService(Context.WINDOW_SERVICE) as? WindowManager
                @Suppress("DEPRECATION")
                val display = wm?.defaultDisplay
                if (display != null) {
                    refreshRate = display.refreshRate.toInt().coerceAtLeast(1)
                    rotation = when (display.rotation) {
                        Surface.ROTATION_90 -> 1
                        Surface.ROTATION_180 -> 2
                        Surface.ROTATION_270 -> 3
                        else -> 0
                    }
                }
            } catch (_: Throwable) {
            }
            nativeUpdateDisplayMetrics(
                dm.widthPixels,
                dm.heightPixels,
                dm.densityDpi,
                dm.density,
                dm.scaledDensity,
                dm.xdpi,
                dm.ydpi,
                refreshRate,
                rotation
            )
        } catch (_: UnsatisfiedLinkError) {
        } catch (_: Throwable) {
        }
    }

    @JvmStatic
    private external fun nativeUpdateDisplayMetrics(
        width: Int,
        height: Int,
        densityDpi: Int,
        density: Float,
        scaledDensity: Float,
        xdpi: Float,
        ydpi: Float,
        refreshRate: Int,
        rotation: Int
    )
}
