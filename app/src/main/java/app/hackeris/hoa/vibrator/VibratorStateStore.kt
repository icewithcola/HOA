package app.hackeris.hoa.vibrator

import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.RandomAccessFile
import java.nio.file.AtomicMoveNotSupportedException
import java.nio.file.Files
import java.nio.file.StandardCopyOption
import java.util.concurrent.ConcurrentHashMap

/**
 * Cross-process file-backed state store for vibrator passthrough settings
 * and recorded vibration events, shared between the main process
 * (SettingsActivity, SensorControlService) and HAP worker processes (:hap0..:hap9).
 *
 * Uses both a per-canonical-path in-process monitor (to prevent
 * OverlappingFileLockException) and an OS file lock on an adjacent lock file,
 * plus atomic write-and-rename for state persistence.
 */
class VibratorStateStore(private val stateFile: File) {

    private val lockFile: File = File(
        stateFile.parentFile ?: File("."),
        if (stateFile.name == VIBRATOR_STATE_FILE_NAME) {
            VIBRATOR_LOCK_FILE_NAME
        } else {
            "${stateFile.name}.lock"
        }
    )

    private val processMonitor: Any = monitors.computeIfAbsent(canonicalKey(stateFile)) { Any() }

    private data class InternalState(
        var passthroughEnabled: Boolean = true,
        var sequence: Long = 0L,
        var triggerCount: Long = 0L,
        var totalEventCount: Long = 0L,
        var lastTriggeredAtMs: Long = 0L,
        var activeUntilMs: Long = 0L,
        val events: MutableList<VibratorEvent> = ArrayList()
    )

    fun isPassthroughEnabled(): Boolean {
        return withCrossProcessLock {
            readStateLocked().passthroughEnabled
        }
    }

    fun setPassthroughEnabled(
        enabled: Boolean,
        nowMs: Long = System.currentTimeMillis()
    ): VibratorStatus {
        return withCrossProcessLock {
            val state = readStateLocked()
            state.passthroughEnabled = enabled
            if (!enabled) {
                state.activeUntilMs = 0L
            }
            writeStateLocked(state)
            toStatus(state, sinceSeq = 0L, limit = MAX_EVENTS, nowMs = nowMs)
        }
    }

    fun recordVibrate(
        mode: String,
        durationMs: Long,
        effectId: String = "",
        loopCount: Int = 1,
        intensity: Int = -1,
        usage: Int = 0,
        passthroughEnabled: Boolean,
        androidVibrated: Boolean,
        source: String = "arkts",
        timingsMs: List<Long> = emptyList(),
        amplitudes: List<Int> = emptyList(),
        nowMs: Long = System.currentTimeMillis()
    ): VibratorEvent {
        return withCrossProcessLock {
            val state = readStateLocked()
            state.sequence += 1L
            state.triggerCount += 1L
            state.totalEventCount += 1L
            state.lastTriggeredAtMs = nowMs
            if (durationMs > 0L) {
                state.activeUntilMs = maxOf(state.activeUntilMs, nowMs + durationMs)
            }
            val event = VibratorEvent(
                seq = state.sequence,
                timestampMs = nowMs,
                action = ACTION_VIBRATE,
                mode = mode,
                durationMs = durationMs,
                effectId = effectId,
                loopCount = loopCount,
                intensity = intensity,
                usage = usage,
                usageName = HoaVibratorUsage.fromCode(usage).label,
                passthroughEnabled = passthroughEnabled,
                androidVibrated = androidVibrated,
                source = source,
                timingsMs = timingsMs.take(MAX_WAVEFORM_SAMPLES),
                amplitudes = amplitudes.take(MAX_WAVEFORM_SAMPLES)
            )
            appendEventLocked(state, event)
            writeStateLocked(state)
            event
        }
    }

    fun recordCancel(
        mode: String = "all",
        passthroughEnabled: Boolean,
        androidVibrated: Boolean,
        source: String = "arkts",
        nowMs: Long = System.currentTimeMillis()
    ): VibratorEvent {
        return withCrossProcessLock {
            val state = readStateLocked()
            state.sequence += 1L
            state.totalEventCount += 1L
            state.activeUntilMs = 0L
            val event = VibratorEvent(
                seq = state.sequence,
                timestampMs = nowMs,
                action = ACTION_CANCEL,
                mode = mode,
                durationMs = 0L,
                effectId = "",
                loopCount = 0,
                intensity = -1,
                usage = 0,
                usageName = HoaVibratorUsage.UNKNOWN.label,
                passthroughEnabled = passthroughEnabled,
                androidVibrated = androidVibrated,
                source = source
            )
            appendEventLocked(state, event)
            writeStateLocked(state)
            event
        }
    }

