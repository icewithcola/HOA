package app.hackeris.hoa

import app.hackeris.hoa.hap.ElfDepReader
import app.hackeris.hoa.hap.ElfNativeOps
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.hap.ElfPatcher
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.nio.file.Files

class ElfPatchCacheTest {

    private lateinit var tempDir: File

    @Before
    fun setUp() {
        tempDir = Files.createTempDirectory("hoa_elf_cache_test").toFile()
    }

    @After
    fun tearDown() {
        tempDir.deleteRecursively()
    }

    /**
     * Synthesizes a minimal valid little-endian ELF64 shared object containing
     * PT_LOAD + PT_DYNAMIC + .dynstr with the requested DT_NEEDED entries.
     */
    private fun writeSyntheticElf64(file: File, needed: List<String>) {
        // Layout:
        //   0x0000: Elf64_Ehdr (64 bytes)
        //   0x0040: 2 x Elf64_Phdr (112 bytes: PT_LOAD, PT_DYNAMIC)
        //   0x0100: .dynstr
        //   0x0300: .dynamic (DT_STRTAB, DT_STRSZ, DT_NEEDED..., DT_NULL)
        val dynstrBaos = ByteArrayOutputStream()
        dynstrBaos.write(0) // index 0 = empty string
        val offsets = ArrayList<Int>(needed.size)
        for (name in needed) {
            offsets.add(dynstrBaos.size())
            dynstrBaos.write(name.toByteArray(Charsets.UTF_8))
            dynstrBaos.write(0)
        }
        val dynstr = dynstrBaos.toByteArray()

        val dynstrOff = 0x100
        val dynamicOff = 0x300
        val dynEntriesCount = 2 + needed.size + 1 // STRTAB, STRSZ, NEEDED..., NULL
        val dynamicSize = dynEntriesCount * 16
        val totalSize = dynamicOff + dynamicSize
        val buf = ByteBuffer.allocate(totalSize).order(ByteOrder.LITTLE_ENDIAN)

        // ELF header
        buf.put(0, 0x7f.toByte())
        buf.put(1, 'E'.code.toByte())
        buf.put(2, 'L'.code.toByte())
        buf.put(3, 'F'.code.toByte())
        buf.put(4, 2.toByte()) // ELFCLASS64
        buf.put(5, 1.toByte()) // ELFDATA2LSB
        buf.put(6, 1.toByte()) // EV_CURRENT
        buf.putShort(16, 3.toShort()) // ET_DYN
        buf.putShort(18, 183.toShort()) // EM_AARCH64
        buf.putInt(20, 1) // e_version
        buf.putLong(32, 0x40L) // e_phoff
        buf.putShort(52, 64.toShort()) // e_ehsize
        buf.putShort(54, 56.toShort()) // e_phentsize
        buf.putShort(56, 2.toShort()) // e_phnum

        // Phdr 0: PT_LOAD covering the whole file at vaddr 0
        val ph0 = 0x40
        buf.putInt(ph0 + 0, 1) // PT_LOAD
        buf.putInt(ph0 + 4, 5) // PF_R | PF_X
        buf.putLong(ph0 + 8, 0L) // p_offset
        buf.putLong(ph0 + 16, 0L) // p_vaddr
        buf.putLong(ph0 + 24, 0L) // p_paddr
        buf.putLong(ph0 + 32, totalSize.toLong()) // p_filesz
        buf.putLong(ph0 + 40, totalSize.toLong()) // p_memsz
        buf.putLong(ph0 + 48, 0x1000L) // p_align

        // Phdr 1: PT_DYNAMIC
        val ph1 = 0x40 + 56
        buf.putInt(ph1 + 0, 2) // PT_DYNAMIC
        buf.putInt(ph1 + 4, 6) // PF_R | PF_W
        buf.putLong(ph1 + 8, dynamicOff.toLong())
        buf.putLong(ph1 + 16, dynamicOff.toLong())
        buf.putLong(ph1 + 24, dynamicOff.toLong())
        buf.putLong(ph1 + 32, dynamicSize.toLong())
        buf.putLong(ph1 + 40, dynamicSize.toLong())
        buf.putLong(ph1 + 48, 8L)

        // .dynstr
        System.arraycopy(dynstr, 0, buf.array(), dynstrOff, dynstr.size)

        // .dynamic
        var pos = dynamicOff
        buf.putLong(pos, 5L); buf.putLong(pos + 8, dynstrOff.toLong()); pos += 16 // DT_STRTAB
        buf.putLong(pos, 10L); buf.putLong(pos + 8, dynstr.size.toLong()); pos += 16 // DT_STRSZ
        for (off in offsets) {
            buf.putLong(pos, 1L); buf.putLong(pos + 8, off.toLong()); pos += 16 // DT_NEEDED
        }
        buf.putLong(pos, 0L); buf.putLong(pos + 8, 0L) // DT_NULL

        file.parentFile?.mkdirs()
        file.writeBytes(buf.array())
    }

