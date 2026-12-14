package app.hackeris.hoa.logging

import android.content.Context
import android.content.Intent
import android.util.Log
import androidx.core.content.FileProvider
import app.hackeris.hoa.ProcessSlotManager
import app.hackeris.hoa.hap.ElfPatchCache
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

object LogCollector {

    private const val TAG = "HOA.LogCollector"

    /**
     * Queries recent logs with optional minimum [level] (V/D/I/W/E),
     * case-insensitive [tag] substring filter, and [lines] limit.
     *
     * When [includeFileTail] is true and a log file exists on disk, tails the
     * latest log file (which aggregates logs across both main and `:hap0`-`:hap9`
     * processes) after flushing the async writer; otherwise queries the
     * in-memory ring buffer directly.
     */
    fun queryRecentLogs(
        level: String? = null,
        tag: String? = null,
        lines: Int = 200,
        includeFileTail: Boolean = true
    ): List<LogWriter.LogEntry> {
        val clamped = lines.coerceIn(1, 2000)
        if (includeFileTail) {
            LogWriter.flush(500L)
            val latestFile = LogWriter.getLogFiles().firstOrNull()
            if (latestFile != null && latestFile.length() > 0L) {
                val fromFile = LogWriter.tailLogFile(
                    file = latestFile,
                    minLevel = level,
                    tagFilter = tag,
                    limit = clamped
                )
                if (fromFile.isNotEmpty()) {
                    return fromFile
                }
            }
        }
        return LogWriter.getRecentEntries(minLevel = level, tagFilter = tag, limit = clamped)
    }

    fun formatEntries(entries: List<LogWriter.LogEntry>): String {
        if (entries.isEmpty()) return "(no matching log entries)"
        return entries.joinToString("\n") { it.formatLine() }
    }

    fun buildLogsJson(
        level: String? = null,
        tag: String? = null,
        lines: Int = 200,
        includeFileTail: Boolean = true
    ): JSONObject {
        val entries = queryRecentLogs(level, tag, lines, includeFileTail)
        val arr = JSONArray()
        for (e in entries) arr.put(e.toJson())
        return JSONObject()
            .put("count", entries.size)
            .put("level", level ?: "ALL")
            .put("tag", tag ?: "")
            .put("limit", lines.coerceIn(1, 2000))
            .put("entries", arr)
    }

    /**
     * Builds a concise, human-readable diagnostic bundle suitable for one-tap
     * clipboard copy in Settings / DevTest / HapDetail.
     */
    fun buildDiagnosticText(
        context: Context,
        bundleName: String? = null,
        moduleName: String? = null,
        maxLogLines: Int = 80
    ): String = buildString {
        append("=== HOA Diagnostic Report ===\n")
        val ts = SimpleDateFormat("yyyy-MM-dd HH:mm:ss", Locale.US).format(Date())
        append("Generated: ").append(ts).append('\n')

        val slots = ProcessSlotManager.getSlotStatus(context)
        val activeSlots = slots.filter { it.state != "free" }
        append("\n[Process Slots] active=${activeSlots.size}/${ProcessSlotManager.MAX_SLOTS}\n")
        if (activeSlots.isEmpty()) {
            append("  (none active)\n")
        } else {
            for (s in activeSlots) {
                append("  • :hap").append(s.slot)
                    .append(" [").append(s.state).append("]")
                if (s.pid != null) append(" pid=").append(s.pid)
                if (s.bundleName != null) append(" ").append(s.bundleName).append("/").append(s.moduleName ?: "?")
                if (s.rssKb != null) append(" rss=").append("%.1fMB".format(s.rssKb / 1024.0))
                if (s.uptimeMs != null) append(" up=").append(formatDurationMs(s.uptimeMs))
                append('\n')
            }
        }

        val mainBoot = BootProfiler.snapshot().takeIf { !it.isHapProcess && it.phases.isNotEmpty() }
            ?: BootProfiler.loadLastMainBoot(context.filesDir)
        if (mainBoot != null) {
            append("\n[Main Process Boot]\n")
            append(mainBoot.formatSummary()).append('\n')
        }

        val hapBoot = BootProfiler.loadLastHapBoot(context.filesDir, bundleName, moduleName)
        if (hapBoot != null) {
            append("\n[Last HAP Boot]\n")
            append(hapBoot.formatSummary()).append('\n')
        }

        val cacheStats = ElfPatchCache.collectAllStats(File(context.filesDir, "hap"))
        append("\n[ELF Patch Cache] cachedModules=${cacheStats.cachedModules}/${cacheStats.totalModulesWithSo}")
        append(", cachedSo=${cacheStats.totalCachedSoFiles}\n")

        val recentLogs = queryRecentLogs(level = null, tag = null, lines = maxLogLines, includeFileTail = true)
        append("\n[Recent Logs (${recentLogs.size})]\n")
        append(formatEntries(recentLogs))
        append('\n')
    }

