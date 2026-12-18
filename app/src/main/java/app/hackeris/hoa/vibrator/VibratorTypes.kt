package app.hackeris.hoa.vibrator

import kotlinx.serialization.Serializable
const val VIBRATOR_STATE_FILE_NAME = "hoa_vibrator_state.json"
const val VIBRATOR_LOCK_FILE_NAME = "hoa_vibrator_state.lock"
const val ACTION_VIBRATOR_SETTING_CHANGED = "app.hackeris.hoa.VIBRATOR_SETTING_CHANGED"
const val EXTRA_VIBRATOR_PASSTHROUGH_ENABLED = "enabled"
const val PREF_KEY_VIBRATOR_PASSTHROUGH = "vibrator_passthrough_enabled"

enum class HoaVibratorUsage(val code: Int, val label: String) {
    UNKNOWN(0, "unknown"),
    ALARM(1, "alarm"),
    RING(2, "ring"),
    NOTIFICATION(3, "notification"),
    COMMUNICATION(4, "communication"),
    TOUCH(5, "touch"),
    MEDIA(6, "media"),
    PHYSICAL_FEEDBACK(7, "physicalFeedback"),
    SIMULATE_REALITY(8, "simulateReality");

    companion object {
        fun fromCode(code: Int): HoaVibratorUsage =
            entries.firstOrNull { it.code == code } ?: UNKNOWN
    }
}

@Serializable
data class VibratorEvent(
    val seq: Long,
    val timestampMs: Long,
    val action: String,
    val mode: String,
    val durationMs: Long,
    val effectId: String = "",
    val loopCount: Int = 0,
    val intensity: Int = -1,
    val usage: Int = 0,
    val usageName: String = HoaVibratorUsage.fromCode(usage).label,
    val passthroughEnabled: Boolean,
    val androidVibrated: Boolean,
    val source: String,
    val timingsMs: List<Long> = emptyList(),
    val amplitudes: List<Int> = emptyList()
)

@Serializable
data class VibratorStatus(
    val passthroughEnabled: Boolean,
    val triggered: Boolean,
    val triggeredSinceSeq: Boolean,
    val active: Boolean,
    val triggerCount: Long,
    val totalEventCount: Long,
    val sequence: Long,
    val lastTriggeredAtMs: Long,
    val lastEvent: VibratorEvent?,
    val events: List<VibratorEvent>
)
