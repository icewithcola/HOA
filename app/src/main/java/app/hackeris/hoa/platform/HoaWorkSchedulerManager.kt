package app.hackeris.hoa.platform

import android.app.job.JobInfo
import android.app.job.JobScheduler
import android.content.ComponentName
import android.content.Context
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * Persistent work store + Android JobScheduler backend for @ohos:resourceschedule.workScheduler.
 */
object HoaWorkSchedulerManager {
    private const val TAG = "HOA.WorkScheduler"
    private const val STORE_FILE = "hoa_work_scheduler.json"
    private const val MIN_PERIOD_MS = 15L * 60L * 1000L

    private val lock = Any()

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var storeDir: File? = null

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        storeDir = ctx.filesDir
    }

    internal fun initForTest(dir: File) {
        appContext = null
        storeDir = dir
    }

    fun handle(method: String, args: JSONArray): Any? {
        return when (method) {
            "startWork" -> {
                val obj = args.optJSONObject(0)
                    ?: throw HoaPlatformException(401, "WorkInfo object expected")
                startWork(obj)
                null
            }
            "stopWork" -> {
                val obj = args.optJSONObject(0)
                    ?: throw HoaPlatformException(401, "WorkInfo object expected")
                val needCancel = args.optBoolean(1, false)
                stopWork(obj, needCancel)
                null
            }
            "getWorkStatus" -> getWorkStatus(args.optInt(0, -1))
            "obtainAllWorks" -> obtainAllWorks()
            "stopAndClearWorks" -> {
                stopAndClearWorks()
                null
            }
            "isLastWorkTimeOut" -> isLastWorkTimeOut(args.optInt(0, -1))
            else -> throw HoaPlatformException(401, "Unsupported workScheduler method: $method")
        }
    }

    fun startWork(workInfo: JSONObject) {
        val workId = workInfo.optInt("workId", -1)
        if (workId < 0) {
            throw HoaPlatformException(401, "Invalid workId")
        }
        val bundleName = workInfo.optString("bundleName", "")
        val abilityName = workInfo.optString("abilityName", "")
        if (bundleName.isBlank() || abilityName.isBlank()) {
            throw HoaPlatformException(401, "bundleName and abilityName are required")
        }

        val entry = JSONObject(workInfo.toString()).apply {
            put("_active", true)
            put("_updatedAt", System.currentTimeMillis())
            if (!has("_timedOut")) put("_timedOut", false)
        }

        synchronized(lock) {
            val map = loadStoreLocked()
            map[workId] = entry
            saveStoreLocked(map)
        }
        scheduleAndroidJob(entry)
    }

    fun stopWork(workInfo: JSONObject, needCancel: Boolean) {
        val workId = workInfo.optInt("workId", -1)
        if (workId < 0) {
            throw HoaPlatformException(401, "Invalid workId")
        }
        synchronized(lock) {
            val map = loadStoreLocked()
            if (needCancel) {
                map.remove(workId)
            } else {
                map[workId]?.put("_active", false)
            }
            saveStoreLocked(map)
        }
        cancelAndroidJob(workId)
    }

    fun getWorkStatus(workId: Int): JSONObject {
        if (workId < 0) throw HoaPlatformException(401, "Invalid workId")
        synchronized(lock) {
            val map = loadStoreLocked()
            val entry = map[workId]
                ?: throw HoaPlatformException(9700004, "Work not found: $workId")
            return stripInternalFields(entry)
        }
    }

    fun obtainAllWorks(): JSONArray {
        val out = JSONArray()
        synchronized(lock) {
            val map = loadStoreLocked()
            for (entry in map.values) {
                if (entry.optBoolean("_active", true)) {
                    out.put(stripInternalFields(entry))
                }
            }
        }
        return out
    }

    fun stopAndClearWorks() {
        val ids: List<Int>
        synchronized(lock) {
            val map = loadStoreLocked()
            ids = map.keys.toList()
            map.clear()
            saveStoreLocked(map)
        }
        for (id in ids) {
            cancelAndroidJob(id)
        }
    }

    fun isLastWorkTimeOut(workId: Int): Boolean {
        if (workId < 0) throw HoaPlatformException(401, "Invalid workId")
        synchronized(lock) {
            val entry = loadStoreLocked()[workId] ?: return false
            return entry.optBoolean("_timedOut", false)
        }
    }

    internal fun markWorkStarted(context: Context, workId: Int): JSONObject? {
        if (storeDir == null) storeDir = context.filesDir
        synchronized(lock) {
            val map = loadStoreLocked()
            val entry = map[workId] ?: return null
            entry.put("_lastRunAt", System.currentTimeMillis())
            entry.put("_timedOut", false)
            saveStoreLocked(map)
            return stripInternalFields(entry)
        }
    }

    internal fun getWorkJson(context: Context, workId: Int): JSONObject? {
        if (storeDir == null) storeDir = context.filesDir
        synchronized(lock) {
            val entry = loadStoreLocked()[workId] ?: return null
            return stripInternalFields(entry)
        }
    }

    private fun scheduleAndroidJob(entry: JSONObject) {
        val ctx = appContext ?: return
        val scheduler = ctx.getSystemService(Context.JOB_SCHEDULER_SERVICE) as? JobScheduler ?: return
        val workId = entry.getInt("workId")
        val builder = JobInfo.Builder(workId, ComponentName(ctx, HoaWorkJobService::class.java))

        if (entry.has("networkType")) {
            val netType = when (entry.optInt("networkType", -1)) {
                2 -> JobInfo.NETWORK_TYPE_UNMETERED // WIFI
                0, 1, 3, 4, 5 -> JobInfo.NETWORK_TYPE_ANY
                else -> JobInfo.NETWORK_TYPE_NONE
            }
            builder.setRequiredNetworkType(netType)
        }

        if (entry.optBoolean("isCharging", false)) {
            builder.setRequiresCharging(true)
        }
        if (entry.optBoolean("isDeepIdle", false)) {
            builder.setRequiresDeviceIdle(true)
        }
        if (entry.optInt("batteryStatus", -1) == 1) {
            builder.setRequiresBatteryNotLow(true)
        }
        if (entry.optInt("storageRequest", -1) == 1) {
            builder.setRequiresStorageNotLow(true)
        }

        val isRepeat = entry.optBoolean("isRepeat", false)
        val cycleMs = entry.optLong("repeatCycleTime", 0L)
        if (isRepeat && cycleMs > 0L) {
            builder.setPeriodic(maxOf(cycleMs, MIN_PERIOD_MS))
        } else {
            val delayMs = entry.optLong("repeatCycleTime", 5000L).coerceIn(1000L, 60 * 60 * 1000L)
            builder.setMinimumLatency(delayMs)
        }

        try {
            val rc = scheduler.schedule(builder.build())
            Log.i(TAG, "JobScheduler.schedule(workId=$workId) -> $rc")
        } catch (e: Throwable) {
            Log.w(TAG, "JobScheduler.schedule failed for workId=$workId: ${e.message}")
        }
    }

    private fun cancelAndroidJob(workId: Int) {
        val ctx = appContext ?: return
        try {
            val scheduler = ctx.getSystemService(Context.JOB_SCHEDULER_SERVICE) as? JobScheduler
            scheduler?.cancel(workId)
        } catch (e: Throwable) {
            Log.w(TAG, "JobScheduler.cancel($workId) failed: ${e.message}")
        }
    }

    private fun stripInternalFields(entry: JSONObject): JSONObject {
        val clean = JSONObject()
        val keys = entry.keys()
        while (keys.hasNext()) {
            val k = keys.next()
            if (!k.startsWith("_")) {
                clean.put(k, entry.get(k))
            }
        }
        return clean
    }

    private fun storeFile(): File? {
        val dir = storeDir ?: return null
        if (!dir.exists()) dir.mkdirs()
        return File(dir, STORE_FILE)
    }

    private fun loadStoreLocked(): MutableMap<Int, JSONObject> {
        val out = LinkedHashMap<Int, JSONObject>()
        val f = storeFile() ?: return out
        if (!f.isFile) return out
        return try {
            val arr = JSONArray(f.readText())
            for (i in 0 until arr.length()) {
                val obj = arr.optJSONObject(i) ?: continue
                val id = obj.optInt("workId", -1)
                if (id >= 0) out[id] = obj
            }
            out
        } catch (e: Throwable) {
            Log.w(TAG, "Failed to read $STORE_FILE: ${e.message}")
            out
        }
    }

    private fun saveStoreLocked(map: Map<Int, JSONObject>) {
        val f = storeFile() ?: return
        val arr = JSONArray()
        for (v in map.values) arr.put(v)
        val tmp = File(f.parentFile, "$STORE_FILE.tmp")
        tmp.writeText(arr.toString())
        tmp.renameTo(f)
    }
}
