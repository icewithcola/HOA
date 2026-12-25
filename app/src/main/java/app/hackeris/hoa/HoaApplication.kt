package app.hackeris.hoa

import android.app.Application
import android.os.Build
import android.webkit.WebView
import app.hackeris.hoa.hap.ElfPatcher
import app.hackeris.hoa.logging.AceLogFilter
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogWriter
import app.hackeris.hoa.logging.PrivateLogSettings
import ohos.ace.adapter.ALog
import ohos.ace.adapter.ILogger
import ohos.stage.ability.adapter.StageApplication
import ohos.stage.ability.adapter.StageApplicationDelegate
import java.io.File

class HoaApplication : StageApplication() {

    var initSuccess = false
        private set

    var initError: Throwable? = null
        private set

    @Volatile
    private var cachedProcessName: String? = null

    override fun onCreate() {
        val pid = android.os.Process.myPid()
        val procName = currentProcessName()
        val hapProc = procName.contains(":hap")

        BootProfiler.startSession(procName, pid, hapProc)
        BootProfiler.beginPhase("app_onCreate")

        BootProfiler.measure("log_init") {
            LogWriter.setProcessMeta(procName, pid)
            LogWriter.init(getExternalFilesDir(null) ?: filesDir)
        }
        LogWriter.i(TAG, "========== HOA Application onCreate START (pid=$pid, proc=$procName) ==========")

        // Only initialize the ArkUI-X runtime (libarkui_android.so, ~79 MB) in
        // HAP worker processes (":hap*").  The main process only hosts
        // MainActivity / control services and does not need the native engine.
        if (hapProc) {
            PrivateLogSettings.initNative(this)
            LogWriter.i(TAG, "HAP process detected — initializing ArkUI-X runtime")
            initArkUIX(procName)
        } else {
            LogWriter.i(TAG, "Main process — skipping ArkUI-X init; offloading warmup to background")
            // MainActivity does not need libb.so
            // synchronously during Application.onCreate(). Offload it off the
            // critical UI startup path. ElfPatcher.ensureLoaded() guarantees
            // libb.so is loaded if HapInstaller runs before warmup finishes.
            startMainProcessBackgroundWarmup()
            initSuccess = true
        }

        BootProfiler.endPhase("app_onCreate", detail = if (hapProc) "hap" else "main", ok = initSuccess)
        if (!hapProc) {
            BootProfiler.persistAsync(filesDir)
        }
        LogWriter.i(TAG, "========== HOA Application onCreate END ==========")
    }

    private fun startMainProcessBackgroundWarmup() {
        Thread({
            BootProfiler.beginPhase("main_bg_warmup")
            val t0 = System.nanoTime()
            val libBOk = ElfPatcher.ensureLoaded()
            val libBMs = (System.nanoTime() - t0) / 1_000_000L
            BootProfiler.recordNativeLib(
                name = "libb.so",
                mode = "loadLibrary",
                ok = libBOk,
                durationMs = libBMs,
                error = if (libBOk) null else "System.loadLibrary(\"b\") failed in main process"
            )
            if (libBOk) {
                LogWriter.i(TAG, "System.loadLibrary(\"b\") — SUCCESS (main process bg warmup, ${libBMs}ms)")
            } else {
                LogWriter.e(TAG, "System.loadLibrary(\"b\") — FAILED (main process bg warmup)")
            }
            BootProfiler.endPhase("main_bg_warmup", ok = libBOk)
            BootProfiler.persistAsync(filesDir)
        }, "hoa-main-warmup").apply {
            isDaemon = true
            start()
        }
    }

    private fun loadLibraryTracked(shortName: String): Boolean {
        val soName = "lib$shortName.so"
        val t0 = System.nanoTime()
        return try {
            System.loadLibrary(shortName)
            val ms = (System.nanoTime() - t0) / 1_000_000L
            BootProfiler.recordNativeLib(soName, "loadLibrary", ok = true, durationMs = ms)
            LogWriter.d(TAG, "System.loadLibrary(\"$shortName\") — OK (${ms}ms)")
            true
        } catch (e: UnsatisfiedLinkError) {
            val ms = (System.nanoTime() - t0) / 1_000_000L
            BootProfiler.recordNativeLib(soName, "loadLibrary", ok = false, durationMs = ms, error = e.message)
            LogWriter.e(TAG, "System.loadLibrary(\"$shortName\") — FAILED", e)
            false
        }
    }

