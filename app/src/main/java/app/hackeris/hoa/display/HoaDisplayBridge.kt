package app.hackeris.hoa.display

import android.content.Context
import android.hardware.display.DisplayManager
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.view.Display
import android.view.Surface
import android.view.WindowManager
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.roundToInt

/**
 * Bridges Android display properties (resolution, density, refresh rate, rotation,
 * cutout insets, HDR and wide-color capabilities) to `libnative_display_manager.so`.
 *
 * Optimizations:
 * - Caches an immutable [DisplaySnapshot] updated lazily via a single
 *   [DisplayManager.DisplayListener] on a background [HandlerThread], avoiding
 *   repeated main-thread or Binder queries from GLES / VSync / display-sync paths.
 * - Uses [Display.Mode.getRefreshRate] with nearest-integer rounding (`roundToInt`)
 *   instead of truncation (`toInt`), fixing 59.94 Hz -> 59 / 119.88 Hz -> 119 errors.
 * - Uses API 30+ [WindowManager.getMaximumWindowMetrics] and [DisplayManager.getDisplay]
 *   (no deprecated `defaultDisplay` calls) and deduplicates JNI pushes when unchanged.
 */
object HoaDisplayBridge {

    data class CutoutInsets(
        val left: Int = 0,
        val top: Int = 0,
        val right: Int = 0,
        val bottom: Int = 0
    )

    data class DisplaySnapshot(
        val width: Int = 1080,
        val height: Int = 2400,
        val physicalWidth: Int = 1080,
        val physicalHeight: Int = 2400,
        val densityDpi: Int = 480,
        val density: Float = 3.0f,
        val scaledDensity: Float = 3.0f,
        val xdpi: Float = 480.0f,
        val ydpi: Float = 480.0f,
        val refreshRateHz: Float = 60.0f,
        val refreshRate: Int = 60,
        val rotation: Int = 0,
        val isHdr: Boolean = false,
        val hdrTypes: IntArray = IntArray(0),
        val isWideColorGamut: Boolean = false,
        val cutout: CutoutInsets = CutoutInsets(),
        val supportedRefreshRates: FloatArray = floatArrayOf(60.0f)
    ) {
        internal fun nativeEquals(other: DisplaySnapshot?): Boolean {
            if (other == null) return false
            return width == other.width &&
                height == other.height &&
                densityDpi == other.densityDpi &&
                density == other.density &&
                scaledDensity == other.scaledDensity &&
                xdpi == other.xdpi &&
                ydpi == other.ydpi &&
                refreshRate == other.refreshRate &&
                rotation == other.rotation
        }
    }

    @Volatile
    private var cachedSnapshot: DisplaySnapshot = DisplaySnapshot()

    @Volatile
    private var lastPushedSnapshot: DisplaySnapshot? = null

    private val pushLock = Any()

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var displayManager: DisplayManager? = null

    @Volatile
    private var listenerThread: HandlerThread? = null

    private val listenerRegistered = AtomicBoolean(false)

    private val displayListener = object : DisplayManager.DisplayListener {
        override fun onDisplayAdded(displayId: Int) {
            if (displayId == Display.DEFAULT_DISPLAY) {
                refresh()
            }
        }

        override fun onDisplayRemoved(displayId: Int) = Unit

        override fun onDisplayChanged(displayId: Int) {
            if (displayId == Display.DEFAULT_DISPLAY) {
                refresh()
            }
        }
    }

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        val dm = ctx.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager
        displayManager = dm

        if (dm != null && listenerRegistered.compareAndSet(false, true)) {
            try {
                val thread = HandlerThread("HOA-DisplayListener").apply {
                    isDaemon = true
                    start()
                }
                listenerThread = thread
                dm.registerDisplayListener(displayListener, Handler(thread.looper))
            } catch (_: Throwable) {
                listenerRegistered.set(false)
            }
        }