    fun getStatus(
        sinceSeq: Long = 0L,
        limit: Int = MAX_EVENTS,
        nowMs: Long = System.currentTimeMillis()
    ): VibratorStatus {
        return withCrossProcessLock {
            val state = readStateLocked()
            toStatus(state, sinceSeq = sinceSeq, limit = limit, nowMs = nowMs)
        }
    }

    fun clearEvents(nowMs: Long = System.currentTimeMillis()): VibratorStatus {
        return withCrossProcessLock {
            val state = readStateLocked()
            state.triggerCount = 0L
            state.totalEventCount = 0L
            state.lastTriggeredAtMs = 0L
            state.activeUntilMs = 0L
            state.events.clear()
            writeStateLocked(state)
            toStatus(state, sinceSeq = 0L, limit = MAX_EVENTS, nowMs = nowMs)
        }
    }

    private fun appendEventLocked(state: InternalState, event: VibratorEvent) {
        state.events.add(event)
        while (state.events.size > MAX_EVENTS) {
            state.events.removeAt(0)
        }
    }

    private fun toStatus(
        state: InternalState,
        sinceSeq: Long,
        limit: Int,
        nowMs: Long
    ): VibratorStatus {
        val clampedLimit = limit.coerceIn(0, MAX_EVENTS)
        val filtered = if (sinceSeq > 0L) {
            state.events.filter { it.seq > sinceSeq }
        } else {
            state.events.toList()
        }
        val limited = if (clampedLimit < filtered.size) {
            filtered.takeLast(clampedLimit)
        } else {
            filtered
        }
        val triggered = state.triggerCount > 0L
        val triggeredSinceSeq = if (sinceSeq > 0L) {
            filtered.any { it.action == ACTION_VIBRATE }
        } else {
            triggered
        }
        return VibratorStatus(
            passthroughEnabled = state.passthroughEnabled,
            triggered = triggered,
            triggeredSinceSeq = triggeredSinceSeq,
            active = state.activeUntilMs > nowMs,
            triggerCount = state.triggerCount,
            totalEventCount = state.totalEventCount,
            sequence = state.sequence,
            lastTriggeredAtMs = state.lastTriggeredAtMs,
            lastEvent = state.events.lastOrNull(),
            events = limited
        )
    }

    private fun <T> withCrossProcessLock(block: () -> T): T {
        synchronized(processMonitor) {
            stateFile.parentFile?.mkdirs()
            lockFile.parentFile?.mkdirs()
            RandomAccessFile(lockFile, "rw").use { raf ->
                val lock = raf.channel.lock()
                try {
                    return block()
                } finally {
                    try {
                        lock.release()
                    } catch (_: Exception) {
                    }
                }
            }
        }
    }

    private fun readStateLocked(): InternalState {
        if (!stateFile.exists() || stateFile.length() <= 0L) {
            return InternalState()
        }
        return try {
            val raw = stateFile.readText(Charsets.UTF_8)
            if (raw.isBlank()) return InternalState()
            val obj = JSONObject(raw)
            val state = InternalState(
                passthroughEnabled = obj.optBoolean("passthroughEnabled", true),
                sequence = obj.optLong("sequence", 0L).coerceAtLeast(0L),
                triggerCount = obj.optLong("triggerCount", 0L).coerceAtLeast(0L),
                totalEventCount = obj.optLong("totalEventCount", 0L).coerceAtLeast(0L),
                lastTriggeredAtMs = obj.optLong("lastTriggeredAtMs", 0L).coerceAtLeast(0L),
                activeUntilMs = obj.optLong("activeUntilMs", 0L).coerceAtLeast(0L)
            )
            val arr = obj.optJSONArray("events")
            if (arr != null) {
                for (i in 0 until arr.length()) {
                    val item = arr.optJSONObject(i) ?: continue
                    state.events.add(jsonToEvent(item))
                }
                while (state.events.size > MAX_EVENTS) {
                    state.events.removeAt(0)
                }
            }
            state
        } catch (_: Exception) {
            InternalState()
        }
    }

