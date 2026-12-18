package app.hackeris.hoa.control

import kotlinx.serialization.Serializable
import kotlinx.serialization.json.*
import java.io.File

const val ACTION_HAP_INSTALLED = "app.hackeris.hoa.HAP_INSTALLED"

@Serializable
data class HapAbilityInfo(
    val name: String,
    val type: String,
    val launchType: String,
    val exported: Boolean
)

@Serializable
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

@Serializable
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

@Serializable
data class HapLaunchResult(
    val bundleName: String,
    val moduleName: String,
    val abilityName: String,
    val slot: Int,
    val stoppedSlots: List<Int> = emptyList()
)

@Serializable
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
 * allowing [HapCommandHandler] and [HoaControlServer] to be unit-tested on the JVM.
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

    fun getDiagnostics(): JsonObject {
        val slots = getSlots()
        return buildJsonObject {
            put("bootTimings", getBootTimings(null))
            put("nativeLibs", getNativeLibs())
            put("activeSlots", slots.count { it.state != "free" })
            put("maxSlots", maxSlots)
        }
    }

    fun getBootTimings(bundleName: String? = null): JsonObject {
        return buildJsonObject {
            put("mainProcess", JsonNull)
            put("lastHapLaunch", JsonNull)
            put("recentHapLaunches", JsonArray(emptyList()))
        }
    }

    fun getNativeLibs(): JsonObject {
        return buildJsonObject {
            put("loadedCount", 0)
            put("failedCount", 0)
            put("loaded", JsonArray(emptyList()))
            put("failed", JsonArray(emptyList()))
        }
    }

    fun getLogs(level: String? = null, tag: String? = null, lines: Int = 200): JsonObject {
        return buildJsonObject {
            put("count", 0)
            put("level", level ?: "ALL")
            put("tag", tag ?: "")
            put("limit", lines.coerceIn(1, 2000))
            put("entries", JsonArray(emptyList()))
        }
    }

    fun clearElfPatchCache(bundleName: String? = null, moduleName: String? = null): JsonObject {
        return buildJsonObject {
            put("cleared", 0)
            put("bundleName", bundleName)
            put("moduleName", moduleName)
        }
    }
}
