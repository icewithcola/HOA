package app.hackeris.hoa.hap

import org.junit.Assert.*
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.ByteArrayOutputStream
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class HapResourceAndInstallTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    @Before
    fun setUp() {
        HapBundleLoader.clearMetadataCache()
    }

    @Test
    fun v2Index_localeRegionDarkModeAndDensitySelection() {
        val enId = 0
        val zhCnId = 1
        val baseId = 2
        val mdpiId = 3
        val xxhdpiId = 4
        val xxxhdpiId = 5
        val darkIconId = 6

        val indexBytes = HapBundleLoaderTest.buildSyntheticV2Index(
            configs = listOf(
                enId to listOf(
                    HapBundleLoader.KEY_TYPE_LANGUAGES to HapBundleLoaderTest.encodeAsciiQualifier("en"),
                    HapBundleLoader.KEY_TYPE_REGION to HapBundleLoaderTest.encodeAsciiQualifier("US")
                ),
                zhCnId to listOf(
                    HapBundleLoader.KEY_TYPE_LANGUAGES to HapBundleLoaderTest.encodeAsciiQualifier("zh"),
                    HapBundleLoader.KEY_TYPE_REGION to HapBundleLoaderTest.encodeAsciiQualifier("CN")
                ),
                baseId to emptyList(),
                mdpiId to listOf(HapBundleLoader.KEY_TYPE_RESOLUTION to 160),
                xxhdpiId to listOf(HapBundleLoader.KEY_TYPE_RESOLUTION to 480),
                xxxhdpiId to listOf(HapBundleLoader.KEY_TYPE_RESOLUTION to 640),
                darkIconId to listOf(
                    HapBundleLoader.KEY_TYPE_COLORMODE to 0,
                    HapBundleLoader.KEY_TYPE_RESOLUTION to 480
                )
            ),
            strings = listOf(
                Triple(
                    0x01000010,
                    "app_name",
                    listOf(
                        enId to "English App",
                        zhCnId to "中文应用",
                        baseId to "Base App"
                    )
                )
            ),
            media = listOf(
                Triple(
                    0x01000020,
                    "app_icon",
                    listOf(
                        mdpiId to "entry/resources/mdpi/media/app_icon.png",
                        xxhdpiId to "entry/resources/xxhdpi/media/app_icon.png",
                        xxxhdpiId to "entry/resources/xxxhdpi/media/app_icon.png",
                        darkIconId to "entry/resources/dark/media/app_icon.webp"
                    )
                )
            )
        )

        val table = HapBundleLoader.parseResourceIndex(indexBytes)
        assertNotNull(table)
        table!!

        val zhQuery = ResourceQueryConfig(language = "zh", region = "CN", preferredDensity = 480, darkMode = false)
        assertEquals("中文应用", table.resolveByName("app_name", HapBundleLoader.RES_TYPE_STRING, zhQuery))

        val enQuery = ResourceQueryConfig(language = "en", region = "US", preferredDensity = 480, darkMode = false)
        assertEquals("English App", table.resolveByName("app_name", HapBundleLoader.RES_TYPE_STRING, enQuery))

        val frFallbackQuery = ResourceQueryConfig(language = "fr", region = "FR", preferredDensity = 480, darkMode = false)
        assertEquals("Base App", table.resolveByName("app_name", HapBundleLoader.RES_TYPE_STRING, frFallbackQuery))

        // Density selection: 480dpi prefers xxhdpi; 160dpi prefers mdpi
        assertEquals(
            "entry/resources/xxhdpi/media/app_icon.png",
            table.resolveById(0x01000020, enQuery, preferDensity = true)
        )
        val mdpiQuery = ResourceQueryConfig(language = "en", region = "US", preferredDensity = 160, darkMode = false)
        assertEquals(
            "entry/resources/mdpi/media/app_icon.png",
            table.resolveById(0x01000020, mdpiQuery, preferDensity = true)
        )

        // Dark mode prefers dark variant
        val darkQuery = ResourceQueryConfig(language = "en", region = "US", preferredDensity = 480, darkMode = true)
        assertEquals(
            "entry/resources/dark/media/app_icon.webp",
            table.resolveById(0x01000020, darkQuery, preferDensity = true)
        )
    }

    @Test
    fun v1Index_localeAndDensitySelection() {
        val v1Bytes = buildSyntheticV1Index(
            configs = listOf(
                listOf(HapBundleLoader.KEY_TYPE_LANGUAGES to HapBundleLoaderTest.encodeAsciiQualifier("zh")),
                listOf(HapBundleLoader.KEY_TYPE_LANGUAGES to HapBundleLoaderTest.encodeAsciiQualifier("en")),
                emptyList(),
                listOf(HapBundleLoader.KEY_TYPE_RESOLUTION to 480)
            ),
            itemsPerConfig = listOf(
                listOf(Triple(0x01000001, HapBundleLoader.RES_TYPE_STRING, "title" to "标题")),
                listOf(Triple(0x01000001, HapBundleLoader.RES_TYPE_STRING, "title" to "Title")),
                listOf(
                    Triple(0x01000001, HapBundleLoader.RES_TYPE_STRING, "title" to "Default Title"),
                    Triple(0x01000002, HapBundleLoader.RES_TYPE_MEDIA, "logo" to "entry/resources/base/media/logo.png")
                ),
                listOf(Triple(0x01000002, HapBundleLoader.RES_TYPE_MEDIA, "logo" to "entry/resources/xxhdpi/media/logo.webp"))
            )
        )

        val table = HapBundleLoader.parseResourceIndex(v1Bytes)
        assertNotNull(table)
        table!!

        assertEquals(
            "标题",
            table.resolveByName("title", HapBundleLoader.RES_TYPE_STRING, ResourceQueryConfig(language = "zh", region = "CN"))
        )
        assertEquals(
            "Title",
            table.resolveByName("title", HapBundleLoader.RES_TYPE_STRING, ResourceQueryConfig(language = "en", region = "US"))
        )
        assertEquals(
            "entry/resources/xxhdpi/media/logo.webp",
            table.resolveById(0x01000002, ResourceQueryConfig(preferredDensity = 480), preferDensity = true)
        )
    }

    @Test
    fun resourceIndex_corruptBoundsRejectedSafely() {
        // Truncated header
        assertNull(HapBundleLoader.parseResourceIndex(ByteArray(32)))

        // V2 with absurd keyCount (integer overflow / OOB)
        val corruptV2 = ByteArray(140)
        "RestoolV2 6.0".toByteArray().copyInto(corruptV2)
        ByteBuffer.wrap(corruptV2).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(128, 140)
            putInt(132, 0x7FFFFFFF)
            putInt(136, 140)
        }
        assertNull(HapBundleLoader.parseResourceIndex(corruptV2))

        // V2 with dataBlockOffset out of bounds
        val badOffsetV2 = ByteArray(160)
        "RestoolV2 6.0".toByteArray().copyInto(badOffsetV2)
        ByteBuffer.wrap(badOffsetV2).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(128, 160)
            putInt(132, 1)
            putInt(136, 999999)
        }
        assertNull(HapBundleLoader.parseResourceIndex(badOffsetV2))

        // V1 with invalid tag and out-of-bounds idssOffset should not throw
        val corruptV1 = ByteArray(180)
        "Restool 5.1".toByteArray().copyInto(corruptV1)
        ByteBuffer.wrap(corruptV1).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(128, 180)
            putInt(132, 1)
        }
        assertNull(HapBundleLoader.parseResourceIndex(corruptV1))
    }

    @Test
    fun layeredIconDescriptor_andSvgPngWebpResolution() {
        val moduleDir = tempFolder.newFolder("layered_mod")
        File(moduleDir, "resources/base/media").mkdirs()
        File(moduleDir, "resources/base/media/bg.png").writeBytes(byteArrayOf(1, 2, 3))
        File(moduleDir, "resources/base/media/fg.webp").writeBytes(byteArrayOf(4, 5, 6))
        File(moduleDir, "resources/base/media/ability.svg").writeText("<svg/>")
        File(moduleDir, "resources/base/media/layered.json").writeText(
            """{"layered-image":{"background":"${'$'}media:bg","foreground":"${'$'}media:fg"}}"""
        )

        val indexBytes = HapBundleLoaderTest.buildSyntheticV2Index(
            media = listOf(
                Triple(0x01000010, "layered", listOf(0 to "entry/resources/base/media/layered.json")),
                Triple(0x01000011, "bg", listOf(0 to "entry/resources/base/media/bg.png")),
                Triple(0x01000012, "fg", listOf(0 to "entry/resources/base/media/fg.webp")),
                Triple(0x01000013, "ability", listOf(0 to "entry/resources/base/media/ability.svg"))
            )
        )
        File(moduleDir, "resources.index").writeBytes(indexBytes)

        val config = HapBundleLoader().parseModuleJson(
            """
            {
              "app": {
                "bundleName": "com.example.layered",
                "iconId": 16777232,
                "label": "Layered"
              },
              "module": {
                "name": "entry",
                "type": "entry",
                "mainElement": "MainAbility",
                "abilities": [
                  { "name": "MainAbility", "iconId": 16777235, "type": "page", "exported": true }
                ]
              }
            }
            """.trimIndent()
        )

        // Ability icon is SVG; resolveIconInfo resolves it as first candidate
        val abilityIcon = HapBundleLoader.resolveIconInfo(moduleDir, config)
        assertNotNull(abilityIcon)
        assertEquals("resources/base/media/ability.svg", abilityIcon!!.iconPath)
        assertEquals("svg", abilityIcon.extension)

        // App-level layered icon descriptor resolves foreground + background paths
        val appOnlyConfig = config.copy(
            abilities = listOf(config.abilities[0].copy(iconId = 0, icon = ""))
        )
        val layeredInfo = HapBundleLoader.resolveIconInfo(moduleDir, appOnlyConfig)
        assertNotNull(layeredInfo)
        assertEquals("resources/base/media/layered.json", layeredInfo!!.iconPath)
        assertNotNull(layeredInfo.layered)
        assertEquals("resources/base/media/bg.png", layeredInfo.layered!!.backgroundPath)
        assertEquals("resources/base/media/fg.webp", layeredInfo.layered!!.foregroundPath)
    }

    @Test
    fun resfileSubdirsExposedUnderRawfileAsRelativeSymlinks() {
        val moduleDir = tempFolder.newFolder("resfile_module")
        val drawable = File(moduleDir, "resources/resfile/drawable")
        drawable.mkdirs()
        val icon = File(drawable, "like_icon.png")
        icon.writeBytes(byteArrayOf(1, 2, 3))
        File(moduleDir, "resources/rawfile/iconfont").mkdirs()

        HapExtractor.linkResfileIntoRawfile(moduleDir)

        val link = File(moduleDir, "resources/rawfile/drawable")
        assertTrue(java.nio.file.Files.isSymbolicLink(link.toPath()))
        assertEquals("../resfile/drawable", java.nio.file.Files.readSymbolicLink(link.toPath()).toString())
        assertEquals(
            icon.canonicalPath,
            File(link, "like_icon.png").canonicalPath
        )
        // Idempotent: a second pass keeps the existing link.
        HapExtractor.linkResfileIntoRawfile(moduleDir)
        assertEquals("../resfile/drawable", java.nio.file.Files.readSymbolicLink(link.toPath()).toString())

        // A resfile dir without any resfile child is left untouched.
        val plainModule = tempFolder.newFolder("plain_module")
        File(plainModule, "resources/rawfile").mkdirs()
        HapExtractor.linkResfileIntoRawfile(plainModule)
        assertFalse(File(plainModule, "resources/rawfile/drawable").exists())
    }

    @Test
    fun zipSlip_rejectedAcrossLoaderExtractorAndInstaller() {
        val targetDir = tempFolder.newFolder("safe_target")
        try {
            HapBundleLoader.resolveSafeEntryFile(targetDir, "../../etc/passwd")
            fail("Expected Zip Slip exception")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("Zip Slip"))
        }

        try {
            HapBundleLoader.resolveSafeEntryFile(targetDir, "/abs/path.txt")
            fail("Expected Zip Slip exception for absolute path")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("Zip Slip"))
        }

        val evilHap = HapBundleLoaderTest.createZipFile(
            tempFolder.newFile("evil_slip.hap"),
            mapOf(
                "module.json" to """{"app":{"bundleName":"com.evil.app"},"module":{"name":"entry","type":"entry"}}""".toByteArray(),
                "resources/../../pwned.txt" to "pwned".toByteArray()
            )
        )

        // Extractor must reject and leave nothing in target
        val extractOut = File(tempFolder.root, "extract_should_fail")
        try {
            HapExtractor.extractHapArchive(evilHap, extractOut)
            fail("Expected HapExtractor to reject Zip Slip")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("Zip Slip"))
        }
        assertFalse(File(tempFolder.root, "pwned.txt").exists())
        assertFalse(extractOut.exists())

        // Installer must reject
        val filesDir = tempFolder.newFolder("slip_files")
        val installer = HapInstaller(
            baseDir = File(filesDir, "hap"),
            sysDir = File(filesDir, "sys"),
            cacheDir = tempFolder.newFolder("slip_cache"),
            soPatcher = null
        )
        try {
            installer.install(evilHap.absolutePath)
            fail("Expected HapInstaller to reject Zip Slip")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("Zip Slip"))
        }
        assertFalse(File(filesDir, "pwned.txt").exists())
    }

    @Test
    fun atomicInstall_preservesExistingInstallOnFailure_andPopulatesMetadataCache() {
        val filesDir = tempFolder.newFolder("install_files")
        val baseDir = File(filesDir, "hap")
        val sysDir = File(filesDir, "sys")
        val cacheDir = tempFolder.newFolder("install_cache")

        val patchedSos = mutableListOf<String>()
        val installer = HapInstaller(baseDir, sysDir, cacheDir) { soPath ->
            patchedSos.add(File(soPath).name)
            true
        }

        val v1Index = HapBundleLoaderTest.buildSyntheticV2Index(
            strings = listOf(Triple(0x01000000, "app_name", listOf(0 to "GoodApp v1")))
        )
        val goodHap = HapBundleLoaderTest.createZipFile(
            tempFolder.newFile("good_v1.hap"),
            mapOf(
                "module.json" to """
                    {
                      "app": { "bundleName": "com.example.atomic", "label": "${'$'}string:app_name", "versionCode": 1 },
                      "module": { "name": "entry", "type": "entry", "mainElement": "MainAbility", "abilities": [{"name":"MainAbility"}] }
                    }
                """.trimIndent().toByteArray(),
                "ets/modules.abc" to "PANDA_GOOD_V1".toByteArray(),
                "resources.index" to v1Index,
                "libs/arm64-v8a/libentry.so" to byteArrayOf(0x7F, 'E'.code.toByte(), 'L'.code.toByte(), 'F'.code.toByte())
            )
        )

        // Pre-create stale sys preload dir to verify install cleans it
        val staleSys = File(sysDir, "com.example.atomic.entry").apply { mkdirs() }
        File(staleSys, "stale.txt").writeText("old")

        val installed = installer.install(goodHap.absolutePath)
        assertEquals("com.example.atomic", installed.bundleName)
        assertEquals("entry", installed.moduleName)
        assertEquals(listOf("libentry.so"), patchedSos)
        assertFalse("Stale sys preload dir should be cleared", staleSys.exists())
        assertTrue(File(installed.contentDir, HapBundleLoader.META_CACHE_FILE).isFile)
        assertTrue(File(installed.contentDir, "pkgContextInfo.json").isFile)

        // Verify metadata cache serves resolveLabel without re-reading resources.index
        assertEquals("GoodApp v1", HapBundleLoader.resolveLabel(installed.contentDir, installed.moduleConfig))
        val indexFile = File(installed.contentDir, "resources.index")
        val savedSize = indexFile.length()
        val savedMtime = indexFile.lastModified()
        // Corrupt resources.index bytes while preserving size & mtime -> cache hit still returns "GoodApp v1"
        indexFile.writeBytes(ByteArray(savedSize.toInt()))
        indexFile.setLastModified(savedMtime)
        HapBundleLoader.clearMetadataCache() // clear in-memory tier to force sidecar JSON reload!
        assertEquals("GoodApp v1", HapBundleLoader.resolveLabel(installed.contentDir, installed.moduleConfig))

        // Now change index file size -> sidecar stamp invalidates and parses new index
        val v2Index = HapBundleLoaderTest.buildSyntheticV2Index(
            strings = listOf(Triple(0x01000000, "app_name", listOf(0 to "GoodApp v2 Updated")))
        )
        indexFile.writeBytes(v2Index)
        assertEquals("GoodApp v2 Updated", HapBundleLoader.resolveLabel(installed.contentDir, installed.moduleConfig))

        // Attempt broken update (Zip Slip inside same bundleName.entry) -> old v1 install must survive intact!
        val brokenUpdate = HapBundleLoaderTest.createZipFile(
            tempFolder.newFile("broken_v2.hap"),
            mapOf(
                "module.json" to """
                    {
                      "app": { "bundleName": "com.example.atomic", "label": "Broken", "versionCode": 2 },
                      "module": { "name": "entry", "type": "entry" }
                    }
                """.trimIndent().toByteArray(),
                "ets/modules.abc" to "BAD".toByteArray(),
                "../../escape.so" to "evil".toByteArray()
            )
        )
        try {
            installer.install(brokenUpdate.absolutePath)
            fail("Expected broken update to fail")
        } catch (_: HapParseException) {
            // expected
        }
        assertEquals("PANDA_GOOD_V1", File(installed.contentDir, "ets/modules.abc").readText())
        val installedList = installer.getInstalledHaps()
        assertEquals(1, installedList.size)
        assertEquals(1, installedList[0].moduleConfig.versionCode)
    }

    @Test
    fun metadataCache_preservesOtherFieldOnPartialUpdate_andCleansTempFiles() {
        val moduleDir = tempFolder.newFolder("partial_cache_mod")
        File(moduleDir, "resources/base/media").mkdirs()
        File(moduleDir, "resources/base/media/ability.svg").writeText("<svg/>")
        File(moduleDir, "resources/base/media/app_icon.png").writeBytes(byteArrayOf(1, 2, 3, 4))

        val indexBytes = HapBundleLoaderTest.buildSyntheticV2Index(
            strings = listOf(Triple(0x01000001, "app_name", listOf(0 to "Preserved Label"))),
            media = listOf(
                Triple(0x01000002, "ability_svg", listOf(0 to "entry/resources/base/media/ability.svg")),
                Triple(0x01000003, "app_icon", listOf(0 to "entry/resources/base/media/app_icon.png"))
            )
        )
        val indexFile = File(moduleDir, "resources.index").apply { writeBytes(indexBytes) }
        val rawManifest = """
            {
              "app": {
                "bundleName": "com.example.preserve",
                "label": "${'$'}string:app_name",
                "iconId": 16777219
              },
              "module": {
                "name": "entry",
                "type": "entry",
                "mainElement": "MainAbility",
                "abilities": [
                  { "name": "MainAbility", "iconId": 16777218, "type": "page", "exported": true }
                ]
              }
            }
        """.trimIndent()
        File(moduleDir, "module.json").writeText(rawManifest)
        val config = HapBundleLoader().parseModuleJson(rawManifest)

        val fallbackPngIcon = ResolvedIconInfo(
            iconPath = "resources/base/media/app_icon.png",
            extension = "png"
        )
        // Simulate loadHapIcon() caching the fallback decodable PNG icon (skipping ability.svg)
        HapBundleLoader.writeMetadataCache(
            moduleDir = moduleDir,
            config = config,
            resolvedIconOverride = fallbackPngIcon
        )

        // Clear memory cache so resolveLabel() exercises the sidecar -> writeMetadataCache path
        HapBundleLoader.clearMetadataCache()
        // Corrupt resources.index bytes while keeping same size/mtime to prove writeMetadataCache
        // reuses existing resolvedIcon rather than re-resolving or overwriting with ability.svg
        val savedSize = indexFile.length().toInt()
        val savedMtime = indexFile.lastModified()
        indexFile.writeBytes(ByteArray(savedSize))
        indexFile.setLastModified(savedMtime)

        assertEquals("Preserved Label", HapBundleLoader.resolveLabel(moduleDir, config))

        // Verify fallback PNG icon was preserved in both memory & sidecar JSON
        val afterLabelIcon = HapBundleLoader.resolveIconInfo(moduleDir, config)
        assertNotNull(afterLabelIcon)
        assertEquals("resources/base/media/app_icon.png", afterLabelIcon!!.iconPath)

        // Now clear memory cache and update icon override -> label must be preserved without reading corrupt index
        HapBundleLoader.clearMetadataCache()
        HapBundleLoader.writeMetadataCache(
            moduleDir = moduleDir,
            config = config,
            resolvedIconOverride = fallbackPngIcon
        )
        val cached = HapBundleLoader.loadCachedMetadata(moduleDir)
        assertNotNull(cached)
        assertEquals("Preserved Label", cached!!.resolvedLabel)
        assertEquals("resources/base/media/app_icon.png", cached.resolvedIcon?.iconPath)

        // Ensure no leftover .tmp files exist in moduleDir
        val leftoverTmps = moduleDir.listFiles()?.filter { it.name.endsWith(".tmp") }.orEmpty()
        assertTrue("Expected no leftover .tmp files, found: $leftoverTmps", leftoverTmps.isEmpty())
    }

    @Test
    fun installer_normalizesJson5ManifestToStrictJson_andAppInspectResolvesProfileEarly() {
        val json5Manifest = """
            {
              // JSON5 comment should be stripped on install
              "app": {
                "bundleName": "com.example.json5install",
                "versionCode": 7,
                "versionName": "1.0.7",
              },
              "module": {
                "name": "entry",
                "type": "entry",
                "pages": "${'$'}profile:main_pages",
                "abilities": [
                  { "name": "EntryAbility", "type": "page", "exported": true, }
                ],
              },
            }
        """.trimIndent()
        val profileJson = """{"src":["pages/Index","pages/ProfilePage"]}"""
        val hapFile = HapBundleLoaderTest.createZipFile(
            tempFolder.newFile("json5_entry.hap"),
            mapOf(
                "module.json5" to json5Manifest.toByteArray(),
                "resources/base/profile/main_pages.json" to profileJson.toByteArray(),
                "ets/modules.abc" to "PANDA".toByteArray(),
                "assets/huge_trailing.bin" to ByteArray(65536) { 0x5A }
            )
        )

        // Inspect as .app containing that nested .hap with $profile:main_pages
        val appFile = HapBundleLoaderTest.createZipFile(
            tempFolder.newFile("nested_profile.app"),
            mapOf(
                "pack.info" to """{"summary":{"app":{"bundleName":"com.example.json5install","version":{"code":7,"name":"1.0.7"}}}}""".toByteArray(),
                "entry.hap" to hapFile.readBytes()
            )
        )
        val appInfo = HapBundleLoader().inspectAppPackage(appFile.absolutePath, inspectNestedModules = true)
        assertEquals(1, appInfo.entries.size)
        val nestedConfig = appInfo.entries[0].moduleConfig
        assertNotNull(nestedConfig)
        assertEquals(listOf("pages/Index", "pages/ProfilePage"), nestedConfig!!.pages)

        // Install the json5 HAP and verify installed module.json is strict valid JSON
        val filesDir = tempFolder.newFolder("json5_files")
        val installer = HapInstaller(
            baseDir = File(filesDir, "hap"),
            sysDir = File(filesDir, "sys"),
            cacheDir = tempFolder.newFolder("json5_cache"),
            soPatcher = null
        )
        val installed = installer.install(hapFile.absolutePath)
        val installedManifestText = File(installed.contentDir, "module.json").readText()
        assertFalse("Installed module.json should not contain // comments", installedManifestText.contains("// JSON5"))
        // Strict org.json.JSONObject parse must succeed on normalized text
        val strictParsed = org.json.JSONObject(installedManifestText)
        assertEquals("com.example.json5install", strictParsed.getJSONObject("app").getString("bundleName"))
    }

    private fun buildSyntheticV1Index(
        configs: List<List<Pair<Int, Int>>>,
        itemsPerConfig: List<List<Triple<Int, Int, Pair<String, String>>>>
    ): ByteArray {
        val headerAndKeysSize = 136 + configs.sumOf { 12 + it.size * 8 }
        val idssOffsets = IntArray(configs.size)
        val idssBlocks = mutableListOf<ByteArray>()
        var cursor = headerAndKeysSize

        for (ci in configs.indices) {
            idssOffsets[ci] = cursor
            val items = itemsPerConfig[ci]
            val idParamTableSize = 8 + items.size * 8
            val itemOffsets = IntArray(items.size)
            val itemBytesList = mutableListOf<ByteArray>()
            var itemCursor = cursor + idParamTableSize

            for (ii in items.indices) {
                itemOffsets[ii] = itemCursor
                val (resId, resType, nameVal) = items[ii]
                val (name, value) = nameVal
                val valBytes = value.toByteArray(Charsets.UTF_8) + byteArrayOf(0)
                val nameBytes = name.toByteArray(Charsets.UTF_8) + byteArrayOf(0)
                // IdItem: size[4] (excluding 4B size) + resType[4] + id[4] + valLen[2] + val + nameLen[2] + name
                val sizeExclSelf = 8 + 2 + valBytes.size + 2 + nameBytes.size
                val itemOut = ByteArrayOutputStream()
                writeInt32LE(itemOut, sizeExclSelf)
                writeInt32LE(itemOut, resType)
                writeInt32LE(itemOut, resId)
                writeUInt16LE(itemOut, valBytes.size)
                itemOut.write(valBytes)
                writeUInt16LE(itemOut, nameBytes.size)
                itemOut.write(nameBytes)
                val itemBytes = itemOut.toByteArray()
                itemBytesList.add(itemBytes)
                itemCursor += itemBytes.size
            }

            val idssOut = ByteArrayOutputStream()
            idssOut.write("IDSS".toByteArray(Charsets.US_ASCII))
            writeInt32LE(idssOut, items.size)
            for (ii in items.indices) {
                writeInt32LE(idssOut, items[ii].first)
                writeInt32LE(idssOut, itemOffsets[ii])
            }
            for (b in itemBytesList) {
                idssOut.write(b)
            }
            val block = idssOut.toByteArray()
            idssBlocks.add(block)
            cursor += block.size
        }

        val totalLen = cursor
        val out = ByteArrayOutputStream(totalLen)
        val header = ByteArray(136)
        "Restool 5.1.0.008".toByteArray(Charsets.US_ASCII).copyInto(header)
        ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN).apply {
            putInt(128, totalLen)
            putInt(132, configs.size)
        }
        out.write(header)

        for (ci in configs.indices) {
            val params = configs[ci]
            out.write("KEYS".toByteArray(Charsets.US_ASCII))
            writeInt32LE(out, idssOffsets[ci])
            writeInt32LE(out, params.size)
            for ((t, v) in params) {
                writeInt32LE(out, t)
                writeInt32LE(out, v)
            }
        }
        for (block in idssBlocks) {
            out.write(block)
        }
        return out.toByteArray()
    }

    @Test
    fun normalizeRouterMap_fillsCustomDataForEntriesThatOnlyCarryData() {
        val moduleDir = tempFolder.newFolder("routefix")
        val rawfile = File(moduleDir, "resources/rawfile").apply { mkdirs() }
        val profile = File(moduleDir, "resources/base/profile").apply { mkdirs() }
        val original = """{"routerMap":[
            {"name":"app://with_custom","ohmurl":"@normalized:N&&&m/a&",
             "customData":{"name":"A","pageUrl":"app://with_custom"}},
            {"name":"app://with_data","ohmurl":"@normalized:N&&&m/b&",
             "data":{"description":"d"}},
            {"name":"app://bare","ohmurl":"@normalized:N&&&m/c&"}
        ]}"""
        listOf(File(rawfile, "hm_router_map.json"), File(profile, "hm_router_map.json"))
            .forEach { it.writeText(original) }
        val profileBefore = File(profile, "hm_router_map.json").readText()

        HapExtractor.normalizeRouterMap(moduleDir)

        for (file in listOf(File(rawfile, "hm_router_map.json"))) {
            val root = org.json.JSONObject(file.readText())
            val array = root.getJSONArray("routerMap")
            // Existing customData must be left untouched
            val first = array.getJSONObject(0)
            assertEquals("A", first.getJSONObject("customData").getString("name"))
            assertFalse(first.getJSONObject("customData").has("pageUrl") &&
                first.getJSONObject("customData").getString("pageUrl").isEmpty())
            // Entries without customData get a serialized object backfilled
            for (i in 1 until array.length()) {
                val item = array.getJSONObject(i)
                assertTrue(item.has("customData"))
                val custom = item.getJSONObject("customData")
                assertEquals(item.getString("name"), custom.getString("name"))
                assertEquals(item.getString("name"), custom.getString("pageUrl"))
            }
        }
        // data.description from the second entry is carried over
        // The profile copy must be left untouched
        assertEquals(profileBefore, File(profile, "hm_router_map.json").readText())
        val secondText = File(rawfile, "hm_router_map.json").readText()
        val second = org.json.JSONObject(secondText).getJSONArray("routerMap").getJSONObject(1)
        assertEquals("d", second.getJSONObject("customData").getString("description"))
        // Slashes must stay unescaped so pageUrls compare equal as plain text
        assertFalse(secondText.contains("\\/"))
    }

    private fun writeInt32LE(out: ByteArrayOutputStream, v: Int) {
        out.write(v and 0xFF)
        out.write((v ushr 8) and 0xFF)
        out.write((v ushr 16) and 0xFF)
        out.write((v ushr 24) and 0xFF)
    }

    private fun writeUInt16LE(out: ByteArrayOutputStream, v: Int) {
        out.write(v and 0xFF)
        out.write((v ushr 8) and 0xFF)
    }
}
