package app.hackeris.hoa

import android.app.ActivityManager
import android.os.Bundle
import android.util.Log
import app.hackeris.hoa.debug.HoaDebugAgent
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.hap.ElfPatcher
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogWriter
import ohos.stage.ability.adapter.StageActivity
import org.json.JSONObject
import java.io.File

open class HoaAbilityActivity : StageActivity() {

    override fun onCreate(savedInstanceState: Bundle?) {
        BootProfiler.beginPhase("ability_onCreate")
        activeActivityRef = java.lang.ref.WeakReference(this)
        val bundleName = intent.getStringExtra("BUNDLE_NAME") ?: "app.hackeris.harmonyexample"
        val moduleName = intent.getStringExtra("MODULE_NAME") ?: "entry"
        val abilityName = intent.getStringExtra("ABILITY_NAME") ?: "EntryAbility"
        val slot = intent.getIntExtra("PROCESS_SLOT", -1)
        val forceRepatch = intent.getBooleanExtra("FORCE_REPATCH", false)

        BootProfiler.setHapIdentity(bundleName, moduleName, abilityName)

        if (slot >= 0) {
            val contentDir = File(filesDir, "hap/$bundleName.$moduleName").absolutePath
            ProcessSlotManager.claimSlot(this, slot, contentDir)
            LogWriter.i(TAG, "Process slot $slot claimed, PID=${android.os.Process.myPid()}, contentDir=$contentDir")
        }

        val instanceName = "$bundleName:$moduleName:$abilityName:"
        LogWriter.i(TAG, "========== HoaAbilityActivity onCreate START ($instanceName, slot=$slot) ==========")

        // Check if StageApplication init succeeded
        val app = applicationContext as? HoaApplication
        if (app != null && !app.initSuccess) {
            LogWriter.e(TAG, "StageApplication init FAILED — ArkUI rendering will not work: ${app.initError?.message}")
        }

        // Verify module exists before handing off to ArkUI-X runtime.
        if (!moduleExists(bundleName, moduleName)) {
            LogWriter.e(TAG, "Module not found: bundleName=$bundleName, moduleName=$moduleName")
            BootProfiler.endPhase("ability_onCreate", detail = "module not found", ok = false)
            BootProfiler.persistAsync(filesDir)
            android.widget.Toast.makeText(
                this,
                getString(R.string.toast_module_not_found, bundleName, moduleName),
                android.widget.Toast.LENGTH_LONG
            ).show()
            finish()
            return
        }

        try {
            setInstanceName(instanceName)
            LogWriter.d(TAG, "setInstanceName() OK")
        } catch (e: Exception) {
            LogWriter.e(TAG, "setInstanceName() FAILED", e)
        }

        // Patch (cached on warm starts) and preload all .so files from the HAP
        // libs directory in topological dependency order.
        preloadNativeDeps(bundleName, moduleName, forceRepatch)

        BootProfiler.beginPhase("stage_activity_init")
        var stageOk = false
        try {
            super.onCreate(savedInstanceState)
            stageOk = true
            LogWriter.i(TAG, "super.onCreate() completed — instanceId=${getInstanceId()}, instanceName=${getInstanceName()}")
        } catch (e: UnsatisfiedLinkError) {
            LogWriter.e(TAG, "FATAL: Native library link error during Activity onCreate", e)
        } catch (e: Exception) {
            LogWriter.e(TAG, "ERROR: Activity onCreate failed", e)
        } finally {
            BootProfiler.endPhase("stage_activity_init", ok = stageOk)
        }

        // Attach the per-process debug agent (component tree dump + screenshot)
        // so the main-process DebugControlServer can inspect this HAP page.
        if (slot >= 0) {
            try {
                HoaDebugAgent.attach(slot, this, bundleName, moduleName, abilityName)
            } catch (e: Throwable) {
                LogWriter.w(TAG, "HoaDebugAgent.attach failed: ${e.message}")
            }
        }

        BootProfiler.endPhase("ability_onCreate", detail = "$bundleName/$moduleName", ok = stageOk)
        BootProfiler.persistAsync(filesDir)
        LogWriter.i(TAG, "========== HoaAbilityActivity onCreate END ==========")
    }

