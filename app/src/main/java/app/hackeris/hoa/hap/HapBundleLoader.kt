package app.hackeris.hoa.hap

import org.json.JSONArray
import org.json.JSONObject
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.io.InputStream
import java.io.OutputStream
import java.util.LinkedHashMap
import java.util.Locale
import java.util.UUID
import java.util.zip.ZipEntry
import java.util.zip.ZipException
import java.util.zip.ZipFile
import java.util.zip.ZipInputStream

class HapBundleLoader {

    // Lightweight O(1) central-directory parse — reads only the manifest
    // (module.json / module.json5 / config.json) and optional pack.info / pages profile,
    // skipping bytecode, resources, and native libs. Suitable for preview dialogs.
    fun previewConfig(hapPath: String): ModuleConfig {
        openZipFile(hapPath).use { zip ->
            val packInfo = extractPackInfo(zip)
            return parseModuleConfig(zip, packInfo)
        }
    }

    // Returns true if the file is a HarmonyOS .app package (a zip with pack.info
    // or nested .hap/.hsp modules and no top-level module manifest).
    fun isAppPackage(filePath: String): Boolean {
        return try {
            openZipFile(filePath).use { zip ->
                val hasManifest = findManifestEntry(zip) != null
                if (hasManifest) return false
                if (zip.getEntry("pack.info") != null) return true
                val entries = zip.entries()
                while (entries.hasMoreElements()) {
                    val entry = entries.nextElement()
                    if (!entry.isDirectory && isModuleArchiveName(entry.name)) {
                        return true
                    }
                }
                false
            }
        } catch (_: Exception) {
            false
        }
    }

    /**
     * Inspects a HarmonyOS .app bundle in O(1) for pack.info + central directory
     * entries (.hap / .hsp). Set [inspectNestedModules] = true to also parse each
     * nested module's manifest without extracting full payloads to disk.
     */
    fun inspectAppPackage(
        appPath: String,
        inspectNestedModules: Boolean = false
    ): AppPackageInfo {
        openZipFile(appPath).use { zip ->
            val packInfo = extractPackInfo(zip)
            val rawEntries = mutableListOf<AppPackageEntry>()
            val zipEntries = zip.entries()
            while (zipEntries.hasMoreElements()) {
                val entry = zipEntries.nextElement()
                if (entry.isDirectory || !isModuleArchiveName(entry.name)) continue
                validateArchiveEntryName(entry.name)
                val isHsp = entry.name.endsWith(".hsp", ignoreCase = true)
                val moduleConfig = if (inspectNestedModules) {
                    parseNestedModuleManifest(zip, entry, packInfo)
                } else {
                    null
                }
                rawEntries.add(
                    AppPackageEntry(
                        entryName = entry.name,
                        isHsp = isHsp,
                        moduleConfig = moduleConfig,
                        compressedSize = entry.compressedSize,
                        uncompressedSize = entry.size
                    )
                )
            }

            if (packInfo == null && rawEntries.isEmpty()) {
                throw HapParseException("Not a valid .app package (no pack.info or .hap/.hsp entries): $appPath")
            }

            val sorted = sortAppEntries(rawEntries, packInfo)
            return AppPackageInfo(
                appFile = appPath,
                packInfo = packInfo,
                entries = sorted
            )
        }
    }

    // Extracts the single .hap from a .app package. Throws if the .app
    // contains zero or more than one .hap entries.
    fun unwrapSingleHap(appPath: String): String {
        val hapTmp = File.createTempFile("hoa_app_hap_", ".hap")
        try {
            openZipFile(appPath).use { zip ->
                val hapEntries = zip.entries().asSequence()
                    .filter { !it.isDirectory && it.name.endsWith(".hap", ignoreCase = true) }
                    .toList()

                when (hapEntries.size) {
                    0 -> throw HapParseException("No HAP found in .app package")
                    1 -> {
                        val entry = hapEntries[0]
                        validateArchiveEntryName(entry.name)
                        val buffer = ByteArray(IO_BUFFER_SIZE)
                        zip.getInputStream(entry).use { input ->
                            FileOutputStream(hapTmp).use { out ->
                                copyWithBuffer(input, out, buffer)
                            }
                        }
                        return hapTmp.absolutePath
                    }
                    else -> throw HapParseException(
                        ".app contains ${hapEntries.size} HAPs — multi-HAP packages require unwrapAppPackage()/installApp()"
                    )
                }
            }
        } catch (e: Throwable) {
            hapTmp.delete()
            if (e is HapParseException) throw e
            throw HapParseException("Failed to unwrap HAP from .app package: ${e.message}", e)
        }
    }

    /**
     * Extracts all .hap and .hsp modules from a .app package into [outputDir] with
     * strict Zip Slip protection and returns them in dependency install order
     * (shared HSPs first, then entry HAP, then feature HAPs).
     */
    fun unwrapAppPackage(appPath: String, outputDir: File): List<File> {
        if (!outputDir.exists() && !outputDir.mkdirs()) {
            throw HapParseException("Cannot create output directory: ${outputDir.absolutePath}")
        }
        val extractedFiles = mutableListOf<File>()
        try {
            openZipFile(appPath).use { zip ->
                val packInfo = extractPackInfo(zip)
                val moduleEntries = mutableListOf<Pair<AppPackageEntry, ZipEntry>>()
                val entries = zip.entries()
                while (entries.hasMoreElements()) {
                    val entry = entries.nextElement()
                    if (entry.isDirectory || !isModuleArchiveName(entry.name)) continue
                    validateArchiveEntryName(entry.name)
                    val isHsp = entry.name.endsWith(".hsp", ignoreCase = true)
                    moduleEntries.add(
                        AppPackageEntry(
                            entryName = entry.name,
                            isHsp = isHsp,
                            compressedSize = entry.compressedSize,
                            uncompressedSize = entry.size
                        ) to entry
                    )
                }

                if (moduleEntries.isEmpty()) {
                    throw HapParseException("No .hap or .hsp modules found in .app package")
                }

                val sortedOrder = sortAppEntries(moduleEntries.map { it.first }, packInfo)
                    .map { it.entryName }
                val entryMap = moduleEntries.associate { it.first.entryName to it.second }
                val buffer = ByteArray(IO_BUFFER_SIZE)

                for (entryName in sortedOrder) {
                    val entry = entryMap[entryName] ?: continue
                    val outFile = resolveSafeEntryFile(outputDir, entryName)
                    outFile.parentFile?.mkdirs()
                    zip.getInputStream(entry).use { input ->
                        FileOutputStream(outFile).use { out ->
                            copyWithBuffer(input, out, buffer)
                        }
                    }
                    extractedFiles.add(outFile)
                }
            }
            return extractedFiles
        } catch (e: Throwable) {
            extractedFiles.forEach { it.delete() }
            if (e is HapParseException) throw e
            throw HapParseException("Failed to unwrap .app package: ${e.message}", e)
        }
    }

    fun parse(hapPath: String): HapBundle {
        openZipFile(hapPath).use { zip ->
            return parseFromZip(zip, hapPath)
        }
    }

    internal fun parseFromZip(zip: ZipFile, hapPath: String): HapBundle {
        val packInfo = extractPackInfo(zip)
        val moduleConfig = parseModuleConfig(zip, packInfo)
        return HapBundle(
            hapFile = hapPath,
            moduleConfig = moduleConfig,
            packInfo = packInfo
        )
    }

    /**
     * Reads a single entry directly from a HAP/HSP ZIP via O(1) central directory lookup
     * without scanning or decompressing unrelated entries.
     */
    fun readEntryBytes(hapPath: String, entryName: String): ByteArray? {
        validateArchiveEntryName(entryName)
        openZipFile(hapPath).use { zip ->
            val entry = zip.getEntry(entryName) ?: return null
            return readZipEntryBytes(zip, entry)
        }
    }

    /**
     * Extracts the best app icon directly from a .hap/.hsp archive using O(1) central
     * directory lookups (manifest -> resources.index -> icon entry), without unpacking
     * the archive to disk. Returns Pair(entryPath, bytes) or null if unavailable.
     */
    fun extractIconFromArchive(
        hapPath: String,
        query: ResourceQueryConfig = defaultQueryConfig()
    ): Pair<String, ByteArray>? {
        openZipFile(hapPath).use { zip ->
            val packInfo = extractPackInfo(zip)
            val config = parseModuleConfig(zip, packInfo)
            val indexBytes = zip.getEntry("resources.index")?.let { readZipEntryBytes(zip, it) }
            val table = indexBytes?.let { parseResourceIndex(it) }

            val candidates = collectIconCandidates(config)
            for (candidate in candidates) {
                val resolvedPath = resolveCandidatePathFromTable(candidate, table, query) ?: continue
                val normalized = stripModulePrefix(resolvedPath)
                if (!isSafeRelativePath(normalized)) continue
                val entry = zip.getEntry(normalized) ?: continue
                val bytes = readZipEntryBytes(zip, entry)
                if (bytes.isNotEmpty()) {
                    return Pair(normalized, bytes)
                }
            }
            return null
        }
    }

    private fun parseModuleConfig(zip: ZipFile, packInfo: PackInfo? = null): ModuleConfig {
        val (entry, isFaConfig) = findManifestEntry(zip)
            ?: throw HapParseException("module.json / config.json not found in HAP")

        val rawJson = try {
            readZipEntryText(zip, entry)
        } catch (e: Exception) {
            throw HapParseException("Failed to read ${entry.name}: ${e.message}", e)
        }

        val parsed = parseModuleJson(rawJson, zip, forceFaModel = isFaConfig)
        return applyPackInfoFallback(parsed, packInfo)
    }

    internal fun parseModuleJson(
        rawJson: String,
        zip: ZipFile? = null,
        forceFaModel: Boolean = false
    ): ModuleConfig {
        val root = try {
            JSONObject(stripJson5CommentsAndTrailingCommas(rawJson))
        } catch (e: Exception) {
            throw HapParseException("Malformed module manifest JSON: ${e.message}", e)
        }

        val appObj = root.optJSONObject("app")
        val moduleObj = root.optJSONObject("module")
            ?: throw HapParseException("Manifest missing required 'module' object")

        val isFa = forceFaModel ||
            moduleObj.has("distro") ||
            moduleObj.has("mainAbility") ||
            (appObj?.opt("version") is JSONObject) ||
            (appObj?.opt("apiVersion") is JSONObject)

        return if (isFa) {
            parseFaConfigJson(rawJson, appObj, moduleObj)
        } else {
            parseStageModuleJson(rawJson, appObj, moduleObj, zip)
        }
    }

