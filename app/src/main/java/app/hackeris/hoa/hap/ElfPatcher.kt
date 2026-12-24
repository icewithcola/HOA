package app.hackeris.hoa.hap

import app.hackeris.hoa.logging.LogWriter
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.RandomAccessFile
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.PriorityQueue
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.atomic.AtomicBoolean

object ElfPatcher {

    private val libBLoaded = AtomicBoolean(false)
    private val loadLock = Any()

    data class NativeLoadFailure(
        val target: String,
        val error: String,
        val needed: List<String>,
        val timestampMs: Long = System.currentTimeMillis()
    )

    private val failureByTarget = ConcurrentHashMap<String, NativeLoadFailure>()

    init {
        // Ensure libb.so is loaded on first access (e.g. when HapInstaller
        // calls patchSo() in the main process before background warmup finishes).
        // Harmless no-op if already loaded or running on host JVM unit tests.
        ensureLoaded()
    }

    /**
     * Marks `libb.so` as already loaded (called by HoaApplication when it loads
     * `libb.so` explicitly in `:hapN` or warmup threads).
     */
    fun markLibBLoaded() {
        libBLoaded.set(true)
    }

    fun isLibBLoaded(): Boolean = libBLoaded.get()

    /**
     * Thread-safe, idempotent loader for `libb.so`. Returns true if loaded.
     */
    fun ensureLoaded(): Boolean {
        if (libBLoaded.get()) return true
        synchronized(loadLock) {
            if (libBLoaded.get()) return true
            return try {
                System.loadLibrary("b")
                libBLoaded.set(true)
                true
            } catch (_: UnsatisfiedLinkError) {
                false
            } catch (_: SecurityException) {
                false
            }
        }
    }

    /**
     * Invoked from `elf_patch_jni.c` ONLY when `dlopen()` fails so Kotlin
     * callers receive exact `dlerror()` diagnostics and the `DT_NEEDED` chain.
     */
    @JvmStatic
    fun onNativeLoadFailure(target: String, error: String, neededCsv: String) {
        val needed = neededCsv.split(',')
            .map { it.trim() }
            .filter { it.isNotEmpty() }
        val info = NativeLoadFailure(target = target, error = error, needed = needed)
        failureByTarget[target] = info
        val base = File(target).name
        if (base.isNotEmpty() && base != target) {
            failureByTarget[base] = info
        }
    }

    fun getLastFailure(targetOrBasename: String): NativeLoadFailure? {
        return failureByTarget[targetOrBasename]
            ?: failureByTarget[File(targetOrBasename).name]
    }

    fun clearFailure(targetOrBasename: String) {
        failureByTarget.remove(targetOrBasename)
        val base = File(targetOrBasename).name
        if (base.isNotEmpty()) failureByTarget.remove(base)
    }

    fun clearAllFailures() {
        failureByTarget.clear()
    }

    @JvmStatic
    external fun patchSo(path: String): Boolean

    /**
     * Patch GOT entries for "sigaction" in a loaded .so to point to
     * libb.so's bridge, bypassing libsigchain.so interception.
     * Returns the number of GOT entries patched.
     */
    @JvmStatic
    external fun patchGot(path: String): Int

    /**
     * Load an .so via native dlopen(RTLD_GLOBAL), bypassing the
     * Android classloader namespace so DT_NEEDED dependencies within
     * the HAP can resolve each other's symbols.
     * Returns 0 on success, -1 on failure.
     */
    @JvmStatic
    external fun nativeLoad(path: String): Int

    /**
     * Fast-path load for cached topological order: a single dlopen(RTLD_GLOBAL)
     * without the RTLD_NOLOAD probe or DT_NEEDED re-parse. Returns 0 on success.
     */
    @JvmStatic
    external fun nativeLoadDirect(path: String): Int

    /**
     * Patch DT_RUNPATH (and DT_RPATH) of an ELF .so to "$ORIGIN"
     * so that DT_NEEDED dependencies resolve from the same directory.
     * Returns true if a RUNPATH/RPATH was found and patched.
     */
    @JvmStatic
    external fun patchRunpath(path: String): Boolean

