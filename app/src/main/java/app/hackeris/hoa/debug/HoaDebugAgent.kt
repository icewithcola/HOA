package app.hackeris.hoa.debug

import android.app.Activity
import android.graphics.Bitmap
import android.graphics.Rect
import android.net.LocalServerSocket
import android.net.LocalSocket
import android.os.Handler
import android.os.Looper
import android.view.PixelCopy
import android.view.SurfaceView
import android.view.View
import android.view.ViewGroup
import app.hackeris.hoa.logging.LogWriter
import org.json.JSONObject
import java.io.BufferedInputStream
import java.io.ByteArrayOutputStream
import java.io.InputStream
import java.util.concurrent.ConcurrentLinkedQueue
import java.util.concurrent.CountDownLatch
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import java.util.concurrent.TimeUnit

/**
 * Per-HAP-process debug agent (runs in `:hap0`..`:hap9` inside the
 * [app.hackeris.hoa.HoaAbilityActivity] process).
 *
 * It listens on an Android abstract-namespace Unix socket
 * (`hoa_debug_slot<N>`, see [agentSocketName]) and answers JSON-line requests
 * from the main-process [app.hackeris.hoa.control.HoaControlServer]:
 *
 *   {"cmd":"info"}       -> slot metadata + agent state
 *   {"cmd":"tree", ...}  -> ArkUI component tree (HoaDebugBridge.nativeDumpTree)
 *   {"cmd":"screenshot"} -> PNG screenshot of the first SurfaceView (PixelCopy)
 *
 * Requests are executed on the Activity main thread because both the ArkUI tree
 * traversal and SurfaceView pixel copy must run there.  Large payloads are
 * base64-encoded inside the JSON response so the channel stays line-delimited.
 */
