package app.hackeris.hoa.platform

import android.app.ActivityManager
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import android.os.Process
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * Fault log queries backed by Android ApplicationExitInfo (API 30+) and HOA log files.
 */
object HoaFaultLogger {
    private const val FAULT_NO_SPECIFIC = 0
    private const val FAULT_CPP_CRASH = 2
    private const val FAULT_JS_CRASH = 3
    private const val FAULT_APP_FREEZE = 4

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var extraLogDirs: List<File> = emptyList()

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        val dirs = ArrayList<File>(2)
        ctx.getExternalFilesDir(null)?.let { dirs.add(File(it, "logs")) }
        dirs.add(File(ctx.filesDir, "logs"))
        extraLogDirs = dirs
    }

    internal fun initForTest(logDirs: List<File>) {
        appContext = null
        extraLogDirs = logDirs
    }

    fun handle(method: String, args: JSONArray): Any {
        return when (method) {
            "query", "querySelfFaultLog" -> {
                val faultType = args.optInt(0, FAULT_NO_SPECIFIC)
                queryFaultLogs(faultType)
            }
            else -> throw HoaPlatformException(401, "Unsupported faultLogger method: $method")
        }
    }

    fun queryFaultLogs(faultType: Int): JSONArray {
        val results = JSONArray()
        queryProcessExitInfos(faultType, results)
        queryLogFiles(faultType, results)
        return results
    }

    private fun queryProcessExitInfos(faultType: Int, out: JSONArray) {
        val ctx = appContext ?: return
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return
        try {
            val am = ctx.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager ?: return
            val reasons = am.getHistoricalProcessExitReasons(ctx.packageName, 0, 16)
            for (info in reasons) {
                val mappedType = when (info.reason) {
                    ApplicationExitInfo.REASON_CRASH -> FAULT_JS_CRASH
                    ApplicationExitInfo.REASON_CRASH_NATIVE -> FAULT_CPP_CRASH
                    ApplicationExitInfo.REASON_ANR -> FAULT_APP_FREEZE
                    else -> continue
                }
                if (faultType != FAULT_NO_SPECIFIC && faultType != mappedType) continue
                val traceText = try {
                    info.traceInputStream?.bufferedReader()?.use { it.readText().take(4096) } ?: ""
                } catch (_: Throwable) {
                    ""
                }
                val summary = info.description ?: info.processName.ifEmpty { "Process exit (${info.reason})" }
                out.put(JSONObject().apply {
                    put("timestamp", info.timestamp)
                    put("pid", info.pid)
                    put("uid", Process.myUid())
                    put("type", mappedType)
                    put("reason", summary)
                    put("module", info.processName.ifEmpty { ctx.packageName })
                    put("fullLog", if (traceText.isNotEmpty()) traceText else summary)
                })
            }
        } catch (_: Throwable) {
        }
    }

    internal fun queryLogFiles(faultType: Int, out: JSONArray) {
        val maxItems = 20
        val uid = try { Process.myUid() } catch (_: Throwable) { 0 }
        val pid = try { Process.myPid() } catch (_: Throwable) { 0 }

        for (dir in extraLogDirs) {
            if (!dir.isDirectory) continue
            val files = dir.listFiles { f -> f.isFile && f.name.endsWith(".log") }
                ?.sortedByDescending { it.lastModified() }
                ?.take(3) ?: continue

            for (file in files) {
                if (out.length() >= maxItems) return
                try {
                    val lines = file.readLines().takeLast(300)
                    for (line in lines) {
                        if (out.length() >= maxItems) return
                        val detectedType = classifyLogLine(line) ?: continue
                        if (faultType != FAULT_NO_SPECIFIC && faultType != detectedType) continue
                        out.put(JSONObject().apply {
                            put("timestamp", file.lastModified())
                            put("pid", pid)
                            put("uid", uid)
                            put("type", detectedType)
                            put("reason", line.take(160))
                            put("module", file.name)
                            put("fullLog", line.take(2048))
                        })
                    }
                } catch (_: Throwable) {
                }
            }
        }
    }

    private fun classifyLogLine(line: String): Int? {
        return when {
            line.contains("SIGSEGV") || line.contains("SIGABRT") || line.contains("Fatal signal") -> FAULT_CPP_CRASH
            line.contains("Uncaught") || line.contains("JSERROR") || line.contains("[FATAL]") -> FAULT_JS_CRASH
            line.contains("ANR") || line.contains("Input dispatching timed out") -> FAULT_APP_FREEZE
            else -> null
        }
    }
}
