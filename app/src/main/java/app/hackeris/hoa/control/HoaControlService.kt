package app.hackeris.hoa.control

import app.hackeris.hoa.debug.AndroidDebugControlBackend
import app.hackeris.hoa.debug.DebugCommandHandler
import app.hackeris.hoa.deviceinfo.DeviceInfoCommandHandler
import app.hackeris.hoa.deviceinfo.DeviceInfoStateStore
import app.hackeris.hoa.sensor.SensorCommandHandler
import app.hackeris.hoa.sensor.SensorStateStore
import app.hackeris.hoa.sensor.SHM_FILE_NAME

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

class HoaControlService : Service() {

    private var store: SensorStateStore? = null
    private var vibratorStore: VibratorStateStore? = null
    private var deviceStore: DeviceInfoStateStore? = null
    private var server: HoaControlServer? = null
    private var currentPort: Int = DEFAULT_CONTROL_PORT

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
            prefs.getInt(KEY_PORT, DEFAULT_CONTROL_PORT)
        }

        val targetPort = if (port in 1024..65535) port else DEFAULT_CONTROL_PORT
        if (server != null && currentPort != targetPort) {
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
        if (server == null) {
            val device = deviceStore ?: DeviceInfoStateStore(
                File(filesDir, app.hackeris.hoa.deviceinfo.SHM_FILE_NAME)
            ).also { deviceStore = it }
            val sensors = SensorCommandHandler(
                store = store!!,
                vibratorStore = vibratorStore!!,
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
            )
            server = HoaControlServer(
                sensors, DeviceInfoCommandHandler(device),
                HapCommandHandler(AndroidHapControlBackend(applicationContext)),
                DebugCommandHandler(AndroidDebugControlBackend(applicationContext)),
                File(cacheDir, "hap_control_uploads"), currentPort
            ).also {
                try {
                    it.start()
                } catch (e: Exception) {
                    Log.e(TAG, "Failed to start HOA control on port $currentPort", e)
                    it.stop()
                    stopSelf(startId)
                    return START_NOT_STICKY
                }
            }
        }

        return START_STICKY
    }

    override fun onDestroy() {
        server?.stop()
        server = null
        deviceStore?.close()
        deviceStore = null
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
                "HOA Control Service",
                NotificationManager.IMPORTANCE_LOW
            ).apply {
                description = "HOA REST API"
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
                .setContentTitle("HOA Control")
                .setContentText("Port $currentPort — HTTP")
                .setSmallIcon(R.mipmap.ic_launcher)
                .setContentIntent(pendingIntent)
                .setOngoing(true)
                .build()
        } else {
            @Suppress("DEPRECATION")
            Notification.Builder(this)
                .setContentTitle("HOA Control")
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
        private const val TAG = "HOA.Control.Service"
    }
}
