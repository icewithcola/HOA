/*
 * Replacement for ace_vibrator_plugin_android.jar VibratorPlugin.
 *
 * Keeps the exact class name and JNI signatures expected by prebuilt
 * libvibrator.so (vibrator_plugin_jni.cpp) while routing all vibration
 * and cancel requests through HoaVibratorBridge so events are always
 * recorded and Android hardware vibration respects the Settings switch.
 */
package ohos.ace.plugin.vibratorplugin;

import android.content.Context;

import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

import app.hackeris.hoa.vibrator.HoaVibratorBridge;

public class VibratorPlugin {
    private static final int VIBRATE_SUCCESS = 0;
    private static final long MAX_VIBRATOR_TIME_MS = 1800000L;

    private final Context mContext;
    private VibrateMode mMode = VibrateMode.DEFAULT;

    private native void nativeGetEffectInfo(int duration, boolean isSupportEffect);
    private native void nativeGetMultiVibratorInfo(List<List<Object>> vibratorInfos);
    protected native void nativeInit();

    public enum VibrateMode {
        TIME,
        PRESET,
        PATTERN,
        DEFAULT
    }

    public enum VibratorUsage {
        USAGE_UNKNOWN(0),
        USAGE_ALARM(1),
        USAGE_RING(2),
        USAGE_NOTIFICATION(3),
        USAGE_COMMUNICATION(4),
        USAGE_TOUCH(5),
        USAGE_MEDIA(6),
        USAGE_PHYSICAL_FEEDBACK(7),
        USAGE_SIMULATE_REALITY(8),
        USAGE_MAX(9);

        private final int value;

        VibratorUsage(int value) {
            this.value = value;
        }

        public int getValue() {
            return value;
        }

        public static VibratorUsage fromInt(int value) {
            for (VibratorUsage usage : values()) {
                if (usage.value == value) {
                    return usage;
                }
            }
            return USAGE_UNKNOWN;
        }
    }

    public VibratorPlugin(Context context) {
        mContext = context;
        if (context != null) {
            HoaVibratorBridge.INSTANCE.init(context);
        }
        init();
    }

    public static boolean isSupportedVibrate(boolean isHapticSupport, boolean isRingerEnabled, VibratorUsage usage) {
        return true;
    }

    public void getVibratorService() {
        if (mContext != null) {
            HoaVibratorBridge.INSTANCE.init(mContext);
        }
    }

    public boolean isHapticFeedbackEnabled() {
        return true;
    }

    public boolean getVibrationMode() {
        return true;
    }

    public int vibrate(long duration, int usage) {
        // Upstream vibrator_plugin_jni.cpp passes an int32_t to CallIntMethod(..., "(JI)I"),
        // which can leave garbage in the upper 32 bits of the jlong register.
        if (duration < 0L || duration > MAX_VIBRATOR_TIME_MS) {
            long low32 = duration & 0xFFFFFFFFL;
            if (low32 > 0L && low32 <= MAX_VIBRATOR_TIME_MS) {
                duration = low32;
            }
        }
        mMode = VibrateMode.TIME;
        return HoaVibratorBridge.INSTANCE.vibrateTime(mContext, duration, usage, "arkts");
    }

    public int playVibratorEffect(String effect, int loopCount, int usage) {
        mMode = VibrateMode.PRESET;
        return HoaVibratorBridge.INSTANCE.vibratePreset(mContext, effect, loopCount, usage, "arkts");
    }

    public int stopVibrator(int vibratorId) {
        mMode = VibrateMode.DEFAULT;
        return HoaVibratorBridge.INSTANCE.cancel(mContext, "all", vibratorId, "arkts");
    }

    public int stopVibratorByMode(String mode) {
        String lowerMode = (mode == null) ? "" : mode.toLowerCase(Locale.ROOT).trim();
        if ((lowerMode.equals("time") && mMode == VibrateMode.TIME) ||
            (lowerMode.equals("preset") && mMode == VibrateMode.PRESET) ||
            (lowerMode.equals("pattern") && mMode == VibrateMode.PATTERN)) {
            mMode = VibrateMode.DEFAULT;
            return HoaVibratorBridge.INSTANCE.cancel(mContext, lowerMode, 0, "arkts");
        }
        return VIBRATE_SUCCESS;
    }

    public int isSupportEffect(String effect, boolean[] state) {
        if (state != null && state.length > 0) {
            state[0] = HoaVibratorBridge.INSTANCE.isSupportedEffect(effect);
        }
        return VIBRATE_SUCCESS;
    }

    public int playPattern(long[] timings, int[] amplitudes, int repeat, int usage) {
        mMode = VibrateMode.PATTERN;
        return HoaVibratorBridge.INSTANCE.vibratePattern(mContext, timings, amplitudes, repeat, usage, "arkts");
    }

    public int getVibratorList() {
        int deviceId = -1;
        int vibratorId = HoaVibratorBridge.INSTANCE.getPrimaryVibratorId(mContext);
        String deviceName = "HOA Vibrator";
        boolean isSupportHdHaptic = true;
        boolean isLocalVibrator = true;
        int position = 0;

        List<List<Object>> vibratorInfo = new ArrayList<>();
        List<Object> infoRow = new ArrayList<>();
        infoRow.add(deviceId);
        infoRow.add(vibratorId);
        infoRow.add(deviceName);
        infoRow.add(isSupportHdHaptic);
        infoRow.add(isLocalVibrator);
        infoRow.add(position);
        vibratorInfo.add(infoRow);
        nativeGetMultiVibratorInfo(vibratorInfo);
        return VIBRATE_SUCCESS;
    }

    public int getEffectInfo(String vibratorUsage) {
        int duration = (int) HoaVibratorBridge.INSTANCE.getEffectDuration(vibratorUsage);
        boolean isSupported = HoaVibratorBridge.INSTANCE.isSupportedEffect(vibratorUsage);
        nativeGetEffectInfo(duration, isSupported);
        return VIBRATE_SUCCESS;
    }

    public boolean getVibratorCapacity() {
        return true;
    }

    public static long getDuration(String effectId) {
        return HoaVibratorBridge.INSTANCE.getEffectDuration(effectId);
    }

    public static boolean isSupportedEffect(String effectId) {
        return HoaVibratorBridge.INSTANCE.isSupportedEffect(effectId);
    }

    public static int getAmplitude(String effectId) {
        return HoaVibratorBridge.INSTANCE.getEffectAmplitude(effectId);
    }

    private void init() {
        nativeInit();
    }
}