    override fun onPostCreate(savedInstanceState: Bundle?) {
        super.onPostCreate(savedInstanceState)
        // Apply HAP metadata (title + icon) AFTER super.onCreate() so that
        // any title/task-description set by StageActivity is overwritten.
        applyWindowInsetsPadding()
        val bundleName = intent.getStringExtra("BUNDLE_NAME") ?: "app.hackeris.harmonyexample"
        val moduleName = intent.getStringExtra("MODULE_NAME") ?: "entry"
        val abilityName = intent.getStringExtra("ABILITY_NAME") ?: "EntryAbility"
        applyHapTaskDescription(bundleName, moduleName, abilityName)
    }

    override fun onResume() {
        activeActivityRef = java.lang.ref.WeakReference(this)
        HoaDebugAgent.current()?.setResumed(true)
        Log.d(TAG, "onResume — UIAbility.onForeground() should fire")
        super.onResume()
    }

    override fun onPause() {
        HoaDebugAgent.current()?.setResumed(false)
        Log.d(TAG, "onPause — UIAbility.onBackground() should fire")
        super.onPause()
    }

    // ================================================================
    // setRequestedOrientation — MIUI Activity-restart workaround
    // ================================================================
    override fun setRequestedOrientation(requestedOrientation: Int) {
        val config = resources.configuration
        val currentOrientation = config.orientation
        val targetOrientation = when (requestedOrientation) {
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_PORTRAIT,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_REVERSE_PORTRAIT,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_PORTRAIT,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_USER_PORTRAIT ->
                android.content.res.Configuration.ORIENTATION_PORTRAIT
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_REVERSE_LANDSCAPE,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE,
            android.content.pm.ActivityInfo.SCREEN_ORIENTATION_USER_LANDSCAPE ->
                android.content.res.Configuration.ORIENTATION_LANDSCAPE
            else -> currentOrientation  // UNSPECIFIED, BEHIND, etc. — don't change
        }

        /* Forward orientation requests to the platform.  Our activity declares
         * configChanges=orientation|screenSize|smallestScreenSize|density, so
         * Android delivers onConfigurationChanged() instead of recreating the
         * activity.  Blocking landscape requests here broke HAP fullscreen
         * (video full-screen) because the OHOS SubWindowManager
         * -> Activity.setRequestedOrientation() path was swallowed. */
        LogWriter.i(TAG, "setRequestedOrientation($requestedOrientation) — current=$currentOrientation target=$targetOrientation, forwarding")
        try {
            super.setRequestedOrientation(requestedOrientation)
        } catch (e: Exception) {
            LogWriter.w(TAG, "setRequestedOrientation($requestedOrientation) failed", e)
        }
    }

    override fun onConfigurationChanged(newConfig: android.content.res.Configuration) {
        super.onConfigurationChanged(newConfig)
        LogWriter.i(TAG, "onConfigurationChanged orientation=${newConfig.orientation} " +
            "screen=${newConfig.screenWidthDp}x${newConfig.screenHeightDp} density=${newConfig.densityDpi}")
    }

    // ================================================================
    // onDestroy — only kill process on "real" destroy, not config changes
    // ================================================================
    override fun onDestroy() {
        LogWriter.i(TAG, "onDestroy — isChangingConfigurations=$isChangingConfigurations")
        HoaDebugAgent.detach(this)
        val slot = intent.getIntExtra("PROCESS_SLOT", -1)
        if (slot >= 0) {
            ProcessSlotManager.releaseSlot(this, slot)
            LogWriter.i(TAG, "Process slot $slot released")
        }
        LogWriter.flush(300L)
        super.onDestroy()
        if (isChangingConfigurations) {
            LogWriter.i(TAG, "onDestroy — skipping killProcess (config change)")
            return
        }
        android.os.Process.killProcess(android.os.Process.myPid())
    }

