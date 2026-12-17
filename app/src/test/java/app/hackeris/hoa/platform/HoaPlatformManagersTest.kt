package app.hackeris.hoa.platform

import org.json.JSONArray
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.io.File
import java.util.Base64

class HoaPlatformManagersTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    @Test
    fun assetStore_addQueryOverwriteAndRemove() {
        val dir = tempFolder.newFolder("asset")
        HoaAssetStore.initForTest(dir)

        val alias = Base64.getEncoder().encodeToString("bili_cookie".toByteArray())
        val secret1 = Base64.getEncoder().encodeToString("SESSDATA=abc123".toByteArray())
        val secret2 = Base64.getEncoder().encodeToString("SESSDATA=xyz999".toByteArray())

        val addAttrs = JSONObject().apply {
            put(0x20000002.toString(), alias)
            put(0x20000001.toString(), secret1)
            put(0x08000009.toString(), 1) // THROW_ERROR
        }
        HoaAssetStore.add(addAttrs)

        // Duplicate without OVERWRITE must throw 24000003
        try {
            HoaAssetStore.add(addAttrs)
            fail("Expected DUPLICATED exception")
        } catch (e: HoaPlatformException) {
            assertEquals(24000003, e.code)
        }

        // Query returns decrypted secret
        val query = JSONObject().apply {
            put(0x20000002.toString(), alias)
            put(0x08000008.toString(), 0) // ALL
        }
        val res1 = HoaAssetStore.query(query)
        assertEquals(1, res1.length())
        assertEquals(secret1, res1.getJSONObject(0).getString(0x20000001.toString()))

        // Overwrite works
        val overwriteAttrs = JSONObject().apply {
            put(0x20000002.toString(), alias)
            put(0x20000001.toString(), secret2)
            put(0x08000009.toString(), 0) // OVERWRITE
        }
        HoaAssetStore.add(overwriteAttrs)
        val res2 = HoaAssetStore.query(query)
        assertEquals(secret2, res2.getJSONObject(0).getString(0x20000001.toString()))

        // Remove and verify 24000002 NOT_FOUND
        HoaAssetStore.remove(JSONObject().apply { put(0x20000002.toString(), alias) })
        try {
            HoaAssetStore.query(query)
            fail("Expected NOT_FOUND exception")
        } catch (e: HoaPlatformException) {
            assertEquals(24000002, e.code)
        }
    }

    @Test
    fun fileShare_persistsAndChecksRealFilePermissions() {
        val dir = tempFolder.newFolder("fileshare")
        HoaFileShareManager.initForTest(dir)

        val audioFile = File(dir, "track.flac").apply { writeText("FLAC") }
        val fileUri = "file://docs${audioFile.absolutePath}"
        val policies = JSONArray().put(JSONObject().apply {
            put("uri", fileUri)
            put("operationMode", 1)
        })

        // Before persist: not persisted
        assertFalse(HoaFileShareManager.checkPersistentPermission(policies).getBoolean(0))

        HoaFileShareManager.persistPermission(policies)
        assertTrue(HoaFileShareManager.checkPersistentPermission(policies).getBoolean(0))

        HoaFileShareManager.revokePermission(policies)
        assertFalse(HoaFileShareManager.checkPersistentPermission(policies).getBoolean(0))
    }

    @Test
    fun workScheduler_persistsAndCancelsWork() {
        val dir = tempFolder.newFolder("work")
        HoaWorkSchedulerManager.initForTest(dir)

        val work = JSONObject().apply {
            put("workId", 42)
            put("bundleName", "com.sc.neriplayer")
            put("abilityName", "SyncWorkSchedulerAbility")
            put("networkType", 2)
            put("isRepeat", true)
            put("repeatCycleTime", 3_600_000L)
        }
        HoaWorkSchedulerManager.startWork(work)

        val all = HoaWorkSchedulerManager.obtainAllWorks()
        assertEquals(1, all.length())
        assertEquals(42, all.getJSONObject(0).getInt("workId"))

        val status = HoaWorkSchedulerManager.getWorkStatus(42)
        assertEquals("SyncWorkSchedulerAbility", status.getString("abilityName"))

        HoaWorkSchedulerManager.stopWork(work, needCancel = true)
        assertEquals(0, HoaWorkSchedulerManager.obtainAllWorks().length())
    }

    @Test
    fun textProcessor_segmentsWordsAndExtractsEntities() {
        val segs = HoaTextProcessor.getWordSegment("周杰伦《晴天》2003")
        val words = (0 until segs.length()).map { segs.getJSONObject(it).getString("word") }
        assertTrue(words.contains("晴天"))
        assertTrue(words.contains("2003"))

        val ents = HoaTextProcessor.getEntity(
            "Listen to 《晴天》 by Jay Chou at https://music.example.com",
            JSONObject().apply { put("entityTypes", JSONArray().put("name").put("url")) }
        )
        val texts = (0 until ents.length()).map { ents.getJSONObject(it).getString("text") }
        assertTrue(texts.contains("晴天"))
        assertTrue(texts.contains("Jay Chou"))
        assertTrue(texts.contains("https://music.example.com"))
    }

    @Test
    fun faultLogger_scansAndFiltersLogFiles() {
        val logDir = tempFolder.newFolder("logs")
        File(logDir, "hoa_20261217.log").writeText(
            "12-17 10:00:00 I/HOA: boot ok\n" +
                "12-17 10:00:01 E/JSERROR: Uncaught TypeError: bad\n" +
                "12-17 10:00:02 E/Native: Fatal signal 11 (SIGSEGV)\n"
        )
        HoaFaultLogger.initForTest(listOf(logDir))

        val jsOnly = HoaFaultLogger.queryFaultLogs(3)
        assertEquals(1, jsOnly.length())
        assertEquals(3, jsOnly.getJSONObject(0).getInt("type"))

        val cppOnly = HoaFaultLogger.queryFaultLogs(2)
        assertEquals(1, cppOnly.length())
        assertEquals(2, cppOnly.getJSONObject(0).getInt("type"))
    }
}
