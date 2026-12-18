package app.hackeris.hoa.deviceinfo

import org.json.JSONObject
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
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
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files

class DeviceInfoControlTest {

    private lateinit var tempDir: File
    private lateinit var shmFile: File
    private lateinit var store: DeviceInfoStateStore

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_deviceinfo_test").toFile()
        shmFile = File(tempDir, SHM_FILE_NAME)
        store = DeviceInfoStateStore(shmFile)
    }

    @After
    fun tearDown() {
        store.close()
        tempDir.deleteRecursively()
    }

    @Test
    fun shmStore_initialLayoutAndOverrideRoundTrip() {
        assertEquals(DeviceInfoStateStore.TOTAL_SIZE.toLong(), shmFile.length())

        val raw = ByteBuffer.wrap(shmFile.readBytes()).order(ByteOrder.LITTLE_ENDIAN)
        assertEquals(DeviceInfoStateStore.SHM_MAGIC, raw.getInt(0x00))
        assertEquals(DeviceInfoStateStore.SHM_VERSION, raw.getInt(0x04))
        assertEquals(DeviceInfoStateStore.MAX_SLOTS, raw.getInt(0x08))
        assertEquals(DeviceInfoStateStore.SLOT_SIZE, raw.getInt(0x0C))

        val initialBrand = store.getFieldSnapshot(DeviceInfoField.BRAND)
        assertFalse(initialBrand.overridden)
        assertNull(initialBrand.stringValue)

        store.setStringOverride(DeviceInfoField.BRAND, "HUAWEI")
        store.setIntOverride(DeviceInfoField.SDK_API_VERSION, 14)

        val reopened = DeviceInfoStateStore(shmFile)
        reopened.use {
            val brand = it.getFieldSnapshot(DeviceInfoField.BRAND)
            assertTrue(brand.overridden)
            assertEquals("HUAWEI", brand.stringValue)

            val sdk = it.getFieldSnapshot(DeviceInfoField.SDK_API_VERSION)
            assertTrue(sdk.overridden)
            assertEquals(14, sdk.intValue)
        }

        store.reset(listOf(DeviceInfoField.BRAND))
        assertFalse(store.getFieldSnapshot(DeviceInfoField.BRAND).overridden)
        assertTrue(store.getFieldSnapshot(DeviceInfoField.SDK_API_VERSION).overridden)

        store.reset(null)
        assertFalse(store.getFieldSnapshot(DeviceInfoField.SDK_API_VERSION).overridden)
    }

    @Test
    fun httpAndTcpServer_roundTrip() {
        val server = DeviceInfoControlServer(store, port = 0, bindHost = "127.0.0.1")
        server.start()
        try {
            val port = server.localPort

            // HTTP GET /ping
            val pingResp = httpRequest("GET", "http://127.0.0.1:$port/ping", null)
            assertEquals(200, pingResp.first)
            assertTrue(JSONObject(pingResp.second).getJSONObject("data").getBoolean("pong"))

            // HTTP POST /override
            val overrideBody = """{"brand":"HUAWEI","productModel":"ALN-AL00","sdkApiVersion":14}"""
            val overrideResp = httpRequest("POST", "http://127.0.0.1:$port/override", overrideBody)
            assertEquals(200, overrideResp.first)
            val data = JSONObject(overrideResp.second).getJSONObject("data")
            assertEquals(3, data.getInt("overrideCount"))
            assertEquals("HUAWEI", data.getJSONObject("overrides").getString("brand"))
            assertEquals(14, data.getJSONObject("overrides").getInt("sdkApiVersion"))

            // HTTP GET /status
            val statusResp = httpRequest("GET", "http://127.0.0.1:$port/status", null)
            assertEquals(200, statusResp.first)
            assertEquals(
                "ALN-AL00",
                JSONObject(statusResp.second).getJSONObject("data").getJSONObject("overrides").getString("productModel")
            )

            // TCP line protocol
            Socket("127.0.0.1", port).use { sock ->
                val writer = OutputStreamWriter(sock.getOutputStream(), Charsets.UTF_8)
                val reader = BufferedReader(InputStreamReader(sock.getInputStream(), Charsets.UTF_8))

                writer.write("get brand\n")
                writer.flush()
                val getBrand = JSONObject(reader.readLine())
                assertTrue(getBrand.getBoolean("ok"))
                assertEquals("HUAWEI", getBrand.getJSONObject("data").getString("value"))

                writer.write("reset brand\n")
                writer.flush()
                val resetBrand = JSONObject(reader.readLine())
                assertTrue(resetBrand.getBoolean("ok"))
                assertEquals(2, resetBrand.getJSONObject("data").getInt("overrideCount"))

                writer.write("quit\n")
                writer.flush()
                assertTrue(JSONObject(reader.readLine()).getBoolean("ok"))
            }

            // HTTP POST /reset (all)
            val resetAll = httpRequest("POST", "http://127.0.0.1:$port/reset", "{}")
            assertEquals(200, resetAll.first)
            assertEquals(0, JSONObject(resetAll.second).getJSONObject("data").getInt("overrideCount"))
        } finally {
            server.stop()
        }
    }

    @Test
    fun extensionFields_roundTripAndCountInEntries() {
        // The 8 HOA extension fields (ids 31..38) must be reachable through the
        // same get/set/reset path as the 31 DeviceInfo fields.
        assertEquals(39, DeviceInfoField.entries.size)
        assertEquals(DeviceInfoField.OAID, DeviceInfoField.fromName("oaid"))
        assertEquals(DeviceInfoField.AAID, DeviceInfoField.fromName("aaid"))
        assertEquals(DeviceInfoField.BUNDLE_APP_ID, DeviceInfoField.fromName("bundleAppId"))
        assertEquals(DeviceInfoField.BUNDLE_FINGERPRINT, DeviceInfoField.fromName("bundleFingerprint"))
        assertEquals(DeviceInfoField.NET_HAS_DEFAULT, DeviceInfoField.fromName("netHasDefault"))
        assertTrue(DeviceInfoField.NET_HAS_DEFAULT.isInt)
        assertFalse(DeviceInfoField.OAID.isInt)

        val status = store.applyOverrides(
            mapOf(
                DeviceInfoField.OAID to "0d000721-1145-1400-8000-000000114514",
                DeviceInfoField.AAID to "114514",
                DeviceInfoField.NET_HAS_DEFAULT to 1
            )
        )
        assertEquals(3, status.snapshots.count { it.overridden })
        assertEquals("114514", store.getFieldSnapshot(DeviceInfoField.AAID).stringValue)
        assertEquals(1, store.getFieldSnapshot(DeviceInfoField.NET_HAS_DEFAULT).intValue)

        val cleared = store.reset(listOf(DeviceInfoField.OAID, DeviceInfoField.AAID))
        assertFalse(cleared.snapshots.first { it.field == DeviceInfoField.OAID }.overridden)
        assertTrue(cleared.snapshots.first { it.field == DeviceInfoField.NET_HAS_DEFAULT }.overridden)
    }

    private fun httpRequest(method: String, urlStr: String, body: String?): Pair<Int, String> {
        val conn = URL(urlStr).openConnection() as HttpURLConnection
        conn.requestMethod = method
        conn.connectTimeout = 2000
        conn.readTimeout = 2000
        if (body != null) {
            conn.doOutput = true
            conn.setRequestProperty("Content-Type", "application/json")
            conn.outputStream.use { it.write(body.toByteArray(Charsets.UTF_8)) }
        }
        val code = conn.responseCode
        val stream = if (code < 400) conn.inputStream else conn.errorStream
        val resp = stream?.bufferedReader()?.readText() ?: ""
        conn.disconnect()
        return code to resp
    }
}
