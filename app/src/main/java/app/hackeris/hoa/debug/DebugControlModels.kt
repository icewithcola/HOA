package app.hackeris.hoa.debug

import kotlinx.serialization.Serializable

@Serializable
data class DebugSlotAgentInfo(
    val slot: Int,
    val state: String,
    val pid: Int? = null,
    val bundleName: String? = null,
    val moduleName: String? = null,
    val agentAvailable: Boolean = false,
    val foreground: Boolean = false
)

data class DebugTreeResult(
    val slot: Int,
    val tree: String,
    val nodeCount: Int = 0,
    val maxDepth: Int = 0,
    val elapsedMs: Long = 0L,
    val bundleName: String? = null,
    val moduleName: String? = null,
    val abilityName: String? = null,
    val pageUrl: String? = null
)

data class DebugScreenshotResult(
    val slot: Int,
    val png: ByteArray,
    val width: Int,
    val height: Int,
    val elapsedMs: Long = 0L,
    val bundleName: String? = null,
    val moduleName: String? = null,
    val abilityName: String? = null
)

data class DebugTreeOptions(
    val maxDepth: Int = 64,
    val includeInvisible: Boolean = false,
    val includeAttrs: Boolean = false,
    val fast: Boolean = false
)

open class DebugControlException(
    val statusCode: Int,
    val statusText: String,
    override val message: String,
    cause: Throwable? = null
) : RuntimeException(message, cause)

class DebugBadRequestException(message: String, cause: Throwable? = null) :
    DebugControlException(400, "Bad Request", message, cause)

class DebugNotFoundException(message: String) : DebugControlException(404, "Not Found", message)

class DebugServiceUnavailableException(message: String, cause: Throwable? = null) :
    DebugControlException(503, "Service Unavailable", message, cause)

/**
 * Abstraction over the cross-process HAP debug agents, allowing
 * the HTTP handler and server to be unit-tested on the JVM.
 */
interface DebugControlBackend {
    fun listSlots(): List<DebugSlotAgentInfo>
    fun dumpTree(slot: Int?, options: DebugTreeOptions): DebugTreeResult
    fun screenshot(slot: Int?): DebugScreenshotResult
    fun isAgentReachable(slot: Int): Boolean = true
}
