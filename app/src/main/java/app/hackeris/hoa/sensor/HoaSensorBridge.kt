package app.hackeris.hoa.sensor

import android.content.Context
import android.hardware.Sensor
import android.hardware.SensorEvent
import android.hardware.SensorEventListener
import android.hardware.SensorManager
import android.os.Handler
import android.os.HandlerThread
import android.util.Log
import java.io.File

/**
 * Runs inside each HAP worker process (:hap*) to connect Android's hardware
 * [SensorManager] with `libohsensor.so` (via JNI) and locate the shared memory
 * file written by [SensorControlService].
 */
object HoaSensorBridge : SensorEventListener {

    private const val TAG = "HOA.SensorBridge"

    private val lock = Any()
    private var initialized = false
    private var sensorManager: SensorManager? = null
    private var sensorThread: HandlerThread? = null
    private var sensorHandler: Handler? = null
    private var accelSensor: Sensor? = null
    private var gyroSensor: Sensor? = null
    private var accelRegistered = false
    private var gyroRegistered = false

    fun init(context: Context) {
        synchronized(lock) {
            if (initialized) return
            initialized = true
        }

        val shmFile = File(context.filesDir, SHM_FILE_NAME)
        try {
            nativeInit(shmFile.absolutePath)
            nativeBindBridge(this)
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "libohsensor JNI init failed", e)
            return
        }

        val sm = context.getSystemService(Context.SENSOR_SERVICE) as? SensorManager
        sensorManager = sm

        val accel = sm?.getDefaultSensor(Sensor.TYPE_ACCELEROMETER)
        val gyro = sm?.getDefaultSensor(Sensor.TYPE_GYROSCOPE)
        accelSensor = accel
        gyroSensor = gyro

        pushMeta(HoaSensorType.ACCELEROMETER.id, accel)
        pushMeta(HoaSensorType.GYROSCOPE.id, gyro)
        Log.i(TAG, "Initialized (shm=${shmFile.absolutePath}, accel=${accel != null}, gyro=${gyro != null})")
    }

    private fun pushMeta(ohosType: Int, sensor: Sensor?) {
        if (sensor != null) {
            val minNs = sensor.minDelay.toLong().coerceAtLeast(1000L) * 1000L
            val maxNs = (sensor.maxDelay.toLong() * 1000L).coerceAtLeast(1_000_000_000L)
            nativeUpdateSensorMeta(
                ohosType,
                sensor.name ?: "",
                sensor.vendor ?: "",
                sensor.maximumRange,
                sensor.resolution,
                sensor.power,
                minNs,
                maxNs,
                true
            )
        } else {
            nativeUpdateSensorMeta(ohosType, "", "", 0f, 0f, -1f, 0L, 0L, false)
        }
    }

    private fun ensureHandler(): Handler {
        var h = sensorHandler
        if (h == null) {
            val thread = HandlerThread("hoa-hw-sensor").apply { start() }
            sensorThread = thread
            h = Handler(thread.looper)
            sensorHandler = h
        }
        return h
    }

    /**
     * Invoked from `sensor_jni.c` when active native subscription count or
     * minimum sampling period changes for [sensorType].
     */
    fun onNativeSubscriptionChanged(sensorType: Int, active: Boolean, samplingPeriodUs: Int) {
        synchronized(lock) {
            val sm = sensorManager ?: return
            val periodUs = samplingPeriodUs.coerceAtLeast(1000)
            when (sensorType) {
                HoaSensorType.ACCELEROMETER.id -> {
                    val s = accelSensor ?: return
                    if (accelRegistered) {
                        sm.unregisterListener(this, s)
                        accelRegistered = false
                    }
                    if (active) {
                        accelRegistered = sm.registerListener(this, s, periodUs, ensureHandler())
                    }
                }
                HoaSensorType.GYROSCOPE.id -> {
                    val s = gyroSensor ?: return
                    if (gyroRegistered) {
                        sm.unregisterListener(this, s)
                        gyroRegistered = false
                    }
                    if (active) {
                        gyroRegistered = sm.registerListener(this, s, periodUs, ensureHandler())
                    }
                }
            }
        }
    }

    override fun onSensorChanged(event: SensorEvent?) {
        if (event == null || event.values.size < 3) return
        val ohosType = when (event.sensor.type) {
            Sensor.TYPE_ACCELEROMETER -> HoaSensorType.ACCELEROMETER.id
            Sensor.TYPE_GYROSCOPE -> HoaSensorType.GYROSCOPE.id
            else -> return
        }
        val acc = event.accuracy.coerceIn(0, 3)
        nativeOnHardwareSample(ohosType, event.values, acc, event.timestamp)
    }

    override fun onAccuracyChanged(sensor: Sensor?, accuracy: Int) {
        // Accuracy is delivered alongside subsequent onSensorChanged events.
    }

    @JvmStatic
    private external fun nativeInit(shmPath: String)

    @JvmStatic
    private external fun nativeBindBridge(bridge: HoaSensorBridge)

    @JvmStatic
    private external fun nativeUpdateSensorMeta(
        sensorType: Int,
        name: String,
        vendor: String,
        maxRange: Float,
        resolution: Float,
        power: Float,
        minSamplingNs: Long,
        maxSamplingNs: Long,
        hwAvailable: Boolean
    )

    @JvmStatic
    private external fun nativeOnHardwareSample(
        sensorType: Int,
        data: FloatArray,
        accuracy: Int,
        timestampNs: Long
    )
}
