package app.hackeris.hoa.control

import app.hackeris.hoa.debug.*
import kotlinx.serialization.json.*
import java.net.URLDecoder
import java.util.Base64

data class DebugCommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

data class DebugHttpResponse(
    val statusCode: Int,
    val statusText: String,
    val contentType: String = "application/json; charset=utf-8",
    val body: ByteArray = byteArrayOf(),
    val payload: JsonObject? = null
) {
    val bodyAsString: String
        get() = payload?.toString() ?: body.decodeToString()
}

/**
 * Parses and executes local line/JSON commands and HTTP REST requests
 * for the HOA Debug Control channel (component tree dump + page screenshot).
 */
class DebugCommandHandler(private val backend: DebugControlBackend) {

    fun handleLine(rawLine: String): DebugCommandResult {
        val line = rawLine.trim()
        if (line.isEmpty()) {
            return DebugCommandResult(okJson("noop", null).toString())
        }
        if (line.startsWith("{")) {
            return handleJsonLine(line)
        }
        return handleTextLine(line)
    }

    private fun handleJsonLine(line: String): DebugCommandResult {
        val obj = try {
            parseObject(line)
        } catch (e: Exception) {
            return DebugCommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }
        val cmd = obj.string("cmd", "").trim().lowercase()
        return try {
            when (cmd) {
                "ping" -> DebugCommandResult(okJson("ping", pingData()).toString())
                "slots", "list" -> DebugCommandResult(
                    okJson("slots", controlJson.encodeToJsonElement(backend.listSlots())).toString()
                )
                "tree", "dump", "hierarchy" -> {
                    val slot = parseSlotValue(if (obj.containsKey("slot")) obj["slot"].scalar() else null)
                    val options = DebugTreeOptions(
                        maxDepth = obj.int("maxDepth", obj.int("depth", 64)).coerceIn(1, 256),
                        includeInvisible = obj.boolean("includeInvisible", obj.boolean("all", false)),
                        includeAttrs = obj.boolean("includeAttrs", obj.boolean("attrs", false)),
                        fast = obj.boolean("fast", false)
                    )
                    val res = backend.dumpTree(slot, options)
                    DebugCommandResult(okJson("tree", treeResultJson(res)).toString())
                }
                "screenshot", "shot", "screencap" -> {
                    val slot = parseSlotValue(if (obj.containsKey("slot")) obj["slot"].scalar() else null)
                    val res = backend.screenshot(slot)
                    DebugCommandResult(okJson("screenshot", screenshotMetaJson(res)).toString())
                }
                "screenshot-b64", "shot-b64" -> {
                    val slot = parseSlotValue(if (obj.containsKey("slot")) obj["slot"].scalar() else null)
                    val res = backend.screenshot(slot)
                    val data = screenshotMetaJson(res, includePixels = true)
                    DebugCommandResult(okJson("screenshot", data).toString())
                }
                "quit", "exit" -> DebugCommandResult(
                    okJson("quit", null).toString(), closeConnection = true
                )
                else -> DebugCommandResult(errorJson("unknown cmd: $cmd").toString())
            }
        } catch (e: DebugControlException) {
            DebugCommandResult(errorJson(e.message).toString())
        } catch (e: Exception) {
            DebugCommandResult(errorJson(e.message ?: "internal error").toString())
        }
    }

    private fun handleTextLine(line: String): DebugCommandResult {
        val parts = line.split(Regex("\\s+")).filter { it.isNotEmpty() }
        val verb = parts.getOrNull(0)?.lowercase() ?: return DebugCommandResult(
            okJson("noop", null).toString()
        )
        return try {
            when (verb) {
                "ping" -> DebugCommandResult(okJson("ping", pingData()).toString())
                "slots", "list" -> DebugCommandResult(
                    okJson("slots", controlJson.encodeToJsonElement(backend.listSlots())).toString()
                )
                "tree", "dump", "hierarchy" -> {
                    var slot: Int? = null
                    val options = parseTreeFlags(parts.drop(1)) { slot = it }
                    val res = backend.dumpTree(slot, options)
                    DebugCommandResult(okJson("tree", treeResultJson(res)).toString())
                }
                "screenshot", "shot", "screencap" -> {
                    val slot = parts.getOrNull(1)?.toIntOrNull()
                    val res = backend.screenshot(slot)
                    DebugCommandResult(okJson("screenshot", screenshotMetaJson(res)).toString())
                }
                "help" -> DebugCommandResult(
                    okJson(
                        "help",
                        commandHelp(
                            "ping",
                            "slots",
                            "tree [slot] [--depth <n>] [--all] [--attrs] [--fast]",
                            "screenshot [slot]",
                            "quit"
                        )
                    ).toString()
                )
                "quit", "exit" -> DebugCommandResult(
                    okJson("quit", null).toString(), closeConnection = true
                )
                else -> DebugCommandResult(errorJson("unknown cmd: $verb").toString())
            }
        } catch (e: DebugControlException) {
            DebugCommandResult(errorJson(e.message).toString())
        } catch (e: Exception) {
            DebugCommandResult(errorJson(e.message ?: "internal error").toString())
        }
    }

