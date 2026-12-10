package app.hackeris.hoa.deviceinfo

import android.content.Context
import android.util.Log
import java.io.File

/**
 * Runs inside each HAP worker process (:hap*) to pass the shared-memory
 * file path to `libdeviceinfo_ndk.z.so` via JNI.
 */
object HoaDeviceInfoBridge {

    private const val TAG = "HOA.DeviceInfoBridge"

    private val lock = Any()
    private var initialized = false

    fun init(context: Context) {
        synchronized(lock) {
            if (initialized) return
            initialized = true
        }

        val shmFile = File(context.filesDir, SHM_FILE_NAME)
        try {
            nativeInit(shmFile.absolutePath)
            Log.i(TAG, "Initialized (shm=${shmFile.absolutePath})")
        } catch (e: UnsatisfiedLinkError) {
            Log.e(TAG, "libdeviceinfo_ndk.z JNI init failed", e)
        }
    }

    @JvmStatic
    private external fun nativeInit(shmPath: String)
}
