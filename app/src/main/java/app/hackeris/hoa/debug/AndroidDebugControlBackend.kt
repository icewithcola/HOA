package app.hackeris.hoa.debug

import android.content.Context
import android.net.LocalSocket
import android.net.LocalSocketAddress
import android.util.Base64
import app.hackeris.hoa.ProcessSlotManager
import app.hackeris.hoa.logging.LogWriter
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.IOException
import java.io.InputStream

/**
 * Production [DebugControlBackend] backed by [ProcessSlotManager] (slot table)
 * and the Unix abstract-namespace sockets hosted by [HoaDebugAgent] inside each
 * `:hapN` process.
 */
class AndroidDebugControlBackend(private val context: Context) : DebugControlBackend {

    override fun listSlots(): List<DebugSlotAgentInfo> {
        val statuses = ProcessSlotManager.getSlotStatus(context)
        return statuses.map { s ->
            val reachable = s.state != "free" && isAgentReachable(s.slot)
            var bundle = s.bundleName
            var module = s.moduleName
            var foreground = false
            if (reachable && (bundle == null || module == null)) {
                try {
                    val info = agentInfo(s.slot)
                    bundle = bundle ?: info.optString("bundleName", null)
                    module = module ?: info.optString("moduleName", null)
                    foreground = info.optBoolean("foreground", false)
                } catch (_: Exception) {
                }
            }
            DebugSlotAgentInfo(
                slot = s.slot,
                state = s.state,
                pid = s.pid,
                bundleName = bundle,
                moduleName = module,
                agentAvailable = reachable,
                foreground = foreground
            )
        }
    }

    override fun isAgentReachable(slot: Int): Boolean {
        return try {
            val response = sendAgentCommand(slot, JSONObject().put("cmd", "info"))
            response.optBoolean("ok", false)
        } catch (_: Exception) {
            false
        }
    }

    override fun dumpTree(slot: Int?, options: DebugTreeOptions): DebugTreeResult {
        val resolvedSlot = resolveSlot(slot)
        val req = JSONObject()
            .put("cmd", "tree")
            .put("maxDepth", options.maxDepth)
            .put("includeInvisible", options.includeInvisible)
            .put("includeAttrs", options.includeAttrs)
            .put("fast", options.fast)
        val startedAt = System.currentTimeMillis()
        val resp = sendAgentCommand(resolvedSlot, req)
        if (!resp.optBoolean("ok", false)) {
            val error = resp.optString("error", "agent returned error")
            throw DebugControlException(500, "Internal Server Error", "slot $resolvedSlot agent: $error")
        }
        val treeJson = resp.toString()
        return DebugTreeResult(
            slot = resolvedSlot,
            tree = treeJson,
            nodeCount = resp.optInt("nodeCount", 0),
            maxDepth = options.maxDepth,
            elapsedMs = resp.optLong("elapsedMs", System.currentTimeMillis() - startedAt),
            bundleName = resp.optString("bundleName", null),
            moduleName = resp.optString("moduleName", null),
            abilityName = resp.optString("abilityName", null),
            pageUrl = resp.optString("pageUrl", null)
        )
    }

    override fun screenshot(slot: Int?): DebugScreenshotResult {
        val resolvedSlot = resolveSlot(slot)
        val resp = sendAgentCommand(resolvedSlot, JSONObject().put("cmd", "screenshot"))
        if (!resp.optBoolean("ok", false)) {
            val error = resp.optString("error", "agent returned error")
            throw DebugControlException(500, "Internal Server Error", "slot $resolvedSlot agent: $error")
        }
        val data = resp.optJSONObject("data")
            ?: throw DebugControlException(500, "Internal Server Error", "agent response missing data")
        val b64 = data.optString("base64", "")
        if (b64.isEmpty()) {
            throw DebugControlException(500, "Internal Server Error", "agent response missing screenshot data")
        }
        val png = Base64.decode(b64, Base64.NO_WRAP)
        return DebugScreenshotResult(
            slot = resolvedSlot,
            png = png,
            width = data.optInt("width", 0),
            height = data.optInt("height", 0),
            elapsedMs = data.optLong("elapsedMs", 0L),
            bundleName = data.optString("bundleName", null),
            moduleName = data.optString("moduleName", null),
            abilityName = data.optString("abilityName", null)
        )
    }

