package app.hackeris.hoa.logging

import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.File
import java.nio.file.Files
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicLong

class BootProfilerTest {

    private lateinit var tempDir: File

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_boot_profiler_test").toFile()
    }

    @After
    fun tearDown() {
        tempDir.deleteRecursively()
    }

    @Test
    fun session_recordsPhasesNativeLibsAndFormatsSummary() {
        val clockNs = AtomicLong(1_000_000_000L)
        val session = BootProfiler.Session(
            processName = "app.hackeris.hoa:hap0",
            pid = 4242,
            isHapProcess = true,
            clockNanos = { clockNs.get() },
            epochMs = { 1700000000000L },
            emitLog = false
        )
        session.setHapIdentity("com.example.demo", "entry", "EntryAbility")

        session.beginPhase("load_libb")
        clockNs.addAndGet(15_000_000L) // +15ms
        assertEquals(15L, session.endPhase("load_libb"))

        session.measure("load_arkui_android", detail = "79MB") {
            clockNs.addAndGet(120_000_000L) // +120ms
        }

        session.setElfCacheStats(cacheHit = true, totalSo = 4, patchedSo = 0)
        session.recordNativeLib("libb.so", "loadLibrary", ok = true, durationMs = 15L)
        session.recordNativeLib(
            name = "libbroken.so",
            mode = "hapNativeLoad",
            ok = false,
            durationMs = 3L,
            error = "cannot locate symbol foo",
            needed = listOf("libb.so", "libmissing.so")
        )

        val snap = session.snapshot()
        assertEquals("app.hackeris.hoa:hap0", snap.processName)
        assertEquals(4242, snap.pid)
        assertTrue(snap.isHapProcess)
        assertEquals("com.example.demo", snap.bundleName)
        assertEquals("entry", snap.moduleName)
        assertEquals("EntryAbility", snap.abilityName)
        assertEquals(135L, snap.totalDurationMs)
        assertEquals(true, snap.elfCacheHit)
        assertEquals(4, snap.elfTotalSo)
        assertEquals(0, snap.elfPatchedSo)
        assertEquals(2, snap.phases.size)
        assertEquals(0L, snap.phases[0].startOffsetMs)
        assertEquals(15L, snap.phases[0].durationMs)
        assertEquals(15L, snap.phases[1].startOffsetMs)
        assertEquals(120L, snap.phases[1].durationMs)
        assertEquals(1, snap.loadedLibsCount)
        assertEquals(1, snap.failedLibsCount)

        // Round-trip JSON
        val restored = BootProfiler.SessionSnapshot.fromJson(snap.toJson())
        assertEquals(snap, restored)

        val summary = snap.formatSummary()
        assertTrue(summary.contains("com.example.demo/entry"))
        assertTrue(summary.contains("elfCache=HIT"))
        assertTrue(summary.contains("libbroken.so"))
        assertTrue(summary.contains("cannot locate symbol foo"))
        assertTrue(summary.contains("libmissing.so"))
    }

    @Test
    fun persistAndReload_supportsMainAndPerBundleHapSnapshots() {
        val mainSnap = BootProfiler.SessionSnapshot(
            processName = "app.hackeris.hoa",
            pid = 1001,
            isHapProcess = false,
            startedAtEpochMs = 1700000001000L,
            totalDurationMs = 22L,
            phases = listOf(BootProfiler.PhaseRecord("app_onCreate", 0L, 22L, "main", true)),
            nativeLibs = listOf(BootProfiler.NativeLibRecord("libb.so", "loadLibrary", true, 5L))
        )
        val hapSnap1 = BootProfiler.SessionSnapshot(
            processName = "app.hackeris.hoa:hap0",
            pid = 2001,
            isHapProcess = true,
            bundleName = "com.example.one",
            moduleName = "entry",
            abilityName = "EntryAbility",
            startedAtEpochMs = 1700000002000L,
            totalDurationMs = 310L,
            elfCacheHit = false,
            elfTotalSo = 3,
            elfPatchedSo = 3,
            phases = listOf(BootProfiler.PhaseRecord("ability_onCreate", 200L, 110L, "ok", true)),
            nativeLibs = listOf(
                BootProfiler.NativeLibRecord("libarkui_android.so", "loadLibrary", true, 120L),
                BootProfiler.NativeLibRecord("libentry.so", "hapNativeLoad", true, 25L)
            )
        )
        val hapSnap2 = BootProfiler.SessionSnapshot(
            processName = "app.hackeris.hoa:hap1",
            pid = 2002,
            isHapProcess = true,
            bundleName = "com.example.two",
            moduleName = "feature",
            abilityName = "MainAbility",
            startedAtEpochMs = 1700000003000L,
            totalDurationMs = 190L,
            elfCacheHit = true,
            elfTotalSo = 2,
            elfPatchedSo = 0,
            phases = listOf(BootProfiler.PhaseRecord("ability_onCreate", 140L, 50L, "ok", true)),
            nativeLibs = listOf(
                BootProfiler.NativeLibRecord("libfail.so", "hapNativeLoad", false, 2L, "dlopen error", listOf("libx.so"))
            )
        )

        BootProfiler.persistSnapshot(tempDir, mainSnap)
        BootProfiler.persistSnapshot(tempDir, hapSnap1)
        BootProfiler.persistSnapshot(tempDir, hapSnap2)

        assertEquals(mainSnap, BootProfiler.loadLastMainBoot(tempDir))
        assertEquals(hapSnap2, BootProfiler.loadLastHapBoot(tempDir))
        assertEquals(hapSnap1, BootProfiler.loadLastHapBoot(tempDir, "com.example.one", "entry"))
        assertEquals(hapSnap1, BootProfiler.loadLastHapBoot(tempDir, "com.example.one"))
        assertNull(BootProfiler.loadLastHapBoot(tempDir, "com.example.nonexistent"))

        val savedList = BootProfiler.listSavedHapBoots(tempDir)
        assertEquals(2, savedList.size)

        val timingsJson = BootProfiler.buildBootTimingsJson(tempDir, "com.example.one")
        assertNotNull(timingsJson.optJSONObject("lastHapLaunch"))
        assertEquals("com.example.one", timingsJson.getJSONObject("lastHapLaunch").getString("bundleName"))
        assertEquals(2, timingsJson.getJSONArray("recentHapLaunches").length())

        val libsJson = BootProfiler.buildNativeLibsJson(tempDir)
        assertEquals("com.example.two", libsJson.getString("bundleName"))
        assertEquals(0, libsJson.getInt("loadedCount"))
        assertEquals(1, libsJson.getInt("failedCount"))
    }

    @Test
    fun session_threadSafetyUnderConcurrentUpdates() {
        val session = BootProfiler.Session("app.hackeris.hoa:hap2", 3333, true, emitLog = false)
        val threads = 8
        val perThread = 50
        val latch = CountDownLatch(threads)
        for (t in 0 until threads) {
            Thread {
                try {
                    for (i in 0 until perThread) {
                        session.mark("phase_${t}_$i")
                        session.recordNativeLib("lib_${t}_$i.so", "loadGlobal", ok = i % 2 == 0, durationMs = 1L)
                    }
                } finally {
                    latch.countDown()
                }
            }.start()
        }
        assertTrue(latch.await(10, TimeUnit.SECONDS))
        val snap = session.snapshot()
        assertEquals(threads * perThread, snap.phases.size)
        assertEquals(threads * perThread, snap.nativeLibs.size)
        assertFalse(snap.phases.isEmpty())
    }
}
