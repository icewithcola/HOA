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

    private var accelWanted = false
    private var accelPeriodUs = Int.MAX_VALUE
    private var gyroWanted = false
    private var gyroPeriodUs = Int.MAX_VALUE
    private var orientWanted = false
    private var orientPeriodUs = Int.MAX_VALUE

    private var accelRegistered = false
    private var accelRegPeriodUs = 0
    private var gyroRegistered = false
    private var gyroRegPeriodUs = 0

    private val orientationEstimator = OrientationEstimator()
    private var lastAccelAccuracy = 3
    private var lastGyroAccuracy = 3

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
        pushOrientationMeta(accel, gyro)
        Log.i(TAG, "Initialized (shm=${shmFile.absolutePath}, accel=${accel != null}, gyro=${gyro != null})")
    }

    private fun pushOrientationMeta(accel: Sensor?, gyro: Sensor?) {
        if (accel != null) {
            val accelMinNs = accel.minDelay.toLong().coerceAtLeast(1000L) * 1000L
            val gyroMinNs = (gyro?.minDelay?.toLong()?.coerceAtLeast(1000L) ?: 1000L) * 1000L
            val minNs = maxOf(accelMinNs, gyroMinNs)
            val maxNs = (accel.maxDelay.toLong() * 1000L).coerceAtLeast(1_000_000_000L)
            val power = accel.power + (gyro?.power ?: 0.0f)
            nativeUpdateSensorMeta(
                HoaSensorType.ORIENTATION.id,
                "",
                "",
                360.0f,
                0.01f,
                power,
                minNs,
                maxNs,
                true
            )
        } else {
            nativeUpdateSensorMeta(HoaSensorType.ORIENTATION.id, "", "", 0f, 0f, -1f, 0L, 0L, false)
        }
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
                    accelWanted = active
                    accelPeriodUs = if (active) periodUs else Int.MAX_VALUE
                }
                HoaSensorType.GYROSCOPE.id -> {
                    gyroWanted = active
                    gyroPeriodUs = if (active) periodUs else Int.MAX_VALUE
                }
                HoaSensorType.ORIENTATION.id -> {
                    if (orientWanted != active) {
                        orientationEstimator.reset()
                    }
                    orientWanted = active
                    orientPeriodUs = if (active) periodUs else Int.MAX_VALUE
                }
                else -> return
            }
            syncHardwareListenersLocked(sm)
        }
    }

    private fun syncHardwareListenersLocked(sm: SensorManager) {
        val needAccel = accelWanted || orientWanted
        val targetAccelUs = minActivePeriod(
            accelWanted, accelPeriodUs,
            orientWanted, orientPeriodUs
        )
        accelSensor?.let { s ->
            if (!needAccel) {
                if (accelRegistered) {
                    sm.unregisterListener(this, s)
                    accelRegistered = false
                    accelRegPeriodUs = 0
                }
            } else if (!accelRegistered || accelRegPeriodUs != targetAccelUs) {
                if (accelRegistered) {
                    sm.unregisterListener(this, s)
                    accelRegistered = false
                }
                accelRegistered = sm.registerListener(this, s, targetAccelUs, ensureHandler())
                accelRegPeriodUs = if (accelRegistered) targetAccelUs else 0
            }
        }

        val needGyro = gyroWanted || orientWanted
        val targetGyroUs = minActivePeriod(
            gyroWanted, gyroPeriodUs,
            orientWanted, orientPeriodUs
        )
        gyroSensor?.let { s ->
            if (!needGyro) {
                if (gyroRegistered) {
                    sm.unregisterListener(this, s)
                    gyroRegistered = false
                    gyroRegPeriodUs = 0
                }
            } else if (!gyroRegistered || gyroRegPeriodUs != targetGyroUs) {
                if (gyroRegistered) {
                    sm.unregisterListener(this, s)
                    gyroRegistered = false
                }
                gyroRegistered = sm.registerListener(this, s, targetGyroUs, ensureHandler())
                gyroRegPeriodUs = if (gyroRegistered) targetGyroUs else 0
            }
        }
    }

    private fun minActivePeriod(aActive: Boolean, aPeriod: Int, bActive: Boolean, bPeriod: Int): Int {
        var best = Int.MAX_VALUE
        if (aActive && aPeriod < best) best = aPeriod
        if (bActive && bPeriod < best) best = bPeriod
        return if (best == Int.MAX_VALUE) 200_000 else best
    }

    override fun onSensorChanged(event: SensorEvent?) {
        if (event == null || event.values.size < 3) return
        val acc = event.accuracy.coerceIn(0, 3)
        val ts = event.timestamp
        val values = event.values

        var pushDirectType = 0
        var orientOut: FloatArray? = null
        var orientAcc = acc

        synchronized(lock) {
            when (event.sensor.type) {
                Sensor.TYPE_ACCELEROMETER -> {
                    lastAccelAccuracy = acc
                    if (accelWanted) {
                        pushDirectType = HoaSensorType.ACCELEROMETER.id
                    }
                    if (orientWanted) {
                        orientOut = orientationEstimator.onAccel(values[0], values[1], values[2])
                        orientAcc = if (gyroSensor != null) minOf(lastAccelAccuracy, lastGyroAccuracy) else lastAccelAccuracy
                    }
                }
                Sensor.TYPE_GYROSCOPE -> {
                    lastGyroAccuracy = acc
                    if (gyroWanted) {
                        pushDirectType = HoaSensorType.GYROSCOPE.id
                    }
                    if (orientWanted) {
                        orientOut = orientationEstimator.onGyro(values[0], values[1], values[2], ts)
                        orientAcc = minOf(lastAccelAccuracy, lastGyroAccuracy)
                    }
                }
                else -> return
            }
        }

        if (pushDirectType != 0) {
            nativeOnHardwareSample(pushDirectType, values, acc, ts)
        }
        orientOut?.let { orient ->
            nativeOnHardwareSample(HoaSensorType.ORIENTATION.id, orient, orientAcc, ts)
        }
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
