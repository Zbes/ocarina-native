package org.nxnative.android;

/** The swapchain preserves the surface aspect, including letterboxing.
 *  Keep layout in display pixels and round only the final bitmap bounds. */
final class HudScale {
    private int surface, swap;

    boolean update(long widths) {
        int source = (int)(widths >>> 32), target = (int)widths;
        if (source <= 0 || target <= 0 || target >= source) source = target = 0;
        if (surface == source && swap == target) return false;
        surface = source;
        swap = target;
        return true;
    }

    int pixels(int logical) {
        if (surface == 0 || logical <= 0) return logical;
        return Math.max(1, (int)(((long)logical * swap + surface / 2) / surface));
    }

    int layoutWidth(int decor) {
        return surface == 0 ? decor : Math.min(decor, surface);
    }
}
