package app.hackeris.hoa.control

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Intent
import android.os.Build
import android.os.IBinder
import android.util.Log
import app.hackeris.hoa.MainActivity
import app.hackeris.hoa.R
import java.io.File

/**
 * Android Foreground Service hosting [HapControlServer] so external agents and
 * tools can install, launch, inspect, stop, and uninstall HAPs over TCP/HTTP.
 */
class HapControlService : Service() {

    private var server: HapControlServer? = null
    private var currentPort: Int = DEFAULT_HAP_CONTROL_PORT

    override fun onCreate() {
        super.onCreate()
        createNotificationChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        val prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
        val extraPort = intent?.getIntExtra(EXTRA_PORT, -1) ?: -1
        val port = if (extraPort in 1024..65535) {
            prefs.edit().putInt(KEY_PORT, extraPort).apply()
            extraPort
        } else {
            prefs.getInt(KEY_PORT, DEFAULT_HAP_CONTROL_PORT)
        }

        val targetPort = if (port in 1024..65535) port else DEFAULT_HAP_CONTROL_PORT
        if (server != null && server?.isRunning() == true && currentPort != targetPort) {
            server?.stop()
            server = null
        }
        currentPort = targetPort

        startForeground(NOTIFICATION_ID, buildNotification())

        if (server == null || server?.isRunning() == false) {
            val backend = AndroidHapControlBackend(applicationContext)
            val uploadTempDir = File(cacheDir, "hap_control_uploads")
            server = HapControlServer(
                backend = backend,
                tempDir = uploadTempDir,
                port = currentPort,
                logger = { msg -> Log.i(TAG, msg) }
            ).also {
                try {
                    it.start()
                } catch (e: Exception) {
                    Log.e(TAG, "Failed to start HapControlServer on port $currentPort", e)
                }
            }
        }

        return START_STICKY
    }

    override fun onDestroy() {
        server?.stop()
        server = null
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "HAP Control Service",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "External TCP/HTTP control server for installing and launching HAPs"
                setShowBadge(false)
            }
            val nm = getSystemService(NotificationManager::class.java)
            nm.createNotificationChannel(channel)
        }
    }

    private fun buildNotification(): Notification {
        val pendingIntent = PendingIntent.getActivity(
            this,
            0,
            Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, CHANNEL_ID)
                .setContentTitle("HAP Control")
                .setContentText("Port $currentPort — ${server?.clientCount() ?: 0} clients")
                .setSmallIcon(R.mipmap.ic_launcher)
                .setContentIntent(pendingIntent)
                .setOngoing(true)
                .build()
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
                .setContentTitle("HAP Control")
                .setContentText("Port $currentPort — listening")
                .setSmallIcon(R.mipmap.ic_launcher)
                .setContentIntent(pendingIntent)
                .setOngoing(true)
                .build()
        }
    }

    companion object {
        const val PREFS_NAME = "hoa_prefs"
        const val KEY_PORT = "hap_control_port"
        const val EXTRA_PORT = "port"
        private const val CHANNEL_ID = "hoa_hap_control"
        private const val NOTIFICATION_ID = 2003
        private const val TAG = "HOA.HapControl.Service"
    }
}
