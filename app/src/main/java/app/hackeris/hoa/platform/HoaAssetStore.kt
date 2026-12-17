package app.hackeris.hoa.platform

import android.content.Context
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyProperties
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.security.KeyStore
import java.security.MessageDigest
import java.util.Base64
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec
import javax.crypto.spec.SecretKeySpec

/**
 * Persistent AES-GCM encrypted asset store for @ohos:security.asset.
 *
 * Uses AndroidKeyStore when initialized with an Android Context, with a local
 * AES key fallback for host unit tests.
 */
object HoaAssetStore {
    private const val TAG = "HOA.AssetStore"
    private const val STORE_FILE = "hoa_asset_store.json"
    private const val KEY_ALIAS = "hoa_asset_master_v1"
    private const val GCM_TAG_BITS = 128

    private const val ERR_INVALID_ARGUMENT = 401
    private const val ERR_NOT_FOUND = 24000002
    private const val ERR_DUPLICATED = 24000003
    private const val ERR_CRYPTO_ERROR = 24000009

    // Standard OHOS Tag constants (matching napi_security_asset.c)
    private const val TAG_SECRET = 0x20000001
    private const val TAG_ALIAS = 0x20000002
    private const val TAG_LABEL = 0x20000003
    private const val TAG_DATA_LABEL_NORMAL_1 = 0x20000030
    private const val TAG_DATA_LABEL_NORMAL_2 = 0x20000031
    private const val TAG_DATA_LABEL_NORMAL_3 = 0x20000032
    private const val TAG_DATA_LABEL_NORMAL_4 = 0x20000033
    private const val TAG_ACCESSIBILITY = 0x08000001
    private const val TAG_RETURN_TYPE = 0x08000008
    private const val TAG_CONFLICT_RESOLUTION = 0x08000009

    private const val CONFLICT_OVERWRITE = 0
    private const val RETURN_ALL = 0

