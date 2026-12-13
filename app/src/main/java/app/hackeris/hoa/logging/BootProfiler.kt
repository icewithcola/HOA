package app.hackeris.hoa.logging

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.util.concurrent.Executors

/**
 * Lightweight, thread-safe startup profiler (`[HOA-BOOT]`) recording phase
 * timings and native library load outcomes across both the main launcher
 * process and `:hap0`–`:hap9` worker processes.
 *
 * Snapshots are persisted atomically under `<filesDir>/diagnostics/` so the
 * main-process control server (`GET /diagnostics`, `GET /boot-timings`) and
 * in-app debug screens can inspect `:hapN` startup profiles across processes.
 */
object BootProfiler {

    const val TAG = "HOA-BOOT"
    private const val DIAG_DIR_NAME = "diagnostics"
    private const val FILE_LAST_MAIN = "last_boot_main.json"
    private const val FILE_LAST_HAP = "last_boot_hap.json"
    private const val FILE_HAP_PREFIX = "last_boot_hap_"

    data class PhaseRecord(
        val name: String,
        val startOffsetMs: Long,
        val durationMs: Long,
        val detail: String = "",
        val ok: Boolean = true
    ) {
        fun toJson(): JSONObject = JSONObject()
            .put("name", name)
            .put("startOffsetMs", startOffsetMs)
            .put("durationMs", durationMs)
            .put("detail", detail)
            .put("ok", ok)

        companion object {
            fun fromJson(obj: JSONObject): PhaseRecord = PhaseRecord(
                name = obj.optString("name", ""),
                startOffsetMs = obj.optLong("startOffsetMs", 0L),
                durationMs = obj.optLong("durationMs", 0L),
                detail = obj.optString("detail", ""),
                ok = obj.optBoolean("ok", true)
            )
        }
    }

    data class NativeLibRecord(
        val name: String,
        val mode: String,
        val ok: Boolean,
        val durationMs: Long,
        val error: String? = null,
        val needed: List<String> = emptyList()
    ) {
        fun toJson(): JSONObject {
            val neededArr = JSONArray()
            for (n in needed) neededArr.put(n)
            val obj = JSONObject()
                .put("name", name)
                .put("mode", mode)
                .put("ok", ok)
                .put("durationMs", durationMs)
                .put("needed", neededArr)
            if (error != null) obj.put("error", error) else obj.put("error", JSONObject.NULL)
            return obj
        }

        companion object {
            fun fromJson(obj: JSONObject): NativeLibRecord {
                val neededList = ArrayList<String>()
                val arr = obj.optJSONArray("needed")
                if (arr != null) {
                    for (i in 0 until arr.length()) {
                        val s = arr.optString(i, "")
                        if (s.isNotEmpty()) neededList.add(s)
                    }
                }
                val err = if (obj.has("error") && !obj.isNull("error")) obj.optString("error") else null
                return NativeLibRecord(
                    name = obj.optString("name", ""),
                    mode = obj.optString("mode", ""),
                    ok = obj.optBoolean("ok", true),
                    durationMs = obj.optLong("durationMs", 0L),
                    error = err,
                    needed = neededList
                )
            }
        }
    }

