package app.hackeris.hoa

import android.app.ActivityManager
import android.content.Context
import android.content.Intent
import android.os.Build
import android.util.Log
import app.hackeris.hoa.hdc.DEFAULT_PORT
import app.hackeris.hoa.hdc.HdcService
import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.control.DEFAULT_CONTROL_PORT
import app.hackeris.hoa.control.HoaControlService
import java.io.IOException

object DevServiceDefaults {

    private const val TAG = "HOA.DevDefaults"

    const val PREFS_NAME = "hoa_prefs"
    const val PREF_HDC_ENABLED = "dev_hdc_enabled"
    const val PREF_CONTROL_ENABLED = "dev_control_enabled"
    const val PREF_PRIVATE_LOGS_INITIALIZED = "dev_private_logs_initialized"

    private data class ServiceSpec(
        val serviceClass: Class<*>,
        val enabledKey: String,
        val portKey: String,
        val defaultPort: Int,
        val extraPortKey: String?
    )

    private val defaultServices = listOf(
        ServiceSpec(
            serviceClass = HdcService::class.java,
            enabledKey = PREF_HDC_ENABLED,
            portKey = HdcService.KEY_PORT,
            defaultPort = DEFAULT_PORT,
            extraPortKey = null
        ),
        ServiceSpec(
            serviceClass = HoaControlService::class.java,
            enabledKey = PREF_CONTROL_ENABLED,
            portKey = HoaControlService.KEY_PORT,
            defaultPort = DEFAULT_CONTROL_PORT,
            extraPortKey = HoaControlService.EXTRA_PORT
        )
    )

    fun ensureDefaultsAndStartServices(context: Context) {
        val prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)

        if (!prefs.getBoolean(PREF_PRIVATE_LOGS_INITIALIZED, false)) {
            try {
                PrivateLogSettings.from(context).setEnabled(true)
                prefs.edit().putBoolean(PREF_PRIVATE_LOGS_INITIALIZED, true).apply()
            } catch (e: IOException) {
                Log.w(TAG, "Failed to initialize private log setting to ON", e)
            }
        }

        for (spec in defaultServices) {
            if (!isServiceEnabledByDefault(context, spec.enabledKey)) continue
            if (isServiceRunning(context, spec.serviceClass.name)) continue

            val savedPort = prefs.getInt(spec.portKey, spec.defaultPort)
            val port = if (savedPort in 1024..65535) savedPort else spec.defaultPort
            val intent = Intent(context, spec.serviceClass).apply {
                if (spec.extraPortKey != null) {
                    putExtra(spec.extraPortKey, port)
                }
            }
            startCompatForegroundService(context, intent)
        }
    }

    fun setServiceEnabled(context: Context, enabledKey: String, enabled: Boolean) {
        context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
            .edit()
            .putBoolean(enabledKey, enabled)
            .apply()
    }

    fun isServiceEnabledByDefault(context: Context, enabledKey: String): Boolean {
        val prefs = context.getSharedPreferences(PREFS_NAME, Context.MODE_PRIVATE)
        // Upgrading must not silently re-enable a previously disabled control API.
        if (enabledKey == PREF_CONTROL_ENABLED && !prefs.contains(enabledKey)) {
            return prefs.getBoolean("dev_sensor_control_enabled", true) &&
                prefs.getBoolean("dev_hap_control_enabled", true) &&
                prefs.getBoolean("dev_debug_control_enabled", true)
        }
        return prefs.getBoolean(enabledKey, true)
    }

    fun startCompatForegroundService(context: Context, intent: Intent): Boolean {
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                context.startForegroundService(intent)
            } else {
                context.startService(intent)
            }
            true
        } catch (e: IllegalStateException) {
            Log.w(TAG, "Could not start service ${intent.component?.className}", e)
            false
        } catch (e: SecurityException) {
            Log.w(TAG, "Permission denied starting service ${intent.component?.className}", e)
            false
        } finally {
            // Service state changed (or a start was attempted): drop the cached
            // running-services snapshot so the next probe re-reads from the OS.
            runningServicesSnapshot = null
        }
    }

    // Running-services probe cache.
    //
    // getRunningServices(Int.MAX_VALUE) is a binder round-trip that returns
    // every service the app has ever started.  The settings screen and
    // MainActivity call this repeatedly in a loop (once per service spec),
    // so cache the class-name set for a short window.
    private const val RUNNING_SERVICES_TTL_MS = 500L

    private class RunningServicesSnapshot(val atMs: Long, val names: Set<String>)

    @Volatile
    private var runningServicesSnapshot: RunningServicesSnapshot? = null

    fun isServiceRunning(context: Context, className: String): Boolean {
        val now = android.os.SystemClock.elapsedRealtime()
        val cached = runningServicesSnapshot
        if (cached != null && now - cached.atMs < RUNNING_SERVICES_TTL_MS) {
            return className in cached.names
        }

        val manager = context.getSystemService(Context.ACTIVITY_SERVICE) as? ActivityManager
            ?: return false
        @Suppress("DEPRECATION")
        val running = manager.getRunningServices(Int.MAX_VALUE)
        val names = HashSet<String>(running.size * 2)
        for (service in running) {
            names.add(service.service.className)
        }
        runningServicesSnapshot = RunningServicesSnapshot(now, names)
        return className in names
    }
}
