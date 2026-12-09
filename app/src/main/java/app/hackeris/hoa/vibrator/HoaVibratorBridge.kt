package app.hackeris.hoa.vibrator

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.VibrationEffect
import android.os.Vibrator
import android.os.VibratorManager
import android.util.Log
import org.json.JSONObject
import java.io.File
import java.util.Locale
import kotlin.math.roundToInt

/**
 * Unified Android vibrator bridge for both ArkTS (@ohos.vibrator via
 * VibratorPlugin.java) and C NDK (libohvibrator.z.so via vibrator_jni.c).
 *
 * Always records every vibration/cancel invocation into [VibratorStateStore],
 * and forwards to Android's physical Vibrator only when passthrough is enabled.
 */
object HoaVibratorBridge {

    private const val TAG = "HOA.Vibrator"
    private const val MAX_VIBRATOR_TIME_MS = 1_800_000L
    private const val MAX_LOOP_COUNT = 100
    private const val DEFAULT_CUSTOM_PULSE_MS = 100L

    private const val VIBRATE_SUCCESS = 0
    private const val PARAMETER_ERROR = 401
    private const val IS_NOT_SUPPORTED = 801

    private data class PresetSpec(
        val durationMs: Long,
        val amplitude: Int,
        val pulseCount: Int = 1
    )

    private val presetTable = mapOf(
        "haptic.clock.timer" to PresetSpec(300L, 204, 1),
        "haptic.effect.soft" to PresetSpec(10L, 10, 1),
        "haptic.effect.hard" to PresetSpec(50L, 80, 1),
        "haptic.effect.sharp" to PresetSpec(20L, 50, 1),
        "haptic.notice.success" to PresetSpec(400L, 204, 2),
        "haptic.notice.fail" to PresetSpec(400L, 255, 2),
        "haptic.notice.warning" to PresetSpec(500L, 255, 3),
        "haptic.long_press.light" to PresetSpec(80L, 180, 1),
        "haptic.long_press.medium" to PresetSpec(80L, 255, 1),
        "haptic.slide.light" to PresetSpec(10L, 128, 1),
        "haptic.drag" to PresetSpec(15L, 180, 1),
        "haptic.threshold" to PresetSpec(20L, 200, 1),
        "haptic.charging" to PresetSpec(100L, 180, 1)
    )

    private val lock = Any()

    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var store: VibratorStateStore? = null

    @Volatile
    private var nativeBound = false

    fun init(context: Context) {
        val ctx = context.applicationContext ?: context
        synchronized(lock) {
            appContext = ctx
            if (store == null) {
                store = VibratorStateStore(File(ctx.filesDir, VIBRATOR_STATE_FILE_NAME))
            }
        }
    }

    fun bindNative() {
        synchronized(lock) {
            if (nativeBound) return
            try {
                nativeBindBridge(this)
                nativeBound = true
            } catch (e: UnsatisfiedLinkError) {
                Log.e(TAG, "libohvibrator.z JNI bind failed", e)
            }
        }
    }

    private fun ensureStore(context: Context?): VibratorStateStore? {
        store?.let { return it }
        val ctx = context?.applicationContext ?: context ?: appContext ?: return null
        init(ctx)
        return store
    }

    private fun resolveContext(context: Context?): Context? =
        context?.applicationContext ?: context ?: appContext

