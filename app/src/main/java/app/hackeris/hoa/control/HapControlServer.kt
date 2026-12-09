package app.hackeris.hoa.control

import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.net.InetAddress
import java.net.ServerSocket
import java.net.Socket
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong

/**
 * Dual-protocol TCP/HTTP server that exposes HAP installation, launching,
 * listing, stopping, and uninstallation over port [DEFAULT_HAP_CONTROL_PORT] (8712).
 *
 * Protocol auto-detection on the first line of each connection:
 *   - HTTP (`GET `, `POST `, `PUT `, `DELETE `, `OPTIONS `): single request/response
 *     returning JSON with CORS headers. `POST /install` and `PUT /install` with
 *     non-JSON payloads stream the uploaded `.hap` / `.app` directly to a temp file.
 *   - Persistent TCP line / JSON protocol: stays open for interactive commands
 *     until the client closes the connection or sends `quit`.
 */
class HapControlServer(
    private val backend: HapControlBackend,
    private val tempDir: File,
    val port: Int = DEFAULT_HAP_CONTROL_PORT,
    private val bindHost: String = "0.0.0.0",
    val maxUploadBytes: Long = DEFAULT_MAX_UPLOAD_BYTES,
    private val logger: (String) -> Unit = {}
) : Runnable {

    private val running = AtomicBoolean(false)
    private val clients = CopyOnWriteArrayList<Socket>()
    private val uploadSeq = AtomicLong(0L)
    private var serverSocket: ServerSocket? = null
    private var acceptThread: Thread? = null

    val handler = HapCommandHandler(backend)

    @Volatile
    var localPort: Int = -1
        private set

    fun start() {
        if (running.get()) return
        tempDir.mkdirs()
        cleanupStaleUploads()

        val ss = ServerSocket(port, 16, InetAddress.getByName(bindHost))
        ss.reuseAddress = true
        serverSocket = ss
        localPort = ss.localPort
        running.set(true)
        acceptThread = Thread(this, "hoa-hap-control-server").apply {
            isDaemon = true
            start()
        }
        logger("HAP control server listening on $bindHost:$localPort")
    }

    override fun run() {
        while (running.get()) {
            try {
                val client = serverSocket?.accept() ?: break
                client.tcpNoDelay = true
                clients.add(client)
                Thread({ handleClient(client) }, "hoa-hap-client-${client.port}").apply {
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
            val input = BufferedInputStream(client.getInputStream(), STREAM_BUFFER_SIZE)
            val output = client.getOutputStream()

            val firstLine = readLineCrLf(input) ?: return
            if (isHttpRequestLine(firstLine)) {
                handleHttpConnection(firstLine, input, output)
                return
            }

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
        val method = (tokens.getOrNull(0) ?: "GET").uppercase()
        val target = tokens.getOrNull(1) ?: "/"

        val headers = HashMap<String, String>()
        while (true) {
            val header = readLineCrLf(input) ?: break
            if (header.isEmpty()) break
            val colon = header.indexOf(':')
            if (colon > 0) {
                val name = header.substring(0, colon).trim().lowercase()
                val value = header.substring(colon + 1).trim()
                headers[name] = value
            }
        }

        val contentLengthHeader = headers["content-length"]
        val contentLength = contentLengthHeader?.toLongOrNull()
        val contentType = headers["content-type"] ?: ""
        val transferEncoding = headers["transfer-encoding"] ?: ""
        val isChunked = transferEncoding.lowercase().contains("chunked")
        val expectContinue = headers["expect"]?.equals("100-continue", ignoreCase = true) == true

        val qIdx = target.indexOf('?')
        val cleanPath = (if (qIdx >= 0) target.substring(0, qIdx) else target)
            .trimEnd('/')
            .ifEmpty { "/" }

        val isBinaryInstall = (method == "POST" || method == "PUT") &&
            cleanPath == "/install" &&
            !contentType.trim().lowercase().startsWith("application/json")

        val resp = if (isBinaryInstall) {
            handleBinaryInstallUpload(
                target = target,
                input = input,
                output = output,
                contentLengthHeader = contentLengthHeader,
                contentLength = contentLength,
                isChunked = isChunked,
                expectContinue = expectContinue
            )
        } else {
            val clampedLength = (contentLength ?: 0L).coerceIn(0L, MAX_JSON_BODY_BYTES.toLong()).toInt()
            if (contentLength != null && contentLength > MAX_JSON_BODY_BYTES) {
                httpError(413, "Payload Too Large", "Request body exceeds $MAX_JSON_BODY_BYTES bytes")
            } else {
                if (expectContinue && clampedLength > 0) {
                    send100Continue(output)
                }
                val body = if (clampedLength > 0) {
                    readFixedString(input, clampedLength)
                } else {
                    ""
                }
                handler.handleHttp(method, target, body)
            }
        }

        writeHttpResponse(output, resp)
    }

    private fun handleBinaryInstallUpload(
        target: String,
        input: InputStream,
        output: OutputStream,
        contentLengthHeader: String?,
        contentLength: Long?,
        isChunked: Boolean,
        expectContinue: Boolean
    ): HapHttpResponse {
        if (!isChunked) {
            if (contentLengthHeader == null) {
                return httpError(411, "Length Required", "Content-Length or chunked Transfer-Encoding required")
            }
            if (contentLength == null || contentLength <= 0L) {
                return httpError(400, "Bad Request", "Invalid or empty Content-Length: $contentLengthHeader")
            }
            if (contentLength > maxUploadBytes) {
                return httpError(413, "Payload Too Large", "Upload size $contentLength exceeds limit $maxUploadBytes")
            }
        }

        if (expectContinue) {
            send100Continue(output)
        }

        tempDir.mkdirs()
        val tmpFile = File(tempDir, "hap_upload_${System.currentTimeMillis()}_${uploadSeq.incrementAndGet()}.hap")
        try {
            if (isChunked) {
                streamChunkedToFile(input, tmpFile, maxUploadBytes)
            } else {
                streamFixedToFile(input, tmpFile, contentLength!!)
            }
            return handler.handleHttpBinaryInstall(target, tmpFile)
        } catch (e: UploadTooLargeException) {
            return httpError(413, "Payload Too Large", e.message ?: "Upload exceeds limit $maxUploadBytes")
        } catch (e: UploadBadRequestException) {
            return httpError(400, "Bad Request", e.message ?: "Malformed upload stream")
        } finally {
            tmpFile.delete()
        }
    }

    private fun streamFixedToFile(input: InputStream, dest: File, expectedBytes: Long) {
        val buf = ByteArray(STREAM_BUFFER_SIZE)
        var remaining = expectedBytes
        FileOutputStream(dest).use { fos ->
            while (remaining > 0L) {
                val toRead = minOf(buf.size.toLong(), remaining).toInt()
                val n = input.read(buf, 0, toRead)
                if (n < 0) {
                    throw UploadBadRequestException("Unexpected EOF after ${expectedBytes - remaining} of $expectedBytes bytes")
                }
                fos.write(buf, 0, n)
                remaining -= n
            }
            fos.flush()
        }
    }

    private fun streamChunkedToFile(input: InputStream, dest: File, maxBytes: Long) {
        val buf = ByteArray(STREAM_BUFFER_SIZE)
        var total = 0L
        FileOutputStream(dest).use { fos ->
            while (true) {
                val sizeLine = readLineCrLf(input)
                    ?: throw UploadBadRequestException("Unexpected EOF in chunked stream")
                val semi = sizeLine.indexOf(';')
                val sizeHex = (if (semi >= 0) sizeLine.substring(0, semi) else sizeLine).trim()
                val chunkSize = sizeHex.toLongOrNull(16)
                    ?: throw UploadBadRequestException("Invalid chunk size: $sizeLine")
                if (chunkSize < 0L) {
                    throw UploadBadRequestException("Negative chunk size")
                }
                if (chunkSize == 0L) {
                    // Consume optional trailing headers until empty line
                    while (true) {
                        val trailer = readLineCrLf(input) ?: break
                        if (trailer.isEmpty()) break
                    }
                    break
                }
                if (total + chunkSize > maxBytes) {
                    throw UploadTooLargeException("Chunked upload exceeds limit $maxBytes")
                }
                var remaining = chunkSize
                while (remaining > 0L) {
                    val toRead = minOf(buf.size.toLong(), remaining).toInt()
                    val n = input.read(buf, 0, toRead)
                    if (n < 0) {
                        throw UploadBadRequestException("Unexpected EOF inside chunk")
                    }
                    fos.write(buf, 0, n)
                    remaining -= n
                    total += n
                }
                val crlf = readLineCrLf(input)
                if (crlf == null || crlf.isNotEmpty()) {
                    throw UploadBadRequestException("Missing CRLF after chunk")
                }
            }
            fos.flush()
        }
        if (total <= 0L) {
            throw UploadBadRequestException("Empty chunked upload")
        }
    }

    private fun readFixedString(input: InputStream, length: Int): String {
        val buf = ByteArray(length)
        var read = 0
        while (read < length) {
            val n = input.read(buf, read, length - read)
            if (n < 0) break
            read += n
        }
        return String(buf, 0, read, Charsets.UTF_8)
    }

    private fun send100Continue(output: OutputStream) {
        output.write("HTTP/1.1 100 Continue\r\n\r\n".toByteArray(Charsets.US_ASCII))
        output.flush()
    }

    private fun writeHttpResponse(output: OutputStream, resp: HapHttpResponse) {
        val bodyBytes = if (resp.statusCode == 204) ByteArray(0) else resp.jsonBody.toByteArray(Charsets.UTF_8)
        val headers = buildString {
            append("HTTP/1.1 ").append(resp.statusCode).append(' ').append(resp.statusText).append("\r\n")
            append("Content-Type: application/json; charset=utf-8\r\n")
            append("Access-Control-Allow-Origin: *\r\n")
            append("Access-Control-Allow-Methods: GET, POST, PUT, DELETE, OPTIONS\r\n")
            append("Access-Control-Allow-Headers: Content-Type, X-Filename\r\n")
            append("Content-Length: ").append(bodyBytes.size).append("\r\n")
            append("Connection: close\r\n\r\n")
        }
        output.write(headers.toByteArray(Charsets.US_ASCII))
        if (bodyBytes.isNotEmpty()) {
            output.write(bodyBytes)
        }
        output.flush()
    }

    private fun httpError(code: Int, statusText: String, msg: String): HapHttpResponse {
        val json = JSONObject().put("ok", false).put("error", msg).toString()
        return HapHttpResponse(code, statusText, json)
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

    private fun cleanupStaleUploads() {
        try {
            tempDir.listFiles()?.forEach { f ->
                if (f.isFile && f.name.startsWith("hap_upload_") && f.name.endsWith(".hap")) {
                    f.delete()
                }
            }
        } catch (_: Exception) {}
    }

    fun stop() {
        running.set(false)
        try { serverSocket?.close() } catch (_: Exception) {}
        serverSocket = null
        for (c in clients) {
            try { c.close() } catch (_: Exception) {}
        }
        clients.clear()
        logger("HAP control server stopped")
    }

    fun isRunning(): Boolean = running.get()
    fun clientCount(): Int = clients.size

    private class UploadTooLargeException(message: String) : IOException(message)
    private class UploadBadRequestException(message: String) : IOException(message)

    companion object {
        const val DEFAULT_MAX_UPLOAD_BYTES = 512L * 1024L * 1024L
        private const val MAX_LINE_BYTES = 64 * 1024
        private const val MAX_JSON_BODY_BYTES = 1024 * 1024
        private const val STREAM_BUFFER_SIZE = 64 * 1024
    }
}
