package org.nxnative.android;

import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.hardware.usb.UsbConstants;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbDeviceConnection;
import android.hardware.usb.UsbEndpoint;
import android.hardware.usb.UsbInterface;
import android.hardware.usb.UsbManager;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.Looper;
import android.os.SystemClock;

import java.util.Arrays;
import java.util.Locale;

/**
 * Optional wired Xbox session. Interface selection and wire protocol follow
 * Zbes/gow3_android_daedalus_fork 0.62 (UsbXbox / WiredXbox). The interface
 * carries both input and vibration, so always restore input when releasing it.
 * Only a user action in the launcher may request permission. A foreground game
 * or an explicit launcher test owns a session and must close it on pause.
 */
final class UsbXbox {
    static final int NONE = 0, NEEDS_PERMISSION = 1, READY = 2, ASKED = 3, ERROR = 4;

    interface Listener {
        void onReady(String label);
        void onInput(int[] state);
        void onGuide();
        void onClosed(String reason);
    }

    private static final class Port {
        final UsbDevice device;
        final UsbInterface face;
        final UsbEndpoint in, out;
        final int type;

        Port(UsbDevice device, UsbInterface face, UsbEndpoint in, UsbEndpoint out, int type) {
            this.device = device;
            this.face = face;
            this.in = in;
            this.out = out;
            this.type = type;
        }

        String label() {
            return String.format(Locale.ROOT, "USB %s %04X:%04X",
                    type == WiredXbox.X360 ? "XInput 360" : "Xbox GIP",
                    device.getVendorId(), device.getProductId());
        }

        boolean same(Port other) {
            return other != null && type == other.type && device.equals(other.device)
                    && device.getVendorId() == other.device.getVendorId()
                    && device.getProductId() == other.device.getProductId()
                    && in.getAddress() == other.in.getAddress() && out.getAddress() == other.out.getAddress();
        }
    }

    // Match the protocol, not a guessed Kishi VID/PID. Do not claim HID, chat,
    // a secondary interface, or choose between multiple possible controllers.
    private static Port find(UsbManager usb) {
        Port candidate = null;
        if (usb == null) return null;
        for (UsbDevice device : usb.getDeviceList().values()) {
            for (int i = 0; i < device.getInterfaceCount(); ++i) {
                UsbInterface f = device.getInterface(i);
                int type = WiredXbox.protocol(f.getId(), f.getAlternateSetting(),
                        f.getInterfaceClass(), f.getInterfaceSubclass(), f.getInterfaceProtocol());
                if (type == WiredXbox.OTHER) continue;
                if (candidate != null || f.getEndpointCount() != 2) return null;
                UsbEndpoint a = f.getEndpoint(0), b = f.getEndpoint(1);
                if (a.getType() != UsbConstants.USB_ENDPOINT_XFER_INT
                        || b.getType() != UsbConstants.USB_ENDPOINT_XFER_INT
                        || a.getDirection() == b.getDirection()) return null;
                UsbEndpoint input = a.getDirection() == UsbConstants.USB_DIR_IN ? a : b;
                UsbEndpoint output = input == a ? b : a;
                if (!WiredXbox.endpoints(type, input.getMaxPacketSize(), output.getMaxPacketSize())) return null;
                candidate = new Port(device, f, input, output, type);
            }
        }
        return candidate;
    }

    static String label(Context context) {
        try {
            Port p = find(context.getSystemService(UsbManager.class));
            if (p != null) return p.label();
        } catch (RuntimeException ignored) {}
        return "";
    }

    static int status(Context context) { return inspect(context, false); }
    static int request(Context context) { return inspect(context, true); }