    @Test
    fun elfDepReader_readsNeededAndHandlesMalformedFilesSafely() {
        val elf = File(tempDir, "libapp.so")
        writeSyntheticElf64(elf, listOf("libb.so", "libcore.so", "libutils.so"))
        assertEquals(listOf("libb.so", "libcore.so", "libutils.so"), ElfDepReader.readNeeded(elf))

        val garbage = File(tempDir, "garbage.so").apply { writeBytes("NOT_AN_ELF_FILE".toByteArray()) }
        assertTrue(ElfDepReader.readNeeded(garbage).isEmpty())

        val truncated = File(tempDir, "trunc.so").apply { writeBytes(ByteArray(32)) }
        assertTrue(ElfDepReader.readNeeded(truncated).isEmpty())
    }

    @Test
    fun topologicalSort_ordersDependenciesBeforeDependentsAndHandlesCycles() {
        // libapp -> libmid, libutils; libmid -> libbase; libutils -> libbase
        val names = listOf("libapp.so", "libmid.so", "libutils.so", "libbase.so")
        val deps = mapOf(
            "libapp.so" to listOf("libmid.so", "libutils.so", "libb.so"),
            "libmid.so" to listOf("libbase.so"),
            "libutils.so" to listOf("libbase.so"),
            "libbase.so" to listOf("libb.so")
        )
        val order = ElfDepReader.topologicalSort(names, deps)
        assertEquals(4, order.size)
        assertEquals("libbase.so", order.first())
        assertEquals("libapp.so", order.last())
        assertTrue(order.indexOf("libbase.so") < order.indexOf("libmid.so"))
        assertTrue(order.indexOf("libbase.so") < order.indexOf("libutils.so"))

        // Cycle A <-> B plus leaf C
        val cyclic = ElfDepReader.topologicalSort(
            listOf("liba.so", "libb_dep.so", "libc_leaf.so"),
            mapOf("liba.so" to listOf("libb_dep.so"), "libb_dep.so" to listOf("liba.so"))
        )
        assertEquals(3, cyclic.size)
        assertEquals("libc_leaf.so", cyclic[0])
    }

    @Test
    fun elfPatchCache_coldMissThenWarmHitAndInvalidation() {
        val moduleDir = File(tempDir, "com.example.demo.entry")
        val abiDir = File(moduleDir, "libs/arm64-v8a")
        val libBase = File(abiDir, "libbase.so")
        val libMid = File(abiDir, "libmid.so")
        val libEntry = File(abiDir, "libentry.so")
        writeSyntheticElf64(libBase, listOf("libb.so"))
        writeSyntheticElf64(libMid, listOf("libbase.so"))
        writeSyntheticElf64(libEntry, listOf("libmid.so"))

        val ops = FakeElfNativeOps()

        // 1. Cold launch -> cache MISS, patches all 3, loads in topological order in 1 pass
        val cold = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertFalse(cold.cacheHit)
        assertEquals(3, cold.totalSo)
        assertEquals(3, cold.patchedSo)
        assertEquals(1, cold.passes)
        assertEquals(listOf("libbase.so", "libmid.so", "libentry.so"), cold.loadOrder)
        assertEquals(listOf("libbase.so", "libmid.so", "libentry.so"), ops.loadedOrder)
        assertEquals(3, ops.patchRunpathCalls)
        assertEquals(3, ops.patchSignalsCalls)
        assertEquals(3, ops.patchGotCalls)

        val info = ElfPatchCache.inspectModule(moduleDir, "arm64-v8a")
        assertTrue(info.isCached)
        assertEquals(ElfPatchCache.SCHEMA_VERSION, info.schemaVersion)
        assertEquals(3, info.loadOrderCount)

        // 2. Warm launch -> cache HIT, 0 disk patch calls, still loads in topo order & runs patchGot!
        ops.resetCounts()
        val warm = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertTrue(warm.cacheHit)
        assertEquals(0, warm.patchedSo)
        assertEquals(0, ops.patchSoCalls)
        assertEquals(0, ops.patchRunpathCalls)
        assertEquals(0, ops.patchSignalsCalls)
        assertEquals(3, ops.patchGotCalls)
        assertEquals(listOf("libbase.so", "libmid.so", "libentry.so"), ops.loadedOrder)

        // 3. Mtime change -> cache INVALIDATED -> re-patches!
        ops.resetCounts()
        libMid.setLastModified(libMid.lastModified() + 5000L)
        val afterMtime = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertFalse(afterMtime.cacheHit)
        assertEquals(3, ops.patchRunpathCalls)

        // 4. Schema version bump -> cache INVALIDATED!
        ops.resetCounts()
        val cacheFile = File(abiDir, ElfPatchCache.CACHE_FILE_NAME)
        cacheFile.writeText(cacheFile.readText().replace("\"schemaVersion\":${ElfPatchCache.SCHEMA_VERSION}", "\"schemaVersion\":999"))
        val afterSchema = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertFalse(afterSchema.cacheHit)

        // 5. Explicit invalidateModule -> cache cleared, next launch is MISS
        assertEquals(1, ElfPatchCache.invalidateModule(moduleDir))
        assertFalse(ElfPatchCache.inspectModule(moduleDir, "arm64-v8a").isCached)
        ops.resetCounts()
        val afterInvalidate = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertFalse(afterInvalidate.cacheHit)
    }

