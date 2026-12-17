package app.hackeris.hoa.platform

import android.content.Context
import android.content.Intent
import android.os.Build
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.atomic.AtomicInteger

/**
 * Manages @ohos:resourceschedule.backgroundTaskManager continuous tasks via HoaBackgroundTaskService.
 */
object HoaBackgroundTaskManager {
    private const val TAG = "HOA.BgTaskMgr"
    private val lock = Any()
    private val taskSeq = AtomicInteger(1)

    @Volatile
    private var appContext: Context? = null

    private var activeTaskId: Int = 0
    private var activeModes: IntArray = IntArray(0)
    private var activeBundle: String = ""
    private var activeAbility: String = ""

    fun init(context: Context) {
        appContext = context.applicationContext ?: context
    }

    fun handle(method: String, args: JSONArray): Any? {
        return when (method) {
            "startBackgroundRunning" -> {
                val modesArr = args.optJSONArray(0) ?: JSONArray()
                val modes = IntArray(modesArr.length()) { modesArr.optInt(it, 2) }
                val bundle = args.optString(1, "")
                val ability = args.optString(2, "")
                startBackgroundRunning(modes, bundle, ability)
            }
            "stopBackgroundRunning" -> {
                stopBackgroundRunning()
                null
            }
            "getAllContinuousTasks" -> getAllContinuousTasks()
            else -> throw HoaPlatformException(401, "Unsupported backgroundTaskManager method: $method")
        }
    }

    private fun startBackgroundRunning(modes: IntArray, bundle: String, ability: String): JSONObject {
        val ctx = appContext ?: throw HoaPlatformException(-1, "Context unavailable")
        val taskId: Int
        synchronized(lock) {
            taskId = if (activeTaskId > 0) activeTaskId else taskSeq.getAndIncrement()
            activeTaskId = taskId
            activeModes = if (modes.isNotEmpty()) modes else intArrayOf(2)
            activeBundle = bundle
            activeAbility = ability
        }

        val intent = Intent(ctx, HoaBackgroundTaskService::class.java).apply {
            putExtra(HoaBackgroundTaskService.EXTRA_BUNDLE_NAME, bundle)
            putExtra(HoaBackgroundTaskService.EXTRA_MODES, activeModes)
        }
        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                ctx.startForegroundService(intent)
            } else {
                ctx.startService(intent)
            }
        } catch (e: Throwable) {
            Log.e(TAG, "startForegroundService failed", e)
            synchronized(lock) { activeTaskId = 0 }
            throw HoaPlatformException(9800001, e.message ?: "startForegroundService failed")
        }

        return JSONObject().apply {
            put("continuousTaskId", taskId)
            put("notificationId", 4100)
        }
    }

    private fun stopBackgroundRunning() {
        val ctx = appContext ?: return
        synchronized(lock) {
            activeTaskId = 0
            activeModes = IntArray(0)
        }
        try {
            ctx.stopService(Intent(ctx, HoaBackgroundTaskService::class.java))
        } catch (e: Throwable) {
            Log.w(TAG, "stopService failed: ${e.message}")
        }
    }

    private fun getAllContinuousTasks(): JSONArray {
        val arr = JSONArray()
        synchronized(lock) {
            if (activeTaskId > 0) {
                val modesArr = JSONArray()
                activeModes.forEach { modesArr.put(it) }
                arr.put(JSONObject().apply {
                    put("abilityName", activeAbility)
                    put("bundleName", activeBundle)
                    put("backgroundModes", modesArr)
                    put("continuousTaskId", activeTaskId)
                })
            }
        }
        return arr
    }

    internal fun onServiceStoppedByUser() {
        val id: Int
        synchronized(lock) {
            id = activeTaskId
            activeTaskId = 0
            activeModes = IntArray(0)
        }
        if (id > 0) {
            val payload = JSONObject().apply {
                put("id", id)
                put("reason", 1) // USER_CANCEL
                put("detailedReason", "Stopped by user notification action")
            }
            HoaPlatformBridge.emit("resourceschedule.backgroundTaskManager", "continuousTaskCancel", payload)
        }
    }
}