    data class SessionSnapshot(
        val processName: String,
        val pid: Int,
        val isHapProcess: Boolean,
        val bundleName: String? = null,
        val moduleName: String? = null,
        val abilityName: String? = null,
        val startedAtEpochMs: Long,
        val totalDurationMs: Long,
        val elfCacheHit: Boolean? = null,
        val elfTotalSo: Int = 0,
        val elfPatchedSo: Int = 0,
        val phases: List<PhaseRecord> = emptyList(),
        val nativeLibs: List<NativeLibRecord> = emptyList()
    ) {
        val loadedLibsCount: Int get() = nativeLibs.count { it.ok }
        val failedLibsCount: Int get() = nativeLibs.count { !it.ok }

        fun toJson(): JSONObject {
            val phasesArr = JSONArray()
            for (p in phases) phasesArr.put(p.toJson())
            val libsArr = JSONArray()
            for (l in nativeLibs) libsArr.put(l.toJson())
            val obj = JSONObject()
                .put("processName", processName)
                .put("pid", pid)
                .put("isHapProcess", isHapProcess)
                .put("startedAtEpochMs", startedAtEpochMs)
                .put("totalDurationMs", totalDurationMs)
                .put("elfTotalSo", elfTotalSo)
                .put("elfPatchedSo", elfPatchedSo)
                .put("loadedLibsCount", loadedLibsCount)
                .put("failedLibsCount", failedLibsCount)
                .put("phases", phasesArr)
                .put("nativeLibs", libsArr)
            if (bundleName != null) obj.put("bundleName", bundleName) else obj.put("bundleName", JSONObject.NULL)
            if (moduleName != null) obj.put("moduleName", moduleName) else obj.put("moduleName", JSONObject.NULL)
            if (abilityName != null) obj.put("abilityName", abilityName) else obj.put("abilityName", JSONObject.NULL)
            if (elfCacheHit != null) obj.put("elfCacheHit", elfCacheHit) else obj.put("elfCacheHit", JSONObject.NULL)
            return obj
        }

        fun formatSummary(): String = buildString {
            val target = if (!bundleName.isNullOrBlank()) {
                "$bundleName/${moduleName ?: "entry"}" + (if (!abilityName.isNullOrBlank()) " ($abilityName)" else "")
            } else {
                processName
            }
            append("[$target] pid=$pid total=${totalDurationMs}ms")
            if (elfCacheHit != null) {
                append(" elfCache=${if (elfCacheHit) "HIT" else "MISS"}($elfTotalSo .so, $elfPatchedSo patched)")
            }
            append(" libs=$loadedLibsCount ok")
            if (failedLibsCount > 0) append(", $failedLibsCount FAILED")
            for (p in phases) {
                append("\n  • ${p.name}: ${p.durationMs}ms (+${p.startOffsetMs}ms)")
                if (!p.ok) append(" [FAIL]")
                if (p.detail.isNotBlank()) append(" — ${p.detail}")
            }
            val failed = nativeLibs.filter { !it.ok }
            if (failed.isNotEmpty()) {
                append("\n  Failed native libs:")
                for (f in failed) {
                    append("\n    ✗ ${f.name} (${f.mode}): ${f.error ?: "unknown error"}")
                    if (f.needed.isNotEmpty()) {
                        append(" | DT_NEEDED=${f.needed.joinToString(",")}")
                    }
                }
            }
        }

        companion object {
            fun fromJson(obj: JSONObject): SessionSnapshot {
                val phases = ArrayList<PhaseRecord>()
                obj.optJSONArray("phases")?.let { arr ->
                    for (i in 0 until arr.length()) {
                        arr.optJSONObject(i)?.let { phases.add(PhaseRecord.fromJson(it)) }
                    }
                }
                val libs = ArrayList<NativeLibRecord>()
                obj.optJSONArray("nativeLibs")?.let { arr ->
                    for (i in 0 until arr.length()) {
                        arr.optJSONObject(i)?.let { libs.add(NativeLibRecord.fromJson(it)) }
                    }
                }
                fun optNullableString(key: String): String? =
                    if (obj.has(key) && !obj.isNull(key)) obj.optString(key) else null

                val elfHit: Boolean? = if (obj.has("elfCacheHit") && !obj.isNull("elfCacheHit")) {
                    obj.optBoolean("elfCacheHit")
                } else null

                return SessionSnapshot(
                    processName = obj.optString("processName", "unknown"),
                    pid = obj.optInt("pid", 0),
                    isHapProcess = obj.optBoolean("isHapProcess", false),
                    bundleName = optNullableString("bundleName"),
                    moduleName = optNullableString("moduleName"),
                    abilityName = optNullableString("abilityName"),
                    startedAtEpochMs = obj.optLong("startedAtEpochMs", 0L),
                    totalDurationMs = obj.optLong("totalDurationMs", 0L),
                    elfCacheHit = elfHit,
                    elfTotalSo = obj.optInt("elfTotalSo", 0),
                    elfPatchedSo = obj.optInt("elfPatchedSo", 0),
                    phases = phases,
                    nativeLibs = libs
                )
            }
        }
    }