    private fun applyWindowInsetsPadding() {
        val ta = theme.obtainStyledAttributes(intArrayOf(android.R.attr.windowBackground))
        val bgDrawable = ta.getDrawable(0)
        ta.recycle()
        if (bgDrawable is android.graphics.drawable.ColorDrawable) {
            val bgColor = bgDrawable.color
            window.statusBarColor = bgColor
            window.navigationBarColor = bgColor
            val luminance = 0.299 * android.graphics.Color.red(bgColor) +
                0.587 * android.graphics.Color.green(bgColor) +
                0.114 * android.graphics.Color.blue(bgColor)
            val insetsController = androidx.core.view.WindowInsetsControllerCompat(window, window.decorView)
            insetsController.isAppearanceLightStatusBars = luminance > 128
        }

        val rootView = window.decorView.findViewById<android.view.View>(android.R.id.content)
        if (rootView != null) {
            androidx.core.view.ViewCompat.setOnApplyWindowInsetsListener(rootView) { view, insets ->
                val statusBars = insets.getInsets(androidx.core.view.WindowInsetsCompat.Type.statusBars())
                /*
                 * Align the inset padding to a whole dp boundary.  Android reports
                 * insets in physical px (e.g. 115px on a 3x-density screen =
                 * 38.3333dp); passing that through verbatim gives the ArkUI surface
                 * a fractional dp height (840 - 38.3333 = 801.6667dp).  HAPs that
                 * compute layout with integer-rounded dp (e.g. a 752dp pager
                 * inside a 752.6667dp list) then derive a negative padding and
                 * crash.  Rounding up to the next whole dp
                 * keeps the content area integer-aligned and still fully clears
                 * the system bar.
                 */
                val density = view.resources.displayMetrics.density
                val topPx = if (density > 0f)
                    (kotlin.math.ceil(statusBars.top / density).toInt() * density).toInt()
                else statusBars.top
                view.setPadding(0, topPx, 0, 0)
                insets
            }
        }
    }

    override fun onBackPressed() {
        Log.d(TAG, "onBackPressed")
        super.onBackPressed()
    }

    private fun applyHapTaskDescription(
        bundleName: String, moduleName: String, @Suppress("UNUSED_PARAMETER") abilityName: String
    ) {
        val fullModuleName = "$bundleName.$moduleName"
        val moduleDir = File(filesDir, "hap/$fullModuleName")
        val moduleJsonFile = File(moduleDir, "module.json")
        if (!moduleJsonFile.exists()) {
            setTitle(bundleName)
            return
        }
        // module.json parsing, resources.index lookup and icon decoding are
        // disk + decode work; do them off the UI thread so the first frame is
        // not delayed, then apply title/icon on the main thread.
        taskDescriptionExecutor.execute {
            var displayName = bundleName
            try {
                val json = JSONObject(moduleJsonFile.readText())
                val appObj = json.optJSONObject("app")
                val rawLabel = appObj?.optString("label", "") ?: ""
                if (rawLabel.isNotBlank()) {
                    if (rawLabel.startsWith("\$string:")) {
                        val key = rawLabel.removePrefix("\$string:")
                        val resolved = app.hackeris.hoa.hap.HapBundleLoader.parseStringFromIndex(moduleDir, key)
                        if (resolved != null) displayName = resolved
                    } else {
                        displayName = rawLabel
                    }
                }
            } catch (e: Exception) {
                LogWriter.e(TAG, "applyHapTaskDescription failed", e)
            }

            // Supply HoaDebugAgent with the module's entry page URL as a fallback
            // for the live ArkUI router page URL (which libhoa_debug resolves
            // per dump).  HAPs with a pages profile (module.json "pages":
            // "$profile:main_pages") expose their entry page as pages[0].
            try {
                val moduleConfig = app.hackeris.hoa.hap.HapBundleLoader.loadOrParseModuleConfig(moduleDir)
                val entryPage = moduleConfig?.pages?.firstOrNull()
                if (!entryPage.isNullOrBlank()) {
                    HoaDebugAgent.current()?.updatePageUrl(entryPage)
                    LogWriter.d(TAG, "applyHapTaskDescription: pageUrl fallback=$entryPage")
                }
            } catch (e: Exception) {
                LogWriter.w(TAG, "resolve entry page URL failed: ${e.message}")
            }

            val bitmap = app.hackeris.hoa.hap.HapBundleLoader.loadHapIcon(
                File(filesDir, "hap/$fullModuleName")
            )

            val finalName = displayName
            runOnUiThread {
                if (isFinishing || isDestroyed) return@runOnUiThread
                setTitle(finalName)
                @Suppress("DEPRECATION")
                if (bitmap != null) {
                    setTaskDescription(ActivityManager.TaskDescription(finalName, bitmap))
                } else {
                    setTaskDescription(ActivityManager.TaskDescription(finalName))
                }
                LogWriter.d(TAG, "applyHapTaskDescription: title=$finalName icon=${bitmap != null}")
            }
        }
    }

