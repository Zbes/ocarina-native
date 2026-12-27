#include <assert.h>
#include <stdio.h>
#include "../pw_load.h"
#include "../pw_order.h"

#define PERIOD 33333333ull
static uint64_t clock_ns = 1000000000ull;
static pw_load_window window;

static int sample(uint64_t step) {
    clock_ns += step;
    return pw_pressure(&window, clock_ns, PERIOD);
}

int main(void) {
    assert(!sample(PERIOD));
    for (int i = 0; i < 48; i++) assert(!sample(i & 1 ? PERIOD + 4000000 : PERIOD - 4000000));
    for (int i = 0; i < 23; i++) assert(!sample(38000000));
    assert(sample(38000000));
    for (int i = 0; i < 47; i++) assert(sample(PERIOD));
    assert(!sample(PERIOD));
    for (int i = 0; i < 24; i++) sample(39000000);
    assert(window.limited && !sample(420000000));
    for (int i = 0; i < 24; i++) sample(39000000);
    assert(window.limited && !pw_pressure(&window, clock_ns += PERIOD, 41666666));
    assert(!pw_pressure(&window, clock_ns, 0));
    for (int w = 0; w < 8; w++)
        for (size_t k = 0; k < 13823; k++) {
            size_t j = pw_order(k, 4642, 171, 1778);
            int seed = j >= 171 && j < 4642;
            assert(pw_yield_seed(w, k, 4642, 171, 1778, 10, 20) == (w >= 2 && seed));
            assert(!pw_yield_seed(w, k, 4642, 171, 1778, 20, 20));
            assert(!pw_yield_seed(w, k, 4642, 171, 0, 10, 20));
        }
    puts("PASS: prewarm pressure, recovery, cached-only tickets and nonblocking progress");
    return 0;
}
