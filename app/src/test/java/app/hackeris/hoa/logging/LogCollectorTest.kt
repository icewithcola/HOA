package app.hackeris.hoa.logging

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.File
import java.nio.file.Files
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit

class LogCollectorTest {

    private lateinit var tempDir: File

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_log_collector_test").toFile()
        LogWriter.clearRingBuffer()
        LogWriter.setProcessMeta("test.proc", 1234)
        LogWriter.init(tempDir)
    }

    @After
    fun tearDown() {
        LogWriter.flush(1000L)
        LogWriter.clearRingBuffer()
        tempDir.deleteRecursively()
    }

    @Test
    fun ringBuffer_filtersByLevelAndTagAndLimit() {
        LogWriter.clearRingBuffer()
        LogWriter.d("HOA.Boot", "debug message")
        LogWriter.i("HOA.Boot", "info message")
        LogWriter.w("HOA.Elf", "warn elf message")
        LogWriter.e("HOA.Elf", "error elf message")
        LogWriter.e("HOA.Net", "error net message")

        val all = LogWriter.getRecentEntries(limit = 50)
        assertEquals(5, all.size)

        val warnPlus = LogWriter.getRecentEntries(minLevel = "W", limit = 50)
        assertEquals(3, warnPlus.size)
        assertEquals(listOf("W", "E", "E"), warnPlus.map { it.level })

        val errorOnly = LogWriter.getRecentEntries(minLevel = "error", limit = 50)
        assertEquals(2, errorOnly.size)

        val elfTag = LogWriter.getRecentEntries(tagFilter = "elf", limit = 50)
        assertEquals(2, elfTag.size)
        assertTrue(elfTag.all { it.tag == "HOA.Elf" })

        val limited = LogWriter.getRecentEntries(limit = 2)
        assertEquals(2, limited.size)
        assertEquals("error elf message", limited[0].message)
        assertEquals("error net message", limited[1].message)
    }

    @Test
    fun asyncWriter_flushesToDiskAndTailLogFileParsesEntries() {
        LogWriter.clearRingBuffer()
        LogWriter.i("HOA-BOOT", "app_onCreate: 12ms")
        LogWriter.w("BRIDGE-LOAD", "dlopen failed: missing symbol")
        LogWriter.e("HOA.App", "boom", RuntimeException("test exception"))

        assertTrue("LogWriter.flush timed out", LogWriter.flush(3000L))
        val files = LogWriter.getLogFiles()
        assertTrue("Expected log file on disk", files.isNotEmpty())

        val fileEntries = LogWriter.tailLogFile(files.first(), minLevel = "W", limit = 50)
        assertTrue("Expected >= 2 W/E entries from disk tail, got ${fileEntries.size}", fileEntries.size >= 2)
        assertTrue(fileEntries.any { it.tag == "BRIDGE-LOAD" && it.message.contains("missing symbol") })
        assertTrue(fileEntries.any { it.tag == "HOA.App" && it.message.contains("test exception") })

        val json = LogCollector.buildLogsJson(level = "I", tag = "HOA-BOOT", lines = 10, includeFileTail = true)
        assertTrue(json.getInt("count") >= 1)
        val firstEntry = json.getJSONArray("entries").getJSONObject(0)
        assertEquals("HOA-BOOT", firstEntry.getString("tag"))
    }

    @Test
    fun ringBuffer_threadSafeAndBoundedUnderConcurrency() {
        LogWriter.clearRingBuffer()
        val threads = 6
        val msgsPerThread = 500
        val latch = CountDownLatch(threads)
        for (t in 0 until threads) {
            Thread {
                try {
                    for (i in 0 until msgsPerThread) {
                        LogWriter.i("T$t", "msg $i")
                    }
                } finally {
                    latch.countDown()
                }
            }.start()
        }
        assertTrue(latch.await(15, TimeUnit.SECONDS))
        // 3000 total writes into a 2000-entry ring buffer must cap cleanly at 2000
        assertEquals(2000, LogWriter.ringSize())
        assertTrue(LogWriter.flush(3000L))
    }
}