    /**
     * Patch DT_SONAME and DT_NEEDED matching "libc++_shared.so" to
     * "libcpp_n1_oh.so" so OHOS std::__n1 libc++ does not collide with
     * Android NDK's libc++_shared.so (std::__ndk1).
     */
    @JvmStatic
    external fun patchLibcxx(path: String): Boolean

    /**
     * Rewrite UND signal symbol names (sigaction, sigprocmask, signal) in
     * .dynstr to libb.so aliases (hoa_sigac, hoa_sigmask, hoa_sg) on disk
     * before dlopen(), so constructors (.init/.init_array) resolve directly
     * to libb.so's musl ABI bridge instead of libsigchain.so/bionic.
     * Returns the number of symbols patched, or -1 on error.
     */
    @JvmStatic
    external fun patchSignals(path: String): Int

    /**
     * Load or promote a shared library in the caller's linker namespace
     * (clns) with RTLD_GLOBAL so its symbols are visible to subsequent
     * dlopen() calls without explicit DT_NEEDED entries.
     */
    @JvmStatic
    external fun loadGlobal(name: String): Boolean

    /**
     * Call `mmkvInitialize(rootDir, logLevel)` from an already-loaded HAP
     * libmmkv.so. HAP startup tasks normally do this via appStartup, which
     * ArkUI-X does not implement, so the first mmkvWithID() call would
     * otherwise abort with "You should Call MMKV.initialize() first.".
     */
    @JvmStatic
    external fun initMmkv(rootDir: String): Boolean
}

/**
 * Pure-Kotlin bounds-checked ELF64 `DT_NEEDED` reader and topological sorter.
 * Reads only the ELF headers, `PT_DYNAMIC`, and `.dynstr` (never the whole `.so`),
 * and is fully unit-testable on the host JVM.
 */
object ElfDepReader {
    private const val ELFCLASS64 = 2
    private const val ELFDATA2LSB = 1
    private const val PT_LOAD = 1
    private const val PT_DYNAMIC = 2
    private const val DT_NULL = 0L
    private const val DT_NEEDED = 1L
    private const val DT_STRTAB = 5L
    private const val DT_STRSZ = 10L
    private const val MAX_DYNSTR_BYTES = 16 * 1024 * 1024

