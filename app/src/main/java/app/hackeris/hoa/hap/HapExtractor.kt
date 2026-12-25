package app.hackeris.hoa.hap

import android.content.Context
import android.util.Log
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream

object HapExtractor {

    private const val TAG = "HOA.HapExtractor"

    fun extractHapToFilesDir(
        context: Context,
        hapAssetPath: String,
        bundleName: String,
        moduleName: String
    ): Boolean {
        val safeBundle = try {
            HapBundleLoader.validateIdentifierSegment(bundleName, "bundleName")
        } catch (e: HapParseException) {
            safeLogE("Invalid bundleName: ${e.message}", e)
            return false
        }
        val safeModule = try {
            HapBundleLoader.validateIdentifierSegment(moduleName, "moduleName")
        } catch (e: HapParseException) {
            safeLogE("Invalid moduleName: ${e.message}", e)
            return false
        }

        val filesDir = context.filesDir
        val fullName = "$safeBundle.$safeModule"
        val targetDir = File(filesDir, "hap/$fullName")
        val tempHap = File(context.cacheDir, "temp_${safeModule}_${System.nanoTime()}.hap")

        try {
            val buffer = ByteArray(HapBundleLoader.IO_BUFFER_SIZE)
            context.assets.open(hapAssetPath).use { hapInputStream ->
                FileOutputStream(tempHap).use { out ->
                    HapBundleLoader.copyWithBuffer(hapInputStream, out, buffer)
                }
            }

            val (extracted, hasNativeLibs) = extractHapArchive(tempHap, targetDir, fullName)
            if (extracted) {
                safeLogI("HAP extracted to $targetDir (hasNativeLibs=$hasNativeLibs)")
            }
            return extracted
        } catch (e: Exception) {
            safeLogE("Failed to extract HAP: ${e.message}", e)
            return false
        } finally {
            tempHap.delete()
        }
    }

    /**
     * Atomically extracts a HAP archive into [targetDir] using a reusable 64KB buffer
     * and strict Zip Slip canonical path enforcement. On failure, any pre-existing
     * [targetDir] contents are preserved intact.
     *
     * @return Pair(extractedAnyFile, hasNativeLibs)
     */
    internal fun extractHapArchive(
        hapFile: File,
        targetDir: File,
        fullNameForPkgContext: String? = null
    ): Pair<Boolean, Boolean> {
        val parentDir = targetDir.parentFile
            ?: throw HapParseException("Target directory has no parent: ${targetDir.absolutePath}")
        if (!parentDir.exists() && !parentDir.mkdirs()) {
            throw HapParseException("Cannot create parent directory: ${parentDir.absolutePath}")
        }

        val stagingDir = File(parentDir, ".staging_${targetDir.name}_${System.nanoTime()}")
        if (!stagingDir.mkdirs()) {
            throw HapParseException("Cannot create staging directory: ${stagingDir.absolutePath}")
        }

        var count = 0
        var hasNativeLibs = false
        val buffer = ByteArray(HapBundleLoader.IO_BUFFER_SIZE)

        try {
            HapBundleLoader.openZipFile(hapFile.absolutePath).use { zipFile ->
                val entries = zipFile.entries()
                while (entries.hasMoreElements()) {
                    val entry = entries.nextElement()
                    val name = entry.name
                    if (entry.isDirectory) {
                        HapBundleLoader.validateArchiveEntryName(name.trimEnd('/'))
                        continue
                    }

                    val outFile = HapBundleLoader.resolveSafeEntryFile(stagingDir, name)
                    if (!hasNativeLibs && HapBundleLoader.isNativeLibraryEntry(name)) {
                        hasNativeLibs = true
                    }

                    outFile.parentFile?.mkdirs()
                    zipFile.getInputStream(entry).use { input ->
                        FileOutputStream(outFile).use { output ->
                            HapBundleLoader.copyWithBuffer(input, output, buffer)
                        }
                    }
                    count++
                }
            }

            if (count == 0) {
                stagingDir.deleteRecursively()
                return Pair(false, false)
            }

            if (fullNameForPkgContext != null) {
                generatePkgContextInfo(stagingDir, fullNameForPkgContext, hasNativeLibs)
            }

            linkResfileIntoRawfile(stagingDir)
            normalizeRouterMap(stagingDir)

            atomicSwapDirectory(stagingDir, targetDir)
            HapBundleLoader.invalidateModuleCache(targetDir)
            safeLogI("Extracted $count files from HAP to $targetDir, hasNativeLibs=$hasNativeLibs")
            return Pair(true, hasNativeLibs)
        } catch (e: Throwable) {
            stagingDir.deleteRecursively()
            if (e is HapParseException) throw e
            throw HapParseException("Failed to extract HAP '${hapFile.name}': ${e.message}", e)
        }
    }

