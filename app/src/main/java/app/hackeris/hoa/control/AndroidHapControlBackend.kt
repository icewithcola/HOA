package app.hackeris.hoa.control

import android.content.Context
import android.content.Intent
import app.hackeris.hoa.ProcessSlotManager
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.hap.HapBundleLoader
import app.hackeris.hoa.hap.HapInstaller
import app.hackeris.hoa.hap.HapParseException
import app.hackeris.hoa.hap.InstalledHap
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogCollector
import org.json.JSONArray
import org.json.JSONObject
import java.io.File

/**
 * Production [HapControlBackend] backed by [HapInstaller] and [ProcessSlotManager].
 */
class AndroidHapControlBackend(private val context: Context) : HapControlBackend {

    private val installer = HapInstaller(context)
    private val installLock = Any()

    override val maxSlots: Int
        get() = ProcessSlotManager.MAX_SLOTS

    override fun listHaps(): List<HapSummary> {
        val haps = installer.getInstalledHaps()
        val slotStatuses = ProcessSlotManager.getSlotStatus(context)
        return haps.map { toSummary(it, slotStatuses) }
    }

    override fun getHap(bundleName: String, moduleName: String?): List<HapSummary> {
        validateIdentifier(bundleName, "bundleName")
        if (moduleName != null && moduleName.isNotBlank()) {
            validateIdentifier(moduleName, "moduleName")
        }
        val matches = listHaps().filter { hap ->
            hap.bundleName == bundleName &&
                (moduleName.isNullOrBlank() || hap.moduleName == moduleName)
        }
        if (matches.isEmpty()) {
            val qualifier = if (moduleName.isNullOrBlank()) bundleName else "$bundleName/$moduleName"
            throw HapNotFoundException("HAP not found: $qualifier")
        }
        return matches
    }

    override fun installFromFile(
        file: File,
        launch: Boolean,
        moduleName: String?,
        abilityName: String?,
        forceStop: Boolean
    ): HapInstallResult {
        if (!file.exists()) {
            throw HapNotFoundException("HAP file not found: ${file.absolutePath}")
        }
        if (!file.isFile || !file.canRead() || file.length() <= 0L) {
            throw HapBadRequestException("HAP file is empty or unreadable: ${file.absolutePath}")
        }

        val installed: InstalledHap
        val stoppedSlots: List<Int>

        synchronized(installLock) {
            val loader = HapBundleLoader()
            var unwrappedTemp: File? = null
            try {
                val (previewConfig, effectivePath) = try {
                    Pair(loader.previewConfig(file.absolutePath), file.absolutePath)
                } catch (e: HapParseException) {
                    if (!loader.isAppPackage(file.absolutePath)) {
                        throw HapBadRequestException("Invalid HAP file: ${e.message}", e)
                    }
                    val hapTmpPath = loader.unwrapSingleHap(file.absolutePath)
                    unwrappedTemp = File(hapTmpPath)
                    Pair(loader.previewConfig(hapTmpPath), hapTmpPath)
                }

                stoppedSlots = if (forceStop && previewConfig.bundleName.isNotBlank()) {
                    ProcessSlotManager.stopBundle(context, previewConfig.bundleName)
                } else {
                    emptyList()
                }

                installed = installer.install(effectivePath)
                broadcastHapChanged()
            } finally {
                unwrappedTemp?.delete()
            }
        }

        val launchResult = if (launch) {
            launchHap(
                bundleName = installed.bundleName,
                moduleName = moduleName?.takeIf { it.isNotBlank() } ?: installed.moduleName,
                abilityName = abilityName?.takeIf { it.isNotBlank() } ?: installed.mainAbility,
                forceStop = false
            )
        } else {
            null
        }

        val slotStatuses = ProcessSlotManager.getSlotStatus(context)
        val summary = toSummary(installed, slotStatuses)
        return HapInstallResult(
            hap = summary,
            launched = launch,
            launch = launchResult,
            stoppedSlots = stoppedSlots
        )
    }