    fun readNeeded(file: File): List<String> {
        if (!file.isFile || file.length() < 64L) return emptyList()
        return try {
            RandomAccessFile(file, "r").use { raf ->
                val fileSize = raf.length()
                val ehdrBytes = ByteArray(64)
                raf.readFully(ehdrBytes)

                // ELF magic + 64-bit little-endian check
                if (ehdrBytes[0] != 0x7f.toByte() ||
                    ehdrBytes[1] != 'E'.code.toByte() ||
                    ehdrBytes[2] != 'L'.code.toByte() ||
                    ehdrBytes[3] != 'F'.code.toByte() ||
                    ehdrBytes[4].toInt() != ELFCLASS64 ||
                    ehdrBytes[5].toInt() != ELFDATA2LSB
                ) {
                    return emptyList()
                }

                val ehdr = ByteBuffer.wrap(ehdrBytes).order(ByteOrder.LITTLE_ENDIAN)
                val phoff = ehdr.getLong(32)
                val phentsize = ehdr.getShort(54).toInt() and 0xFFFF
                val phnum = ehdr.getShort(56).toInt() and 0xFFFF

                if (phoff <= 0L || phnum <= 0 || phentsize < 56) return emptyList()
                val phTableSize = phentsize.toLong() * phnum.toLong()
                if (phoff > fileSize || phTableSize > fileSize - phoff || phTableSize > 4L * 1024 * 1024) {
                    return emptyList()
                }

                val phBytes = ByteArray(phTableSize.toInt())
                raf.seek(phoff)
                raf.readFully(phBytes)
                val phBuf = ByteBuffer.wrap(phBytes).order(ByteOrder.LITTLE_ENDIAN)

                var dynOffset = -1L
                var dynFilesz = 0L
                data class LoadSeg(val offset: Long, val vaddr: Long, val filesz: Long)
                val loadSegs = ArrayList<LoadSeg>()

                for (i in 0 until phnum) {
                    val base = i * phentsize
                    val pType = phBuf.getInt(base)
                    val pOffset = phBuf.getLong(base + 8)
                    val pVaddr = phBuf.getLong(base + 16)
                    val pFilesz = phBuf.getLong(base + 32)
                    if (pOffset < 0L || pFilesz < 0L || pOffset > fileSize || pFilesz > fileSize - pOffset) {
                        continue
                    }
                    if (pType == PT_DYNAMIC && dynOffset < 0L) {
                        dynOffset = pOffset
                        dynFilesz = pFilesz
                    } else if (pType == PT_LOAD) {
                        loadSegs.add(LoadSeg(pOffset, pVaddr, pFilesz))
                    }
                }

                if (dynOffset < 0L || dynFilesz < 16L || dynFilesz > 4L * 1024 * 1024) {
                    return emptyList()
                }

                val dynBytes = ByteArray(dynFilesz.toInt())
                raf.seek(dynOffset)
                raf.readFully(dynBytes)
                val dynBuf = ByteBuffer.wrap(dynBytes).order(ByteOrder.LITTLE_ENDIAN)
                val dynCount = (dynFilesz / 16L).toInt()

                var strtabVa = -1L
                var strsz = 0L
                val neededOffsets = ArrayList<Long>()
                for (i in 0 until dynCount) {
                    val tag = dynBuf.getLong(i * 16)
                    val value = dynBuf.getLong(i * 16 + 8)
                    if (tag == DT_NULL) break
                    when (tag) {
                        DT_STRTAB -> strtabVa = value
                        DT_STRSZ -> strsz = value
                        DT_NEEDED -> neededOffsets.add(value)
                    }
                }

                if (strtabVa < 0L || neededOffsets.isEmpty()) return emptyList()

                var strtabFileOff = -1L
                var resolvedStrsz = 0L
                for (seg in loadSegs) {
                    if (strtabVa >= seg.vaddr && strtabVa < seg.vaddr + seg.filesz) {
                        val avail = (seg.vaddr + seg.filesz) - strtabVa
                        resolvedStrsz = if (strsz > 0L) minOf(strsz, avail) else avail
                        strtabFileOff = seg.offset + (strtabVa - seg.vaddr)
                        break
                    }
                }

                if (strtabFileOff < 0L || resolvedStrsz <= 0L || resolvedStrsz > MAX_DYNSTR_BYTES) {
                    return emptyList()
                }
                if (strtabFileOff > fileSize || resolvedStrsz > fileSize - strtabFileOff) {
                    return emptyList()
                }

                val strtab = ByteArray(resolvedStrsz.toInt())
                raf.seek(strtabFileOff)
                raf.readFully(strtab)

                val result = ArrayList<String>(neededOffsets.size)
                for (off in neededOffsets) {
                    if (off < 0L || off >= strtab.size) continue
                    val start = off.toInt()
                    var end = start
                    while (end < strtab.size && strtab[end] != 0.toByte()) {
                        end++
                    }
                    if (end > start && end < strtab.size) {
                        result.add(String(strtab, start, end - start, Charsets.UTF_8))
                    }
                }
                result
            }
        } catch (_: Exception) {
            emptyList()
        }
    }

    /**
     * Computes a deterministic topological load order so local dependencies
     * (those present in [soNames]) are loaded before the libraries that depend
     * on them. Cyclic subgraphs are appended deterministically in sorted order.
     */
    fun topologicalSort(
        soNames: Collection<String>,
        neededMap: Map<String, List<String>>
    ): List<String> {
        val unique = soNames.toSet()
        if (unique.size <= 1) return unique.sorted()

        val inDegree = HashMap<String, Int>(unique.size)
        val dependents = HashMap<String, MutableList<String>>(unique.size)
        for (name in unique) {
            inDegree[name] = 0
            dependents[name] = ArrayList()
        }

        for (name in unique) {
            val deps = neededMap[name].orEmpty()
                .filter { it in unique && it != name }
                .distinct()
            inDegree[name] = deps.size
            for (dep in deps) {
                dependents[dep]!!.add(name)
            }
        }

        val ready = PriorityQueue<String>()
        for ((name, deg) in inDegree) {
            if (deg == 0) ready.add(name)
        }

        val ordered = ArrayList<String>(unique.size)
        while (ready.isNotEmpty()) {
            val cur = ready.poll()!!
            ordered.add(cur)
            for (next in dependents[cur].orEmpty()) {
                val newDeg = (inDegree[next] ?: 1) - 1
                inDegree[next] = newDeg
                if (newDeg == 0) {
                    ready.add(next)
                }
            }
        }

        // Append any cyclic members deterministically
        if (ordered.size < unique.size) {
            val placed = ordered.toHashSet()
            unique.filter { it !in placed }.sorted().forEach { ordered.add(it) }
        }
        return ordered
    }
}

