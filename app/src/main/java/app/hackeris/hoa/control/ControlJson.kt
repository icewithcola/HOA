package app.hackeris.hoa.control

import kotlinx.serialization.json.*

internal val controlJson = Json {
    encodeDefaults = true
    ignoreUnknownKeys = true
}

data class ControlResponse(
    val statusCode: Int,
    val statusText: String,
    val payload: JsonObject? = null
) {
    val jsonBody: String get() = payload?.toString().orEmpty()
}

internal fun okJson(cmd: String, data: JsonElement?) = buildJsonObject {
    put("ok", true)
    put("cmd", cmd)
    if (data != null) put("data", data)
}

internal fun errorJson(message: String) = buildJsonObject {
    put("ok", false)
    put("error", message)
}

internal fun parseObject(text: String) = controlJson.parseToJsonElement(text).jsonObject

internal fun JsonObject.string(key: String, default: String = "") =
    (this[key] as? JsonPrimitive)?.contentOrNull ?: default

internal fun JsonObject.int(key: String, default: Int = 0) = string(key).toIntOrNull() ?: default
internal fun JsonObject.long(key: String, default: Long) = string(key).toLongOrNull() ?: default
internal fun JsonObject.boolean(key: String, default: Boolean) =
    string(key).lowercase().toBooleanStrictOrNull() ?: default

// Preserve the distinction between quoted strings, numbers and booleans for
// the existing state-store APIs, which accept both numeric and textual values.
internal fun JsonElement?.scalar(): Any? = when {
    this !is JsonPrimitive || this is JsonNull -> null
    isString -> content
    else -> booleanOrNull ?: longOrNull ?: doubleOrNull
}

internal fun commandHelp(vararg commands: String) = buildJsonObject {
    put("commands", controlJson.encodeToJsonElement(commands.toList()))
}
