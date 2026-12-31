#pragma once
#include <stdint.h>

// Only slot zero, when present, is guaranteed to be attachment zero.
// The caller verifies that it is the exact target view, not an alias or scratch.
typedef struct {
    int slot, active, layered, copied_depth;
    uint32_t mask, samples, layers, w, h;
    int32_t x, y;
    uint32_t width, height;
} load_clear_scope;

static inline int load_clear_eligible(load_clear_scope s) {
    return !s.active && !s.layered && !s.copied_depth && s.slot == 0 &&
           (s.mask & 15u) == 15u && s.samples == 1 && s.layers == 1 &&
           s.w && s.h && !s.x && !s.y && s.w == s.width && s.h == s.height;
}
