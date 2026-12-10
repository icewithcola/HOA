package app.hackeris.hoa.logging

import android.content.Context
import android.content.Intent
import android.system.Os
import java.io.File
import java.nio.file.Files

class PrivateLogSettings(
    private val enabledFile: File,
    private val onChanged: () -> Unit = {}
) {
    fun isEnabled(): Boolean = enabledFile.exists()

    fun setEnabled(enabled: Boolean) {
        if (enabled) {
            enabledFile.createNewFile()
        } else {
            Files.deleteIfExists(enabledFile.toPath())
        }
        onChanged()
    }

    companion object {
        const val ACTION_CHANGED = "app.hackeris.hoa.action.PRIVATE_LOG_SETTING_CHANGED"
        private const val FLAG_FILE_NAME = "show_private_logs"

        fun from(context: Context): PrivateLogSettings =
            PrivateLogSettings(flagFile(context)) {
                context.sendBroadcast(Intent(ACTION_CHANGED).setPackage(context.packageName))
            }

        // Native HiLog checks the same file in every HAP process when formatting a message.
        fun initNative(context: Context) {
            Os.setenv("HOA_SHOW_PRIVATE_LOGS_FILE", flagFile(context).absolutePath, true)
        }

        private fun flagFile(context: Context): File = File(context.noBackupFilesDir, FLAG_FILE_NAME)
    }
}