    private fun parseTreeFlags(
        args: List<String>,
        onSlot: (Int) -> Unit
    ): DebugTreeOptions {
        var maxDepth = 64
        var includeInvisible = false
        var includeAttrs = false
        var fast = false
        var i = 0
        while (i < args.size) {
            when (val tok = args[i]) {
                "--depth", "--max-depth" -> {
                    maxDepth = args.getOrNull(++i)?.toIntOrNull()?.coerceIn(1, 256) ?: maxDepth
                }
                "--all", "--include-invisible" -> includeInvisible = true
                "--attrs", "--include-attrs" -> includeAttrs = true
                "--fast" -> fast = true
                else -> tok.toIntOrNull()?.let { onSlot(it) }
            }
            i++
        }
        return DebugTreeOptions(maxDepth, includeInvisible, includeAttrs, fast)
    }

    fun handleHttp(method: String, rawTarget: String, body: String): DebugHttpResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget)
            .trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return DebugHttpResponse(204, "No Content", body = ByteArray(0))
        }

        return try {
            when {
                m == "GET" && path == "/ping" -> jsonResponse(200, "OK", okJson("ping", pingData()))
                m == "GET" && (path == "/" || path == "/slots") -> jsonResponse(
                    200, "OK", okJson("slots", controlJson.encodeToJsonElement(backend.listSlots()))
                )
                m == "GET" && (path == "/tree" || path == "/dump") -> {
                    val slot = parseSlotQuery(query)
                    val options = DebugTreeOptions(
                        maxDepth = (query["maxDepth"] ?: query["depth"])?.toIntOrNull()?.coerceIn(1, 256) ?: 64,
                        includeInvisible = parseBool(query["includeInvisible"] ?: query["all"], false),
                        includeAttrs = parseBool(query["includeAttrs"] ?: query["attrs"], false),
                        fast = parseBool(query["fast"], false)
                    )
                    val res = backend.dumpTree(slot, options)
                    jsonResponse(200, "OK", okJson("tree", treeResultJson(res)))
                }
                m == "GET" && (path == "/tree/raw" || path == "/dump/raw") -> {
                    val slot = parseSlotQuery(query)
                    val options = DebugTreeOptions(
                        maxDepth = (query["maxDepth"] ?: query["depth"])?.toIntOrNull()?.coerceIn(1, 256) ?: 64,
                        includeInvisible = parseBool(query["includeInvisible"] ?: query["all"], false),
                        includeAttrs = parseBool(query["includeAttrs"] ?: query["attrs"], false),
                        fast = parseBool(query["fast"], false)
                    )
                    val res = backend.dumpTree(slot, options)
                    DebugHttpResponse(200, "OK", "application/json; charset=utf-8", res.tree.toByteArray())
                }
                m == "GET" && (path == "/screenshot" || path == "/shot" || path == "/screencap") -> {
                    val slot = parseSlotQuery(query)
                    val res = backend.screenshot(slot)
                    DebugHttpResponse(
                        200,
                        "OK",
                        "image/png",
                        res.png
                    )
                }
                m == "GET" && (path == "/screenshot/meta" || path == "/shot/meta") -> {
                    val slot = parseSlotQuery(query)
                    val res = backend.screenshot(slot)
                    jsonResponse(200, "OK", okJson("screenshot", screenshotMetaJson(res)))
                }
                m == "GET" && (path == "/screenshot/b64" || path == "/shot/b64") -> {
                    val slot = parseSlotQuery(query)
                    val res = backend.screenshot(slot)
                    val data = screenshotMetaJson(res, includePixels = true)
                    jsonResponse(200, "OK", okJson("screenshot", data))
                }
                m == "GET" && path.startsWith("/slot/") && path.endsWith("/tree") -> {
                    val slot = path.removePrefix("/slot/").removeSuffix("/tree").toIntOrNull()
                        ?: throw DebugBadRequestException("invalid slot in path: $path")
                    val options = DebugTreeOptions(
                        maxDepth = (query["maxDepth"] ?: query["depth"])?.toIntOrNull()?.coerceIn(1, 256) ?: 64,
                        includeInvisible = parseBool(query["includeInvisible"] ?: query["all"], false),
                        includeAttrs = parseBool(query["includeAttrs"] ?: query["attrs"], false),
                        fast = parseBool(query["fast"], false)
                    )
                    val res = backend.dumpTree(slot, options)
                    jsonResponse(200, "OK", okJson("tree", treeResultJson(res)))
                }
                m == "GET" && path.startsWith("/slot/") && path.endsWith("/screenshot") -> {
                    val slot = path.removePrefix("/slot/").removeSuffix("/screenshot").toIntOrNull()
                        ?: throw DebugBadRequestException("invalid slot in path: $path")
                    val res = backend.screenshot(slot)
                    DebugHttpResponse(200, "OK", "image/png", res.png)
                }
                else -> jsonError(404, "Not Found", "unknown endpoint: $m $path")
            }
        } catch (e: DebugControlException) {
            jsonError(e.statusCode, e.statusText, e.message)
        } catch (e: Exception) {
            jsonError(500, "Internal Server Error", e.message ?: "internal error")
        }
    }

    private fun parseSlotQuery(query: Map<String, String>): Int? =
        (query["slot"] ?: query["processSlot"])?.toIntOrNull()

    private fun parseSlotValue(raw: Any?): Int? = when (raw) {
        null -> null
        is Number -> raw.toInt()
        is String -> raw.trim().toIntOrNull()
        else -> null
    }

    private fun pingData(): JsonObject = buildJsonObject {
        put("pong", true)
        put("service", "hoa-debug-control")
    }

    private fun treeResultJson(res: DebugTreeResult): JsonObject {
        val parsed = try {
            parseObject(res.tree)
        } catch (_: Exception) {
            null
        }
        if (parsed == null) {
            return buildJsonObject {
                put("slot", res.slot)
                put("bundleName", res.bundleName)
                put("moduleName", res.moduleName)
                put("abilityName", res.abilityName)
                put("pageUrl", res.pageUrl)
                put("nodeCount", res.nodeCount)
                put("maxDepth", res.maxDepth)
                put("elapsedMs", res.elapsedMs)
                put("tree", buildJsonObject { put("raw", res.tree) })
            }
        }
        val rootNode = (parsed["root"] as? JsonObject) ?: parsed
        return buildJsonObject {
            put("slot", res.slot)
            put("bundleName", parsed.string("bundleName", res.bundleName ?: ""))
            put("moduleName", parsed.string("moduleName", res.moduleName ?: ""))
            put("abilityName", parsed.string("abilityName", res.abilityName ?: ""))
            put("pageUrl", parsed.string("pageUrl", res.pageUrl ?: ""))
            put("nodeCount", parsed.int("nodeCount", res.nodeCount))
            put("maxDepth", res.maxDepth)
            put("elapsedMs", res.elapsedMs)
            put("tree", rootNode)
            if (parsed.containsKey("apiVersion")) put("apiVersion", parsed.int("apiVersion"))
            if (parsed.containsKey("instanceId")) put("instanceId", parsed.int("instanceId"))
            if (parsed.boolean("truncated", false)) put("truncated", true)
        }
    }

    private fun screenshotMetaJson(res: DebugScreenshotResult, includePixels: Boolean = false): JsonObject = buildJsonObject {
        put("slot", res.slot)
        put("bundleName", res.bundleName)
        put("moduleName", res.moduleName)
        put("abilityName", res.abilityName)
        put("width", res.width)
        put("height", res.height)
        put("bytes", res.png.size)
        put("format", "png")
        if (includePixels) put("base64", Base64.getEncoder().encodeToString(res.png))
        put("elapsedMs", res.elapsedMs)
    }

    private fun jsonResponse(code: Int, text: String, obj: JsonObject): DebugHttpResponse =
        DebugHttpResponse(code, text, payload = obj)

    private fun jsonError(code: Int, text: String, msg: String): DebugHttpResponse =
        jsonResponse(code, text, errorJson(msg))

    private fun parseBool(raw: String?, default: Boolean): Boolean {
        if (raw == null) return default
        return when (raw.trim().lowercase()) {
            "1", "true", "yes", "on" -> true
            "0", "false", "no", "off" -> false
            else -> default
        }
    }

    private fun parseQuery(qs: String): Map<String, String> {
        if (qs.isEmpty()) return emptyMap()
        val out = HashMap<String, String>()
        for (pair in qs.split('&')) {
            val idx = pair.indexOf('=')
            if (idx > 0) {
                val k = URLDecoder.decode(pair.substring(0, idx), "UTF-8")
                val v = URLDecoder.decode(pair.substring(idx + 1), "UTF-8")
                out[k] = v
            }
        }
        return out
    }
}