/**
 * Abstraction over native ELF patch / load JNI calls so [ElfPatchCache] can be
 * thoroughly unit-tested on the host JVM without loading `libb.so`.
 */
interface ElfNativeOps {
    fun patchSo(path: String): Boolean
    fun patchLibcxx(path: String): Boolean
    fun patchRunpath(path: String): Boolean
    fun patchSignals(path: String): Int
    fun nativeLoad(path: String): Int
    fun nativeLoadDirect(path: String): Int = nativeLoad(path)
    fun patchGot(path: String): Int
    fun getLastFailure(path: String): ElfPatcher.NativeLoadFailure?
    fun clearFailure(path: String)
}

object DefaultElfNativeOps : ElfNativeOps {
    override fun patchSo(path: String): Boolean = ElfPatcher.patchSo(path)
    override fun patchLibcxx(path: String): Boolean = ElfPatcher.patchLibcxx(path)
    override fun patchRunpath(path: String): Boolean = ElfPatcher.patchRunpath(path)
    override fun patchSignals(path: String): Int = ElfPatcher.patchSignals(path)
    override fun nativeLoad(path: String): Int = ElfPatcher.nativeLoad(path)
    override fun nativeLoadDirect(path: String): Int = ElfPatcher.nativeLoadDirect(path)
    override fun patchGot(path: String): Int = ElfPatcher.patchGot(path)
    override fun getLastFailure(path: String): ElfPatcher.NativeLoadFailure? = ElfPatcher.getLastFailure(path)
    override fun clearFailure(path: String) = ElfPatcher.clearFailure(path)
}

/**
 * Validated ELF patch and dependency-graph stamp cache.
 *
 * On first launch (or whenever any `.so` file's name, size, mtime, or the
 * patcher [SCHEMA_VERSION] changes), patches `.so` files on disk, parses
 * `DT_NEEDED`, computes topological load order, and writes
 * `.hoa_elf_patch_cache.json`.
 *
 * On warm launches (cache hit), skips all ELF parsing and `.dynstr` rewrites
 * and loads `.so` libraries directly in cached topological order.
 */
object ElfPatchCache {

    private const val TAG = "HOA.ElfCache"
    const val SCHEMA_VERSION = 1
    const val CACHE_FILE_NAME = ".hoa_elf_patch_cache.json"
    private const val ISOLATED_LIBCXX_NAME = "libcpp_n1_oh.so"
    private const val ORIGINAL_LIBCXX_NAME = "libc++_shared.so"

    data class SoStamp(
        val name: String,
        val size: Long,
        val mtimeMs: Long,
        val needed: List<String> = emptyList()
    ) {
        fun toJson(): JSONObject {
            val arr = JSONArray()
            for (n in needed) arr.put(n)
            return JSONObject()
                .put("name", name)
                .put("size", size)
                .put("mtimeMs", mtimeMs)
                .put("needed", arr)
        }

        companion object {
            fun fromJson(obj: JSONObject): SoStamp {
                val needed = ArrayList<String>()
                obj.optJSONArray("needed")?.let { arr ->
                    for (i in 0 until arr.length()) {
                        val s = arr.optString(i, "")
                        if (s.isNotEmpty()) needed.add(s)
                    }
                }
                return SoStamp(
                    name = obj.optString("name", ""),
                    size = obj.optLong("size", -1L),
                    mtimeMs = obj.optLong("mtimeMs", -1L),
                    needed = needed
                )
            }
        }
    }

