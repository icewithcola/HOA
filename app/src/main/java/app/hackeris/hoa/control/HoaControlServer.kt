package app.hackeris.hoa.control

import io.ktor.http.*
import io.ktor.serialization.kotlinx.json.json
import io.ktor.server.plugins.contentnegotiation.ContentNegotiation
import kotlinx.serialization.json.JsonObject
import io.ktor.server.application.*
import io.ktor.server.cio.CIO
import io.ktor.server.engine.embeddedServer
import io.ktor.server.request.*
import io.ktor.server.response.*
import io.ktor.utils.io.*
import io.ktor.utils.io.core.readBytes
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.withContext
import java.io.File

const val DEFAULT_CONTROL_PORT = 8711
private const val MAX_JSON_BYTES = 1024 * 1024L

class HoaControlServer(
    private val sensors: SensorCommandHandler,
    private val device: DeviceInfoCommandHandler,
    private val hap: HapCommandHandler,
    private val debug: DebugCommandHandler,
    private val tempDir: File,
    port: Int = DEFAULT_CONTROL_PORT,
    bindHost: String = "0.0.0.0",
    private val maxUploadBytes: Long = 512L * 1024 * 1024
) {
    private companion object {
        val DEBUG_RESOURCES = setOf("debug", "tree", "dump", "screenshot", "shot", "screencap", "slot")
        val DEVICE_RESOURCES = setOf("deviceinfo", "override", "set", "status", "current")
        val SENSOR_RESOURCES = setOf("", "ping", "sensor", "sensors", "mode", "reset", "settings", "vibrator")
    }

    private val engine = embeddedServer(CIO, host = bindHost, port = port) {
        install(ContentNegotiation) { json(controlJson) }
        intercept(ApplicationCallPipeline.Call) {
            withContext(Dispatchers.IO) { serve(call) }
        }
    }

    var localPort = -1
        private set

    fun start() {
        tempDir.listFiles()?.filter { it.name.startsWith("hap_upload_") && it.extension == "hap" }
            ?.forEach { it.delete() }
        engine.start(wait = false)
        localPort = runBlocking { engine.resolvedConnectors().single().port }
    }

    fun stop() = engine.stop(100, 1000)

    private suspend fun ApplicationCall.sendJson(code: Int, payload: JsonObject?) {
        val status = HttpStatusCode.fromValue(code)
        if (payload == null) respond(status) else respond(status, payload)
    }

    private suspend fun ApplicationCall.errorResponse(code: Int, message: String) =
        sendJson(code, errorJson(message))

    private suspend fun serve(call: ApplicationCall) = with(call) {
        response.header(HttpHeaders.AccessControlAllowOrigin, "*")
        response.header(HttpHeaders.AccessControlAllowMethods, "GET, POST, PUT, DELETE, OPTIONS")
        response.header(HttpHeaders.AccessControlAllowHeaders, "Content-Type")
        val method = request.httpMethod.value
        val uri = request.uri
        val path = uri.substringBefore('?').trimEnd('/')
        if (path == "/install" && (method == "POST" || method == "PUT") &&
            !request.contentType().match(ContentType.Application.Json)) {
            return@with upload(uri)
        }
        if ((request.contentLength() ?: 0) > MAX_JSON_BYTES) {
            return@with errorResponse(413, "JSON body too large")
        }
        val bytes = receiveChannel().readRemaining(MAX_JSON_BYTES + 1).readBytes()
        if (bytes.size > MAX_JSON_BYTES) return@with errorResponse(413, "JSON body too large")
        val body = bytes.decodeToString()

        // Preserve raw query strings for the existing REST handlers.
        val resource = path.removePrefix("/").substringBefore('/')
        when {
            resource in DEBUG_RESOURCES -> {
                val target = if (path.startsWith("/debug/")) uri.removePrefix("/debug") else uri
                val result = debug.handleHttp(method, target, body)
                if (result.payload != null) {
                    sendJson(result.statusCode, result.payload)
                } else {
                    respondBytes(result.body, ContentType.parse(result.contentType), HttpStatusCode.fromValue(result.statusCode))
                }
            }
            resource in DEVICE_RESOURCES || path.startsWith("/reset/") -> {
                val target = when {
                    (method == "GET" && path == "/deviceinfo/ping") || (method == "POST" && path == "/deviceinfo/reset") ->
                        uri.removePrefix("/deviceinfo")
                    else -> uri
                }
                val result = device.handleHttp(method, target, body)
                sendJson(result.statusCode, result.payload)
            }
            resource in SENSOR_RESOURCES -> {
                val result = sensors.handleHttp(method, uri, body)
                sendJson(result.statusCode, result.payload)
            }
            else -> {
                val target = if (path == "/hap/ping" && method == "GET") uri.removePrefix("/hap") else uri
                val result = hap.handleHttp(method, target, body)
                sendJson(result.statusCode, result.payload)
            }
        }
    }

    private suspend fun ApplicationCall.upload(uri: String) {
        val length = request.contentLength()
        if (length == null && !request.headers[HttpHeaders.TransferEncoding].equals("chunked", true)) {
            return errorResponse(411, "Missing upload length")
        }
        if (length != null && length > maxUploadBytes) return errorResponse(413, "Upload too large")
        tempDir.mkdirs()
        val file = File.createTempFile("hap_upload_", ".hap", tempDir)
        try {
            val input = receiveChannel()
            val buffer = ByteArray(65536)
            var size = 0L
            file.outputStream().use { output ->
                while (true) {
                    val count = input.readAvailable(buffer)
                    if (count < 0) break
                    size += count
                    if (size > maxUploadBytes) return errorResponse(413, "Upload too large")
                    output.write(buffer, 0, count)
                }
            }
            if (size == 0L || (length != null && size != length)) {
                return errorResponse(400, "Empty or incomplete upload")
            }
            val result = hap.handleHttpBinaryInstall(uri, file)
            sendJson(result.statusCode, result.payload)
        } finally {
            file.delete()
        }
    }
}
