package app.hackeris.hoa.platform

import android.content.Context
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject

class HoaPlatformException(val code: Int, override val message: String) : Exception(message)

/**
 * Central Kotlin <-> C NAPI JSON RPC dispatcher backed by libhoa_platform_bridge.so.
 */
object HoaPlatformBridge {
    private const val TAG = "HOA.PlatformBridge"

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var nativeReady = false

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        HoaAvSessionManager.init(ctx)
        HoaBackgroundTaskManager.init(ctx)
        HoaWorkSchedulerManager.init(ctx)
        HoaFileShareManager.init(ctx)
        HoaAssetStore.init(ctx)
        HoaFaultLogger.init(ctx)
        HoaFormProvider.init(ctx)
        HoaUiMaterialProbe.init(ctx)
        HoaMainThread.install()
        try {
            nativeInit()
            nativeReady = true
        } catch (e: UnsatisfiedLinkError) {
            Log.w(TAG, "libhoa_platform_bridge.so nativeInit unavailable", e)
        }
    }

    fun emit(module: String, event: String, payload: Any?) {
        if (!nativeReady) return
        val jsonText = when (payload) {
            null -> "null"
            is JSONObject, is JSONArray -> payload.toString()
            is String -> JSONObject.quote(payload)
            is Number, is Boolean -> payload.toString()
            else -> JSONObject.quote(payload.toString())
        }
        try {
            nativeEmit(module, event, jsonText.toByteArray(Charsets.UTF_8))
        } catch (e: Throwable) {
            Log.w(TAG, "nativeEmit($module.$event) failed: ${e.message}")
        }
    }

    @JvmStatic
    fun call(module: String, method: String, argsUtf8: ByteArray): ByteArray {
        val envelope = JSONObject()
        try {
            val argsText = String(argsUtf8, Charsets.UTF_8)
            val args = if (argsText.isBlank()) JSONArray() else JSONArray(argsText)
            val result = dispatch(module, method, args)
            envelope.put("ok", true)
            envelope.put("value", result ?: JSONObject.NULL)
        } catch (e: HoaPlatformException) {
            envelope.put("ok", false)
            envelope.put("code", e.code)
            envelope.put("message", e.message)
        } catch (e: Throwable) {
            Log.w(TAG, "Bridge call $module.$method failed", e)
            envelope.put("ok", false)
            envelope.put("code", -1)
            envelope.put("message", e.message ?: e.javaClass.simpleName)
        }
        return envelope.toString().toByteArray(Charsets.UTF_8)
    }

    private fun dispatch(module: String, method: String, args: JSONArray): Any? {
        return when (module) {
            "multimedia.avsession" -> HoaAvSessionManager.handle(method, args)
            "resourceschedule.backgroundTaskManager" -> HoaBackgroundTaskManager.handle(method, args)
            "resourceschedule.workScheduler" -> HoaWorkSchedulerManager.handle(method, args)
            "fileshare" -> HoaFileShareManager.handle(method, args)
            "security.asset" -> HoaAssetStore.handle(method, args)
            "ai.nlp.textProcessing" -> HoaTextProcessor.handle(method, args)
            "faultLogger" -> HoaFaultLogger.handle(method, args)
            "arkui.uiMaterial" -> HoaUiMaterialProbe.handle(method, args)
            "app.form.formProvider" -> HoaFormProvider.handle(method, args)
            else -> throw HoaPlatformException(-1, "Unknown bridge module: $module")
        }
    }

    @JvmStatic
    private external fun nativeInit()

    @JvmStatic
    private external fun nativeEmit(module: String, event: String, payloadUtf8: ByteArray)
}