    /**
     * dlopen the library RTLD_GLOBAL before System.loadLibrary. bionic does
     * not promote a library that was first opened RTLD_LOCAL, so the global
     * open has to be the first one. Records promoted `.so` names in
     * [promotedGlobalLibs] so we never invoke a duplicate `loadGlobal` pass.
     */
    private fun loadLibraryGlobalFirst(
        shortName: String,
        promotedGlobalLibs: MutableSet<String>
    ): Boolean {
        val soName = "lib$shortName.so"
        val t0 = System.nanoTime()
        ElfPatcher.clearFailure(soName)
        val globalOk = try {
            ElfPatcher.loadGlobal(soName)
        } catch (e: UnsatisfiedLinkError) {
            LogWriter.e(TAG, "loadGlobal(\"$soName\") — FAILED", e)
            false
        }
        if (globalOk) {
            promotedGlobalLibs.add(soName)
        }
        val globalErr = if (!globalOk) ElfPatcher.getLastFailure(soName)?.error else null

        var sysErr: String? = null
        val loaded = try {
            System.loadLibrary(shortName)
            true
        } catch (e: UnsatisfiedLinkError) {
            sysErr = e.message
            if (!globalOk) {
                LogWriter.e(TAG, "System.loadLibrary(\"$shortName\") — FAILED", e)
            }
            globalOk
        }
        val ms = (System.nanoTime() - t0) / 1_000_000L
        BootProfiler.recordNativeLib(
            name = soName,
            mode = "globalFirst",
            ok = loaded,
            durationMs = ms,
            error = if (loaded) null else (globalErr ?: sysErr ?: "loadLibraryGlobalFirst failed")
        )
        if (loaded) {
            LogWriter.d(TAG, "loadLibraryGlobalFirst(\"$shortName\") — OK (global=$globalOk, ${ms}ms)")
        } else {
            LogWriter.e(TAG, "loadLibraryGlobalFirst(\"$shortName\") — FAILED: ${globalErr ?: sysErr}")
        }
        return loaded
    }

