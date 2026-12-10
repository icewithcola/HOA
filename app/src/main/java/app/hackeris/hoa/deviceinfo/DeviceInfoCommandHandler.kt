package app.hackeris.hoa.deviceinfo

import org.json.JSONArray
import org.json.JSONObject
import java.net.URLDecoder

data class DeviceInfoCommandResult(
    val response: String,
    val closeConnection: Boolean = false
)

data class DeviceInfoHttpResponse(
    val statusCode: Int,
    val statusText: String,
    val jsonBody: String
)

/**
 * Parses and executes both persistent TCP line/JSON commands and HTTP REST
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
            JSONObject(line)
        } catch (e: Exception) {
            return DeviceInfoCommandResult(errorJson("invalid JSON: ${e.message}").toString())
        }

        val cmd = obj.optString("cmd", "").trim().lowercase()
        return when (cmd) {
            "ping" -> DeviceInfoCommandResult(okJson("ping", JSONObject().put("pong", true)).toString())
            "status", "list" -> DeviceInfoCommandResult(okJson(cmd, statusJson(store.getStatus())).toString())
            "get" -> {
                val target = obj.optString("field", "all").trim()
                if (target.isEmpty() || target.equals("all", ignoreCase = true)) {
                    DeviceInfoCommandResult(okJson("get", statusJson(store.getStatus())).toString())
                } else {
                    val field = DeviceInfoField.fromName(target)
                        ?: return DeviceInfoCommandResult(errorJson("unknown field: $target").toString())
                    DeviceInfoCommandResult(okJson("get", fieldSnapshotJson(store.getFieldSnapshot(field))).toString())
                }
            }
            "set", "override" -> {
                val payload = obj.optJSONObject("overrides") ?: obj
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
            "ping" -> DeviceInfoCommandResult(okJson("ping", JSONObject().put("pong", true)).toString())
            "status", "list" -> DeviceInfoCommandResult(okJson(verb, statusJson(store.getStatus())).toString())
            "help" -> DeviceInfoCommandResult(
                okJson(
                    "help",
                    JSONObject().put(
                        "commands",
                        JSONArray(
                            listOf(
                                "ping",
                                "status",
                                "get [field|all]",
                                "set <field> <value>",
                                "reset [field|all]",
                                "quit"
                            )
                        )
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

    fun handleHttp(method: String, rawTarget: String, body: String): DeviceInfoHttpResponse {
        val m = method.trim().uppercase()
        val qIdx = rawTarget.indexOf('?')
        val path = (if (qIdx >= 0) rawTarget.substring(0, qIdx) else rawTarget).trimEnd('/')
            .ifEmpty { "/" }
        val query = if (qIdx >= 0) parseQuery(rawTarget.substring(qIdx + 1)) else emptyMap()

        if (m == "OPTIONS") {
            return DeviceInfoHttpResponse(204, "No Content", "")
        }

        if (m == "GET" && path == "/ping") {
            return DeviceInfoHttpResponse(200, "OK", okJson("ping", JSONObject().put("pong", true)).toString())
        }

        if (m == "GET" && (path == "/" || path == "/status" || path == "/current" || path == "/deviceinfo")) {
            return DeviceInfoHttpResponse(200, "OK", okJson("status", statusJson(store.getStatus())).toString())
        }

        if (m == "GET" && path.startsWith("/deviceinfo/")) {
            val token = path.removePrefix("/deviceinfo/")
            val field = DeviceInfoField.fromName(token)
                ?: return DeviceInfoHttpResponse(404, "Not Found", errorJson("unknown field: $token").toString())
            return DeviceInfoHttpResponse(200, "OK", okJson("field", fieldSnapshotJson(store.getFieldSnapshot(field))).toString())
        }

        if ((m == "POST" || m == "PUT") && (path == "/override" || path == "/set")) {
            if (body.isBlank()) {
                return DeviceInfoHttpResponse(400, "Bad Request", errorJson("empty JSON body").toString())
            }
            val obj = try {
                JSONObject(body)
            } catch (e: Exception) {
                return DeviceInfoHttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
            }
            val payload = obj.optJSONObject("overrides") ?: obj
            val updates = parseOverridesObject(payload, skipCmdKey = false)
                ?: return DeviceInfoHttpResponse(400, "Bad Request", errorJson("unknown or empty override fields").toString())
            return try {
                val status = store.applyOverrides(updates)
                DeviceInfoHttpResponse(200, "OK", okJson("override", statusJson(status)).toString())
            } catch (e: IllegalArgumentException) {
                DeviceInfoHttpResponse(400, "Bad Request", errorJson(e.message ?: "invalid value").toString())
            }
        }

        if ((m == "POST" || m == "PUT") && path.startsWith("/deviceinfo/")) {
            val token = path.removePrefix("/deviceinfo/")
            val field = DeviceInfoField.fromName(token)
                ?: return DeviceInfoHttpResponse(404, "Not Found", errorJson("unknown field: $token").toString())
            val rawVal: Any? = if (body.isNotBlank()) {
                val obj = try {
                    JSONObject(body)
                } catch (e: Exception) {
                    return DeviceInfoHttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
                }
                if (!obj.has("value")) {
                    return DeviceInfoHttpResponse(400, "Bad Request", errorJson("missing 'value' in JSON body").toString())
                }
                val v = obj.opt("value")
                if (v == null || v === JSONObject.NULL) null else v
            } else {
                query["value"]
                    ?: return DeviceInfoHttpResponse(400, "Bad Request", errorJson("missing 'value'").toString())
            }
            return try {
                val status = store.applyOverrides(mapOf(field to rawVal))
                DeviceInfoHttpResponse(200, "OK", okJson("override", statusJson(status)).toString())
            } catch (e: IllegalArgumentException) {
                DeviceInfoHttpResponse(400, "Bad Request", errorJson(e.message ?: "invalid value").toString())
            }
        }

        if (m == "POST" && path == "/reset") {
            val targets = if (body.isNotBlank()) {
                val obj = try {
                    JSONObject(body)
                } catch (e: Exception) {
                    return DeviceInfoHttpResponse(400, "Bad Request", errorJson("invalid JSON: ${e.message}").toString())
                }
                extractResetFields(obj)
                    ?: return DeviceInfoHttpResponse(400, "Bad Request", errorJson("unknown field in reset request").toString())
            } else {
                emptyList()
            }
            val status = store.reset(targets.ifEmpty { null })
            return DeviceInfoHttpResponse(200, "OK", okJson("reset", statusJson(status)).toString())
        }

        if ((m == "POST" && path.startsWith("/reset/")) || (m == "DELETE" && path.startsWith("/deviceinfo/"))) {
            val token = if (path.startsWith("/reset/")) {
                path.removePrefix("/reset/")
            } else {
                path.removePrefix("/deviceinfo/")
            }
            val field = DeviceInfoField.fromName(token)
                ?: return DeviceInfoHttpResponse(404, "Not Found", errorJson("unknown field: $token").toString())
            val status = store.reset(listOf(field))
            return DeviceInfoHttpResponse(200, "OK", okJson("reset", statusJson(status)).toString())
        }

        return DeviceInfoHttpResponse(404, "Not Found", errorJson("unknown endpoint: $m $path").toString())
    }

    private fun parseOverridesObject(obj: JSONObject, skipCmdKey: Boolean): Map<DeviceInfoField, Any?>? {
        val updates = LinkedHashMap<DeviceInfoField, Any?>()
        val keys = obj.keys()
        while (keys.hasNext()) {
            val key = keys.next()
            if (skipCmdKey && key == "cmd") continue
            val field = DeviceInfoField.fromName(key) ?: return null
            val raw = obj.opt(key)
            updates[field] = if (raw == null || raw === JSONObject.NULL) null else raw
        }
        return if (updates.isEmpty()) null else updates
    }

    private fun extractResetFields(obj: JSONObject): List<DeviceInfoField>? {
        if (obj.optBoolean("all", false)) return emptyList()
        val result = ArrayList<DeviceInfoField>()
        if (obj.has("field")) {
            val token = obj.optString("field", "").trim()
            if (token.isNotEmpty() && !token.equals("all", ignoreCase = true)) {
                val f = DeviceInfoField.fromName(token) ?: return null
                result.add(f)
            }
        }
        val arr = obj.optJSONArray("fields")
        if (arr != null) {
            for (i in 0 until arr.length()) {
                val token = arr.optString(i, "").trim()
                if (token.isNotEmpty()) {
                    val f = DeviceInfoField.fromName(token) ?: return null
                    result.add(f)
                }
            }
        }
        return result
    }

    private fun statusJson(status: DeviceInfoStatus): JSONObject {
        val overridesObj = JSONObject()
        val fieldsObj = JSONObject()
        var overrideCount = 0
        for (snap in status.snapshots) {
            if (snap.overridden) {
                overrideCount++
                overridesObj.put(
                    snap.field.jsonName,
                    if (snap.field.isInt) snap.intValue else snap.stringValue
                )
            }
            fieldsObj.put(snap.field.jsonName, fieldSnapshotBody(snap))
        }
        return JSONObject()
            .put("globalSeq", status.globalSeq)
            .put("overrideCount", overrideCount)
            .put("overrides", overridesObj)
            .put("fields", fieldsObj)
    }

    private fun fieldSnapshotJson(snap: DeviceInfoFieldSnapshot): JSONObject {
        return fieldSnapshotBody(snap).put("field", snap.field.jsonName)
    }

    private fun fieldSnapshotBody(snap: DeviceInfoFieldSnapshot): JSONObject {
        val value: Any = if (!snap.overridden) {
            JSONObject.NULL
        } else if (snap.field.isInt) {
            snap.intValue ?: JSONObject.NULL
        } else {
            snap.stringValue ?: JSONObject.NULL
        }
        return JSONObject()
            .put("type", if (snap.field.isInt) "int" else "string")
            .put("overridden", snap.overridden)
            .put("value", value)
            .put("updateCount", snap.updateCount)
    }

    private fun okJson(cmd: String, data: Any?): JSONObject {
        val root = JSONObject().put("ok", true).put("cmd", cmd)
        if (data != null) root.put("data", data)
        return root
    }

    private fun errorJson(msg: String): JSONObject =
        JSONObject().put("ok", false).put("error", msg)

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
