package app.hackeris.hoa

import android.content.Context
import android.content.Intent
import android.os.Process
import java.io.File

object ProcessSlotManager {

    const val MAX_SLOTS = 10

    /** Allocate a slot and start HoaAbilityActivity{N}.  Shared by shortcut,
     *  list-click, and DevTest launch paths.  Returns the slot number, or
     *  -1 if all slots are occupied. */
    fun launchHap(context: Context,
                  bundleName: String,
                  moduleName: String,
                  abilityName: String): Int {
        val fullModuleName = "$bundleName.$moduleName"
        val contentDir = File(context.filesDir, "hap/$fullModuleName").absolutePath
        val slot = allocateSlot(context, contentDir)
        if (slot < 0) return -1
        val forward = Intent().apply {
            setClassName(context.packageName,
                "${context.packageName}.HoaAbilityActivity$slot")
            putExtra("BUNDLE_NAME", bundleName)
            putExtra("MODULE_NAME", moduleName)
            putExtra("ABILITY_NAME", abilityName)
            putExtra("PROCESS_SLOT", slot)
            addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or
                     Intent.FLAG_ACTIVITY_NEW_DOCUMENT or
                     Intent.FLAG_ACTIVITY_MULTIPLE_TASK)
        }
        context.startActivity(forward)
        return slot
    }

    data class SlotStatus(
        val slot: Int,
        val state: String, // "free", "reserved", "running"
        val pid: Int? = null,
        val bundleName: String? = null,
        val moduleName: String? = null,
        val contentDir: String? = null,
        val startedAtMs: Long? = null,
        val uptimeMs: Long? = null,
        val rssKb: Long? = null
    )

    private const val SLOT_PREFIX = "hap_slot_"
    private const val RESERVED_PREFIX = "RESERVED|"
    private const val RESERVATION_TIMEOUT_MS = 30_000L
    private const val SEPARATOR = "||"

    @Synchronized
    fun allocateSlot(context: Context, contentDir: String? = null): Int {
        val dir = slotDir(context)
        dir.mkdirs()

        for (i in 0 until MAX_SLOTS) {
            val lockFile = File(dir, "$SLOT_PREFIX$i")
            val content = lockFile.takeIf { it.exists() }?.readText() ?: ""
            if (content.isEmpty() || isStale(content)) {
                val data = RESERVED_PREFIX + System.currentTimeMillis() +
                    if (contentDir != null) SEPARATOR + contentDir else ""
                lockFile.writeText(data)
                return i
            }
        }
        return -1
    }

    fun claimSlot(context: Context, slot: Int, contentDir: String? = null) {
        val dir = slotDir(context)
        dir.mkdirs()
        val lockFile = File(dir, "$SLOT_PREFIX$slot")
        val pidAndTs = "${Process.myPid()}@${System.currentTimeMillis()}"
        val data = if (contentDir != null) "$pidAndTs$SEPARATOR$contentDir" else pidAndTs
        lockFile.writeText(data)
    }

    fun releaseSlot(context: Context, slot: Int) {
        File(slotDir(context), "$SLOT_PREFIX$slot").delete()
    }

    /**
     * Returns the contentDir (HAP module directory) for the given slot,
     * or null if the slot is not allocated / has no contentDir info.
     * Works for both RESERVED (pre-claim) and claimed slots.
     */
    fun getContentDir(context: Context, slot: Int): String? {
        val lockFile = File(slotDir(context), "$SLOT_PREFIX$slot")
        if (!lockFile.exists()) return null
        val content = lockFile.readText()
        if (content.isEmpty()) return null
        val sepIdx = content.indexOf(SEPARATOR)
        if (sepIdx < 0) return null
        return content.substring(sepIdx + SEPARATOR.length)
    }

    private fun parseBundleAndModule(contentDir: String?): Pair<String?, String?> {
        if (contentDir.isNullOrBlank()) return Pair(null, null)
        val dirName = File(contentDir).name
        val dotIndex = dirName.lastIndexOf('.')
        if (dotIndex <= 0 || dotIndex >= dirName.length - 1) return Pair(null, null)
        return Pair(dirName.substring(0, dotIndex), dirName.substring(dotIndex + 1))
    }

    private fun parsePidAndTimestamp(head: String): Pair<Int?, Long?> {
        val atIdx = head.indexOf('@')
        return if (atIdx > 0) {
            Pair(
                head.substring(0, atIdx).toIntOrNull(),
                head.substring(atIdx + 1).toLongOrNull()
            )
        } else {
            Pair(head.toIntOrNull(), null)
        }
    }

    fun getSlotStatus(context: Context): List<SlotStatus> {
        val dir = slotDir(context)
        val nowMs = System.currentTimeMillis()
        val result = ArrayList<SlotStatus>(MAX_SLOTS)
        for (i in 0 until MAX_SLOTS) {
            val lockFile = File(dir, "$SLOT_PREFIX$i")
            val content = if (lockFile.exists()) lockFile.readText() else ""
            if (content.isBlank() || isStale(content)) {
                result.add(SlotStatus(slot = i, state = "free"))
                continue
            }
            val sepIdx = content.indexOf(SEPARATOR)
            val contentDir = if (sepIdx >= 0) content.substring(sepIdx + SEPARATOR.length).ifBlank { null } else null
            val (bundle, module) = parseBundleAndModule(contentDir)
            if (content.startsWith(RESERVED_PREFIX)) {
                val reservedAt = content.removePrefix(RESERVED_PREFIX).takeWhile { it != '|' }.toLongOrNull()
                val uptime = if (reservedAt != null && reservedAt > 0L) (nowMs - reservedAt).coerceAtLeast(0L) else null
                result.add(
                    SlotStatus(
                        slot = i,
                        state = "reserved",
                        pid = null,
                        bundleName = bundle,
                        moduleName = module,
                        contentDir = contentDir,
                        startedAtMs = reservedAt,
                        uptimeMs = uptime,
                        rssKb = null
                    )
                )
            } else {
                val head = content.substringBefore(SEPARATOR)
                val (pid, parsedTs) = parsePidAndTimestamp(head)
                val startedAt = parsedTs ?: lockFile.lastModified().takeIf { it > 0L }
                val uptime = if (startedAt != null && startedAt > 0L) (nowMs - startedAt).coerceAtLeast(0L) else null
                val rssKb = if (pid != null && pid > 0) readProcessRssKb(pid) else null
                result.add(
                    SlotStatus(
                        slot = i,
                        state = "running",
                        pid = pid,
                        bundleName = bundle,
                        moduleName = module,
                        contentDir = contentDir,
                        startedAtMs = startedAt,
                        uptimeMs = uptime,
                        rssKb = rssKb
                    )
                )
            }
        }
        return result
    }

    fun stopSlot(context: Context, slot: Int): Boolean {
        val pidToWait: Int
        synchronized(this) {
            pidToWait = stopSlotLocked(context, slot)
        }
        // Wait for the process to die *outside* the monitor so a 300 ms poll
        // never blocks slot allocation or the UI thread.
        if (pidToWait > 0) waitForDeath(listOf(pidToWait))
        return pidToWait != NO_SUCH_SLOT
    }

    /** Signals the slot's process and clears its lock file.  Must be called
     *  with the ProcessSlotManager monitor held.  Returns the pid to wait for,
     *  0 when there is nothing to wait for, or NO_SUCH_SLOT when the slot was
     *  already free. */
    private fun stopSlotLocked(context: Context, slot: Int): Int {
        if (slot !in 0 until MAX_SLOTS) return NO_SUCH_SLOT
        val lockFile = File(slotDir(context), "$SLOT_PREFIX$slot")
        if (!lockFile.exists()) return NO_SUCH_SLOT
        val content = try {
            lockFile.readText()
        } catch (_: Exception) {
            ""
        }
        var pidToWait = 0
        if (content.isNotBlank() && !content.startsWith(RESERVED_PREFIX)) {
            val (pid, _) = parsePidAndTimestamp(content.substringBefore(SEPARATOR))
            if (pid != null && pid > 0 && pid != Process.myPid() && isProcessAlive(pid)) {
                Process.killProcess(pid)
                pidToWait = pid
            }
        }
        lockFile.delete()
        return pidToWait
    }

    private const val NO_SUCH_SLOT = -1

    /** Result of the locked phase of a stop: slots that were signalled and the
     *  pids whose death we should wait for outside the monitor. */
    private class StopBatch {
        val stopped = ArrayList<Int>()
        val waiting = ArrayList<Int>()
    }

    @Synchronized
    private fun signalSlotsLocked(context: Context, bundleName: String?): StopBatch {
        val batch = StopBatch()
        for (status in getSlotStatus(context)) {
            if (status.state == "free") continue
            if (bundleName != null && status.bundleName != bundleName) continue
            val pid = stopSlotLocked(context, status.slot)
            if (pid == NO_SUCH_SLOT) continue
            batch.stopped.add(status.slot)
            if (pid > 0) batch.waiting.add(pid)
        }
        return batch
    }

    /** Wait for already-signalled pids to disappear.  Must be called without
     *  the ProcessSlotManager monitor held. */
    private fun waitForDeath(pids: List<Int>) {
        if (pids.isEmpty()) return
        val deadline = System.currentTimeMillis() + 300L * pids.size
        for (pid in pids) {
            while (isProcessAlive(pid) && System.currentTimeMillis() < deadline) {
                try {
                    Thread.sleep(20L)
                } catch (_: InterruptedException) {
                    Thread.currentThread().interrupt()
                    return
                }
            }
        }
    }

    fun stopBundle(context: Context, bundleName: String): List<Int> {
        val batch = signalSlotsLocked(context, bundleName)
        waitForDeath(batch.waiting)
        return batch.stopped.sorted()
    }

    fun stopAll(context: Context): List<Int> {
        val batch = signalSlotsLocked(context, null)
        waitForDeath(batch.waiting)
        return batch.stopped.sorted()
    }

    internal fun readProcessRssKb(pid: Int): Long? {
        if (pid <= 0) return null
        return try {
            val statusFile = File("/proc/$pid/status")
            if (!statusFile.isFile) return null
            statusFile.useLines { lines ->
                for (line in lines) {
                    if (line.startsWith("VmRSS:")) {
                        val value = line.removePrefix("VmRSS:").trim().takeWhile { it.isDigit() }
                        return value.toLongOrNull()
                    }
                }
            }
            null
        } catch (_: Exception) {
            null
        }
    }

    private fun isStale(content: String): Boolean {
        if (content.startsWith(RESERVED_PREFIX)) {
            val ts = content.removePrefix(RESERVED_PREFIX).takeWhile { it != '|' }.toLongOrNull() ?: 0
            return System.currentTimeMillis() - ts > RESERVATION_TIMEOUT_MS
        }
        val (pid, _) = parsePidAndTimestamp(content.substringBefore(SEPARATOR))
        return !isProcessAlive(pid ?: 0)
    }

    private fun isProcessAlive(pid: Int): Boolean {
        if (pid <= 0) return false
        return try {
            File("/proc/$pid").exists()
        } catch (_: Exception) {
            false
        }
    }

    private fun slotDir(context: Context): File {
        return File(context.filesDir, "process_slots")
    }
}
