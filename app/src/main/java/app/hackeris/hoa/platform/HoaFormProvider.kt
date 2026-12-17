package app.hackeris.hoa.platform

import android.content.Context
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * Persistent form binding state for @ohos:app.form.formProvider.
 */
object HoaFormProvider {
    private const val STORE_FILE = "hoa_forms.json"
    private val lock = Any()

    @Volatile
    private var storeDir: File? = null

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        storeDir = ctx.filesDir
    }

    internal fun initForTest(dir: File) {
        storeDir = dir
    }

    fun handle(method: String, args: JSONArray): Any? {
        return when (method) {
            "updateForm" -> {
                val formId = args.optString(0, "")
                val data = args.optString(1, "{}")
                if (formId.isBlank()) throw HoaPlatformException(401, "formId must not be empty")
                updateForm(formId, data)
                null
            }
            "setFormNextRefreshTime" -> {
                val formId = args.optString(0, "")
                val minutes = args.optInt(1, 30)
                if (formId.isBlank() || minutes < 5) {
                    throw HoaPlatformException(401, "Invalid formId or refreshTime")
                }
                null
            }
            else -> throw HoaPlatformException(401, "Unsupported formProvider method: $method")
        }
    }

    fun updateForm(formId: String, dataJson: String) {
        val dir = storeDir ?: return
        synchronized(lock) {
            if (!dir.exists()) dir.mkdirs()
            val f = File(dir, STORE_FILE)
            val root = if (f.isFile) {
                try { JSONObject(f.readText()) } catch (_: Throwable) { JSONObject() }
            } else {
                JSONObject()
            }
            root.put(formId, JSONObject().apply {
                put("data", dataJson)
                put("updatedAt", System.currentTimeMillis())
            })
            val tmp = File(dir, "$STORE_FILE.tmp")
            tmp.writeText(root.toString())
            tmp.renameTo(f)
        }
    }
}
