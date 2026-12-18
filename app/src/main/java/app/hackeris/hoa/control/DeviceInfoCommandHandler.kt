package app.hackeris.hoa.control

import app.hackeris.hoa.deviceinfo.*
import kotlinx.serialization.json.*
import java.net.URLDecoder

data class DeviceInfoCommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

/**
 * Parses and executes both local line/JSON commands and HTTP REST
 * requests against [DeviceInfoStateStore].
 */
class DeviceInfoCommandHandler(private val store: DeviceInfoStateStore) {

    fun handleLine(rawLine: String): DeviceInfoCommandResult {
        val line = rawLine.trim()
        if (line.isEmpty()) {
            return DeviceInfoCommandResult(okJson("noop", null).toString())
        }
        if (line.startsWith("{")) {
            return handleJsonLine(line)
        }
        return handleTextLine(line)
    }

    private fun handleJsonLine(line: String): DeviceInfoCommandResult {
        val obj = try {
            parseObject(line)
        } catch (e: Exception) {
            return DeviceInfoCommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.string("cmd", "").trim().lowercase()
        return when (cmd) {
            "ping" -> DeviceInfoCommandResult(okJson("ping", buildJsonObject { put("pong", true) }).toString())
            "status", "list" -> DeviceInfoCommandResult(okJson(cmd, statusJson(store.getStatus())).toString())
            "get" -> {
                val target = obj.string("field", "all").trim()
                if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    DeviceInfoCommandResult(okJson("get", statusJson(store.getStatus())).toString())
                } else {
                    val field = DeviceInfoField.fromName(target)
                        ?: return DeviceInfoCommandResult(errorJson("unknown field: $target").toString())
                    DeviceInfoCommandResult(okJson("get", fieldSnapshotJson(store.getFieldSnapshot(field))).toString())
                }
            }
            "set", "override" -> {
                val payload = (obj["overrides"] as? JsonObject) ?: obj
                val updates = parseOverridesObject(payload, skipCmdKey = payload === obj)
                    ?: return DeviceInfoCommandResult(errorJson("invalid or empty override fields").toString())
                try {
                    val status = store.applyOverrides(updates)
                    DeviceInfoCommandResult(okJson(cmd, statusJson(status)).toString())
                } catch (e: IllegalArgumentException) {
                    DeviceInfoCommandResult(errorJson(e.message ?: "invalid value").toString())
                }
            }
            "reset" -> {
                val targets = extractResetFields(obj)
                    ?: return DeviceInfoCommandResult(errorJson("unknown field in reset request").toString())
                val status = store.reset(targets.ifEmpty { null })
                DeviceInfoCommandResult(okJson("reset", statusJson(status)).toString())
            }
            "quit", "exit" -> DeviceInfoCommandResult(okJson("quit", null).toString(), closeConnection = true)
            else -> DeviceInfoCommandResult(errorJson("unknown command: $cmd").toString())
        }
    }