    private val lock = Any()

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var storeDir: File? = null

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        appContext = ctx
        storeDir = ctx.filesDir
    }

    internal fun initForTest(dir: File) {
        appContext = null
        storeDir = dir
    }

    fun handle(method: String, args: JSONArray): Any? {
        val attrs = args.optJSONObject(0)
            ?: throw HoaPlatformException(ERR_INVALID_ARGUMENT, "Attribute map expected")
        return when (method) {
            "add" -> {
                add(attrs)
                null
            }
            "query" -> query(attrs)
            "remove" -> {
                remove(attrs)
                null
            }
            "update" -> {
                val updateAttrs = args.optJSONObject(1)
                    ?: throw HoaPlatformException(ERR_INVALID_ARGUMENT, "AttributesToUpdate map expected")
                update(attrs, updateAttrs)
                null
            }
            else -> throw HoaPlatformException(ERR_INVALID_ARGUMENT, "Unsupported asset method: $method")
        }
    }

    fun add(attrs: JSONObject) {
        val aliasB64 = attrs.optString(TAG_ALIAS.toString(), "")
        val secretB64 = attrs.optString(TAG_SECRET.toString(), "")
        if (aliasB64.isEmpty() || secretB64.isEmpty()) {
            throw HoaPlatformException(ERR_INVALID_ARGUMENT, "ALIAS and SECRET are required")
        }
        val secretBytes = decodeB64(secretB64)
            ?: throw HoaPlatformException(ERR_INVALID_ARGUMENT, "Invalid SECRET bytes")
        val conflict = attrs.optInt(TAG_CONFLICT_RESOLUTION.toString(), 1) // default THROW_ERROR

        val encPayload = encrypt(secretBytes)
        val stored = JSONObject(attrs.toString()).apply {
            remove(TAG_SECRET.toString())
            remove(TAG_CONFLICT_RESOLUTION.toString())
            remove(TAG_RETURN_TYPE.toString())
            put("_encIv", encPayload.first)
            put("_encCipher", encPayload.second)
            put("_updatedAt", System.currentTimeMillis())
        }

        synchronized(lock) {
            val entries = loadStoreLocked()
            val idx = entries.indexOfFirst { it.optString(TAG_ALIAS.toString(), "") == aliasB64 }
            if (idx >= 0) {
                if (conflict != CONFLICT_OVERWRITE) {
                    throw HoaPlatformException(ERR_DUPLICATED, "Asset alias already exists")
                }
                entries[idx] = stored
            } else {
                entries.add(stored)
            }
            saveStoreLocked(entries)
        }
    }

    fun query(queryObj: JSONObject): JSONArray {
        val returnType = queryObj.optInt(TAG_RETURN_TYPE.toString(), RETURN_ALL)
        val matches = synchronized(lock) {
            loadStoreLocked().filter { entry -> matchesFilter(entry, queryObj) }
        }
        if (matches.isEmpty()) {
            throw HoaPlatformException(ERR_NOT_FOUND, "Asset not found")
        }
        val out = JSONArray()
        for (entry in matches) {
            val item = JSONObject()
            val keys = entry.keys()
            while (keys.hasNext()) {
                val k = keys.next()
                if (!k.startsWith("_")) {
                    item.put(k, entry.get(k))
                }
            }
            if (returnType == RETURN_ALL) {
                val iv = entry.optString("_encIv", "")
                val ct = entry.optString("_encCipher", "")
                val plain = decrypt(iv, ct)
                item.put(TAG_SECRET.toString(), encodeB64(plain))
            }
            out.put(item)
        }
        return out
    }

    fun remove(queryObj: JSONObject) {
        synchronized(lock) {
            val entries = loadStoreLocked()
            val before = entries.size
            val remaining = entries.filterNot { entry -> matchesFilter(entry, queryObj) }
            if (remaining.size == before) {
                throw HoaPlatformException(ERR_NOT_FOUND, "Asset not found")
            }
            saveStoreLocked(remaining)
        }
    }

    fun update(queryObj: JSONObject, attrsToUpdate: JSONObject) {
        synchronized(lock) {
            val entries = loadStoreLocked()
            var updated = 0
            for (entry in entries) {
                if (!matchesFilter(entry, queryObj)) continue
                val keys = attrsToUpdate.keys()
                while (keys.hasNext()) {
                    val k = keys.next()
                    if (k == TAG_SECRET.toString()) {
                        val plain = decodeB64(attrsToUpdate.optString(k, ""))
                            ?: throw HoaPlatformException(ERR_INVALID_ARGUMENT, "Invalid SECRET bytes")
                        val enc = encrypt(plain)
                        entry.put("_encIv", enc.first)
                        entry.put("_encCipher", enc.second)
                    } else if (!k.startsWith("_")) {
                        entry.put(k, attrsToUpdate.get(k))
                    }
                }
                entry.put("_updatedAt", System.currentTimeMillis())
                updated++
            }
            if (updated == 0) {
                throw HoaPlatformException(ERR_NOT_FOUND, "Asset not found")
            }
            saveStoreLocked(entries)
        }
    }

    private fun matchesFilter(entry: JSONObject, filter: JSONObject): Boolean {
        val keys = filter.keys()
        while (keys.hasNext()) {
            val k = keys.next()
            if (k == TAG_RETURN_TYPE.toString() ||
                k == TAG_CONFLICT_RESOLUTION.toString() ||
                k.startsWith("_")
            ) {
                continue
            }
            if (!entry.has(k)) return false
            if (entry.optString(k, "") != filter.optString(k, "")) return false
        }
        return true
    }

    private fun getOrCreateKey(): SecretKey {
        if (appContext != null) {
            try {
                val ks = KeyStore.getInstance("AndroidKeyStore").apply { load(null) }
                val existing = ks.getKey(KEY_ALIAS, null) as? SecretKey
                if (existing != null) return existing
                val kg = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore")
                kg.init(
                    KeyGenParameterSpec.Builder(
                        KEY_ALIAS,
                        KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT
                    )
                        .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
                        .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
                        .setKeySize(256)
                        .build()
                )
                return kg.generateKey()
            } catch (e: Throwable) {
                Log.w(TAG, "AndroidKeyStore unavailable, using derived fallback key: ${e.message}")
            }
        }
        val seed = (storeDir?.absolutePath ?: "hoa-test") + ":hoa_asset_fallback_v1"
        val hash = MessageDigest.getInstance("SHA-256").digest(seed.toByteArray(Charsets.UTF_8))
        return SecretKeySpec(hash, "AES")
    }

    private fun encrypt(plain: ByteArray): Pair<String, String> {
        return try {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.ENCRYPT_MODE, getOrCreateKey())
            val ct = cipher.doFinal(plain)
            Pair(encodeB64(cipher.iv), encodeB64(ct))
        } catch (e: Throwable) {
            throw HoaPlatformException(ERR_CRYPTO_ERROR, "Encrypt failed: ${e.message}")
        }
    }

    private fun decrypt(ivB64: String, ctB64: String): ByteArray {
        val iv = decodeB64(ivB64) ?: throw HoaPlatformException(ERR_CRYPTO_ERROR, "Corrupt IV")
        val ct = decodeB64(ctB64) ?: throw HoaPlatformException(ERR_CRYPTO_ERROR, "Corrupt ciphertext")
        return try {
            val cipher = Cipher.getInstance("AES/GCM/NoPadding")
            cipher.init(Cipher.DECRYPT_MODE, getOrCreateKey(), GCMParameterSpec(GCM_TAG_BITS, iv))
            cipher.doFinal(ct)
        } catch (e: Throwable) {
            throw HoaPlatformException(ERR_CRYPTO_ERROR, "Decrypt failed: ${e.message}")
        }
    }

    private fun encodeB64(bytes: ByteArray): String = Base64.getEncoder().encodeToString(bytes)

    private fun decodeB64(s: String): ByteArray? = try {
        Base64.getDecoder().decode(s)
    } catch (_: Throwable) {
        null
    }

    private fun storeFile(): File? {
        val dir = storeDir ?: return null
        if (!dir.exists()) dir.mkdirs()
        return File(dir, STORE_FILE)
    }

    private fun loadStoreLocked(): MutableList<JSONObject> {
        val out = ArrayList<JSONObject>()
        val f = storeFile() ?: return out
        if (!f.isFile) return out
        return try {
            val arr = JSONArray(f.readText())
            for (i in 0 until arr.length()) {
                arr.optJSONObject(i)?.let { out.add(it) }
            }
            out
        } catch (_: Throwable) {
            out
        }
    }

    private fun saveStoreLocked(entries: List<JSONObject>) {
        val f = storeFile() ?: return
        val arr = JSONArray()
        for (e in entries) arr.put(e)
        val tmp = File(f.parentFile, "$STORE_FILE.tmp")
        tmp.writeText(arr.toString())
        tmp.renameTo(f)
    }
}