    data class CacheManifest(
        val schemaVersion: Int,
        val abi: String,
        val updatedAtEpochMs: Long,
        val hasIsolatedLibcxx: Boolean,
        val files: List<SoStamp>,
        val loadOrder: List<String>
    ) {
        fun toJson(): JSONObject {
            val filesArr = JSONArray()
            for (f in files) filesArr.put(f.toJson())
            val orderArr = JSONArray()
            for (n in loadOrder) orderArr.put(n)
            return JSONObject()
                .put("schemaVersion", schemaVersion)
                .put("abi", abi)
                .put("updatedAtEpochMs", updatedAtEpochMs)
                .put("hasIsolatedLibcxx", hasIsolatedLibcxx)
                .put("files", filesArr)
                .put("loadOrder", orderArr)
        }

        companion object {
            fun fromJson(obj: JSONObject): CacheManifest? {
                val schema = obj.optInt("schemaVersion", -1)
                val abi = obj.optString("abi", "")
                if (schema <= 0 || abi.isEmpty()) return null
                val files = ArrayList<SoStamp>()
                obj.optJSONArray("files")?.let { arr ->
                    for (i in 0 until arr.length()) {
                        arr.optJSONObject(i)?.let { files.add(SoStamp.fromJson(it)) }
                    }
                }
                val order = ArrayList<String>()
                obj.optJSONArray("loadOrder")?.let { arr ->
                    for (i in 0 until arr.length()) {
                        val s = arr.optString(i, "")
                        if (s.isNotEmpty()) order.add(s)
                    }
                }
                return CacheManifest(
                    schemaVersion = schema,
                    abi = abi,
                    updatedAtEpochMs = obj.optLong("updatedAtEpochMs", 0L),
                    hasIsolatedLibcxx = obj.optBoolean("hasIsolatedLibcxx", false),
                    files = files,
                    loadOrder = order
                )
            }
        }
    }

    data class LoadedSoInfo(
        val name: String,
        val pass: Int,
        val durationMs: Long,
        val gotPatched: Int
    )

    data class FailedSoInfo(
        val name: String,
        val path: String,
        val returnCode: Int,
        val dlerror: String,
        val needed: List<String>,
        val missingLocalDeps: List<String>
    ) {
        fun formatDiagnostic(): String = buildString {
            append(name)
            append(" (ret=").append(returnCode).append("): ")
            append(dlerror)
            if (needed.isNotEmpty()) {
                append(" | DT_NEEDED=[").append(needed.joinToString(", ")).append("]")
            }
            if (missingLocalDeps.isNotEmpty()) {
                append(" | unresolvedLocal=[").append(missingLocalDeps.joinToString(", ")).append("]")
            }
        }
    }

    data class PrepareLoadReport(
        val cacheHit: Boolean,
        val totalSo: Int,
        val patchedSo: Int,
        val passes: Int,
        val patchDurationMs: Long,
        val loadDurationMs: Long,
        val loadOrder: List<String>,
        val loaded: List<LoadedSoInfo>,
        val failed: List<FailedSoInfo>
    )

    data class ModuleCacheInfo(
        val hasSoFiles: Boolean,
        val soCount: Int,
        val isCached: Boolean,
        val schemaVersion: Int?,
        val updatedAtEpochMs: Long?,
        val loadOrderCount: Int
    )

    data class GlobalCacheStats(
        val totalModulesWithSo: Int,
        val cachedModules: Int,
        val totalCachedSoFiles: Int
    ) {
        fun toJson(): JSONObject = JSONObject()
            .put("totalModulesWithSo", totalModulesWithSo)
            .put("cachedModules", cachedModules)
            .put("totalCachedSoFiles", totalCachedSoFiles)
            .put("schemaVersion", SCHEMA_VERSION)
    }

