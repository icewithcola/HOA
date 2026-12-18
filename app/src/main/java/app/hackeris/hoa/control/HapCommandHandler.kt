package app.hackeris.hoa.control

import app.hackeris.hoa.hap.HapParseException
import kotlinx.serialization.json.*
import java.io.File
import java.net.URLDecoder

data class HapCommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

/**
 * Parses and executes both local line/JSON commands and HTTP REST
 * requests against [HapControlBackend].
 */
class HapCommandHandler(private val backend: HapControlBackend) {

    fun handleLine(rawLine: String): HapCommandResult {
        val line = rawLine.trim()
        if (line.isEmpty()) {
            return HapCommandResult(okJson("noop", null).toString())
        }
        if (line.startsWith("{")) {
            return handleJsonLine(line)
        }
        return handleTextLine(line)
    }

    private fun handleJsonLine(line: String): HapCommandResult {
        val obj = try {
            parseObject(line)
        } catch (e: Exception) {
            return HapCommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.string("cmd", "").trim().lowercase()
        return try {
            when (cmd) {
                "ping" -> HapCommandResult(okJson("ping", pingData()).toString())
                "list" -> HapCommandResult(okJson("list", controlJson.encodeToJsonElement(backend.listHaps())).toString())
                "info", "get" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val module = firstNonBlank(obj, "moduleName", "module")
                    HapCommandResult(okJson("info", controlJson.encodeToJsonElement(backend.getHap(bundle, module))).toString())
                }
                "slots" -> HapCommandResult(okJson("slots", controlJson.encodeToJsonElement(backend.getSlots())).toString())
                "diagnostics" -> HapCommandResult(okJson("diagnostics", backend.getDiagnostics()).toString())
                "boot-timings", "boot_timings" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                    HapCommandResult(okJson("boot-timings", backend.getBootTimings(bundle)).toString())
                }
                "native-libs", "native_libs" -> {
                    HapCommandResult(okJson("native-libs", backend.getNativeLibs()).toString())
                }
                "logs" -> {
                    val level = firstNonBlank(obj, "level")
                    val tag = firstNonBlank(obj, "tag")
                    val lines = obj.int("lines", 200).coerceIn(1, 2000)
                    HapCommandResult(okJson("logs", backend.getLogs(level, tag, lines)).toString())
                }
                "clear-elf-cache", "clear_elf_cache" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                    val module = firstNonBlank(obj, "moduleName", "module")
                    HapCommandResult(okJson("clear-elf-cache", backend.clearElfPatchCache(bundle, module)).toString())
                }
                "install" -> {
                    val path = firstNonBlank(obj, "path")
                        ?: return HapCommandResult(errorJson("missing path").toString())
                    val launch = optBool(obj, "launch", false)
                    val module = firstNonBlank(obj, "moduleName", "module")
                    val ability = firstNonBlank(obj, "abilityName", "ability")
                    val forceStop = optBool(obj, "forceStop", optBool(obj, "restart", true))
                    val result = backend.installFromFile(File(path), launch, module, ability, forceStop)
                    HapCommandResult(okJson("install", controlJson.encodeToJsonElement(result)).toString())
                }
                "launch" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val module = firstNonBlank(obj, "moduleName", "module")
                    val ability = firstNonBlank(obj, "abilityName", "ability")
                    val forceStop = optBool(obj, "forceStop", optBool(obj, "restart", false))
                    val result = backend.launchHap(bundle, module, ability, forceStop)
                    HapCommandResult(okJson("launch", controlJson.encodeToJsonElement(result)).toString())
                }
                "stop" -> {
                    val data = executeStop(
                        bundle = firstNonBlank(obj, "bundleName", "bundle"),
                        slotAny = if (obj.containsKey("slot")) obj["slot"].scalar() else null,
                        all = optBool(obj, "all", false)
                    )
                    HapCommandResult(okJson("stop", data).toString())
                }
                "uninstall" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val stopped = backend.uninstallHap(bundle)
                    val data = buildJsonObject {
                        put("bundleName", bundle)
                        put("uninstalled", true)
                        put("stoppedSlots", controlJson.encodeToJsonElement(stopped))
                    }
                    HapCommandResult(okJson("uninstall", data).toString())
                }
                "quit", "exit" -> HapCommandResult(okJson("quit", null).toString(), closeConnection = true)
                else -> HapCommandResult(errorJson("unknown cmd: $cmd").toString())
            }
        } catch (e: HapControlException) {
            HapCommandResult(errorJson(e.message).toString())
        } catch (e: HapParseException) {
            HapCommandResult(errorJson(e.message ?: "invalid HAP").toString())
        } catch (e: Exception) {
            HapCommandResult(errorJson(e.message ?: "internal error").toString())
        }
    }

    private fun handleTextLine(line: String): HapCommandResult {
        val parts = tokenizeArgs(line)
        if (parts.isEmpty()) {
            return HapCommandResult(okJson("noop", null).toString())
        }
        val verb = parts[0].lowercase()
        return try {
            when (verb) {
                "ping" -> HapCommandResult(okJson("ping", pingData()).toString())
                "list" -> HapCommandResult(okJson("list", controlJson.encodeToJsonElement(backend.listHaps())).toString())
                "slots" -> HapCommandResult(okJson("slots", controlJson.encodeToJsonElement(backend.getSlots())).toString())
                "diagnostics" -> HapCommandResult(okJson("diagnostics", backend.getDiagnostics()).toString())
                "boot-timings", "boot_timings" -> {
                    val bundle = parts.getOrNull(1)
                    HapCommandResult(okJson("boot-timings", backend.getBootTimings(bundle)).toString())
                }
                "native-libs", "native_libs" -> {
                    HapCommandResult(okJson("native-libs", backend.getNativeLibs()).toString())
                }
                "logs" -> {
                    var level: String? = null
                    var tag: String? = null
                    var lines = 200
                    var i = 1
                    while (i < parts.size) {
                        when (parts[i]) {
                            "--level" -> level = parts.getOrNull(++i)
                            "--tag" -> tag = parts.getOrNull(++i)
                            "--lines" -> lines = parts.getOrNull(++i)?.toIntOrNull()?.coerceIn(1, 2000) ?: lines
                        }
                        i++
                    }
                    HapCommandResult(okJson("logs", backend.getLogs(level, tag, lines)).toString())
                }
                "clear-elf-cache", "clear_elf_cache" -> {
                    val bundle = parts.getOrNull(1)
                    val module = parts.getOrNull(2)
                    HapCommandResult(okJson("clear-elf-cache", backend.clearElfPatchCache(bundle, module)).toString())
                }
                "help" -> HapCommandResult(
                    okJson(
                        "help",
                        commandHelp(
                            "ping",
                            "list",
                            "info <bundleName> [moduleName]",
                            "slots",
                            "diagnostics",
                            "boot-timings [bundleName]",
                            "native-libs",
                            "logs [--level <V|D|I|W|E>] [--tag <tag>] [--lines <n>]",
                            "clear-elf-cache [bundleName] [moduleName]",
                            "install <devicePath> [--launch] [--no-stop] [--module <m>] [--ability <a>]",
                            "launch <bundleName> [moduleName] [abilityName] [--restart]",
                            "stop <bundleName|all> | stop slot <n>",
                            "uninstall <bundleName>",
                            "quit"
                        )
                    ).toString()
                )
                "info", "get" -> {
                    val bundle = parts.getOrNull(1)
                        ?: return HapCommandResult(errorJson("usage: info <bundleName> [moduleName]").toString())
                    val module = parts.getOrNull(2)
                    HapCommandResult(okJson("info", controlJson.encodeToJsonElement(backend.getHap(bundle, module))).toString())
                }
                "install" -> {
                    if (parts.size < 2) {
                        return HapCommandResult(
                            errorJson("usage: install <devicePath> [--launch] [--no-stop]").toString()
                        )
                    }
                    var path: String? = null
                    var launch = false
                    var forceStop = true
                    var module: String? = null
                    var ability: String? = null
                    var i = 1
                    while (i < parts.size) {
                        when (val tok = parts[i]) {
                            "--launch" -> launch = true
                            "--no-stop" -> forceStop = false
                            "--module" -> {
                                module = parts.getOrNull(++i)
                                    ?: return HapCommandResult(errorJson("--module requires a value").toString())
                            }
                            "--ability" -> {
                                ability = parts.getOrNull(++i)
                                    ?: return HapCommandResult(errorJson("--ability requires a value").toString())
                            }
                            else -> if (path == null) path = tok else {
                                return HapCommandResult(errorJson("unexpected argument: $tok").toString())
                            }
                        }
                        i++
                    }
                    val targetPath = path ?: return HapCommandResult(errorJson("missing path").toString())
                    val result = backend.installFromFile(File(targetPath), launch, module, ability, forceStop)
                    HapCommandResult(okJson("install", controlJson.encodeToJsonElement(result)).toString())
                }
                "launch" -> {
                    if (parts.size < 2) {
                        return HapCommandResult(
                            errorJson("usage: launch <bundleName> [moduleName] [abilityName] [--restart]").toString()
                        )
                    }
                    val positional = ArrayList<String>()
                    var forceStop = false
                    var moduleFlag: String? = null
                    var abilityFlag: String? = null
                    var i = 1
                    while (i < parts.size) {
                        when (val tok = parts[i]) {
                            "--restart", "--force-stop" -> forceStop = true
                            "--module" -> {
                                moduleFlag = parts.getOrNull(++i)
                                    ?: return HapCommandResult(errorJson("--module requires a value").toString())
                            }
                            "--ability" -> {
                                abilityFlag = parts.getOrNull(++i)
                                    ?: return HapCommandResult(errorJson("--ability requires a value").toString())
                            }
                            else -> positional.add(tok)
                        }
                        i++
                    }
                    val bundle = positional.getOrNull(0)
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val module = moduleFlag ?: positional.getOrNull(1)
                    val ability = abilityFlag ?: positional.getOrNull(2)
                    val result = backend.launchHap(bundle, module, ability, forceStop)
                    HapCommandResult(okJson("launch", controlJson.encodeToJsonElement(result)).toString())
                }
                "stop" -> {
                    if (parts.size < 2) {
                        return HapCommandResult(
                            errorJson("usage: stop <bundleName|all> | stop slot <n>").toString()
                        )
                    }
                    val data = when {
                        parts[1].equals("all", ignoreCase = true) -> executeStop(null, null, all = true)
                        parts[1].equals("slot", ignoreCase = true) -> {
                            val slotToken = parts.getOrNull(2)
                                ?: return HapCommandResult(errorJson("usage: stop slot <n>").toString())
                            executeStop(null, slotToken, all = false)
                        }
                        else -> executeStop(parts[1], null, all = false)
                    }
                    HapCommandResult(okJson("stop", data).toString())
                }
                "uninstall" -> {
                    val bundle = parts.getOrNull(1)
                        ?: return HapCommandResult(errorJson("usage: uninstall <bundleName>").toString())
                    val stopped = backend.uninstallHap(bundle)
                    val data = buildJsonObject {
                        put("bundleName", bundle)
                        put("uninstalled", true)
                        put("stoppedSlots", controlJson.encodeToJsonElement(stopped))
                    }
                    HapCommandResult(okJson("uninstall", data).toString())
                }
                "quit", "exit" -> HapCommandResult(okJson("quit", null).toString(), closeConnection = true)
                else -> HapCommandResult(errorJson("unknown command: $verb").toString())
            }
        } catch (e: HapControlException) {
            HapCommandResult(errorJson(e.message).toString())
        } catch (e: HapParseException) {
            HapCommandResult(errorJson(e.message ?: "invalid HAP").toString())
        } catch (e: Exception) {
            HapCommandResult(errorJson(e.message ?: "internal error").toString())
        }
    }

    fun handleHttpBinaryInstall(rawTarget: String, uploadedFile: File): ControlResponse {
        val qIdx = rawTarget.indexOf('?')
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()
        return executeHttp {
            val launch = parseBool(query["launch"], false)
            val module = query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
            val ability = query["abilityName"]?.ifBlank { null } ?: query["ability"]?.ifBlank { null }
            val forceStop = parseBool(query["forceStop"] ?: query["restart"], true)
            val result = backend.installFromFile(uploadedFile, launch, module, ability, forceStop)
            ControlResponse(200, "OK", okJson("install", controlJson.encodeToJsonElement(result)))
        }
    }

    fun handleHttp(method: String, rawTarget: String, body: String): ControlResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget)
            .trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return ControlResponse(204, "No Content")
        }

        return executeHttp {
            when {
                m == "GET" && path == "/ping" -> {
                    ControlResponse(200, "OK", okJson("ping", pingData()))
                }
                m == "GET" && (path == "/" || path == "/haps") -> {
                    ControlResponse(200, "OK", okJson("list", controlJson.encodeToJsonElement(backend.listHaps())))
                }
                m == "GET" && path.startsWith("/hap/") -> {
                    val bundle = decodeSegment(path.removePrefix("/hap/"))
                    val module = query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
                    ControlResponse(200, "OK", okJson("info", controlJson.encodeToJsonElement(backend.getHap(bundle, module))))
                }
                m == "GET" && path == "/slots" -> {
                    ControlResponse(200, "OK", okJson("slots", controlJson.encodeToJsonElement(backend.getSlots())))
                }
                m == "GET" && path == "/diagnostics" -> {
                    ControlResponse(200, "OK", okJson("diagnostics", backend.getDiagnostics()))
                }
                m == "GET" && path == "/boot-timings" -> {
                    val bundle = query["bundleName"]?.ifBlank { null } ?: query["bundle"]?.ifBlank { null }
                    ControlResponse(200, "OK", okJson("boot-timings", backend.getBootTimings(bundle)))
                }
                m == "GET" && path == "/native-libs" -> {
                    ControlResponse(200, "OK", okJson("native-libs", backend.getNativeLibs()))
                }
                m == "GET" && path == "/logs" -> {
                    val level = query["level"]?.ifBlank { null }
                    val tag = query["tag"]?.ifBlank { null }
                    val lines = query["lines"]?.toIntOrNull()?.coerceIn(1, 2000) ?: 200
                    ControlResponse(200, "OK", okJson("logs", backend.getLogs(level, tag, lines)))
                }
                m == "POST" && path == "/elf-cache/clear" -> {
                    val obj = parseJsonBody(body)
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: query["bundleName"]?.ifBlank { null }
                        ?: query["bundle"]?.ifBlank { null }
                    val module = firstNonBlank(obj, "moduleName", "module")
                        ?: query["moduleName"]?.ifBlank { null }
                        ?: query["module"]?.ifBlank { null }
                    ControlResponse(200, "OK", okJson("clear-elf-cache", backend.clearElfPatchCache(bundle, module)))
                }
                (m == "POST" || m == "PUT") && (path == "/install" || path == "/install/path") -> {
                    val obj = parseJsonBody(body)
                    val devPath = firstNonBlank(obj, "path") ?: query["path"]?.takeIf { it.isNotBlank() }
                        ?: throw HapBadRequestException("missing path")
                    val launch = resolveBool(obj, query, "launch", default = false)
                    val module = firstNonBlank(obj, "moduleName", "module")
                        ?: query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
                    val ability = firstNonBlank(obj, "abilityName", "ability")
                        ?: query["abilityName"]?.ifBlank { null } ?: query["ability"]?.ifBlank { null }
                    val forceStop = resolveBool(obj, query, "forceStop", "restart", default = true)
                    val result = backend.installFromFile(File(devPath), launch, module, ability, forceStop)
                    ControlResponse(200, "OK", okJson("install", controlJson.encodeToJsonElement(result)))
                }
                m == "POST" && (path == "/launch" || path.startsWith("/launch/")) -> {
                    val obj = parseJsonBody(body)
                    val pathBundle = if (path.startsWith("/launch/")) {
                        decodeSegment(path.removePrefix("/launch/")).ifBlank { null }
                    } else null
                    val bundle = pathBundle
                        ?: firstNonBlank(obj, "bundleName", "bundle")
                        ?: query["bundleName"]?.ifBlank { null }
                        ?: query["bundle"]?.ifBlank { null }
                        ?: throw HapBadRequestException("missing bundleName")
                    val module = firstNonBlank(obj, "moduleName", "module")
                        ?: query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
                    val ability = firstNonBlank(obj, "abilityName", "ability")
                        ?: query["abilityName"]?.ifBlank { null } ?: query["ability"]?.ifBlank { null }
                    val forceStop = resolveBool(obj, query, "forceStop", "restart", default = false)
                    val result = backend.launchHap(bundle, module, ability, forceStop)
                    ControlResponse(200, "OK", okJson("launch", controlJson.encodeToJsonElement(result)))
                }
                m == "POST" && (path == "/stop" || path.startsWith("/stop/")) -> {
                    val obj = parseJsonBody(body)
                    val pathBundle = if (path.startsWith("/stop/")) {
                        decodeSegment(path.removePrefix("/stop/")).ifBlank { null }
                    } else null
                    val data = if (pathBundle != null) {
                        executeStop(pathBundle, null, all = false)
                    } else {
                        val all = resolveBool(obj, query, "all", default = false)
                        val slotVal: Any? = when {
                            obj.containsKey("slot") -> obj["slot"].scalar()
                            query.containsKey("slot") -> query["slot"]
                            else -> null
                        }
                        val bundle = firstNonBlank(obj, "bundleName", "bundle")
                            ?: query["bundleName"]?.ifBlank { null }
                            ?: query["bundle"]?.ifBlank { null }
                        executeStop(bundle, slotVal, all)
                    }
                    ControlResponse(200, "OK", okJson("stop", data))
                }
                (m == "DELETE" && path.startsWith("/hap/")) || (m == "POST" && path == "/uninstall") -> {
                    val bundle = if (m == "DELETE") {
                        decodeSegment(path.removePrefix("/hap/")).ifBlank {
                            throw HapBadRequestException("missing bundleName")
                        }
                    } else {
                        val obj = parseJsonBody(body)
                        firstNonBlank(obj, "bundleName", "bundle")
                            ?: query["bundleName"]?.ifBlank { null }
                            ?: query["bundle"]?.ifBlank { null }
                            ?: throw HapBadRequestException("missing bundleName")
                    }
                    val stopped = backend.uninstallHap(bundle)
                    val data = buildJsonObject {
                        put("bundleName", bundle)
                        put("uninstalled", true)
                        put("stoppedSlots", controlJson.encodeToJsonElement(stopped))
                    }
                    ControlResponse(200, "OK", okJson("uninstall", data))
                }
                else -> ControlResponse(404, "Not Found", errorJson("unknown endpoint: $m $path"))
            }
        }
    }

    private inline fun executeHttp(block: () -> ControlResponse): ControlResponse {
        return try {
            block()
        } catch (e: HapControlException) {
            ControlResponse(e.statusCode, e.statusText, errorJson(e.message))
        } catch (e: HapParseException) {
            ControlResponse(400, "Bad Request", errorJson(e.message ?: "invalid HAP"))
        } catch (e: Exception) {
            ControlResponse(500, "Internal Server Error", errorJson(e.message ?: "internal error"))
        }
    }

    private fun executeStop(bundle: String?, slotAny: Any?, all: Boolean): JsonObject {
        if (all) {
            val stopped = backend.stopAll()
            return buildJsonObject {
                put("all", true)
                put("stoppedSlots", controlJson.encodeToJsonElement(stopped))
            }
        }
        if (slotAny != null) {
            val slot = when (slotAny) {
                is Number -> slotAny.toInt()
                is String -> slotAny.trim().toIntOrNull()
                else -> null
            } ?: throw HapBadRequestException("invalid slot value: $slotAny")
            val stopped = backend.stopSlot(slot)
            val stoppedList = if (stopped) listOf(slot) else emptyList()
            return buildJsonObject {
                put("slot", slot)
                put("stopped", stopped)
                put("stoppedSlots", controlJson.encodeToJsonElement(stoppedList))
            }
        }
        if (!bundle.isNullOrBlank()) {
            val stopped = backend.stopBundle(bundle)
            return buildJsonObject {
                put("bundleName", bundle)
                put("stoppedSlots", controlJson.encodeToJsonElement(stopped))
            }
        }
        throw HapBadRequestException("specify bundleName, slot, or all=true")
    }

    private fun parseJsonBody(body: String): JsonObject {
        if (body.isBlank()) return JsonObject(emptyMap())
        return try {
            parseObject(body)
        } catch (e: Exception) {
            throw HapBadRequestException("invalid JSON: ${e.message}", e)
        }
    }

    private fun firstNonBlank(obj: JsonObject, vararg keys: String): String? {
        for (k in keys) {
            if (!obj.containsKey(k) || obj[k] == JsonNull) continue
            val v = obj.string(k, "").trim()
            if (v.isNotEmpty()) return v
        }
        return null
    }

    private fun resolveBool(
        obj: JsonObject,
        query: Map<String, String>,
        vararg keys: String,
        default: Boolean
    ): Boolean {
        for (k in keys) {
            if (obj.containsKey(k) && obj[k] != JsonNull) {
                return optBool(obj, k, default)
            }
        }
        for (k in keys) {
            if (query.containsKey(k)) {
                return parseBool(query[k], default)
            }
        }
        return default
    }

    private fun optBool(obj: JsonObject, key: String, default: Boolean): Boolean {
        if (!obj.containsKey(key) || obj[key] == JsonNull) return default
        return when (val v = obj[key].scalar()) {
            is Boolean -> v
            is Number -> v.toInt() != 0
            is String -> parseBool(v, default)
            else -> default
        }
    }

    private fun parseBool(raw: String?, default: Boolean): Boolean {
        if (raw == null) return default
        return when (raw.trim().lowercase()) {
            "true", "1", "yes", "on" -> true
            "false", "0", "no", "off" -> false
            else -> default
        }
    }

    private fun decodeSegment(segment: String): String {
        return try {
            URLDecoder.decode(segment, "UTF-8")
        } catch (_: Exception) {
            segment
        }
    }

    private fun parseQuery(qs: String): Map<String, String> {
        if (qs.isEmpty()) return emptyMap()
        val map = LinkedHashMap<String, String>()
        for (pair in qs.split('&')) {
            val eq = pair.indexOf('=')
            if (eq > 0) {
                val k = URLDecoder.decode(pair.substring(0, eq), "UTF-8")
                val v = URLDecoder.decode(pair.substring(eq + 1), "UTF-8")
                map[k] = v
            } else if (pair.isNotBlank()) {
                val k = URLDecoder.decode(pair, "UTF-8")
                map[k] = "true"
            }
        }
        return map
    }

    private fun tokenizeArgs(line: String): List<String> {
        val out = ArrayList<String>()
        val cur = StringBuilder()
        var quote: Char? = null
        var i = 0
        while (i < line.length) {
            val ch = line[i]
            if (quote != null) {
                if (ch == '\\' && i + 1 < line.length) {
                    cur.append(line[++i])
                } else if (ch == quote) {
                    quote = null
                } else {
                    cur.append(ch)
                }
            } else {
                when {
                    ch.isWhitespace() -> {
                        if (cur.isNotEmpty()) {
                            out.add(cur.toString())
                            cur.setLength(0)
                        }
                    }
                    ch == '"' || ch == '\'' -> quote = ch
                    else -> cur.append(ch)
                }
            }
            i++
        }
        if (cur.isNotEmpty()) {
            out.add(cur.toString())
        }
        return out
    }

    private fun pingData(): JsonObject {
        return buildJsonObject {
            put("pong", true)
            put("service", "hoa-hap-control")
            put("maxSlots", backend.maxSlots)
        }
    }
}
