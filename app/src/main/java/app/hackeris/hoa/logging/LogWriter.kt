package app.hackeris.hoa.logging

import android.util.Log
import org.json.JSONObject
import java.io.BufferedWriter
import java.io.File
import java.io.FileWriter
import java.io.PrintWriter
import java.io.RandomAccessFile
import java.io.StringWriter
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.CountDownLatch
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * Non-blocking structured logger with a thread-safe in-memory ring buffer and
 * an asynchronous single-thread disk writer.
 *
 * Eliminates main-thread FileWriter open/write/close stalls during startup while
 * exposing fast filtered tail queries for the diagnostics server and debug UI.
 */
object LogWriter {

    private const val RING_CAPACITY = 2000
    private const val QUEUE_CAPACITY = 4096
    private const val LOG_RETENTION_MS = 7L * 24L * 60L * 60L * 1000L

    data class LogEntry(
        val seq: Long,
        val timestampMs: Long,
        val time: String,
        val level: String,
        val tag: String,
        val message: String,
        val process: String = "",
        val pid: Int = 0
    ) {
        fun formatLine(): String = buildString {
            append(time).append(' ').append(level).append('/').append(tag).append(": ").append(message)
        }

        fun toJson(): JSONObject = JSONObject()
            .put("seq", seq)
            .put("timestampMs", timestampMs)
            .put("time", time)
            .put("level", level)
            .put("tag", tag)
            .put("message", message)
            .put("process", process)
            .put("pid", pid)
    }

    private sealed class WriteTask {
        class Line(val dateKey: String, val formattedLine: String) : WriteTask()
        class CleanOld(val dir: File) : WriteTask()
        class Flush(val latch: CountDownLatch) : WriteTask()
    }

    @Volatile
    private var logDir: File? = null

    @Volatile
    private var processName: String = ""

    @Volatile
    private var processPid: Int = 0

    private val seqCounter = AtomicLong(0L)
    private val ringLock = Any()
    private val ringBuffer = ArrayDeque<LogEntry>(RING_CAPACITY)

    private val writeQueue = LinkedBlockingQueue<WriteTask>(QUEUE_CAPACITY)
    private val writerStarted = AtomicBoolean(false)

    private val timeFormat = ThreadLocal.withInitial { SimpleDateFormat("yyyy-MM-dd HH:mm:ss.SSS", Locale.US) }

    fun init(filesDir: File) {
        val dir = File(filesDir, "logs").also { it.mkdirs() }
        logDir = dir
        ensureWriterThread()
        writeQueue.offer(WriteTask.CleanOld(dir))
        i("HOA.LogWriter", "LogWriter initialized: ${dir.absolutePath}")
    }

    fun setProcessMeta(name: String, pid: Int) {
        processName = name
        processPid = pid
    }

    fun e(tag: String, msg: String, tr: Throwable? = null) {
        safeAndroidLog { if (tr != null) Log.e(tag, msg, tr) else Log.e(tag, msg) }
        record("E", tag, msg, tr)
    }

    fun w(tag: String, msg: String, tr: Throwable? = null) {
        safeAndroidLog { if (tr != null) Log.w(tag, msg, tr) else Log.w(tag, msg) }
        record("W", tag, msg, tr)
    }

    fun i(tag: String, msg: String) {
        safeAndroidLog { Log.i(tag, msg) }
        record("I", tag, msg, null)
    }

    fun d(tag: String, msg: String) {
        safeAndroidLog { Log.d(tag, msg) }
        record("D", tag, msg, null)
    }

    fun v(tag: String, msg: String) {
        safeAndroidLog { Log.v(tag, msg) }
        record("V", tag, msg, null)
    }

    /** Records a log line directly to the ring buffer and disk file without writing to logcat. */
    fun fileOnly(level: String, tag: String, msg: String) {
        record(level, tag, msg, null)
    }

    fun getLogFiles(): List<File> {
        val dir = logDir ?: return emptyList()
        return dir.listFiles()?.filter { it.isFile && it.name.endsWith(".log") }
            ?.sortedByDescending { it.lastModified() } ?: emptyList()
    }

    fun getLogDir(): File? = logDir

    /**
     * Flush queued async log lines to disk. Safe to call before exporting logs
     * or asserting file contents in unit tests.
     */
    fun flush(timeoutMs: Long = 2000L): Boolean {
        if (!writerStarted.get()) return true
        val latch = CountDownLatch(1)
        if (!writeQueue.offer(WriteTask.Flush(latch))) {
            return false
        }
        return try {
            latch.await(timeoutMs, TimeUnit.MILLISECONDS)
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
            false
        }
    }

    fun ringSize(): Int = synchronized(ringLock) { ringBuffer.size }

    fun clearRingBuffer() {
        synchronized(ringLock) {
            ringBuffer.clear()
        }
    }