    override fun launchHap(
        bundleName: String,
        moduleName: String?,
        abilityName: String?,
        forceStop: Boolean
    ): HapLaunchResult {
        validateIdentifier(bundleName, "bundleName")
        if (moduleName != null && moduleName.isNotBlank()) {
            validateIdentifier(moduleName, "moduleName")
        }

        val installedModules = installer.getInstalledHaps().filter { it.bundleName == bundleName }
        if (installedModules.isEmpty()) {
            throw HapNotFoundException("Installed HAP not found: $bundleName")
        }

        val target = if (!moduleName.isNullOrBlank()) {
            installedModules.firstOrNull { it.moduleName == moduleName }
                ?: throw HapNotFoundException("Module not found: $bundleName/$moduleName")
        } else {
            installedModules.firstOrNull { it.moduleConfig.type == "entry" && it.mainAbility.isNotBlank() }
                ?: installedModules.firstOrNull { it.mainAbility.isNotBlank() }
                ?: installedModules.first()
        }

        val resolvedAbility = abilityName?.takeIf { it.isNotBlank() } ?: target.mainAbility
        if (resolvedAbility.isBlank()) {
            throw HapBadRequestException("No launchable ability found for $bundleName/${target.moduleName}")
        }

        val stoppedSlots = if (forceStop) {
            ProcessSlotManager.stopBundle(context, bundleName)
        } else {
            emptyList()
        }

        val slot = try {
            ProcessSlotManager.launchHap(context, target.bundleName, target.moduleName, resolvedAbility)
        } catch (e: Exception) {
            throw HapControlException(500, "Internal Server Error", "Failed to start ability: ${e.message}", e)
        }

        if (slot < 0) {
            throw HapSlotsFullException("All ${ProcessSlotManager.MAX_SLOTS} process slots are in use")
        }

        return HapLaunchResult(
            bundleName = target.bundleName,
            moduleName = target.moduleName,
            abilityName = resolvedAbility,
            slot = slot,
            stoppedSlots = stoppedSlots
        )
    }

    override fun stopBundle(bundleName: String): List<Int> {
        validateIdentifier(bundleName, "bundleName")
        return ProcessSlotManager.stopBundle(context, bundleName)
    }

    override fun stopSlot(slot: Int): Boolean {
        if (slot !in 0 until maxSlots) {
            throw HapBadRequestException("Invalid slot index: $slot (expected 0..${maxSlots - 1})")
        }
        return ProcessSlotManager.stopSlot(context, slot)
    }

    override fun stopAll(): List<Int> {
        return ProcessSlotManager.stopAll(context)
    }

    override fun uninstallHap(bundleName: String): List<Int> {
        validateIdentifier(bundleName, "bundleName")
        synchronized(installLock) {
            val exists = installer.getInstalledHaps().any { it.bundleName == bundleName }
            if (!exists) {
                throw HapNotFoundException("Installed HAP not found: $bundleName")
            }
            val stopped = ProcessSlotManager.stopBundle(context, bundleName)
            installer.uninstall(bundleName)
            broadcastHapChanged()
            return stopped
        }
    }

    override fun getSlots(): List<HapSlotInfo> {
        return ProcessSlotManager.getSlotStatus(context).map { s ->
            HapSlotInfo(
                slot = s.slot,
                state = s.state,
                pid = s.pid,
                bundleName = s.bundleName,
                moduleName = s.moduleName,
                contentDir = s.contentDir,
                uptimeMs = s.uptimeMs,
                rssKb = s.rssKb
            )
        }
    }

