package app.hackeris.hoa

import android.app.AlertDialog
import android.content.Context
import android.content.Intent
import android.net.Uri
import app.hackeris.hoa.logging.LogWriter
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.time.Instant
import java.time.LocalDate
import java.time.ZoneOffset

object UpdateChecker {

    private const val TAG = "HOA.UpdateChecker"
    private const val RELEASES_URL = "https://api.github.com/repos/icewithcola/HOA/releases/latest"
    private const val DOWNLOAD_URL = "https://github.com/icewithcola/HOA/releases/latest"

    sealed class Result {
        data class UpdateAvailable(val date: String) : Result()
        object UpToDate : Result()
        data class Error(val message: String) : Result()
    }

    fun check(context: Context, onResult: (Result) -> Unit) {
        Thread {
            val result: Result = try {
                val info = context.packageManager.getPackageInfo(context.packageName, 0)
                @Suppress("DEPRECATION")
                val localCode = info.versionCode
                val localName = info.versionName

                val latest = fetchLatestRelease()
                LogWriter.i(TAG, "Local: $localName (code=$localCode), latest: ${latest.name} (code=${latest.versionCode})")
                if (latest.isNewerThan(localCode, localName)) {
                    Result.UpdateAvailable(latest.date?.toString() ?: latest.name)
                } else {
                    Result.UpToDate
                }
            } catch (e: Exception) {
                LogWriter.w(TAG, "Update check failed", e)
                Result.Error(e.message ?: "Unknown error")
            }

            android.os.Handler(context.mainLooper).post {
                onResult(result)
            }
        }.start()
    }

    fun showResult(context: Context, result: Result) {
        when (result) {
            is Result.UpdateAvailable -> {
                AlertDialog.Builder(context)
                    .setTitle(context.getString(R.string.update_dialog_title))
                    .setMessage(context.getString(R.string.update_dialog_msg, result.date))
                    .setPositiveButton(context.getString(R.string.update_dialog_go)) { _, _ ->
                        context.startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(DOWNLOAD_URL)))
                    }
                    .setNegativeButton(android.R.string.cancel, null)
                    .show()
            }
            is Result.UpToDate -> {
                AlertDialog.Builder(context)
                    .setTitle(context.getString(R.string.update_dialog_title))
                    .setMessage(context.getString(R.string.update_dialog_uptodate))
                    .setPositiveButton(android.R.string.ok, null)
                    .show()
            }
            is Result.Error -> {
                android.widget.Toast.makeText(
                    context,
                    context.getString(R.string.update_check_failed, result.message),
                    android.widget.Toast.LENGTH_LONG
                ).show()
            }
        }
    }

    internal data class ReleaseInfo(
        val name: String,
        val versionCode: Int?,
        val date: LocalDate?
    ) {
        fun isNewerThan(localCode: Int, localName: String?): Boolean {
            versionCode?.let { return it > localCode }
            val parts = requireNotNull(localName).split(".")
            val localDate = LocalDate.of(2000 + parts[0].toInt(), parts[1].toInt(), parts[2].toInt())
            return requireNotNull(date) { "Missing release date" }.isAfter(localDate)
        }
    }

    private fun fetchLatestRelease(): ReleaseInfo {
        val conn = URL(RELEASES_URL).openConnection() as HttpURLConnection
        try {
            conn.connectTimeout = 5000
            conn.readTimeout = 5000
            conn.setRequestProperty("Accept", "application/vnd.github+json")
            conn.setRequestProperty("User-Agent", "HOA-UpdateChecker")
            val status = conn.responseCode
            check(status == HttpURLConnection.HTTP_OK) { "GitHub API returned HTTP $status" }
            return conn.inputStream.bufferedReader().use { parseRelease(it.readText()) }
        } finally {
            conn.disconnect()
        }
    }

    internal fun parseRelease(body: String): ReleaseInfo {
        val obj = JSONObject(body)
        val tag = obj.getString("tag_name")
        val name = if (obj.isNull("name")) tag else obj.getString("name").ifBlank { tag }
        val code = parseVersionCode(name) ?: parseVersionCode(tag)
        val timestamp = if (obj.isNull("published_at")) "created_at" else "published_at"
        // Build versions use UTC+8 regardless of the device time zone.
        val date = if (obj.isNull(timestamp)) null else
            Instant.parse(obj.getString(timestamp)).atOffset(ZoneOffset.ofHours(8)).toLocalDate()
        return ReleaseInfo(name, code, date)
    }

    // New releases encode seconds of day with five digits; older tags use 1..999.
    internal fun parseVersionCode(versionName: String): Int? {
        return try {
            val version = Regex("""^(?:HOA |v)?(\d{2})\.(\d{1,2})\.(\d{1,2})\.(\d+)(?: \(\d{4}-\d{2}-\d{2}\))?$""")
                .matchEntire(versionName) ?: return null
            val (year, month, day, build) = version.destructured
            val date = LocalDate.of(2000 + year.toInt(), month.toInt(), day.toInt())
            val number = build.toInt()
            if (build.length == 5 && number in 0..86399) {
                val timestamp = date.atStartOfDay().plusSeconds(number.toLong())
                    .toEpochSecond(ZoneOffset.ofHours(8))
                Math.toIntExact(1_000_000_000L + timestamp - 1_577_836_800L)
            } else if (build.length <= 3 && number in 1..999) {
                year.toInt() * 10000000 + month.toInt() * 100000 + day.toInt() * 1000 + number
            } else {
                null
            }
        } catch (_: Exception) {
            null
        }
    }
}