    /**
     * Returns up to [limit] most recent entries from the in-memory ring buffer
     * matching optional [minLevel] (V/D/I/W/E) and optional [tagFilter]
     * (case-insensitive substring match).
     */
    fun getRecentEntries(
        minLevel: String? = null,
        tagFilter: String? = null,
        limit: Int = 200
    ): List<LogEntry> {
        val clampedLimit = limit.coerceIn(1, RING_CAPACITY)
        val minRank = parseLevelRank(minLevel)
        val normalizedTag = tagFilter?.trim()?.takeIf { it.isNotEmpty() }

        val snapshot: List<LogEntry> = synchronized(ringLock) {
            if (ringBuffer.isEmpty()) return emptyList()
            ringBuffer.toList()
        }

        val matched = ArrayList<LogEntry>(minOf(clampedLimit, snapshot.size))
        for (i in snapshot.size - 1 downTo 0) {
            val entry = snapshot[i]
            if (levelRank(entry.level) < minRank) continue
            if (normalizedTag != null && !entry.tag.contains(normalizedTag, ignoreCase = true)) continue
            matched.add(entry)
            if (matched.size >= clampedLimit) break
        }
        matched.reverse()
        return matched
    }

    /**
     * Reads and parses the tail of a log file written by any process (main or `:hapN`).
     * Reads at most [maxBytes] from the end of the file to bound memory & latency.
     */
    fun tailLogFile(
        file: File,
        minLevel: String? = null,
        tagFilter: String? = null,
        limit: Int = 200,
        maxBytes: Int = 256 * 1024
    ): List<LogEntry> {
        if (!file.isFile || file.length() <= 0L) return emptyList()
        val clampedLimit = limit.coerceIn(1, RING_CAPACITY)
        val minRank = parseLevelRank(minLevel)
        val normalizedTag = tagFilter?.trim()?.takeIf { it.isNotEmpty() }

        val text = try {
            RandomAccessFile(file, "r").use { raf ->
                val len = raf.length()
                val start = maxOf(0L, len - maxBytes.toLong())
                raf.seek(start)
                val buf = ByteArray((len - start).toInt())
                raf.readFully(buf)
                var raw = String(buf, Charsets.UTF_8)
                if (start > 0L) {
                    val nl = raw.indexOf('\n')
                    if (nl >= 0) raw = raw.substring(nl + 1)
                }
                raw
            }
        } catch (_: Exception) {
            return emptyList()
        }

        val parsed = ArrayList<LogEntry>()
        var syntheticSeq = 1L
        for (line in text.lineSequence()) {
            if (line.isBlank()) continue
            val entry = parseFormattedLine(line, syntheticSeq++)
            if (entry != null) {
                parsed.add(entry)
            } else if (parsed.isNotEmpty()) {
                // Continuation line (e.g., stack trace)
                val prev = parsed.removeAt(parsed.size - 1)
                parsed.add(prev.copy(message = prev.message + "\n" + line))
            }
        }

        val filtered = ArrayList<LogEntry>(minOf(clampedLimit, parsed.size))
        for (i in parsed.size - 1 downTo 0) {
            val e = parsed[i]
            if (levelRank(e.level) < minRank) continue
            if (normalizedTag != null && !e.tag.contains(normalizedTag, ignoreCase = true)) continue
            filtered.add(e)
            if (filtered.size >= clampedLimit) break
        }
        filtered.reverse()
        return filtered
    }

    internal fun parseFormattedLine(line: String, seq: Long): LogEntry? {
        // Format: "yyyy-MM-dd HH:mm:ss.SSS L/TAG: message"
        if (line.length < 28) return null
        if (line[4] != '-' || line[7] != '-' || line[10] != ' ' || line[23] != ' ') return null
        val levelChar = line[24]
        if (line[25] != '/') return null
        val colonIdx = line.indexOf(": ", 26)
        if (colonIdx <= 26) return null

        val time = line.substring(0, 23)
        val level = levelChar.uppercaseChar().toString()
        val tag = line.substring(26, colonIdx)
        val msg = line.substring(colonIdx + 2)
        return LogEntry(
            seq = seq,
            timestampMs = 0L,
            time = time,
            level = level,
            tag = tag,
            message = msg
        )
    }

    fun parseLevelRank(level: String?): Int {
        if (level.isNullOrBlank()) return 0
        return when (level.trim().uppercase(Locale.US)) {
            "V", "VERBOSE" -> 0
            "D", "DEBUG" -> 1
            "I", "INFO" -> 2
            "W", "WARN", "WARNING" -> 3
            "E", "ERROR", "F", "FATAL" -> 4
            else -> 0
        }
    }

    private fun levelRank(level: String): Int = when (level) {
        "V" -> 0
        "D" -> 1
        "I" -> 2
        "W" -> 3
        "E" -> 4
        else -> 2
    }

    // Timestamp formatting cache.
    //
    // record() is called for every log line during boot (BootProfiler marks,
    // native-lib load logs, etc.) and previously formatted two SimpleDateF
    // patterns per call on the caller's thread.  Cache the formatted second
    // (the millisecond suffix is appended numerically) so repeated lines
    // within the same second are a cheap array append.
    private class SecondPrefix(val second: Long, val prefix: String)

    @Volatile
    private var cachedSecond: SecondPrefix? = null