    private fun initArkUIX(procName: String) {
        val promotedGlobalLibs = HashSet<String>(32)

        // Android 10+ requires setDataDirectorySuffix for WebView multi-process.
        // Each process gets its own suffix so WebViews coexist cleanly.
        BootProfiler.measure("webview_suffix") {
            val suffix = procName.replace(':', '_')
            try {
                WebView.setDataDirectorySuffix(suffix)
                LogWriter.i(TAG, "WebView.setDataDirectorySuffix(\"$suffix\") — OK")
            } catch (e: Exception) {
                LogWriter.e(TAG, "WebView.setDataDirectorySuffix(\"$suffix\") — FAILED", e)
            }
        }

        // Load musl ABI bridge (libb.so) FIRST — it must be in the linker
        // namespace before any HAP .so files load, so musl symbols resolve
        // through libb.so instead of bionic libc.so.
        BootProfiler.measure("load_libb") {
            val t0 = System.nanoTime()
            try {
                System.loadLibrary("b")
                ElfPatcher.markLibBLoaded()
                val ms = (System.nanoTime() - t0) / 1_000_000L
                BootProfiler.recordNativeLib("libb.so", "loadLibrary", ok = true, durationMs = ms)
                LogWriter.i(TAG, "System.loadLibrary(\"b\") — SUCCESS (${ms}ms)")
            } catch (e: UnsatisfiedLinkError) {
                val ms = (System.nanoTime() - t0) / 1_000_000L
                BootProfiler.recordNativeLib("libb.so", "loadLibrary", ok = false, durationMs = ms, error = e.message)
                LogWriter.e(TAG, "System.loadLibrary(\"b\") — FAILED", e)
            }
        }

        // Load libarkui_android.so before NAPI/HMS module registrations.
        BootProfiler.measure("load_arkui_android") {
            val t0 = System.nanoTime()
            try {
                System.loadLibrary("arkui_android")
                val ms = (System.nanoTime() - t0) / 1_000_000L
                BootProfiler.recordNativeLib("libarkui_android.so", "loadLibrary", ok = true, durationMs = ms)
                LogWriter.i(TAG, "System.loadLibrary(\"arkui_android\") — SUCCESS (${ms}ms)")
            } catch (e: UnsatisfiedLinkError) {
                val ms = (System.nanoTime() - t0) / 1_000_000L
                BootProfiler.recordNativeLib("libarkui_android.so", "loadLibrary", ok = false, durationMs = ms, error = e.message)
                LogWriter.e(TAG, "System.loadLibrary(\"arkui_android\") — FAILED", e)
                LogWriter.e(TAG, "  nativeLibraryDir: ${applicationInfo.nativeLibraryDir}")
                val libFile = File(applicationInfo.nativeLibraryDir, "libarkui_android.so")
                LogWriter.e(TAG, "  libarkui_android.so exists: ${libFile.exists()}, size: ${if (libFile.exists()) libFile.length() else 0}")
                initError = e
            }
        }

        // Pre-load HMS & ArkUI Component NAPI stub modules in exact registration order
        // before any HAP code imports them.
        BootProfiler.measure("load_hms_stubs") {
            val hmsAndArkuiNapiLibs = arrayOf(
                "hms_hds",
                "hms_security",
                // Loaded after libhms_security.so so our napi_module_register
                // lands on the module list head and overrides core.AAID
                // (returns a runtime-controllable AAID from the DeviceInfo SHM).
                "core_aaid",
                "hms_push",
                "hms_account",
                "hms_iap",
                "hms_share",
                "arkui_component",
                // Loaded after libarkui_android.so so our napi_module_register
                // lands on the module list head and overrides the statically
                // registered bundle.bundleManager (whose signatureInfo is empty).
                "bundle_bundlemanager",
                // Real sendable Preferences implementation (ARKTS shared-memory
                // type checking rejects plain objects for sendable fields).
                "data_sendablepreferences",
                // Sendable context manager: convertFromContext must return a
                // real sendable object, plain passthrough fails type checking.
                "app_ability_sendablecontextmanager",
                // appStartup shim: runs the configured startup tasks and the
                // MMKV initialize that a HAP startup task would otherwise
                // perform.
                "app_appstartup_startupmanager",
                // @ohos:hilog: the cross-platform engine does not link plugins/hilog,
                // so frameworks that log through hilog lose all diagnostics.
                "hilog_napi"
            )
            for (lib in hmsAndArkuiNapiLibs) {
                loadLibraryTracked(lib)
            }
        }

        // Sensor, Vibrator, NativeWindow/NativeImage, DeviceInfo, NetConn, Platform bridges.
        BootProfiler.measure("load_ndk_bridges") {
            if (loadLibraryGlobalFirst("hoa_platform_bridge", promotedGlobalLibs)) {
                app.hackeris.hoa.platform.HoaPlatformBridge.init(this)
            }
            for (lib in arrayOf("security_asset", "file_fileuri", "app_form_formbindingdata", "app_form_formprovider")) {
                loadLibraryTracked(lib)
            }
            if (loadLibraryGlobalFirst("ohsensor", promotedGlobalLibs)) {
                app.hackeris.hoa.sensor.HoaSensorBridge.init(this)
            }
            loadLibraryTracked("sensor_napi")

            app.hackeris.hoa.vibrator.HoaVibratorBridge.init(this)
            if (loadLibraryGlobalFirst("ohvibrator.z", promotedGlobalLibs)) {
                app.hackeris.hoa.vibrator.HoaVibratorBridge.bindNative()
            }

            loadLibraryGlobalFirst("native_window", promotedGlobalLibs)
            loadLibraryGlobalFirst("native_image", promotedGlobalLibs)

            if (loadLibraryGlobalFirst("deviceinfo_ndk.z", promotedGlobalLibs)) {
                app.hackeris.hoa.deviceinfo.HoaDeviceInfoBridge.init(this)
            }

            app.hackeris.hoa.net.HoaNetConnBridge.init(this)
        }

        // Preload OHOS system NDK shims & global.resmgr into clns-9 before any
        // business HAP .so files are dlopen'd.
        BootProfiler.measure("load_sys_libs") {
            val sysLibs = arrayOf(
                "ohos_compat",
                "uv",
                "global_resmgr",
                "avplayer",
                "native_drawing",
                "native_display_manager",
                "pixelmap_ndk.z",
                "crypto_openssl",
                "ohcrypto",
                "ffrt.z",
                "hoa_debug"
            )
            val globalFirstLibs = setOf(
                "ohos_compat",
                "uv",
                "avplayer",
                "native_drawing",
                "native_display_manager",
                "pixelmap_ndk.z",
                "ohcrypto",
                "ffrt.z"
            )
            for (lib in sysLibs) {
                if (lib in globalFirstLibs) {
                    loadLibraryGlobalFirst(lib, promotedGlobalLibs)
                } else {
                    loadLibraryTracked(lib)
                }
            }
            // libffrt.z.so is loaded above; bind its main-queue dispatcher now
            // (the JNI methods live in that library, so the bind has to happen
            // after it is loaded).
            try {
                app.hackeris.hoa.platform.HoaMainThread.install()
            } catch (e: Throwable) {
                LogWriter.w(TAG, "HoaMainThread.install failed: ${e.message}")
            }
        }

        // Promote remaining APK system/compat libraries and Android system
        // graphics/audio libraries into clns-9 with RTLD_GLOBAL. Libraries
        // already promoted above via loadLibraryGlobalFirst are skipped to
        // avoid redundant dlopen/JNI overhead.
        BootProfiler.measure("load_global_promote") {
            val globalLibs = arrayOf(
                "libohos_compat.so",
                "libdeviceinfo_ndk.z.so",
                "libohvibrator.z.so",
                "libnative_display_manager.so",
                "libnative_drawing.so",
                "libffrt.z.so",
                "libuv.so",
                "libohaudio.so",
                "libhilog_ndk.z.so",
                "libace_ndk.z.so",
                "libace_napi.z.so",
                "libnative_window.so",
                "libnative_image.so",
                "libavplayer.so",
                "libpixelmap_ndk.z.so",
                "libohcrypto.so",
                "libnative_media_codecbase.so",
                "libimage_source_ndk.z.so",
                "librawfile.z.so",
                "libbundle_ndk.z.so",
                "libohsensor.so",
                "libEGL.so",
                "libGLESv3.so",
                "libOpenSLES.so"
            )
            var skipped = 0
            for (soName in globalLibs) {
                if (soName in promotedGlobalLibs) {
                    skipped++
                    continue
                }
                val t0 = System.nanoTime()
                ElfPatcher.clearFailure(soName)
                val ok = try {
                    ElfPatcher.loadGlobal(soName)
                } catch (e: UnsatisfiedLinkError) {
                    LogWriter.e(TAG, "loadGlobal(\"$soName\") — FAILED", e)
                    false
                }
                val ms = (System.nanoTime() - t0) / 1_000_000L
                if (ok) {
                    promotedGlobalLibs.add(soName)
                }
                val err = if (!ok) ElfPatcher.getLastFailure(soName)?.error ?: "dlopen RTLD_GLOBAL failed" else null
                BootProfiler.recordNativeLib(soName, "loadGlobal", ok = ok, durationMs = ms, error = err)
                if (!ok) {
                    LogWriter.w(TAG, "loadGlobal(\"$soName\") — FAILED: $err")
                }
            }
            LogWriter.i(TAG, "Global promotion done (total=${promotedGlobalLibs.size}, deduplicated=$skipped)")
            app.hackeris.hoa.display.HoaDisplayBridge.init(this)
        }

        // Redirect ArkUI-X storage (Preferences/RDB/KV Store) to per-HAP dir
        // BEFORE super.onCreate() so createStagePath() picks it up.
        BootProfiler.measure("storage_redirect") {
            redirectStorageToHapModule(procName)
        }

        BootProfiler.beginPhase("stage_app_init")
        try {
            super.onCreate()
            initSuccess = true
            BootProfiler.endPhase("stage_app_init", ok = true)
            LogWriter.i(TAG, "StageApplication.onCreate() completed successfully")
        } catch (e: UnsatisfiedLinkError) {
            initError = e
            BootProfiler.endPhase("stage_app_init", detail = e.message ?: "UnsatisfiedLinkError", ok = false)
            LogWriter.e(TAG, "FATAL: UnsatisfiedLinkError during StageApplication.onCreate()", e)
        } catch (e: Exception) {
            initError = e
            BootProfiler.endPhase("stage_app_init", detail = e.message ?: e.javaClass.simpleName, ok = false)
            LogWriter.e(TAG, "FATAL: StageApplication.onCreate() failed", e)
        }

        // Enable OHOS HAP mode AFTER super.onCreate() because the JNI methods
        // (including nativeSetOhosHapMode) are registered lazily by
        // AppModeConfig.nativeInitAppMode() → StageJniRegistry::Register().
        BootProfiler.measure("ohos_hap_mode") {
            try {
                StageApplication.setOhosHapMode(true)
                LogWriter.i(TAG, "setOhosHapMode(true) OK")
            } catch (e: UnsatisfiedLinkError) {
                LogWriter.w(TAG, "setOhosHapMode not available in current .so — patches inactive", e)
            }
        }
        installAceLogger()
    }