    private static int inspect(Context context, boolean ask) {
        try {
            UsbManager usb = context.getSystemService(UsbManager.class);
            Port port = find(usb);
            if (port == null) return NONE;
            if (usb.hasPermission(port.device)) return READY;
            if (!ask) return NEEDS_PERMISSION;
            String app = context.getPackageName();
            Intent reply = new Intent(app + ".XINPUT_USB").setPackage(app);
            // Never trust broadcast extras. Check UsbManager again on resume and at open.
            PendingIntent result = PendingIntent.getBroadcast(context, port.device.getDeviceId(),
                    reply, PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
            usb.requestPermission(port.device, result);
            return ASKED;
        } catch (RuntimeException denied) {
            return ERROR;
        }
    }

    // Serialize claims and releases across quick pause/resume in a process.
    // Each session has a private handler so cancelling it cannot cancel its successor.
    private static HandlerThread worker;
    private static int owners;
    private static synchronized Handler acquireWorker() {
        if (worker == null) {
            worker = new HandlerThread("Xbox USB output");
            worker.start();
        }
        ++owners;
        return new Handler(worker.getLooper());
    }

    private static synchronized void releaseWorker() {
        if (--owners == 0) {
            worker.quitSafely();
            worker = null;
        }
    }

    private final Handler ui = new Handler(Looper.getMainLooper());
    private final UsbManager usb;
    private final Port port;
    private final Listener listener;
    private final Handler tx;
    private final WiredXbox.InputQueue input;
    private final WiredXbox.Pulse pulse = new WiredXbox.Pulse();
    private final Runnable sendPulse = this::flush;
    private volatile boolean active, closed;
    private UsbDeviceConnection link;
    private Thread reader;
    private boolean claimed;
    private int sequence, last, failures;
    private long revision;

    // Called on the main thread, after checking opt-in and foreground state.
    // Always asynchronous: the caller can first save its handle to the session.
    static UsbXbox start(Context context, Listener listener) {
        if (Looper.myLooper() != Looper.getMainLooper() || listener == null) return null;
        try {
            UsbManager usb = context.getSystemService(UsbManager.class);
            Port p = find(usb);
            if (p == null || !usb.hasPermission(p.device)) return null;
            return new UsbXbox(usb, p, listener);
        } catch (RuntimeException unavailable) {
            return null;
        }
    }

    private UsbXbox(UsbManager usb, Port port, Listener listener) {
        this.usb = usb;
        this.port = port;
        this.listener = listener;
        input = new WiredXbox.InputQueue(ui::post, state -> {
            if (!ready()) return;
            if (state == null) listener.onGuide();
            else listener.onInput(state);
        });
        tx = acquireWorker();
        tx.post(this::open);
    }

    private void open() {
        if (closed) return;
        try {
            if (!port.same(find(usb)) || !usb.hasPermission(port.device)) {
                finish("unavailable");
                return;
            }
            link = usb.openDevice(port.device);
            if (link == null || !(claimed = link.claimInterface(port.face, true))) {
                finish("busy");
                return;
            }
            if (port.type == WiredXbox.GIP && !send(WiredXbox.gipStart(sequence++))) {
                finish("init_failed");
                return;
            }
            if (closed) return;
            reader = new Thread(this::read, "Xbox USB input");
            active = true;
            ui.post(() -> { if (ready()) listener.onReady(port.label()); });
            reader.start();
        } catch (RuntimeException unavailable) {
            finish("open_failed");
        }
    }

    boolean ready() { return active && !closed; }

    private void read() {
        byte[] report = new byte[Math.max(64, port.in.getMaxPacketSize())];
        int[] sample = new int[7], lastSample = new int[7];
        boolean initial = true, guide = false;
        int errors = 0;
        long nextCheck = 0;
        try {
            while (!closed) {
                long before = SystemClock.uptimeMillis();
                int count = link.bulkTransfer(port.in, report, report.length, 100);
                if (closed) return;
                if (count <= 0) {
                    // Timeouts are normal on idle pads. Repeated immediate errors
                    // or revoked permission mean there is no longer an input path.
                    long now = SystemClock.uptimeMillis();
                    if (now >= nextCheck) {
                        if (!usb.hasPermission(port.device)) { finish("detached"); return; }
                        nextCheck = now + 1000;
                    }
                    if (now - before < 20) {
                        if (++errors == 5) { finish("input_lost"); return; }
                        SystemClock.sleep(20);
                    } else errors = 0;
                    continue;
                }
                errors = 0;
                if (port.type == WiredXbox.GIP && count >= 6 && report[0] == 7
                        && report[3] == 2) {
                    if (report[1] == 0x30) {
                        byte reply = report[2];
                        tx.post(() -> acknowledge(reply));
                    }
                    boolean pressed = (report[4] & 1) != 0;
                    if (pressed && !guide) input.offer(null);
                    guide = pressed;
                } else if (WiredXbox.decode(port.type, report, count, sample)
                        && (initial || !Arrays.equals(sample, lastSample))) {
                    if ((sample[0] & ~lastSample[0] & WiredXbox.GUIDE) != 0) input.offer(null);
                    input.offer(sample);
                    System.arraycopy(sample, 0, lastSample, 0, sample.length);
                    initial = false;
                }
            }
        } catch (RuntimeException detached) {
            finish("input_failed");
        }
    }

    private void acknowledge(byte reply) {
        if (!ready()) return;
        try {
            if (!send(WiredXbox.gipAck(reply))) finish("ack_failed");
        } catch (RuntimeException disconnected) { finish("ack_failed"); }
    }

    private boolean send(byte[] data) {
        return link.bulkTransfer(port.out, data, data.length, 60) == data.length;
    }

    // The game's haptic worker never blocks on a USB transaction.
    synchronized boolean play(float level) {
        if (!ready()) return false;
        pulse.set(level, SystemClock.uptimeMillis());
        ++revision;
        tx.removeCallbacks(sendPulse);
        return tx.post(sendPulse);
    }

    private void flush() {
        int value;
        long next, request;
        synchronized (this) {
            if (!ready()) return;
            long now = SystemClock.uptimeMillis();
            value = pulse.value(now);
            next = pulse.next(port.type, now);
            request = revision;
        }
        if (failures != 0 || last != value || (value != 0 && port.type == WiredXbox.GIP)) {
            try {
                if (send(WiredXbox.motors(port.type, sequence++, value))) {
                    failures = 0;
                    last = value;
                } else if (++failures >= 3) {
                    finish("output_failed");
                    return;
                }
            } catch (RuntimeException detached) {
                finish("output_failed");
                return;
            }
        }
        synchronized (this) {
            // A newer play() may already have queued a cancellation while USB was busy.
            if (!ready() || request != revision) return;
            if (failures != 0) tx.postDelayed(sendPulse, 30);
            else if (value != 0) tx.postAtTime(sendPulse, next);
        }
    }

    void close() { finish("closed"); }

    private synchronized void finish(String reason) {
        if (closed) return;
        closed = true;
        input.stop();
        tx.removeCallbacksAndMessages(null);
        tx.post(this::release);
        ui.post(() -> {
            if (active) listener.onInput(new int[7]);
            listener.onClosed(reason);
        });
    }

    private void release() {
        try {
            if (claimed) {
                try { send(WiredXbox.motors(port.type, sequence++, 0)); }
                catch (RuntimeException unplugged) {}
            }
            if (reader != null) {
                try { reader.join(180); }
                catch (InterruptedException interrupted) { Thread.currentThread().interrupt(); }
            }
            if (claimed) {
                try { link.releaseInterface(port.face); }
                catch (RuntimeException unplugged) {}
            }
            if (link != null) link.close();
        } catch (RuntimeException unplugged) {
            // Physically disconnected during the release.
        } finally {
            releaseWorker();
        }
    }
}