    private fun parseStageModuleJson(
        rawJson: String,
        appObj: JSONObject?,
        moduleObj: JSONObject,
        zip: ZipFile?
    ): ModuleConfig {
        val bundleName = appObj?.optString("bundleName", "") ?: ""
        val label = appObj?.optString("label", "") ?: ""
        val labelId = appObj?.optInt("labelId", 0) ?: 0
        val icon = appObj?.optString("icon", "") ?: ""
        val appIconId = appObj?.optInt("iconId", 0) ?: 0
        val vendor = appObj?.optString("vendor", "") ?: ""
        val versionCode = appObj?.optInt("versionCode", 1) ?: 1
        val versionName = appObj?.optString("versionName", "1.0.0") ?: "1.0.0"
        val apiReleaseType = appObj?.optString("apiReleaseType", "") ?: ""
        val apiVersion = when (val v = appObj?.opt("apiVersion")) {
            is Number -> v.toInt()
            else -> 0
        }
        val compileSdkVersion = appObj?.optString("compileSdkVersion", "") ?: ""
        val targetApiVersion = appObj?.optInt("targetAPIVersion", 0)
            ?.takeIf { it != 0 }
            ?: appObj?.optInt("targetApiVersion", 0)
            ?: 0
        val minApiVersion = appObj?.optInt("minAPIVersion", 0)
            ?.takeIf { it != 0 }
            ?: appObj?.optInt("minApiVersion", 0)
            ?: 0
        val bundleType = appObj?.optString("bundleType", "app")?.ifBlank { "app" } ?: "app"

        val name = moduleObj.optString("name", "").ifBlank {
            throw HapParseException("module.json missing required 'module.name'")
        }
        val type = moduleObj.optString("type", "").ifBlank {
            throw HapParseException("module.json missing required 'module.type'")
        }
        val mainElement = moduleObj.optString("mainElement", "")
        val virtualMachine = moduleObj.optString("virtualMachine", "")
        val packageName = moduleObj.optString("packageName", "")
        val deliveryWithInstall = moduleObj.optBoolean("deliveryWithInstall", true)
        val installationFree = moduleObj.optBoolean("installationFree", false)
        val deviceTypes = readStringArray(moduleObj, "deviceTypes")

        val pages = resolvePages(moduleObj, zip)

        val abilities = moduleObj.optJSONArray("abilities")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                arr.optJSONObject(i)?.let { parseAbility(it) }
            }
        } ?: emptyList()

        val extensionAbilities = moduleObj.optJSONArray("extensionAbilities")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                arr.optJSONObject(i)?.let { parseExtensionAbility(it) }
            }
        } ?: emptyList()

        val requestPermissions = moduleObj.optJSONArray("requestPermissions")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                arr.optJSONObject(i)?.optString("name", "")?.takeIf { it.isNotBlank() }
            }
        } ?: emptyList()

        val dependencies = parseDependencies(moduleObj.optJSONArray("dependencies"))

        return ModuleConfig(
            bundleName = bundleName,
            label = label,
            vendor = vendor,
            versionCode = versionCode,
            versionName = versionName,
            apiVersion = apiVersion,
            compileSdkVersion = compileSdkVersion,
            targetApiVersion = targetApiVersion,
            minApiVersion = minApiVersion,
            virtualMachine = virtualMachine,
            name = name,
            type = type,
            mainElement = mainElement,
            deviceTypes = deviceTypes,
            pages = pages,
            abilities = abilities,
            requestPermissions = requestPermissions,
            rawJson = rawJson,
            iconId = appIconId,
            labelId = labelId,
            icon = icon,
            bundleType = bundleType,
            apiReleaseType = apiReleaseType,
            packageName = packageName,
            deliveryWithInstall = deliveryWithInstall,
            installationFree = installationFree,
            extensionAbilities = extensionAbilities,
            dependencies = dependencies,
            modelType = "stage"
        )
    }

    private fun parseFaConfigJson(
        rawJson: String,
        appObj: JSONObject?,
        moduleObj: JSONObject
    ): ModuleConfig {
        val versionObj = appObj?.optJSONObject("version")
        val apiVersionObj = appObj?.optJSONObject("apiVersion")
        val distroObj = moduleObj.optJSONObject("distro")

        val bundleName = appObj?.optString("bundleName", "") ?: ""
        val vendor = appObj?.optString("vendor", "") ?: ""
        val versionCode = versionObj?.optInt("code", 1)
            ?: appObj?.optInt("versionCode", 1) ?: 1
        val versionName = versionObj?.optString("name", "1.0.0")
            ?: appObj?.optString("versionName", "1.0.0") ?: "1.0.0"
        val minApiVersion = apiVersionObj?.optInt("compatible", 0)
            ?: appObj?.optInt("minAPIVersion", 0) ?: 0
        val targetApiVersion = apiVersionObj?.optInt("target", 0)
            ?: appObj?.optInt("targetAPIVersion", 0) ?: 0
        val apiReleaseType = apiVersionObj?.optString("releaseType", "")
            ?: appObj?.optString("apiReleaseType", "") ?: ""
        val apiVersion = targetApiVersion.takeIf { it > 0 } ?: minApiVersion
        val compileSdkVersion = appObj?.optString("compileSdkVersion", "") ?: ""
        val bundleType = appObj?.optString("bundleType", "app")?.ifBlank { "app" } ?: "app"

        val moduleName = distroObj?.optString("moduleName", "")?.ifBlank { null }
            ?: moduleObj.optString("name", "").trimStart('.').ifBlank {
                throw HapParseException("config.json missing module name")
            }
        val moduleType = distroObj?.optString("moduleType", "")?.ifBlank { null }
            ?: moduleObj.optString("type", "entry").ifBlank { "entry" }
        val deliveryWithInstall = distroObj?.optBoolean("deliveryWithInstall", true)
            ?: moduleObj.optBoolean("deliveryWithInstall", true)
        val installationFree = distroObj?.optBoolean("installationFree", false)
            ?: moduleObj.optBoolean("installationFree", false)
        val packageName = moduleObj.optString("package", "")
        val mainElement = moduleObj.optString("mainAbility", "")
            .ifBlank { moduleObj.optString("mainElement", "") }
        val deviceTypes = readStringArray(moduleObj, "deviceType").ifEmpty {
            readStringArray(moduleObj, "deviceTypes")
        }

        val pages = mutableListOf<String>()
        moduleObj.optJSONArray("js")?.let { jsArr ->
            for (i in 0 until jsArr.length()) {
                val jsObj = jsArr.optJSONObject(i) ?: continue
                pages.addAll(readStringArray(jsObj, "pages"))
            }
        }
        if (pages.isEmpty()) {
            pages.addAll(readStringArray(moduleObj, "pages"))
        }

        val abilities = moduleObj.optJSONArray("abilities")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                arr.optJSONObject(i)?.let { parseAbility(it) }
            }
        } ?: emptyList()

        val mainOrFirstAbility = abilities.find { it.name == mainElement }
            ?: abilities.firstOrNull { it.isLauncher }
            ?: abilities.firstOrNull()

        val label = appObj?.optString("label", "")?.ifBlank { null }
            ?: mainOrFirstAbility?.label ?: ""
        val labelId = appObj?.optInt("labelId", 0)?.takeIf { it != 0 }
            ?: mainOrFirstAbility?.labelId ?: 0
        val icon = appObj?.optString("icon", "")?.ifBlank { null }
            ?: mainOrFirstAbility?.icon ?: ""
        val iconId = appObj?.optInt("iconId", 0)?.takeIf { it != 0 }
            ?: mainOrFirstAbility?.iconId ?: 0

        val requestPermissions = (moduleObj.optJSONArray("reqPermissions")
            ?: moduleObj.optJSONArray("requestPermissions"))?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                arr.optJSONObject(i)?.optString("name", "")?.takeIf { it.isNotBlank() }
            }
        } ?: emptyList()

        val dependencies = parseDependencies(moduleObj.optJSONArray("dependencies"))

        return ModuleConfig(
            bundleName = bundleName,
            label = label,
            vendor = vendor,
            versionCode = versionCode,
            versionName = versionName,
            apiVersion = apiVersion,
            compileSdkVersion = compileSdkVersion,
            targetApiVersion = targetApiVersion,
            minApiVersion = minApiVersion,
            virtualMachine = moduleObj.optString("virtualMachine", ""),
            name = moduleName,
            type = moduleType,
            mainElement = mainElement,
            deviceTypes = deviceTypes,
            pages = pages,
            abilities = abilities,
            requestPermissions = requestPermissions,
            rawJson = rawJson,
            iconId = iconId,
            labelId = labelId,
            icon = icon,
            bundleType = bundleType,
            apiReleaseType = apiReleaseType,
            packageName = packageName,
            deliveryWithInstall = deliveryWithInstall,
            installationFree = installationFree,
            extensionAbilities = emptyList(),
            dependencies = dependencies,
            modelType = "fa"
        )
    }

    private fun resolvePages(moduleObj: JSONObject, zip: ZipFile?): List<String> {
        val pagesField = moduleObj.opt("pages") ?: return emptyList()

        // Direct array: "pages": ["pages/Index", "pages/Second"]
        if (pagesField is JSONArray) {
            return (0 until pagesField.length()).mapNotNull { i ->
                pagesField.optString(i, "").takeIf { it.isNotBlank() }
            }
        }

        // Resource reference: "pages": "$profile:main_pages"
        val pagesRef = pagesField.toString()
        if (pagesRef.startsWith("\$profile:") && zip != null) {
            val profileName = pagesRef.removePrefix("\$profile:")
            if (!isSafeRelativePath(profileName)) return emptyList()

            var profileEntry = zip.getEntry("resources/base/profile/$profileName.json")
            if (profileEntry == null) {
                val indexEntry = zip.getEntry("resources.index")
                if (indexEntry != null) {
                    val table = parseResourceIndex(readZipEntryBytes(zip, indexEntry))
                    val resolved = table?.resolveByName(profileName, RES_TYPE_PROF, defaultQueryConfig())
                    if (resolved != null) {
                        val stripped = stripModulePrefix(resolved)
                        if (isSafeRelativePath(stripped)) {
                            profileEntry = zip.getEntry(stripped)
                        }
                    }
                }
            }
            if (profileEntry == null) return emptyList()

            return try {
                val profileJson = readZipEntryText(zip, profileEntry)
                val profileObj = JSONObject(stripJson5CommentsAndTrailingCommas(profileJson))
                readStringArray(profileObj, "src")
            } catch (_: Exception) {
                emptyList()
            }
        }

        return emptyList()
    }

    private fun parseAbility(obj: JSONObject): AbilityConfig {
        val skills = parseSkills(obj.optJSONArray("skills"))
        val exported = if (obj.has("exported")) {
            obj.optBoolean("exported", false)
        } else {
            obj.optBoolean("visible", false)
        }
        val visible = if (obj.has("visible")) {
            obj.optBoolean("visible", exported)
        } else {
            exported
        }

        return AbilityConfig(
            name = obj.optString("name", "").ifBlank {
                throw HapParseException("Ability entry missing required 'name'")
            },
            srcEntry = obj.optString("srcEntry", ""),
            type = obj.optString("type", "page"),
            launchType = obj.optString("launchType", "singleton"),
            exported = exported,
            label = obj.optString("label", ""),
            icon = obj.optString("icon", ""),
            skills = skills,
            iconId = obj.optInt("iconId", 0),
            labelId = obj.optInt("labelId", 0),
            description = obj.optString("description", ""),
            startWindowIcon = obj.optString("startWindowIcon", ""),
            startWindowIconId = obj.optInt("startWindowIconId", 0),
            visible = visible
        )
    }

    private fun parseExtensionAbility(obj: JSONObject): ExtensionAbilityConfig {
        return ExtensionAbilityConfig(
            name = obj.optString("name", ""),
            srcEntry = obj.optString("srcEntry", ""),
            type = obj.optString("type", ""),
            exported = obj.optBoolean("exported", false),
            label = obj.optString("label", ""),
            labelId = obj.optInt("labelId", 0),
            icon = obj.optString("icon", ""),
            iconId = obj.optInt("iconId", 0),
            skills = parseSkills(obj.optJSONArray("skills"))
        )
    }

    private fun parseSkills(arr: JSONArray?): List<SkillConfig> {
        if (arr == null) return emptyList()
        return (0 until arr.length()).mapNotNull { i ->
            val s = arr.optJSONObject(i) ?: return@mapNotNull null
            SkillConfig(
                entities = readStringArray(s, "entities"),
                actions = readStringArray(s, "actions")
            )
        }
    }

    private fun parseDependencies(arr: JSONArray?): List<ModuleDependency> {
        if (arr == null) return emptyList()
        val result = mutableListOf<ModuleDependency>()
        for (i in 0 until arr.length()) {
            when (val item = arr.opt(i)) {
                is JSONObject -> {
                    val modName = item.optString("moduleName", "")
                    if (modName.isNotBlank()) {
                        result.add(
                            ModuleDependency(
                                bundleName = item.optString("bundleName", ""),
                                moduleName = modName,
                                versionCode = item.optInt("versionCode", 0)
                            )
                        )
                    }
                }
                is String -> {
                    if (item.isNotBlank()) {
                        result.add(ModuleDependency(moduleName = item))
                    }
                }
            }
        }
        return result
    }

    private fun extractPackInfo(zip: ZipFile): PackInfo? {
        val entry = zip.getEntry("pack.info") ?: return null
        return try {
            val rawJson = readZipEntryText(zip, entry)
            parsePackInfoJson(rawJson)
        } catch (_: Exception) {
            null
        }
    }

    internal fun parsePackInfoJson(rawJson: String): PackInfo? {
        val root = JSONObject(stripJson5CommentsAndTrailingCommas(rawJson))
        val summary = root.optJSONObject("summary") ?: return null
        val app = summary.optJSONObject("app") ?: return null
        val versionObj = app.optJSONObject("version")

        val versionCode = versionObj?.optInt("code", 0)
            ?: app.optInt("versionCode", 0)
        val versionName = versionObj?.optString("name", "")
            ?: app.optString("versionName", "")
        val bundleType = app.optString("bundleType", "app").ifBlank { "app" }

        val modules = summary.optJSONArray("modules")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                val m = arr.optJSONObject(i) ?: return@mapNotNull null
                val distro = m.optJSONObject("distro")
                val name = distro?.optString("moduleName", "")?.ifBlank { null }
                    ?: m.optString("name", "")
                if (name.isBlank()) return@mapNotNull null
                val type = distro?.optString("moduleType", "")?.ifBlank { null }
                    ?: m.optString("type", "")
                val devices = readStringArray(m, "deviceType").ifEmpty {
                    readStringArray(m, "deviceTypes")
                }
                PackModuleInfo(
                    name = name,
                    type = type,
                    deviceTypes = devices,
                    packageName = m.optString("packageName", ""),
                    deliveryWithInstall = distro?.optBoolean("deliveryWithInstall", true)
                        ?: m.optBoolean("deliveryWithInstall", true),
                    installationFree = distro?.optBoolean("installationFree", false)
                        ?: m.optBoolean("installationFree", false)
                )
            }
        } ?: emptyList()

        val packages = root.optJSONArray("packages")?.let { arr ->
            (0 until arr.length()).mapNotNull { i ->
                val p = arr.optJSONObject(i) ?: return@mapNotNull null
                val name = p.optString("name", "")
                if (name.isBlank()) return@mapNotNull null
                PackPackageInfo(
                    name = name,
                    moduleType = p.optString("moduleType", ""),
                    deviceType = readStringArray(p, "deviceType"),
                    deliveryWithInstall = p.optBoolean("deliveryWithInstall", true)
                )
            }
        } ?: emptyList()

        return PackInfo(
            bundleName = app.optString("bundleName", ""),
            versionCode = versionCode,
            versionName = versionName,
            bundleType = bundleType,
            modules = modules,
            packages = packages
        )
    }

    private fun applyPackInfoFallback(config: ModuleConfig, packInfo: PackInfo?): ModuleConfig {
        if (packInfo == null) return config
        val bundleName = config.bundleName.ifBlank { packInfo.bundleName }
        val versionCode = if (config.versionCode == 1 && packInfo.versionCode > 1) {
            packInfo.versionCode
        } else {
            config.versionCode
        }
        val versionName = if (config.versionName == "1.0.0" && packInfo.versionName.isNotBlank()) {
            packInfo.versionName
        } else {
            config.versionName
        }
        val bundleType = if (config.bundleType == "app" && packInfo.bundleType.isNotBlank()) {
            packInfo.bundleType
        } else {
            config.bundleType
        }
        if (bundleName == config.bundleName &&
            versionCode == config.versionCode &&
            versionName == config.versionName &&
            bundleType == config.bundleType
        ) {
            return config
        }
        return config.copy(
            bundleName = bundleName,
            versionCode = versionCode,
            versionName = versionName,
            bundleType = bundleType
        )
    }

    private fun parseNestedModuleManifest(
        outerZip: ZipFile,
        nestedEntry: ZipEntry,
        packInfo: PackInfo?
    ): ModuleConfig? {
        return try {
            var manifestText: String? = null
            var isFa = false
            var expectedProfilePath: String? = null
            val profileJsons = mutableMapOf<String, String>()
            val buffer = ByteArray(16384)

            outerZip.getInputStream(nestedEntry).use { rawIn ->
                ZipInputStream(rawIn).use { zis ->
                    var inner = zis.nextEntry
                    while (inner != null) {
                        val name = inner.name
                        if (!inner.isDirectory && isSafeRelativePath(name)) {
                            when (name) {
                                "module.json", "module.json5" -> {
                                    val text = readStreamToString(zis, buffer)
                                    manifestText = text
                                    isFa = false
                                    expectedProfilePath = extractExpectedProfilePath(text)
                                }
                                "config.json" -> {
                                    if (manifestText == null) {
                                        manifestText = readStreamToString(zis, buffer)
                                        isFa = true
                                        expectedProfilePath = null
                                    }
                                }
                                else -> {
                                    if (name.startsWith("resources/base/profile/") &&
                                        name.endsWith(".json")
                                    ) {
                                        profileJsons[name] = readStreamToString(zis, buffer)
                                    }
                                }
                            }
                        }
                        zis.closeEntry()
                        if (manifestText != null &&
                            (expectedProfilePath == null || profileJsons.containsKey(expectedProfilePath))
                        ) {
                            break
                        }
                        inner = zis.nextEntry
                    }
                }
            }

            val text = manifestText ?: return null
            var config = parseModuleJson(text, null, forceFaModel = isFa)
            if (config.pages.isEmpty() && !isFa && expectedProfilePath != null) {
                val pJson = profileJsons[expectedProfilePath]
                if (pJson != null) {
                    val src = readStringArray(
                        JSONObject(stripJson5CommentsAndTrailingCommas(pJson)),
                        "src"
                    )
                    if (src.isNotEmpty()) {
                        config = config.copy(pages = src)
                    }
                }
            }
            applyPackInfoFallback(config, packInfo)
        } catch (_: Exception) {
            null
        }
    }

    private fun extractExpectedProfilePath(manifestText: String): String? {
        if (!manifestText.contains("\$profile:")) return null
        return try {
            val root = JSONObject(stripJson5CommentsAndTrailingCommas(manifestText))
            val pagesRef = root.optJSONObject("module")?.optString("pages", "") ?: ""
            if (!pagesRef.startsWith("\$profile:")) return null
            val profileName = pagesRef.removePrefix("\$profile:")
            if (!isSafeRelativePath(profileName)) return null
            "resources/base/profile/$profileName.json"
        } catch (_: Exception) {
            null
        }
    }

    private fun sortAppEntries(
        entries: List<AppPackageEntry>,
        packInfo: PackInfo?
    ): List<AppPackageEntry> {
        val pkgTypeByName = packInfo?.packages?.associate { it.name to it.moduleType }.orEmpty()
        fun priority(entry: AppPackageEntry): Int {
            if (entry.isHsp) return 0
            val type = entry.moduleConfig?.type
                ?: pkgTypeByName[entry.entryName]
                ?: pkgTypeByName[File(entry.entryName).name]
                ?: ""
            return when (type.lowercase(Locale.ROOT)) {
                "shared" -> 0
                "entry" -> 1
                "feature" -> 2
                else -> 3
            }
        }
        return entries.sortedWith(compareBy<AppPackageEntry> { priority(it) }.thenBy { it.entryName })
    }

    private fun readStringArray(obj: JSONObject, key: String): List<String> {
        val arr = obj.optJSONArray(key) ?: return emptyList()
        val result = ArrayList<String>(arr.length())
        for (i in 0 until arr.length()) {
            val s = arr.optString(i, "")
            if (s.isNotEmpty()) result.add(s)
        }
        return result
    }

    companion object {
        internal const val IO_BUFFER_SIZE = 65536
        internal const val META_CACHE_FILE = ".hoa_meta_cache.json"
        private const val META_CACHE_SCHEMA_VERSION = 1
        private const val MAX_MEMORY_META_CACHE = 64
        private const val MAX_MEMORY_INDEX_CACHE = 16
        private val NATIVE_LIBRARY_NAME = Regex("""[^/]*\.so(?:\.[0-9]+)*""")

        internal fun isNativeLibraryName(name: String): Boolean = NATIVE_LIBRARY_NAME.matches(name)

        internal fun isNativeLibraryEntry(name: String): Boolean =
            name.startsWith("libs/") && isNativeLibraryName(name.substringAfterLast('/'))

        // OpenHarmony ResType constants
        const val RES_TYPE_ANY = -1
        const val RES_TYPE_INTEGER = 8
        const val RES_TYPE_STRING = 9
        const val RES_TYPE_STRARRAY = 10
        const val RES_TYPE_INTARRAY = 11
        const val RES_TYPE_BOOLEAN = 12
        const val RES_TYPE_COLOR = 14
        const val RES_TYPE_THEME = 16
        const val RES_TYPE_PLURAL = 17
        const val RES_TYPE_FLOAT = 18
        const val RES_TYPE_MEDIA = 19
        const val RES_TYPE_PROF = 20
        const val RES_TYPE_SVG = 21
        const val RES_TYPE_PATTERN = 22

        // OpenHarmony KeyType constants
        const val KEY_TYPE_LANGUAGES = 0
        const val KEY_TYPE_REGION = 1
        const val KEY_TYPE_RESOLUTION = 2
        const val KEY_TYPE_ORIENTATION = 3
        const val KEY_TYPE_DEVICETYPE = 4
        const val KEY_TYPE_SCRIPT = 5
        const val KEY_TYPE_COLORMODE = 6

        private data class IndexCacheKey(
            val canonicalPath: String,
            val size: Long,
            val lastModified: Long
        )

        internal data class DirectoryStamp(
            val manifestName: String,
            val manifestSize: Long,
            val manifestMtime: Long,
            val indexSize: Long,
            val indexMtime: Long,
            val localeKey: String
        )

        internal data class CachedModuleMetadata(
            val stamp: DirectoryStamp,
            val resolvedLabel: String?,
            val resolvedIcon: ResolvedIconInfo?,
            val moduleConfig: ModuleConfig? = null
        )

        private val indexCacheLock = Any()
        private val indexTableCache = object : LinkedHashMap<IndexCacheKey, ResourceIndexTable>(
            MAX_MEMORY_INDEX_CACHE + 1, 0.75f, true
        ) {
            override fun removeEldestEntry(
                eldest: MutableMap.MutableEntry<IndexCacheKey, ResourceIndexTable>?
            ): Boolean = size > MAX_MEMORY_INDEX_CACHE
        }

        private val metaCacheLock = Any()
        private val memoryMetaCache = object : LinkedHashMap<String, CachedModuleMetadata>(
            MAX_MEMORY_META_CACHE + 1, 0.75f, true
        ) {
            override fun removeEldestEntry(
                eldest: MutableMap.MutableEntry<String, CachedModuleMetadata>?
            ): Boolean = size > MAX_MEMORY_META_CACHE
        }

        fun defaultQueryConfig(): ResourceQueryConfig = ResourceQueryConfig()

        fun clearMetadataCache() {
            synchronized(metaCacheLock) { memoryMetaCache.clear() }
            synchronized(indexCacheLock) { indexTableCache.clear() }
        }

        internal fun invalidateModuleCache(moduleDir: File) {
            val key = safeCanonicalPath(moduleDir)
            synchronized(metaCacheLock) {
                memoryMetaCache.remove(key)
            }
            val indexPath = safeCanonicalPath(File(moduleDir, "resources.index"))
            synchronized(indexCacheLock) {
                val it = indexTableCache.keys.iterator()
                while (it.hasNext()) {
                    if (it.next().canonicalPath == indexPath) it.remove()
                }
            }
        }

        internal fun moveMemoryCache(fromDir: File, toDir: File, cached: CachedModuleMetadata?) {
            val fromKey = safeCanonicalPath(fromDir)
            val toKey = safeCanonicalPath(toDir)
            synchronized(metaCacheLock) {
                memoryMetaCache.remove(fromKey)
                if (cached != null) {
                    memoryMetaCache[toKey] = cached
                } else {
                    memoryMetaCache.remove(toKey)
                }
            }
            val oldIndexPath = safeCanonicalPath(File(toDir, "resources.index"))
            val stagingIndexPath = safeCanonicalPath(File(fromDir, "resources.index"))
            synchronized(indexCacheLock) {
                val it = indexTableCache.keys.iterator()
                while (it.hasNext()) {
                    val p = it.next().canonicalPath
                    if (p == oldIndexPath || p == stagingIndexPath) it.remove()
                }
            }
        }

        // ---- Archive & Zip Slip Utilities ----

        internal fun openZipFile(path: String): ZipFile {
            val file = File(path)
            if (!file.exists()) {
                throw HapParseException("Archive file does not exist: $path")
            }
            if (!file.isFile) {
                throw HapParseException("Archive path is not a file: $path")
            }
            if (file.length() == 0L) {
                throw HapParseException("Archive file is empty: $path")
            }
            return try {
                ZipFile(file)
            } catch (e: ZipException) {
                throw HapParseException("Malformed or truncated ZIP archive '$path': ${e.message}", e)
            } catch (e: IOException) {
                throw HapParseException("Cannot open archive '$path': ${e.message}", e)
            }
        }

        internal fun findManifestEntry(zip: ZipFile): Pair<ZipEntry, Boolean>? {
            zip.getEntry("module.json")?.let { return it to false }
            zip.getEntry("module.json5")?.let { return it to false }
            zip.getEntry("config.json")?.let { return it to true }
            return null
        }

        internal fun findManifestFile(moduleDir: File): Pair<File, Boolean>? {
            val mJson = File(moduleDir, "module.json")
            if (mJson.isFile) return mJson to false
            val mJson5 = File(moduleDir, "module.json5")
            if (mJson5.isFile) return mJson5 to false
            val cfgJson = File(moduleDir, "config.json")
            if (cfgJson.isFile) return cfgJson to true
            return null
        }

        internal fun isModuleArchiveName(name: String): Boolean {
            return name.endsWith(".hap", ignoreCase = true) ||
                name.endsWith(".hsp", ignoreCase = true)
        }

        internal fun validateArchiveEntryName(entryName: String) {
            if (!isSafeRelativePath(entryName)) {
                throw HapParseException("Zip Slip detected: unsafe archive entry '$entryName'")
            }
        }

        internal fun isSafeRelativePath(path: String): Boolean {
            if (path.isBlank()) return false
            if (path.indexOf('\u0000') >= 0) return false
            if (path.startsWith("/") || path.startsWith("\\")) return false
            if (path.length >= 2 && path[1] == ':') return false
            val normalized = path.replace('\\', '/')
            val segments = normalized.split('/')
            for (seg in segments) {
                if (seg == "..") return false
            }
            return true
        }

        /**
         * Strictly resolves [entryName] inside [targetDir], enforcing canonical path
         * containment to prevent Zip Slip path traversal.
         */
        fun resolveSafeEntryFile(targetDir: File, entryName: String): File {
            validateArchiveEntryName(entryName)
            val normalized = entryName.replace('\\', '/')
            val targetCanonical = targetDir.canonicalFile
            val outCanonical = File(targetCanonical, normalized).canonicalFile
            val targetPrefix = targetCanonical.path + File.separator
            if (!outCanonical.path.startsWith(targetPrefix)) {
                throw HapParseException(
                    "Zip Slip detected: entry '$entryName' escapes target directory '${targetCanonical.path}'"
                )
            }
            return outCanonical
        }

        internal fun validateIdentifierSegment(value: String, fieldName: String): String {
            if (value.isBlank() ||
                value.contains('/') ||
                value.contains('\\') ||
                value.contains("..") ||
                value.indexOf('\u0000') >= 0 ||
                value.startsWith(".")
            ) {
                throw HapParseException("Invalid $fieldName '$value'")
            }
            return value
        }

        internal fun copyWithBuffer(
            input: InputStream,
            output: OutputStream,
            buffer: ByteArray = ByteArray(IO_BUFFER_SIZE)
        ): Long {
            var total = 0L
            while (true) {
                val n = input.read(buffer)
                if (n < 0) break
                if (n > 0) {
                    output.write(buffer, 0, n)
                    total += n
                }
            }
            return total
        }

        internal fun readZipEntryBytes(zip: ZipFile, entry: ZipEntry): ByteArray {
            val initialCapacity = entry.size.coerceIn(256L, 4 * 1024 * 1024L).toInt()
            val baos = ByteArrayOutputStream(initialCapacity)
            val buffer = ByteArray(minOf(IO_BUFFER_SIZE, maxOf(4096, initialCapacity)))
            zip.getInputStream(entry).use { input ->
                copyWithBuffer(input, baos, buffer)
            }
            return baos.toByteArray()
        }

        internal fun readZipEntryText(zip: ZipFile, entry: ZipEntry): String {
            return String(readZipEntryBytes(zip, entry), Charsets.UTF_8)
        }

        private fun readStreamToString(input: InputStream, buffer: ByteArray): String {
            val baos = ByteArrayOutputStream(4096)
            copyWithBuffer(input, baos, buffer)
            return String(baos.toByteArray(), Charsets.UTF_8)
        }

        /**
         * Strips JSON5 single-line comments, block comments, and trailing commas
         * while preserving string literal contents verbatim.
         */
        internal fun stripJson5CommentsAndTrailingCommas(input: String): String {
            // Fast path: if no comment markers and no potential trailing comma, avoid extra work
            val hasSlash = input.indexOf('/') >= 0
            val hasComma = input.indexOf(',') >= 0
            if (!hasSlash && !hasComma) return input

            val sb = StringBuilder(input.length)
            var i = 0
            val len = input.length
            var inString = false
            var escaped = false

            while (i < len) {
                val c = input[i]
                if (inString) {
                    sb.append(c)
                    if (escaped) {
                        escaped = false
                    } else if (c == '\\') {
                        escaped = true
                    } else if (c == '"') {
                        inString = false
                    }
                    i++
                } else {
                    if (c == '"') {
                        inString = true
                        sb.append(c)
                        i++
                    } else if (c == '/' && i + 1 < len && input[i + 1] == '/') {
                        i += 2
                        while (i < len && input[i] != '\n' && input[i] != '\r') i++
                    } else if (c == '/' && i + 1 < len && input[i + 1] == '*') {
                        i += 2
                        while (i + 1 < len && !(input[i] == '*' && input[i + 1] == '/')) i++
                        if (i + 1 < len) i += 2 else i = len
                    } else {
                        sb.append(c)
                        i++
                    }
                }
            }

            if (!hasComma) return sb.toString()

            // Remove trailing commas before '}' or ']' outside string literals
            val noComments = sb.toString()
            val out = StringBuilder(noComments.length)
            inString = false
            escaped = false
            var j = 0
            val nLen = noComments.length
            while (j < nLen) {
                val c = noComments[j]
                if (inString) {
                    out.append(c)
                    if (escaped) escaped = false
                    else if (c == '\\') escaped = true
                    else if (c == '"') inString = false
                    j++
                } else {
                    if (c == '"') {
                        inString = true
                        out.append(c)
                        j++
                    } else if (c == ',') {
                        var k = j + 1
                        while (k < nLen && noComments[k].isWhitespace()) k++
                        if (k < nLen && (noComments[k] == '}' || noComments[k] == ']')) {
                            // Drop trailing comma
                            j++
                        } else {
                            out.append(c)
                            j++
                        }
                    } else {
                        out.append(c)
                        j++
                    }
                }
            }
            return out.toString()
        }

        // ---- Metadata Sidecar + Memory Cache ----

        private fun safeCanonicalPath(file: File): String {
            return try {
                file.canonicalPath
            } catch (_: Exception) {
                file.absolutePath
            }
        }

        internal fun computeStamp(
            moduleDir: File,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): DirectoryStamp? {
            val manifest = findManifestFile(moduleDir)?.first ?: return null
            val indexFile = File(moduleDir, "resources.index")
            val indexSize = if (indexFile.isFile) indexFile.length() else -1L
            val indexMtime = if (indexFile.isFile) indexFile.lastModified() else -1L
            return DirectoryStamp(
                manifestName = manifest.name,
                manifestSize = manifest.length(),
                manifestMtime = manifest.lastModified(),
                indexSize = indexSize,
                indexMtime = indexMtime,
                localeKey = query.cacheKey
            )
        }

        internal fun loadCachedMetadata(
            moduleDir: File,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): CachedModuleMetadata? {
            val stamp = computeStamp(moduleDir, query) ?: return null
            val dirKey = safeCanonicalPath(moduleDir)

            synchronized(metaCacheLock) {
                val mem = memoryMetaCache[dirKey]
                if (mem != null && mem.stamp == stamp) {
                    return mem
                }
            }

            val cacheFile = File(moduleDir, META_CACHE_FILE)
            if (!cacheFile.isFile) return null
            return try {
                val json = JSONObject(cacheFile.readText())
                if (json.optInt("schemaVersion", -1) != META_CACHE_SCHEMA_VERSION) return null
                val fileStamp = DirectoryStamp(
                    manifestName = json.optString("manifestName", ""),
                    manifestSize = json.optLong("manifestSize", -2L),
                    manifestMtime = json.optLong("manifestMtime", -2L),
                    indexSize = json.optLong("indexSize", -2L),
                    indexMtime = json.optLong("indexMtime", -2L),
                    localeKey = json.optString("localeKey", "")
                )
                if (fileStamp != stamp) return null

                val resolvedLabel = if (json.has("resolvedLabel") && !json.isNull("resolvedLabel")) {
                    json.optString("resolvedLabel", "")
                } else null

                val resolvedIcon = json.optJSONObject("resolvedIcon")?.let { iconObj ->
                    val path = iconObj.optString("iconPath", "")
                    val ext = iconObj.optString("extension", "")
                    if (path.isBlank()) null else {
                        val layered = iconObj.optJSONObject("layered")?.let { lObj ->
                            LayeredIconDescriptor(
                                backgroundRef = lObj.optString("backgroundRef", ""),
                                foregroundRef = lObj.optString("foregroundRef", ""),
                                backgroundPath = lObj.optString("backgroundPath", "").ifBlank { null },
                                foregroundPath = lObj.optString("foregroundPath", "").ifBlank { null }
                            )
                        }
                        ResolvedIconInfo(iconPath = path, extension = ext, layered = layered)
                    }
                }

                val cached = CachedModuleMetadata(
                    stamp = stamp,
                    resolvedLabel = resolvedLabel,
                    resolvedIcon = resolvedIcon,
                    moduleConfig = null
                )
                synchronized(metaCacheLock) {
                    memoryMetaCache[dirKey] = cached
                }
                cached
            } catch (_: Exception) {
                null
            }
        }

        internal fun writeMetadataCache(
            moduleDir: File,
            config: ModuleConfig,
            query: ResourceQueryConfig = defaultQueryConfig(),
            preloadedIndexBytes: ByteArray? = null,
            preloadedTable: ResourceIndexTable? = null,
            resolvedLabelOverride: String? = null,
            resolvedIconOverride: ResolvedIconInfo? = null
        ): CachedModuleMetadata? {
            val stamp = computeStamp(moduleDir, query) ?: return null
            val existing = if (preloadedIndexBytes == null) {
                loadCachedMetadata(moduleDir, query)
            } else {
                null
            }
            val existingLabel = existing?.resolvedLabel
            val existingIcon = existing?.resolvedIcon

            val needLabel = resolvedLabelOverride == null && existingLabel == null
            val needIcon = resolvedIconOverride == null && existingIcon == null
            val table = preloadedTable
                ?: preloadedIndexBytes?.let { parseResourceIndex(it) }
                ?: if (needLabel || needIcon) getOrLoadIndexTable(moduleDir) else null

            val resolvedLabel = resolvedLabelOverride
                ?: existingLabel
                ?: resolveLabelWithTable(config, table, query)
            val resolvedIcon = resolvedIconOverride
                ?: existingIcon
                ?: resolveIconInfoWithTable(moduleDir, config, table, query)

            val cached = CachedModuleMetadata(
                stamp = stamp,
                resolvedLabel = resolvedLabel,
                resolvedIcon = resolvedIcon,
                moduleConfig = config
            )

            val dirKey = safeCanonicalPath(moduleDir)
            synchronized(metaCacheLock) {
                memoryMetaCache[dirKey] = cached
            }

            var tmp: File? = null
            try {
                val root = JSONObject().apply {
                    put("schemaVersion", META_CACHE_SCHEMA_VERSION)
                    put("manifestName", stamp.manifestName)
                    put("manifestSize", stamp.manifestSize)
                    put("manifestMtime", stamp.manifestMtime)
                    put("indexSize", stamp.indexSize)
                    put("indexMtime", stamp.indexMtime)
                    put("localeKey", stamp.localeKey)
                    put("resolvedLabel", resolvedLabel)
                    if (resolvedIcon != null) {
                        put("resolvedIcon", JSONObject().apply {
                            put("iconPath", resolvedIcon.iconPath)
                            put("extension", resolvedIcon.extension)
                            resolvedIcon.layered?.let { l ->
                                put("layered", JSONObject().apply {
                                    put("backgroundRef", l.backgroundRef)
                                    put("foregroundRef", l.foregroundRef)
                                    if (l.backgroundPath != null) put("backgroundPath", l.backgroundPath)
                                    if (l.foregroundPath != null) put("foregroundPath", l.foregroundPath)
                                })
                            }
                        })
                    }
                }
                val content = root.toString()
                val tmpFile = File(moduleDir, ".hoa_meta_cache.${System.nanoTime()}.${UUID.randomUUID()}.tmp")
                tmp = tmpFile
                val target = File(moduleDir, META_CACHE_FILE)
                tmpFile.writeText(content)
                if (!tmpFile.renameTo(target)) {
                    target.writeText(content)
                }
            } catch (_: Exception) {
                // Best-effort sidecar cache write
            } finally {
                tmp?.let { if (it.exists()) it.delete() }
            }

            return cached
        }

        internal fun loadOrParseModuleConfig(moduleDir: File): ModuleConfig? {
            val query = defaultQueryConfig()
            val stamp = computeStamp(moduleDir, query) ?: return null
            val dirKey = safeCanonicalPath(moduleDir)

            synchronized(metaCacheLock) {
                val mem = memoryMetaCache[dirKey]
                if (mem != null && mem.stamp == stamp && mem.moduleConfig != null) {
                    return mem.moduleConfig
                }
            }

            val (manifestFile, isFa) = findManifestFile(moduleDir) ?: return null
            val config = try {
                HapBundleLoader().parseModuleJson(manifestFile.readText(), null, forceFaModel = isFa)
            } catch (_: Exception) {
                return null
            }

            synchronized(metaCacheLock) {
                val existing = memoryMetaCache[dirKey]
                if (existing != null && existing.stamp == stamp) {
                    memoryMetaCache[dirKey] = existing.copy(moduleConfig = config)
                } else {
                    memoryMetaCache[dirKey] = CachedModuleMetadata(
                        stamp = stamp,
                        resolvedLabel = null,
                        resolvedIcon = null,
                        moduleConfig = config
                    )
                }
            }
            return config
        }

        // ---- Label & Resource Resolution ----

        /**
         * Resolves the app display label for an installed HAP.
         * Uses validated memory + sidecar cache to avoid re-parsing resources.index
         * on repeated launches/refreshes.
         */
        fun resolveLabel(moduleDir: File, config: ModuleConfig): String {
            return resolveLabel(moduleDir, config, defaultQueryConfig())
        }

        fun resolveLabel(
            moduleDir: File,
            config: ModuleConfig,
            query: ResourceQueryConfig
        ): String {
            val cached = loadCachedMetadata(moduleDir, query)
            if (cached?.resolvedLabel != null) {
                return cached.resolvedLabel
            }

            val table = getOrLoadIndexTable(moduleDir)
            val resolved = resolveLabelWithTable(config, table, query)

            // Populate sidecar cache if manifest exists
            if (findManifestFile(moduleDir) != null) {
                writeMetadataCache(
                    moduleDir = moduleDir,
                    config = config,
                    query = query,
                    preloadedTable = table,
                    resolvedLabelOverride = resolved
                )
            }
            return resolved
        }

        private fun resolveLabelWithTable(
            config: ModuleConfig,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig
        ): String {
            val rawLabel = config.label
            if (rawLabel.isNotBlank()) {
                if (!rawLabel.startsWith("\$string:")) {
                    return rawLabel
                }
                val key = rawLabel.removePrefix("\$string:")
                table?.resolveByName(key, RES_TYPE_STRING, query)?.let { return it }
            }

            if (config.labelId != 0) {
                table?.resolveById(config.labelId, query, preferDensity = false)?.let { return it }
            }

            // Fallback to main ability's label if app label wasn't resolved
            val mainAbilityName = config.resolveMainAbilityName()
            val mainAbility = config.abilities.find { it.name == mainAbilityName }
            if (mainAbility != null) {
                if (mainAbility.label.isNotBlank()) {
                    if (!mainAbility.label.startsWith("\$string:")) {
                        return mainAbility.label
                    }
                    val key = mainAbility.label.removePrefix("\$string:")
                    table?.resolveByName(key, RES_TYPE_STRING, query)?.let { return it }
                }
                if (mainAbility.labelId != 0) {
                    table?.resolveById(mainAbility.labelId, query, preferDensity = false)?.let { return it }
                }
            }

            return config.bundleName
        }

        internal fun parseStringFromIndex(moduleDir: File, targetKey: String): String? {
            return resolveResourceByName(moduleDir, targetKey, RES_TYPE_STRING, defaultQueryConfig())
        }

        fun resolveResourceByName(
            moduleDir: File,
            name: String,
            preferredType: Int = RES_TYPE_ANY,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): String? {
            val table = getOrLoadIndexTable(moduleDir) ?: return null
            return table.resolveByName(name, preferredType, query)
        }

        fun resolveResourceRef(
            moduleDir: File,
            ref: String,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): String? {
            val table = getOrLoadIndexTable(moduleDir) ?: return null
            return resolveRefWithTable(ref, table, query)
        }

        private fun resolveRefWithTable(
            ref: String,
            table: ResourceIndexTable,
            query: ResourceQueryConfig
        ): String? {
            return when {
                ref.startsWith("\$string:") -> {
                    val key = ref.removePrefix("\$string:")
                    key.toIntOrNull()?.let { id ->
                        table.resolveById(id, query, preferDensity = false)
                    } ?: table.resolveByName(key, RES_TYPE_STRING, query)
                }
                ref.startsWith("\$media:") -> {
                    val key = ref.removePrefix("\$media:")
                    key.toIntOrNull()?.let { id ->
                        table.resolveById(id, query, preferDensity = true)
                    } ?: table.resolveByName(key, RES_TYPE_MEDIA, query)
                }
                ref.startsWith("\$profile:") -> {
                    val key = ref.removePrefix("\$profile:")
                    key.toIntOrNull()?.let { id ->
                        table.resolveById(id, query, preferDensity = false)
                    } ?: table.resolveByName(key, RES_TYPE_PROF, query)
                }
                ref.startsWith("\$color:") -> {
                    val key = ref.removePrefix("\$color:")
                    key.toIntOrNull()?.let { id ->
                        table.resolveById(id, query, preferDensity = false)
                    } ?: table.resolveByName(key, RES_TYPE_COLOR, query)
                }
                else -> null
            }
        }

        fun resolveMediaPathById(moduleDir: File, iconId: Int): String? {
            return resolveMediaPathById(moduleDir, iconId, defaultQueryConfig())
        }

        fun resolveMediaPathById(
            moduleDir: File,
            iconId: Int,
            query: ResourceQueryConfig
        ): String? {
            if (iconId == 0) return null
            val table = getOrLoadIndexTable(moduleDir) ?: return null
            return table.resolveById(iconId, query, preferDensity = true)
        }

        private fun getOrLoadIndexTable(moduleDir: File): ResourceIndexTable? {
            val indexFile = File(moduleDir, "resources.index")
            if (!indexFile.isFile) return null
            val size = indexFile.length()
            if (size <= 0L) return null
            val mtime = indexFile.lastModified()
            val cacheKey = IndexCacheKey(safeCanonicalPath(indexFile), size, mtime)

            synchronized(indexCacheLock) {
                indexTableCache[cacheKey]?.let { return it }
            }

            val data = try {
                indexFile.readBytes()
            } catch (_: Exception) {
                return null
            }

            val parsed = parseResourceIndex(data) ?: return null
            synchronized(indexCacheLock) {
                indexTableCache[cacheKey] = parsed
            }
            return parsed
        }

        // ---- Resource Index Binary Parser (V1 & V2) ----

        internal data class KeyParam(val type: Int, val value: Int)

        internal data class KeyConfig(
            val configId: Int,
            val params: List<KeyParam>
        ) {
            val language: String? = params.firstOrNull { it.type == KEY_TYPE_LANGUAGES }
                ?.let { decodeAsciiQualifier(it.value).lowercase(Locale.ROOT).ifEmpty { null } }
            val region: String? = params.firstOrNull { it.type == KEY_TYPE_REGION }
                ?.let { decodeAsciiQualifier(it.value).uppercase(Locale.ROOT).ifEmpty { null } }
            val script: String? = params.firstOrNull { it.type == KEY_TYPE_SCRIPT }
                ?.let { decodeAsciiQualifier(it.value).ifEmpty { null } }
            val density: Int? = params.firstOrNull { it.type == KEY_TYPE_RESOLUTION }?.value
            val colorMode: Int? = params.firstOrNull { it.type == KEY_TYPE_COLORMODE }?.value
            val deviceType: Int? = params.firstOrNull { it.type == KEY_TYPE_DEVICETYPE }?.value
        }

        internal data class ResourceVariant(
            val configId: Int,
            val resType: Int,
            val value: String
        )

        internal class ResourceIndexTable(
            val version: String,
            val formatVersion: Int,
            val configs: Map<Int, KeyConfig>,
            val byId: Map<Int, List<ResourceVariant>>,
            val byName: Map<String, List<ResourceVariant>>
        ) {
            fun resolveByName(
                name: String,
                preferredType: Int = RES_TYPE_ANY,
                query: ResourceQueryConfig = defaultQueryConfig()
            ): String? {
                val variants = byName[name] ?: return null
                val filtered = if (preferredType != RES_TYPE_ANY) {
                    val exact = variants.filter { matchesType(it.resType, preferredType) }
                    if (exact.isNotEmpty()) exact else variants
                } else {
                    variants
                }
                val preferDensity = preferredType == RES_TYPE_MEDIA || preferredType == RES_TYPE_SVG
                return pickBestVariant(filtered, query, preferDensity)?.value
            }

            fun resolveById(
                resId: Int,
                query: ResourceQueryConfig = defaultQueryConfig(),
                preferDensity: Boolean = false
            ): String? {
                val variants = byId[resId] ?: return null
                return pickBestVariant(variants, query, preferDensity)?.value
            }

            private fun matchesType(actualType: Int, preferredType: Int): Boolean {
                if (actualType == preferredType) return true
                if (preferredType == RES_TYPE_MEDIA && actualType == RES_TYPE_SVG) return true
                return false
            }

            private fun pickBestVariant(
                variants: List<ResourceVariant>,
                query: ResourceQueryConfig,
                preferDensity: Boolean
            ): ResourceVariant? {
                if (variants.isEmpty()) return null
                if (variants.size == 1) return variants[0]

                var best: ResourceVariant? = null
                var bestScore = Int.MIN_VALUE
                for (variant in variants) {
                    val cfg = configs[variant.configId]
                    val useDensity = preferDensity ||
                        variant.resType == RES_TYPE_MEDIA ||
                        variant.resType == RES_TYPE_SVG
                    val score = scoreKeyConfig(cfg, query, useDensity)
                    if (score > bestScore) {
                        bestScore = score
                        best = variant
                    }
                }
                return best
            }
        }

        internal fun scoreKeyConfig(
            cfg: KeyConfig?,
            query: ResourceQueryConfig,
            preferDensity: Boolean
        ): Int {
            if (cfg == null || cfg.params.isEmpty()) {
                // Base (unqualified) config: strong safe default
                return 500 + 50 + 40 + 30 + (if (preferDensity) 40 else 0)
            }

            var score = 0

            // 1. Language matching
            val lang = cfg.language
            val prefLang = query.language.lowercase(Locale.ROOT)
            score += when {
                lang == null -> 500
                prefLang.isNotEmpty() && lang == prefLang -> 1000
                lang == "en" -> 300
                lang == "zh" -> 250
                else -> -1000
            }

            // 2. Region matching
            val reg = cfg.region
            val prefReg = query.region.uppercase(Locale.ROOT)
            score += when {
                reg == null -> 50
                prefReg.isNotEmpty() && reg == prefReg -> 200
                else -> -100
            }

            // 3. Color mode (0 = DARK, 1 = LIGHT)
            val colorMode = cfg.colorMode
            score += when {
                colorMode == null -> 40
                query.darkMode && colorMode == 0 -> 80
                !query.darkMode && colorMode == 1 -> 60
                else -> -40
            }

            // 4. Device type (0 = PHONE)
            val dev = cfg.deviceType
            score += when {
                dev == null -> 30
                dev == 0 -> 45
                else -> -20
            }

            // 5. Screen density matching (important for media/icons)
            if (preferDensity) {
                val dpi = normalizeDensity(cfg.density)
                val target = query.preferredDensity.coerceAtLeast(120)
                score += when {
                    dpi == null -> 40
                    dpi == target -> 200
                    dpi > target -> (170 - (dpi - target) / 10).coerceAtLeast(60)
                    else -> (140 - (target - dpi) / 10).coerceAtLeast(10)
                }
            }

            // Slight preference for fewer extra qualifiers on tie
            score -= cfg.params.size
            return score
        }

        private fun normalizeDensity(raw: Int?): Int? {
            if (raw == null) return null
            return when (raw) {
                0 -> 120
                1 -> 160
                2 -> 240
                3 -> 320
                4 -> 480
                5 -> 640
                in 120..1000 -> raw
                else -> null
            }
        }

        internal fun decodeAsciiQualifier(value: Int): String {
            if (value == 0) return ""
            val sb = StringBuilder(4)
            for (shift in intArrayOf(24, 16, 8, 0)) {
                val b = (value ushr shift) and 0xFF
                if (b in 0x20..0x7E) {
                    sb.append(b.toChar())
                }
            }
            return sb.toString()
        }

        internal fun parseResourceIndex(data: ByteArray): ResourceIndexTable? {
            if (data.size < 136) return null
            val version = readNullTerminatedAscii(data, 0, minOf(128, data.size))
            return if (version.startsWith("RestoolV2")) {
                parseResourceIndexV2(data, version)
            } else {
                parseResourceIndexV1(data, version)
            }
        }

        private fun parseResourceIndexV2(data: ByteArray, version: String): ResourceIndexTable? {
            if (data.size < 140) return null
            val keyCount = readInt32LE(data, 132)
            val dataBlockOffset = readInt32LE(data, 136)
            if (keyCount <= 0 || keyCount > 4096) return null
            if (dataBlockOffset < 140 || dataBlockOffset >= data.size) return null

            val configs = HashMap<Int, KeyConfig>(keyCount * 2)
            var pos = 140
            for (i in 0 until keyCount) {
                if (!inBounds(data.size, pos, 12)) return null
                if (!matchesTag(data, pos, 'K', 'E', 'Y', 'S')) return null
                val configId = readInt32LE(data, pos + 4)
                val kpCount = readInt32LE(data, pos + 8)
                if (kpCount < 0 || kpCount > 64) return null
                val paramsBytes = kpCount.toLong() * 8L
                if (paramsBytes > Int.MAX_VALUE || !inBounds(data.size, pos + 12, paramsBytes.toInt())) {
                    return null
                }

                val params = ArrayList<KeyParam>(kpCount)
                var pPos = pos + 12
                for (p in 0 until kpCount) {
                    params.add(KeyParam(readInt32LE(data, pPos), readInt32LE(data, pPos + 4)))
                    pPos += 8
                }
                configs[configId] = KeyConfig(configId, params)
                pos = pPos
            }

            if (!inBounds(data.size, pos, 16) || pos + 16 > dataBlockOffset) return null
            if (!matchesTag(data, pos, 'I', 'D', 'S', 'S')) return null
            val typeCount = readInt32LE(data, pos + 8)
            if (typeCount < 0 || typeCount > 256) return null
            pos += 16

            val byId = HashMap<Int, MutableList<ResourceVariant>>()
            val byName = HashMap<String, MutableList<ResourceVariant>>()

            for (t in 0 until typeCount) {
                if (!inBounds(dataBlockOffset, pos, 12)) return null
                val resType = readInt32LE(data, pos)
                val count = readInt32LE(data, pos + 8)
                if (count < 0 || count > 1_000_000) return null
                pos += 12

                val isArray = isArrayResType(resType)
                for (i in 0 until count) {
                    if (!inBounds(dataBlockOffset, pos, 12)) return null
                    val resId = readInt32LE(data, pos)
                    val resInfoOffset = readInt32LE(data, pos + 4)
                    val nameLen = readInt32LE(data, pos + 8)
                    if (nameLen <= 0 || nameLen > 4096) return null
                    if (!inBounds(dataBlockOffset, pos + 12, nameLen)) return null

                    val name = decodeUtf8TrimNull(data, pos + 12, nameLen)
                    pos += 12 + nameLen

                    if (isArray) continue
                    val variants = readV2Variants(data, dataBlockOffset, resInfoOffset, resType)
                    if (variants.isNotEmpty()) {
                        byId.getOrPut(resId) { ArrayList(variants.size) }.addAll(variants)
                        if (name.isNotEmpty()) {
                            byName.getOrPut(name) { ArrayList(variants.size) }.addAll(variants)
                        }
                    }
                }
            }

            return ResourceIndexTable(
                version = version,
                formatVersion = 2,
                configs = configs,
                byId = byId,
                byName = byName
            )
        }

        private fun readV2Variants(
            data: ByteArray,
            dataBlockOffset: Int,
            resInfoOffset: Int,
            resType: Int
        ): List<ResourceVariant> {
            if (resInfoOffset < dataBlockOffset || !inBounds(data.size, resInfoOffset, 12)) {
                return emptyList()
            }
            val valueCount = readInt32LE(data, resInfoOffset + 8)
            if (valueCount <= 0 || valueCount > 4096) return emptyList()
            val pairsBytes = valueCount.toLong() * 8L
            if (pairsBytes > Int.MAX_VALUE || !inBounds(data.size, resInfoOffset + 12, pairsBytes.toInt())) {
                return emptyList()
            }

            val result = ArrayList<ResourceVariant>(valueCount)
            var pairPos = resInfoOffset + 12
            for (v in 0 until valueCount) {
                val configId = readInt32LE(data, pairPos)
                val dataOffset = readInt32LE(data, pairPos + 4)
                pairPos += 8

                if (dataOffset < dataBlockOffset || !inBounds(data.size, dataOffset, 2)) continue
                val dataLen = readUInt16LE(data, dataOffset)
                if (dataLen <= 0 || !inBounds(data.size, dataOffset + 2, dataLen)) continue
                val value = decodeUtf8TrimNull(data, dataOffset + 2, dataLen)
                result.add(ResourceVariant(configId = configId, resType = resType, value = value))
            }
            return result
        }

        private fun parseResourceIndexV1(data: ByteArray, version: String): ResourceIndexTable? {
            if (data.size < 136) return null
            val keyCount = readInt32LE(data, 132)
            if (keyCount <= 0 || keyCount > 4096) return null

            val configs = HashMap<Int, KeyConfig>(keyCount * 2)
            val byId = HashMap<Int, MutableList<ResourceVariant>>()
            val byName = HashMap<String, MutableList<ResourceVariant>>()

            var pos = 136
            for (ki in 0 until keyCount) {
                if (!inBounds(data.size, pos, 12)) return null
                if (!matchesTag(data, pos, 'K', 'E', 'Y', 'S')) return null
                val idssOffset = readInt32LE(data, pos + 4)
                val kpCount = readInt32LE(data, pos + 8)
                if (kpCount < 0 || kpCount > 64) return null
                val paramsBytes = kpCount.toLong() * 8L
                if (paramsBytes > Int.MAX_VALUE || !inBounds(data.size, pos + 12, paramsBytes.toInt())) {
                    return null
                }

                val params = ArrayList<KeyParam>(kpCount)
                var pPos = pos + 12
                for (p in 0 until kpCount) {
                    params.add(KeyParam(readInt32LE(data, pPos), readInt32LE(data, pPos + 4)))
                    pPos += 8
                }
                configs[ki] = KeyConfig(ki, params)
                pos = pPos

                if (!inBounds(data.size, idssOffset, 8)) continue
                if (!matchesTag(data, idssOffset, 'I', 'D', 'S', 'S')) continue
                val idCount = readInt32LE(data, idssOffset + 4)
                if (idCount <= 0 || idCount > 1_000_000) continue
                val idTableBytes = idCount.toLong() * 8L
                if (idTableBytes > Int.MAX_VALUE || !inBounds(data.size, idssOffset + 8, idTableBytes.toInt())) {
                    continue
                }

                var ipPos = idssOffset + 8
                for (ii in 0 until idCount) {
                    val ipId = readInt32LE(data, ipPos)
                    val itemOffset = readInt32LE(data, ipPos + 4)
                    ipPos += 8

                    if (!inBounds(data.size, itemOffset, 12)) continue
                    val itemSize = readInt32LE(data, itemOffset)
                    val resType = readInt32LE(data, itemOffset + 4)
                    // In OHOS V1 IdItem, itemSize excludes the 4-byte size field itself
                    if (itemSize < 10 || itemSize > 1_048_576) continue
                    val totalItemBytes = itemSize + 4
                    if (!inBounds(data.size, itemOffset, totalItemBytes)) continue

                    val itemEnd = itemOffset + totalItemBytes
                    val itemPos = itemOffset + 12
                    if (isArrayResType(resType)) {
                        continue
                    }

                    if (!inBounds(itemEnd, itemPos, 2)) continue
                    val valLen = readUInt16LE(data, itemPos)
                    if (valLen <= 0 || !inBounds(itemEnd, itemPos + 2, valLen)) continue
                    val value = decodeUtf8TrimNull(data, itemPos + 2, valLen)

                    val namePos = itemPos + 2 + valLen
                    if (!inBounds(itemEnd, namePos, 2)) continue
                    val nameLen = readUInt16LE(data, namePos)
                    if (nameLen <= 0 || !inBounds(itemEnd, namePos + 2, nameLen)) continue
                    val name = decodeUtf8TrimNull(data, namePos + 2, nameLen)

                    val variant = ResourceVariant(configId = ki, resType = resType, value = value)
                    byId.getOrPut(ipId) { ArrayList(2) }.add(variant)
                    if (name.isNotEmpty()) {
                        byName.getOrPut(name) { ArrayList(2) }.add(variant)
                    }
                }
            }

            return ResourceIndexTable(
                version = version,
                formatVersion = 1,
                configs = configs,
                byId = byId,
                byName = byName
            )
        }

        // ---- Consolidated HAP icon resolution & loading ----

        private data class IconCandidate(
            val resId: Int = 0,
            val ref: String = ""
        )

        private fun collectIconCandidates(config: ModuleConfig): List<IconCandidate> {
            val candidates = mutableListOf<IconCandidate>()
            val seenIds = HashSet<Int>()
            val seenRefs = HashSet<String>()

            fun add(id: Int, ref: String) {
                if (id != 0 && seenIds.add(id)) {
                    candidates.add(IconCandidate(resId = id))
                }
                if (ref.isNotBlank() && seenRefs.add(ref)) {
                    candidates.add(IconCandidate(ref = ref))
                }
            }

            val mainAbilityName = config.resolveMainAbilityName()
            val mainAbility = config.abilities.find { it.name == mainAbilityName }
            if (mainAbility != null) {
                add(mainAbility.iconId, mainAbility.icon)
            }
            config.abilities.firstOrNull { it.isLauncher }?.let { launcher ->
                add(launcher.iconId, launcher.icon)
            }
            add(config.iconId, config.icon)
            return candidates
        }

        private fun resolveCandidatePathFromTable(
            candidate: IconCandidate,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): String? {
            if (table != null) {
                if (candidate.resId != 0) {
                    table.resolveById(candidate.resId, query, preferDensity = true)?.let { return it }
                }
                if (candidate.ref.isNotBlank()) {
                    resolveRefWithTable(candidate.ref, table, query)?.let { return it }
                }
            }
            return null
        }

        /**
         * Pure-JVM icon resolution (returns resolved icon file path, extension, and
         * layered-image foreground/background paths if applicable).
         */
        fun resolveIconInfo(
            moduleDir: File,
            config: ModuleConfig,
            query: ResourceQueryConfig = defaultQueryConfig()
        ): ResolvedIconInfo? {
            val cached = loadCachedMetadata(moduleDir, query)
            if (cached?.resolvedIcon != null) {
                val cachedFile = resolveExistingSafeFile(moduleDir, cached.resolvedIcon.iconPath)
                if (cachedFile != null) return cached.resolvedIcon
            }

            val table = getOrLoadIndexTable(moduleDir)
            return resolveIconInfoWithTable(moduleDir, config, table, query)
        }

        private fun resolveIconInfoWithTable(
            moduleDir: File,
            config: ModuleConfig,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig
        ): ResolvedIconInfo? {
            val candidates = resolveAllIconInfos(moduleDir, config, table, query)
            return candidates.firstOrNull()
        }

        private fun resolveAllIconInfos(
            moduleDir: File,
            config: ModuleConfig,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig
        ): List<ResolvedIconInfo> {
            val results = mutableListOf<ResolvedIconInfo>()
            val seenPaths = HashSet<String>()
            val candidates = collectIconCandidates(config)

            for (candidate in candidates) {
                val resolvedPath = resolveCandidatePathFromTable(candidate, table, query)
                    ?: fallbackMediaFilePath(moduleDir, candidate.ref)
                    ?: continue
                val normalized = stripModulePrefix(resolvedPath)
                val iconFile = resolveExistingSafeFile(moduleDir, normalized) ?: continue
                if (!seenPaths.add(normalized)) continue

                val ext = iconFile.extension.lowercase(Locale.ROOT)
                val layered = if (ext == "json") {
                    parseLayeredIconDescriptor(moduleDir, iconFile, table, query)
                } else {
                    null
                }
                results.add(
                    ResolvedIconInfo(
                        iconPath = normalized,
                        extension = ext,
                        layered = layered
                    )
                )
            }
            return results
        }

        private fun parseLayeredIconDescriptor(
            moduleDir: File,
            jsonFile: File,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig
        ): LayeredIconDescriptor? {
            return try {
                val json = JSONObject(stripJson5CommentsAndTrailingCommas(jsonFile.readText()))
                val layered = json.optJSONObject("layered-image") ?: return null
                val bgRef = layered.optString("background", "")
                val fgRef = layered.optString("foreground", "")
                val bgPath = resolveMediaRefPath(moduleDir, bgRef, table, query)
                val fgPath = resolveMediaRefPath(moduleDir, fgRef, table, query)
                LayeredIconDescriptor(
                    backgroundRef = bgRef,
                    foregroundRef = fgRef,
                    backgroundPath = bgPath,
                    foregroundPath = fgPath
                )
            } catch (_: Exception) {
                null
            }
        }

        private fun resolveMediaRefPath(
            moduleDir: File,
            ref: String,
            table: ResourceIndexTable?,
            query: ResourceQueryConfig
        ): String? {
            if (!ref.startsWith("\$media:")) return null
            val mediaKey = ref.removePrefix("\$media:")

            val numericId = mediaKey.toIntOrNull()
            if (numericId != null && numericId > 0) {
                val path = table?.resolveById(numericId, query, preferDensity = true) ?: return null
                val normalized = stripModulePrefix(path)
                return if (resolveExistingSafeFile(moduleDir, normalized) != null) normalized else null
            }

            val indexedPath = table?.resolveByName(mediaKey, RES_TYPE_MEDIA, query)
            if (indexedPath != null) {
                val normalized = stripModulePrefix(indexedPath)
                if (resolveExistingSafeFile(moduleDir, normalized) != null) return normalized
            }

            return fallbackMediaFilePath(moduleDir, ref)
        }

        private fun fallbackMediaFilePath(moduleDir: File, ref: String): String? {
            if (!ref.startsWith("\$media:")) return null
            val mediaKey = ref.removePrefix("\$media:")
            if (!isSafeRelativePath(mediaKey) || mediaKey.contains('/')) return null
            val mediaDir = File(moduleDir, "resources/base/media")
            if (!mediaDir.isDirectory) return null
            for (ext in listOf("png", "webp", "jpg", "jpeg", "json", "svg")) {
                val rel = "resources/base/media/$mediaKey.$ext"
                if (resolveExistingSafeFile(moduleDir, rel) != null) {
                    return rel
                }
            }
            return null
        }

        private fun resolveExistingSafeFile(moduleDir: File, relativePath: String): File? {
            return try {
                val file = resolveSafeEntryFile(moduleDir, relativePath)
                if (file.isFile) file else null
            } catch (_: Exception) {
                null
            }
        }

        /**
         * Loads the icon for an installed HAP given only its module directory.
         */
        fun loadHapIcon(moduleDir: File): android.graphics.Bitmap? {
            val config = loadOrParseModuleConfig(moduleDir) ?: return null
            return loadHapIcon(moduleDir, config)
        }

        /**
         * Loads the best decodable icon bitmap for an installed HAP.
         * Uses cached icon resolution when available, falling back through all
         * candidate icons (e.g. skipping SVG ability icon to use layered PNG app icon).
         */
        fun loadHapIcon(moduleDir: File, config: ModuleConfig): android.graphics.Bitmap? {
            val query = defaultQueryConfig()
            val cached = loadCachedMetadata(moduleDir, query)
            if (cached?.resolvedIcon != null) {
                decodeIconInfo(moduleDir, cached.resolvedIcon)?.let { return it }
            }

            val table = getOrLoadIndexTable(moduleDir)
            val candidates = resolveAllIconInfos(moduleDir, config, table, query)
            for (info in candidates) {
                val bitmap = decodeIconInfo(moduleDir, info)
                if (bitmap != null) {
                    if (findManifestFile(moduleDir) != null) {
                        writeMetadataCache(
                            moduleDir = moduleDir,
                            config = config,
                            query = query,
                            preloadedTable = table,
                            resolvedIconOverride = info
                        )
                    }
                    return bitmap
                }
            }
            return null
        }

        private fun decodeIconInfo(
            moduleDir: File,
            info: ResolvedIconInfo
        ): android.graphics.Bitmap? {
            val iconFile = resolveExistingSafeFile(moduleDir, info.iconPath) ?: return null
            return when (info.extension) {
                "json" -> decodeLayeredIcon(moduleDir, info.layered)
                "svg" -> loadSvgAsPng()
                else -> android.graphics.BitmapFactory.decodeFile(iconFile.absolutePath)
            }
        }

        private fun decodeLayeredIcon(
            moduleDir: File,
            layered: LayeredIconDescriptor?
        ): android.graphics.Bitmap? {
            if (layered == null) return null
            return try {
                val bgFile = layered.backgroundPath?.let { resolveExistingSafeFile(moduleDir, it) }
                val fgFile = layered.foregroundPath?.let { resolveExistingSafeFile(moduleDir, it) }

                val bgBitmap = bgFile?.let { android.graphics.BitmapFactory.decodeFile(it.absolutePath) }
                val fgBitmap = fgFile?.let { android.graphics.BitmapFactory.decodeFile(it.absolutePath) }

                if (bgBitmap == null && fgBitmap == null) return null
                if (bgBitmap == null) return fgBitmap
                if (fgBitmap == null) return bgBitmap

                val width = maxOf(bgBitmap.width, fgBitmap.width)
                val height = maxOf(bgBitmap.height, fgBitmap.height)
                val result = android.graphics.Bitmap.createBitmap(
                    width,
                    height,
                    android.graphics.Bitmap.Config.ARGB_8888
                )
                val canvas = android.graphics.Canvas(result)
                val dst = android.graphics.Rect(0, 0, width, height)
                canvas.drawBitmap(bgBitmap, null, dst, null)
                canvas.drawBitmap(fgBitmap, null, dst, null)
                bgBitmap.recycle()
                fgBitmap.recycle()
                result
            } catch (_: Exception) {
                null
            }
        }

        internal fun stripModulePrefix(path: String): String {
            val cleaned = path.trimStart('/')
            if (cleaned.startsWith("resources/")) return cleaned
            val slashIdx = cleaned.indexOf('/')
            return if (slashIdx > 0 && slashIdx < cleaned.length - 1) {
                cleaned.substring(slashIdx + 1)
            } else {
                cleaned
            }
        }

        private fun loadSvgAsPng(): android.graphics.Bitmap? {
            // SVG rendering requires an external library — return null so callers
            // fall back to the next decodable icon (e.g. app layered PNG) or default icon.
            return null
        }

        // ---- Overflow-safe Binary Readers ----

        private fun isArrayResType(resType: Int): Boolean {
            return resType == RES_TYPE_STRARRAY || resType == RES_TYPE_INTARRAY ||
                resType == RES_TYPE_THEME || resType == RES_TYPE_PLURAL ||
                resType == RES_TYPE_PATTERN
        }

        private fun inBounds(size: Int, offset: Int, length: Int): Boolean {
            return offset >= 0 && length >= 0 && offset <= size && length <= size - offset
        }

        private fun matchesTag(
            data: ByteArray,
            offset: Int,
            c0: Char,
            c1: Char,
            c2: Char,
            c3: Char
        ): Boolean {
            return data[offset].toInt() == c0.code &&
                data[offset + 1].toInt() == c1.code &&
                data[offset + 2].toInt() == c2.code &&
                data[offset + 3].toInt() == c3.code
        }

        private fun readNullTerminatedAscii(data: ByteArray, offset: Int, maxLen: Int): String {
            var end = offset
            val limit = minOf(data.size, offset + maxLen)
            while (end < limit && data[end].toInt() != 0) {
                end++
            }
            return String(data, offset, end - offset, Charsets.UTF_8)
        }

        private fun decodeUtf8TrimNull(data: ByteArray, offset: Int, length: Int): String {
            var effectiveLen = length
            while (effectiveLen > 0 && data[offset + effectiveLen - 1].toInt() == 0) {
                effectiveLen--
            }
            if (effectiveLen <= 0) return ""
            return String(data, offset, effectiveLen, Charsets.UTF_8)
        }

        private fun readInt32LE(data: ByteArray, offset: Int): Int {
            var result = data[offset].toInt() and 0xFF
            result = result or ((data[offset + 1].toInt() and 0xFF) shl 8)
            result = result or ((data[offset + 2].toInt() and 0xFF) shl 16)
            result = result or ((data[offset + 3].toInt() and 0xFF) shl 24)
            return result
        }

        private fun readUInt16LE(data: ByteArray, offset: Int): Int {
            val low = data[offset].toInt() and 0xFF
            val high = (data[offset + 1].toInt() and 0xFF) shl 8
            return low or high
        }
    }
}
