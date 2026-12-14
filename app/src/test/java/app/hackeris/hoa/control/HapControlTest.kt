package app.hackeris.hoa.control

import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.BufferedReader
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStreamReader
import java.io.OutputStreamWriter
import java.net.HttpURLConnection
import java.net.Socket
import java.net.URL
import java.nio.file.Files
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class HapControlTest {

    private lateinit var tempDir: File
    private lateinit var backend: FakeHapControlBackend

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_hap_control_test").toFile()
        backend = FakeHapControlBackend()
    }

    @After
    fun tearDown() {
        tempDir.deleteRecursively()
    }

    @Test
    fun commandHandler_httpLifecycle() {
        val handler = HapCommandHandler(backend)

        val opt = handler.handleHttp("OPTIONS", "/install", "")
        assertEquals(204, opt.statusCode)
        assertEquals("", opt.jsonBody)

        val ping = handler.handleHttp("GET", "/ping", "")
        assertEquals(200, ping.statusCode)
        val pingJson = JSONObject(ping.jsonBody)
        assertTrue(pingJson.getBoolean("ok"))
        assertTrue(pingJson.getJSONObject("data").getBoolean("pong"))
        assertEquals("hoa-hap-control", pingJson.getJSONObject("data").getString("service"))

        // Install from path + launch
        val fakeHap = File(tempDir, "sample.hap").apply { writeBytes("HAPDATA".toByteArray()) }
        val installResp = handler.handleHttp(
            "POST",
            "/install/path",
            """{"path":"${fakeHap.absolutePath}","launch":true,"forceStop":true}"""
        )
        assertEquals(200, installResp.statusCode)
        val installJson = JSONObject(installResp.jsonBody)
        assertTrue(installJson.getBoolean("ok"))
        val installData = installJson.getJSONObject("data")
        assertTrue(installData.getBoolean("launched"))
        assertEquals("com.example.demo", installData.getJSONObject("hap").getString("bundleName"))
        assertEquals(0, installData.getJSONObject("launch").getInt("slot"))

        // List & info
        val listResp = handler.handleHttp("GET", "/haps", "")
        assertEquals(200, listResp.statusCode)
        assertEquals(1, JSONObject(listResp.jsonBody).getJSONArray("data").length())

        val infoResp = handler.handleHttp("GET", "/hap/com.example.demo", "")
        assertEquals(200, infoResp.statusCode)
        assertEquals("entry", JSONObject(infoResp.jsonBody).getJSONArray("data").getJSONObject(0).getString("moduleName"))

        // Slots
        val slotsResp = handler.handleHttp("GET", "/slots", "")
        assertEquals(200, slotsResp.statusCode)
        val slotsArr = JSONObject(slotsResp.jsonBody).getJSONArray("data")
        assertEquals(10, slotsArr.length())
        assertEquals("running", slotsArr.getJSONObject(0).getString("state"))

        // Launch again & force-stop launch via path segment
        val launch2 = handler.handleHttp("POST", "/launch/com.example.demo", """{"forceStop":true}""")
        assertEquals(200, launch2.statusCode)
        val launch2Data = JSONObject(launch2.jsonBody).getJSONObject("data")
        assertEquals(0, launch2Data.getJSONArray("stoppedSlots").getInt(0))
        assertEquals(0, launch2Data.getInt("slot"))

        // Stop by bundle path segment
        val stopBundle = handler.handleHttp("POST", "/stop/com.example.demo", "")
        assertEquals(200, stopBundle.statusCode)
        assertEquals(1, JSONObject(stopBundle.jsonBody).getJSONObject("data").getJSONArray("stoppedSlots").length())

        // Error cases: 400, 404, 503
        val badLaunch = handler.handleHttp("POST", "/launch", "{}")
        assertEquals(400, badLaunch.statusCode)

        val missingHap = handler.handleHttp("GET", "/hap/com.example.missing", "")
        assertEquals(404, missingHap.statusCode)

        backend.simulateSlotsFull = true
        val fullLaunch = handler.handleHttp("POST", "/launch", """{"bundleName":"com.example.demo"}""")
        assertEquals(503, fullLaunch.statusCode)
        backend.simulateSlotsFull = false

        // Uninstall
        val uninstallResp = handler.handleHttp("DELETE", "/hap/com.example.demo", "")
        assertEquals(200, uninstallResp.statusCode)
        assertTrue(JSONObject(uninstallResp.jsonBody).getJSONObject("data").getBoolean("uninstalled"))
        assertEquals(404, handler.handleHttp("GET", "/hap/com.example.demo", "").statusCode)
    }

    @Test
    fun commandHandler_tcpTextAndJsonCommands() {
        val handler = HapCommandHandler(backend)
        val fakeHap = File(tempDir, "tcp.hap").apply { writeBytes("TCPHAP".toByteArray()) }

        val ping = JSONObject(handler.handleLine("ping").response)
        assertTrue(ping.getBoolean("ok"))

        val help = JSONObject(handler.handleLine("help").response)
        assertTrue(help.getJSONObject("data").getJSONArray("commands").length() >= 8)

        val installTxt = JSONObject(
            handler.handleLine("""install "${fakeHap.absolutePath}" --launch --no-stop""").response
        )
        assertTrue(installTxt.getBoolean("ok"))
        assertTrue(installTxt.getJSONObject("data").getBoolean("launched"))
        assertFalse(backend.lastForceStop)

        val infoTxt = JSONObject(handler.handleLine("info com.example.demo").response)
        assertTrue(infoTxt.getBoolean("ok"))
        assertEquals(1, infoTxt.getJSONArray("data").length())

        val launchJson = JSONObject(
            handler.handleLine("""{"cmd":"launch","bundleName":"com.example.demo","restart":true}""").response
        )
        assertTrue(launchJson.getBoolean("ok"))

        val stopSlot = JSONObject(handler.handleLine("stop slot 0").response)
        assertTrue(stopSlot.getBoolean("ok"))
        assertTrue(stopSlot.getJSONObject("data").getBoolean("stopped"))

        val stopAll = JSONObject(handler.handleLine("""{"cmd":"stop","all":true}""").response)
        assertTrue(stopAll.getBoolean("ok"))
        assertTrue(stopAll.getJSONObject("data").getBoolean("all"))

        val uninstallTxt = JSONObject(handler.handleLine("uninstall com.example.demo").response)
        assertTrue(uninstallTxt.getBoolean("ok"))

        val badCmd = JSONObject(handler.handleLine("unknowncmd").response)
        assertFalse(badCmd.getBoolean("ok"))

        val quit = handler.handleLine("quit")
        assertTrue(quit.closeConnection)
    }

    @Test
    fun controlServer_binaryUploadAndExpectContinueAndChunked() {
        val uploadDir = File(tempDir, "uploads")
        val smallLimit = 512L * 1024L // 512 KB for fast 413 test
        val server = HapControlServer(
            backend = backend,
            tempDir = uploadDir,
            port = 0,
            bindHost = "127.0.0.1",
            maxUploadBytes = smallLimit
        )
        server.start()
        try {
            val port = server.localPort
            assertTrue(port > 0)

            // 1. Streaming binary POST /install?launch=true via HttpURLConnection (256 KB)
            val payload = ByteArray(256 * 1024) { (it % 251).toByte() }
            val conn = (URL("http://127.0.0.1:$port/install?launch=true").openConnection() as HttpURLConnection).apply {
                requestMethod = "POST"
                doOutput = true
                setFixedLengthStreamingMode(payload.size)
                setRequestProperty("Content-Type", "application/octet-stream")
            }
            conn.outputStream.use { it.write(payload) }
            assertEquals(200, conn.responseCode)
            val respJson = JSONObject(conn.inputStream.bufferedReader().readText())
            conn.disconnect()
            assertTrue(respJson.getBoolean("ok"))
            assertTrue(respJson.getJSONObject("data").getBoolean("launched"))
            assertArrayEquals(payload, backend.lastUploadedBytes)
            assertEquals(0, uploadDir.listFiles()?.size ?: 0)

            // 2. Raw socket with Expect: 100-continue
            val expectPayload = "EXPECT_CONTINUE_HAP_BYTES".toByteArray()
            Socket("127.0.0.1", port).use { sock ->
                sock.soTimeout = 5000
                val out = sock.getOutputStream()
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.US_ASCII))

                val reqHeaders = buildString {
                    append("POST /install?launch=false HTTP/1.1\r\n")
                    append("Host: 127.0.0.1\r\n")
                    append("Content-Type: application/octet-stream\r\n")
                    append("Content-Length: ${expectPayload.size}\r\n")
                    append("Expect: 100-continue\r\n")
                    append("Connection: close\r\n\r\n")
                }
                out.write(reqHeaders.toByteArray(Charsets.US_ASCII))
                out.flush()

                val status100 = reader.readLine()
                assertEquals("HTTP/1.1 100 Continue", status100)
                val blank100 = reader.readLine()
                assertEquals("", blank100)

                out.write(expectPayload)
                out.flush()

                val status200 = reader.readLine()
                assertEquals("HTTP/1.1 200 OK", status200)
                var bodyLine: String? = null
                while (true) {
                    val h = reader.readLine() ?: break
                    if (h.isEmpty()) {
                        bodyLine = reader.readLine()
                        break
                    }
                }
                val parsed = JSONObject(bodyLine!!)
                assertTrue(parsed.getBoolean("ok"))
                assertArrayEquals(expectPayload, backend.lastUploadedBytes)
            }

            // 3. Transfer-Encoding: chunked upload
            val chunkPart1 = "CHUNK_ONE_".toByteArray()
            val chunkPart2 = "CHUNK_TWO_PAYLOAD".toByteArray()
            Socket("127.0.0.1", port).use { sock ->
                sock.soTimeout = 5000
                val out = sock.getOutputStream()
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.US_ASCII))
                val req = buildString {
                    append("PUT /install?launch=true HTTP/1.1\r\n")
                    append("Host: 127.0.0.1\r\n")
                    append("Content-Type: application/octet-stream\r\n")
                    append("Transfer-Encoding: chunked\r\n")
                    append("Connection: close\r\n\r\n")
                }
                out.write(req.toByteArray(Charsets.US_ASCII))
                out.write("${Integer.toHexString(chunkPart1.size)}\r\n".toByteArray(Charsets.US_ASCII))
                out.write(chunkPart1)
                out.write("\r\n".toByteArray(Charsets.US_ASCII))
                out.write("${Integer.toHexString(chunkPart2.size)}\r\n".toByteArray(Charsets.US_ASCII))
                out.write(chunkPart2)
                out.write("\r\n0\r\n\r\n".toByteArray(Charsets.US_ASCII))
                out.flush()

                assertEquals("HTTP/1.1 200 OK", reader.readLine())
                var bodyLine: String? = null
                while (true) {
                    val h = reader.readLine() ?: break
                    if (h.isEmpty()) {
                        bodyLine = reader.readLine()
                        break
                    }
                }
                assertTrue(JSONObject(bodyLine!!).getBoolean("ok"))
                val expectedCombined = ByteArrayOutputStream().apply {
                    write(chunkPart1)
                    write(chunkPart2)
                }.toByteArray()
                assertArrayEquals(expectedCombined, backend.lastUploadedBytes)
            }

            // 4. Oversized Content-Length -> 413 Payload Too Large
            Socket("127.0.0.1", port).use { sock ->
                sock.soTimeout = 5000
                val out = sock.getOutputStream()
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.US_ASCII))
                val req = buildString {
                    append("POST /install HTTP/1.1\r\n")
                    append("Host: 127.0.0.1\r\n")
                    append("Content-Type: application/octet-stream\r\n")
                    append("Content-Length: ${smallLimit + 1024}\r\n")
                    append("Connection: close\r\n\r\n")
                }
                out.write(req.toByteArray(Charsets.US_ASCII))
                out.flush()
                assertEquals("HTTP/1.1 413 Payload Too Large", reader.readLine())
            }

            // 5. Missing Content-Length and not chunked -> 411 Length Required
            Socket("127.0.0.1", port).use { sock ->
                sock.soTimeout = 5000
                val out = sock.getOutputStream()
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.US_ASCII))
                val req = buildString {
                    append("POST /install HTTP/1.1\r\n")
                    append("Host: 127.0.0.1\r\n")
                    append("Content-Type: application/octet-stream\r\n")
                    append("Connection: close\r\n\r\n")
                }
                out.write(req.toByteArray(Charsets.US_ASCII))
                out.flush()
                assertEquals("HTTP/1.1 411 Length Required", reader.readLine())
            }
        } finally {
            server.stop()
        }
    }

    @Test
    fun controlServer_persistentTcpAndConcurrency() {
        val uploadDir = File(tempDir, "uploads_tcp")
        val server = HapControlServer(backend, uploadDir, port = 0, bindHost = "127.0.0.1")
        server.start()
        try {
            val port = server.localPort
            val fakeHap = File(tempDir, "concurrent.hap").apply { writeBytes("CONCURRENT".toByteArray()) }

            // Persistent TCP session
            Socket("127.0.0.1", port).use { sock ->
                val writer = OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8)
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                writer.write("ping\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))

                writer.write("""{"cmd":"install","path":"${fakeHap.absolutePath}","launch":true}""" + "\n")
                writer.flush()
                val inst = JSONObject(reader.readLine())
                assertTrue(inst.getBoolean("ok"))

                writer.write("quit\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))
            }

            // Concurrent HTTP requests
            val threads = 4
            val iters = 15
            val latch = CountDownLatch(threads)
            val errors = CopyOnWriteArrayList<Throwable>()
            for (t in 0 until threads) {
                Thread {
                    try {
                        for (i in 0 until iters) {
                            val conn = (URL("http://127.0.0.1:$port/ping").openConnection() as HttpURLConnection)
                            assertEquals(200, conn.responseCode)
                            val body = conn.inputStream.bufferedReader().readText()
                            conn.disconnect()
                            assertTrue(JSONObject(body).getBoolean("ok"))
                        }
                    } catch (e: Throwable) {
                        errors.add(e)
                    } finally {
                        latch.countDown()
                    }
                }.start()
            }
            assertTrue(latch.await(10, TimeUnit.SECONDS))
            assertTrue("Concurrent errors: $errors", errors.isEmpty())
        } finally {
            server.stop()
        }
    }

    @Test
    fun commandHandler_diagnosticEndpointsHttpAndTcp() {
        val handler = HapCommandHandler(backend)

        // GET /diagnostics
        val diagResp = handler.handleHttp("GET", "/diagnostics", "")
        assertEquals(200, diagResp.statusCode)
        val diagJson = JSONObject(diagResp.jsonBody)
        assertTrue(diagJson.getBoolean("ok"))
        assertEquals("diagnostics", diagJson.getString("cmd"))
        assertEquals(10, diagJson.getJSONObject("data").getInt("maxSlots"))

        // GET /boot-timings?bundle=com.example.demo
        val bootResp = handler.handleHttp("GET", "/boot-timings?bundle=com.example.demo", "")
        assertEquals(200, bootResp.statusCode)
        val bootJson = JSONObject(bootResp.jsonBody)
        assertTrue(bootJson.getBoolean("ok"))
        assertEquals("boot-timings", bootJson.getString("cmd"))
        assertTrue(bootJson.getJSONObject("data").has("recentHapLaunches"))

        // GET /native-libs
        val libsResp = handler.handleHttp("GET", "/native-libs", "")
        assertEquals(200, libsResp.statusCode)
        val libsJson = JSONObject(libsResp.jsonBody)
        assertTrue(libsJson.getBoolean("ok"))
        assertEquals("native-libs", libsJson.getString("cmd"))
        assertEquals(0, libsJson.getJSONObject("data").getInt("failedCount"))

        // GET /logs?level=W&tag=HOA&lines=50
        val logsResp = handler.handleHttp("GET", "/logs?level=W&tag=HOA&lines=50", "")
        assertEquals(200, logsResp.statusCode)
        val logsJson = JSONObject(logsResp.jsonBody)
        assertTrue(logsJson.getBoolean("ok"))
        assertEquals("logs", logsJson.getString("cmd"))
        assertEquals("W", logsJson.getJSONObject("data").getString("level"))
        assertEquals("HOA", logsJson.getJSONObject("data").getString("tag"))
        assertEquals(50, logsJson.getJSONObject("data").getInt("limit"))

        // POST /elf-cache/clear
        val clearResp = handler.handleHttp("POST", "/elf-cache/clear", """{"bundleName":"com.example.demo"}""")
        assertEquals(200, clearResp.statusCode)
        val clearJson = JSONObject(clearResp.jsonBody)
        assertTrue(clearJson.getBoolean("ok"))
        assertEquals("com.example.demo", clearJson.getJSONObject("data").getString("bundleName"))

        // TCP text & JSON diagnostic commands
        assertTrue(JSONObject(handler.handleLine("diagnostics").response).getBoolean("ok"))
        assertTrue(JSONObject(handler.handleLine("boot-timings com.example.demo").response).getBoolean("ok"))
        assertTrue(JSONObject(handler.handleLine("native-libs").response).getBoolean("ok"))
        val tcpLogs = JSONObject(handler.handleLine("logs --level E --tag BRIDGE --lines 25").response)
        assertTrue(tcpLogs.getBoolean("ok"))
        assertEquals("E", tcpLogs.getJSONObject("data").getString("level"))
        assertEquals("BRIDGE", tcpLogs.getJSONObject("data").getString("tag"))
        assertEquals(25, tcpLogs.getJSONObject("data").getInt("limit"))

        val jsonDiag = JSONObject(handler.handleLine("""{"cmd":"diagnostics"}""").response)
        assertTrue(jsonDiag.getBoolean("ok"))
        val jsonLogs = JSONObject(handler.handleLine("""{"cmd":"logs","level":"W","tag":"HOA","lines":10}""").response)
        assertTrue(jsonLogs.getBoolean("ok"))
        assertEquals(10, jsonLogs.getJSONObject("data").getInt("limit"))
    }

    private class FakeHapControlBackend : HapControlBackend {
        private val installed = LinkedHashMap<String, HapSummary>()
        private val slots = Array(10) { i -> HapSlotInfo(slot = i, state = "free") }
        private var nextPid = 10000

        var simulateSlotsFull = false
        var lastUploadedBytes: ByteArray = ByteArray(0)
        var lastForceStop = true

        @Synchronized
        override fun listHaps(): List<HapSummary> {
            return installed.values.map { hap ->
                val running = slots.filter {
                    it.state != "free" && it.bundleName == hap.bundleName && it.moduleName == hap.moduleName
                }.map { it.slot }
                hap.copy(runningSlots = running)
            }
        }

        @Synchronized
        override fun getHap(bundleName: String, moduleName: String?): List<HapSummary> {
            val res = listHaps().filter {
                it.bundleName == bundleName && (moduleName.isNullOrBlank() || it.moduleName == moduleName)
            }
            if (res.isEmpty()) throw HapNotFoundException("HAP not found: $bundleName")
            return res
        }

        @Synchronized
        override fun installFromFile(
            file: File,
            launch: Boolean,
            moduleName: String?,
            abilityName: String?,
            forceStop: Boolean
        ): HapInstallResult {
            if (!file.exists()) throw HapNotFoundException("Missing file: ${file.absolutePath}")
            lastUploadedBytes = file.readBytes()
            lastForceStop = forceStop

            val bundle = "com.example.demo"
            val mod = moduleName?.takeIf { it.isNotBlank() } ?: "entry"
            val ability = abilityName?.takeIf { it.isNotBlank() } ?: "EntryAbility"
            val stopped = if (forceStop) stopBundle(bundle) else emptyList()

            val summary = HapSummary(
                bundleName = bundle,
                moduleName = mod,
                mainAbility = ability,
                label = "Demo App",
                versionName = "1.0.0",
                versionCode = 1000000,
                type = "entry",
                abilities = listOf(HapAbilityInfo(ability, "page", "singleton", true)),
                pages = listOf("pages/Index")
            )
            installed["$bundle.$mod"] = summary

            val launchResult = if (launch) {
                launchHap(bundle, mod, ability, forceStop = false)
            } else null

            return HapInstallResult(
                hap = getHap(bundle, mod).first(),
                launched = launch,
                launch = launchResult,
                stoppedSlots = stopped
            )
        }

        @Synchronized
        override fun launchHap(
            bundleName: String,
            moduleName: String?,
            abilityName: String?,
            forceStop: Boolean
        ): HapLaunchResult {
            val targets = installed.values.filter { it.bundleName == bundleName }
            if (targets.isEmpty()) throw HapNotFoundException("Installed HAP not found: $bundleName")
            val target = if (!moduleName.isNullOrBlank()) {
                targets.firstOrNull { it.moduleName == moduleName }
                    ?: throw HapNotFoundException("Module not found: $bundleName/$moduleName")
            } else {
                targets.first()
            }
            val stopped = if (forceStop) stopBundle(bundleName) else emptyList()
            if (simulateSlotsFull) {
                throw HapSlotsFullException("All 10 process slots are in use")
            }
            val freeIdx = slots.indexOfFirst { it.state == "free" }
            if (freeIdx < 0) throw HapSlotsFullException("All 10 process slots are in use")
            slots[freeIdx] = HapSlotInfo(
                slot = freeIdx,
                state = "running",
                pid = nextPid++,
                bundleName = target.bundleName,
                moduleName = target.moduleName,
                contentDir = "/tmp/hap/${target.bundleName}.${target.moduleName}"
            )
            return HapLaunchResult(
                bundleName = target.bundleName,
                moduleName = target.moduleName,
                abilityName = abilityName?.takeIf { it.isNotBlank() } ?: target.mainAbility,
                slot = freeIdx,
                stoppedSlots = stopped
            )
        }

        @Synchronized
        override fun stopBundle(bundleName: String): List<Int> {
            val stopped = ArrayList<Int>()
            for (i in slots.indices) {
                if (slots[i].state != "free" && slots[i].bundleName == bundleName) {
                    slots[i] = HapSlotInfo(slot = i, state = "free")
                    stopped.add(i)
                }
            }
            return stopped
        }

        @Synchronized
        override fun stopSlot(slot: Int): Boolean {
            if (slot !in slots.indices) throw HapBadRequestException("Invalid slot: $slot")
            if (slots[slot].state == "free") return false
            slots[slot] = HapSlotInfo(slot = slot, state = "free")
            return true
        }

        @Synchronized
        override fun stopAll(): List<Int> {
            val stopped = ArrayList<Int>()
            for (i in slots.indices) {
                if (slots[i].state != "free") {
                    slots[i] = HapSlotInfo(slot = i, state = "free")
                    stopped.add(i)
                }
            }
            return stopped
        }

        @Synchronized
        override fun uninstallHap(bundleName: String): List<Int> {
            val keys = installed.keys.filter { installed[it]?.bundleName == bundleName }
            if (keys.isEmpty()) throw HapNotFoundException("Installed HAP not found: $bundleName")
            val stopped = stopBundle(bundleName)
            for (k in keys) installed.remove(k)
            return stopped
        }

        @Synchronized
        override fun getSlots(): List<HapSlotInfo> = slots.toList()
    }
}
