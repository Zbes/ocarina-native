package org.nxnative.android;

import android.media.AudioAttributes;
import android.os.Build;
import android.os.VibrationEffect;
import android.os.Vibrator;
import android.view.InputDevice;

/** Only input devices here. Gamepad may fall back to the phone, the launcher test never does. */
final class ControllerRumble {
    final Vibrator motor;
    final String name;

    private ControllerRumble(Vibrator motor, String name) {
        this.motor = motor;
        this.name = name;
    }

    // Prefer a numbered controller, then a gamepad exposed without a player number.
    // Return null for no pad, or a target without a motor if no pad supports rumble.
    static ControllerRumble find() {
        ControllerRumble best = null;
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (d == null || d.isVirtual()) continue;
            boolean numbered = d.getControllerNumber() > 0;
            if (!numbered && !d.supportsSource(InputDevice.SOURCE_GAMEPAD)
                    && !d.supportsSource(InputDevice.SOURCE_JOYSTICK)) continue;
            Vibrator motor = null;
            try {
                if (Build.VERSION.SDK_INT >= 31)
                    motor = d.getVibratorManager().getDefaultVibrator();
                if (motor == null || !motor.hasVibrator()) motor = d.getVibrator();
                if (motor != null && !motor.hasVibrator()) motor = null;
            } catch (RuntimeException disconnected) {
                motor = null;
            }
            if (numbered && motor != null) return new ControllerRumble(motor, d.getName());
            if (best == null || (best.motor == null && motor != null))
                best = new ControllerRumble(motor, d.getName());
        }
        return best;
    }

    static void pulse(Vibrator motor, long duration, float level) {
        int amp = motor.hasAmplitudeControl() ? Math.max(1, Math.min(255, Math.round(level * 255)))
                : VibrationEffect.DEFAULT_AMPLITUDE;
        motor.vibrate(VibrationEffect.createOneShot(duration, amp),
                new AudioAttributes.Builder().setUsage(AudioAttributes.USAGE_GAME).build());
    }

    static float testLevel(String enabled, String gain) {
        if (enabled != null && !"1".equals(enabled.trim())) return -1;
        float value = 1;
        if (gain != null) try { value = Float.parseFloat(gain); } catch (NumberFormatException ignored) {}
        if (!Float.isFinite(value)) value = 1;
        return Math.max(0, Math.min(1, value * .6f));
    }
}
