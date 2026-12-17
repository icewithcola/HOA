package app.hackeris.hoa.platform

import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.content.Context
import android.content.Intent
import android.content.pm.ServiceInfo
import android.os.Build
import android.os.IBinder
import android.os.PowerManager
import android.util.Log
import app.hackeris.hoa.MainActivity
import app.hackeris.hoa.R

/**
 * Foreground Service backing @ohos:resourceschedule.backgroundTaskManager
 * with foregroundServiceType="mediaPlayback".
 */
class HoaBackgroundTaskService : Service() {

    private var wakeLock: PowerManager.WakeLock? = null

    override fun onCreate() {
        super.onCreate()
        ensureChannel()
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        if (intent?.action == ACTION_STOP) {
            HoaBackgroundTaskManager.onServiceStoppedByUser()
            stopSelfCleanly()
            return START_NOT_STICKY
        }

        val bundleName = intent?.getStringExtra(EXTRA_BUNDLE_NAME).orEmpty()
        val modes = intent?.getIntArrayExtra(EXTRA_MODES) ?: intArrayOf(2)
        val notification = buildNotification(bundleName, modes)

        try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                startForeground(
                    NOTIFICATION_ID,
                    notification,
                    ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PLAYBACK
                )
            } else {
                startForeground(NOTIFICATION_ID, notification)
            }
        } catch (e: Throwable) {
            Log.e(TAG, "startForeground failed", e)
            stopSelf()
            return START_NOT_STICKY
        }

        acquireWakeLock()
        Log.i(TAG, "Foreground mediaPlayback service active (bundle=$bundleName, modes=${modes.joinToString()})")
        return START_STICKY
    }

    override fun onDestroy() {
        releaseWakeLock()
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun stopSelfCleanly() {
        releaseWakeLock()
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
            stopForeground(STOP_FOREGROUND_REMOVE)
        } else {
            @Suppress("DEPRECATION")
            stopForeground(true)
        }
        stopSelf()
    }

    private fun acquireWakeLock() {
        try {
            if (wakeLock == null) {
                val pm = getSystemService(Context.POWER_SERVICE) as? PowerManager
                wakeLock = pm?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "HOA:BackgroundAudio")?.apply {
                    setReferenceCounted(false)
                }
            }
            if (wakeLock?.isHeld == false) {
                // 4-hour safety cap
                wakeLock?.acquire(4 * 60 * 60 * 1000L)
            }
        } catch (e: Throwable) {
            Log.w(TAG, "WakeLock acquire failed: ${e.message}")
        }
    }

    private fun releaseWakeLock() {
        try {
            if (wakeLock?.isHeld == true) {
                wakeLock?.release()
            }
        } catch (_: Throwable) {
        }
    }

    private fun ensureChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val nm = getSystemService(NotificationManager::class.java) ?: return
            if (nm.getNotificationChannel(CHANNEL_ID) == null) {
                val channel = NotificationChannel(
                    CHANNEL_ID,
                    "Background Playback",
                    NotificationManager.IMPORTANCE_LOW
                ).apply {
                    description = "Keeps background audio playback active for HarmonyOS apps"
                    setShowBadge(false)
                }
                nm.createNotificationChannel(channel)
            }
        }
    }

    private fun buildNotification(bundleName: String, modes: IntArray): Notification {
        val launchPi = PendingIntent.getActivity(
            this,
            301,
            Intent(this, MainActivity::class.java).apply {
                addFlags(Intent.FLAG_ACTIVITY_NEW_TASK or Intent.FLAG_ACTIVITY_SINGLE_TOP)
            },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )
        val stopPi = PendingIntent.getService(
            this,
            302,
            Intent(this, HoaBackgroundTaskService::class.java).apply { action = ACTION_STOP },
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
        )

        val label = bundleName.substringAfterLast('.').ifBlank { "HOA App" }
        val modeDesc = if (modes.contains(2)) "Audio playback running in background" else "Background task running"

        val b = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Notification.Builder(this, CHANNEL_ID)
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
        }

        return b
            .setSmallIcon(R.mipmap.ic_launcher)
            .setContentTitle(label)
            .setContentText(modeDesc)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .setContentIntent(launchPi)
            .addAction(
                Notification.Action.Builder(
                    android.graphics.drawable.Icon.createWithResource(
                        this, android.R.drawable.ic_menu_close_clear_cancel
                    ),
                    "Stop",
                    stopPi
                ).build()
            )
            .build()
    }

    companion object {
        private const val TAG = "HOA.BgService"
        private const val CHANNEL_ID = "hoa_background_task"
        private const val NOTIFICATION_ID = 4100
        const val ACTION_STOP = "app.hackeris.hoa.bg.ACTION_STOP"
        const val EXTRA_BUNDLE_NAME = "bundleName"
        const val EXTRA_MODES = "modes"
    }
}