    private fun resolveSlot(requested: Int?): Int {
        if (requested != null) {
            if (requested !in 0 until ProcessSlotManager.MAX_SLOTS) {
                throw DebugBadRequestException(
                    "Invalid slot index: $requested (expected 0..${ProcessSlotManager.MAX_SLOTS - 1})"
                )
            }
            val status = ProcessSlotManager.getSlotStatus(context).firstOrNull { it.slot == requested }
            if (status == null || status.state == "free") {
                throw DebugNotFoundException("Slot $requested is not running")
            }
            return requested
        }
        val running = ProcessSlotManager.getSlotStatus(context).filter { it.state != "free" }
        if (running.isEmpty()) {
            throw DebugServiceUnavailableException("No running HAP process slots")
        }
        // Prefer the most recently started slot when multiple are alive.
        val candidate = running.maxByOrNull { it.startedAtMs ?: 0L } ?: running.first()
        return candidate.slot
    }

    private fun agentInfo(slot: Int): JSONObject {
        val resp = sendAgentCommand(slot, JSONObject().put("cmd", "info"))
        return resp.optJSONObject("data") ?: JSONObject()
    }

    private fun sendAgentCommand(slot: Int, request: JSONObject): JSONObject {
        val socket = LocalSocket()
        try {
            /* AOSP LocalSocket.connect(endpoint, timeout) throws
             * UnsupportedOperationException (only the single-arg overload is
             * implemented), so use connect(endpoint). */
            socket.connect(
                LocalSocketAddress(agentSocketName(slot), LocalSocketAddress.Namespace.ABSTRACT)
            )
            /* LocalSocket.soTimeout must be set AFTER connect(): on Android
             * setSoTimeout() on an unconnected LocalSocket throws
             * IOException("socket not created"), which made every debug agent
             * request fail.  On AF_UNIX sockets Android also throws
             * UnsupportedOperationException for SO_TIMEOUT, so treat the read
             * timeout as best-effort (the per-slot agent always replies or
             * closes quickly). */
            try {
                socket.soTimeout = AGENT_TIMEOUT_MS
            } catch (_: UnsupportedOperationException) {
            } catch (_: IOException) {
            }
            val out = socket.outputStream
            out.write(request.toString().toByteArray(Charsets.UTF_8))
            out.write('\n'.code)
            out.flush()

            val input = BufferedInputStream(socket.inputStream)
            val line = readLine(input)
                ?: throw DebugServiceUnavailableException("Slot $slot debug agent closed connection")
            return try {
                JSONObject(line)
            } catch (e: Exception) {
                throw DebugControlException(
                    500, "Internal Server Error", "invalid JSON from slot $slot agent: ${e.message}", e
                )
            }
        } catch (e: DebugControlException) {
            throw e
        } catch (e: Exception) {
            throw DebugServiceUnavailableException(
                "Slot $slot debug agent unreachable (${e.message ?: e.javaClass.simpleName})", e
            )
        } finally {
            try { socket.close() } catch (_: Exception) {}
        }
    }

    private fun readLine(input: InputStream): String? {
        val baos = ByteArrayOutputStream(4096)
        var got = false
        while (baos.size() < AGENT_MAX_RESPONSE_BYTES) {
            val b = input.read()
            if (b < 0) return if (got) baos.toString("UTF-8") else null
            got = true
            if (b == '\n'.code) break
            if (b != '\r'.code) baos.write(b)
        }
        return baos.toString("UTF-8")
    }

    companion object {
        private const val TAG = "HOA.DebugBackend"
        private const val AGENT_TIMEOUT_MS = 25_000
        private const val AGENT_CONNECT_TIMEOUT_MS = 2_000
    }
}
