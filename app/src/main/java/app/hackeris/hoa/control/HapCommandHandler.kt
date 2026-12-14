package app.hackeris.hoa.control

import app.hackeris.hoa.hap.HapParseException
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.URLDecoder

data class HapCommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

data class HapHttpResponse(
    val statusCode: Int,
    val statusText: String,
    val jsonBody: String
)

/**
 * Parses and executes both persistent TCP line/JSON commands and HTTP REST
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
            JSONObject(line)
        } catch (e: Exception) {
            return HapCommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.optString("cmd", "").trim().lowercase()
        return try {
            when (cmd) {
                "ping" -> HapCommandResult(okJson("ping", pingData()).toString())
                "list" -> HapCommandResult(okJson("list", summariesJson(backend.listHaps())).toString())
                "info", "get" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val module = firstNonBlank(obj, "moduleName", "module")
                    HapCommandResult(okJson("info", summariesJson(backend.getHap(bundle, module))).toString())
                }
                "slots" -> HapCommandResult(okJson("slots", slotsJson(backend.getSlots())).toString())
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
                    val lines = obj.optInt("lines", 200).coerceIn(1, 2000)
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
                    HapCommandResult(okJson("install", installResultJson(result)).toString())
                }
                "launch" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val module = firstNonBlank(obj, "moduleName", "module")
                    val ability = firstNonBlank(obj, "abilityName", "ability")
                    val forceStop = optBool(obj, "forceStop", optBool(obj, "restart", false))
                    val result = backend.launchHap(bundle, module, ability, forceStop)
                    HapCommandResult(okJson("launch", launchResultJson(result)).toString())
                }
                "stop" -> {
                    val data = executeStop(
                        bundle = firstNonBlank(obj, "bundleName", "bundle"),
                        slotAny = if (obj.has("slot")) obj.opt("slot") else null,
                        all = optBool(obj, "all", false)
                    )
                    HapCommandResult(okJson("stop", data).toString())
                }
                "uninstall" -> {
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: return HapCommandResult(errorJson("missing bundleName").toString())
                    val stopped = backend.uninstallHap(bundle)
                    val data = JSONObject()
                        .put("bundleName", bundle)
                        .put("uninstalled", true)
                        .put("stoppedSlots", intArrayJson(stopped))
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
                "list" -> HapCommandResult(okJson("list", summariesJson(backend.listHaps())).toString())
                "slots" -> HapCommandResult(okJson("slots", slotsJson(backend.getSlots())).toString())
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
                        JSONObject().put(
                            "commands",
                            JSONArray(
                                listOf(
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
                            )
                        )
                    ).toString()
                )
                "info", "get" -> {
                    val bundle = parts.getOrNull(1)
                        ?: return HapCommandResult(errorJson("usage: info <bundleName> [moduleName]").toString())
                    val module = parts.getOrNull(2)
                    HapCommandResult(okJson("info", summariesJson(backend.getHap(bundle, module))).toString())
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
                    HapCommandResult(okJson("install", installResultJson(result)).toString())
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
                    HapCommandResult(okJson("launch", launchResultJson(result)).toString())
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
                    val data = JSONObject()
                        .put("bundleName", bundle)
                        .put("uninstalled", true)
                        .put("stoppedSlots", intArrayJson(stopped))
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

    fun handleHttpBinaryInstall(rawTarget: String, uploadedFile: File): HapHttpResponse {
        val qIdx = rawTarget.indexOf('?')
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()
        return executeHttp {
            val launch = parseBool(query["launch"], false)
            val module = query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
            val ability = query["abilityName"]?.ifBlank { null } ?: query["ability"]?.ifBlank { null }
            val forceStop = parseBool(query["forceStop"] ?: query["restart"], true)
            val result = backend.installFromFile(uploadedFile, launch, module, ability, forceStop)
            HapHttpResponse(200, "OK", okJson("install", installResultJson(result)).toString())
        }
    }

    fun handleHttp(method: String, rawTarget: String, body: String): HapHttpResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget)
            .trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return HapHttpResponse(204, "No Content", "")
        }

        return executeHttp {
            when {
                m == "GET" && path == "/ping" -> {
                    HapHttpResponse(200, "OK", okJson("ping", pingData()).toString())
                }
                m == "GET" && (path == "/" || path == "/haps") -> {
                    HapHttpResponse(200, "OK", okJson("list", summariesJson(backend.listHaps())).toString())
                }
                m == "GET" && path.startsWith("/hap/") -> {
                    val bundle = decodeSegment(path.removePrefix("/hap/"))
                    val module = query["moduleName"]?.ifBlank { null } ?: query["module"]?.ifBlank { null }
                    HapHttpResponse(200, "OK", okJson("info", summariesJson(backend.getHap(bundle, module))).toString())
                }
                m == "GET" && path == "/slots" -> {
                    HapHttpResponse(200, "OK", okJson("slots", slotsJson(backend.getSlots())).toString())
                }
                m == "GET" && path == "/diagnostics" -> {
                    HapHttpResponse(200, "OK", okJson("diagnostics", backend.getDiagnostics()).toString())
                }
                m == "GET" && path == "/boot-timings" -> {
                    val bundle = query["bundleName"]?.ifBlank { null } ?: query["bundle"]?.ifBlank { null }
                    HapHttpResponse(200, "OK", okJson("boot-timings", backend.getBootTimings(bundle)).toString())
                }
                m == "GET" && path == "/native-libs" -> {
                    HapHttpResponse(200, "OK", okJson("native-libs", backend.getNativeLibs()).toString())
                }
                m == "GET" && path == "/logs" -> {
                    val level = query["level"]?.ifBlank { null }
                    val tag = query["tag"]?.ifBlank { null }
                    val lines = query["lines"]?.toIntOrNull()?.coerceIn(1, 2000) ?: 200
                    HapHttpResponse(200, "OK", okJson("logs", backend.getLogs(level, tag, lines)).toString())
                }
                m == "POST" && path == "/elf-cache/clear" -> {
                    val obj = parseJsonBody(body)
                    val bundle = firstNonBlank(obj, "bundleName", "bundle")
                        ?: query["bundleName"]?.ifBlank { null }
                        ?: query["bundle"]?.ifBlank { null }
                    val module = firstNonBlank(obj, "moduleName", "module")
                        ?: query["moduleName"]?.ifBlank { null }
                        ?: query["module"]?.ifBlank { null }
                    HapHttpResponse(200, "OK", okJson("clear-elf-cache", backend.clearElfPatchCache(bundle, module)).toString())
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
                    HapHttpResponse(200, "OK", okJson("install", installResultJson(result)).toString())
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
                    HapHttpResponse(200, "OK", okJson("launch", launchResultJson(result)).toString())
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
                            obj.has("slot") -> obj.opt("slot")
                            query.containsKey("slot") -> query["slot"]
                            else -> null
                        }
                        val bundle = firstNonBlank(obj, "bundleName", "bundle")
                            ?: query["bundleName"]?.ifBlank { null }
                            ?: query["bundle"]?.ifBlank { null }
                        executeStop(bundle, slotVal, all)
                    }
                    HapHttpResponse(200, "OK", okJson("stop", data).toString())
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
                    val data = JSONObject()
                        .put("bundleName", bundle)
                        .put("uninstalled", true)
                        .put("stoppedSlots", intArrayJson(stopped))
                    HapHttpResponse(200, "OK", okJson("uninstall", data).toString())
                }
                else -> HapHttpResponse(404, "Not Found", errorJson("unknown endpoint: $m $path").toString())
            }
        }
    }

    private inline fun executeHttp(block: () -> HapHttpResponse): HapHttpResponse {
        return try {
            block()
        } catch (e: HapControlException) {
            HapHttpResponse(e.statusCode, e.statusText, errorJson(e.message).toString())
        } catch (e: HapParseException) {
            HapHttpResponse(400, "Bad Request", errorJson(e.message ?: "invalid HAP").toString())
        } catch (e: Exception) {
            HapHttpResponse(500, "Internal Server Error", errorJson(e.message ?: "internal error").toString())
        }
    }

    private fun executeStop(bundle: String?, slotAny: Any?, all: Boolean): JSONObject {
        if (all) {
            val stopped = backend.stopAll()
            return JSONObject()
                .put("all", true)
                .put("stoppedSlots", intArrayJson(stopped))
        }
        if (slotAny != null && slotAny != JSONObject.NULL) {
            val slot = when (slotAny) {
                is Number -> slotAny.toInt()
                is String -> slotAny.trim().toIntOrNull()
                else -> null
            } ?: throw HapBadRequestException("invalid slot value: $slotAny")
            val stopped = backend.stopSlot(slot)
            val stoppedList = if (stopped) listOf(slot) else emptyList()
            return JSONObject()
                .put("slot", slot)
                .put("stopped", stopped)
                .put("stoppedSlots", intArrayJson(stoppedList))
        }
        if (!bundle.isNullOrBlank()) {
            val stopped = backend.stopBundle(bundle)
            return JSONObject()
                .put("bundleName", bundle)
                .put("stoppedSlots", intArrayJson(stopped))
        }
        throw HapBadRequestException("specify bundleName, slot, or all=true")
    }

    private fun parseJsonBody(body: String): JSONObject {
        if (body.isBlank()) return JSONObject()
        return try {
            JSONObject(body)
        } catch (e: Exception) {
            throw HapBadRequestException("invalid JSON: ${e.message}", e)
        }
    }

    private fun firstNonBlank(obj: JSONObject, vararg keys: String): String? {
        for (k in keys) {
            if (!obj.has(k) || obj.isNull(k)) continue
            val v = obj.optString(k, "").trim()
            if (v.isNotEmpty()) return v
        }
        return null
    }

    private fun resolveBool(
        obj: JSONObject,
        query: Map<String, String>,
        vararg keys: String,
        default: Boolean
    ): Boolean {
        for (k in keys) {
            if (obj.has(k) && !obj.isNull(k)) {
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

    private fun optBool(obj: JSONObject, key: String, default: Boolean): Boolean {
        if (!obj.has(key) || obj.isNull(key)) return default
        return when (val v = obj.opt(key)) {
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

    private fun pingData(): JSONObject {
        return JSONObject()
            .put("pong", true)
            .put("service", "hoa-hap-control")
            .put("maxSlots", backend.maxSlots)
    }

    private fun okJson(cmd: String, data: Any?): JSONObject {
        val obj = JSONObject()
        obj.put("ok", true)
        obj.put("cmd", cmd)
        if (data != null) {
            obj.put("data", data)
        }
        return obj
    }

    private fun errorJson(msg: String): JSONObject {
        return JSONObject()
            .put("ok", false)
            .put("error", msg)
    }

    private fun summaryJson(s: HapSummary): JSONObject {
        val abilitiesArr = JSONArray()
        for (a in s.abilities) {
            abilitiesArr.put(
                JSONObject()
                    .put("name", a.name)
                    .put("type", a.type)
                    .put("launchType", a.launchType)
                    .put("exported", a.exported)
            )
        }
        val pagesArr = JSONArray()
        for (p in s.pages) pagesArr.put(p)
        return JSONObject()
            .put("bundleName", s.bundleName)
            .put("moduleName", s.moduleName)
            .put("mainAbility", s.mainAbility)
            .put("label", s.label)
            .put("versionName", s.versionName)
            .put("versionCode", s.versionCode)
            .put("type", s.type)
            .put("abilities", abilitiesArr)
            .put("pages", pagesArr)
            .put("runningSlots", intArrayJson(s.runningSlots))
    }

    private fun summariesJson(list: List<HapSummary>): JSONArray {
        val arr = JSONArray()
        for (s in list) arr.put(summaryJson(s))
        return arr
    }

    private fun slotJson(s: HapSlotInfo): JSONObject {
        val obj = JSONObject()
            .put("slot", s.slot)
            .put("state", s.state)
        if (s.pid != null) obj.put("pid", s.pid) else obj.put("pid", JSONObject.NULL)
        if (s.bundleName != null) obj.put("bundleName", s.bundleName) else obj.put("bundleName", JSONObject.NULL)
        if (s.moduleName != null) obj.put("moduleName", s.moduleName) else obj.put("moduleName", JSONObject.NULL)
        if (s.contentDir != null) obj.put("contentDir", s.contentDir) else obj.put("contentDir", JSONObject.NULL)
        if (s.uptimeMs != null) obj.put("uptimeMs", s.uptimeMs) else obj.put("uptimeMs", JSONObject.NULL)
        if (s.rssKb != null) obj.put("rssKb", s.rssKb) else obj.put("rssKb", JSONObject.NULL)
        return obj
    }

    private fun slotsJson(list: List<HapSlotInfo>): JSONArray {
        val arr = JSONArray()
        for (s in list) arr.put(slotJson(s))
        return arr
    }

    private fun launchResultJson(r: HapLaunchResult): JSONObject {
        return JSONObject()
            .put("bundleName", r.bundleName)
            .put("moduleName", r.moduleName)
            .put("abilityName", r.abilityName)
            .put("slot", r.slot)
            .put("stoppedSlots", intArrayJson(r.stoppedSlots))
    }

    private fun installResultJson(r: HapInstallResult): JSONObject {
        val obj = JSONObject()
            .put("hap", summaryJson(r.hap))
            .put("launched", r.launched)
            .put("stoppedSlots", intArrayJson(r.stoppedSlots))
        if (r.launch != null) {
            obj.put("launch", launchResultJson(r.launch))
        } else {
            obj.put("launch", JSONObject.NULL)
        }
        return obj
    }

    private fun intArrayJson(values: List<Int>): JSONArray {
        val arr = JSONArray()
        for (v in values) arr.put(v)
        return arr
    }
}