    // ============================================================
    // Preload all .so files from the HAP libs directory using the
    // validated ELF patch & topological dependency cache.
    // ============================================================
    private fun preloadNativeDeps(bundleName: String, moduleName: String, forceRepatch: Boolean) {
        val fullModuleName = "$bundleName.$moduleName"
        val libsDir = File(filesDir, "hap/$fullModuleName/libs")
        if (!libsDir.isDirectory) {
            LogWriter.d(TAG, "preloadNativeDeps: no libs dir at $libsDir")
            return
        }

        val nativeAbi = android.os.Build.SUPPORTED_ABIS[0]
        BootProfiler.beginPhase("elf_patch_and_load")
        val report = ElfPatchCache.prepareAndLoad(
            libsDir = libsDir,
            abi = nativeAbi,
            forceRepatch = forceRepatch
        )

        BootProfiler.setElfCacheStats(
            cacheHit = report.cacheHit,
            totalSo = report.totalSo,
            patchedSo = report.patchedSo
        )
        BootProfiler.mark(
            name = "elf_patch",
            detail = "${if (report.cacheHit) "cache=HIT" else "cache=MISS"} patched=${report.patchedSo}/${report.totalSo} (${report.patchDurationMs}ms)"
        )
        BootProfiler.mark(
            name = "native_so_load",
            detail = "loaded=${report.loaded.size}/${report.totalSo} passes=${report.passes} (${report.loadDurationMs}ms)",
            ok = report.failed.isEmpty()
        )
        BootProfiler.endPhase(
            name = "elf_patch_and_load",
            detail = "cache=${if (report.cacheHit) "HIT" else "MISS"} loaded=${report.loaded.size}/${report.totalSo}",
            ok = report.failed.isEmpty()
        )

        for (loaded in report.loaded) {
            BootProfiler.recordNativeLib(
                name = loaded.name,
                mode = "hapNativeLoad",
                ok = true,
                durationMs = loaded.durationMs
            )
            if (loaded.gotPatched > 0) {
                LogWriter.d(TAG, "preloadNativeDeps: loaded ${loaded.name} (pass ${loaded.pass}, got=${loaded.gotPatched})")
            }
        }

        // HAP startup tasks (appStartup) never run under ArkUI-X, so the
        // bundled MMKV store is never initialized and its first use aborts
        // the entry ability. Initialize it ourselves when the HAP ships it.
        val mmkvDir = File(filesDir, "mmkv").apply { mkdirs() }
        if (ElfPatcher.initMmkv(mmkvDir.absolutePath)) {
            LogWriter.d(TAG, "preloadNativeDeps: mmkv initialized at ${mmkvDir.absolutePath}")
        }

        for (failed in report.failed) {
            BootProfiler.recordNativeLib(
                name = failed.name,
                mode = "hapNativeLoad",
                ok = false,
                durationMs = 0L,
                error = failed.dlerror,
                needed = failed.needed
            )
            LogWriter.e(TAG, "preloadNativeDeps: UNRESOLVED ${failed.formatDiagnostic()}")
        }
    }

    private fun moduleExists(bundleName: String, moduleName: String): Boolean {
        val fullName = "$bundleName.$moduleName"
        val dynamicDir = File(filesDir, "hap/$fullName")
        return dynamicDir.isDirectory && dynamicDir.listFiles()?.isNotEmpty() == true
    }

    companion object {
        private const val TAG = "HOA.Ability"
        private var activeActivityRef: java.lang.ref.WeakReference<android.app.Activity>? = null

        // Single background worker for task-description (manifest/index/icon) work.
        private val taskDescriptionExecutor = java.util.concurrent.Executors.newSingleThreadExecutor { r ->
            Thread(r, "hoa-task-desc").apply { isDaemon = true }
        }

        @JvmStatic
        fun setKeepScreenOn(on: Boolean) {
            val act = activeActivityRef?.get() ?: return
            act.runOnUiThread {
                if (on) {
                    act.window.addFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                } else {
                    act.window.clearFlags(android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
                }
            }
        }
    }
}
