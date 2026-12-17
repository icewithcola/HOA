package app.hackeris.hoa.debug

import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.BufferedReader
import java.io.File
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.net.HttpURLConnection
import java.net.Socket
import java.net.URL
import java.nio.file.Files
import java.util.Base64

class DebugControlTest {

    private lateinit var tempDir: File
    private lateinit var backend: FakeDebugBackend

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_debug_control_test").toFile()
        backend = FakeDebugBackend()
    }

    @After
    fun tearDown() {
        tempDir.deleteRecursively()
    }

    @Test
    fun commandHandler_tcpTextAndJsonCommands() {
        val handler = DebugCommandHandler(backend)

        val ping = JSONObject(handler.handleLine("ping").response)
        assertTrue(ping.getBoolean("ok"))
        assertTrue(ping.getJSONObject("data").getBoolean("pong"))
        assertEquals("hoa-debug-control", ping.getJSONObject("data").getString("service"))

        val slots = JSONObject(handler.handleLine("slots").response)
        assertTrue(slots.getBoolean("ok"))
        assertEquals(2, slots.getJSONArray("data").length())
        assertEquals(0, slots.getJSONArray("data").getJSONObject(0).getInt("slot"))
        assertTrue(slots.getJSONArray("data").getJSONObject(0).getBoolean("agentAvailable"))

        val help = JSONObject(handler.handleLine("help").response)
        assertTrue(help.getJSONObject("data").getJSONArray("commands").length() >= 4)

        // Plain-text tree with flags
        val treeTxt = JSONObject(handler.handleLine("tree 1 --depth 12 --all --attrs --fast").response)
        assertTrue(treeTxt.getBoolean("ok"))
        assertEquals(1, backend.lastSlot)
        assertEquals(12, backend.lastOptions.maxDepth)
        assertTrue(backend.lastOptions.includeInvisible)
        assertTrue(backend.lastOptions.includeAttrs)
        assertTrue(backend.lastOptions.fast)
        assertEquals(1, treeTxt.getJSONObject("data").getInt("slot"))
        assertEquals("Column", treeTxt.getJSONObject("data").getJSONObject("tree").getString("type"))

        // JSON-line tree
        val treeJson = JSONObject(
            handler.handleLine("""{"cmd":"tree","slot":0,"maxDepth":4,"includeAttrs":true}""").response
        )
        assertTrue(treeJson.getBoolean("ok"))
        assertEquals(0, backend.lastSlot)
        assertEquals(4, backend.lastOptions.maxDepth)
        assertTrue(backend.lastOptions.includeAttrs)
        assertFalse(backend.lastOptions.includeInvisible)

        // JSON-line screenshot metadata
        val shot = JSONObject(handler.handleLine("""{"cmd":"screenshot","slot":0}""").response)
        assertTrue(shot.getBoolean("ok"))
        val shotData = shot.getJSONObject("data")
        assertEquals("png", shotData.getString("format"))
        assertEquals(2, shotData.getInt("width"))
        assertEquals(3, shotData.getInt("height"))
        assertEquals(backend.fakePng.size, shotData.getInt("bytes"))

        // Base64 screenshot payload
        val shotB64 = JSONObject(handler.handleLine("""{"cmd":"screenshot-b64","slot":1}""").response)
        assertTrue(shotB64.getBoolean("ok"))
        val decoded = Base64.getDecoder().decode(shotB64.getJSONObject("data").getString("base64"))
        assertEquals(backend.fakePng.toList(), decoded.toList())

        // Error paths
        backend.failWith = DebugNotFoundException("Slot 7 is not running")
        val notFound = JSONObject(handler.handleLine("tree 7").response)
        assertFalse(notFound.getBoolean("ok"))
        assertTrue(notFound.getString("error").contains("not running"))
        backend.failWith = null

        val badJson = JSONObject(handler.handleLine("{not-json").response)
        assertFalse(badJson.getBoolean("ok"))

        val unknown = JSONObject(handler.handleLine("bogus").response)
        assertFalse(unknown.getBoolean("ok"))

        val quit = handler.handleLine("quit")
        assertTrue(quit.closeConnection)
    }

    @Test
    fun httpEndpoints_treeAndScreenshot() {
        val server = DebugControlServer(backend, port = 0, bindHost = "127.0.0.1")
        server.start()
        try {
            val port = server.localPort

            val ping = httpGet("http://127.0.0.1:$port/ping")
            assertEquals(200, ping.first)
            assertTrue(JSONObject(ping.second.toString(Charsets.UTF_8)).getJSONObject("data").getBoolean("pong"))

            val slots = httpGet("http://127.0.0.1:$port/slots")
            assertEquals(200, slots.first)
            assertEquals(2, JSONObject(slots.second.toString(Charsets.UTF_8)).getJSONArray("data").length())

            // GET /tree with query options
            val tree = httpGet("http://127.0.0.1:$port/tree?slot=1&maxDepth=16&includeAttrs=true")
            assertEquals(200, tree.first)
            val treeJson = JSONObject(tree.second.toString(Charsets.UTF_8))
            assertTrue(treeJson.getBoolean("ok"))
            assertEquals(1, backend.lastSlot)
            assertEquals(16, backend.lastOptions.maxDepth)
            assertTrue(backend.lastOptions.includeAttrs)
            assertEquals("Column", treeJson.getJSONObject("data").getJSONObject("tree").getString("type"))

            // GET /tree/raw
            val raw = httpGet("http://127.0.0.1:$port/tree/raw?slot=0&depth=3&all=true")
            assertEquals(200, raw.first)
            assertTrue(raw.third.startsWith("application/json"))
            assertTrue(String(raw.second, Charsets.UTF_8).contains("\"type\":\"Column\""))
            assertEquals(3, backend.lastOptions.maxDepth)
            assertTrue(backend.lastOptions.includeInvisible)

            // GET /slot/{n}/tree
            val slotTree = httpGet("http://127.0.0.1:$port/slot/0/tree?fast=true")
            assertEquals(200, slotTree.first)
            assertEquals(0, backend.lastSlot)
            assertTrue(backend.lastOptions.fast)

            // GET /screenshot returns raw PNG bytes with image/png content type
            val shot = httpGet("http://127.0.0.1:$port/screenshot?slot=0")
            assertEquals(200, shot.first)
            assertTrue(shot.third.startsWith("image/png"))
            assertEquals(backend.fakePng.toList(), shot.second.toList())
            assertEquals(0, backend.lastSlot)

            // GET /slot/{n}/screenshot
            val slotShot = httpGet("http://127.0.0.1:$port/slot/1/screenshot")
            assertEquals(200, slotShot.first)
            assertEquals(backend.fakePng.toList(), slotShot.second.toList())
            assertEquals(1, backend.lastSlot)

            // GET /screenshot/meta
            val meta = httpGet("http://127.0.0.1:$port/screenshot/meta?slot=0")
            assertEquals(200, meta.first)
            val metaJson = JSONObject(meta.second.toString(Charsets.UTF_8))
            assertEquals("png", metaJson.getJSONObject("data").getString("format"))
            assertEquals(2, metaJson.getJSONObject("data").getInt("width"))

            // GET /screenshot/b64
            val b64 = httpGet("http://127.0.0.1:$port/screenshot/b64?slot=0")
            assertEquals(200, b64.first)
            val b64Json = JSONObject(b64.second.toString(Charsets.UTF_8))
            val decoded = Base64.getDecoder().decode(b64Json.getJSONObject("data").getString("base64"))
            assertEquals(backend.fakePng.toList(), decoded.toList())

            // Error mapping: 404 / 400 / 500 / 503
            val missing = httpGet("http://127.0.0.1:$port/nope")
            assertEquals(404, missing.first)

            val badSlot = httpGet("http://127.0.0.1:$port/slot/abc/tree")
            assertEquals(400, badSlot.first)

            backend.failWith = DebugControlException(500, "Internal Server Error", "agent failed")
            val inner = httpGet("http://127.0.0.1:$port/tree")
            assertEquals(500, inner.first)
            assertFalse(JSONObject(inner.second.toString(Charsets.UTF_8)).getBoolean("ok"))

            backend.failWith = DebugServiceUnavailableException("No running HAP process slots")
            val unavailable = httpGet("http://127.0.0.1:$port/screenshot")
            assertEquals(503, unavailable.first)
            backend.failWith = null
        } finally {
            server.stop()
        }
    }

    @Test
    fun tcpServer_persistentSessionAndOptions() {
        val server = DebugControlServer(backend, port = 0, bindHost = "127.0.0.1")
        server.start()
        try {
            val port = server.localPort
            Socket("127.0.0.1", port).use { sock ->
                val writer = OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8)
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                writer.write("ping\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))

                writer.write("""{"cmd":"slots"}""" + "\n")
                writer.flush()
                assertEquals(2, JSONObject(reader.readLine()).getJSONArray("data").length())

                writer.write("tree --depth 8\n")
                writer.flush()
                val tree = JSONObject(reader.readLine())
                assertEquals(8, backend.lastOptions.maxDepth)

                writer.write("quit\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))
            }

            val conn = URL("http://127.0.0.1:$port/tree").openConnection() as HttpURLConnection
            conn.requestMethod = "OPTIONS"
            assertEquals(204, conn.responseCode)
            conn.disconnect()
        } finally {
            server.stop()
        }
    }

    private fun httpGet(urlStr: String): Triple<Int, ByteArray, String> {
        val conn = URL(urlStr).openConnection() as HttpURLConnection
        conn.requestMethod = "GET"
        conn.connectTimeout = 2000
        conn.readTimeout = 2000
        val code = conn.responseCode
        val stream = if (code < 400) conn.inputStream else conn.errorStream
        val body = stream?.readBytes() ?: ByteArray(0)
        val contentType = conn.contentType ?: ""
        conn.disconnect()
        return Triple(code, body, contentType)
    }

    private class FakeDebugBackend : DebugControlBackend {
        val fakePng = byteArrayOf(
            0x89.toByte(), 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x01, 0x02, 0x03
        )
        var lastSlot: Int? = null
        var lastOptions: DebugTreeOptions = DebugTreeOptions()
        var failWith: DebugControlException? = null

        private val slots = listOf(
            DebugSlotAgentInfo(
                slot = 0, state = "running", pid = 1234,
                bundleName = "com.example.demo", moduleName = "entry",
                agentAvailable = true, foreground = true
            ),
            DebugSlotAgentInfo(
                slot = 1, state = "running", pid = 4321,
                bundleName = "com.example.other", moduleName = "entry",
                agentAvailable = false, foreground = false
            )
        )

        override fun listSlots(): List<DebugSlotAgentInfo> {
            failWith?.let { throw it }
            return slots
        }

        override fun dumpTree(slot: Int?, options: DebugTreeOptions): DebugTreeResult {
            failWith?.let { throw it }
            lastSlot = slot
            lastOptions = options
            val resolved = slot ?: 0
            val tree = JSONObject()
                .put("ok", true)
                .put(
                    "root",
                    JSONObject()
                        .put("type", "Column")
                        .put("uid", 12)
                        .put("rect", org.json.JSONArray(listOf(0, 0, 1080, 2400)))
                        .put(
                            "children",
                            org.json.JSONArray(
                                listOf(
                                    JSONObject()
                                        .put("type", "Text")
                                        .put("text", "Hello HOA")
                                        .put("rect", org.json.JSONArray(listOf(0, 0, 400, 80)))
                                )
                            )
                        )
                )
                .put("nodeCount", 2)
            return DebugTreeResult(
                slot = resolved,
                tree = tree.toString(),
                nodeCount = 2,
                maxDepth = options.maxDepth,
                elapsedMs = 7L,
                bundleName = "com.example.demo",
                moduleName = "entry",
                abilityName = "EntryAbility",
                pageUrl = "pages/Index"
            )
        }

        override fun screenshot(slot: Int?): DebugScreenshotResult {
            failWith?.let { throw it }
            lastSlot = slot
            return DebugScreenshotResult(
                slot = slot ?: 0,
                png = fakePng,
                width = 2,
                height = 3,
                elapsedMs = 5L,
                bundleName = "com.example.demo",
                moduleName = "entry",
                abilityName = "EntryAbility"
            )
        }

        override fun isAgentReachable(slot: Int): Boolean = slot == 0
    }
}
