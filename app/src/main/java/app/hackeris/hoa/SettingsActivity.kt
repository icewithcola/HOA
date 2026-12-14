package app.hackeris.hoa

import android.app.AlertDialog
import android.content.BroadcastReceiver
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Bundle
import android.view.View
import android.widget.Button
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
import app.hackeris.hoa.hap.ElfPatchCache
import app.hackeris.hoa.logging.BootProfiler
import app.hackeris.hoa.logging.LogCollector
import app.hackeris.hoa.logging.PrivateLogSettings
import app.hackeris.hoa.vibrator.ACTION_VIBRATOR_SETTING_CHANGED
import app.hackeris.hoa.vibrator.EXTRA_VIBRATOR_PASSTHROUGH_ENABLED
import app.hackeris.hoa.vibrator.HoaVibratorBridge
import app.hackeris.hoa.vibrator.PREF_KEY_VIBRATOR_PASSTHROUGH
import app.hackeris.hoa.vibrator.VIBRATOR_STATE_FILE_NAME
import app.hackeris.hoa.vibrator.VibratorStateStore
import com.google.android.material.switchmaterial.SwitchMaterial
import java.io.File
import java.io.IOException

class SettingsActivity : AppCompatActivity() {

    private lateinit var store: VibratorStateStore
    private lateinit var privateLogSettings: PrivateLogSettings
    private lateinit var switchPrivateLogs: SwitchMaterial
    private lateinit var switchPassthrough: SwitchMaterial
    private lateinit var textStatus: TextView
    private lateinit var textHardware: TextView
    private lateinit var textDiagnosticsSummary: TextView
    private var updatingUi = false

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
        title = getString(R.string.settings_title)
        supportActionBar?.setDisplayHomeAsUpEnabled(true)

        store = VibratorStateStore(File(filesDir, VIBRATOR_STATE_FILE_NAME))
        privateLogSettings = PrivateLogSettings.from(this)
        switchPrivateLogs = findViewById(R.id.switch_show_private_logs)
        switchPrivateLogs.isChecked = privateLogSettings.isEnabled()
        switchPrivateLogs.setOnCheckedChangeListener { _, enabled ->
            if (updatingUi) return@setOnCheckedChangeListener
            try {
                privateLogSettings.setEnabled(enabled)
            } catch (_: IOException) {
                applyPrivateLogState()
                Toast.makeText(this, R.string.settings_private_logs_save_failed, Toast.LENGTH_SHORT).show()
            }
        }
        switchPassthrough = findViewById(R.id.switch_vibrator_passthrough)
        textStatus = findViewById(R.id.text_vibrator_status)
        textHardware = findViewById(R.id.text_vibrator_hardware)
        textDiagnosticsSummary = findViewById(R.id.text_diagnostics_summary)

        val row = findViewById<View>(R.id.row_vibrator_passthrough)
        row.setOnClickListener {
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

        findViewById<Button>(R.id.btn_settings_copy_diagnostics).setOnClickListener {
            Thread {
                val report = LogCollector.buildDiagnosticText(this)
                runOnUiThread {
                    val cm = getSystemService(ClipboardManager::class.java)
                    cm?.setPrimaryClip(ClipData.newPlainText("HOA Diagnostics", report))
                    Toast.makeText(this, R.string.toast_diagnostics_copied, Toast.LENGTH_SHORT).show()
                }
            }.start()
        }

        findViewById<Button>(R.id.btn_settings_export_logs).setOnClickListener {
            Toast.makeText(this, R.string.toast_logs_exporting, Toast.LENGTH_SHORT).show()
            LogCollector.export(
                this,
                onComplete = { path ->
                    runOnUiThread {
                        AlertDialog.Builder(this)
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

        findViewById<Button>(R.id.btn_settings_clear_elf_cache).setOnClickListener {
            val cleared = ElfPatchCache.invalidateAll(File(filesDir, "hap"))
            val msg = if (cleared > 0) {
                getString(R.string.toast_elf_cache_cleared_fmt, cleared)
            } else {
                getString(R.string.toast_elf_cache_empty)
            }
            Toast.makeText(this, msg, Toast.LENGTH_SHORT).show()
            refreshDiagnosticsSummary()
        }

        applyUiState(store.isPassthroughEnabled())
        refreshDiagnosticsSummary()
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
        refreshDiagnosticsSummary()
    }

    override fun onStop() {
        try {
            unregisterReceiver(settingReceiver)
        } catch (_: Exception) {
        }
        super.onStop()
    }

    override fun onSupportNavigateUp(): Boolean {
        finish()
        return true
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
        getSharedPreferences("hoa_prefs", MODE_PRIVATE)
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
            switchPrivateLogs.isChecked = privateLogSettings.isEnabled()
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
}