    fun export(
        context: Context,
        onComplete: (exportPath: String) -> Unit,
        onError: (String) -> Unit
    ) {
        Thread({
            try {
                LogWriter.flush(1500L)
                val zipFile = createExportZip(context)
                val exportFile = copyToLogsDir(context, zipFile)
                LogWriter.i(TAG, "Logs exported: ${exportFile.absolutePath}")
                onComplete(exportFile.absolutePath)
            } catch (e: Exception) {
                try {
                    Log.e(TAG, "Failed to export logs", e)
                } catch (_: Throwable) {
                }
                onError(e.message ?: "Unknown error")
            }
        }, "hoa-log-export").start()
    }

    fun share(context: Context, zipPath: String) {
        val zipFile = File(zipPath)
        if (!zipFile.exists()) return

        // Copy to internal filesDir for FileProvider if needed
        val shareDir = File(context.filesDir, "shared_logs")
        shareDir.mkdirs()
        val sharedFile = File(shareDir, zipFile.name)
        if (sharedFile.absolutePath != zipFile.absolutePath) {
            zipFile.copyTo(sharedFile, overwrite = true)
        }

        try {
            val uri = FileProvider.getUriForFile(
                context,
                "${context.packageName}.logprovider",
                sharedFile
            )
            val intent = Intent(Intent.ACTION_SEND).apply {
                type = "application/zip"
                putExtra(Intent.EXTRA_STREAM, uri)
                addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
            }
            context.startActivity(
                Intent.createChooser(intent, "Share HOA Logs")
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            )
        } catch (e: IllegalArgumentException) {
            LogWriter.w(TAG, "FileProvider failed", e)
            val intent = Intent(Intent.ACTION_SEND).apply {
                type = "application/zip"
                putExtra(Intent.EXTRA_TEXT, "Logs saved to: ${zipFile.absolutePath}")
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)
            }
            context.startActivity(Intent.createChooser(intent, "Share HOA Logs"))
        }
    }

    private fun createExportZip(context: Context): File {
        val ts = SimpleDateFormat("yyyyMMdd_HHmmss", Locale.US).format(Date())
        val zipFile = File(context.cacheDir, "hoa_logs_$ts.zip")

        ZipOutputStream(FileOutputStream(zipFile)).use { zos ->
            for (logFile in LogWriter.getLogFiles()) {
                zos.putNextEntry(ZipEntry("app/${logFile.name}"))
                logFile.inputStream().use { it.copyTo(zos) }
                zos.closeEntry()
            }

            // Include structured boot & native diagnostics snapshot
            val diagJson = JSONObject()
                .put("bootTimings", BootProfiler.buildBootTimingsJson(context.filesDir))
                .put("nativeLibs", BootProfiler.buildNativeLibsJson(context.filesDir))
                .put("elfPatchCache", ElfPatchCache.collectAllStats(File(context.filesDir, "hap")).toJson())
            zos.putNextEntry(ZipEntry("diagnostics.json"))
            zos.write(diagJson.toString(2).toByteArray(Charsets.UTF_8))
            zos.closeEntry()

            zos.putNextEntry(ZipEntry("logcat.txt"))
            val logcat = captureLogcat()
            zos.write(logcat.toByteArray(Charsets.UTF_8))
            zos.closeEntry()
        }

        return zipFile
    }

    private fun copyToLogsDir(context: Context, zipFile: File): File {
        val logDir = LogWriter.getLogDir()
        if (logDir != null) {
            return File(logDir, zipFile.name).also { zipFile.copyTo(it, overwrite = true) }
        }
        val fallback = File(context.filesDir, "shared_logs")
        fallback.mkdirs()
        return File(fallback, zipFile.name).also { zipFile.copyTo(it, overwrite = true) }
    }

    private fun captureLogcat(): String {
        return try {
            val process = Runtime.getRuntime().exec(
                arrayOf("logcat", "-d", "-v", "threadtime", "*:V")
            )
            val out = process.inputStream.bufferedReader().readText()
            val err = process.errorStream.bufferedReader().readText()
            process.waitFor()
            if (out.isNotEmpty()) out else "(logcat empty; stderr: $err)"
        } catch (e: Exception) {
            "(logcat failed: ${e.message})"
        }
    }

    private fun formatDurationMs(ms: Long): String {
        val secs = ms / 1000L
        return when {
            secs >= 3600 -> "${secs / 3600}h${(secs % 3600) / 60}m"
            secs >= 60 -> "${secs / 60}m${secs % 60}s"
            else -> "${secs}s"
        }
    }
}
