package app.hackeris.hoa.platform

import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.Binder
import android.util.Log
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.net.URI

/**
 * Real Android URI permission + file access persistence for @ohos:fileshare.
 */
object HoaFileShareManager {
    private const val TAG = "HOA.FileShare"
    private const val STORE_FILE = "hoa_fileshare_policies.json"
    private const val READ_MODE = 1
    private const val WRITE_MODE = 2

    private data class PolicyEntry(
        val uri: String,
        var persistedMask: Int,
        var activeMask: Int
    )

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
        val policies = args.optJSONArray(0)
            ?: throw HoaPlatformException(401, "policies array expected")
        return when (method) {
            "persistPermission" -> {
                persistPermission(policies)
                null
            }
            "revokePermission" -> {
                revokePermission(policies)
                null
            }
            "activatePermission" -> {
                activatePermission(policies)
                null
            }
            "deactivatePermission" -> {
                deactivatePermission(policies)
                null
            }
            "checkPersistentPermission" -> checkPersistentPermission(policies)
            else -> throw HoaPlatformException(401, "Unsupported fileshare method: $method")
        }
    }

    fun persistPermission(policies: JSONArray) {
        synchronized(lock) {
            val map = loadStoreLocked()
            for (i in 0 until policies.length()) {
                val item = policies.optJSONObject(i) ?: continue
                val uri = item.optString("uri", "")
                val mode = item.optInt("operationMode", READ_MODE)
                validatePolicy(uri, mode)
                applyAndroidUriPermission(uri, mode, take = true)
                val existing = map[uri]
                if (existing == null) {
                    map[uri] = PolicyEntry(uri, mode, mode)
                } else {
                    existing.persistedMask = existing.persistedMask or mode
                    existing.activeMask = existing.activeMask or mode
                }
            }
            saveStoreLocked(map)
        }
    }

    fun revokePermission(policies: JSONArray) {
        synchronized(lock) {
            val map = loadStoreLocked()
            for (i in 0 until policies.length()) {
                val item = policies.optJSONObject(i) ?: continue
                val uri = item.optString("uri", "")
                val mode = item.optInt("operationMode", READ_MODE)
                validatePolicy(uri, mode)
                applyAndroidUriPermission(uri, mode, take = false)
                val existing = map[uri] ?: continue
                existing.persistedMask = existing.persistedMask and mode.inv()
                existing.activeMask = existing.activeMask and mode.inv()
                if (existing.persistedMask == 0 && existing.activeMask == 0) {
                    map.remove(uri)
                }
            }
            saveStoreLocked(map)
        }
    }

    fun activatePermission(policies: JSONArray) {
        synchronized(lock) {
            val map = loadStoreLocked()
            for (i in 0 until policies.length()) {
                val item = policies.optJSONObject(i) ?: continue
                val uri = item.optString("uri", "")
                val mode = item.optInt("operationMode", READ_MODE)
                validatePolicy(uri, mode)
                if (uri.startsWith("content://")) {
                    // Refresh persistable check if available; ignore if already readable.
                    if (!checkContentUriAccess(uri, mode)) {
                        applyAndroidUriPermission(uri, mode, take = true)
                    }
                }
                val existing = map[uri]
                if (existing == null) {
                    map[uri] = PolicyEntry(uri, mode, mode)
                } else {
                    existing.activeMask = existing.activeMask or mode
                }
            }
            saveStoreLocked(map)
        }
    }

    fun deactivatePermission(policies: JSONArray) {
        synchronized(lock) {
            val map = loadStoreLocked()
            for (i in 0 until policies.length()) {
                val item = policies.optJSONObject(i) ?: continue
                val uri = item.optString("uri", "")
                val mode = item.optInt("operationMode", READ_MODE)
                validatePolicy(uri, mode)
                map[uri]?.let {
                    it.activeMask = it.activeMask and mode.inv()
                }
            }
            saveStoreLocked(map)
        }
    }

    fun checkPersistentPermission(policies: JSONArray): JSONArray {
        val out = JSONArray()
        synchronized(lock) {
            val map = loadStoreLocked()
            for (i in 0 until policies.length()) {
                val item = policies.optJSONObject(i)
                if (item == null) {
                    out.put(false)
                    continue
                }
                val uri = item.optString("uri", "")
                val mode = item.optInt("operationMode", READ_MODE)
                if (uri.isBlank() || (mode and (READ_MODE or WRITE_MODE)) == 0) {
                    out.put(false)
                    continue
                }
                val entry = map[uri]
                val persisted = entry != null && (entry.persistedMask and mode) == mode
                val accessible = if (uri.startsWith("content://")) {
                    checkContentUriAccess(uri, mode) || persisted
                } else {
                    checkFilePathAccess(uri, mode) && (persisted || isWithinAppSandbox(uri))
                }
                out.put(accessible)
            }
        }
        return out
    }

    internal fun resolveLocalPath(uriOrPath: String): String? {
        if (uriOrPath.isBlank() || uriOrPath.startsWith("content://")) return null
        if (!uriOrPath.contains("://")) return uriOrPath
        return try {
            val parsed = URI(uriOrPath)
            val p = parsed.path
            if (!p.isNullOrEmpty()) p else null
        } catch (_: Throwable) {
            uriOrPath.removePrefix("file://").let {
                val idx = it.indexOf('/')
                if (idx >= 0) it.substring(idx) else it
            }
        }
    }

    private fun validatePolicy(uri: String, mode: Int) {
        if (uri.isBlank()) {
            throw HoaPlatformException(401, "Policy uri must not be empty")
        }
        if ((mode and (READ_MODE or WRITE_MODE)) == 0) {
            throw HoaPlatformException(401, "Invalid operationMode: $mode")
        }
    }

    private fun applyAndroidUriPermission(uri: String, mode: Int, take: Boolean) {
        val ctx = appContext ?: return
        if (!uri.startsWith("content://")) return
        var flags = 0
        if ((mode and READ_MODE) != 0) flags = flags or Intent.FLAG_GRANT_READ_URI_PERMISSION
        if ((mode and WRITE_MODE) != 0) flags = flags or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        if (flags == 0) return
        try {
            val parsed = Uri.parse(uri)
            if (take) {
                ctx.contentResolver.takePersistableUriPermission(parsed, flags)
            } else {
                ctx.contentResolver.releasePersistableUriPermission(parsed, flags)
            }
        } catch (e: SecurityException) {
            Log.d(TAG, "take/releasePersistableUriPermission($uri) skipped: ${e.message}")
        } catch (e: Throwable) {
            Log.d(TAG, "URI permission op failed for $uri: ${e.message}")
        }
    }

    private fun checkContentUriAccess(uri: String, mode: Int): Boolean {
        val ctx = appContext ?: return false
        return try {
            val parsed = Uri.parse(uri)
            val persisted = ctx.contentResolver.persistedUriPermissions.any { perm ->
                perm.uri == parsed &&
                    ((mode and READ_MODE) == 0 || perm.isReadPermission) &&
                    ((mode and WRITE_MODE) == 0 || perm.isWritePermission)
            }
            if (persisted) return true
            var flags = 0
            if ((mode and READ_MODE) != 0) flags = flags or Intent.FLAG_GRANT_READ_URI_PERMISSION
            if ((mode and WRITE_MODE) != 0) flags = flags or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
            ctx.checkUriPermission(
                parsed,
                Binder.getCallingPid(),
                Binder.getCallingUid(),
                flags
            ) == PackageManager.PERMISSION_GRANTED
        } catch (_: Throwable) {
            false
        }
    }

    private fun checkFilePathAccess(uri: String, mode: Int): Boolean {
        val path = resolveLocalPath(uri) ?: return false
        val file = File(path)
        if (!file.exists()) {
            // If file doesn't exist yet, check parent directory writability for write mode or existence for read
            val parent = file.parentFile
            return (mode and WRITE_MODE) != 0 && parent != null && parent.exists() && parent.canWrite()
        }
        if ((mode and READ_MODE) != 0 && !file.canRead()) return false
        if ((mode and WRITE_MODE) != 0 && !file.canWrite()) return false
        return true
    }

    private fun isWithinAppSandbox(uri: String): Boolean {
        val ctx = appContext ?: return false
        val path = resolveLocalPath(uri) ?: return false
        val dataDir = ctx.filesDir.parentFile?.absolutePath ?: return false
        return path.startsWith(dataDir)
    }

    private fun storeFile(): File? {
        val dir = storeDir ?: return null
        if (!dir.exists()) dir.mkdirs()
        return File(dir, STORE_FILE)
    }

    private fun loadStoreLocked(): MutableMap<String, PolicyEntry> {
        val map = LinkedHashMap<String, PolicyEntry>()
        val f = storeFile() ?: return map
        if (!f.isFile) return map
        return try {
            val arr = JSONArray(f.readText())
            for (i in 0 until arr.length()) {
                val obj = arr.optJSONObject(i) ?: continue
                val uri = obj.optString("uri", "")
                if (uri.isNotEmpty()) {
                    map[uri] = PolicyEntry(
                        uri = uri,
                        persistedMask = obj.optInt("persistedMask", 0),
                        activeMask = obj.optInt("activeMask", 0)
                    )
                }
            }
            map
        } catch (_: Throwable) {
            map
        }
    }

    private fun saveStoreLocked(map: Map<String, PolicyEntry>) {
        val f = storeFile() ?: return
        val arr = JSONArray()
        for (e in map.values) {
            arr.put(JSONObject().apply {
                put("uri", e.uri)
                put("persistedMask", e.persistedMask)
                put("activeMask", e.activeMask)
            })
        }
        val tmp = File(f.parentFile, "$STORE_FILE.tmp")
        tmp.writeText(arr.toString())
        tmp.renameTo(f)
    }
}
