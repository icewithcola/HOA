package app.hackeris.hoa.hap

import android.content.Context
import app.hackeris.hoa.logging.LogWriter
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileOutputStream
import java.io.InputStream
import java.util.zip.ZipFile

data class InstalledHap(
    val bundleName: String,
    val moduleName: String,
    val contentDir: File,
    val moduleConfig: ModuleConfig,
    val mainAbility: String
)

class HapInstaller internal constructor(
    private val baseDir: File,
    private val sysDir: File,
    private val cacheDir: File,
    private val soPatcher: ((String) -> Boolean)? = { ElfPatcher.patchSo(it) }
) {

    // Install to filesDir/hap/ so the ArkUI-X runtime's
    // StageAssetProvider.GetAppDataModuleDir() can discover them.
    constructor(context: Context) : this(
        baseDir = File(context.filesDir, "hap"),
        sysDir = File(context.filesDir, "sys"),
        cacheDir = context.cacheDir,
        soPatcher = { ElfPatcher.patchSo(it) }
    )

    fun install(hapPath: String): InstalledHap {
        val loader = HapBundleLoader()
        HapBundleLoader.openZipFile(hapPath).use { zip ->
            val bundle = loader.parseFromZip(zip, hapPath)
            return installFromOpenZip(bundle, zip)
        }
    }

    fun install(inputStream: InputStream): InstalledHap {
        if (!cacheDir.exists()) cacheDir.mkdirs()
        val tmpFile = File(cacheDir, "hap_tmp_${System.nanoTime()}.hap")
        try {
            val buffer = ByteArray(HapBundleLoader.IO_BUFFER_SIZE)
            FileOutputStream(tmpFile).use { out ->
                HapBundleLoader.copyWithBuffer(inputStream, out, buffer)
            }
            return install(tmpFile.absolutePath)
        } finally {
            tmpFile.delete()
        }
    }

    /**
     * Installs all modules (.hsp shared packages + .hap entry/feature packages)
     * from a HarmonyOS .app bundle in dependency order (HSPs first, then entry, then feature).
     * Rolls back newly installed modules if a later module fails to install.
     */
    fun installApp(appPath: String): List<InstalledHap> {
        if (!cacheDir.exists()) cacheDir.mkdirs()
        val unwrapDir = File(cacheDir, "app_unwrap_${System.nanoTime()}")
        val installed = mutableListOf<InstalledHap>()
        try {
            val moduleFiles = HapBundleLoader().unwrapAppPackage(appPath, unwrapDir)
            for (moduleFile in moduleFiles) {
                installed.add(install(moduleFile.absolutePath))
            }
            return installed
        } catch (e: Throwable) {
            // Roll back modules installed during this batch
            for (hap in installed) {
                hap.contentDir.deleteRecursively()
                HapBundleLoader.invalidateModuleCache(hap.contentDir)
            }
            if (e is HapParseException) throw e
            throw HapParseException("Failed to install .app package '$appPath': ${e.message}", e)
        } finally {
            unwrapDir.deleteRecursively()
        }
    }

    /**
     * Installs either a single .hap/.hsp archive or a multi-module .app bundle.
     */
    fun installPackage(packagePath: String): List<InstalledHap> {
        return if (HapBundleLoader().isAppPackage(packagePath)) {
            installApp(packagePath)
        } else {
            listOf(install(packagePath))
        }
    }

    private fun installFromOpenZip(bundle: HapBundle, zip: ZipFile): InstalledHap {
        val bundleName = HapBundleLoader.validateIdentifierSegment(
            bundle.moduleConfig.bundleName.ifBlank { "unknown" },
            "bundleName"
        )
        val moduleName = HapBundleLoader.validateIdentifierSegment(
            bundle.moduleConfig.name,
            "moduleName"
        )
        // Runtime expects dot-separated: bundleName.moduleName
        val fullModuleName = "$bundleName.$moduleName"
        val targetDir = File(baseDir, fullModuleName)

        if (!baseDir.exists() && !baseDir.mkdirs()) {
            throw HapParseException("Cannot create HAP install base directory: ${baseDir.absolutePath}")
        }

        // Stage into a hidden sibling directory for atomic swap + rollback safety
        val stagingDir = File(baseDir, ".staging_${fullModuleName}_${System.nanoTime()}")
        if (!stagingDir.mkdirs()) {
            throw HapParseException("Cannot create staging directory: ${stagingDir.absolutePath}")
        }

        val buffer = ByteArray(HapBundleLoader.IO_BUFFER_SIZE)
        val extractedSoFiles = mutableListOf<File>()
        var pkgContextJson: String? = null
        var indexBytes: ByteArray? = null

        try {
            // Write manifest: Stage model uses module.json, FA model uses config.json.
            // Strip JSON5 comments / trailing commas so strict JSONObject readers & ArkUI-X runtime parse cleanly.
            val manifestFileName = if (bundle.moduleConfig.isFaModel) "config.json" else "module.json"
            val normalizedManifest = HapBundleLoader.stripJson5CommentsAndTrailingCommas(bundle.moduleConfig.rawJson)
            File(stagingDir, manifestFileName).writeText(normalizedManifest)

            // Single sequential pass over ZIP entries with a single reusable 64KB buffer.
            val entries = zip.entries()
            while (entries.hasMoreElements()) {
                val entry = entries.nextElement()
                val name = entry.name
                if (entry.isDirectory) {
                    HapBundleLoader.validateArchiveEntryName(name.trimEnd('/'))
                    continue
                }

                val isNativeLibrary = HapBundleLoader.isNativeLibraryEntry(name)
                when {
                    name == "pkgContextInfo.json" -> {
                        pkgContextJson = HapBundleLoader.readZipEntryText(zip, entry)
                    }
                    name == "resources.index" -> {
                        val outFile = HapBundleLoader.resolveSafeEntryFile(stagingDir, name)
                        val captureInMemory = entry.size in 0L..MAX_IN_MEMORY_INDEX_BYTES
                        val captureBuf = if (captureInMemory) {
                            ByteArrayOutputStream(entry.size.toInt().coerceAtLeast(256))
                        } else null

                        zip.getInputStream(entry).use { input ->
                            FileOutputStream(outFile).use { out ->
                                var total = 0L
                                while (true) {
                                    val n = input.read(buffer)
                                    if (n < 0) break
                                    if (n > 0) {
                                        out.write(buffer, 0, n)
                                        if (captureBuf != null && total + n <= MAX_IN_MEMORY_INDEX_BYTES) {
                                            captureBuf.write(buffer, 0, n)
                                        }
                                        total += n
                                    }
                                }
                            }
                        }
                        if (captureBuf != null && captureBuf.size().toLong() == outFile.length()) {
                            indexBytes = captureBuf.toByteArray()
                        }
                    }
                    isNativeLibrary || shouldExtractEntry(name) -> {
                        val outFile = HapBundleLoader.resolveSafeEntryFile(stagingDir, name)
                        outFile.parentFile?.mkdirs()
                        zip.getInputStream(entry).use { input ->
                            FileOutputStream(outFile).use { out ->
                                HapBundleLoader.copyWithBuffer(input, out, buffer)
                            }
                        }
                        if (isNativeLibrary) {
                            extractedSoFiles.add(outFile)
                        }
                    }
                    else -> {
                        // Still validate entry names to reject malicious archives early
                        HapBundleLoader.validateArchiveEntryName(name)
                    }
                }
            }

            // Patch extracted .so files: replace DT_NEEDED "libc.so" with
            // "libb.so" in-place so the musl ABI bridge resolves first.
            val patcher = soPatcher
            if (patcher != null && extractedSoFiles.isNotEmpty()) {
                for (soFile in extractedSoFiles) {
                    try {
                        if (!patcher(soFile.absolutePath)) {
                            safeLogW("ELF patch skipped or failed: ${soFile.name}")
                        }
                    } catch (e: UnsatisfiedLinkError) {
                        safeLogW("ELF patch JNI not available, skipping: ${soFile.name}", e)
                    }
                }
            }

            val hasNativeLibs = extractedSoFiles.isNotEmpty()

            // Write pkgContextInfo.json (required by StageAssetProvider.GetPkgJsonBuffer)
            writePkgContextInfo(
                stagingDir,
                fullModuleName,
                hasNativeLibs,
                pkgContextJson
            )

            // Pre-populate validated metadata cache using already-read resources.index bytes
            // so MainActivity doesn't need to re-parse resources.index on first launch.
            val cachedMeta = HapBundleLoader.writeMetadataCache(
                moduleDir = stagingDir,
                config = bundle.moduleConfig,
                preloadedIndexBytes = indexBytes
            )

            // Expose resources/resfile under resources/rawfile so image src
            // paths that ArkUI-X resolves against rawfile also find assets
            // shipped in the HarmonyOS-era resfile layout.
            HapExtractor.linkResfileIntoRawfile(stagingDir)
            HapExtractor.normalizeRouterMap(stagingDir)

            // Atomically swap staging directory into target directory with rollback protection
            HapExtractor.atomicSwapDirectory(stagingDir, targetDir)

            // Clean the Preload copy under files/sys/ so the runtime re-copies fresh
            // resources on next launch instead of using stale resources.index.
            val sysTargetDir = File(sysDir, fullModuleName)
            if (sysTargetDir.exists()) {
                sysTargetDir.deleteRecursively()
            }

            // Re-key in-memory cache from stagingDir -> targetDir (no duplicate disk write)
            HapBundleLoader.moveMemoryCache(stagingDir, targetDir, cachedMeta)

            val mainAbility = bundle.moduleConfig.resolveMainAbilityName()
            return InstalledHap(
                bundleName = bundleName,
                moduleName = moduleName,
                contentDir = targetDir,
                moduleConfig = bundle.moduleConfig,
                mainAbility = mainAbility
            )
        } catch (e: Throwable) {
            stagingDir.deleteRecursively()
            HapBundleLoader.invalidateModuleCache(stagingDir)
            if (e is HapParseException) throw e
            throw HapParseException("Failed to install HAP '${bundle.hapFile}': ${e.message}", e)
        }
    }

    private fun shouldExtractEntry(name: String): Boolean {
        return (name.startsWith("ets/") && name.endsWith(".abc")) ||
            name.startsWith("resources/") ||
            name.startsWith("assets/js/")
    }

    private fun writePkgContextInfo(
        targetDir: File,
        fullModuleName: String,
        hasNativeLibs: Boolean,
        originalJson: String?
    ) {
        // OHOS-format pkgContextInfo.json expected by js_runtime.cpp::ParsePkgContextInfoJson.
        // If the HAP ships its own pkgContextInfo.json, use it as the base and fill in
        // moduleName/bundleName for any entries that have them empty (npm dependencies).
        val lastDot = fullModuleName.lastIndexOf('.')
        val shortName = if (lastDot >= 0) fullModuleName.substring(lastDot + 1) else fullModuleName
        val bundleName = if (lastDot >= 0) fullModuleName.substring(0, lastDot) else ""

        val json = if (originalJson != null) {
            try {
                val orig = JSONObject(HapBundleLoader.stripJson5CommentsAndTrailingCommas(originalJson))
                for (key in orig.keys()) {
                    val item = orig.optJSONObject(key) ?: continue
                    if (item.optString("moduleName", "").isEmpty()) {
                        item.put("moduleName", fullModuleName)
                    }
                    if (item.optString("bundleName", "").isEmpty()) {
                        item.put("bundleName", bundleName)
                    }
                }
                orig
            } catch (e: Exception) {
                safeLogW("Failed to parse HAP pkgContextInfo.json, generating fallback", e)
                null
            }
        } else null

        val finalJson = json ?: JSONObject().apply {
            put(shortName, JSONObject().apply {
                put("packageName", shortName)
                put("bundleName", bundleName)
                put("moduleName", fullModuleName)
                put("version", "")
                put("entryPath", "src/main/")
                put("isSO", hasNativeLibs)
                put("dependencyAlias", "")
            })
        }

        File(targetDir, "pkgContextInfo.json").writeText(finalJson.toString())
    }

    fun getInstalledHaps(): List<InstalledHap> {
        if (!baseDir.exists()) return emptyList()

        return baseDir.listFiles()
            ?.filter { it.isDirectory && !it.name.startsWith(".") }
            ?.mapNotNull { moduleDir ->
                // Directory name format: bundleName.moduleName
                val dirName = moduleDir.name
                val dotIndex = dirName.lastIndexOf('.')
                if (dotIndex <= 0 || dotIndex >= dirName.length - 1) return@mapNotNull null

                val bundleName = dirName.substring(0, dotIndex)
                val moduleName = dirName.substring(dotIndex + 1)

                val config = HapBundleLoader.loadOrParseModuleConfig(moduleDir)
                    ?: return@mapNotNull null

                val mainAbility = config.resolveMainAbilityName()

                InstalledHap(
                    bundleName = bundleName,
                    moduleName = moduleName,
                    contentDir = moduleDir,
                    moduleConfig = config,
                    mainAbility = mainAbility
                )
            } ?: emptyList()
    }

    fun uninstall(bundleName: String) {
        val safeBundle = HapBundleLoader.validateIdentifierSegment(bundleName, "bundleName")
        val prefix = "$safeBundle."
        // Remove all modules matching this bundleName from hap/ and sys/
        if (baseDir.exists()) {
            baseDir.listFiles()
                ?.filter { it.isDirectory && it.name.startsWith(prefix) }
                ?.forEach { dir ->
                    HapBundleLoader.invalidateModuleCache(dir)
                    dir.deleteRecursively()
                }
        }
        if (sysDir.exists()) {
            sysDir.listFiles()
                ?.filter { it.isDirectory && it.name.startsWith(prefix) }
                ?.forEach { it.deleteRecursively() }
        }
    }

    private fun safeLogW(msg: String, tr: Throwable? = null) {
        try {
            LogWriter.w(TAG, msg, tr)
        } catch (_: RuntimeException) {
            // Host JVM unit test without mocked android.util.Log
        }
    }

    companion object {
        private const val TAG = "HOA.HapInstaller"
        private const val MAX_IN_MEMORY_INDEX_BYTES = 8L * 1024L * 1024L
    }
}