    /**
     * Thread-safe profiling session. Instantiable directly in unit tests with
     * deterministic fake clocks.
     */
    class Session(
        val processName: String,
        val pid: Int,
        val isHapProcess: Boolean,
        private val clockNanos: () -> Long = { System.nanoTime() },
        private val epochMs: () -> Long = { System.currentTimeMillis() },
        private val emitLog: Boolean = true
    ) {
        private val lock = Any()
        private val startNanos = clockNanos()
        private val startedAtEpochMs = epochMs()
        private var lastEventNanos = startNanos

        private var bundleName: String? = null
        private var moduleName: String? = null
        private var abilityName: String? = null
        private var elfCacheHit: Boolean? = null
        private var elfTotalSo: Int = 0
        private var elfPatchedSo: Int = 0

        private val activePhases = LinkedHashMap<String, Long>()
        private val phases = ArrayList<PhaseRecord>()
        private val nativeLibs = ArrayList<NativeLibRecord>()

        fun setHapIdentity(bundle: String, module: String, ability: String) {
            synchronized(lock) {
                bundleName = bundle
                moduleName = module
                abilityName = ability
            }
        }

        fun setElfCacheStats(cacheHit: Boolean, totalSo: Int, patchedSo: Int) {
            synchronized(lock) {
                elfCacheHit = cacheHit
                elfTotalSo = totalSo
                elfPatchedSo = patchedSo
            }
        }

        fun beginPhase(name: String) {
            val now = clockNanos()
            synchronized(lock) {
                activePhases[name] = now
                lastEventNanos = maxOf(lastEventNanos, now)
            }
        }

        fun endPhase(name: String, detail: String = "", ok: Boolean = true): Long {
            val now = clockNanos()
            val record: PhaseRecord
            synchronized(lock) {
                val begin = activePhases.remove(name) ?: now
                val offsetMs = nanosToMs(begin - startNanos)
                val durationMs = nanosToMs(now - begin)
                lastEventNanos = maxOf(lastEventNanos, now)
                record = PhaseRecord(name, offsetMs, durationMs, detail, ok)
                phases.add(record)
            }
            if (emitLog) {
                val suffix = if (detail.isNotBlank()) " ($detail)" else ""
                val status = if (ok) "" else " [FAIL]"
                LogWriter.i(TAG, "${record.name}: ${record.durationMs}ms @+${record.startOffsetMs}ms$status$suffix")
            }
            return record.durationMs
        }

        fun mark(name: String, detail: String = "", ok: Boolean = true) {
            val now = clockNanos()
            val record: PhaseRecord
            synchronized(lock) {
                val offsetMs = nanosToMs(now - startNanos)
                lastEventNanos = maxOf(lastEventNanos, now)
                record = PhaseRecord(name, offsetMs, 0L, detail, ok)
                phases.add(record)
            }
            if (emitLog) {
                val suffix = if (detail.isNotBlank()) " ($detail)" else ""
                LogWriter.i(TAG, "${record.name} @+${record.startOffsetMs}ms$suffix")
            }
        }

        inline fun <T> measure(name: String, detail: String = "", block: () -> T): T {
            beginPhase(name)
            var ok = true
            return try {
                block()
            } catch (t: Throwable) {
                ok = false
                throw t
            } finally {
                endPhase(name, detail, ok)
            }
        }

        fun recordNativeLib(
            name: String,
            mode: String,
            ok: Boolean,
            durationMs: Long,
            error: String? = null,
            needed: List<String> = emptyList()
        ) {
            val now = clockNanos()
            synchronized(lock) {
                lastEventNanos = maxOf(lastEventNanos, now)
                nativeLibs.add(
                    NativeLibRecord(
                        name = name,
                        mode = mode,
                        ok = ok,
                        durationMs = durationMs.coerceAtLeast(0L),
                        error = error,
                        needed = needed
                    )
                )
            }
        }

        fun snapshot(): SessionSnapshot {
            val now = clockNanos()
            synchronized(lock) {
                val endNanos = maxOf(lastEventNanos, now)
                return SessionSnapshot(
                    processName = processName,
                    pid = pid,
                    isHapProcess = isHapProcess,
                    bundleName = bundleName,
                    moduleName = moduleName,
                    abilityName = abilityName,
                    startedAtEpochMs = startedAtEpochMs,
                    totalDurationMs = nanosToMs(endNanos - startNanos),
                    elfCacheHit = elfCacheHit,
                    elfTotalSo = elfTotalSo,
                    elfPatchedSo = elfPatchedSo,
                    phases = phases.toList(),
                    nativeLibs = nativeLibs.toList()
                )
            }
        }

        private fun nanosToMs(nanos: Long): Long = if (nanos <= 0L) 0L else nanos / 1_000_000L
    }

