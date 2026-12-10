package app.hackeris.hoa.sensor

import app.hackeris.hoa.logging.PrivateLogSettings
import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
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
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class SensorControlTest {

    private lateinit var tempDir: File
    private lateinit var shmFile: File
    private lateinit var store: SensorStateStore

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_sensor_test").toFile()
        shmFile = File(tempDir, SHM_FILE_NAME)
        store = SensorStateStore(shmFile)
    }

    @After
    fun tearDown() {
        store.close()
        tempDir.deleteRecursively()
    }

    @Test
    fun shmStore_initialLayoutAndMockRoundTrip() {
        assertEquals(SensorStateStore.TOTAL_SIZE.toLong(), shmFile.length())

        val raw = ByteBuffer.wrap(shmFile.readBytes()).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(SensorStateStore.SHM_MAGIC, raw.getInt(0x00))
        assertEquals(SensorStateStore.SHM_VERSION, raw.getInt(0x04))
        assertEquals(SensorStateStore.MAX_SLOTS, raw.getInt(0x08))
        assertEquals(SensorStateStore.SLOT_SIZE, raw.getInt(0x0C))

        val initialAcc = store.getSnapshot(HoaSensorType.ACCELEROMETER)
        assertEquals(SensorMode.HARDWARE, initialAcc.mode)
        assertEquals(9.80665f, initialAcc.values[2], 1e-4f)

        val updatedAcc = store.setMockValue(
            HoaSensorType.ACCELEROMETER,
            floatArrayOf(1.25f, -3.5f, 9.81f),
            accuracy = 2,
            timestampNs = 123456789L
        )
        assertEquals(SensorMode.MOCK, updatedAcc.mode)
        assertEquals(1.25f, updatedAcc.values[0], 1e-5f)
        assertEquals(-3.5f, updatedAcc.values[1], 1e-5f)
        assertEquals(9.81f, updatedAcc.values[2], 1e-5f)
        assertEquals(2, updatedAcc.accuracy)
        assertEquals(123456789L, updatedAcc.timestampNs)
        assertEquals(1L, updatedAcc.updateCount)

        // Verify persistence when reopened by another process/store instance
        val reopened = SensorStateStore(shmFile)
        reopened.use {
            val snap = it.getSnapshot(HoaSensorType.ACCELEROMETER)
            assertEquals(SensorMode.MOCK, snap.mode)
            assertEquals(1.25f, snap.values[0], 1e-5f)
            assertEquals(-3.5f, snap.values[1], 1e-5f)
            assertEquals(9.81f, snap.values[2], 1e-5f)
        }

        store.setMode(HoaSensorType.ACCELEROMETER, SensorMode.HARDWARE)
        assertEquals(SensorMode.HARDWARE, store.getSnapshot(HoaSensorType.ACCELEROMETER).mode)

        store.setMockValue(HoaSensorType.GYROSCOPE, floatArrayOf(0.5f, 0.6f, 0.7f))
        store.reset(HoaSensorType.GYROSCOPE)
        val resetGyro = store.getSnapshot(HoaSensorType.GYROSCOPE)
        assertEquals(SensorMode.HARDWARE, resetGyro.mode)
        assertEquals(0.0f, resetGyro.values[0], 1e-5f)
    }

    @Test
    fun commandHandler_textAndJsonCommands() {
        val handler = SensorCommandHandler(store)

        val ping = JSONObject(handler.handleLine("ping").response)
        assertTrue(ping.getBoolean("ok"))
        assertTrue(ping.getJSONObject("data").getBoolean("pong"))

        val setText = JSONObject(handler.handleLine("set accelerator 1.5 -2.5 9.8 2").response)
        assertTrue(setText.getBoolean("ok"))
        val data1 = setText.getJSONObject("data")
        assertEquals(1, data1.getInt("sensorId"))
        assertEquals("mock", data1.getString("mode"))
        assertEquals(1.5, data1.getDouble("x"), 1e-4)
        assertEquals(-2.5, data1.getDouble("y"), 1e-4)
        assertEquals(9.8, data1.getDouble("z"), 1e-4)
        assertEquals(2, data1.getInt("accuracy"))

        val setJson = JSONObject(
            handler.handleLine("""{"cmd":"set","sensor":"gyro","values":[0.1,-0.2,0.3],"accuracy":3}""").response
        )
        assertTrue(setJson.getBoolean("ok"))
        assertEquals(2, setJson.getJSONObject("data").getInt("sensorId"))
        assertEquals(-0.2, setJson.getJSONObject("data").getDouble("y"), 1e-4)

        val batch = JSONObject(
            handler.handleLine("""{"cmd":"batch","accel":[2.0,3.0,4.0],"gyro":[0.4,0.5,0.6]}""").response
        )
        assertTrue(batch.getBoolean("ok"))
        assertEquals(2, batch.getJSONArray("data").length())
        assertEquals(2.0f, store.getSnapshot(HoaSensorType.ACCELEROMETER).values[0], 1e-4f)
        assertEquals(0.6f, store.getSnapshot(HoaSensorType.GYROSCOPE).values[2], 1e-4f)

        val badFloat = JSONObject(handler.handleLine("""{"cmd":"set","sensor":"accel","x":"NaN","y":0,"z":0}""").response)
        assertFalse(badFloat.getBoolean("ok"))

        val badSensor = JSONObject(handler.handleLine("set magnetometer 1 2 3").response)
        assertFalse(badSensor.getBoolean("ok"))

        val quit = handler.handleLine("quit")
        assertTrue(quit.closeConnection)
    }

    @Test
    fun commandHandler_httpEndpoints() {
        val handler = SensorCommandHandler(store)

        val postGyro = handler.handleHttp("POST", "/sensor/gyro", """{"x":0.25,"y":-0.5,"z":0.75}""")
        assertEquals(200, postGyro.statusCode)
        assertEquals(0.25f, store.getSnapshot(HoaSensorType.GYROSCOPE).values[0], 1e-4f)

        val postQuery = handler.handleHttp("PUT", "/sensor/accel?x=1.0&y=2.0&z=3.0&accuracy=1", "")
        assertEquals(200, postQuery.statusCode)
        assertEquals(1, store.getSnapshot(HoaSensorType.ACCELEROMETER).accuracy)

        val getAll = handler.handleHttp("GET", "/sensors", "")
        assertEquals(200, getAll.statusCode)
        assertEquals(2, JSONObject(getAll.jsonBody).getJSONArray("data").length())

        val delGyro = handler.handleHttp("DELETE", "/sensor/gyro", "")
        assertEquals(200, delGyro.statusCode)
        assertEquals(SensorMode.HARDWARE, store.getSnapshot(HoaSensorType.GYROSCOPE).mode)

        val notFound = handler.handleHttp("GET", "/sensor/barometer", "")
        assertEquals(404, notFound.statusCode)
    }

    @Test
    fun privateLogSetting_isSharedAcrossHttpAndTcp() {
        val flagFile = File(tempDir, "show_private_logs")
        var changes = 0
        val settings = PrivateLogSettings(flagFile) { changes++ }
        val handler = SensorCommandHandler(store, privateLogSettings = settings)

        val initial = handler.handleHttp("GET", "/settings", "")
        assertEquals(200, initial.statusCode)
        assertFalse(JSONObject(initial.jsonBody).getJSONObject("data").getBoolean("showPrivateLogs"))

        val invalid = handler.handleHttp("POST", "/settings", """{"showPrivateLogs":null}""")
        assertEquals(400, invalid.statusCode)
        assertFalse(settings.isEnabled())
        assertEquals(0, changes)

        val enabled = handler.handleHttp("POST", "/settings", """{"showPrivateLogs":true}""")
        assertEquals(200, enabled.statusCode)
        assertTrue(PrivateLogSettings(flagFile).isEnabled())
        val tcp = JSONObject(handler.handleLine("setting get show_private_logs").response)
        assertTrue(tcp.getJSONObject("data").getBoolean("showPrivateLogs"))

        val disabled = handler.handleLine("""{"cmd":"setting_set","key":"show_private_logs","value":false}""")
        assertFalse(JSONObject(disabled.response).getJSONObject("data").getBoolean("showPrivateLogs"))
        assertFalse(settings.isEnabled())
        assertEquals(2, changes)
    }

    @Test
    fun controlServer_liveTcpAndHttpAndConcurrency() {
        val server = SensorControlServer(store, port = 0, bindHost = "127.0.0.1")
        server.start()
        try {
            val port = server.localPort
            assertTrue(port > 0)

            // Persistent TCP streaming
            Socket("127.0.0.1", port).use { sock ->
                val writer = OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8)
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                writer.write("set accel 3.14 2.71 9.81\n")
                writer.flush()
                val resp1 = JSONObject(reader.readLine())
                assertTrue(resp1.getBoolean("ok"))

                writer.write("""{"cmd":"set","sensor":"gyro","x":0.11,"y":0.22,"z":0.33}""" + "\n")
                writer.flush()
                val resp2 = JSONObject(reader.readLine())
                assertTrue(resp2.getBoolean("ok"))

                writer.write("quit\n")
                writer.flush()
                val resp3 = JSONObject(reader.readLine())
                assertTrue(resp3.getBoolean("ok"))
            }

            assertEquals(3.14f, store.getSnapshot(HoaSensorType.ACCELEROMETER).values[0], 1e-4f)
            assertEquals(0.33f, store.getSnapshot(HoaSensorType.GYROSCOPE).values[2], 1e-4f)

            // HTTP request against same server
            val conn = (URL("http://127.0.0.1:$port/sensor/accel").openConnection() as HttpURLConnection).apply {
                requestMethod = "POST"
                doOutput = true
                setRequestProperty("Content-Type", "application/json")
            }
            conn.outputStream.use { it.write("""{"values":[4.5,5.5,6.5]}""".toByteArray()) }
            assertEquals(200, conn.responseCode)
            val httpBody = conn.inputStream.bufferedReader().readText()
            assertTrue(JSONObject(httpBody).getBoolean("ok"))
            conn.disconnect()
            assertEquals(4.5f, store.getSnapshot(HoaSensorType.ACCELEROMETER).values[0], 1e-4f)

            // Concurrent TCP writers
            val threads = 4
            val iters = 25
            val latch = CountDownLatch(threads)
            val errors = ArrayList<Throwable>()
            for (t in 0 until threads) {
                Thread {
                    try {
                        Socket("127.0.0.1", port).use { s ->
                            val w = OutputStreamWriter(s.getOutputStream(), Charsets.UTF_8)
                            val r = BufferedReader(InputStreamReader(s.getInputStream(), Charsets.UTF_8))
                            for (i in 0 until iters) {
                                w.write("set gyro ${t + 0.1f} ${i + 0.2f} 0.9\n")
                                w.flush()
                                val line = r.readLine()
                                assertNotNull(line)
                                assertTrue(JSONObject(line).getBoolean("ok"))
                            }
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
        } finally {
            server.stop()
        }
    }
}