    private fun getAndroidVibrator(context: Context): Vibrator? {
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val vm = context.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
                vm?.defaultVibrator
            } else {
                @Suppress("DEPRECATION")
                context.getSystemService(Context.VIBRATOR_SERVICE) as? Vibrator
            }
        } catch (e: Exception) {
            Log.w(TAG, "Failed to obtain Vibrator service", e)
            null
        }
    }

    fun hasHardwareVibrator(context: Context?): Boolean {
        val ctx = resolveContext(context) ?: return false
        return try {
            getAndroidVibrator(ctx)?.hasVibrator() == true
        } catch (_: Exception) {
            false
        }
    }

    fun getPrimaryVibratorId(context: Context?): Int {
        val ctx = resolveContext(context) ?: return 0
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            try {
                val vm = ctx.getSystemService(Context.VIBRATOR_MANAGER_SERVICE) as? VibratorManager
                val ids = vm?.vibratorIds
                if (ids != null && ids.isNotEmpty()) {
                    return ids[0]
                }
            } catch (_: Exception) {
            }
        }
        return 0
    }

    fun cancelHardwareOnly(context: Context?) {
        val ctx = resolveContext(context) ?: return
        if (!hasVibratePermission(ctx)) return
        val vibrator = getAndroidVibrator(ctx) ?: return
        if (!vibrator.hasVibrator()) return
        try {
            vibrator.cancel()
        } catch (e: Exception) {
            Log.w(TAG, "cancelHardwareOnly failed: ${e.message}")
        }
    }

    fun isSupportedEffect(effectId: String?): Boolean {
        if (effectId.isNullOrEmpty()) return false
        return presetTable.containsKey(effectId)
    }

    fun getEffectDuration(effectId: String?): Long {
        if (effectId.isNullOrEmpty()) return 0L
        return presetTable[effectId]?.durationMs ?: 0L
    }

    fun getEffectAmplitude(effectId: String?): Int {
        if (effectId.isNullOrEmpty()) return 0
        return presetTable[effectId]?.amplitude ?: 0
    }

    fun vibrateTime(
        context: Context?,
        durationMs: Long,
        usage: Int,
        source: String = "arkts"
    ): Int {
        if (durationMs <= 0L || durationMs > MAX_VIBRATOR_TIME_MS) {
            return PARAMETER_ERROR
        }
        val ctx = resolveContext(context)
        val activeStore = ensureStore(ctx)
        val passthrough = activeStore?.isPassthroughEnabled() ?: true

        var androidVibrated = false
        if (passthrough && ctx != null) {
            androidVibrated = triggerOneShotHardware(ctx, durationMs, VibrationEffect.DEFAULT_AMPLITUDE)
        }

        activeStore?.recordVibrate(
            mode = "time",
            durationMs = durationMs,
            loopCount = 1,
            intensity = -1,
            usage = usage,
            passthroughEnabled = passthrough,
            androidVibrated = androidVibrated,
            source = source
        )
        Log.i(
            TAG,
            "vibrateTime: source=$source durationMs=$durationMs usage=$usage passthrough=$passthrough androidVibrated=$androidVibrated"
        )
        return VIBRATE_SUCCESS
    }

    fun vibratePreset(
        context: Context?,
        effectId: String?,
        loopCount: Int,
        usage: Int,
        source: String = "arkts"
    ): Int {
        if (effectId.isNullOrEmpty()) return PARAMETER_ERROR
        val spec = presetTable[effectId] ?: return IS_NOT_SUPPORTED
        val safeLoop = loopCount.coerceIn(1, MAX_LOOP_COUNT)

        val pulses = safeLoop * spec.pulseCount
        val pulseDuration = (spec.durationMs / spec.pulseCount).coerceAtLeast(1L)
        val arraySize = pulses * 2
        val timings = LongArray(arraySize)
        val amplitudes = IntArray(arraySize)
        for (i in 0 until arraySize step 2) {
            timings[i] = pulseDuration
            amplitudes[i] = spec.amplitude.coerceIn(1, 255)
            timings[i + 1] = pulseDuration
            amplitudes[i + 1] = 0
        }
        val totalDurationMs = timings.sum()

        val ctx = resolveContext(context)
        val activeStore = ensureStore(ctx)
        val passthrough = activeStore?.isPassthroughEnabled() ?: true

        var androidVibrated = false
        if (passthrough && ctx != null) {
            androidVibrated = triggerWaveformHardware(ctx, timings, amplitudes, -1)
        }

        activeStore?.recordVibrate(
            mode = "preset",
            durationMs = totalDurationMs,
            effectId = effectId,
            loopCount = safeLoop,
            intensity = spec.amplitude,
            usage = usage,
            passthroughEnabled = passthrough,
            androidVibrated = androidVibrated,
            source = source,
            timingsMs = timings.toList(),
            amplitudes = amplitudes.toList()
        )
        Log.i(
            TAG,
            "vibratePreset: source=$source effect=$effectId loop=$safeLoop durationMs=$totalDurationMs passthrough=$passthrough androidVibrated=$androidVibrated"
        )
        return VIBRATE_SUCCESS
    }

    fun vibratePattern(
        context: Context?,
        timings: LongArray?,
        amplitudes: IntArray?,
        repeat: Int,
        usage: Int,
        source: String = "arkts"
    ): Int {
        if (timings == null || timings.isEmpty()) {
            return PARAMETER_ERROR
        }

        val safeTimings = LongArray(timings.size) { i -> timings[i].coerceAtLeast(0L) }
        val totalDurationMs = safeTimings.sum()
        if (totalDurationMs <= 0L) {
            return PARAMETER_ERROR
        }

        val safeAmps = if (amplitudes != null && amplitudes.size == safeTimings.size) {
            IntArray(amplitudes.size) { i -> amplitudes[i].coerceIn(0, 255) }
        } else {
            null
        }
        val safeRepeat = if (repeat in 0 until safeTimings.size) repeat else -1

        val ctx = resolveContext(context)
        val activeStore = ensureStore(ctx)
        val passthrough = activeStore?.isPassthroughEnabled() ?: true

        var androidVibrated = false
        if (passthrough && ctx != null) {
            androidVibrated = triggerWaveformHardware(ctx, safeTimings, safeAmps, safeRepeat)
        }

        activeStore?.recordVibrate(
            mode = "pattern",
            durationMs = totalDurationMs,
            loopCount = 1,
            intensity = -1,
            usage = usage,
            passthroughEnabled = passthrough,
            androidVibrated = androidVibrated,
            source = source,
            timingsMs = safeTimings.take(VibratorStateStore.MAX_WAVEFORM_SAMPLES),
            amplitudes = safeAmps?.take(VibratorStateStore.MAX_WAVEFORM_SAMPLES) ?: emptyList()
        )
        Log.i(
            TAG,
            "vibratePattern: source=$source count=${safeTimings.size} durationMs=$totalDurationMs passthrough=$passthrough androidVibrated=$androidVibrated"
        )
        return VIBRATE_SUCCESS
    }

    fun vibrateCustomJson(
        context: Context?,
        jsonText: String,
        usage: Int,
        source: String = "ndk"
    ): Int {
        if (jsonText.isBlank()) {
            return PARAMETER_ERROR
        }

        val parsed = parseCustomHapticWaveform(jsonText)
        val ctx = resolveContext(context)
        val activeStore = ensureStore(ctx)
        val passthrough = activeStore?.isPassthroughEnabled() ?: true

        val timings: LongArray
        val amplitudes: IntArray?
        if (parsed != null && parsed.first.isNotEmpty() && parsed.first.sum() > 0L) {
            timings = parsed.first
            amplitudes = parsed.second
        } else {
            timings = longArrayOf(DEFAULT_CUSTOM_PULSE_MS)
            amplitudes = intArrayOf(VibrationEffect.DEFAULT_AMPLITUDE)
        }

        val totalDurationMs = timings.sum()
        var androidVibrated = false
        if (passthrough && ctx != null) {
            androidVibrated = if (timings.size == 1 && amplitudes != null && amplitudes[0] == VibrationEffect.DEFAULT_AMPLITUDE) {
                triggerOneShotHardware(ctx, totalDurationMs, VibrationEffect.DEFAULT_AMPLITUDE)
            } else {
                triggerWaveformHardware(ctx, timings, amplitudes, -1)
            }
        }

        activeStore?.recordVibrate(
            mode = "custom",
            durationMs = totalDurationMs,
            loopCount = 1,
            intensity = -1,
            usage = usage,
            passthroughEnabled = passthrough,
            androidVibrated = androidVibrated,
            source = source,
            timingsMs = timings.take(VibratorStateStore.MAX_WAVEFORM_SAMPLES),
            amplitudes = amplitudes?.take(VibratorStateStore.MAX_WAVEFORM_SAMPLES) ?: emptyList()
        )
        Log.i(
            TAG,
            "vibrateCustomJson: source=$source durationMs=$totalDurationMs passthrough=$passthrough androidVibrated=$androidVibrated"
        )
        return VIBRATE_SUCCESS
    }

    fun cancel(
        context: Context?,
        mode: String = "all",
        vibratorId: Int = -1,
        source: String = "arkts"
    ): Int {
        val ctx = resolveContext(context)
        val activeStore = ensureStore(ctx)
        val passthrough = activeStore?.isPassthroughEnabled() ?: true

        var androidCancelled = false
        if (ctx != null && hasVibratePermission(ctx)) {
            val vibrator = getAndroidVibrator(ctx)
            if (vibrator != null && vibrator.hasVibrator()) {
                try {
                    vibrator.cancel()
                    androidCancelled = true
                } catch (e: Exception) {
                    Log.w(TAG, "cancel failed (vibratorId=$vibratorId): ${e.message}")
                }
            }
        }

        activeStore?.recordCancel(
            mode = mode.ifBlank { "all" },
            passthroughEnabled = passthrough,
            androidVibrated = androidCancelled,
            source = source
        )
        Log.i(
            TAG,
            "cancel: source=$source mode=$mode passthrough=$passthrough androidCancelled=$androidCancelled"
        )
        return VIBRATE_SUCCESS
    }

    /** Called via JNI from vibrator_jni.c */
    fun onNativePlayVibration(durationMs: Int, vibratorId: Int, usage: Int): Int {
        return vibrateTime(appContext, durationMs.toLong(), usage, "ndk")
    }

    /** Called via JNI from vibrator_jni.c */
    fun onNativePlayVibrationCustom(jsonBytes: ByteArray?, vibratorId: Int, usage: Int): Int {
        if (jsonBytes == null || jsonBytes.isEmpty()) {
            return PARAMETER_ERROR
        }
        val text = String(jsonBytes, Charsets.UTF_8)
        return vibrateCustomJson(appContext, text, usage, "ndk")
    }

    /** Called via JNI from vibrator_jni.c */
    fun onNativeCancel(): Int {
        return cancel(appContext, "all", -1, "ndk")
    }

    private fun hasVibratePermission(context: Context): Boolean {
        return try {
            context.checkCallingOrSelfPermission(Manifest.permission.VIBRATE) == PackageManager.PERMISSION_GRANTED
        } catch (_: Exception) {
            false
        }
    }

    private fun triggerOneShotHardware(context: Context, durationMs: Long, amplitude: Int): Boolean {
        if (!hasVibratePermission(context)) {
            Log.w(TAG, "VIBRATE permission not granted")
            return false
        }
        val vibrator = getAndroidVibrator(context)
        if (vibrator == null || !vibrator.hasVibrator()) {
            Log.w(TAG, "Device does not have a hardware vibrator")
            return false
        }
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                vibrator.vibrate(VibrationEffect.createOneShot(durationMs, amplitude))
            } else {
                @Suppress("DEPRECATION")
                vibrator.vibrate(durationMs)
            }
            true
        } catch (e: Exception) {
            Log.e(TAG, "triggerOneShotHardware failed: ${e.message}")
            false
        }
    }

    private fun triggerWaveformHardware(
        context: Context,
        timings: LongArray,
        amplitudes: IntArray?,
        repeat: Int
    ): Boolean {
        if (!hasVibratePermission(context)) {
            Log.w(TAG, "VIBRATE permission not granted")
            return false
        }
        val vibrator = getAndroidVibrator(context)
        if (vibrator == null || !vibrator.hasVibrator()) {
            Log.w(TAG, "Device does not have a hardware vibrator")
            return false
        }
        return try {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                val effect = if (amplitudes != null && amplitudes.size == timings.size) {
                    VibrationEffect.createWaveform(timings, amplitudes, repeat)
                } else {
                    VibrationEffect.createWaveform(timings, repeat)
                }
                vibrator.vibrate(effect)
            } else {
                @Suppress("DEPRECATION")
                vibrator.vibrate(timings, repeat)
            }
            true
        } catch (e: Exception) {
            Log.e(TAG, "triggerWaveformHardware failed: ${e.message}")
            false
        }
    }

    private fun parseCustomHapticWaveform(jsonText: String): Pair<LongArray, IntArray>? {
        return try {
            val root = JSONObject(jsonText)
            val channels = root.optJSONArray("Channels") ?: return null
            data class RawEvent(val startMs: Long, val durationMs: Long, val amp: Int)
            val collected = ArrayList<RawEvent>()

            for (c in 0 until channels.length()) {
                val ch = channels.optJSONObject(c) ?: continue
                val pattern = ch.optJSONArray("Pattern") ?: continue
                for (p in 0 until pattern.length()) {
                    val item = pattern.optJSONObject(p) ?: continue
                    val ev = item.optJSONObject("Event") ?: continue
                    val startMs = ev.optLong("RelativeTime", 0L).coerceAtLeast(0L)
                    val type = ev.optString("Type", "").lowercase(Locale.ROOT)
                    val rawDuration = ev.optLong("Duration", if (type == "transient") 20L else 50L)
                    val durationMs = rawDuration.coerceIn(1L, 5_000L)
                    val params = ev.optJSONObject("Parameters")
                    val intensity = params?.optInt("Intensity", 100)?.coerceIn(0, 100) ?: 100
                    val amp = if (intensity == 0) 0 else ((intensity * 255.0) / 100.0).roundToInt().coerceIn(1, 255)
                    collected.add(RawEvent(startMs, durationMs, amp))
                }
            }

            if (collected.isEmpty()) return null
            collected.sortBy { it.startMs }

            val timings = ArrayList<Long>()
            val amps = ArrayList<Int>()
            var cursor = 0L
            for (ev in collected) {
                if (ev.startMs > cursor) {
                    timings.add(ev.startMs - cursor)
                    amps.add(0)
                    cursor = ev.startMs
                }
                timings.add(ev.durationMs)
                amps.add(ev.amp)
                cursor += ev.durationMs
            }

            if (timings.isEmpty()) null else timings.toLongArray() to amps.toIntArray()
        } catch (_: Exception) {
            null
        }
    }

    @JvmStatic
    private external fun nativeBindBridge(bridge: HoaVibratorBridge)
}
