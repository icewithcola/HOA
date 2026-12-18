package app.hackeris.hoa.net

import android.content.Context
import android.net.ConnectivityManager
import android.net.NetworkCapabilities

object HoaNetConnBridge {
    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var lastDns: String = ""

    fun init(context: Context) {
        appContext = context.applicationContext
        try {
            nativeInit()
            pushDnsServers()
        } catch (_: UnsatisfiedLinkError) {
        }
    }

    /** DNS server addresses of the active network, comma separated (IPv4). */
    @JvmStatic
    fun dnsServers(): String {
        val ctx = appContext ?: return ""
        return try {
            val cm = ctx.getSystemService(Context.CONNECTIVITY_SERVICE) as? ConnectivityManager
                ?: return ""
            val net = cm.activeNetwork ?: return ""
            val lp = cm.getLinkProperties(net) ?: return ""
            lp.dnsServers.mapNotNull { it.hostAddress }
                .filter { !it.contains(':') }
                .joinToString(",")
        } catch (_: Throwable) {
            ""
        }
    }

    /** Push current DNS servers to libb's resolver fallback when they change. */
    private fun pushDnsServers() {
        val servers = dnsServers()
        if (servers.isNotEmpty() && servers != lastDns) {
            lastDns = servers
            try {
                nativeSetDnsServers(servers)
            } catch (_: UnsatisfiedLinkError) {
            }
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

    @JvmStatic
    private external fun nativeSetDnsServers(servers: String)
}