    private val persistExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "hoa-boot-profiler-io").apply { isDaemon = true }
    }

    @Volatile
    private var currentSession: Session = Session("unknown", 0, false, emitLog = false)

    fun startSession(processName: String, pid: Int, isHapProcess: Boolean): Session {
        val s = Session(processName, pid, isHapProcess)
        currentSession = s
        return s
    }

    fun current(): Session = currentSession

    fun setHapIdentity(bundleName: String, moduleName: String, abilityName: String) {
        currentSession.setHapIdentity(bundleName, moduleName, abilityName)
    }

    fun setElfCacheStats(cacheHit: Boolean, totalSo: Int, patchedSo: Int) {
        currentSession.setElfCacheStats(cacheHit, totalSo, patchedSo)
    }

    fun beginPhase(name: String) = currentSession.beginPhase(name)

    fun endPhase(name: String, detail: String = "", ok: Boolean = true): Long =
        currentSession.endPhase(name, detail, ok)

    fun mark(name: String, detail: String = "", ok: Boolean = true) =
        currentSession.mark(name, detail, ok)

    inline fun <T> measure(name: String, detail: String = "", block: () -> T): T =
        current().measure(name, detail, block)

    fun recordNativeLib(
        name: String,
        mode: String,
        ok: Boolean,
        durationMs: Long,
        error: String? = null,
        needed: List<String> = emptyList()
    ) = currentSession.recordNativeLib(name, mode, ok, durationMs, error, needed)

    fun snapshot(): SessionSnapshot = currentSession.snapshot()

    fun persistAsync(filesDir: File) {
        val snap = currentSession.snapshot()
        persistExecutor.execute {
            persistSnapshot(filesDir, snap)
        }
    }

    fun persistSnapshot(filesDir: File, snapshot: SessionSnapshot) {
        try {
            val dir = File(filesDir, DIAG_DIR_NAME)
            dir.mkdirs()
            val payload = snapshot.toJson().toString()
            if (snapshot.isHapProcess) {
                writeAtomic(File(dir, FILE_LAST_HAP), payload)
                val bundle = snapshot.bundleName
                val module = snapshot.moduleName
                if (!bundle.isNullOrBlank() && !module.isNullOrBlank()) {
                    val safeName = sanitizeFilename("${bundle}.${module}")
                    writeAtomic(File(dir, "$FILE_HAP_PREFIX$safeName.json"), payload)
                }
            } else {
                writeAtomic(File(dir, FILE_LAST_MAIN), payload)
            }
        } catch (_: Exception) {
            // Diagnostics persistence must never break startup
        }
    }

    fun loadLastMainBoot(filesDir: File): SessionSnapshot? {
        return readSnapshotFile(File(File(filesDir, DIAG_DIR_NAME), FILE_LAST_MAIN))
    }

    fun loadLastHapBoot(
        filesDir: File,
        bundleName: String? = null,
        moduleName: String? = null
    ): SessionSnapshot? {
        val dir = File(filesDir, DIAG_DIR_NAME)
        if (!dir.isDirectory) return null
        if (!bundleName.isNullOrBlank()) {
            if (!moduleName.isNullOrBlank()) {
                val exact = File(dir, "$FILE_HAP_PREFIX${sanitizeFilename("$bundleName.$moduleName")}.json")
                readSnapshotFile(exact)?.let { return it }
            }
            val prefix = "$FILE_HAP_PREFIX${sanitizeFilename(bundleName)}."
            val match = dir.listFiles()
                ?.filter { it.isFile && it.name.startsWith(prefix) && it.name.endsWith(".json") }
                ?.maxByOrNull { it.lastModified() }
            if (match != null) {
                readSnapshotFile(match)?.let { return it }
            }
            val last = readSnapshotFile(File(dir, FILE_LAST_HAP))
            return if (last?.bundleName == bundleName) last else null
        }
        return readSnapshotFile(File(dir, FILE_LAST_HAP))
    }

    fun listSavedHapBoots(filesDir: File): List<SessionSnapshot> {
        val dir = File(filesDir, DIAG_DIR_NAME)
        if (!dir.isDirectory) return emptyList()
        return dir.listFiles()
            ?.filter { it.isFile && it.name.startsWith(FILE_HAP_PREFIX) && it.name.endsWith(".json") }
            ?.sortedByDescending { it.lastModified() }
            ?.mapNotNull { readSnapshotFile(it) }
            ?: emptyList()
    }

    fun buildBootTimingsJson(filesDir: File?, bundleName: String? = null): JSONObject {
        val currentSnap = snapshot()
        val mainSnap = if (!currentSnap.isHapProcess && currentSnap.phases.isNotEmpty()) {
            currentSnap
        } else {
            filesDir?.let { loadLastMainBoot(it) }
        }
        val hapSnap = if (currentSnap.isHapProcess && (bundleName == null || currentSnap.bundleName == bundleName)) {
            currentSnap
        } else {
            filesDir?.let { loadLastHapBoot(it, bundleName) }
        }

        val obj = JSONObject()
        obj.put("mainProcess", mainSnap?.toJson() ?: JSONObject.NULL)
        obj.put("lastHapLaunch", hapSnap?.toJson() ?: JSONObject.NULL)
        if (filesDir != null) {
            val historyArr = JSONArray()
            for (item in listSavedHapBoots(filesDir).take(10)) {
                historyArr.put(
                    JSONObject()
                        .put("bundleName", item.bundleName ?: "")
                        .put("moduleName", item.moduleName ?: "")
                        .put("abilityName", item.abilityName ?: "")
                        .put("totalDurationMs", item.totalDurationMs)
                        .put("elfCacheHit", item.elfCacheHit ?: JSONObject.NULL)
                        .put("startedAtEpochMs", item.startedAtEpochMs)
                        .put("failedLibsCount", item.failedLibsCount)
                )
            }
            obj.put("recentHapLaunches", historyArr)
        }
        return obj
    }

    fun buildNativeLibsJson(filesDir: File?): JSONObject {
        val currentSnap = snapshot()
        val hapSnap = if (currentSnap.isHapProcess) currentSnap else filesDir?.let { loadLastHapBoot(it) }
        val mainSnap = if (!currentSnap.isHapProcess) currentSnap else filesDir?.let { loadLastMainBoot(it) }

        val target = hapSnap ?: mainSnap ?: currentSnap
        val loadedArr = JSONArray()
        val failedArr = JSONArray()
        for (lib in target.nativeLibs) {
            if (lib.ok) loadedArr.put(lib.toJson()) else failedArr.put(lib.toJson())
        }
        return JSONObject()
            .put("sourceProcess", target.processName)
            .put("bundleName", target.bundleName ?: JSONObject.NULL)
            .put("moduleName", target.moduleName ?: JSONObject.NULL)
            .put("loadedCount", loadedArr.length())
            .put("failedCount", failedArr.length())
            .put("loaded", loadedArr)
            .put("failed", failedArr)
    }

    private fun readSnapshotFile(file: File): SessionSnapshot? {
        if (!file.isFile) return null
        return try {
            SessionSnapshot.fromJson(JSONObject(file.readText()))
        } catch (_: Exception) {
            null
        }
    }

    private fun writeAtomic(target: File, content: String) {
        val tmp = File(
            target.parentFile,
            "${target.name}.tmp.${System.nanoTime()}.${java.util.UUID.randomUUID()}"
        )
        tmp.writeText(content)
        if (!tmp.renameTo(target)) {
            target.writeText(content)
            tmp.delete()
        }
    }

    private fun sanitizeFilename(raw: String): String =
        raw.replace(Regex("[^A-Za-z0-9._-]"), "_")
}
