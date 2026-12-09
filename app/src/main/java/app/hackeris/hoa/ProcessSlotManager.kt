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
        val contentDir: String? = null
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
            if (content.isEmpty()) {
                val data = RESERVED_PREFIX + System.currentTimeMillis() +
                    if (contentDir != null) SEPARATOR + contentDir else ""
                lockFile.writeText(data)
                return i
            }
            if (isStale(content)) {
                val data = RESERVED_PREFIX + System.currentTimeMillis() +
                    if (contentDir != null) SEPARATOR + contentDir else ""
                lockFile.writeText(data)
                return i
            }
        }
        return -1
    }

    fun claimSlot(context: Context, slot: Int, contentDir: String? = null) {
        val lockFile = File(slotDir(context), "$SLOT_PREFIX$slot")
        val pid = Process.myPid().toString()
        val data = if (contentDir != null) "$pid$SEPARATOR$contentDir" else pid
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

    fun getSlotStatus(context: Context): List<SlotStatus> {
        val dir = slotDir(context)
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
                result.add(
                    SlotStatus(
                        slot = i,
                        state = "reserved",
                        pid = null,
                        bundleName = bundle,
                        moduleName = module,
                        contentDir = contentDir
                    )
                )
            } else {
                val pid = content.substringBefore(SEPARATOR).toIntOrNull()
                result.add(
                    SlotStatus(
                        slot = i,
                        state = "running",
                        pid = pid,
                        bundleName = bundle,
                        moduleName = module,
                        contentDir = contentDir
                    )
                )
            }
        }
        return result
    }

    @Synchronized
    fun stopSlot(context: Context, slot: Int): Boolean {
        if (slot !in 0 until MAX_SLOTS) return false
        val lockFile = File(slotDir(context), "$SLOT_PREFIX$slot")
        if (!lockFile.exists()) return false
        val content = try {
            lockFile.readText()
        } catch (_: Exception) {
            ""
        }
        if (content.isNotBlank() && !content.startsWith(RESERVED_PREFIX)) {
            val pid = content.substringBefore(SEPARATOR).toIntOrNull()
            if (pid != null && pid > 0 && pid != Process.myPid() && isProcessAlive(pid)) {
                Process.killProcess(pid)
                val deadline = System.currentTimeMillis() + 300L
                while (isProcessAlive(pid) && System.currentTimeMillis() < deadline) {
                    try {
                        Thread.sleep(20L)
                    } catch (_: InterruptedException) {
                        Thread.currentThread().interrupt()
                        break
                    }
                }
            }
        }
        lockFile.delete()
        return true
    }

    @Synchronized
    fun stopBundle(context: Context, bundleName: String): List<Int> {
        val stopped = ArrayList<Int>()
        for (status in getSlotStatus(context)) {
            if (status.state != "free" && status.bundleName == bundleName) {
                if (stopSlot(context, status.slot)) {
                    stopped.add(status.slot)
                }
            }
        }
        return stopped.sorted()
    }

    @Synchronized
    fun stopAll(context: Context): List<Int> {
        val stopped = ArrayList<Int>()
        for (status in getSlotStatus(context)) {
            if (status.state != "free") {
                if (stopSlot(context, status.slot)) {
                    stopped.add(status.slot)
                }
            }
        }
        return stopped.sorted()
    }

    private fun isStale(content: String): Boolean {
        if (content.startsWith(RESERVED_PREFIX)) {
            val ts = content.removePrefix(RESERVED_PREFIX).takeWhile { it != '|' }.toLongOrNull() ?: 0
            return System.currentTimeMillis() - ts > RESERVATION_TIMEOUT_MS
        }
        val pidPart = content.substringBefore(SEPARATOR)
        val pid = pidPart.toIntOrNull() ?: 0
        return !isProcessAlive(pid)
    }

    private fun isProcessAlive(pid: Int): Boolean {
        if (pid <= 0) return false
        return try {
            File("/proc/$pid").exists()
        } catch (e: Exception) {
            false
        }
    }

    private fun slotDir(context: Context): File {
        return File(context.filesDir, "process_slots")
    }
}
