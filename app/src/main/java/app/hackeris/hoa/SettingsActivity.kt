package app.hackeris.hoa

import android.content.BroadcastReceiver
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.res.ColorStateList
import android.net.Uri
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.provider.Settings
import android.text.InputType
import android.view.View
import android.widget.EditText
import android.widget.FrameLayout
import android.widget.ImageButton
import android.widget.ScrollView
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import androidx.core.content.pm.PackageInfoCompat
import app.hackeris.hoa.control.DEFAULT_HAP_CONTROL_PORT
import app.hackeris.hoa.control.HapControlService
import app.hackeris.hoa.debug.DebugControlService
import app.hackeris.hoa.debug.DEFAULT_DEBUG_PORT
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.hdc.DEFAULT_PORT
import app.hackeris.hoa.hdc.HdcService
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogCollector
import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.sensor.DEFAULT_SENSOR_PORT
import app.hackeris.hoa.sensor.SensorControlService
import app.hackeris.hoa.vibrator.ACTION_VIBRATOR_SETTING_CHANGED
import app.hackeris.hoa.vibrator.EXTRA_VIBRATOR_PASSTHROUGH_ENABLED
import app.hackeris.hoa.vibrator.HoaVibratorBridge
import app.hackeris.hoa.vibrator.PREF_KEY_VIBRATOR_PASSTHROUGH
import app.hackeris.hoa.vibrator.VIBRATOR_STATE_FILE_NAME
import app.hackeris.hoa.vibrator.VibratorStateStore
import com.google.android.material.appbar.MaterialToolbar
import com.google.android.material.button.MaterialButton
import com.google.android.material.button.MaterialButtonToggleGroup
import com.google.android.material.dialog.MaterialAlertDialogBuilder
import com.google.android.material.switchmaterial.SwitchMaterial
import java.io.File
import java.io.IOException

class SettingsActivity : AppCompatActivity() {

    private data class ServiceRowSpec(
        val serviceClass: Class<*>,
        val enabledPrefKey: String,
        val prefKey: String,
        val defaultPort: Int,
        val extraPortKey: String?,
        val supportsLivePortRebind: Boolean,
        val portTitleRes: Int,
        val portMsgRes: Int,
        val portInvalidRes: Int,
        val startedToastRes: Int,
        val stoppedToastRes: Int,
        val switchView: SwitchMaterial,
        val badgeView: TextView,
        val portButton: ImageButton
    )

    private lateinit var store: VibratorStateStore
    private lateinit var privateLogSettings: PrivateLogSettings
    private lateinit var modeToggle: MaterialButtonToggleGroup
    private lateinit var btnModeUser: MaterialButton
    private lateinit var btnModeDeveloper: MaterialButton
    private lateinit var scrollView: ScrollView
    private lateinit var containerUser: View
    private lateinit var containerDeveloper: View

    private lateinit var switchPrivateLogs: SwitchMaterial
    private lateinit var switchPassthrough: SwitchMaterial
    private lateinit var textStatus: TextView
    private lateinit var textHardware: TextView
    private lateinit var textDiagnosticsSummary: TextView
    private lateinit var serviceSpecs: List<ServiceRowSpec>

    private val mainHandler = Handler(Looper.getMainLooper())
    private var updatingUi = false
    private var currentTab = TAB_USER

