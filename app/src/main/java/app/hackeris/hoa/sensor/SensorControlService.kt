package app.hackeris.hoa.sensor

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
import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.vibrator.ACTION_VIBRATOR_SETTING_CHANGED
import app.hackeris.hoa.vibrator.EXTRA_VIBRATOR_PASSTHROUGH_ENABLED
import app.hackeris.hoa.vibrator.HoaVibratorBridge
import app.hackeris.hoa.vibrator.PREF_KEY_VIBRATOR_PASSTHROUGH
import app.hackeris.hoa.vibrator.VIBRATOR_STATE_FILE_NAME
import app.hackeris.hoa.vibrator.VibratorStateStore
import java.io.File

/**
 * Android Foreground Service hosting [SensorControlServer] so external tools
 * can read/override HOA sensor values and control/inspect vibrator state over TCP/HTTP.
 */
class SensorControlService : Service() {

    private var store: SensorStateStore? = null
    private var vibratorStore: VibratorStateStore? = null
    private var server: SensorControlServer? = null
    private var currentPort: Int = DEFAULT_SENSOR_PORT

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
            prefs.getInt(KEY_PORT, DEFAULT_SENSOR_PORT)
        }

        val targetPort = if (port in 1024..65535) port else DEFAULT_SENSOR_PORT
        if (server != null && server?.isRunning() == true && currentPort != targetPort) {
            server?.stop()
            server = null
        }
        currentPort = targetPort

        startForeground(NOTIFICATION_ID, buildNotification())

        if (store == null) {
            store = SensorStateStore(File(filesDir, SHM_FILE_NAME))
        }
        if (vibratorStore == null) {
            vibratorStore = VibratorStateStore(File(filesDir, VIBRATOR_STATE_FILE_NAME))
        }
        if (server == null || server?.isRunning() == false) {
            val activeStore = store!!
            val activeVibratorStore = vibratorStore!!
            server = SensorControlServer(
                store = activeStore,
                port = currentPort,
                logger = { msg -> Log.i(TAG, msg) },
                vibratorStore = activeVibratorStore,
                onVibratorSettingChanged = { enabled ->
                    getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
                        .edit()
                        .putBoolean(PREF_KEY_VIBRATOR_PASSTHROUGH, enabled)
                        .apply()
                    if (!enabled) {
                        HoaVibratorBridge.cancelHardwareOnly(applicationContext)
                    }
                    val broadcast = Intent(ACTION_VIBRATOR_SETTING_CHANGED)
                        .setPackage(packageName)
                        .putExtra(EXTRA_VIBRATOR_PASSTHROUGH_ENABLED, enabled)
                    sendBroadcast(broadcast)
                },
                privateLogSettings = PrivateLogSettings.from(applicationContext)
            ).also {
                try {
                    it.start()
                } catch (e: Exception) {
                    Log.e(TAG, "Failed to start SensorControlServer on port $currentPort", e)
                }
            }
        }

        return START_STICKY
    }

    override fun onDestroy() {
        server?.stop()
        server = null
        store?.close()
        store = null
        vibratorStore = null
        super.onDestroy()
    }

    override fun onBind(intent: Intent?): IBinder? = null

    private fun createNotificationChannel() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            val channel = NotificationChannel(
                CHANNEL_ID,
                "Sensor Control Service",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "External TCP/HTTP control server for HOA virtual sensors"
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
                .setContentTitle("Sensor Control")
                .setContentText("Port $currentPort — ${server?.clientCount() ?: 0} clients")
                .setSmallIcon(R.mipmap.ic_launcher)
                .setContentIntent(pendingIntent)
                .setOngoing(true)
                .build()
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
                .setContentTitle("Sensor Control")
                .setContentText("Port $currentPort — listening")
                .setSmallIcon(R.mipmap.ic_launcher)
                .setContentIntent(pendingIntent)
                .setOngoing(true)
                .build()
        }
    }

    companion object {
        const val PREFS_NAME = "hoa_prefs"
        const val KEY_PORT = "sensor_port"
        const val EXTRA_PORT = "port"
        private const val CHANNEL_ID = "hoa_sensor"
        private const val NOTIFICATION_ID = 2002
        private const val TAG = "HOA.Sensor.Service"
    }
}
