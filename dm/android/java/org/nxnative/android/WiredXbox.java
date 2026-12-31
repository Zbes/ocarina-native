package org.nxnative.android;

import java.util.ArrayDeque;
import java.util.function.Consumer;

/**
 * Wire formats cross-checked against Zbes/gow3_android_daedalus_fork 0.62,
 * WiredXbox.java and UsbXbox.java. Keep full stick precision for dm_input.
 * No Android dependencies so protocol, input transitions and expiry can be tested on a host.
 */
final class WiredXbox {
    static final int OTHER = 0, X360 = 1, GIP = 2, GUIDE = 0x400;
    private WiredXbox() {}

    static int protocol(int id, int alternate, int cls, int subclass, int kind) {
        if (id != 0 || alternate != 0 || cls != 0xff) return OTHER;
        if (subclass == 0x5d && kind == 0x01) return X360;
        if (subclass == 0x47 && kind == 0xd0) return GIP;
        return OTHER;
    }

    static boolean endpoints(int type, int in, int out) {
        return type == X360 ? in >= 20 && out >= 8 : type == GIP && in >= 18 && out >= 13;
    }

    private static int u16(byte[] data, int offset) {
        return (data[offset] & 255) + ((data[offset + 1] & 255) << 8);
    }

    // The Xbox reports already use +Y up. Match the host dead zone on both axes.
    private static int axis(byte[] data, int at) {
        int v = (short)u16(data, at);
        return Math.abs(v) < 3933 ? 0 : Math.max(-32767, v);
    }

    private static int trigger(byte[] data, int at) {
        return (Math.min(1023, u16(data, at)) * 255 + 511) / 1023;
    }

    // Out = 360 button mask, LX, LY, RX, RY (signed), LT, RT (0..255).
    // Never overwrite the last good sample with a partial or unrelated report.
    static boolean decode(int type, byte[] data, int length, int[] out) {
        if (length > data.length || out.length < 7) return false;
        int sticks;
        if (type == X360 && length >= 20 && data[0] == 0 && data[1] == 20) {
            out[0] = u16(data, 2);
            out[5] = data[4] & 255;
            out[6] = data[5] & 255;
            sticks = 6;
        } else if (type == GIP && length >= 18 && data[0] == 0x20
                && (data[3] & 255) >= 14 && (data[3] & 255) <= length - 4) {
            int mask = u16(data, 4);
            out[0] = ((mask & 0x00f0) << 8) | ((mask & 0x000c) << 2)
                    | ((mask & 0xcf00) >>> 8) | ((mask & 0x3000) >>> 4);
            out[5] = trigger(data, 6);
            out[6] = trigger(data, 8);
            sticks = 10;
        } else return false;
        for (int i = 0; i < 4; ++i) out[i + 1] = axis(data, sticks + i * 2);
        return true;
    }

    // dm_input.h bits. Guide opens the host menu and never reaches the guest.
    static long buttons(int[] state, boolean byLabel) {
        int b = state[0], face = (b >>> 12) & 15;
        if (!byLabel) face = ((face & 5) << 1) | ((face & 10) >>> 1);
        int result = face | ((b & 0x3c0) >>> 2) | ((b & 0x30) << 6);
        if (state[5] >= 128) result |= 1 << 8;
        if (state[6] >= 128) result |= 1 << 9;
        if ((b & 4) != 0) result |= 1 << 12;
        if ((b & 1) != 0) result |= 1 << 13;
        if ((b & 8) != 0) result |= 1 << 14;
        if ((b & 2) != 0) result |= 1 << 15;
        return result;
    }

    static byte[] gipStart(int sequence) { return new byte[]{5, 32, (byte)sequence, 1, 0}; }
    static byte[] gipAck(byte sequence) { return new byte[]{1, 32, sequence, 9, 0, 7, 32, 2, 0, 0, 0, 0, 0}; }

    static byte[] motors(int type, int sequence, int amplitude) {
        int level = Math.max(0, Math.min(255, amplitude));
        if (type == X360) return new byte[]{0, 8, 0, (byte)level, (byte)level, 0, 0, 0};
        if (type != GIP) throw new IllegalArgumentException("Unknown controller");
        byte percent = (byte)((level * 100 + 127) / 255);
        return new byte[]{9, 0, (byte)sequence, 9, 0, 3, 0, 0, percent, percent, 30, 0, 0};
    }

    // Host renews a held vibration at 800 ms. GIP itself stops after 300 ms,
    // while 360 latches until explicitly stopped. Use uptime for scheduling.
    static final class Pulse {
        private int amplitude;
        private long end;

        void set(float level, long now) {
            amplitude = Float.isFinite(level) ? Math.round(Math.max(0f, Math.min(1f, level)) * 255f) : 0;
            end = amplitude == 0 ? now : now + 1000;
        }
        int value(long now) { return now < end ? amplitude : 0; }
        long next(int type, long now) { return type == GIP ? Math.min(end, now + 220) : end; }
    }

    // Bounded, single-post reader -> main thread handoff. Coalesce analog
    // changes only between edges, retaining the latest state even on overflow.
    static final class InputQueue implements Runnable {
        private static final int LIMIT = 32;
        private static final int[] MENU = new int[0];
        private final ArrayDeque<int[]> waiting = new ArrayDeque<>();
        private final Consumer<Runnable> post;
        private final Consumer<int[]> sink;
        private boolean submitted, stopped;

        InputQueue(Consumer<Runnable> post, Consumer<int[]> sink) {
            this.post = post;
            this.sink = sink;
        }

        private static int band(int axis) {
            return axis < -18000 ? -1 : axis > 18000 ? 1 : 0;
        }

        private static boolean mergeable(int[] a, int[] b) {
            if (a == null || a == MENU || a[0] != b[0]) return false;
            for (int i = 1; i <= 4; i++) {
                if ((a[i] == 0) != (b[i] == 0) || band(a[i]) != band(b[i])) return false;
            }
            return (a[5] >= 128) == (b[5] >= 128) && (a[6] >= 128) == (b[6] >= 128);
        }

        // null represents a Guide press.
        void offer(int[] state) {
            synchronized (this) {
                if (stopped) return;
                int[] previous = waiting.peekLast();
                if (state != null && mergeable(previous, state)) {
                    System.arraycopy(state, 0, previous, 0, 7);
                    return;
                }
                if (waiting.size() == LIMIT) waiting.removeFirst();
                waiting.addLast(state == null ? MENU : state.clone());
                if (submitted) return;
                submitted = true;
            }
            post.accept(this);
        }

        @Override public void run() {
            for (int count = 0; ; ++count) {
                int[] item;
                synchronized (this) {
                    if (waiting.isEmpty()) { submitted = false; return; }
                    if (count == 8) break;
                    item = waiting.removeFirst();
                }
                sink.accept(item == MENU ? null : item);
            }
            post.accept(this);
        }

        synchronized void stop() {
            stopped = true;
            waiting.clear();
        }
    }
}
