package org.nxnative.android;

import java.util.ArrayDeque;
import java.util.ArrayList;
import java.util.Arrays;

public final class WiredXboxTest {
    private static void check(boolean result) {
        if (!result) throw new AssertionError();
    }

    private static void descriptors() {
        check(WiredXbox.protocol(0, 0, 255, 93, 1) == WiredXbox.X360);
        check(WiredXbox.protocol(0, 0, 255, 71, 208) == WiredXbox.GIP);
        check(WiredXbox.protocol(4, 0, 3, 0, 0) == WiredXbox.OTHER);
        check(WiredXbox.protocol(0, 0, 3, 93, 1) == WiredXbox.OTHER);
        check(WiredXbox.protocol(0, 1, 255, 93, 1) == WiredXbox.OTHER);
        check(WiredXbox.protocol(1, 0, 255, 71, 208) == WiredXbox.OTHER);
        check(WiredXbox.protocol(0, 0, 255, 93, 2) == WiredXbox.OTHER);
        check(WiredXbox.endpoints(WiredXbox.X360, 20, 8));
        check(WiredXbox.endpoints(WiredXbox.GIP, 18, 13));
        check(!WiredXbox.endpoints(WiredXbox.X360, 19, 8));
        check(!WiredXbox.endpoints(WiredXbox.GIP, 18, 12));
        check(!WiredXbox.endpoints(WiredXbox.OTHER, 64, 64));
    }

    private static void decode() {
        byte[] x = {0, 20, 0x41, 0x14, 0, -1, -1, 127, 0, -128,
                100, 0, 0, 64, 0, 0, 0, 0, 0, 0};
        int[] state = new int[7];
        check(WiredXbox.decode(WiredXbox.X360, x, x.length, state));
        check(Arrays.equals(state, new int[]{0x1441, 32767, -32767, 0, 16384, 0, 255}));
        check((state[0] & WiredXbox.GUIDE) != 0);
        check(WiredXbox.buttons(state, true) == 0x2211);
        check(WiredXbox.buttons(state, false) == 0x2212);
        byte[] gip = {0x20, 0, 17, 14, 0x24, 0x51, -1, 1, 0, 2,
                0, -64, 0, 32, 0, 0, 0, 0};
        check(WiredXbox.decode(WiredXbox.GIP, gip, gip.length, state));
        check(Arrays.equals(state, new int[]{0x2151, -16384, 8192, 0, 0, 127, 128}));
        int[] saved = state.clone();
        for (int i = -1; i < x.length; i++) check(!WiredXbox.decode(WiredXbox.X360, x, i, state));
        for (int i = -1; i < gip.length; i++) check(!WiredXbox.decode(WiredXbox.GIP, gip, i, state));
        check(!WiredXbox.decode(WiredXbox.X360, x, 100, state));
        check(!WiredXbox.decode(WiredXbox.OTHER, x, x.length, state));
        gip[3] = 15;
        check(!WiredXbox.decode(WiredXbox.GIP, gip, gip.length, state));
        gip[3] = 14;
        gip[0] = 7;
        check(!WiredXbox.decode(WiredXbox.GIP, gip, gip.length, state));
        check(Arrays.equals(saved, state));
    }

    private static void mapping() {
        int[] hostBits = {13, 15, 12, 14, 10, 11, 4, 5, 6, 7, -1, -1, 0, 1, 2, 3};
        int[] state = new int[7];
        for (int bit = 0; bit < hostBits.length; bit++) {
            state[0] = 1 << bit;
            long expected = hostBits[bit] < 0 ? 0 : 1L << hostBits[bit];
            check(WiredXbox.buttons(state, true) == expected);
            if (bit >= 12) expected = 1L << (hostBits[bit] ^ 1);
            check(WiredXbox.buttons(state, false) == expected);
        }
        state[0] = 0;
        state[5] = 127;
        state[6] = 128;
        check(WiredXbox.buttons(state, false) == (1 << 9));
        state[5] = 128;
        state[6] = 127;
        check(WiredXbox.buttons(state, true) == (1 << 8));
    }

    private static void output() {
        check(Arrays.equals(WiredXbox.gipStart(256), new byte[]{5, 32, 0, 1, 0}));
        check(WiredXbox.gipAck((byte)133)[2] == (byte)133);
        check(Arrays.equals(WiredXbox.motors(WiredXbox.X360, 11, 255),
                new byte[]{0, 8, 0, -1, -1, 0, 0, 0}));
        check(Arrays.equals(WiredXbox.motors(WiredXbox.GIP, 11, 128),
                new byte[]{9, 0, 11, 9, 0, 3, 0, 0, 50, 50, 30, 0, 0}));
        check(Arrays.equals(WiredXbox.motors(WiredXbox.X360, 0, 0),
                new byte[]{0, 8, 0, 0, 0, 0, 0, 0}));
        check(WiredXbox.motors(WiredXbox.GIP, 0, 0)[8] == 0);
        WiredXbox.Pulse pulse = new WiredXbox.Pulse();
        pulse.set(1.5f, 100);
        check(pulse.value(100) == 255);
        check(pulse.next(WiredXbox.GIP, 100) == 320);
        check(pulse.next(WiredXbox.X360, 100) == 1100);
        pulse.set(.5f, 900); // native renewal
        check(pulse.value(1100) == 128 && pulse.value(1899) == 128);
        check(pulse.next(WiredXbox.GIP, 1800) == 1900 && pulse.value(1900) == 0);
        pulse.set(.8f, 2000);
        pulse.set(0, 2001);
        check(pulse.value(2001) == 0);
        pulse.set(Float.NaN, 2500);
        check(pulse.value(2500) == 0);
    }

    private static void queue() {
        ArrayDeque<Runnable> main = new ArrayDeque<>();
        ArrayList<int[]> events = new ArrayList<>();
        WiredXbox.InputQueue queue = new WiredXbox.InputQueue(main::add, events::add);
        int[] sample = new int[7];
        sample[1] = 14000;
        queue.offer(sample);
        sample[1] = 18000;
        queue.offer(sample);
        sample[1] = 18001;
        queue.offer(sample);
        sample[5] = 128;
        queue.offer(sample);
        queue.offer(null);
        queue.offer(new int[7]);
        check(main.size() == 1);
        main.remove().run();
        check(events.size() == 5 && main.isEmpty());
        check(events.get(0)[1] == 18000 && events.get(1)[1] == 18001);
        check(events.get(1)[5] == 0 && events.get(2)[5] == 128);
        check(events.get(3) == null && Arrays.equals(events.get(4), new int[7]));
        events.clear();
        for (int i = 0; i < 150; i++) {
            sample[0] = 1 << (i % 16);
            queue.offer(sample);
        }
        queue.offer(new int[7]);
        check(main.size() == 1);
        while (!main.isEmpty()) main.remove().run();
        check(events.size() == 32 && Arrays.equals(events.get(31), new int[7]));
        events.clear();
        queue.offer(sample);
        queue.stop();
        queue.offer(sample);
        while (!main.isEmpty()) main.remove().run();
        check(events.isEmpty());
    }

    public static void main(String[] args) {
        descriptors();
        decode();
        mapping();
        output();
        queue();
        System.out.println("Wired Xbox protocol, input queue and pulse tests passed");
    }
}
