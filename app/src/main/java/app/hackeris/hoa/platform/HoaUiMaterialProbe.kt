package app.hackeris.hoa.platform

import android.app.ActivityManager
import android.content.Context
import android.os.Build
import org.json.JSONArray
import org.json.JSONObject

/**
 * Hardware/OS capability probe for @ohos:arkui.uiMaterial.
 */
object HoaUiMaterialProbe {

    @Volatile
    private var appContext: Context? = null

    fun init(context: Context) {
        appContext = context.applicationContext ?: context
    }

    fun handle(method: String, args: JSONArray): Any {
        @Suppress("UNUSED_VARIABLE")
        val unused = args
        return when (method) {
            "probe" -> probeCapabilities()
            else -> throw HoaPlatformException(401, "Unsupported uiMaterial method: $method")
        }
    }

    fun probeCapabilities(): JSONObject {
        val ctx = appContext
        var lowRam = false
        var totalMemBytes = 0L
        if (ctx != null) {
            val am = ctx.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager
            if (am != null) {
                lowRam = am.isLowRamDevice
                val mi = ActivityManager.MemoryInfo()
                am.getMemoryInfo(mi)
                totalMemBytes = mi.totalMem
            }
        }

        val sdkInt = Build.VERSION.SDK_INT
        val hasRenderEffect = sdkInt >= Build.VERSION_CODES.S
        val immersiveSupported = !lowRam && (hasRenderEffect || totalMemBytes >= 3L * 1024 * 1024 * 1024)
        // MaterialLevel: EXQUISITE = 0, GENTLE = 1, SMOOTH = 2
        val level = when {
            lowRam -> 2
            hasRenderEffect && totalMemBytes >= 6L * 1024 * 1024 * 1024 -> 0
            totalMemBytes >= 3L * 1024 * 1024 * 1024 -> 1
            else -> 2
        }
        // MaterialType: NONE = 0, SEMI_TRANSPARENT = 1, IMMERSIVE = 2
        val type = if (immersiveSupported) 2 else 1
        // MaterialState: DEFAULT = 0, ENABLE = 1, DISABLE = 2
        val state = if (immersiveSupported) 1 else 0

        return JSONObject().apply {
            put("immersiveSupported", immersiveSupported)
            put("level", level)
            put("state", state)
            put("type", type)
        }
    }
}