    private fun timestampFor(nowMs: Long): String {
        val second = nowMs / 1000L
        var cached = cachedSecond
        if (cached == null || cached.second != second) {
            val date = Date(second * 1000L)
            cached = SecondPrefix(second, timeFormat.get()!!.format(date))
            cachedSecond = cached
        }
        // cached.prefix is "yyyy-MM-dd HH:mm:ss.SSS" — replace the millisecond field.
        val prefix = cached.prefix
        val base = prefix.substring(0, prefix.length - 3)
        val millis = (nowMs % 1000L).toInt()
        return buildString(prefix.length) {
            append(base)
            if (millis < 100) append('0')
            if (millis < 10) append('0')
            append(millis)
        }
    }

    private fun record(level: String, tag: String, msg: String, tr: Throwable?) {
        val nowMs = System.currentTimeMillis()
        val timestamp = timestampFor(nowMs)
        val fullMsg = if (tr != null) "$msg\n${throwableToString(tr).trimEnd()}" else msg
        val entry = LogEntry(
            seq = seqCounter.incrementAndGet(),
            timestampMs = nowMs,
            time = timestamp,
            level = level,
            tag = tag,
            message = fullMsg,
            process = processName,
            pid = processPid
        )

        synchronized(ringLock) {
            if (ringBuffer.size >= RING_CAPACITY) {
                ringBuffer.removeFirst()
            }
            ringBuffer.addLast(entry)
        }

        if (logDir != null) {
            ensureWriterThread()
            val today = timestamp.substring(0, 10)
            val line = buildString(fullMsg.length + tag.length + 32) {
                append(timestamp)
                append(' ')
                append(level)
                append('/')
                append(tag)
                append(": ")
                append(fullMsg)
                append('\n')
            }
            // Non-blocking enqueue; if queue is saturated, drop an older disk write
            // rather than stalling UI, while never stranding a Flush waiter latch.
            val task = WriteTask.Line(today, line)
            if (!writeQueue.offer(task)) {
                val dropped = writeQueue.poll()
                if (dropped is WriteTask.Flush) {
                    val second = writeQueue.poll()
                    if (second is WriteTask.Flush) second.latch.countDown()
                    if (!writeQueue.offer(dropped)) {
                        dropped.latch.countDown()
                    }
                } else {
                    writeQueue.offer(task)
                }
            }
        }
    }

    private fun ensureWriterThread() {
        if (!writerStarted.compareAndSet(false, true)) return
        Thread({ writerLoop() }, "hoa-log-writer").apply {
            isDaemon = true
            priority = Thread.MIN_PRIORITY + 1
            start()
        }
    }

    private fun writerLoop() {
        var openDate: String? = null
        var openDir: File? = null
        var writer: BufferedWriter? = null
        val batch = ArrayList<WriteTask>(64)

        fun closeWriter() {
            try {
                writer?.flush()
                writer?.close()
            } catch (_: Exception) {
            }
            writer = null
            openDate = null
            openDir = null
        }

        while (true) {
            try {
                val first = writeQueue.take()
                batch.clear()
                batch.add(first)
                writeQueue.drainTo(batch, 63)

                var dirty = false
                for (task in batch) {
                    when (task) {
                        is WriteTask.Line -> {
                            val dir = logDir ?: continue
                            if (writer == null || openDate != task.dateKey || openDir != dir) {
                                closeWriter()
                                try {
                                    dir.mkdirs()
                                    val file = File(dir, "hoa_${task.dateKey}.log")
                                    writer = BufferedWriter(FileWriter(file, true), 8192)
                                    openDate = task.dateKey
                                    openDir = dir
                                } catch (_: Exception) {
                                    writer = null
                                }
                            }
                            try {
                                writer?.write(task.formattedLine)
                                dirty = true
                            } catch (_: Exception) {
                                closeWriter()
                            }
                        }
                        is WriteTask.CleanOld -> {
                            cleanOldLogs(task.dir)
                        }
                        is WriteTask.Flush -> {
                            try {
                                writer?.flush()
                            } catch (_: Exception) {
                            }
                            dirty = false
                            task.latch.countDown()
                        }
                    }
                }
                if (dirty) {
                    try {
                        writer?.flush()
                    } catch (_: Exception) {
                        closeWriter()
                    }
                }
            } catch (_: InterruptedException) {
                closeWriter()
                Thread.currentThread().interrupt()
                return
            } catch (_: Exception) {
                closeWriter()
            }
        }
    }

    private fun throwableToString(tr: Throwable): String {
        val sw = StringWriter()
        tr.printStackTrace(PrintWriter(sw))
        return sw.toString()
    }

    private fun cleanOldLogs(dir: File) {
        try {
            val cutoff = System.currentTimeMillis() - LOG_RETENTION_MS
            dir.listFiles()?.forEach { file ->
                if (file.isFile && file.lastModified() < cutoff) {
                    file.delete()
                }
            }
        } catch (_: Exception) {
        }
    }

    private inline fun safeAndroidLog(block: () -> Unit) {
        try {
            block()
        } catch (_: Throwable) {
            // Host JVM unit tests do not mock android.util.Log
        }
    }
}
