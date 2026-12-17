package app.hackeris.hoa.debug

import org.json.JSONArray
import org.json.JSONObject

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
 * [DebugCommandHandler] and [DebugControlServer] to be unit-tested on the JVM.
 */
interface DebugControlBackend {
    fun listSlots(): List<DebugSlotAgentInfo>
    fun dumpTree(slot: Int?, options: DebugTreeOptions): DebugTreeResult
    fun screenshot(slot: Int?): DebugScreenshotResult
    fun isAgentReachable(slot: Int): Boolean = true
}

fun debugOkJson(cmd: String, data: Any?): JSONObject {
    val root = JSONObject().put("ok", true).put("cmd", cmd)
    if (data != null) root.put("data", data)
    return root
}

fun debugErrorJson(msg: String): JSONObject = JSONObject().put("ok", false).put("error", msg)

fun DebugSlotAgentInfo.toJson(): JSONObject = JSONObject()
    .put("slot", slot)
    .put("state", state)
    .put("pid", pid ?: JSONObject.NULL)
    .put("bundleName", bundleName ?: JSONObject.NULL)
    .put("moduleName", moduleName ?: JSONObject.NULL)
    .put("agentAvailable", agentAvailable)
    .put("foreground", foreground)

fun List<DebugSlotAgentInfo>.toJsonArray(): JSONArray {
    val arr = JSONArray()
    for (s in this) arr.put(s.toJson())
    return arr
}
