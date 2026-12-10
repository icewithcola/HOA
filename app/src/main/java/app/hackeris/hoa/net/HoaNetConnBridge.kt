package app.hackeris.hoa.net

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities

object HoaNetConnBridge {
    @Volatile
    private var appContext: Context? = null

    fun init(context: Context) {
        appContext = context.applicationContext
        try {
            nativeInit()
        } catch (_: UnsatisfiedLinkError) {
        }
    }

    @JvmStatic
    fun hasDefaultNet(): Boolean {
        val ctx = appContext ?: return true
        return try {
            val cm = ctx.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
                ?: return true
            val net = cm.activeNetwork ?: return false
            val caps = cm.getNetworkCapabilities(net) ?: return false
            caps.hasCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
        } catch (_: SecurityException) {
            true
        } catch (_: Throwable) {
            true
        }
    }

    @JvmStatic
    private external fun nativeInit()
}
