package app.hackeris.hoa.vibrator

import app.hackeris.hoa.sensor.SHM_FILE_NAME
import app.hackeris.hoa.sensor.SensorCommandHandler
import app.hackeris.hoa.sensor.SensorControlServer
import app.hackeris.hoa.sensor.SensorStateStore
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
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
import java.util.concurrent.CopyOnWriteArrayList
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class VibratorControlTest {

    private lateinit var tempDir: File
    private lateinit var sensorShmFile: File
    private lateinit var vibratorStateFile: File
    private lateinit var sensorStore: SensorStateStore
    private lateinit var vibratorStore: VibratorStateStore

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_vibrator_test").toFile()
        sensorShmFile = File(tempDir, SHM_FILE_NAME)
        vibratorStateFile = File(tempDir, VIBRATOR_STATE_FILE_NAME)
        sensorStore = SensorStateStore(sensorShmFile)
        vibratorStore = VibratorStateStore(vibratorStateFile)
    }

    @After
    fun tearDown() {
        sensorStore.close()
        tempDir.deleteRecursively()
    }

    @Test
    fun stateStore_passthroughToggleAndEventRecording() {
        val initial = vibratorStore.getStatus(nowMs = 1000L)
        assertTrue(initial.passthroughEnabled)
        assertFalse(initial.triggered)
        assertFalse(initial.triggeredSinceSeq)
        assertFalse(initial.active)
        assertEquals(0L, initial.triggerCount)
        assertEquals(0L, initial.totalEventCount)
        assertEquals(0L, initial.sequence)
        assertNull(initial.lastEvent)
        assertTrue(initial.events.isEmpty())

        // Passthrough ON -> records event and androidVibrated=true
        val ev1 = vibratorStore.recordVibrate(
            mode = "time",
            durationMs = 200L,
            usage = 5,
            passthroughEnabled = true,
            androidVibrated = true,
            source = "arkts",
            nowMs = 2000L
        )
        assertEquals(1L, ev1.seq)
        assertEquals("vibrate", ev1.action)
        assertEquals("touch", ev1.usageName)
        assertTrue(ev1.passthroughEnabled)
        assertTrue(ev1.androidVibrated)

        val statusActive = vibratorStore.getStatus(nowMs = 2100L)
        assertTrue(statusActive.triggered)
        assertTrue(statusActive.triggeredSinceSeq)
        assertTrue(statusActive.active)
        assertEquals(1L, statusActive.triggerCount)

        val statusExpired = vibratorStore.getStatus(nowMs = 2250L)
        assertFalse(statusExpired.active)
        assertTrue(statusExpired.triggered)

        // Toggle passthrough OFF and verify a second store instance sees it (cross-process simulation)
        vibratorStore.setPassthroughEnabled(false, nowMs = 2300L)
        val crossProcessStore = VibratorStateStore(vibratorStateFile)
        assertFalse(crossProcessStore.isPassthroughEnabled())

        // Passthrough OFF -> event STILL recorded, androidVibrated=false
        val ev2 = crossProcessStore.recordVibrate(
            mode = "preset",
            durationMs = 300L,
            effectId = "haptic.clock.timer",
            loopCount = 1,
            intensity = 204,
            usage = 3,
            passthroughEnabled = false,
            androidVibrated = false,
            source = "ndk",
            nowMs = 2400L
        )
        assertEquals(2L, ev2.seq)
        assertFalse(ev2.passthroughEnabled)
        assertFalse(ev2.androidVibrated)

        // Check sinceSeq filtering
        val afterSeq1 = vibratorStore.getStatus(sinceSeq = 1L, nowMs = 2450L)
        assertTrue(afterSeq1.triggered)
        assertTrue(afterSeq1.triggeredSinceSeq)
        assertEquals(1, afterSeq1.events.size)
        assertEquals(2L, afterSeq1.events[0].seq)

        val afterSeq2 = vibratorStore.getStatus(sinceSeq = 2L, nowMs = 2450L)
        assertTrue(afterSeq2.triggered)
        assertFalse(afterSeq2.triggeredSinceSeq)
        assertTrue(afterSeq2.events.isEmpty())
        assertNotNull(afterSeq2.lastEvent)
        assertEquals(2L, afterSeq2.lastEvent?.seq)

        // Cancel records event, sets active=false, does not increment triggerCount
        val ev3 = vibratorStore.recordCancel(
            mode = "all",
            passthroughEnabled = false,
            androidVibrated = true,
            source = "arkts",
            nowMs = 2460L
        )
        assertEquals(3L, ev3.seq)
        assertEquals("cancel", ev3.action)
        val afterCancel = vibratorStore.getStatus(sinceSeq = 2L, nowMs = 2465L)
        assertFalse(afterCancel.active)
        assertFalse(afterCancel.triggeredSinceSeq)
        assertEquals(2L, afterCancel.triggerCount)
        assertEquals(3L, afterCancel.totalEventCount)

        // Clear events resets counters & events while preserving passthroughEnabled and sequence
        val cleared = vibratorStore.clearEvents(nowMs = 2500L)
        assertFalse(cleared.passthroughEnabled)
        assertFalse(cleared.triggered)
        assertEquals(0L, cleared.triggerCount)
        assertEquals(0L, cleared.totalEventCount)
        assertEquals(3L, cleared.sequence)
        assertTrue(cleared.events.isEmpty())
        assertNull(cleared.lastEvent)
    }

    @Test
    fun stateStore_ringBufferCapAndConcurrency() {
        for (i in 1..80) {
            vibratorStore.recordVibrate(
                mode = "time",
                durationMs = 10L,
                passthroughEnabled = true,
                androidVibrated = true,
                nowMs = 1000L + i
            )
        }
        val status = vibratorStore.getStatus(nowMs = 2000L)
        assertEquals(80L, status.triggerCount)
        assertEquals(80L, status.sequence)
        assertEquals(VibratorStateStore.MAX_EVENTS, status.events.size)
        assertEquals(17L, status.events.first().seq)
        assertEquals(80L, status.events.last().seq)

        // Multi-threaded concurrent writes + reads should not throw OverlappingFileLockException
        val threads = 4
        val iters = 20
        val latch = CountDownLatch(threads)
        val errors = ArrayList<Throwable>()
        for (t in 0 until threads) {
            Thread {
                try {
                    val localStore = VibratorStateStore(vibratorStateFile)
                    for (i in 0 until iters) {
                        localStore.recordVibrate(
                            mode = "time",
                            durationMs = 15L,
                            passthroughEnabled = i % 2 == 0,
                            androidVibrated = i % 2 == 0
                        )
                        localStore.getStatus()
                    }
                } catch (e: Throwable) {
                    synchronized(errors) { errors.add(e) }
                } finally {
                    latch.countDown()
                }
            }.start()
        }
        assertTrue(latch.await(10, TimeUnit.SECONDS))
        assertTrue("Concurrent errors: $errors", errors.isEmpty())
        assertEquals(80L + threads * iters, vibratorStore.getStatus().sequence)
    }

    @Test
    fun commandHandler_httpAndTcpAndSettingsCallbacks() {
        val callbackChanges = CopyOnWriteArrayList<Boolean>()
        val handler = SensorCommandHandler(
            store = sensorStore,
            vibratorStore = vibratorStore,
            onVibratorSettingChanged = { enabled -> callbackChanges.add(enabled) }
        )

        // Initial HTTP GET /vibrator
        val getInit = handler.handleHttp("GET", "/vibrator", "")
        assertEquals(200, getInit.statusCode)
        val initData = JSONObject(getInit.jsonBody).getJSONObject("data")
        assertTrue(initData.getBoolean("passthroughEnabled"))
        assertFalse(initData.getBoolean("triggered"))

        // Record event while passthrough=true
        vibratorStore.recordVibrate(
            mode = "time",
            durationMs = 120L,
            passthroughEnabled = true,
            androidVibrated = true,
            source = "arkts"
        )

        // HTTP GET /vibrator/events?sinceSeq=0
        val getEvents = handler.handleHttp("GET", "/vibrator/events?sinceSeq=0", "")
        assertEquals(200, getEvents.statusCode)
        val evData = JSONObject(getEvents.jsonBody).getJSONObject("data")
        assertTrue(evData.getBoolean("triggered"))
        assertEquals(1, evData.getJSONArray("events").length())

        // HTTP POST /vibrator/setting -> false
        val postSettingOff = handler.handleHttp("POST", "/vibrator/setting", """{"enabled":false}""")
        assertEquals(200, postSettingOff.statusCode)
        assertFalse(JSONObject(postSettingOff.jsonBody).getJSONObject("data").getBoolean("enabled"))
        assertFalse(vibratorStore.isPassthroughEnabled())
        assertEquals(listOf(false), callbackChanges)

        // Record event while passthrough=false
        vibratorStore.recordVibrate(
            mode = "custom",
            durationMs = 80L,
            passthroughEnabled = false,
            androidVibrated = false,
            source = "ndk"
        )
        val afterDisable = JSONObject(handler.handleHttp("GET", "/vibrator?sinceSeq=1", "").jsonBody)
            .getJSONObject("data")
        assertTrue(afterDisable.getBoolean("triggeredSinceSeq"))
        assertFalse(afterDisable.getBoolean("passthroughEnabled"))
        assertFalse(afterDisable.getJSONArray("events").getJSONObject(0).getBoolean("androidVibrated"))

        // HTTP POST /settings -> true
        val postSettings = handler.handleHttp("POST", "/settings", """{"vibratorPassthrough":true}""")
        assertEquals(200, postSettings.statusCode)
        assertTrue(JSONObject(postSettings.jsonBody).getJSONObject("data").getBoolean("vibratorPassthrough"))
        assertEquals(listOf(false, true), callbackChanges)

        // HTTP GET /settings
        val getSettings = handler.handleHttp("GET", "/settings", "")
        assertEquals(200, getSettings.statusCode)
        assertTrue(JSONObject(getSettings.jsonBody).getJSONObject("data").getBoolean("vibratorPassthrough"))

        // HTTP DELETE /vibrator/events
        val delEvents = handler.handleHttp("DELETE", "/vibrator/events", "")
        assertEquals(200, delEvents.statusCode)
        assertFalse(JSONObject(delEvents.jsonBody).getJSONObject("data").getBoolean("triggered"))

        // Invalid boolean -> 400
        val badSetting = handler.handleHttp("POST", "/vibrator/setting", """{"enabled":"maybe"}""")
        assertEquals(400, badSetting.statusCode)

        // TCP plain-text and JSON commands
        val txtOff = JSONObject(handler.handleLine("vibrator off").response)
        assertTrue(txtOff.getBoolean("ok"))
        assertFalse(vibratorStore.isPassthroughEnabled())

        val txtOn = JSONObject(handler.handleLine("setting set vibrator_passthrough on").response)
        assertTrue(txtOn.getBoolean("ok"))
        assertTrue(vibratorStore.isPassthroughEnabled())

        val jsonSet = JSONObject(
            handler.handleLine("""{"cmd":"setting_set","key":"vibrator_passthrough","value":false}""").response
        )
        assertTrue(jsonSet.getBoolean("ok"))
        assertFalse(jsonSet.getJSONObject("data").getBoolean("vibratorPassthrough"))

        val jsonBadKey = JSONObject(
            handler.handleLine("""{"cmd":"setting_set","key":"unknown_key","value":true}""").response
        )
        assertFalse(jsonBadKey.getBoolean("ok"))
    }

    @Test
    fun controlServer_liveHttpAndTcpVibratorEndpoints() {
        val callbackValues = CopyOnWriteArrayList<Boolean>()
        val server = SensorControlServer(
            store = sensorStore,
            port = 0,
            bindHost = "127.0.0.1",
            vibratorStore = vibratorStore,
            onVibratorSettingChanged = { callbackValues.add(it) }
        )
        server.start()
        try {
            val port = server.localPort
            assertTrue(port > 0)

            // TCP session
            Socket("127.0.0.1", port).use { sock ->
                val writer = OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8)
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                writer.write("""{"cmd":"vibrator_setting","enabled":false}""" + "\n")
                writer.flush()
                val r1 = JSONObject(reader.readLine())
                assertTrue(r1.getBoolean("ok"))
                assertFalse(r1.getJSONObject("data").getBoolean("enabled"))

                vibratorStore.recordVibrate(
                    mode = "time",
                    durationMs = 50L,
                    passthroughEnabled = false,
                    androidVibrated = false,
                    source = "arkts"
                )

                writer.write("vibrator status 0\n")
                writer.flush()
                val r2 = JSONObject(reader.readLine())
                assertTrue(r2.getBoolean("ok"))
                assertTrue(r2.getJSONObject("data").getBoolean("triggered"))
                assertFalse(r2.getJSONObject("data").getBoolean("passthroughEnabled"))

                writer.write("quit\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))
            }

            // Live HTTP POST /vibrator/setting -> true & GET /vibrator
            val postConn = (URL("http://127.0.0.1:$port/vibrator/setting").openConnection() as HttpURLConnection).apply {
                requestMethod = "POST"
                doOutput = true
                setRequestProperty("Content-Type", "application/json")
            }
            postConn.outputStream.use { it.write("""{"enabled":true}""".toByteArray()) }
            assertEquals(200, postConn.responseCode)
            postConn.disconnect()
            assertEquals(listOf(false, true), callbackValues)

            val getConn = (URL("http://127.0.0.1:$port/vibrator").openConnection() as HttpURLConnection).apply {
                requestMethod = "GET"
            }
            assertEquals(200, getConn.responseCode)
            val body = getConn.inputStream.bufferedReader().readText()
            getConn.disconnect()
            val getJson = JSONObject(body)
            assertTrue(getJson.getBoolean("ok"))
            assertTrue(getJson.getJSONObject("data").getBoolean("triggered"))
            assertTrue(getJson.getJSONObject("data").getBoolean("passthroughEnabled"))
        } finally {
            server.stop()
        }
    }
}