    /** Routes ArkUI-X native/JSApp logs into LogWriter so bursty logs bypass logd quota drops. */
    private fun installAceLogger() {
        try {
            val field = StageApplication::class.java.getDeclaredField("appDelegate")
            field.isAccessible = true
            val delegate = field.get(this) as? StageApplicationDelegate ?: return
            val aceLogger = object : ILogger {
                override fun isDebuggable(): Boolean = false
                override fun d(tag: String, msg: String) {
                    if (AceLogFilter.shouldDropDebug(tag, msg)) return
                    LogWriter.fileOnly("D", tag, msg)
                }
                override fun i(tag: String, msg: String) = LogWriter.fileOnly("I", tag, msg)
                override fun w(tag: String, msg: String) = LogWriter.w(tag, msg)
                override fun e(tag: String, msg: String) = LogWriter.e(tag, msg)
                override fun f(tag: String, msg: String) = LogWriter.e(tag, "[FATAL] $msg")
                override fun jankLog(tag: Int, msg: String) = Unit
            }
            delegate.setLogInterface(aceLogger)
            // Native side stays at INFO; the Java `ALog` facade must be forced to
            // LOG_DEBUG, because `ALog.d()` only forwards to the injected ILogger
            // when its own level is <= LOG_DEBUG. With LOG_INFO every `d()` call
            // falls through to `android.util.Log.d`, dumping per-frame adapter
            // chatter (DisplayInfo.getWidth/getHeight/... on every frame) straight
            // into logcat. AceLogFilter drops those noise lines in the logger.
            delegate.setLogLevel(ILogger.LOG_INFO)
            ALog.setLoggerLevel(ILogger.LOG_DEBUG)
        } catch (e: Exception) {
            LogWriter.w(TAG, "installAceLogger failed: ${e.message}")
        }
    }