    /**
     * Prepares (patching on cache miss, skipping on validated cache hit) and
     * loads all `.so` files under [libsDir] matching [abi] in topological order.
     */
    fun prepareAndLoad(
        libsDir: File,
        abi: String,
        ops: ElfNativeOps = DefaultElfNativeOps,
        forceRepatch: Boolean = false
    ): PrepareLoadReport {
        if (!libsDir.isDirectory) {
            return PrepareLoadReport(
                cacheHit = false, totalSo = 0, patchedSo = 0, passes = 0,
                patchDurationMs = 0L, loadDurationMs = 0L,
                loadOrder = emptyList(), loaded = emptyList(), failed = emptyList()
            )
        }

        val rawSoFiles = libsDir.walkTopDown()
            .filter { it.isFile && it.parentFile?.name == abi && HapBundleLoader.isNativeLibraryName(it.name) }
            .sortedBy { it.name }
            .toList()

        if (rawSoFiles.isEmpty()) {
            return PrepareLoadReport(
                cacheHit = false, totalSo = 0, patchedSo = 0, passes = 0,
                patchDurationMs = 0L, loadDurationMs = 0L,
                loadOrder = emptyList(), loaded = emptyList(), failed = emptyList()
            )
        }

        val cacheDir = File(libsDir, abi).takeIf { it.isDirectory } ?: rawSoFiles.first().parentFile!!
        val cacheFile = File(cacheDir, CACHE_FILE_NAME)

        val patchStartNs = System.nanoTime()
        val existingManifest = if (!forceRepatch) readManifest(cacheFile) else null
        val isCacheValid = existingManifest != null && validateManifest(existingManifest, abi, rawSoFiles)

        val loadOrderFiles: List<File>
        val neededByName: Map<String, List<String>>
        val patchedCount: Int

        if (isCacheValid && existingManifest != null) {
            // Warm launch: skip ALL ELF parsing and disk patching!
            val fileByName = rawSoFiles.associateBy { it.name }
            val ordered = ArrayList<File>(existingManifest.loadOrder.size)
            val seen = HashSet<String>(existingManifest.loadOrder.size)
            for (name in existingManifest.loadOrder) {
                val f = fileByName[name]
                if (f != null && seen.add(name)) {
                    ordered.add(f)
                }
            }
            // Defensive: append any file not listed (excluding shadowed libc++_shared.so)
            for (f in rawSoFiles) {
                if (existingManifest.hasIsolatedLibcxx && f.name == ORIGINAL_LIBCXX_NAME) continue
                if (seen.add(f.name)) ordered.add(f)
            }
            loadOrderFiles = ordered
            neededByName = existingManifest.files.associate { it.name to it.needed }
            patchedCount = 0
            LogWriter.i(TAG, "ELF patch cache HIT (${loadOrderFiles.size} .so, schema=$SCHEMA_VERSION)")
        } else {
            // Cold launch or invalidated cache: isolate libc++, patch ELF, compute topo order
            val effectiveSoFiles = rawSoFiles.map { soFile ->
                if (soFile.name == ORIGINAL_LIBCXX_NAME) {
                    val isolated = File(soFile.parentFile, ISOLATED_LIBCXX_NAME)
                    // Always re-copy on cache miss so same-size libc++_shared.so upgrades
                    // never leave a stale libcpp_n1_oh.so behind.
                    soFile.copyTo(isolated, overwrite = true)
                    isolated
                } else {
                    soFile
                }
            }.distinctBy { it.absolutePath }

            val hasIsolatedLibcxx = effectiveSoFiles.any { it.name == ISOLATED_LIBCXX_NAME }
            var patched = 0

            for (soFile in effectiveSoFiles) {
                var filePatched = false
                // Ensure libc.so -> libb.so is patched (idempotent if HapInstaller already patched)
                if (ops.patchSo(soFile.absolutePath)) {
                    filePatched = true
                }
                if (hasIsolatedLibcxx && ops.patchLibcxx(soFile.absolutePath)) {
                    filePatched = true
                }
                if (ops.patchRunpath(soFile.absolutePath)) {
                    filePatched = true
                }
                if (ops.patchSignals(soFile.absolutePath) > 0) {
                    filePatched = true
                }
                if (filePatched) patched++
            }

            // Read DT_NEEDED after patching so rewritten names (e.g. libcpp_n1_oh.so) are reflected
            val neededMap = LinkedHashMap<String, List<String>>(effectiveSoFiles.size)
            for (soFile in effectiveSoFiles) {
                neededMap[soFile.name] = ElfDepReader.readNeeded(soFile)
            }

            val topoNames = ElfDepReader.topologicalSort(effectiveSoFiles.map { it.name }, neededMap)
            val fileByName = effectiveSoFiles.associateBy { it.name }
            loadOrderFiles = topoNames.mapNotNull { fileByName[it] }
            neededByName = neededMap
            patchedCount = patched

            // Re-scan disk to capture post-patch sizes & mtimes for EVERY .so in the ABI dir
            val postPatchDiskFiles = libsDir.walkTopDown()
                .filter { it.isFile && it.parentFile?.name == abi && HapBundleLoader.isNativeLibraryName(it.name) }
                .sortedBy { it.name }
                .toList()
            val stamps = postPatchDiskFiles.map { f ->
                SoStamp(
                    name = f.name,
                    size = f.length(),
                    mtimeMs = f.lastModified(),
                    needed = neededMap[f.name] ?: emptyList()
                )
            }
            val manifest = CacheManifest(
                schemaVersion = SCHEMA_VERSION,
                abi = abi,
                updatedAtEpochMs = System.currentTimeMillis(),
                hasIsolatedLibcxx = hasIsolatedLibcxx,
                files = stamps,
                loadOrder = topoNames
            )
            writeManifestAtomic(cacheFile, manifest)
            LogWriter.i(TAG, "ELF patch cache MISS — patched $patched/${effectiveSoFiles.size} .so, cached topo order (${topoNames.size})")
        }
        val patchDurationMs = (System.nanoTime() - patchStartNs) / 1_000_000L

        // Load in topological order; multi-pass fallback handles any non-standard dep shapes
        val loadStartNs = System.nanoTime()
        val remaining = loadOrderFiles.toMutableList()
        val loadedList = ArrayList<LoadedSoInfo>(loadOrderFiles.size)
        val loadedNames = HashSet<String>(loadOrderFiles.size)
        val lastReturnCodes = HashMap<String, Int>()
        var pass = 0

        while (remaining.isNotEmpty()) {
            pass++
            var progress = false
            val iter = remaining.iterator()
            while (iter.hasNext()) {
                val soFile = iter.next()
                ops.clearFailure(soFile.absolutePath)
                val t0 = System.nanoTime()
                // Warm cache hit: topological order is already known, so skip the
                // NOLOAD probe + DT_NEEDED re-parse via nativeLoadDirect; fall
                // back to the full dependency walk if the direct load fails.
                val ret = if (isCacheValid) {
                    val direct = ops.nativeLoadDirect(soFile.absolutePath)
                    if (direct == 0) 0 else ops.nativeLoad(soFile.absolutePath)
                } else {
                    ops.nativeLoad(soFile.absolutePath)
                }
                val elapsedMs = (System.nanoTime() - t0) / 1_000_000L
                if (ret == 0) {
                    iter.remove()
                    progress = true
                    loadedNames.add(soFile.name)
                    // In-memory GOT patch must run in every new process after dlopen
                    val gotPatched = ops.patchGot(soFile.absolutePath)
                    loadedList.add(LoadedSoInfo(soFile.name, pass, elapsedMs, gotPatched))
                } else {
                    lastReturnCodes[soFile.name] = ret
                }
            }
            if (!progress) break
        }

        val failedList = ArrayList<FailedSoInfo>(remaining.size)
        if (remaining.isNotEmpty()) {
            val allLocalNames = loadOrderFiles.map { it.name }.toSet()
            for (soFile in remaining) {
                val nativeFailure = ops.getLastFailure(soFile.absolutePath)
                val needed = when {
                    nativeFailure != null && nativeFailure.needed.isNotEmpty() -> nativeFailure.needed
                    !neededByName[soFile.name].isNullOrEmpty() -> neededByName[soFile.name]!!
                    else -> ElfDepReader.readNeeded(soFile)
                }
                val unresolvedLocal = needed.filter { it in allLocalNames && it !in loadedNames }
                val errText = nativeFailure?.error?.takeIf { it.isNotBlank() }
                    ?: "dlopen failed (nativeLoad returned ${lastReturnCodes[soFile.name] ?: -1})"
                val info = FailedSoInfo(
                    name = soFile.name,
                    path = soFile.absolutePath,
                    returnCode = lastReturnCodes[soFile.name] ?: -1,
                    dlerror = errText,
                    needed = needed,
                    missingLocalDeps = unresolvedLocal
                )
                failedList.add(info)
                LogWriter.e(TAG, "Native load FAILED: ${info.formatDiagnostic()}")
            }
        }
        val loadDurationMs = (System.nanoTime() - loadStartNs) / 1_000_000L

        return PrepareLoadReport(
            cacheHit = isCacheValid,
            totalSo = loadOrderFiles.size,
            patchedSo = patchedCount,
            passes = pass,
            patchDurationMs = patchDurationMs,
            loadDurationMs = loadDurationMs,
            loadOrder = loadOrderFiles.map { it.name },
            loaded = loadedList,
            failed = failedList
        )
    }

