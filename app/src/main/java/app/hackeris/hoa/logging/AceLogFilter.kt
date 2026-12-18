package app.hackeris.hoa.logging

/**
 * Filters ArkUI-X Android adapter (`ohos.ace.adapter.ALog`) debug-level chatter
 * that is emitted on hot paths (per-frame display queries, window insets, ...).
 *
 * [ohos.ace.adapter.DisplayInfo] logs a line for every `getWidth/getHeight/
 * getDensityDpi/...` JNI callback; in a rendering loop that is hundreds of
 * lines per second. These lines used to go straight to logcat via
 * `android.util.Log.d` because `ALog.d` only routes to the injected
 * `ILogger` when the Java-side level is `LOG_DEBUG`.
 */
object AceLogFilter {

    /** Adapter tags whose debug output is purely lifecycle/trace noise. */
    private val NOISY_TAGS = setOf(
        "DisplayInfo",
        "DisplayManagerAgent",
        "FoldManager",
        "SubWindowManager",
        "SubWindow",
        "WindowViewCommon",
        "AceSurfaceView",
        "AceTexture",
        "StageApplicationDelegate",
        "StageActivityDelegate",
        "StageFragment",
        "StageFragmentDelegate"
    )

    /**
     * True when a debug log from the ArkUI-X adapter should be dropped entirely
     * (neither logcat nor the LogWriter ring/disk queue).
     */
    fun shouldDropDebug(tag: String, msg: String): Boolean {
        if (tag in NOISY_TAGS) return true
        // Generic "xxx called." trace lines from native/Java shims.
        return msg.endsWith(" called.")
    }
}
