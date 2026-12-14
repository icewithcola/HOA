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
import java.util.zip.CRC32
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream

class HapBundleLoaderTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    private lateinit var testHap: File

    @Before
    fun setUp() {
        HapBundleLoader.clearMetadataCache()
        val resourcePath = javaClass.classLoader
            ?.getResource("test_app.hap")?.path
            ?: throw IllegalStateException("test_app.hap not found in test resources")
        testHap = File(resourcePath)
    }

    @Test
    fun parse_moduleConfig() {
        val bundle = HapBundleLoader().parse(testHap.absolutePath)

        val config = bundle.moduleConfig
        assertEquals("com.example.enjoyarkuix", config.bundleName)
        assertEquals("dynamicHap", config.name)
        assertEquals("feature", config.type)
        assertEquals("DynamicHapAbility", config.mainElement)
        assertEquals("ark12.0.6.0", config.virtualMachine)
        assertEquals(16, config.targetApiVersion)
        assertEquals(16, config.minApiVersion)
        assertEquals(listOf("default"), config.deviceTypes)
    }

    @Test
    fun parse_abilities() {
        val bundle = HapBundleLoader().parse(testHap.absolutePath)

        val abilities = bundle.moduleConfig.abilities
        assertTrue("Should have at least one ability", abilities.isNotEmpty())

        val mainAbility = abilities.first()
        assertEquals("DynamicHapAbility", mainAbility.name)
        assertEquals("page", mainAbility.type)
        assertTrue(mainAbility.exported)
    }

    @Test
    fun parse_pages() {
        val bundle = HapBundleLoader().parse(testHap.absolutePath)

        val pages = bundle.moduleConfig.pages
        assertTrue("Should have at least one page", pages.isNotEmpty())
        assertTrue(pages.any { it.contains("Index") })
    }

    @Test
    fun extract_bytecode() {
        val abc = HapBundleLoader().readEntryBytes(testHap.absolutePath, "ets/modules.abc")
        assertNotNull("Should contain modules.abc", abc)
        abc!!
        assertTrue("modules.abc should not be empty", abc.isNotEmpty())

        // Verify .abc magic header: PANDA
        assertEquals('P'.code.toByte(), abc[0])
        assertEquals('A'.code.toByte(), abc[1])
        assertEquals('N'.code.toByte(), abc[2])
        assertEquals('D'.code.toByte(), abc[3])
        assertEquals('A'.code.toByte(), abc[4])
    }

    @Test
    fun extract_resourceIndex() {
        val indexBytes = HapBundleLoader().readEntryBytes(testHap.absolutePath, "resources.index")
        assertNotNull("resources.index should be present", indexBytes)
        assertTrue("resources.index should not be empty", indexBytes!!.isNotEmpty())
    }

    @Test
    fun extract_resources() {
        val mainPages = HapBundleLoader().readEntryBytes(
            testHap.absolutePath,
            "resources/base/profile/main_pages.json"
        )
        assertNotNull("Should have main_pages.json", mainPages)
        assertTrue(String(mainPages!!, Charsets.UTF_8).contains("Index"))
    }

    @Test
    fun parse_abcBytecodeVersion() {
        val abc = HapBundleLoader().readEntryBytes(testHap.absolutePath, "ets/modules.abc")
        assertNotNull("No modules.abc", abc)
        abc!!

        val major = abc[0x0C].toInt() and 0xFF
        val minor = abc[0x0D].toInt() and 0xFF
        val feature = abc[0x0E].toInt() and 0xFF

        assertEquals(12, major)
        assertEquals(0, minor)
        assertEquals(6, feature)
    }

    @Test
    fun parse_testHap_resourcesIndex_stringsAndMedia() {
        val dir = tempFolder.newFolder("extracted_test_hap")
        val (ok, _) = HapExtractor.extractHapArchive(testHap, dir)
        assertTrue(ok)

        val config = HapBundleLoader().previewConfig(testHap.absolutePath)
        assertEquals("EnjoyArkUIX", HapBundleLoader.resolveLabel(dir, config))
        assertEquals(
            "dynamicHap/resources/base/media/layered_image.json",
            HapBundleLoader.resolveMediaPathById(dir, 83886090)
        )
        assertEquals(
            "dynamicHap/resources/base/profile/main_pages.json",
            HapBundleLoader.resolveResourceRef(dir, "\$profile:main_pages")
        )
    }

    @Test
    fun parse_invalidHap_throwsDescriptiveException() {
        val badFile = tempFolder.newFile("invalid.hap")
        badFile.writeText("not a zip file")

        try {
            HapBundleLoader().parse(badFile.absolutePath)
            fail("Expected HapParseException")
        } catch (e: HapParseException) {
            assertTrue(
                "Expected descriptive malformed ZIP message, got: ${e.message}",
                e.message?.contains("Malformed") == true || e.message?.contains("ZIP") == true
            )
        }

        val emptyFile = tempFolder.newFile("empty.hap")
        try {
            HapBundleLoader().parse(emptyFile.absolutePath)
            fail("Expected HapParseException")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("empty"))
        }

        // Truncated ZIP archive
        val validBytes = testHap.readBytes()
        val truncated = tempFolder.newFile("truncated.hap")
        truncated.writeBytes(validBytes.copyOfRange(0, validBytes.size / 2))
        try {
            HapBundleLoader().parse(truncated.absolutePath)
            fail("Expected HapParseException for truncated ZIP")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("Malformed") || e.message!!.contains("truncated"))
        }
    }

    @Test(expected = HapParseException::class)
    fun parse_hapWithoutModuleJson_throwsException() {
        val tmpFile = tempFolder.newFile("no_module.hap")
        ZipOutputStream(tmpFile.outputStream()).use { zos ->
            zos.putNextEntry(ZipEntry("dummy.txt"))
            zos.write("hello".toByteArray())
            zos.closeEntry()
        }

        HapBundleLoader().parse(tmpFile.absolutePath)
    }

    @Test
    fun parse_stageModuleJson5_hsp_skills_extensions_dependencies() {
        val json5 = """
            {
              // Stage module.json5 with comments and trailing commas
              "app": {
                "bundleName": "com.example.stageapp",
                "vendor": "acme",
                "versionCode": 42,
                "versionName": "2.1.0",
                "bundleType": "shared",
                "compileSdkVersion": "6.0.0.47",
                "targetAPIVersion": 16,
                "minAPIVersion": 14,
                "label": "${'$'}string:app_name",
                "icon": "${'$'}media:app_icon",
                "iconId": 16777217,
              },
              "module": {
                "name": "libraryShared",
                "type": "shared",
                "deviceTypes": ["phone", "tablet",],
                "deliveryWithInstall": true,
                "installationFree": false,
                "pages": ["pages/SharedIndex"],
                "abilities": [
                  {
                    "name": "ServiceWorkerAbility",
                    "type": "service",
                    "exported": false,
                  },
                  {
                    "name": "LauncherAbility",
                    "srcEntry": "./ets/LauncherAbility.ets",
                    "type": "page",
                    "exported": true,
                    "skills": [
                      {
                        "entities": ["entity.system.home"],
                        "actions": ["action.system.home", "ohos.want.action.home"],
                      }
                    ],
                  },
                ],
                "extensionAbilities": [
                  {
                    "name": "FormExt",
                    "type": "form",
                    "srcEntry": "./ets/FormExt.ets",
                    "exported": true,
                  }
                ],
                "dependencies": [
                  {
                    "bundleName": "com.example.stageapp",
                    "moduleName": "coreHsp",
                    "versionCode": 100,
                  }
                ],
                "requestPermissions": [
                  { "name": "ohos.permission.INTERNET" },
                ],
              },
            }
        """.trimIndent()

        val hap = createZipFile(
            tempFolder.newFile("shared.hsp"),
            mapOf("module.json5" to json5.toByteArray())
        )
        val config = HapBundleLoader().previewConfig(hap.absolutePath)
        assertEquals("com.example.stageapp", config.bundleName)
        assertEquals("shared", config.type)
        assertEquals("shared", config.bundleType)
        assertTrue(config.isSharedLibrary)
        assertFalse(config.isFaModel)
        assertEquals(14, config.minApiVersion)
        assertEquals(16, config.targetApiVersion)
        assertEquals(listOf("phone", "tablet"), config.deviceTypes)
        assertEquals("LauncherAbility", config.resolveMainAbilityName())
        assertTrue(config.abilities[1].isLauncher)
        assertFalse(config.abilities[0].isLauncher)
        assertEquals(1, config.extensionAbilities.size)
        assertEquals("FormExt", config.extensionAbilities[0].name)
        assertEquals("form", config.extensionAbilities[0].type)
        assertEquals(1, config.dependencies.size)
        assertEquals("coreHsp", config.dependencies[0].moduleName)
        assertEquals(100, config.dependencies[0].versionCode)
        assertEquals(listOf("ohos.permission.INTERNET"), config.requestPermissions)
    }

    @Test
    fun parse_faConfigJson_extractsAllFields() {
        val configJson = """
            {
              "app": {
                "bundleName": "com.example.faapp",
                "vendor": "faVendor",
                "version": {
                  "code": 105,
                  "name": "1.0.5"
                },
                "apiVersion": {
                  "compatible": 8,
                  "target": 9,
                  "releaseType": "Release"
                }
              },
              "module": {
                "package": "com.example.faapp.entry",
                "name": ".MyApplication",
                "mainAbility": "MainAbility",
                "deviceType": ["phone", "tv"],
                "distro": {
                  "deliveryWithInstall": true,
                  "moduleName": "entry",
                  "moduleType": "entry",
                  "installationFree": false
                },
                "abilities": [
                  {
                    "name": "MainAbility",
                    "type": "page",
                    "visible": true,
                    "label": "FA Demo App",
                    "icon": "${'$'}media:icon",
                    "skills": [
                      {
                        "entities": ["entity.system.home"],
                        "actions": ["action.system.home"]
                      }
                    ]
                  }
                ],
                "js": [
                  {
                    "pages": ["pages/index/index", "pages/detail/detail"],
                    "name": "default"
                  }
                ],
                "reqPermissions": [
                  { "name": "ohos.permission.VIBRATE" }
                ]
              }
            }
        """.trimIndent()

        val hap = createZipFile(
            tempFolder.newFile("fa_entry.hap"),
            mapOf("config.json" to configJson.toByteArray())
        )
        val bundle = HapBundleLoader().parse(hap.absolutePath)
        val cfg = bundle.moduleConfig
        assertTrue(cfg.isFaModel)
        assertEquals("fa", cfg.modelType)
        assertEquals("com.example.faapp", cfg.bundleName)
        assertEquals("entry", cfg.name)
        assertEquals("entry", cfg.type)
        assertEquals(105, cfg.versionCode)
        assertEquals("1.0.5", cfg.versionName)
        assertEquals(8, cfg.minApiVersion)
        assertEquals(9, cfg.targetApiVersion)
        assertEquals("Release", cfg.apiReleaseType)
        assertEquals("MainAbility", cfg.mainElement)
        assertEquals("MainAbility", cfg.resolveMainAbilityName())
        assertEquals("FA Demo App", cfg.label)
        assertEquals(listOf("phone", "tv"), cfg.deviceTypes)
        assertEquals(listOf("pages/index/index", "pages/detail/detail"), cfg.pages)
        assertEquals(listOf("ohos.permission.VIBRATE"), cfg.requestPermissions)
        assertTrue(cfg.abilities[0].exported)
        assertTrue(cfg.abilities[0].isLauncher)
    }

    @Test
    fun appPackage_multiHapAndHsp_inspectUnwrapAndInstallOrder() {
        val packInfo = """
            {
              "summary": {
                "app": {
                  "bundleName": "com.example.multibundle",
                  "bundleType": "app",
                  "version": { "code": 200, "name": "2.0.0" }
                },
                "modules": [
                  { "name": "entry", "type": "entry", "deviceType": ["phone"] },
                  { "name": "featureA", "type": "feature", "deviceType": ["phone"] },
                  { "name": "sharedCore", "type": "shared", "deviceType": ["phone"] }
                ]
              },
              "packages": [
                { "name": "featureA-default.hap", "moduleType": "feature" },
                { "name": "entry-default.hap", "moduleType": "entry" },
                { "name": "sharedCore-default.hsp", "moduleType": "shared" }
              ]
            }
        """.trimIndent()

        // Omit app.bundleName in module.json to test pack.info fallback
        val hspBytes = createZipBytes(
            mapOf(
                "module.json" to """{"module":{"name":"sharedCore","type":"shared","deviceTypes":["phone"]}}""".toByteArray(),
                "ets/modules.abc" to "PANDA_HSP".toByteArray()
            )
        )
        val entryBytes = createZipBytes(
            mapOf(
                "module.json" to """{"module":{"name":"entry","type":"entry","mainElement":"EntryAbility","abilities":[{"name":"EntryAbility","type":"page","exported":true}]}}""".toByteArray(),
                "ets/modules.abc" to "PANDA_ENTRY".toByteArray()
            )
        )
        val featureBytes = createZipBytes(
            mapOf(
                "module.json" to """{"module":{"name":"featureA","type":"feature","mainElement":"FeatAbility","abilities":[{"name":"FeatAbility","type":"page","exported":true}]}}""".toByteArray(),
                "ets/modules.abc" to "PANDA_FEAT".toByteArray()
            )
        )

        val appFile = createZipFile(
            tempFolder.newFile("multi.app"),
            mapOf(
                "pack.info" to packInfo.toByteArray(),
                "featureA-default.hap" to featureBytes,
                "entry-default.hap" to entryBytes,
                "sharedCore-default.hsp" to hspBytes
            )
        )

        val loader = HapBundleLoader()
        assertTrue(loader.isAppPackage(appFile.absolutePath))
        assertFalse(loader.isAppPackage(testHap.absolutePath))

        val info = loader.inspectAppPackage(appFile.absolutePath, inspectNestedModules = true)
        assertNotNull(info.packInfo)
        assertEquals("com.example.multibundle", info.packInfo!!.bundleName)
        assertEquals(200, info.packInfo!!.versionCode)
        assertEquals(3, info.entries.size)
        // Expected dependency order: HSP first, then entry, then feature
        assertEquals("sharedCore-default.hsp", info.entries[0].entryName)
        assertTrue(info.entries[0].isHsp)
        assertEquals("com.example.multibundle", info.entries[0].moduleConfig!!.bundleName)
        assertEquals("entry-default.hap", info.entries[1].entryName)
        assertEquals("featureA-default.hap", info.entries[2].entryName)

        // unwrapSingleHap must refuse multi-HAP .app
        try {
            loader.unwrapSingleHap(appFile.absolutePath)
            fail("Expected HapParseException for multi-HAP .app")
        } catch (e: HapParseException) {
            assertTrue(e.message!!.contains("2 HAPs"))
        }

        // Install entire .app bundle via HapInstaller
        val filesDir = tempFolder.newFolder("app_install_root")
        val installer = HapInstaller(
            baseDir = File(filesDir, "hap"),
            sysDir = File(filesDir, "sys"),
            cacheDir = tempFolder.newFolder("cache"),
            soPatcher = null
        )
        val installedList = installer.installPackage(appFile.absolutePath)
        assertEquals(3, installedList.size)
        assertEquals("sharedCore", installedList[0].moduleName)
        assertEquals("entry", installedList[1].moduleName)
        assertEquals("featureA", installedList[2].moduleName)
        assertEquals(3, installer.getInstalledHaps().size)
    }

    @Test
    fun benchmark_randomAccessPreviewAndIconVsSequentialScan() {
        // Build a synthetic ~24 MB HAP with a large stored payload before module.json and icon
        val bigHap = tempFolder.newFile("large_synthetic.hap")
        val payload = ByteArray(4 * 1024 * 1024) { (it and 0xFF).toByte() }
        val crc = CRC32().apply { update(payload) }.value

        val resIndex = buildSyntheticV2Index(
            strings = listOf(Triple(0x01000000, "app_name", listOf(0 to "BigApp"))),
            media = listOf(Triple(0x01000001, "app_icon", listOf(0 to "entry/resources/base/media/app_icon.png"))),
            configs = listOf(0 to emptyList())
        )
        val moduleJson = """
            {
              "app": {
                "bundleName": "com.example.big",
                "label": "${'$'}string:app_name",
                "icon": "${'$'}media:app_icon",
                "iconId": 16777217,
                "versionCode": 1,
                "versionName": "1.0.0"
              },
              "module": {
                "name": "entry",
                "type": "entry",
                "mainElement": "MainAbility",
                "abilities": [{ "name": "MainAbility", "type": "page", "exported": true }]
              }
            }
        """.trimIndent().toByteArray()
        val fakePng = byteArrayOf(0x89.toByte(), 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 1, 2, 3, 4)

        ZipOutputStream(bigHap.outputStream().buffered(65536)).use { zos ->
            // Place 6 x 4MB STORED blobs (24 MB total) BEFORE metadata entries
            for (i in 0 until 6) {
                val entry = ZipEntry("assets/chunk_$i.bin").apply {
                    method = ZipEntry.STORED
                    size = payload.size.toLong()
                    compressedSize = payload.size.toLong()
                    this.crc = crc
                }
                zos.putNextEntry(entry)
                zos.write(payload)
                zos.closeEntry()
            }
            zos.putNextEntry(ZipEntry("resources/base/media/app_icon.png"))
            zos.write(fakePng)
            zos.closeEntry()

            zos.putNextEntry(ZipEntry("resources.index"))
            zos.write(resIndex)
            zos.closeEntry()

            zos.putNextEntry(ZipEntry("module.json"))
            zos.write(moduleJson)
            zos.closeEntry()
        }

        val loader = HapBundleLoader()
        // Warmup JIT once
        loader.previewConfig(bigHap.absolutePath)

        val t0 = System.nanoTime()
        val config = loader.previewConfig(bigHap.absolutePath)
        val icon = loader.extractIconFromArchive(bigHap.absolutePath)
        val randomAccessMs = (System.nanoTime() - t0) / 1_000_000.0

        assertEquals("com.example.big", config.bundleName)
        assertNotNull(icon)
        assertEquals("resources/base/media/app_icon.png", icon!!.first)
        assertArrayEquals(fakePng, icon.second)

        // O(1) central-directory lookup on a 24MB HAP must complete rapidly (generous 500ms CI budget)
        assertTrue(
            "Expected O(1) previewConfig + extractIconFromArchive < 500ms, took ${randomAccessMs}ms",
            randomAccessMs < 500.0
        )
    }

    companion object {
        fun createZipBytes(entries: Map<String, ByteArray>): ByteArray {
            val baos = ByteArrayOutputStream()
            ZipOutputStream(baos).use { zos ->
                for ((name, bytes) in entries) {
                    zos.putNextEntry(ZipEntry(name))
                    zos.write(bytes)
                    zos.closeEntry()
                }
            }
            return baos.toByteArray()
        }

        fun createZipFile(target: File, entries: Map<String, ByteArray>): File {
            target.writeBytes(createZipBytes(entries))
            return target
        }

        fun encodeAsciiQualifier(text: String): Int {
            val b = text.toByteArray(Charsets.US_ASCII)
            var result = 0
            for (i in 0 until minOf(4, b.size)) {
                result = result or ((b[i].toInt() and 0xFF) shl (24 - i * 8))
            }
            return result
        }

        /**
         * Builds a valid RestoolV2 binary resources.index byte array for unit tests.
         */
        fun buildSyntheticV2Index(
            strings: List<Triple<Int, String, List<Pair<Int, String>>>> = emptyList(),
            media: List<Triple<Int, String, List<Pair<Int, String>>>> = emptyList(),
            configs: List<Pair<Int, List<Pair<Int, Int>>>> = listOf(0 to emptyList())
        ): ByteArray {
            val keysOut = ByteArrayOutputStream()
            for ((cfgId, params) in configs) {
                keysOut.write("KEYS".toByteArray(Charsets.US_ASCII))
                writeInt32LE(keysOut, cfgId)
                writeInt32LE(keysOut, params.size)
                for ((t, v) in params) {
                    writeInt32LE(keysOut, t)
                    writeInt32LE(keysOut, v)
                }
            }
            val keysBytes = keysOut.toByteArray()

            val typeBuckets = mutableListOf<Pair<Int, List<Triple<Int, String, List<Pair<Int, String>>>>>>()
            if (strings.isNotEmpty()) typeBuckets.add(HapBundleLoader.RES_TYPE_STRING to strings)
            if (media.isNotEmpty()) typeBuckets.add(HapBundleLoader.RES_TYPE_MEDIA to media)
            val totalIds = strings.size + media.size

            // Calculate size of IDSS section so we know dataBlockOffset
            var idssBodySize = 16 // IDSS[4] + len[4] + typeCount[4] + idCount[4]
            for ((_, items) in typeBuckets) {
                idssBodySize += 12 // resType[4] + len[4] + count[4]
                for ((_, name, _) in items) {
                    idssBodySize += 12 + name.toByteArray(Charsets.UTF_8).size + 1
                }
            }

            val dataBlockOffset = 140 + keysBytes.size + idssBodySize

            // Build DATA section: DATA[12] + all ResInfo + data pool
            var resInfosSize = 0
            val allItems = typeBuckets.flatMap { it.second }
            for ((_, _, variants) in allItems) {
                resInfosSize += 12 + variants.size * 8
            }

            val poolStartOffset = dataBlockOffset + 12 + resInfosSize
            val poolOut = ByteArrayOutputStream()
            val resInfoOut = ByteArrayOutputStream()
            val resInfoOffsetById = HashMap<Int, Int>()

            var curResInfoOffset = dataBlockOffset + 12
            for ((resId, _, variants) in allItems) {
                resInfoOffsetById[resId] = curResInfoOffset
                val entryLen = 12 + variants.size * 8
                writeInt32LE(resInfoOut, resId)
                writeInt32LE(resInfoOut, entryLen)
                writeInt32LE(resInfoOut, variants.size)
                for ((cfgId, value) in variants) {
                    val dataOffset = poolStartOffset + poolOut.size()
                    writeInt32LE(resInfoOut, cfgId)
                    writeInt32LE(resInfoOut, dataOffset)
                    val valBytes = value.toByteArray(Charsets.UTF_8) + byteArrayOf(0)
                    writeUInt16LE(poolOut, valBytes.size)
                    poolOut.write(valBytes)
                }
                curResInfoOffset += entryLen
            }

            val dataBytes = ByteArrayOutputStream().apply {
                write("DATA".toByteArray(Charsets.US_ASCII))
                writeInt32LE(this, 12 + resInfoOut.size() + poolOut.size())
                writeInt32LE(this, totalIds)
                write(resInfoOut.toByteArray())
                write(poolOut.toByteArray())
            }.toByteArray()

            // Build IDSS section
            val idssOut = ByteArrayOutputStream()
            idssOut.write("IDSS".toByteArray(Charsets.US_ASCII))
            writeInt32LE(idssOut, idssBodySize)
            writeInt32LE(idssOut, typeBuckets.size)
            writeInt32LE(idssOut, totalIds)
            for ((resType, items) in typeBuckets) {
                val typeBuf = ByteArrayOutputStream()
                for ((resId, name, _) in items) {
                    val nameBytes = name.toByteArray(Charsets.UTF_8) + byteArrayOf(0)
                    writeInt32LE(typeBuf, resId)
                    writeInt32LE(typeBuf, resInfoOffsetById[resId]!!)
                    writeInt32LE(typeBuf, nameBytes.size)
                    typeBuf.write(nameBytes)
                }
                writeInt32LE(idssOut, resType)
                writeInt32LE(idssOut, 12 + typeBuf.size())
                writeInt32LE(idssOut, items.size)
                idssOut.write(typeBuf.toByteArray())
            }

            val totalLen = dataBlockOffset + dataBytes.size
            val header = ByteArray(140)
            val verBytes = "RestoolV2 6.0.0.1".toByteArray(Charsets.US_ASCII)
            System.arraycopy(verBytes, 0, header, 0, verBytes.size)
            ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN).apply {
                putInt(128, totalLen)
                putInt(132, configs.size)
                putInt(136, dataBlockOffset)
            }

            return ByteArrayOutputStream(totalLen).apply {
                write(header)
                write(keysBytes)
                write(idssOut.toByteArray())
                write(dataBytes)
            }.toByteArray()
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
}