    fun validateManifest(
        manifest: CacheManifest,
        abi: String,
        diskSoFiles: List<File>
    ): Boolean {
        if (manifest.schemaVersion != SCHEMA_VERSION) return false
        if (manifest.abi != abi) return false
        if (manifest.files.size != diskSoFiles.size) return false

        val stampByName = manifest.files.associateBy { it.name }
        if (stampByName.size != diskSoFiles.size) return false

        for (file in diskSoFiles) {
            val stamp = stampByName[file.name] ?: return false
            if (stamp.size != file.length() || stamp.mtimeMs != file.lastModified()) {
                return false
            }
        }
        if (manifest.hasIsolatedLibcxx && !stampByName.containsKey(ISOLATED_LIBCXX_NAME)) {
            return false
        }
        return true
    }

    fun invalidateModule(moduleDir: File): Int {
        val libsDir = File(moduleDir, "libs")
        if (!libsDir.isDirectory) return 0
        var removed = 0
        libsDir.walkTopDown()
            .filter { it.isFile && it.name == CACHE_FILE_NAME }
            .forEach { f ->
                if (f.delete()) removed++
            }
        return removed
    }

    fun invalidateAll(hapBaseDir: File): Int {
        if (!hapBaseDir.isDirectory) return 0
        var removed = 0
        hapBaseDir.listFiles()?.forEach { moduleDir ->
            if (moduleDir.isDirectory) {
                removed += invalidateModule(moduleDir)
            }
        }
        return removed
    }

