package org.nxnative.android;

import android.view.KeyEvent;

/** USB takes the Android pad's place only after the transport is ready.
 * All transitions and input reports are on the main looper. Only rumble
 * reads the session from the haptics thread. */
final class WiredPad implements UsbXbox.Listener {
    private static volatile WiredPad current;
    private final Gamepad pad;
    private UsbXbox session;
    private boolean active;
    private int last;

    private WiredPad(Gamepad pad) { this.pad = pad; }

    static void start(Gamepad pad) {
        if (current != null || !"1".equals(Gamepad.nativeEnv("DM_USB_XINPUT"))) return;
        int status = UsbXbox.status(Gamepad.ctx);
        if (status != UsbXbox.READY) {
            Gamepad.nativeLog("[perf] usb_xinput=unavailable status=" + status);
            return;
        }
        WiredPad owner = new WiredPad(pad);
        owner.session = UsbXbox.start(Gamepad.ctx, owner);
        if (owner.session != null) current = owner;
        else Gamepad.nativeLog("[perf] usb_xinput=open_failed");
    }

    static void stop() {
        WiredPad owner = current;
        if (owner == null) return;
        owner.onClosed("pause");
        owner.session.close();
    }

    static boolean connected() { return current != null && current.active; }
    static boolean rumble(float level) {
        WiredPad owner = current;
        return owner != null && owner.session.play(level);
    }

    public void onReady(String label) {
        if (current != this) return;
        active = true;
        Gamepad.nativeUsbPad(true, 0, 0, 0, 0, 0);
        pad.padsChanged();
        Gamepad.nativeLog("[perf] usb_xinput=ready pad=" + label);
    }

    public void onClosed(String reason) {
        if (current != this) return;
        current = null;
        if (active) Gamepad.nativeUsbPad(false, 0, 0, 0, 0, 0);
        pad.padsChanged();
        Gamepad.nativeLog("[perf] usb_xinput=closed reason=" + reason);
    }

    public void onGuide() {
        if (current == this && active && !pad.preparing) pad.menuKeyUi(Gamepad.MK_TOGGLE);
    }

    public void onInput(int[] state) {
        if (current != this || !active) return;
        long b = WiredXbox.buttons(state, GameMenu.live(GameMenu.LV_ABXY, -1) == 1);
        Gamepad.nativeUsbPad(true, b, state[1], state[2], state[3], state[4]);
        int mask = state[0];
        if (state[1] < -18000) mask |= 4;
        if (state[1] > 18000) mask |= 8;
        if (state[2] > 18000) mask |= 1;
        if (state[2] < -18000) mask |= 2;
        int down = mask & ~last;
        last = mask;
        if (down == 0 || pad.menu == null || !pad.menu.isOpen()) return;
        if ((down & 0x2020) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_BACK);
        else if ((down & 0x1010) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_DPAD_CENTER);
        else if ((down & 1) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_DPAD_UP);
        else if ((down & 2) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_DPAD_DOWN);
        else if ((down & 4) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_DPAD_LEFT);
        else if ((down & 8) != 0) pad.menu.wiredKey(KeyEvent.KEYCODE_DPAD_RIGHT);
    }
}