        refresh(ctx)
    }

    fun refresh(context: Context? = appContext) {
        val ctx = context ?: return
        try {
            val snapshot = querySnapshot(ctx)
            cachedSnapshot = snapshot
            pushToNativeIfChanged(snapshot)
        } catch (_: UnsatisfiedLinkError) {
        } catch (_: Throwable) {
        }
    }

    fun shutdown() {
        if (listenerRegistered.compareAndSet(true, false)) {
            try {
                displayManager?.unregisterDisplayListener(displayListener)
            } catch (_: Throwable) {
            }
            try {
                listenerThread?.quitSafely()
            } catch (_: Throwable) {
            }
            listenerThread = null
        }
    }

    /** Zero-binder, lock-free cached display snapshot for GLES / VSync / display sync. */
    @JvmStatic
    fun getCachedMetrics(): DisplaySnapshot = cachedSnapshot

    @JvmStatic
    fun getRefreshRateHz(): Float = cachedSnapshot.refreshRateHz

    @JvmStatic
    fun getRefreshRate(): Int = cachedSnapshot.refreshRate

    @JvmStatic
    fun getRotation(): Int = cachedSnapshot.rotation

    @JvmStatic
    fun isHdrSupported(): Boolean = cachedSnapshot.isHdr

    @JvmStatic
    fun isWideColorGamut(): Boolean = cachedSnapshot.isWideColorGamut

    @JvmStatic
    fun getCutoutInsets(): CutoutInsets = cachedSnapshot.cutout

    private fun querySnapshot(context: Context): DisplaySnapshot {
        val resMetrics = context.resources.displayMetrics
        var width = resMetrics.widthPixels.coerceAtLeast(1)
        var height = resMetrics.heightPixels.coerceAtLeast(1)
        var physicalWidth = width
        var physicalHeight = height
        val densityDpi = resMetrics.densityDpi.coerceAtLeast(1)
        val density = if (resMetrics.density > 0f) resMetrics.density else 1.0f
        @Suppress("DEPRECATION")
        val scaledDensity = if (resMetrics.scaledDensity > 0f) resMetrics.scaledDensity else density
        val xdpi = if (resMetrics.xdpi > 0f) resMetrics.xdpi else densityDpi.toFloat()
        val ydpi = if (resMetrics.ydpi > 0f) resMetrics.ydpi else densityDpi.toFloat()

        var refreshRateHz = 0.0f
        var rotation = 0
        var isHdr = false
        var hdrTypes = IntArray(0)
        var isWideColor = false
        var cutout = CutoutInsets()
        var supportedRates = floatArrayOf(60.0f)

        val dm = displayManager ?: (context.getSystemService(Context.DISPLAY_SERVICE) as? DisplayManager)
        val display = try {
            dm?.getDisplay(Display.DEFAULT_DISPLAY)
        } catch (_: Throwable) {
            null
        }

        if (display != null) {
            rotation = when (display.rotation) {
                Surface.ROTATION_90 -> 1
                Surface.ROTATION_180 -> 2
                Surface.ROTATION_270 -> 3
                else -> 0
            }

            try {
                val mode = display.mode
                if (mode != null) {
                    if (mode.physicalWidth > 0 && mode.physicalHeight > 0) {
                        physicalWidth = mode.physicalWidth
                        physicalHeight = mode.physicalHeight
                    }
                    if (mode.refreshRate.isFinite() && mode.refreshRate > 0f) {
                        refreshRateHz = mode.refreshRate
                    }
                }
            } catch (_: Throwable) {
            }

            if (!refreshRateHz.isFinite() || refreshRateHz <= 0f) {
                val fallbackRate = display.refreshRate
                if (fallbackRate.isFinite() && fallbackRate > 0f) {
                    refreshRateHz = fallbackRate
                }
            }
        }
        if (!refreshRateHz.isFinite() || refreshRateHz <= 0f) {
            refreshRateHz = 60.0f
        }
        if (display != null) {

            try {
                val modes = display.supportedModes
                if (modes != null && modes.isNotEmpty()) {
                    val unique = modes
                        .map { it.refreshRate }
                        .filter { it.isFinite() && it > 0f }
                        .distinctBy { it.roundToInt() }
                        .sorted()
                    if (unique.isNotEmpty()) {
                        supportedRates = unique.toFloatArray()
                    }
                }
            } catch (_: Throwable) {
            }

            try {
                isHdr = display.isHdr
                val caps = display.hdrCapabilities
                if (caps != null) {
                    @Suppress("DEPRECATION")
                    hdrTypes = caps.supportedHdrTypes ?: IntArray(0)
                }
            } catch (_: Throwable) {
            }

            try {
                isWideColor = display.isWideColorGamut
            } catch (_: Throwable) {
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                try {
                    val dc = display.cutout
                    if (dc != null) {
                        cutout = CutoutInsets(
                            left = dc.safeInsetLeft,
                            top = dc.safeInsetTop,
                            right = dc.safeInsetRight,
                            bottom = dc.safeInsetBottom
                        )
                    }
                } catch (_: Throwable) {
                }
            }
        }

        // Prefer full display bounds from WindowManager.maximumWindowMetrics (API 30+)
        // so width/height include system bar areas and reflect current orientation.
        var gotBounds = false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                val wm = context.getSystemService(Context.WINDOW_SERVICE) as? WindowManager
                val maxMetrics = wm?.maximumWindowMetrics
                if (maxMetrics != null) {
                    val bounds = maxMetrics.bounds
                    if (bounds.width() > 0 && bounds.height() > 0) {
                        width = bounds.width()
                        height = bounds.height()
                        gotBounds = true
                    }
                    if (cutout == CutoutInsets()) {
                        val dc = maxMetrics.windowInsets.displayCutout
                        if (dc != null) {
                            cutout = CutoutInsets(
                                left = dc.safeInsetLeft,
                                top = dc.safeInsetTop,
                                right = dc.safeInsetRight,
                                bottom = dc.safeInsetBottom
                            )
                        }
                    }
                }
            } catch (_: Throwable) {
            }
        }

        // If maximumWindowMetrics was unavailable (e.g. restricted Application context),
        // derive oriented full display size from physical mode dimensions.
        if (!gotBounds && physicalWidth > 0 && physicalHeight > 0) {
            val rotated90or270 = (rotation == 1 || rotation == 3)
            width = if (rotated90or270) physicalHeight else physicalWidth
            height = if (rotated90or270) physicalWidth else physicalHeight
        }

        val refreshRateRounded = refreshRateHz.roundToInt().coerceAtLeast(1)
        return DisplaySnapshot(
            width = width,
            height = height,
            physicalWidth = physicalWidth,
            physicalHeight = physicalHeight,
            densityDpi = densityDpi,
            density = density,
            scaledDensity = scaledDensity,
            xdpi = xdpi,
            ydpi = ydpi,
            refreshRateHz = refreshRateHz,
            refreshRate = refreshRateRounded,
            rotation = rotation,
            isHdr = isHdr,
            hdrTypes = hdrTypes,
            isWideColorGamut = isWideColor,
            cutout = cutout,
            supportedRefreshRates = supportedRates
        )
    }

    private fun pushToNativeIfChanged(snapshot: DisplaySnapshot) {
        synchronized(pushLock) {
            if (snapshot.nativeEquals(lastPushedSnapshot)) {
                return
            }
            nativeUpdateDisplayMetrics(
                snapshot.width,
                snapshot.height,
                snapshot.densityDpi,
                snapshot.density,
                snapshot.scaledDensity,
                snapshot.xdpi,
                snapshot.ydpi,
                snapshot.refreshRate,
                snapshot.rotation
            )
            lastPushedSnapshot = snapshot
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