class HoaDebugAgent private constructor(
    private val slot: Int,
    private val activity: Activity
) {
    @Volatile
    private var running = false
    private var serverSocket: LocalServerSocket? = null
    private var acceptThread: Thread? = null

    /** Debug requests are short and rare; a small fixed pool avoids
     *  unbounded thread creation per connection (a stuck client used to pin a
     *  thread and its Activity reference forever).  Recreated on start() so a
     *  stop()/start() cycle can reuse the agent. */
    private var clientExecutor: ExecutorService? = null
    private val openClients = ConcurrentLinkedQueue<LocalSocket>()

    @Volatile
    private var lastActivityTimeMs: Long = System.currentTimeMillis()

    @Volatile
    private var resumed: Boolean = false

    private val mainHandler = Handler(Looper.getMainLooper())

    @Volatile
    private var bundleName: String = ""
    @Volatile
    private var moduleName: String = ""
    @Volatile
    private var abilityName: String = ""
    @Volatile
    private var pageUrl: String = ""

    fun updateIdentity(bundleName: String, moduleName: String, abilityName: String) {
        this.bundleName = bundleName
        this.moduleName = moduleName
        this.abilityName = abilityName
    }

    fun updatePageUrl(url: String?) {
        if (!url.isNullOrBlank()) {
            pageUrl = url
        }
    }

    fun setResumed(value: Boolean) {
        resumed = value
    }

    fun start() {
        if (running) return
        running = true
        try {
            clientExecutor = Executors.newFixedThreadPool(2) { r ->
                Thread(r, "hoa-debug-agent-conn-$slot").apply { isDaemon = true }
            }
            val name = agentSocketName(slot)
            val ss = LocalServerSocket(name)
            serverSocket = ss
            acceptThread = Thread({ acceptLoop(ss) }, "hoa-debug-agent-$slot").apply {
                isDaemon = true
                start()
            }
            LogWriter.i(TAG, "Debug agent listening on abstract socket $name (slot=$slot)")
        } catch (e: Exception) {
            running = false
            clientExecutor?.shutdownNow()
            clientExecutor = null
            LogWriter.e(TAG, "Failed to start debug agent for slot $slot", e)
        }
    }

    fun stop() {
        running = false
        try { serverSocket?.close() } catch (_: Exception) {}
        serverSocket = null
        acceptThread = null
        // Close every accepted socket so a handler blocked in read() cannot
        // keep the agent (and its Activity reference) alive after detach.
        while (true) {
            val c = openClients.poll() ?: break
            try { c.close() } catch (_: Exception) {}
        }
        clientExecutor?.shutdownNow()
        clientExecutor = null
    }

    fun isRunning(): Boolean = running

    private fun acceptLoop(server: LocalServerSocket) {
        while (running) {
            try {
                val client = server.accept()
                openClients.add(client)
                val executor = clientExecutor
                if (executor == null || executor.isShutdown) {
                    openClients.remove(client)
                    try { client.close() } catch (_: Exception) {}
                    break
                }
                executor.execute {
                    try {
                        handleClient(client)
                    } finally {
                        openClients.remove(client)
                    }
                }
            } catch (e: Exception) {
                if (running) {
                    // A transient accept failure (e.g. one aborted client) must
                    // not silently kill the agent for the rest of the process.
                    LogWriter.w(TAG, "Debug agent accept error: ${e.message}")
                    try { Thread.sleep(20L) } catch (_: InterruptedException) { break }
                    continue
                }
                break
            }
        }
    }

    private fun handleClient(client: LocalSocket) {
        try {
            client.soTimeout = SOCKET_TIMEOUT_MS
            val input = BufferedInputStream(client.inputStream)
            val output = client.outputStream
            val line = readLine(input) ?: return
            if (line.isBlank()) return
            lastActivityTimeMs = System.currentTimeMillis()
            val response = handleRequest(line)
            output.write(response.toByteArray(Charsets.UTF_8))
            output.write('\n'.code)
            output.flush()
        } catch (_: Exception) {
            // Client went away
        } finally {
            try { client.close() } catch (_: Exception) {}
        }
    }

    private fun readLine(input: InputStream): String? {
        val baos = ByteArrayOutputStream(256)
        var got = false
        while (baos.size() < MAX_REQUEST_BYTES) {
            val b = input.read()
            if (b < 0) return if (got) baos.toString("UTF-8") else null
            got = true
            if (b == '\n'.code) break
            if (b != '\r'.code) baos.write(b)
        }
        return baos.toString("UTF-8")
    }

    private fun handleRequest(line: String): String {
        return try {
            val obj = JSONObject(line)
            when (obj.optString("cmd", "").lowercase()) {
                "ping", "info" -> infoResponse()
                "tree" -> treeResponse(obj)
                "screenshot" -> screenshotResponse()
                else -> errorResponse("unknown agent cmd")
            }
        } catch (e: Exception) {
            errorResponse(e.message ?: "agent error")
        }
    }

    private fun infoResponse(): String {
        val data = JSONObject()
            .put("slot", slot)
            .put("bundleName", bundleName)
            .put("moduleName", moduleName)
            .put("abilityName", abilityName)
            .put("pageUrl", pageUrl)
            .put("hasSurface", findSurfaceView() != null)
            .put("foreground", isActivityResumed())
            .put("bridgeAvailable", isBridgeAvailable())
        return JSONObject().put("ok", true).put("data", data).toString()
    }

    private fun treeResponse(req: JSONObject): String {
        val maxDepth = req.optInt("maxDepth", 64).coerceIn(1, 256)
        val includeInvisible = req.optBoolean("includeInvisible", false)
        val includeAttrs = req.optBoolean("includeAttrs", false)
        val fast = req.optBoolean("fast", false)
        val startedAt = System.currentTimeMillis()

        if (!isBridgeAvailable()) {
            return errorResponse("ArkUI debug bridge unavailable (libhoa_debug.so missing or API mismatch)")
        }

        val instanceId = req.optInt("instanceId", -1)
        var resultJson: String? = null
        var failure: String? = null
        runOnMainSync {
            try {
                resultJson = HoaDebugBridge.nativeDumpTree(
                    instanceId, maxDepth, includeInvisible, includeAttrs, fast
                )
                if (resultJson.isNullOrBlank()) {
                    failure = "nativeDumpTree returned empty result"
                }
            } catch (e: Throwable) {
                failure = e.message ?: e.javaClass.simpleName
            }
        }

        val raw = resultJson
        if (raw.isNullOrBlank()) {
            return errorResponse(failure ?: "tree dump failed")
        }
        val parsed = try {
            JSONObject(raw)
        } catch (e: Exception) {
            return errorResponse("invalid tree JSON from native bridge: ${e.message}")
        }
        if (!parsed.optBoolean("ok", false)) {
            return errorResponse(parsed.optString("error", "tree dump failed"))
        }
        parsed.put("elapsedMs", System.currentTimeMillis() - startedAt)
        parsed.put("slot", slot)
        parsed.put("bundleName", bundleName)
        parsed.put("moduleName", moduleName)
        parsed.put("abilityName", abilityName)
        /* Prefer the live page URL resolved by libhoa_debug from ArkUI's router
         * page info (`getRouterPageName` -> "pages/Index"); fall back to the
         * static entry page passed by HoaAbilityActivity.updatePageUrl(). */
        val nativePageUrl = parsed.optString("pageUrl", "")
        val effectivePageUrl = nativePageUrl.ifBlank { pageUrl }
        if (effectivePageUrl.isNotBlank()) {
            pageUrl = effectivePageUrl
        }
        parsed.put("pageUrl", effectivePageUrl)
        return parsed.toString()
    }

    private fun screenshotResponse(): String {
        val startedAt = System.currentTimeMillis()
        val view = findSurfaceView() ?: return errorResponse("no SurfaceView found in activity")
        val surface = view.holder.surface
        if (surface == null || !surface.isValid) {
            return errorResponse("SurfaceView surface is not valid")
        }
        val width = view.width.takeIf { it > 0 } ?: surfaceWidth(view)
        val height = view.height.takeIf { it > 0 } ?: surfaceHeight(view)
        if (width <= 0 || height <= 0) {
            return errorResponse("SurfaceView has invalid size ${width}x${height}")
        }

        val bitmap = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888)
        val latch = CountDownLatch(1)
        var copyResult = -1
        runOnMainSync {
            try {
                val rect = Rect(0, 0, width, height)
                PixelCopy.request(
                    surface,
                    rect,
                    bitmap,
                    { result ->
                        copyResult = result
                        latch.countDown()
                    },
                    mainHandler
                )
            } catch (e: Exception) {
                copyResult = -2
                latch.countDown()
            }
        }
        val finished = latch.await(PIXEL_COPY_TIMEOUT_MS, TimeUnit.MILLISECONDS)
        if (!finished) {
            bitmap.recycle()
            return errorResponse("screenshot timed out after ${PIXEL_COPY_TIMEOUT_MS}ms")
        }
        if (copyResult != PixelCopy.SUCCESS) {
            bitmap.recycle()
            return errorResponse("PixelCopy failed with code $copyResult")
        }

        val out = ByteArrayOutputStream(width * height / 2 + 1024)
        val ok = bitmap.compress(Bitmap.CompressFormat.PNG, 100, out)
        bitmap.recycle()
        if (!ok) {
            return errorResponse("PNG encoding failed")
        }
        val png = out.toByteArray()
        val data = JSONObject()
            .put("slot", slot)
            .put("bundleName", bundleName)
            .put("moduleName", moduleName)
            .put("abilityName", abilityName)
            .put("width", width)
            .put("height", height)
            .put("format", "png")
            .put("bytes", png.size)
            .put("elapsedMs", System.currentTimeMillis() - startedAt)
            .put("base64", android.util.Base64.encodeToString(png, android.util.Base64.NO_WRAP))
        return JSONObject().put("ok", true).put("data", data).toString()
    }

    private fun errorResponse(msg: String): String =
        JSONObject().put("ok", false).put("error", msg).toString()

    private fun isBridgeAvailable(): Boolean = try {
        HoaDebugBridge.nativeIsAvailable()
    } catch (_: Throwable) {
        false
    }

    private fun isActivityResumed(): Boolean {
        if (activity.isFinishing || activity.isDestroyed) return false
        return resumed
    }

    private fun findSurfaceView(): SurfaceView? {
        var surfaceView: SurfaceView? = null
        runOnMainSync {
            val root = activity.window?.decorView ?: return@runOnMainSync
            surfaceView = findSurfaceViewRecursive(root)
        }
        return surfaceView
    }

    private fun findSurfaceViewRecursive(view: View?): SurfaceView? {
        if (view == null) return null
        if (view is SurfaceView) return view
        if (view is ViewGroup) {
            for (i in 0 until view.childCount) {
                val found = findSurfaceViewRecursive(view.getChildAt(i))
                if (found != null) return found
            }
        }
        return null
    }

    private fun surfaceWidth(view: SurfaceView): Int =
        view.holder.surfaceFrame?.width() ?: 0

    private fun surfaceHeight(view: SurfaceView): Int =
        view.holder.surfaceFrame?.height() ?: 0

    private fun runOnMainSync(block: () -> Unit) {
        if (Looper.myLooper() == Looper.getMainLooper()) {
            block()
            return
        }
        val latch = CountDownLatch(1)
        mainHandler.post {
            try {
                block()
            } finally {
                latch.countDown()
            }
        }
        latch.await(MAIN_THREAD_TIMEOUT_MS, TimeUnit.MILLISECONDS)
    }

    companion object {
        private const val TAG = "HOA.DebugAgent"
        private const val SOCKET_TIMEOUT_MS = 15_000
        private const val MAX_REQUEST_BYTES = 256 * 1024
        private const val MAIN_THREAD_TIMEOUT_MS = 10_000L
        private const val PIXEL_COPY_TIMEOUT_MS = 8_000L

        @Volatile
        private var instance: HoaDebugAgent? = null

        fun attach(slot: Int, activity: Activity, bundleName: String, moduleName: String, abilityName: String) {
            val existing = instance
            if (existing != null && existing.slot == slot && existing.activity === activity) {
                existing.updateIdentity(bundleName, moduleName, abilityName)
                if (!existing.isRunning()) existing.start()
                return
            }
            existing?.stop()
            val agent = HoaDebugAgent(slot, activity)
            agent.updateIdentity(bundleName, moduleName, abilityName)
            instance = agent
            agent.start()
        }

        fun detach(activity: Activity?) {
            val existing = instance ?: return
            if (activity == null || existing.activity === activity) {
                existing.stop()
                instance = null
            }
        }

        fun current(): HoaDebugAgent? = instance

        fun isAgentSocketReady(slot: Int): Boolean {
            return try {
                val socket = LocalSocket()
                /* AOSP LocalSocket.connect(endpoint, timeout) is unimplemented
                 * (throws UnsupportedOperationException); use the 1-arg form. */
                socket.connect(
                    android.net.LocalSocketAddress(
                        agentSocketName(slot),
                        android.net.LocalSocketAddress.Namespace.ABSTRACT
                    )
                )
                socket.close()
                true
            } catch (_: Throwable) {
                false
            }
        }
    }
}