    private val settingReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            if (intent?.action == PrivateLogSettings.ACTION_CHANGED) {
                applyPrivateLogState()
                return
            }
            val enabled = intent?.getBooleanExtra(
                EXTRA_VIBRATOR_PASSTHROUGH_ENABLED,
                store.isPassthroughEnabled()
            ) ?: store.isPassthroughEnabled()
            applyUiState(enabled)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_settings)

        val toolbar = findViewById<MaterialToolbar>(R.id.settings_toolbar)
        setSupportActionBar(toolbar)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)
        toolbar.setNavigationOnClickListener { finish() }

        DevServiceDefaults.ensureDefaultsAndStartServices(this)

        store = VibratorStateStore(File(filesDir, VIBRATOR_STATE_FILE_NAME))
        privateLogSettings = PrivateLogSettings.from(this)

        modeToggle = findViewById(R.id.settings_mode_toggle)
        btnModeUser = findViewById(R.id.btn_mode_user)
        btnModeDeveloper = findViewById(R.id.btn_mode_developer)
        scrollView = findViewById(R.id.settings_scroll)
        containerUser = findViewById(R.id.container_user_settings)
        containerDeveloper = findViewById(R.id.container_developer_settings)

        setupModeSwitcher(savedInstanceState)
        setupUserSection()
        setupDeveloperSection()

        applyUiState(store.isPassthroughEnabled())
        applyPrivateLogState()
        refreshServiceStates()
        refreshDiagnosticsSummary()

        if (serviceSpecs.any {
                DevServiceDefaults.isServiceEnabledByDefault(this, it.enabledPrefKey) &&
                    !DevServiceDefaults.isServiceRunning(this, it.serviceClass.name)
            }
        ) {
            mainHandler.postDelayed({
                if (!isFinishing && !isDestroyed) {
                    refreshServiceStates()
                }
            }, 300L)
        }
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        outState.putString(KEY_ACTIVE_TAB, currentTab)
    }

    override fun onStart() {
        super.onStart()
        ContextCompat.registerReceiver(
            this,
            settingReceiver,
            IntentFilter(ACTION_VIBRATOR_SETTING_CHANGED).apply {
                addAction(PrivateLogSettings.ACTION_CHANGED)
            },
            ContextCompat.RECEIVER_NOT_EXPORTED
        )
    }

    override fun onResume() {
        super.onResume()
        applyUiState(store.isPassthroughEnabled())
        applyPrivateLogState()
        refreshServiceStates()
        refreshDiagnosticsSummary()
    }

    override fun onStop() {
        try {
            unregisterReceiver(settingReceiver)
        } catch (_: Exception) {
        }
        super.onStop()
    }

    override fun onDestroy() {
        mainHandler.removeCallbacksAndMessages(null)
        super.onDestroy()
    }

    override fun onSupportNavigateUp(): Boolean {
        finish()
        return true
    }

    private fun setupModeSwitcher(savedInstanceState: Bundle?) {
        val initialTab = savedInstanceState?.getString(KEY_ACTIVE_TAB)
            ?: intent.getStringExtra(EXTRA_INITIAL_TAB)
            ?: TAB_USER

        modeToggle.addOnButtonCheckedListener { _, checkedId, isChecked ->
            if (isChecked) {
                applyMode(checkedId == R.id.btn_mode_developer)
            }
        }

        val startInDev = initialTab == TAB_DEVELOPER
        modeToggle.check(if (startInDev) R.id.btn_mode_developer else R.id.btn_mode_user)
        applyMode(startInDev)
    }

    private fun applyMode(isDeveloper: Boolean) {
        currentTab = if (isDeveloper) TAB_DEVELOPER else TAB_USER
        containerUser.visibility = if (isDeveloper) View.GONE else View.VISIBLE
        containerDeveloper.visibility = if (isDeveloper) View.VISIBLE else View.GONE

        styleModeButton(btnModeUser, selected = !isDeveloper)
        styleModeButton(btnModeDeveloper, selected = isDeveloper)

        if (isDeveloper) {
            refreshServiceStates()
            refreshDiagnosticsSummary()
        }
    }

    private fun styleModeButton(button: MaterialButton, selected: Boolean) {
        val bgColor = getColor(
            if (selected) R.color.hoa_primary_container else R.color.hoa_surface_container_lowest
        )
        val fgColor = getColor(
            if (selected) R.color.hoa_on_primary_container else R.color.hoa_on_surface_variant
        )
        val strokeColor = getColor(
            if (selected) R.color.hoa_primary else R.color.hoa_outline_variant
        )
        button.backgroundTintList = ColorStateList.valueOf(bgColor)
        button.setTextColor(fgColor)
        button.iconTint = ColorStateList.valueOf(fgColor)
        button.strokeColor = ColorStateList.valueOf(strokeColor)
    }

    private fun setupUserSection() {
        switchPassthrough = findViewById(R.id.switch_vibrator_passthrough)
        textStatus = findViewById(R.id.text_vibrator_status)
        textHardware = findViewById(R.id.text_vibrator_hardware)

        findViewById<View>(R.id.row_vibrator_passthrough).setOnClickListener {
            switchPassthrough.toggle()
        }

        switchPassthrough.setOnCheckedChangeListener { _, isChecked ->
            if (updatingUi) return@setOnCheckedChangeListener
            onUserTogglePassthrough(isChecked)
        }

        textHardware.setText(
            if (HoaVibratorBridge.hasHardwareVibrator(this)) {
                R.string.settings_vibrator_hw_available
            } else {
                R.string.settings_vibrator_hw_unavailable
            }
        )

        findViewById<View>(R.id.row_permissions).setOnClickListener {
            showPermissionsDialog()
        }

        findViewById<View>(R.id.row_check_update).setOnClickListener {
            UpdateChecker.check(this) { result ->
                if (!isFinishing && !isDestroyed) {
                    UpdateChecker.showResult(this, result)
                }
            }
        }

        findViewById<View>(R.id.row_feedback).setOnClickListener {
            showFeedbackDialog()
        }

        val versionText = findViewById<TextView>(R.id.text_app_version)
        try {
            val info = packageManager.getPackageInfo(packageName, 0)
            val versionName = info.versionName ?: "-"
            val versionCode = PackageInfoCompat.getLongVersionCode(info)
            versionText.text = getString(R.string.settings_app_version_fmt, versionName, versionCode)
        } catch (_: Exception) {
            versionText.text = "-"
        }

        findViewById<View>(R.id.card_developer_options).setOnClickListener {
            modeToggle.check(R.id.btn_mode_developer)
            scrollView.post { scrollView.scrollTo(0, 0) }
        }
    }

    private fun setupDeveloperSection() {
        serviceSpecs = listOf(
            ServiceRowSpec(
                serviceClass = HdcService::class.java,
                enabledPrefKey = DevServiceDefaults.PREF_HDC_ENABLED,
                prefKey = HdcService.KEY_PORT,
                defaultPort = DEFAULT_PORT,
                extraPortKey = null,
                supportsLivePortRebind = false,
                portTitleRes = R.string.dialog_hdc_port_title,
                portMsgRes = R.string.dialog_hdc_port_msg,
                portInvalidRes = R.string.toast_hdc_invalid_port,
                startedToastRes = R.string.toast_hdc_started,
                stoppedToastRes = R.string.toast_hdc_stopped,
                switchView = findViewById(R.id.switch_hdc_service),
                badgeView = findViewById(R.id.badge_hdc_status),
                portButton = findViewById(R.id.btn_hdc_port)
            ),
            ServiceRowSpec(
                serviceClass = SensorControlService::class.java,
                enabledPrefKey = DevServiceDefaults.PREF_SENSOR_ENABLED,
                prefKey = SensorControlService.KEY_PORT,
                defaultPort = DEFAULT_SENSOR_PORT,
                extraPortKey = SensorControlService.EXTRA_PORT,
                supportsLivePortRebind = true,
                portTitleRes = R.string.dialog_sensor_port_title,
                portMsgRes = R.string.dialog_sensor_port_msg,
                portInvalidRes = R.string.toast_sensor_invalid_port,
                startedToastRes = R.string.toast_sensor_started,
                stoppedToastRes = R.string.toast_sensor_stopped,
                switchView = findViewById(R.id.switch_sensor_service),
                badgeView = findViewById(R.id.badge_sensor_status),
                portButton = findViewById(R.id.btn_sensor_port)
            ),
            ServiceRowSpec(
                serviceClass = HapControlService::class.java,
                enabledPrefKey = DevServiceDefaults.PREF_HAP_CONTROL_ENABLED,
                prefKey = HapControlService.KEY_PORT,
                defaultPort = DEFAULT_HAP_CONTROL_PORT,
                extraPortKey = HapControlService.EXTRA_PORT,
                supportsLivePortRebind = true,
                portTitleRes = R.string.dialog_hap_control_port_title,
                portMsgRes = R.string.dialog_hap_control_port_msg,
                portInvalidRes = R.string.toast_hap_control_invalid_port,
                startedToastRes = R.string.toast_hap_control_started,
                stoppedToastRes = R.string.toast_hap_control_stopped,
                switchView = findViewById(R.id.switch_hap_control_service),
                badgeView = findViewById(R.id.badge_hap_control_status),
                portButton = findViewById(R.id.btn_hap_control_port)
            ),
            ServiceRowSpec(
                serviceClass = DebugControlService::class.java,
                enabledPrefKey = DevServiceDefaults.PREF_DEBUG_CONTROL_ENABLED,
                prefKey = DebugControlService.KEY_PORT,
                defaultPort = DEFAULT_DEBUG_PORT,
                extraPortKey = DebugControlService.EXTRA_PORT,
                supportsLivePortRebind = true,
                portTitleRes = R.string.dialog_debug_control_port_title,
                portMsgRes = R.string.dialog_debug_control_port_msg,
                portInvalidRes = R.string.toast_debug_control_invalid_port,
                startedToastRes = R.string.toast_debug_control_started,
                stoppedToastRes = R.string.toast_debug_control_stopped,
                switchView = findViewById(R.id.switch_debug_control_service),
                badgeView = findViewById(R.id.badge_debug_control_status),
                portButton = findViewById(R.id.btn_debug_control_port)
            )
        )

        for (spec in serviceSpecs) {
            spec.switchView.setOnCheckedChangeListener { _, isChecked ->
                if (updatingUi) return@setOnCheckedChangeListener
                onToggleService(spec, isChecked)
            }
            spec.portButton.setOnClickListener { showPortDialog(spec) }
            spec.badgeView.setOnClickListener { showPortDialog(spec) }
        }

        switchPrivateLogs = findViewById(R.id.switch_show_private_logs)
        findViewById<View>(R.id.row_private_logs).setOnClickListener {
            switchPrivateLogs.toggle()
        }
        switchPrivateLogs.setOnCheckedChangeListener { _, enabled ->
            if (updatingUi) return@setOnCheckedChangeListener
            try {
                privateLogSettings.setEnabled(enabled)
            } catch (_: IOException) {
                applyPrivateLogState()
                Toast.makeText(this, R.string.settings_private_logs_save_failed, Toast.LENGTH_SHORT).show()
            }
        }

        textDiagnosticsSummary = findViewById(R.id.text_diagnostics_summary)

        findViewById<MaterialButton>(R.id.btn_settings_copy_diagnostics).setOnClickListener {
            Thread {
                val report = LogCollector.buildDiagnosticText(this)
                runOnUiThread {
                    val cm = getSystemService(ClipboardManager::class.java)
                    cm?.setPrimaryClip(ClipData.newPlainText("HOA Diagnostics", report))
                    Toast.makeText(this, R.string.toast_diagnostics_copied, Toast.LENGTH_SHORT).show()
                }
            }.start()
        }

        findViewById<MaterialButton>(R.id.btn_settings_export_logs).setOnClickListener {
            exportLogsWithDialog()
        }

        findViewById<MaterialButton>(R.id.btn_settings_clear_elf_cache).setOnClickListener {
            val cleared = ElfPatchCache.invalidateAll(File(filesDir, "hap"))
            val msg = if (cleared > 0) {
                getString(R.string.toast_elf_cache_cleared_fmt, cleared)
            } else {
                getString(R.string.toast_elf_cache_empty)
            }
            Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
            refreshDiagnosticsSummary()
        }

        findViewById<MaterialButton>(R.id.btn_settings_open_dev_test).setOnClickListener {
            startActivity(Intent(this, DevTestActivity::class.java))
        }
    }

    private fun getSavedPort(spec: ServiceRowSpec): Int {
        val prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
        val saved = prefs.getInt(spec.prefKey, spec.defaultPort)
        return if (saved in 1024..65535) saved else spec.defaultPort
    }

    private fun buildServiceIntent(spec: ServiceRowSpec, port: Int): Intent {
        return Intent(this, spec.serviceClass).apply {
            if (spec.extraPortKey != null) {
                putExtra(spec.extraPortKey, port)
            }
        }
    }

    private fun onToggleService(spec: ServiceRowSpec, enable: Boolean) {
        val port = getSavedPort(spec)
        DevServiceDefaults.setServiceEnabled(this, spec.enabledPrefKey, enable)
        if (enable) {
            DevServiceDefaults.startCompatForegroundService(this, buildServiceIntent(spec, port))
            updateServiceBadge(spec, running = true, port = port)
            Toast.makeText(this, getString(spec.startedToastRes, port), Toast.LENGTH_SHORT).show()
        } else {
            stopService(Intent(this, spec.serviceClass))
            updateServiceBadge(spec, running = false, port = port)
            Toast.makeText(this, spec.stoppedToastRes, Toast.LENGTH_SHORT).show()
        }
    }

    private fun showPortDialog(spec: ServiceRowSpec) {
        val prefs = getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
        val currentPort = getSavedPort(spec)
        val input = EditText(this).apply {
            inputType = InputType.TYPE_CLASS_NUMBER
            setText(currentPort.toString())
            setSelection(text.length)
        }
        val px20 = (20 * resources.displayMetrics.density).toInt()
        val px8 = (8 * resources.displayMetrics.density).toInt()
        val container = FrameLayout(this).apply {
            setPadding(px20, px8, px20, 0)
            addView(input)
        }
        MaterialAlertDialogBuilder(this)
            .setTitle(spec.portTitleRes)
            .setMessage(spec.portMsgRes)
            .setView(container)
            .setPositiveButton(android.R.string.ok) { _, _ ->
                val port = input.text.toString().toIntOrNull()
                if (port == null || port !in 1024..65535) {
                    Toast.makeText(this, spec.portInvalidRes, Toast.LENGTH_SHORT).show()
                    return@setPositiveButton
                }
                prefs.edit().putInt(spec.prefKey, port).apply()
                val running = DevServiceDefaults.isServiceRunning(this, spec.serviceClass.name)
                if (running && port != currentPort) {
                    if (spec.supportsLivePortRebind) {
                        DevServiceDefaults.startCompatForegroundService(this, buildServiceIntent(spec, port))
                        updateServiceBadge(spec, running = true, port = port)
                    } else {
                        stopService(Intent(this, spec.serviceClass))
                        updateServiceBadge(spec, running = true, port = port)
                        mainHandler.postDelayed({
                            if (!isFinishing && !isDestroyed) {
                                DevServiceDefaults.startCompatForegroundService(this, buildServiceIntent(spec, port))
                                refreshServiceStates()
                            }
                        }, 150L)
                    }
                    Toast.makeText(this, getString(R.string.toast_service_restarted_fmt, port), Toast.LENGTH_SHORT).show()
                } else {
                    updateServiceBadge(spec, running = running, port = port)
                    Toast.makeText(this, getString(R.string.toast_service_port_saved_fmt, port), Toast.LENGTH_SHORT).show()
                }
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun refreshServiceStates() {
        updatingUi = true
        try {
            for (spec in serviceSpecs) {
                val running = DevServiceDefaults.isServiceRunning(this, spec.serviceClass.name)
                val port = getSavedPort(spec)
                if (spec.switchView.isChecked != running) {
                    spec.switchView.isChecked = running
                }
                updateServiceBadge(spec, running, port)
            }
        } finally {
            updatingUi = false
        }
    }

    private fun updateServiceBadge(spec: ServiceRowSpec, running: Boolean, port: Int) {
        spec.badgeView.setBackgroundResource(
            if (running) R.drawable.bg_badge_running else R.drawable.bg_badge_stopped
        )
        spec.badgeView.setTextColor(
            getColor(if (running) R.color.hoa_status_running else R.color.hoa_status_stopped)
        )
        spec.badgeView.text = getString(
            if (running) R.string.settings_service_status_running_fmt
            else R.string.settings_service_status_stopped_fmt,
            port
        )
    }

    private fun showPermissionsDialog() {
        MaterialAlertDialogBuilder(this)
            .setTitle(R.string.dialog_permissions_title)
            .setMessage(R.string.dialog_permissions_msg)
            .setPositiveButton(R.string.dialog_permissions_go) { _, _ ->
                val intent = Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS).apply {
                    data = Uri.parse("package:$packageName")
                }
                startActivity(intent)
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun showFeedbackDialog() {
        val items = arrayOf(
            getString(R.string.dialog_feedback_export_logs),
            getString(R.string.dialog_feedback_gitcode),
            getString(R.string.dialog_feedback_github)
        )
        MaterialAlertDialogBuilder(this)
            .setTitle(R.string.dialog_feedback_title)
            .setItems(items) { _, which ->
                when (which) {
                    0 -> exportLogsWithDialog()
                    1 -> startActivity(
                        Intent(Intent.ACTION_VIEW, Uri.parse("https://gitcode.com/harmony-on-android/HOA/issues"))
                    )
                    2 -> startActivity(
                        Intent(Intent.ACTION_VIEW, Uri.parse("https://github.com/harmony-on-android/HOA/issues"))
                    )
                }
            }
            .setNegativeButton(android.R.string.cancel, null)
            .show()
    }

    private fun exportLogsWithDialog() {
        Toast.makeText(this, R.string.toast_logs_exporting, Toast.LENGTH_SHORT).show()
        LogCollector.export(
            this,
            onComplete = { path ->
                runOnUiThread {
                    if (isFinishing || isDestroyed) return@runOnUiThread
                    MaterialAlertDialogBuilder(this)
                        .setTitle(R.string.toast_logs_exported)
                        .setMessage(path)
                        .setPositiveButton(R.string.dialog_share) { _, _ ->
                            LogCollector.share(this, path)
                        }
                        .setNegativeButton(android.R.string.ok, null)
                        .show()
                }
            },
            onError = { err ->
                runOnUiThread {
                    Toast.makeText(this, getString(R.string.toast_logs_export_failed, err), Toast.LENGTH_LONG).show()
                }
            }
        )
    }

    private fun refreshDiagnosticsSummary() {
        val slots = ProcessSlotManager.getSlotStatus(this).filter { it.state != "free" }
        val cacheStats = ElfPatchCache.collectAllStats(File(filesDir, "hap"))
        val mainBoot = BootProfiler.snapshot().takeIf { !it.isHapProcess && it.phases.isNotEmpty() }
            ?: BootProfiler.loadLastMainBoot(filesDir)
        val hapBoot = BootProfiler.loadLastHapBoot(filesDir)

        textDiagnosticsSummary.text = buildString {
            append("Process slots: ${slots.size}/${ProcessSlotManager.MAX_SLOTS} active\n")
            for (s in slots) {
                append("  • :hap${s.slot} pid=${s.pid ?: "-"} ${s.bundleName ?: "?"}")
                if (s.rssKb != null) append(" ${"%.1f".format(s.rssKb / 1024.0)}MB")
                if (s.uptimeMs != null) append(" ${s.uptimeMs / 1000L}s")
                append('\n')
            }
            append("ELF patch cache: ${cacheStats.cachedModules}/${cacheStats.totalModulesWithSo} modules")
            append(" (${cacheStats.totalCachedSoFiles} .so)\n")
            if (mainBoot != null) {
                append("Main boot: ${mainBoot.totalDurationMs}ms\n")
            }
            if (hapBoot != null) {
                append("Last HAP boot: ${hapBoot.bundleName}/${hapBoot.moduleName} ${hapBoot.totalDurationMs}ms")
                hapBoot.elfCacheHit?.let { append(" (cache=${if (it) "HIT" else "MISS"})") }
                if (hapBoot.failedLibsCount > 0) append(" [${hapBoot.failedLibsCount} lib FAIL]")
            } else {
                append("Last HAP boot: none recorded")
            }
        }
    }

    private fun onUserTogglePassthrough(enabled: Boolean) {
        store.setPassthroughEnabled(enabled)
        getSharedPreferences(PREFS_NAME, MODE_PRIVATE)
            .edit()
            .putBoolean(PREF_KEY_VIBRATOR_PASSTHROUGH, enabled)
            .apply()
        if (!enabled) {
            HoaVibratorBridge.cancelHardwareOnly(this)
        }
        applyUiState(enabled)
    }

    private fun applyPrivateLogState() {
        updatingUi = true
        try {
            if (switchPrivateLogs.isChecked != privateLogSettings.isEnabled()) {
                switchPrivateLogs.isChecked = privateLogSettings.isEnabled()
            }
        } finally {
            updatingUi = false
        }
    }

    private fun applyUiState(enabled: Boolean) {
        updatingUi = true
        try {
            if (switchPassthrough.isChecked != enabled) {
                switchPassthrough.isChecked = enabled
            }
            textStatus.setText(
                if (enabled) R.string.settings_vibrator_status_on
                else R.string.settings_vibrator_status_off
            )
        } finally {
            updatingUi = false
        }
    }

    companion object {
        private const val PREFS_NAME = "hoa_prefs"
        private const val KEY_ACTIVE_TAB = "active_tab"
        const val EXTRA_INITIAL_TAB = "extra_initial_tab"
        const val TAB_USER = "user"
        const val TAB_DEVELOPER = "developer"
    }
}
