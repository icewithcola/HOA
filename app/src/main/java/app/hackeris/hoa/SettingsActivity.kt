package app.hackeris.hoa

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Bundle
import android.view.View
import android.widget.TextView
import android.widget.Toast
import androidx.appcompat.app.AppCompatActivity
import androidx.core.content.ContextCompat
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

        applyUiState(store.isPassthroughEnabled())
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