    private fun writeStateLocked(state: InternalState) {
        val root = JSONObject()
            .put("passthroughEnabled", state.passthroughEnabled)
            .put("sequence", state.sequence)
            .put("triggerCount", state.triggerCount)
            .put("totalEventCount", state.totalEventCount)
            .put("lastTriggeredAtMs", state.lastTriggeredAtMs)
            .put("activeUntilMs", state.activeUntilMs)

        val arr = JSONArray()
        for (ev in state.events) {
            arr.put(eventToJson(ev))
        }
        root.put("events", arr)

        val parent = stateFile.parentFile ?: File(".")
        parent.mkdirs()
        val tmp = File(parent, "${stateFile.name}.tmp.${Thread.currentThread().id}")
        tmp.writeText(root.toString(), Charsets.UTF_8)
        try {
            Files.move(
                tmp.toPath(),
                stateFile.toPath(),
                StandardCopyOption.REPLACE_EXISTING,
                StandardCopyOption.ATOMIC_MOVE
            )
        } catch (_: AtomicMoveNotSupportedException) {
            Files.move(
                tmp.toPath(),
                stateFile.toPath(),
                StandardCopyOption.REPLACE_EXISTING
            )
        }
    }

    companion object {
        const val MAX_EVENTS = 64
        const val MAX_WAVEFORM_SAMPLES = 64
        const val ACTION_VIBRATE = "vibrate"
        const val ACTION_CANCEL = "cancel"

        private val monitors = ConcurrentHashMap<String, Any>()

        private fun canonicalKey(file: File): String {
            return try {
                file.canonicalPath
            } catch (_: Exception) {
                file.absolutePath
            }
        }

        fun eventToJson(ev: VibratorEvent): JSONObject {
            val timingsArr = JSONArray()
            for (t in ev.timingsMs) timingsArr.put(t)
            val ampsArr = JSONArray()
            for (a in ev.amplitudes) ampsArr.put(a)
            return JSONObject()
                .put("seq", ev.seq)
                .put("timestampMs", ev.timestampMs)
                .put("action", ev.action)
                .put("mode", ev.mode)
                .put("durationMs", ev.durationMs)
                .put("effectId", ev.effectId)
                .put("loopCount", ev.loopCount)
                .put("intensity", ev.intensity)
                .put("usage", ev.usage)
                .put("usageName", ev.usageName)
                .put("passthroughEnabled", ev.passthroughEnabled)
                .put("androidVibrated", ev.androidVibrated)
                .put("source", ev.source)
                .put("timingsMs", timingsArr)
                .put("amplitudes", ampsArr)
        }

        fun statusToJson(status: VibratorStatus): JSONObject {
            val eventsArr = JSONArray()
            for (ev in status.events) {
                eventsArr.put(eventToJson(ev))
            }
            return JSONObject()
                .put("passthroughEnabled", status.passthroughEnabled)
                .put("triggered", status.triggered)
                .put("triggeredSinceSeq", status.triggeredSinceSeq)
                .put("active", status.active)
                .put("triggerCount", status.triggerCount)
                .put("totalEventCount", status.totalEventCount)
                .put("sequence", status.sequence)
                .put("lastTriggeredAtMs", status.lastTriggeredAtMs)
                .put("lastEvent", status.lastEvent?.let { eventToJson(it) } ?: JSONObject.NULL)
                .put("events", eventsArr)
        }

        private fun jsonToEvent(obj: JSONObject): VibratorEvent {
            val timings = ArrayList<Long>()
            val timingsArr = obj.optJSONArray("timingsMs")
            if (timingsArr != null) {
                for (i in 0 until minOf(timingsArr.length(), MAX_WAVEFORM_SAMPLES)) {
                    timings.add(timingsArr.optLong(i, 0L))
                }
            }
            val amps = ArrayList<Int>()
            val ampsArr = obj.optJSONArray("amplitudes")
            if (ampsArr != null) {
                for (i in 0 until minOf(ampsArr.length(), MAX_WAVEFORM_SAMPLES)) {
                    amps.add(ampsArr.optInt(i, 0))
                }
            }
            val usage = obj.optInt("usage", 0)
            return VibratorEvent(
                seq = obj.optLong("seq", 0L),
                timestampMs = obj.optLong("timestampMs", 0L),
                action = obj.optString("action", ACTION_VIBRATE),
                mode = obj.optString("mode", "time"),
                durationMs = obj.optLong("durationMs", 0L),
                effectId = obj.optString("effectId", ""),
                loopCount = obj.optInt("loopCount", 0),
                intensity = obj.optInt("intensity", -1),
                usage = usage,
                usageName = obj.optString("usageName", HoaVibratorUsage.fromCode(usage).label),
                passthroughEnabled = obj.optBoolean("passthroughEnabled", true),
                androidVibrated = obj.optBoolean("androidVibrated", false),
                source = obj.optString("source", "arkts"),
                timingsMs = timings,
                amplitudes = amps
            )
        }
    }
}