    /**
     * Some HAPs ship their drawable assets under `resources/resfile/<dir>` (a
     * HarmonyOS-era layout) while ArkUI-X's image loader resolves src paths
     * against `resources/rawfile/<dir>`.  Expose every resfile subdirectory
     * under rawfile through a relative symlink so both lookups find the same
     * files, without copying or modifying the HAP itself.
     */
    internal fun linkResfileIntoRawfile(moduleDir: File) {
        val rawfileDir = File(moduleDir, "resources/rawfile")
        val resfileDir = File(moduleDir, "resources/resfile")
        if (!resfileDir.isDirectory) return
        rawfileDir.mkdirs()
        val children = resfileDir.listFiles() ?: return
        for (child in children) {
            if (!child.isDirectory) continue
            val link = File(rawfileDir, child.name)
            if (link.exists() || java.nio.file.Files.isSymbolicLink(link.toPath())) continue
            try {
                java.nio.file.Files.createSymbolicLink(
                    link.toPath(), java.nio.file.Paths.get("../resfile/${child.name}")
                )
            } catch (e: Exception) {
                safeLogE("linkResfileIntoRawfile failed for ${child.name}: ${e.message}", e)
            }
        }
    }

    /**
     * Router route tables may list entries that carry `data` instead of
     * `customData`. The router runtime parses `customData` as a JSON string and
     * immediately reads `.name` off the result, so an entry without it aborts
     * route-table initialization. Fill in a serialized object for such entries
     * (on the installed copy only -- the HAP archive is never modified).
     */
    internal fun normalizeRouterMap(moduleDir: File) {
        /* Both copies are consumed: the router runtime reads the rawfile one
         * directly, and the bundle manager exposes the profile one through
         * hapModulesInfo[i].routerMap (which router frameworks then read). */
        val candidates = listOf(
            File(moduleDir, "resources/rawfile/hm_router_map.json"),
            File(moduleDir, "resources/base/profile/hm_router_map.json")
        ).filter { it.isFile }
        for (file in candidates) {
            try {
                val root = JSONObject(file.readText())
                val array = root.optJSONArray("routerMap") ?: continue
                var patched = 0
                for (i in 0 until array.length()) {
                    val item = array.optJSONObject(i) ?: continue
                    if (item.has("customData") && !item.isNull("customData")) continue
                    val custom = item.optJSONObject("data")?.let { JSONObject(it.toString()) } ?: JSONObject()
                    if (custom.optString("name", "").isEmpty()) {
                        custom.put("name", item.optString("name", ""))
                    }
                    if (custom.optString("pageUrl", "").isEmpty()) {
                        custom.put("pageUrl", item.optString("name", ""))
                    }
                    item.put("customData", custom)
                    patched++
                }
                if (patched > 0) {
                    /* org.json escapes '/' as '\/' by default; router loaders
                     * treat the escaped form as a different pageUrl, so emit
                     * plain slashes (still valid JSON). */
                    file.writeText(root.toString().replace("\\/", "/"))
                    safeLogI("normalizeRouterMap: filled customData for $patched entries in ${file.name}")
                }
            } catch (e: Exception) {
                safeLogE("normalizeRouterMap failed for ${file.name}: ${e.message}", e)
            }
        }
    }

    internal fun atomicSwapDirectory(stagingDir: File, targetDir: File) {
        val parentDir = targetDir.parentFile
            ?: throw HapParseException("Target directory has no parent: ${targetDir.absolutePath}")
        val backupDir = if (targetDir.exists()) {
            File(parentDir, ".backup_${targetDir.name}_${System.nanoTime()}")
        } else {
            null
        }

        if (backupDir != null && !targetDir.renameTo(backupDir)) {
            throw HapParseException("Failed to move existing directory for atomic swap: ${targetDir.absolutePath}")
        }

        if (!stagingDir.renameTo(targetDir)) {
            // Roll back backup if swap failed
            if (backupDir != null && backupDir.exists()) {
                backupDir.renameTo(targetDir)
            }
            throw HapParseException("Failed to swap staging directory into ${targetDir.absolutePath}")
        }

        backupDir?.deleteRecursively()
    }

    private fun generatePkgContextInfo(targetDir: File, fullName: String, hasNativeLibs: Boolean) {
        val pkgFile = File(targetDir, "pkgContextInfo.json")
        if (pkgFile.exists()) return
        // OHOS-format pkgContextInfo.json expected by js_runtime.cpp::ParsePkgContextInfoJson.
        val lastDot = fullName.lastIndexOf('.')
        val shortName = if (lastDot >= 0) fullName.substring(lastDot + 1) else fullName
        val bundleName = if (lastDot >= 0) fullName.substring(0, lastDot) else ""
        val root = JSONObject().apply {
            put(shortName, JSONObject().apply {
                put("packageName", shortName)
                put("bundleName", bundleName)
                put("moduleName", fullName)
                put("version", "")
                put("entryPath", "src/main/")
                put("isSO", hasNativeLibs)
                put("dependencyAlias", "")
            })
        }
        pkgFile.writeText(root.toString())
    }

    private fun safeLogI(msg: String) {
        try {
            Log.i(TAG, msg)
        } catch (_: RuntimeException) {
            // Host JVM unit test without mocked android.util.Log
        }
    }

    private fun safeLogE(msg: String, tr: Throwable? = null) {
        try {
            if (tr != null) Log.e(TAG, msg, tr) else Log.e(TAG, msg)
        } catch (_: RuntimeException) {
            // Host JVM unit test without mocked android.util.Log
        }
    }
}