    @Test
    fun elfPatchCache_reportsClearDlopenFailuresAndLibcxxIsolation() {
        val moduleDir = File(tempDir, "com.example.fail.entry")
        val abiDir = File(moduleDir, "libs/arm64-v8a")
        writeSyntheticElf64(File(abiDir, "libc++_shared.so"), listOf("libb.so"))
        writeSyntheticElf64(File(abiDir, "libbroken.so"), listOf("libcpp_n1_oh.so", "libmissing.so"))

        val ops = FakeElfNativeOps().apply {
            failingLibs["libbroken.so"] = ElfPatcher.NativeLoadFailure(
                target = "libbroken.so",
                error = "dlopen failed: library \"libmissing.so\" not found",
                needed = listOf("libcpp_n1_oh.so", "libmissing.so")
            )
        }

        val report = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        // libc++_shared.so was isolated to libcpp_n1_oh.so
        val isolated = File(abiDir, "libcpp_n1_oh.so")
        assertTrue(isolated.exists())
        assertTrue(report.loaded.any { it.name == "libcpp_n1_oh.so" })
        assertEquals(1, report.failed.size)
        val fail = report.failed.first()
        assertEquals("libbroken.so", fail.name)
        assertTrue(fail.dlerror.contains("libmissing.so"))
        assertEquals(listOf("libcpp_n1_oh.so", "libmissing.so"), fail.needed)
        val diag = fail.formatDiagnostic()
        assertTrue(diag.contains("libbroken.so"))
        assertTrue(diag.contains("DT_NEEDED=[libcpp_n1_oh.so, libmissing.so]"))

        // Same-size libc++_shared.so upgrade (different bytes, same length, newer mtime)
        // must invalidate cache AND refresh libcpp_n1_oh.so instead of leaving it stale.
        val origLibcxx = File(abiDir, "libc++_shared.so")
        val updatedBytes = origLibcxx.readBytes()
        updatedBytes[updatedBytes.lastIndex] = (updatedBytes[updatedBytes.lastIndex].toInt() xor 0x5A).toByte()
        val prevLen = origLibcxx.length()
        val prevMtime = origLibcxx.lastModified()
        origLibcxx.writeBytes(updatedBytes)
        origLibcxx.setLastModified(prevMtime + 5000L)
        assertEquals(prevLen, origLibcxx.length())

        ops.resetCounts()
        val upgraded = ElfPatchCache.prepareAndLoad(File(moduleDir, "libs"), "arm64-v8a", ops)
        assertFalse(upgraded.cacheHit)
        assertTrue(updatedBytes.contentEquals(isolated.readBytes()))
        // Each effective .so (libcpp_n1_oh.so + libbroken.so) patched exactly once (no redundant patchSo)
        assertEquals(2, ops.patchSoCalls)
    }

    private class FakeElfNativeOps : ElfNativeOps {
        var patchSoCalls = 0
        var patchLibcxxCalls = 0
        var patchRunpathCalls = 0
        var patchSignalsCalls = 0
        var patchGotCalls = 0
        val loadedOrder = ArrayList<String>()
        val failingLibs = HashMap<String, ElfPatcher.NativeLoadFailure>()

        fun resetCounts() {
            patchSoCalls = 0
            patchLibcxxCalls = 0
            patchRunpathCalls = 0
            patchSignalsCalls = 0
            patchGotCalls = 0
            loadedOrder.clear()
        }

        override fun patchSo(path: String): Boolean { patchSoCalls++; return true }
        override fun patchLibcxx(path: String): Boolean { patchLibcxxCalls++; return true }
        override fun patchRunpath(path: String): Boolean { patchRunpathCalls++; return true }
        override fun patchSignals(path: String): Int { patchSignalsCalls++; return 1 }
        override fun nativeLoad(path: String): Int {
            val name = File(path).name
            if (failingLibs.containsKey(name)) return -1
            loadedOrder.add(name)
            return 0
        }
        override fun patchGot(path: String): Int { patchGotCalls++; return 1 }
        override fun getLastFailure(path: String): ElfPatcher.NativeLoadFailure? = failingLibs[File(path).name]
        override fun clearFailure(path: String) {}
    }
}
