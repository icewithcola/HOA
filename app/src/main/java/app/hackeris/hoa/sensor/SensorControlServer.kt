package app.hackeris.hoa.sensor

import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.vibrator.VibratorStateStore
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.io.OutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.atomic.AtomicBoolean

/**
 * Dual-protocol TCP/HTTP server that listens on a configurable port and lets
 * external tools read and inject sensor values into [SensorStateStore].
 *
 * Protocol auto-detection on the first line of each connection:
 *   - HTTP (`GET `, `POST `, `PUT `, `DELETE `, `OPTIONS `): single request/response
 *     returning JSON with CORS headers.
 *   - Persistent TCP line / JSON protocol: stays open for high-rate streaming
 *     until the client closes the connection or sends `quit`.
 */
class SensorControlServer(
    private val store: SensorStateStore,
    val port: Int = DEFAULT_SENSOR_PORT,
    private val bindHost: String = "0.0.0.0",
    private val logger: (String) -> Unit = {},
    private val vibratorStore: VibratorStateStore? = null,
    private val onVibratorSettingChanged: ((Boolean) -> Unit)? = null,
    private val privateLogSettings: PrivateLogSettings? = null
) : Runnable {

    private val running = AtomicBoolean(false)
    private val clients = CopyOnWriteArrayList<Socket>()
    private var serverSocket: ServerSocket? = null
    private var acceptThread: Thread? = null

    val handler = SensorCommandHandler(store, vibratorStore, onVibratorSettingChanged, privateLogSettings)

    @Volatile
    var localPort: Int = -1
        private set

    fun start() {
        if (running.get()) return
        val ss = ServerSocket(port, 16, InetAddress.getByName(bindHost))
        ss.reuseAddress = true
        serverSocket = ss
        localPort = ss.localPort
        running.set(true)
        acceptThread = Thread(this, "hoa-sensor-server").apply {
            isDaemon = true
            start()
        }
        logger("Sensor control server listening on $bindHost:$localPort")
    }

    override fun run() {
        while (running.get()) {
            try {
                val client = serverSocket?.accept() ?: break
                client.tcpNoDelay = true
                clients.add(client)
                Thread({ handleClient(client) }, "hoa-sensor-client-${client.port}").apply {
                    isDaemon = true
                    start()
                }
            } catch (e: Exception) {
                if (running.get()) {
                    logger("Accept error: ${e.message}")
                }
            }
        }
    }

    private fun handleClient(client: Socket) {
        try {
            val input = BufferedInputStream(client.getInputStream())
            val output = client.getOutputStream()

            val firstLine = readLineCrLf(input) ?: return
            if (isHttpRequestLine(firstLine)) {
                handleHttpConnection(firstLine, input, output)
                return
            }

            // Persistent TCP line/JSON session
            if (firstLine.isNotBlank()) {
                val res = handler.handleLine(firstLine)
                writeLine(output, res.response)
                if (res.closeConnection) return
            }

            while (running.get()) {
                val line = readLineCrLf(input) ?: break
                if (line.isBlank()) continue
                val res = handler.handleLine(line)
                writeLine(output, res.response)
                if (res.closeConnection) break
            }
        } catch (_: Exception) {
            // Client closed or timed out
        } finally {
            clients.remove(client)
            try { client.close() } catch (_: Exception) {}
        }
    }

    private fun handleHttpConnection(
        requestLine: String,
        input: InputStream,
        output: OutputStream
    ) {
        val tokens = requestLine.trim().split(Regex("\\s+"))
        val method = tokens.getOrNull(0) ?: "GET"
        val target = tokens.getOrNull(1) ?: "/"

        var contentLength = 0
        while (true) {
            val header = readLineCrLf(input) ?: break
            if (header.isEmpty()) break
            val colon = header.indexOf(':')
            if (colon > 0) {
                val name = header.substring(0, colon).trim()
                val value = header.substring(colon + 1).trim()
                if (name.equals("Content-Length", ignoreCase = true)) {
                    contentLength = value.toIntOrNull()?.coerceIn(0, MAX_HTTP_BODY_BYTES) ?: 0
                }
            }
        }

        val body = if (contentLength > 0) {
            val buf = ByteArray(contentLength)
            var read = 0
            while (read < contentLength) {
                val n = input.read(buf, read, contentLength - read)
                if (n < 0) break
                read += n
            }
            String(buf, 0, read, Charsets.UTF_8)
        } else {
            ""
        }

        val resp = handler.handleHttp(method, target, body)
        val bodyBytes = resp.jsonBody.toByteArray(Charsets.UTF_8)
        val headers = buildString {
            append("HTTP/1.1 ").append(resp.statusCode).append(' ').append(resp.statusText).append("\r\n")
            append("Content-Type: application/json; charset=utf-8\r\n")
            append("Access-Control-Allow-Origin: *\r\n")
            append("Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n")
            append("Access-Control-Allow-Headers: Content-Type\r\n")
            append("Content-Length: ").append(bodyBytes.size).append("\r\n")
            append("Connection: close\r\n\r\n")
        }
        output.write(headers.toByteArray(Charsets.US_ASCII))
        output.write(bodyBytes)
        output.flush()
    }

    private fun isHttpRequestLine(line: String): Boolean {
        return line.startsWith("GET ") ||
            line.startsWith("POST ") ||
            line.startsWith("PUT ") ||
            line.startsWith("DELETE ") ||
            line.startsWith("OPTIONS ")
    }

    private fun readLineCrLf(input: InputStream): String? {
        val baos = ByteArrayOutputStream(128)
        var gotByte = false
        while (baos.size() < MAX_LINE_BYTES) {
            val b = input.read()
            if (b < 0) {
                return if (gotByte) baos.toString("UTF-8") else null
            }
            gotByte = true
            if (b == '\n'.code) break
            if (b != '\r'.code) {
                baos.write(b)
            }
        }
        return baos.toString("UTF-8")
    }

    private fun writeLine(output: OutputStream, line: String) {
        output.write(line.toByteArray(Charsets.UTF_8))
        output.write('\n'.code)
        output.flush()
    }

    fun stop() {
        running.set(false)
        try { serverSocket?.close() } catch (_: Exception) {}
        serverSocket = null
        for (c in clients) {
            try { c.close() } catch (_: Exception) {}
        }
        clients.clear()
        logger("Sensor control server stopped")
    }

    fun isRunning(): Boolean = running.get()
    fun clientCount(): Int = clients.size

    companion object {
        private const val MAX_LINE_BYTES = 64 * 1024
        private const val MAX_HTTP_BODY_BYTES = 1024 * 1024
    }
}