    private fun handleTextLine(line: String): DeviceInfoCommandResult {
        val parts = line.split(Regex("\\s+"), limit = 3)
        val verb = parts[0].lowercase()
        return when (verb) {
            "ping" -> DeviceInfoCommandResult(okJson("ping", buildJsonObject { put("pong", true) }).toString())
            "status", "list" -> DeviceInfoCommandResult(okJson(verb, statusJson(store.getStatus())).toString())
            "help" -> DeviceInfoCommandResult(
                okJson(
                    "help",
                    commandHelp(
                        "ping",
                        "status",
                        "get [field|all]",
                        "set <field> <value>",
                        "reset [field|all]",
                        "quit"
                    )
                ).toString()
            )
            "get" -> {
                val target = parts.getOrNull(1) ?: "all"
                if (target.equals("all", ignoreCase = true)) {
                    DeviceInfoCommandResult(okJson("get", statusJson(store.getStatus())).toString())
                } else {
                    val field = DeviceInfoField.fromName(target)
                        ?: return DeviceInfoCommandResult(errorJson("unknown field: $target").toString())
                    DeviceInfoCommandResult(okJson("get", fieldSnapshotJson(store.getFieldSnapshot(field))).toString())
                }
            }
            "set" -> {
                if (parts.size < 3) {
                    return DeviceInfoCommandResult(errorJson("usage: set <field> <value>").toString())
                }
                val field = DeviceInfoField.fromName(parts[1])
                    ?: return DeviceInfoCommandResult(errorJson("unknown field: ${parts[1]}").toString())
                try {
                    val status = store.applyOverrides(mapOf(field to parts[2]))
                    DeviceInfoCommandResult(okJson("set", statusJson(status)).toString())
                } catch (e: IllegalArgumentException) {
                    DeviceInfoCommandResult(errorJson(e.message ?: "invalid value").toString())
                }
            }
            "reset" -> {
                val target = parts.getOrNull(1) ?: "all"
                val status = if (target.equals("all", ignoreCase = true)) {
                    store.reset(null)
                } else {
                    val field = DeviceInfoField.fromName(target)
                        ?: return DeviceInfoCommandResult(errorJson("unknown field: $target").toString())
                    store.reset(listOf(field))
                }
                DeviceInfoCommandResult(okJson("reset", statusJson(status)).toString())
            }
            "quit", "exit" -> DeviceInfoCommandResult(okJson("quit", null).toString(), closeConnection = true)
            else -> DeviceInfoCommandResult(errorJson("unknown command: $verb").toString())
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

        if (m == "GET" && path == "/ping") {
            return ControlResponse(200, "OK", okJson("ping", buildJsonObject { put("pong", true) }))
        }

        if (m == "GET" && (path == "/" || path == "/status" || path == "/current" || path == "/deviceinfo")) {
            return ControlResponse(200, "OK", okJson("status", statusJson(store.getStatus())))
        }

        if (m == "GET" && path.startsWith("/deviceinfo/")) {
            val token = path.removePrefix("/deviceinfo/")
            val field = DeviceInfoField.fromName(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown field: $token"))
            return ControlResponse(200, "OK", okJson("field", fieldSnapshotJson(store.getFieldSnapshot(field))))
        }

        if ((m == "POST" || m == "PUT") && (path == "/override" || path == "/set")) {
            if (body.isBlank()) {
                return ControlResponse(400, "Bad Request", errorJson("empty JSON body"))
            }
            val obj = try {
                parseObject(body)
            } catch (e: Exception) {
                return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
            }
            val payload = (obj["overrides"] as? JsonObject) ?: obj
            val updates = parseOverridesObject(payload, skipCmdKey = false)
                ?: return ControlResponse(400, "Bad Request", errorJson("unknown or empty override fields"))
            return try {
                val status = store.applyOverrides(updates)
                ControlResponse(200, "OK", okJson("override", statusJson(status)))
            } catch (e: IllegalArgumentException) {
                ControlResponse(400, "Bad Request", errorJson(e.message ?: "invalid value"))
            }
        }

        if ((m == "POST" || m == "PUT") && path.startsWith("/deviceinfo/")) {
            val token = path.removePrefix("/deviceinfo/")
            val field = DeviceInfoField.fromName(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown field: $token"))
            val rawVal: Any? = if (body.isNotBlank()) {
                val obj = try {
                    parseObject(body)
                } catch (e: Exception) {
                    return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
                }
                if (!obj.containsKey("value")) {
                    return ControlResponse(400, "Bad Request", errorJson("missing 'value' in JSON body"))
                }
                val value = obj["value"] as? JsonPrimitive
                    ?: return ControlResponse(400, "Bad Request", errorJson("expected a scalar value"))
                value.scalar()
            } else {
                query["value"]
                    ?: return ControlResponse(400, "Bad Request", errorJson("missing 'value'"))
            }
            return try {
                val status = store.applyOverrides(mapOf(field to rawVal))
                ControlResponse(200, "OK", okJson("override", statusJson(status)))
            } catch (e: IllegalArgumentException) {
                ControlResponse(400, "Bad Request", errorJson(e.message ?: "invalid value"))
            }
        }

        if (m == "POST" && path == "/reset") {
            val targets = if (body.isNotBlank()) {
                val obj = try {
                    parseObject(body)
                } catch (e: Exception) {
                    return ControlResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}"))
                }
                extractResetFields(obj)
                    ?: return ControlResponse(400, "Bad Request", errorJson("unknown field in reset request"))
            } else {
                emptyList()
            }
            val status = store.reset(targets.ifEmpty { null })
            return ControlResponse(200, "OK", okJson("reset", statusJson(status)))
        }

        if ((m == "POST" && path.startsWith("/reset/")) || (m == "DELETE" && path.startsWith("/deviceinfo/"))) {
            val token = if (path.startsWith("/reset/")) {
                path.removePrefix("/reset/")
            } else {
                path.removePrefix("/deviceinfo/")
            }
            val field = DeviceInfoField.fromName(token)
                ?: return ControlResponse(404, "Not Found", errorJson("unknown field: $token"))
            val status = store.reset(listOf(field))
            return ControlResponse(200, "OK", okJson("reset", statusJson(status)))
        }

        return ControlResponse(404, "Not Found", errorJson("unknown endpoint: $m $path"))
    }

    private fun parseOverridesObject(obj: JsonObject, skipCmdKey: Boolean): Map<DeviceInfoField, Any?>? {
        val updates = LinkedHashMap<DeviceInfoField, Any?>()
        for ((key, value) in obj) {
            if (skipCmdKey && key == "cmd") continue
            val field = DeviceInfoField.fromName(key) ?: return null
            if (value !is JsonPrimitive) return null
            updates[field] = value.scalar()
        }
        return if (updates.isEmpty()) null else updates
    }

    private fun extractResetFields(obj: JsonObject): List<DeviceInfoField>? {
        if (obj.boolean("all", false)) return emptyList()
        val result = ArrayList<DeviceInfoField>()
        if (obj.containsKey("field")) {
            val token = (obj["field"] as? JsonPrimitive)?.contentOrNull?.trim() ?: return null
            if (token.isNotEmpty() && !token.equals("all", ignoreCase = true)) {
                val f = DeviceInfoField.fromName(token) ?: return null
                result.add(f)
            }
        }
        if ("fields" in obj) {
            val fields = obj["fields"] as? JsonArray ?: return null
            for (field in fields) {
                val token = (field as? JsonPrimitive)?.contentOrNull?.trim() ?: return null
                if (token.isNotEmpty()) {
                    val f = DeviceInfoField.fromName(token) ?: return null
                    result.add(f)
                }
            }
        }
        return result
    }

    private fun statusJson(status: DeviceInfoStatus) = buildJsonObject {
        val overrides = status.snapshots.filter { it.overridden }
        put("globalSeq", status.globalSeq)
        put("overrideCount", overrides.size)
        putJsonObject("overrides") {
            for (snap in overrides) put(snap.field.jsonName, snap.valueJson())
        }
        putJsonObject("fields") {
            for (snap in status.snapshots) put(snap.field.jsonName, fieldSnapshotJson(snap, false))
        }
    }

    private fun DeviceInfoFieldSnapshot.valueJson() = when {
        !overridden -> JsonNull
        field.isInt -> JsonPrimitive(intValue)
        else -> JsonPrimitive(stringValue)
    }

    private fun fieldSnapshotJson(snap: DeviceInfoFieldSnapshot, includeName: Boolean = true) = buildJsonObject {
        if (includeName) put("field", snap.field.jsonName)
        put("type", if (snap.field.isInt) "int" else "string")
        put("overridden", snap.overridden)
        put("value", snap.valueJson())
        put("updateCount", snap.updateCount)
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
