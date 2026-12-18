package app.hackeris.hoa.control

import app.hackeris.hoa.sensor.*
import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.vibrator.VibratorStateStore
import kotlinx.serialization.Serializable
import kotlinx.serialization.json.*
import java.io.IOException
import java.net.URLDecoder

@Serializable
private data class SensorRequest(
    val values: List<Float>? = null,
    val x: Float? = null,
    val y: Float? = null,
    val z: Float? = null,
    val alpha: Float? = null,
    val beta: Float? = null,
    val gamma: Float? = null,
    val accuracy: Int? = null,
    val timestamp: Long? = null
) {
    fun vector(type: HoaSensorType): FloatArray? {
        if (values != null) return values.takeIf { it.size >= type.dataLen }?.take(type.dataLen)?.toFloatArray()
        val angles = if (alpha != null && beta != null && gamma != null) floatArrayOf(alpha, beta, gamma) else null
        if (type == HoaSensorType.ORIENTATION && angles != null) return angles
        return if (x != null && y != null && z != null) floatArrayOf(x, y, z) else angles
    }
}

data class CommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

/**
 * Parses and executes both local line/JSON commands and HTTP REST
 * requests against [SensorStateStore] and optional [VibratorStateStore].
 */
class SensorCommandHandler(
    private val store: SensorStateStore,
    private val vibratorStore: VibratorStateStore? = null,
    private val onVibratorSettingChanged: ((Boolean) -> Unit)? = null,
    private val privateLogSettings: PrivateLogSettings? = null
) {

    fun handleLine(rawLine: String): CommandResult {
        val line = rawLine.trim()
        if (line.isEmpty()) {
            return CommandResult(okJson("noop", null).toString())
        }
        if (line.startsWith("{")) {
            return handleJsonLine(line)
        }
        return handleTextLine(line)
    }

    private fun handleJsonLine(line: String): CommandResult {
        val obj = try {
            parseObject(line)
        } catch (e: Exception) {
            return CommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.string("cmd", "").trim().lowercase()
        return when (cmd) {
            "ping" -> CommandResult(okJson("ping", buildJsonObject { put("pong", true) }).toString())
            "list" -> CommandResult(okJson("list", snapshotsJson(store.getAllSnapshots())).toString())
            "get" -> {
                val target = obj.string("sensor", "all").trim()
                if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    CommandResult(okJson("get", snapshotsJson(store.getAllSnapshots())).toString())
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    CommandResult(okJson("get", snapshotJson(store.getSnapshot(type))).toString())
                }
            }
            "set" -> {
                val sensorToken = obj.string("sensor", "").trim()
                val type = HoaSensorType.fromNameOrId(sensorToken)
                    ?: return CommandResult(errorJson("unknown sensor: $sensorToken").toString())
                val values = extractValuesFromJson(obj, type)
                    ?: return CommandResult(errorJson("missing or invalid values (expected x/y/z, alpha/beta/gamma, or values)").toString())
                val acc = obj.int("accuracy", SensorStateStore.DEFAULT_ACCURACY)
                val ts = obj.long("timestamp", 0L)
                val snap = store.setMockValue(type, values, acc, ts)
                CommandResult(okJson("set", snapshotJson(snap)).toString())
            }
            "batch" -> CommandResult(handleBatchJson(obj).toString())
            "mode" -> {
                val target = obj.string("sensor", "all").trim()
                val modeStr = obj.string("mode", "").trim()
                val mode = SensorMode.fromString(modeStr)
                    ?: return CommandResult(errorJson("unknown mode: $modeStr").toString())
                val snaps = if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    HoaSensorType.entries.map { store.setMode(it, mode) }
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    listOf(store.setMode(type, mode))
                }
                CommandResult(okJson("mode", snapshotsJson(snaps)).toString())
            }
            "reset" -> {
                val target = obj.string("sensor", "all").trim()
                val snaps = if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    store.reset(null)
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    store.reset(type)
                }
                CommandResult(okJson("reset", snapshotsJson(snaps)).toString())
            }
            "vibrator_get", "vibrator_status" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val sinceSeq = obj.long("sinceSeq", 0L).coerceAtLeast(0L)
                val limit = obj.int("limit", VibratorStateStore.MAX_EVENTS)
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson(cmd, controlJson.encodeToJsonElement(status)).toString())
            }
            "vibrator_events" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val sinceSeq = obj.long("sinceSeq", 0L).coerceAtLeast(0L)
                val limit = obj.int("limit", VibratorStateStore.MAX_EVENTS)
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson("vibrator_events", controlJson.encodeToJsonElement(status)).toString())
            }
            "vibrator_clear", "vibrator_reset" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val status = vStore.clearEvents()
                CommandResult(okJson("vibrator_clear", controlJson.encodeToJsonElement(status)).toString())
            }
            "vibrator_setting" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val rawValue = when {
                    obj.containsKey("enabled") -> obj["enabled"].scalar()
                    obj.containsKey("passthroughEnabled") -> obj["passthroughEnabled"].scalar()
                    else -> null
                }
                if (rawValue == null) {
                    val enabled = vStore.isPassthroughEnabled()
                    CommandResult(okJson("vibrator_setting", vibratorSettingJson(enabled)).toString())
                } else {
                    val parsed = parseBooleanValue(rawValue)
                        ?: return CommandResult(errorJson("invalid boolean for vibrator_setting").toString())
                    val status = vStore.setPassthroughEnabled(parsed)
                    onVibratorSettingChanged?.invoke(status.passthroughEnabled)
                    CommandResult(okJson("vibrator_setting", vibratorSettingJson(status.passthroughEnabled)).toString())
                }
            }
            "setting_get" -> CommandResult(getSetting(obj.string("key", "all").trim(), cmd).jsonBody)
            "setting_set" -> CommandResult(setSetting(obj.string("key", "").trim(), obj["value"].scalar(), cmd).jsonBody)
            "quit", "exit" -> CommandResult(okJson("quit", null).toString(), closeConnection = true)
            else -> CommandResult(errorJson("unknown cmd: $cmd").toString())
        }
    }

    private fun handleBatchJson(obj: JsonObject): JsonObject {
        val acc = obj.int("accuracy", SensorStateStore.DEFAULT_ACCURACY)
        val ts = obj.long("timestamp", 0L)
        val entries = obj["sensors"] as? JsonObject ?: obj.filterKeys {
            it != "cmd" && it != "accuracy" && it != "timestamp"
        }
        if (entries.isEmpty()) return errorJson("batch requires at least one sensor entry")
        val updates = entries.map { (key, entry) ->
            val type = HoaSensorType.fromNameOrId(key)
                ?: return errorJson("unknown sensor in batch: $key")
            val values = extractValuesFromJson(entry, type)
                ?: return errorJson("invalid values for $key")
            type to values
        }
        val updated = updates.map { (type, values) -> store.setMockValue(type, values, acc, ts) }
        return okJson("batch", snapshotsJson(updated))
    }

    private fun handleTextLine(line: String): CommandResult {
        val parts = line.split(Regex("\\s+"))
        val verb = parts[0].lowercase()
        return when (verb) {
            "ping" -> CommandResult(okJson("ping", buildJsonObject { put("pong", true) }).toString())
            "list" -> CommandResult(okJson("list", snapshotsJson(store.getAllSnapshots())).toString())
            "help" -> CommandResult(
                okJson(
                    "help",
                    commandHelp(
                        "set <accel|gyro|orientation> <x|alpha> <y|beta> <z|gamma> [accuracy]",
                        "get [sensor|all]",
                        "mode <sensor|all> <mock|hardware>",
                        "reset [sensor|all]",
                        "vibrator get|status [sinceSeq]",
                        "vibrator events [sinceSeq] [limit]",
                        "vibrator clear|reset",
                        "vibrator setting [on|off]",
                        "vibrator on|off",
                        "setting get [vibrator_passthrough|show_private_logs|all]",
                        "setting set <vibrator_passthrough|show_private_logs> <on|off>",
                        "list",
                        "ping",
                        "quit"
                    )
                ).toString()
            )
            "get" -> {
                val target = parts.getOrNull(1) ?: "all"
                if (target.equals("all", ignoreCase = true)) {
                    CommandResult(okJson("get", snapshotsJson(store.getAllSnapshots())).toString())
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    CommandResult(okJson("get", snapshotJson(store.getSnapshot(type))).toString())
                }
            }
            "set" -> {
                if (parts.size < 5) {
                    return CommandResult(errorJson("usage: set <sensor> <x> <y> <z> [accuracy]").toString())
                }
                val type = HoaSensorType.fromNameOrId(parts[1])
                    ?: return CommandResult(errorJson("unknown sensor: ${parts[1]}").toString())
                val x = parseFiniteFloat(parts[2])
                val y = parseFiniteFloat(parts[3])
                val z = parseFiniteFloat(parts[4])
                if (x == null || y == null || z == null) {
                    return CommandResult(errorJson("invalid float values").toString())
                }
                val acc = if (parts.size >= 6) {
                    parts[5].toIntOrNull()
                        ?: return CommandResult(errorJson("invalid accuracy: ${parts[5]}").toString())
                } else {
                    SensorStateStore.DEFAULT_ACCURACY
                }
                val snap = store.setMockValue(type, floatArrayOf(x, y, z), acc)
                CommandResult(okJson("set", snapshotJson(snap)).toString())
            }
            "mode" -> {
                if (parts.size < 3) {
                    return CommandResult(errorJson("usage: mode <sensor|all> <mock|hardware>").toString())
                }
                val target = parts[1]
                val mode = SensorMode.fromString(parts[2])
                    ?: return CommandResult(errorJson("unknown mode: ${parts[2]}").toString())
                val snaps = if (target.equals("all", ignoreCase = true)) {
                    HoaSensorType.entries.map { store.setMode(it, mode) }
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    listOf(store.setMode(type, mode))
                }
                CommandResult(okJson("mode", snapshotsJson(snaps)).toString())
            }
            "reset" -> {
                val target = parts.getOrNull(1) ?: "all"
                val snaps = if (target.equals("all", ignoreCase = true)) {
                    store.reset(null)
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    store.reset(type)
                }
                CommandResult(okJson("reset", snapshotsJson(snaps)).toString())
            }
            "vibrator" -> handleVibratorTextLine(parts)
            "setting" -> handleSettingTextLine(parts)
            "quit", "exit" -> CommandResult(okJson("quit", null).toString(), closeConnection = true)
            else -> CommandResult(errorJson("unknown command: $verb").toString())
        }
    }

    fun handleHttp(method: String, rawTarget: String, body: String): ControlResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget).trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return ControlResponse(204, "No Content")
        }

        if (m == "GET" && (path == "/" || path == "/sensors")) {
            return ControlResponse(200, "OK", okJson("sensors", snapshotsJson(store.getAllSnapshots())))
        }

        if (m == "GET" && path == "/ping") {
            return ControlResponse(200, "OK", okJson("ping", buildJsonObject { put("pong", true) }))
        }

        if (m == "GET" && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown sensor: $token"))
            return ControlResponse(200, "OK", okJson("sensor", snapshotJson(store.getSnapshot(type))))
        }

        if ((m == "POST" || m == "PUT") && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown sensor: $token"))
            val request = try {
                controlJson.decodeFromString<SensorRequest>(body.ifBlank { "{}" })
            } catch (e: IllegalArgumentException) {
                return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
            }
            val values = request.vector(type) ?: extractValuesFromQuery(query, type)
                ?: return ControlResponse(400, "Bad Request", errorJson("missing or invalid values (expected x/y/z, alpha/beta/gamma, or values)"))
            val acc = request.accuracy ?: query["accuracy"]?.toIntOrNull() ?: SensorStateStore.DEFAULT_ACCURACY
            val ts = request.timestamp ?: query["timestamp"]?.toLongOrNull() ?: 0L
            val snap = store.setMockValue(type, values, acc, ts)
            return ControlResponse(200, "OK", okJson("set", snapshotJson(snap)))
        }

        if ((m == "POST" || m == "PUT") && path == "/sensors") {
            val obj = try {
                parseObject(body.ifBlank { "{}" })
            } catch (e: Exception) {
                return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
            }
            val parsed = handleBatchJson(obj)
            val status = if (parsed.boolean("ok", false)) 200 else 400
            val text = if (status == 200) "OK" else "Bad Request"
            return ControlResponse(status, text, parsed)
        }

        if (m == "POST" && path.startsWith("/mode/")) {
            val token = path.removePrefix("/mode/")
            val obj = try {
                parseObject(body.ifBlank { "{}" })
            } catch (e: Exception) {
                return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
            }
            val modeStr = obj.string("mode", query["mode"] ?: "")
            val mode = SensorMode.fromString(modeStr)
                ?: return ControlResponse(400, "Bad Request", errorJson("unknown mode: $modeStr"))
            val snaps = if (token.equals("all", ignoreCase = true)) {
                HoaSensorType.entries.map { store.setMode(it, mode) }
            } else {
                val type = HoaSensorType.fromNameOrId(token)
                    ?: return ControlResponse(404, "Not Found", errorJson("unknown sensor: $token"))
                listOf(store.setMode(type, mode))
            }
            return ControlResponse(200, "OK", okJson("mode", snapshotsJson(snaps)))
        }

        if (m == "DELETE" && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown sensor: $token"))
            val snaps = store.reset(type)
            return ControlResponse(200, "OK", okJson("reset", snapshotsJson(snaps)))
        }

        if (m == "POST" && path == "/reset") {
            val token = if (body.isNotBlank()) {
                try {
                    val reset = parseObject(body)
                    if ("sensor" !in reset) "all" else reset["sensor"]!!.jsonPrimitive.content
                } catch (_: IllegalArgumentException) {
                    return ControlResponse(400, "Bad Request", errorJson("invalid sensor reset"))
                }
            } else {
                query["sensor"] ?: "all"
            }
            val snaps = if (token.equals("all", ignoreCase = true) || token.isBlank()) {
                store.reset(null)
            } else {
                val type = HoaSensorType.fromNameOrId(token)
                    ?: return ControlResponse(404, "Not Found", errorJson("unknown sensor: $token"))
                store.reset(type)
            }
            return ControlResponse(200, "OK", okJson("reset", snapshotsJson(snaps)))
        }

        if (m == "GET" && (path == "/vibrator" || path == "/vibrator/events")) {
            val vStore = vibratorStore
                ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
            val sinceSeq = query["sinceSeq"]?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
            val limit = query["limit"]?.toIntOrNull() ?: VibratorStateStore.MAX_EVENTS
            val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
            val cmdName = if (path == "/vibrator/events") "vibrator_events" else "vibrator_get"
            return ControlResponse(200, "OK", okJson(cmdName, controlJson.encodeToJsonElement(status)))
        }

        if ((m == "POST" && (path == "/vibrator/clear" || path == "/vibrator/reset")) ||
            (m == "DELETE" && path == "/vibrator/events")
        ) {
            val vStore = vibratorStore
                ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
            val status = vStore.clearEvents()
            return ControlResponse(200, "OK", okJson("vibrator_clear", controlJson.encodeToJsonElement(status)))
        }

        if (m == "GET" && (path == "/vibrator/setting" || path == "/settings/vibrator")) {
            val vStore = vibratorStore
                ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
            val enabled = vStore.isPassthroughEnabled()
            return ControlResponse(200, "OK", okJson("vibrator_setting", vibratorSettingJson(enabled)))
        }

        if ((m == "POST" || m == "PUT") && (path == "/vibrator/setting" || path == "/settings/vibrator")) {
            val vStore = vibratorStore
                ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
            val obj = if (body.isNotBlank()) {
                try {
                    parseObject(body)
                } catch (e: Exception) {
                    return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
                }
            } else {
                JsonObject(emptyMap())
            }
            val rawValue: Any? = when {
                obj.containsKey("enabled") -> obj["enabled"].scalar()
                obj.containsKey("passthroughEnabled") -> obj["passthroughEnabled"].scalar()
                query.containsKey("enabled") -> query["enabled"]
                query.containsKey("passthroughEnabled") -> query["passthroughEnabled"]
                else -> null
            }
            val parsed = parseBooleanValue(rawValue)
                ?: return ControlResponse(400, "Bad Request", errorJson("missing or invalid enabled boolean"))
            val status = vStore.setPassthroughEnabled(parsed)
            onVibratorSettingChanged?.invoke(status.passthroughEnabled)
            return ControlResponse(
                200,
                "OK",
                okJson("vibrator_setting", vibratorSettingJson(status.passthroughEnabled))
            )
        }

        if (m == "GET" && path == "/settings") {
            return getSetting("all", "settings")
        }

        if ((m == "POST" || m == "PUT") && path == "/settings") {
            val obj = if (body.isNotBlank()) {
                try {
                    parseObject(body)
                } catch (e: Exception) {
                    return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
                }
            } else {
                JsonObject(emptyMap())
            }
            val rawValue: Any? = when {
                obj.containsKey("vibratorPassthrough") -> obj["vibratorPassthrough"].scalar()
                obj.containsKey("vibratorEnabled") -> obj["vibratorEnabled"].scalar()
                obj.containsKey("passthroughEnabled") -> obj["passthroughEnabled"].scalar()
                query.containsKey("vibratorPassthrough") -> query["vibratorPassthrough"]
                query.containsKey("vibratorEnabled") -> query["vibratorEnabled"]
                query.containsKey("passthroughEnabled") -> query["passthroughEnabled"]
                else -> null
            }
            val showPrivateLogs = if ("showPrivateLogs" in obj) {
                obj["showPrivateLogs"].scalar()
                    ?: return ControlResponse(400, "Bad Request", errorJson("invalid showPrivateLogs boolean"))
            } else query["showPrivateLogs"]
            if (showPrivateLogs != null && rawValue != null) {
                return ControlResponse(400, "Bad Request", errorJson("update one setting per request"))
            }
            return if (showPrivateLogs != null) {
                setSetting("show_private_logs", showPrivateLogs, "settings")
            } else {
                setSetting("vibrator_passthrough", rawValue, "settings")
            }
        }

        return ControlResponse(404, "Not Found", errorJson("unknown endpoint: $m $path"))
    }

    private fun extractValuesFromJson(entry: JsonElement, type: HoaSensorType): FloatArray? = try {
        val request = if (entry is JsonArray) {
            SensorRequest(values = controlJson.decodeFromJsonElement<List<Float>>(entry))
        } else {
            controlJson.decodeFromJsonElement<SensorRequest>(entry)
        }
        request.vector(type)
    } catch (_: IllegalArgumentException) {
        null
    }

    private fun extractValuesFromQuery(query: Map<String, String>, type: HoaSensorType): FloatArray? {
        if (type == HoaSensorType.ORIENTATION) {
            extractTripleFromQuery(query, "alpha", "beta", "gamma")?.let { return it }
        }
        return extractTripleFromQuery(query, "x", "y", "z")
            ?: extractTripleFromQuery(query, "alpha", "beta", "gamma")
    }

    private fun extractTripleFromQuery(query: Map<String, String>, k0: String, k1: String, k2: String): FloatArray? {
        val s0 = query[k0] ?: return null
        val s1 = query[k1] ?: return null
        val s2 = query[k2] ?: return null
        val v0 = parseFiniteFloat(s0) ?: return null
        val v1 = parseFiniteFloat(s1) ?: return null
        val v2 = parseFiniteFloat(s2) ?: return null
        return floatArrayOf(v0, v1, v2)
    }

    private fun parseFiniteFloat(token: String): Float? {
        val f = token.toFloatOrNull() ?: return null
        return if (f.isFinite()) f else null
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
            }
        }
        return map
    }

    private fun snapshotJson(s: SensorSnapshot) = buildJsonObject {
        put("sensorId", s.type.id)
        put("name", s.type.canonicalName)
        put("mode", s.mode.label)
        put("unit", s.type.unit)
        put("accuracy", s.accuracy)
        put("timestampNs", s.timestampNs)
        put("updateCount", s.updateCount)
        put("values", controlJson.encodeToJsonElement(s.values))
        val keys = if (s.type == HoaSensorType.ORIENTATION) listOf("alpha", "beta", "gamma") else listOf("x", "y", "z")
        if (s.values.size >= 3) keys.forEachIndexed { index, key -> put(key, s.values[index]) }
    }

    private fun snapshotsJson(list: List<SensorSnapshot>) = JsonArray(list.map(::snapshotJson))

    private fun handleVibratorTextLine(parts: List<String>): CommandResult {
        val vStore = vibratorStore
            ?: return CommandResult(errorJson("vibrator store not available").toString())
        val sub = parts.getOrNull(1)?.lowercase() ?: "status"
        return when (sub) {
            "get", "status" -> {
                val sinceSeq = parts.getOrNull(2)?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
                val status = vStore.getStatus(sinceSeq = sinceSeq)
                CommandResult(okJson("vibrator_get", controlJson.encodeToJsonElement(status)).toString())
            }
            "events" -> {
                val sinceSeq = parts.getOrNull(2)?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
                val limit = parts.getOrNull(3)?.toIntOrNull() ?: VibratorStateStore.MAX_EVENTS
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson("vibrator_events", controlJson.encodeToJsonElement(status)).toString())
            }
            "clear", "reset" -> {
                val status = vStore.clearEvents()
                CommandResult(okJson("vibrator_clear", controlJson.encodeToJsonElement(status)).toString())
            }
            "on", "enable" -> {
                val status = vStore.setPassthroughEnabled(true)
                onVibratorSettingChanged?.invoke(true)
                CommandResult(okJson("vibrator_setting", vibratorSettingJson(true)).toString())
            }
            "off", "disable" -> {
                val status = vStore.setPassthroughEnabled(false)
                onVibratorSettingChanged?.invoke(false)
                CommandResult(okJson("vibrator_setting", vibratorSettingJson(false)).toString())
            }
            "setting" -> {
                val arg = parts.getOrNull(2)
                if (arg == null) {
                    val enabled = vStore.isPassthroughEnabled()
                    CommandResult(okJson("vibrator_setting", vibratorSettingJson(enabled)).toString())
                } else {
                    val parsed = parseBooleanValue(arg)
                        ?: return CommandResult(errorJson("invalid boolean: $arg").toString())
                    val status = vStore.setPassthroughEnabled(parsed)
                    onVibratorSettingChanged?.invoke(status.passthroughEnabled)
                    CommandResult(okJson("vibrator_setting", vibratorSettingJson(status.passthroughEnabled)).toString())
                }
            }
            else -> CommandResult(errorJson("unknown vibrator command: $sub").toString())
        }
    }

    private fun handleSettingTextLine(parts: List<String>): CommandResult {
        val sub = parts.getOrNull(1)?.lowercase() ?: "get"
        return when (sub) {
            "get" -> CommandResult(getSetting(parts.getOrNull(2) ?: "all", "setting_get").jsonBody)
            "set" -> {
                if (parts.size < 4) {
                    return CommandResult(
                        errorJson("usage: setting set <vibrator_passthrough|show_private_logs> <on|off>").toString()
                    )
                }
                CommandResult(setSetting(parts[2], parts[3], "setting_set").jsonBody)
            }
            else -> CommandResult(errorJson("unknown setting command: $sub").toString())
        }
    }

    private fun getSetting(key: String, cmd: String): ControlResponse {
        val data = mutableMapOf<String, JsonElement>()
        when {
            key.isEmpty() || key.equals("all", ignoreCase = true) -> {
                vibratorStore?.let { data["vibratorPassthrough"] = JsonPrimitive(it.isPassthroughEnabled()) }
                privateLogSettings?.let { data["showPrivateLogs"] = JsonPrimitive(it.isEnabled()) }
                if (data.isEmpty()) {
                    return ControlResponse(503, "Service Unavailable", errorJson("settings not available"))
                }
            }
            isVibratorSettingKey(key) -> {
                val settings = vibratorStore
                    ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
                data["vibratorPassthrough"] = JsonPrimitive(settings.isPassthroughEnabled())
            }
            isPrivateLogSettingKey(key) -> {
                val settings = privateLogSettings
                    ?: return ControlResponse(503, "Service Unavailable", errorJson("HiLog setting not available"))
                data["showPrivateLogs"] = JsonPrimitive(settings.isEnabled())
            }
            else -> return ControlResponse(400, "Bad Request", errorJson("unknown setting key: $key"))
        }
        return ControlResponse(200, "OK", okJson(cmd, JsonObject(data)))
    }

    private fun setSetting(key: String, value: Any?, cmd: String): ControlResponse {
        val data = mutableMapOf<String, JsonElement>()
        when {
            isVibratorSettingKey(key) -> {
                val settings = vibratorStore
                    ?: return ControlResponse(503, "Service Unavailable", errorJson("vibrator store not available"))
                val enabled = parseBooleanValue(value)
                    ?: return ControlResponse(400, "Bad Request", errorJson("missing or invalid vibratorPassthrough boolean"))
                val status = settings.setPassthroughEnabled(enabled)
                onVibratorSettingChanged?.invoke(status.passthroughEnabled)
                data["vibratorPassthrough"] = JsonPrimitive(status.passthroughEnabled)
            }
            isPrivateLogSettingKey(key) -> {
                val settings = privateLogSettings
                    ?: return ControlResponse(503, "Service Unavailable", errorJson("HiLog setting not available"))
                val enabled = if (value is Boolean || value is String) parseBooleanValue(value) else null
                if (enabled == null) {
                    return ControlResponse(400, "Bad Request", errorJson("missing or invalid showPrivateLogs boolean"))
                }
                try {
                    settings.setEnabled(enabled)
                } catch (_: IOException) {
                    return ControlResponse(500, "Internal Server Error", errorJson("could not save HiLog setting"))
                }
                data["showPrivateLogs"] = JsonPrimitive(enabled)
            }
            else -> return ControlResponse(400, "Bad Request", errorJson("unknown setting key: $key"))
        }
        return ControlResponse(200, "OK", okJson(cmd, JsonObject(data)))
    }

    private fun isPrivateLogSettingKey(key: String): Boolean = when (key.lowercase()) {
        "show_private_logs", "showprivatelogs" -> true
        else -> false
    }

    private fun vibratorSettingJson(enabled: Boolean): JsonObject =
        buildJsonObject {
            put("passthroughEnabled", enabled)
            put("enabled", enabled)
        }

    private fun isVibratorSettingKey(key: String): Boolean = when (key.trim().lowercase()) {
        "vibrator_passthrough",
        "vibratorpassthrough",
        "vibrator.passthrough",
        "vibrator",
        "vibrator_enabled",
        "vibratorenabled" -> true
        else -> false
    }

    private fun parseBooleanValue(value: Any?): Boolean? = when (value) {
        is Boolean -> value
        is Number -> when (value.toInt()) {
            0 -> false
            1 -> true
            else -> null
        }
        is String -> when (value.trim().lowercase()) {
            "true", "on", "1", "yes", "enable", "enabled" -> true
            "false", "off", "0", "no", "disable", "disabled" -> false
            else -> null
        }
        else -> null
    }
}