    private fun redirectStorageToHapModule(procName: String) {
        val slot = extractSlot(procName)
        if (slot < 0) {
            LogWriter.w(TAG, "redirectStorageToHapModule: cannot parse slot from '$procName'")
            return
        }

        val contentDir = ProcessSlotManager.getContentDir(this, slot)
        if (contentDir == null) {
            LogWriter.w(TAG, "redirectStorageToHapModule: no contentDir for slot $slot — " +
                "slot may not have been allocated with contentDir yet")
            return
        }

        // Ensure storage subdirectories exist under the HAP module dir
        for (sub in arrayOf("temp", "files", "preference", "database", "cache")) {
            File(contentDir, sub).mkdirs()
        }

        StageApplicationDelegate.sModuleDataDir = contentDir
        LogWriter.i(TAG, "redirectStorageToHapModule: data dir → $contentDir")
    }

    private fun extractSlot(procName: String): Int {
        val idx = procName.lastIndexOf(":hap")
        if (idx < 0) return -1
        return procName.substring(idx + 4).toIntOrNull() ?: -1
    }

    /**
     * Resolves and caches the current process name without Binder IPC on API 28+
     * (`Application.getProcessName()`), avoiding repeated `ActivityManager` calls.
     */
    private fun currentProcessName(): String {
        cachedProcessName?.let { return it }
        val resolved = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            Application.getProcessName()?.takeIf { it.isNotBlank() }
        } else {
            null
        } ?: readCmdlineProcessName() ?: queryActivityManagerProcessName()
        cachedProcessName = resolved
        return resolved
    }

    private fun readCmdlineProcessName(): String? {
        return try {
            val raw = File("/proc/self/cmdline").readText()
            raw.substringBefore('\u0000').trim().takeIf { it.isNotEmpty() }
        } catch (_: Exception) {
            null
        }
    }

    private fun queryActivityManagerProcessName(): String {
        val pid = android.os.Process.myPid()
        val manager = getSystemService(android.app.ActivityManager::class.java)
        manager?.runningAppProcesses?.forEach { info ->
            if (info.pid == pid) return info.processName
        }
        return "unknown"
    }

    companion object {
        private const val TAG = "HOA.App"
    }
}
