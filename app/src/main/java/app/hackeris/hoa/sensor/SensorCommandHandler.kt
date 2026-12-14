package app.hackeris.hoa.sensor

import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.vibrator.VibratorStateStore
import org.json.JSONArray
import org.json.JSONObject
import java.io.IOException
import java.net.URLDecoder

data class CommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

data class HttpResponse(
    val statusCode: Int,
    val statusText: String,
    val jsonBody: String
)

/**
 * Parses and executes both persistent TCP line/JSON commands and HTTP REST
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
            JSONObject(line)
        } catch (e: Exception) {
            return CommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.optString("cmd", "").trim().lowercase()
        return when (cmd) {
            "ping" -> CommandResult(okJson("ping", JSONObject().put("pong", true)).toString())
            "list" -> CommandResult(okJson("list", snapshotsJson(store.getAllSnapshots())).toString())
            "get" -> {
                val target = obj.optString("sensor", "all").trim()
                if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    CommandResult(okJson("get", snapshotsJson(store.getAllSnapshots())).toString())
                } else {
                    val type = HoaSensorType.fromNameOrId(target)
                        ?: return CommandResult(errorJson("unknown sensor: $target").toString())
                    CommandResult(okJson("get", snapshotJson(store.getSnapshot(type))).toString())
                }
            }
            "set" -> {
                val sensorToken = obj.optString("sensor", "").trim()
                val type = HoaSensorType.fromNameOrId(sensorToken)
                    ?: return CommandResult(errorJson("unknown sensor: $sensorToken").toString())
                val values = extractValuesFromJson(obj, type)
                    ?: return CommandResult(errorJson("missing or invalid values (expected x/y/z, alpha/beta/gamma, or values)").toString())
                val acc = obj.optInt("accuracy", SensorStateStore.DEFAULT_ACCURACY)
                val ts = obj.optLong("timestamp", 0L)
                val snap = store.setMockValue(type, values, acc, ts)
                CommandResult(okJson("set", snapshotJson(snap)).toString())
            }
            "batch" -> handleBatchJson(obj)
            "mode" -> {
                val target = obj.optString("sensor", "all").trim()
                val modeStr = obj.optString("mode", "").trim()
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
                val target = obj.optString("sensor", "all").trim()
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
                val sinceSeq = obj.optLong("sinceSeq", 0L).coerceAtLeast(0L)
                val limit = obj.optInt("limit", VibratorStateStore.MAX_EVENTS)
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson(cmd, VibratorStateStore.statusToJson(status)).toString())
            }
            "vibrator_events" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val sinceSeq = obj.optLong("sinceSeq", 0L).coerceAtLeast(0L)
                val limit = obj.optInt("limit", VibratorStateStore.MAX_EVENTS)
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson("vibrator_events", VibratorStateStore.statusToJson(status)).toString())
            }
            "vibrator_clear", "vibrator_reset" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val status = vStore.clearEvents()
                CommandResult(okJson("vibrator_clear", VibratorStateStore.statusToJson(status)).toString())
            }
            "vibrator_setting" -> {
                val vStore = vibratorStore
                    ?: return CommandResult(errorJson("vibrator store not available").toString())
                val rawValue = when {
                    obj.has("enabled") -> obj.opt("enabled")
                    obj.has("passthroughEnabled") -> obj.opt("passthroughEnabled")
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
            "setting_get" -> CommandResult(getSetting(obj.optString("key", "all").trim(), cmd).jsonBody)
            "setting_set" -> CommandResult(setSetting(obj.optString("key", "").trim(), obj.opt("value"), cmd).jsonBody)
            "quit", "exit" -> CommandResult(okJson("quit", null).toString(), closeConnection = true)
            else -> CommandResult(errorJson("unknown cmd: $cmd").toString())
        }
    }

    private fun handleBatchJson(obj: JSONObject): CommandResult {
        val acc = obj.optInt("accuracy", SensorStateStore.DEFAULT_ACCURACY)
        val ts = obj.optLong("timestamp", 0L)
        val updated = ArrayList<SensorSnapshot>()

        val sensorsObj = obj.optJSONObject("sensors")
        if (sensorsObj != null) {
            val keys = sensorsObj.keys()
            while (keys.hasNext()) {
                val k = keys.next()
                val type = HoaSensorType.fromNameOrId(k)
                    ?: return CommandResult(errorJson("unknown sensor in batch: $k").toString())
                val entry = sensorsObj.opt(k)
                val vals = extractAnyValues(entry, type)
                    ?: return CommandResult(errorJson("invalid values for $k").toString())
                updated.add(store.setMockValue(type, vals, acc, ts))
            }
        } else {
            val keys = obj.keys()
            while (keys.hasNext()) {
                val k = keys.next()
                if (k == "cmd" || k == "accuracy" || k == "timestamp") continue
                val type = HoaSensorType.fromNameOrId(k)
                    ?: return CommandResult(errorJson("unknown sensor in batch: $k").toString())
                val entry = obj.opt(k)
                val vals = extractAnyValues(entry, type)
                    ?: return CommandResult(errorJson("invalid values for $k").toString())
                updated.add(store.setMockValue(type, vals, acc, ts))
            }
        }

        if (updated.isEmpty()) {
            return CommandResult(errorJson("batch requires at least one sensor entry").toString())
        }
        return CommandResult(okJson("batch", snapshotsJson(updated)).toString())
    }

    private fun handleTextLine(line: String): CommandResult {
        val parts = line.split(Regex("\\s+"))
        val verb = parts[0].lowercase()
        return when (verb) {
            "ping" -> CommandResult(okJson("ping", JSONObject().put("pong", true)).toString())
            "list" -> CommandResult(okJson("list", snapshotsJson(store.getAllSnapshots())).toString())
            "help" -> CommandResult(
                okJson(
                    "help",
                    JSONObject().put(
                        "commands",
                        JSONArray(
                            listOf(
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
                        )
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

    fun handleHttp(method: String, rawTarget: String, body: String): HttpResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget).trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return HttpResponse(204, "No Content", "")
        }

        if (m == "GET" && (path == "/" || path == "/sensors")) {
            return HttpResponse(200, "OK", okJson("sensors", snapshotsJson(store.getAllSnapshots())).toString())
        }

        if (m == "GET" && path == "/ping") {
            return HttpResponse(200, "OK", okJson("ping", JSONObject().put("pong", true)).toString())
        }

        if (m == "GET" && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return HttpResponse(404, "Not Found", errorJson("unknown sensor: $token").toString())
            return HttpResponse(200, "OK", okJson("sensor", snapshotJson(store.getSnapshot(type))).toString())
        }

        if ((m == "POST" || m == "PUT") && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return HttpResponse(404, "Not Found", errorJson("unknown sensor: $token").toString())
            val obj = if (body.isNotBlank()) {
                try {
                    JSONObject(body)
                } catch (e: Exception) {
                    return HttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
                }
            } else {
                JSONObject()
            }
            val values = extractValuesFromJson(obj, type) ?: extractValuesFromQuery(query, type)
                ?: return HttpResponse(400, "Bad Request", errorJson("missing or invalid values (expected x/y/z, alpha/beta/gamma, or values)").toString())
            val acc = if (obj.has("accuracy")) {
                obj.optInt("accuracy", SensorStateStore.DEFAULT_ACCURACY)
            } else {
                query["accuracy"]?.toIntOrNull() ?: SensorStateStore.DEFAULT_ACCURACY
            }
            val ts = if (obj.has("timestamp")) {
                obj.optLong("timestamp", 0L)
            } else {
                query["timestamp"]?.toLongOrNull() ?: 0L
            }
            val snap = store.setMockValue(type, values, acc, ts)
            return HttpResponse(200, "OK", okJson("set", snapshotJson(snap)).toString())
        }

        if ((m == "POST" || m == "PUT") && path == "/sensors") {
            val obj = try {
                JSONObject(body.ifBlank { "{}" })
            } catch (e: Exception) {
                return HttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
            }
            val res = handleBatchJson(obj)
            val parsed = JSONObject(res.response)
            val status = if (parsed.optBoolean("ok", false)) 200 else 400
            val text = if (status == 200) "OK" else "Bad Request"
            return HttpResponse(status, text, res.response)
        }

        if (m == "POST" && path.startsWith("/mode/")) {
            val token = path.removePrefix("/mode/")
            val obj = try {
                JSONObject(body.ifBlank { "{}" })
            } catch (e: Exception) {
                return HttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
            }
            val modeStr = obj.optString("mode", query["mode"] ?: "")
            val mode = SensorMode.fromString(modeStr)
                ?: return HttpResponse(400, "Bad Request", errorJson("unknown mode: $modeStr").toString())
            val snaps = if (token.equals("all", ignoreCase = true)) {
                HoaSensorType.entries.map { store.setMode(it, mode) }
            } else {
                val type = HoaSensorType.fromNameOrId(token)
                    ?: return HttpResponse(404, "Not Found", errorJson("unknown sensor: $token").toString())
                listOf(store.setMode(type, mode))
            }
            return HttpResponse(200, "OK", okJson("mode", snapshotsJson(snaps)).toString())
        }

        if (m == "DELETE" && path.startsWith("/sensor/")) {
            val token = path.removePrefix("/sensor/")
            val type = HoaSensorType.fromNameOrId(token)
                ?: return HttpResponse(404, "Not Found", errorJson("unknown sensor: $token").toString())
            val snaps = store.reset(type)
            return HttpResponse(200, "OK", okJson("reset", snapshotsJson(snaps)).toString())
        }

        if (m == "POST" && path == "/reset") {
            val token = if (body.isNotBlank()) {
                try {
                    JSONObject(body).optString("sensor", "all")
                } catch (_: Exception) {
                    "all"
                }
            } else {
                query["sensor"] ?: "all"
            }
            val snaps = if (token.equals("all", ignoreCase = true) || token.isBlank()) {
                store.reset(null)
            } else {
                val type = HoaSensorType.fromNameOrId(token)
                    ?: return HttpResponse(404, "Not Found", errorJson("unknown sensor: $token").toString())
                store.reset(type)
            }
            return HttpResponse(200, "OK", okJson("reset", snapshotsJson(snaps)).toString())
        }

        if (m == "GET" && (path == "/vibrator" || path == "/vibrator/events")) {
            val vStore = vibratorStore
                ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
            val sinceSeq = query["sinceSeq"]?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
            val limit = query["limit"]?.toIntOrNull() ?: VibratorStateStore.MAX_EVENTS
            val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
            val cmdName = if (path == "/vibrator/events") "vibrator_events" else "vibrator_get"
            return HttpResponse(200, "OK", okJson(cmdName, VibratorStateStore.statusToJson(status)).toString())
        }

        if ((m == "POST" && (path == "/vibrator/clear" || path == "/vibrator/reset")) ||
            (m == "DELETE" && path == "/vibrator/events")
        ) {
            val vStore = vibratorStore
                ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
            val status = vStore.clearEvents()
            return HttpResponse(200, "OK", okJson("vibrator_clear", VibratorStateStore.statusToJson(status)).toString())
        }

        if (m == "GET" && (path == "/vibrator/setting" || path == "/settings/vibrator")) {
            val vStore = vibratorStore
                ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
            val enabled = vStore.isPassthroughEnabled()
            return HttpResponse(200, "OK", okJson("vibrator_setting", vibratorSettingJson(enabled)).toString())
        }

        if ((m == "POST" || m == "PUT") && (path == "/vibrator/setting" || path == "/settings/vibrator")) {
            val vStore = vibratorStore
                ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
            val obj = if (body.isNotBlank()) {
                try {
                    JSONObject(body)
                } catch (e: Exception) {
                    return HttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
                }
            } else {
                JSONObject()
            }
            val rawValue: Any? = when {
                obj.has("enabled") -> obj.opt("enabled")
                obj.has("passthroughEnabled") -> obj.opt("passthroughEnabled")
                query.containsKey("enabled") -> query["enabled"]
                query.containsKey("passthroughEnabled") -> query["passthroughEnabled"]
                else -> null
            }
            val parsed = parseBooleanValue(rawValue)
                ?: return HttpResponse(400, "Bad Request", errorJson("missing or invalid enabled boolean").toString())
            val status = vStore.setPassthroughEnabled(parsed)
            onVibratorSettingChanged?.invoke(status.passthroughEnabled)
            return HttpResponse(
                200,
                "OK",
                okJson("vibrator_setting", vibratorSettingJson(status.passthroughEnabled)).toString()
            )
        }

        if (m == "GET" && path == "/settings") {
            return getSetting("all", "settings")
        }

        if ((m == "POST" || m == "PUT") && path == "/settings") {
            val obj = if (body.isNotBlank()) {
                try {
                    JSONObject(body)
                } catch (e: Exception) {
                    return HttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
                }
            } else {
                JSONObject()
            }
            val rawValue: Any? = when {
                obj.has("vibratorPassthrough") -> obj.opt("vibratorPassthrough")
                obj.has("vibratorEnabled") -> obj.opt("vibratorEnabled")
                obj.has("passthroughEnabled") -> obj.opt("passthroughEnabled")
                query.containsKey("vibratorPassthrough") -> query["vibratorPassthrough"]
                query.containsKey("vibratorEnabled") -> query["vibratorEnabled"]
                query.containsKey("passthroughEnabled") -> query["passthroughEnabled"]
                else -> null
            }
            val showPrivateLogs = if (obj.has("showPrivateLogs")) obj.opt("showPrivateLogs") else query["showPrivateLogs"]
            if (showPrivateLogs != null && rawValue != null) {
                return HttpResponse(400, "Bad Request", errorJson("update one setting per request").toString())
            }
            return if (showPrivateLogs != null) {
                setSetting("show_private_logs", showPrivateLogs, "settings")
            } else {
                setSetting("vibrator_passthrough", rawValue, "settings")
            }
        }

        return HttpResponse(404, "Not Found", errorJson("unknown endpoint: $m $path").toString())
    }

    private fun extractAnyValues(entry: Any?, type: HoaSensorType): FloatArray? = when (entry) {
        is JSONObject -> extractValuesFromJson(entry, type)
        is JSONArray -> extractFloatArray(entry, type.dataLen)
        else -> null
    }

    private fun extractValuesFromJson(obj: JSONObject, type: HoaSensorType): FloatArray? {
        val arr = obj.optJSONArray("values")
        if (arr != null) {
            return extractFloatArray(arr, type.dataLen)
        }
        if (type == HoaSensorType.ORIENTATION) {
            extractTripleFromJson(obj, "alpha", "beta", "gamma")?.let { return it }
        }
        return extractTripleFromJson(obj, "x", "y", "z")
            ?: extractTripleFromJson(obj, "alpha", "beta", "gamma")
    }

    private fun extractTripleFromJson(obj: JSONObject, k0: String, k1: String, k2: String): FloatArray? {
        if (!obj.has(k0) || !obj.has(k1) || !obj.has(k2)) return null
        val v0 = parseFiniteDouble(obj.opt(k0)) ?: return null
        val v1 = parseFiniteDouble(obj.opt(k1)) ?: return null
        val v2 = parseFiniteDouble(obj.opt(k2)) ?: return null
        return floatArrayOf(v0.toFloat(), v1.toFloat(), v2.toFloat())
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

    private fun extractFloatArray(arr: JSONArray, requiredLen: Int): FloatArray? {
        if (arr.length() < requiredLen) return null
        val out = FloatArray(requiredLen)
        for (i in 0 until requiredLen) {
            val d = parseFiniteDouble(arr.opt(i)) ?: return null
            out[i] = d.toFloat()
        }
        return out
    }

    private fun parseFiniteDouble(value: Any?): Double? {
        val d = when (value) {
            is Number -> value.toDouble()
            is String -> value.toDoubleOrNull()
            else -> null
        } ?: return null
        return if (d.isFinite()) d else null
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

    private fun snapshotJson(s: SensorSnapshot): JSONObject {
        val vals = JSONArray()
        for (v in s.values) vals.put(v.toDouble())
        val obj = JSONObject()
            .put("sensorId", s.type.id)
            .put("name", s.type.canonicalName)
            .put("mode", s.mode.label)
            .put("unit", s.type.unit)
            .put("accuracy", s.accuracy)
            .put("timestampNs", s.timestampNs)
            .put("updateCount", s.updateCount)
            .put("values", vals)
        if (s.values.size >= 3) {
            if (s.type == HoaSensorType.ORIENTATION) {
                obj.put("alpha", s.values[0].toDouble())
                    .put("beta", s.values[1].toDouble())
                    .put("gamma", s.values[2].toDouble())
            } else {
                obj.put("x", s.values[0].toDouble())
                    .put("y", s.values[1].toDouble())
                    .put("z", s.values[2].toDouble())
            }
        }
        return obj
    }

    private fun snapshotsJson(list: List<SensorSnapshot>): JSONArray {
        val arr = JSONArray()
        for (s in list) arr.put(snapshotJson(s))
        return arr
    }

    private fun handleVibratorTextLine(parts: List<String>): CommandResult {
        val vStore = vibratorStore
            ?: return CommandResult(errorJson("vibrator store not available").toString())
        val sub = parts.getOrNull(1)?.lowercase() ?: "status"
        return when (sub) {
            "get", "status" -> {
                val sinceSeq = parts.getOrNull(2)?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
                val status = vStore.getStatus(sinceSeq = sinceSeq)
                CommandResult(okJson("vibrator_get", VibratorStateStore.statusToJson(status)).toString())
            }
            "events" -> {
                val sinceSeq = parts.getOrNull(2)?.toLongOrNull()?.coerceAtLeast(0L) ?: 0L
                val limit = parts.getOrNull(3)?.toIntOrNull() ?: VibratorStateStore.MAX_EVENTS
                val status = vStore.getStatus(sinceSeq = sinceSeq, limit = limit)
                CommandResult(okJson("vibrator_events", VibratorStateStore.statusToJson(status)).toString())
            }
            "clear", "reset" -> {
                val status = vStore.clearEvents()
                CommandResult(okJson("vibrator_clear", VibratorStateStore.statusToJson(status)).toString())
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

    private fun getSetting(key: String, cmd: String): HttpResponse {
        val data = JSONObject()
        when {
            key.isEmpty() || key.equals("all", ignoreCase = true) -> {
                vibratorStore?.let { data.put("vibratorPassthrough", it.isPassthroughEnabled()) }
                privateLogSettings?.let { data.put("showPrivateLogs", it.isEnabled()) }
                if (data.length() == 0) {
                    return HttpResponse(503, "Service Unavailable", errorJson("settings not available").toString())
                }
            }
            isVibratorSettingKey(key) -> {
                val settings = vibratorStore
                    ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
                data.put("vibratorPassthrough", settings.isPassthroughEnabled())
            }
            isPrivateLogSettingKey(key) -> {
                val settings = privateLogSettings
                    ?: return HttpResponse(503, "Service Unavailable", errorJson("HiLog setting not available").toString())
                data.put("showPrivateLogs", settings.isEnabled())
            }
            else -> return HttpResponse(400, "Bad Request", errorJson("unknown setting key: $key").toString())
        }
        return HttpResponse(200, "OK", okJson(cmd, data).toString())
    }

    private fun setSetting(key: String, value: Any?, cmd: String): HttpResponse {
        val data = JSONObject()
        when {
            isVibratorSettingKey(key) -> {
                val settings = vibratorStore
                    ?: return HttpResponse(503, "Service Unavailable", errorJson("vibrator store not available").toString())
                val enabled = parseBooleanValue(value)
                    ?: return HttpResponse(400, "Bad Request", errorJson("missing or invalid vibratorPassthrough boolean").toString())
                val status = settings.setPassthroughEnabled(enabled)
                onVibratorSettingChanged?.invoke(status.passthroughEnabled)
                data.put("vibratorPassthrough", status.passthroughEnabled)
            }
            isPrivateLogSettingKey(key) -> {
                val settings = privateLogSettings
                    ?: return HttpResponse(503, "Service Unavailable", errorJson("HiLog setting not available").toString())
                val enabled = if (value is Boolean || value is String) parseBooleanValue(value) else null
                if (enabled == null) {
                    return HttpResponse(400, "Bad Request", errorJson("missing or invalid showPrivateLogs boolean").toString())
                }
                try {
                    settings.setEnabled(enabled)
                } catch (_: IOException) {
                    return HttpResponse(500, "Internal Server Error", errorJson("could not save HiLog setting").toString())
                }
                data.put("showPrivateLogs", enabled)
            }
            else -> return HttpResponse(400, "Bad Request", errorJson("unknown setting key: $key").toString())
        }
        return HttpResponse(200, "OK", okJson(cmd, data).toString())
    }

    private fun isPrivateLogSettingKey(key: String): Boolean = when (key.lowercase()) {
        "show_private_logs", "showprivatelogs" -> true
        else -> false
    }

    private fun vibratorSettingJson(enabled: Boolean): JSONObject =
        JSONObject()
            .put("passthroughEnabled", enabled)
            .put("enabled", enabled)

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
