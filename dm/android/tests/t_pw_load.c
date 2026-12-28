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

static void check_seeds(size_t compute, size_t local, size_t graphics, size_t own, size_t early) {
    for (int w = 0; w < 8; w++) {
        for (size_t ticket = 0; ticket <= compute + graphics; ticket++) {
            size_t j = pw_order(ticket, compute, local, early);
            int cs_seed = ticket >= local + early && ticket < compute + early;
            int gfx_seed = ticket >= compute + own && ticket < compute + graphics;
            assert(pw_yield_seed(w, j, compute, local, graphics, own, 10, 20) ==
                   (w >= 2 && (cs_seed || gfx_seed)));
            assert(!pw_yield_seed(w, j, compute, local, graphics, own, 20, 20));
        }
    }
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
    check_seeds(4642, 216, 9188, 2286, 2286);  // pressure after the compute seed at ticket 6928
    check_seeds(4642, 171, 9181, 4100, 3000);  // local graphics beyond the resident prefix
    check_seeds(216, 216, 9188, 2286, 0);       // only graphics seed left
    check_seeds(4642, 216, 120, 120, 120);      // only compute seed left
    check_seeds(12, 12, 21, 21, 0);             // all local
    check_seeds(0, 0, 18, 0, 0);
    check_seeds(18, 0, 0, 0, 0);
    puts("PASS: prewarm pressure, recovery, cached compute and graphics seeds, local priority and progress");
    return 0;
}