    fun inspectModule(moduleDir: File, abi: String = "arm64-v8a"): ModuleCacheInfo {
        val abiDir = File(moduleDir, "libs/$abi")
        if (!abiDir.isDirectory) {
            return ModuleCacheInfo(false, 0, false, null, null, 0)
        }
        val soFiles = abiDir.listFiles()
            ?.filter { it.isFile && HapBundleLoader.isNativeLibraryName(it.name) }
            ?.sortedBy { it.name }
            ?: emptyList()
        if (soFiles.isEmpty()) {
            return ModuleCacheInfo(false, 0, false, null, null, 0)
        }
        val manifest = readManifest(File(abiDir, CACHE_FILE_NAME))
        val valid = manifest != null && validateManifest(manifest, abi, soFiles)
        return ModuleCacheInfo(
            hasSoFiles = true,
            soCount = soFiles.size,
            isCached = valid,
            schemaVersion = manifest?.schemaVersion,
            updatedAtEpochMs = manifest?.updatedAtEpochMs,
            loadOrderCount = manifest?.loadOrder?.size ?: 0
        )
    }

    fun collectAllStats(hapBaseDir: File, abi: String = "arm64-v8a"): GlobalCacheStats {
        if (!hapBaseDir.isDirectory) return GlobalCacheStats(0, 0, 0)
        var modulesWithSo = 0
        var cachedModules = 0
        var totalCachedSo = 0
        hapBaseDir.listFiles()?.forEach { moduleDir ->
            if (moduleDir.isDirectory) {
                val info = inspectModule(moduleDir, abi)
                if (info.hasSoFiles) {
                    modulesWithSo++
                    if (info.isCached) {
                        cachedModules++
                        totalCachedSo += info.loadOrderCount
                    }
                }
            }
        }
        return GlobalCacheStats(modulesWithSo, cachedModules, totalCachedSo)
    }

    private fun readManifest(cacheFile: File): CacheManifest? {
        if (!cacheFile.isFile) return null
        return try {
            CacheManifest.fromJson(JSONObject(cacheFile.readText()))
        } catch (_: Exception) {
            null
        }
    }

    private fun writeManifestAtomic(cacheFile: File, manifest: CacheManifest) {
        try {
            val payload = manifest.toJson().toString()
            val tmp = File(
                cacheFile.parentFile,
                "${cacheFile.name}.tmp.${System.nanoTime()}.${java.util.UUID.randomUUID()}"
            )
            tmp.writeText(payload)
            if (!tmp.renameTo(cacheFile)) {
                cacheFile.writeText(payload)
                tmp.delete()
            }
        } catch (e: Exception) {
            LogWriter.w(TAG, "Failed to write ELF patch cache: ${e.message}")
        }
    }
}