    override fun getDiagnostics(): JSONObject {
        val slots = getSlots()
        val slotsArr = JSONArray()
        for (s in slots) {
            val obj = JSONObject()
                .put("slot", s.slot)
                .put("state", s.state)
                .put("pid", s.pid ?: JSONObject.NULL)
                .put("bundleName", s.bundleName ?: JSONObject.NULL)
                .put("moduleName", s.moduleName ?: JSONObject.NULL)
                .put("uptimeMs", s.uptimeMs ?: JSONObject.NULL)
                .put("rssKb", s.rssKb ?: JSONObject.NULL)
            slotsArr.put(obj)
        }
        val hapDir = File(context.filesDir, "hap")
        return JSONObject()
            .put("bootTimings", BootProfiler.buildBootTimingsJson(context.filesDir))
            .put("nativeLibs", BootProfiler.buildNativeLibsJson(context.filesDir))
            .put("elfPatchCache", ElfPatchCache.collectAllStats(hapDir).toJson())
            .put("activeSlots", slots.count { it.state != "free" })
            .put("maxSlots", maxSlots)
            .put("slots", slotsArr)
    }

    override fun getBootTimings(bundleName: String?): JSONObject {
        if (!bundleName.isNullOrBlank()) {
            validateIdentifier(bundleName, "bundleName")
        }
        return BootProfiler.buildBootTimingsJson(context.filesDir, bundleName)
    }

    override fun getNativeLibs(): JSONObject {
        return BootProfiler.buildNativeLibsJson(context.filesDir)
    }

    override fun getLogs(level: String?, tag: String?, lines: Int): JSONObject {
        return LogCollector.buildLogsJson(level = level, tag = tag, lines = lines, includeFileTail = true)
    }

    override fun clearElfPatchCache(bundleName: String?, moduleName: String?): JSONObject {
        val hapDir = File(context.filesDir, "hap")
        val cleared = if (!bundleName.isNullOrBlank()) {
            validateIdentifier(bundleName, "bundleName")
            if (!moduleName.isNullOrBlank()) {
                validateIdentifier(moduleName, "moduleName")
                ElfPatchCache.invalidateModule(File(hapDir, "$bundleName.$moduleName"))
            } else {
                var count = 0
                hapDir.listFiles()
                    ?.filter { it.isDirectory && it.name.startsWith("$bundleName.") }
                    ?.forEach { count += ElfPatchCache.invalidateModule(it) }
                count
            }
        } else {
            ElfPatchCache.invalidateAll(hapDir)
        }
        return JSONObject()
            .put("cleared", cleared)
            .put("bundleName", bundleName ?: JSONObject.NULL)
            .put("moduleName", moduleName ?: JSONObject.NULL)
    }

    private fun toSummary(hap: InstalledHap, slotStatuses: List<ProcessSlotManager.SlotStatus>): HapSummary {
        val label = try {
            HapBundleLoader.resolveLabel(hap.contentDir, hap.moduleConfig).ifBlank { hap.bundleName }
        } catch (_: Exception) {
            hap.bundleName
        }
        val runningSlots = slotStatuses
            .filter { it.state != "free" && it.bundleName == hap.bundleName && it.moduleName == hap.moduleName }
            .map { it.slot }
            .sorted()

        return HapSummary(
            bundleName = hap.bundleName,
            moduleName = hap.moduleName,
            mainAbility = hap.mainAbility,
            label = label,
            versionName = hap.moduleConfig.versionName,
            versionCode = hap.moduleConfig.versionCode,
            type = hap.moduleConfig.type,
            abilities = hap.moduleConfig.abilities.map {
                HapAbilityInfo(
                    name = it.name,
                    type = it.type,
                    launchType = it.launchType,
                    exported = it.exported
                )
            },
            pages = hap.moduleConfig.pages,
            runningSlots = runningSlots
        )
    }

    private fun broadcastHapChanged() {
        context.sendBroadcast(Intent(ACTION_HAP_INSTALLED).setPackage(context.packageName))
    }

    private fun validateIdentifier(value: String, fieldName: String) {
        if (value.isBlank() || value.contains('/') || value.contains('\\') || value.contains("..")) {
            throw HapBadRequestException("Invalid $fieldName: $value")
        }
    }
}
