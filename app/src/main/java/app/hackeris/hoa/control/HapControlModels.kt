package app.hackeris.hoa.control

import org.json.JSONArray
import org.json.JSONObject
import java.io.File

const val DEFAULT_HAP_CONTROL_PORT = 8712
const val ACTION_HAP_INSTALLED = "app.hackeris.hoa.HAP_INSTALLED"

data class HapAbilityInfo(
    val name: String,
    val type: String,
    val launchType: String,
    val exported: Boolean
)

data class HapSummary(
    val bundleName: String,
    val moduleName: String,
    val mainAbility: String,
    val label: String,
    val versionName: String,
    val versionCode: Int,
    val type: String,
    val abilities: List<HapAbilityInfo>,
    val pages: List<String>,
    val runningSlots: List<Int> = emptyList()
)

data class HapSlotInfo(
    val slot: Int,
    val state: String,
    val pid: Int? = null,
    val bundleName: String? = null,
    val moduleName: String? = null,
    val contentDir: String? = null,
    val uptimeMs: Long? = null,
    val rssKb: Long? = null
)

data class HapLaunchResult(
    val bundleName: String,
    val moduleName: String,
    val abilityName: String,
    val slot: Int,
    val stoppedSlots: List<Int> = emptyList()
)

data class HapInstallResult(
    val hap: HapSummary,
    val launched: Boolean = false,
    val launch: HapLaunchResult? = null,
    val stoppedSlots: List<Int> = emptyList()
)

open class HapControlException(
    val statusCode: Int,
    val statusText: String,
    override val message: String,
    cause: Throwable? = null
) : RuntimeException(message, cause)

class HapBadRequestException(
    message: String,
    cause: Throwable? = null
) : HapControlException(400, "Bad Request", message, cause)

class HapNotFoundException(
    message: String
) : HapControlException(404, "Not Found", message)

class HapSlotsFullException(
    message: String
) : HapControlException(503, "Service Unavailable", message)

/**
 * Abstraction over Android HAP installation, slot management, and launching,
 * allowing [HapCommandHandler] and [HapControlServer] to be unit-tested on the JVM.
 */
interface HapControlBackend {
    val maxSlots: Int get() = 10

    fun listHaps(): List<HapSummary>

    fun getHap(bundleName: String, moduleName: String? = null): List<HapSummary>

    fun installFromFile(
        file: File,
        launch: Boolean = false,
        moduleName: String? = null,
        abilityName: String? = null,
        forceStop: Boolean = true
    ): HapInstallResult

    fun launchHap(
        bundleName: String,
        moduleName: String? = null,
        abilityName: String? = null,
        forceStop: Boolean = false
    ): HapLaunchResult

    fun stopBundle(bundleName: String): List<Int>

    fun stopSlot(slot: Int): Boolean

    fun stopAll(): List<Int>

    fun uninstallHap(bundleName: String): List<Int>

    fun getSlots(): List<HapSlotInfo>

    fun getDiagnostics(): JSONObject {
        val slots = getSlots()
        return JSONObject()
            .put("bootTimings", getBootTimings(null))
            .put("nativeLibs", getNativeLibs())
            .put("activeSlots", slots.count { it.state != "free" })
            .put("maxSlots", maxSlots)
    }

    fun getBootTimings(bundleName: String? = null): JSONObject {
        return JSONObject()
            .put("mainProcess", JSONObject.NULL)
            .put("lastHapLaunch", JSONObject.NULL)
            .put("recentHapLaunches", JSONArray())
    }

    fun getNativeLibs(): JSONObject {
        return JSONObject()
            .put("loadedCount", 0)
            .put("failedCount", 0)
            .put("loaded", JSONArray())
            .put("failed", JSONArray())
    }

    fun getLogs(level: String? = null, tag: String? = null, lines: Int = 200): JSONObject {
        return JSONObject()
            .put("count", 0)
            .put("level", level ?: "ALL")
            .put("tag", tag ?: "")
            .put("limit", lines.coerceIn(1, 2000))
            .put("entries", JSONArray())
    }

    fun clearElfPatchCache(bundleName: String? = null, moduleName: String? = null): JSONObject {
        return JSONObject()
            .put("cleared", 0)
            .put("bundleName", bundleName ?: JSONObject.NULL)
            .put("moduleName", moduleName ?: JSONObject.NULL)
    }
}
