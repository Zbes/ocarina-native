// Exercise the production slot with synthetic handles. No real 290 MiB
// allocation is required to test the budget and ownership transitions.
#include <assert.h>
#include <stdio.h>
#include "../image_large.h"

int main(void) {
    const uint64_t mib = UINT64_C(1) << 20, bytes = UINT64_C(297216) << 10;
    const uint64_t limit = il_budget(1, 1, 0, 0, 2300, 0);
    assert(limit == 320 * mib);
    assert(!il_budget(1, 1, 0, 0, 0, 0));
    assert(!il_budget(1, 1, 0, 0, 2239, 0));
    assert(!il_budget(0, 1, 0, 0, 4096, 0));
    assert(!il_budget(1, 0, 0, 0, 4096, 0));
    assert(!il_budget(1, 1, 1, 0, 4096, 0));
    assert(!il_budget(1, 1, 2, 0, 4096, 0));
    assert(!il_budget(1, 1, 0, 1, 4096, 0));
    assert(!il_budget(1, 1, 0, 2, 4096, 0));
    assert(!il_budget(1, 1, 0, 0, 4096, 256 * mib));
    assert(il_budget(1, 1, 0, 0, 2560, 0) == 384 * mib);
    assert(il_budget(1, 1, 0, 0, 3072, 0) == 448 * mib);
    assert(il_budget(1, 1, 0, 0, 8192, 300 * mib) == 300 * mib);

    const VkDeviceMemory a = (VkDeviceMemory)(uintptr_t)1, b = (VkDeviceMemory)(uintptr_t)2;
    il_slot s = {0};
    uint64_t total = 16 * mib;
    uint32_t type = 99;
    assert(!il_offer(&s, &total, a, bytes, 2, 0)); // unavailable until a RAM sample
    assert(!il_tick(&s, &total, limit, 1));
    assert(!il_offer(&s, &total, a, IL_MIN, 2, 1));
    assert(!il_offer(&s, &total, a, IL_MAX + 1, 2, 1));
    assert(!il_offer(&s, &total, a, bytes, 32, 1));
    assert(!il_offer(&s, &total, a, limit + 1, 2, 1));
    assert(!il_take(&s, &total, bytes, 4, 1, &type)); // nothing retired yet
    assert(il_combined_cap(&s, 256 * mib) == 256 * mib);
    assert(il_offer(&s, &total, a, bytes, 2, 1638));
    assert(il_combined_cap(&s, 256 * mib) == limit);
    assert(il_combined_cap(&s, 16 * mib) == bytes + 16 * mib);
    assert(!il_offer(&s, &total, b, bytes, 2, 1639)); // one idle handle maximum
    assert(!il_take(&s, &total, bytes, 4, 0, &type));
    assert(!il_take(&s, &total, bytes - 4096, 4, 1, &type));
    assert(!il_take(&s, &total, bytes, 2, 1, &type));
    assert(type == 99 && total == 16 * mib + bytes);
    assert(!il_tick(&s, &total, limit, 4219));
    assert(il_take(&s, &total, bytes, 4, 1, &type) == a);
    assert(type == 2 && total == 16 * mib && !s.mem);
    assert(!il_take(&s, &total, bytes, 4, 1, &type));
    assert(s.hits == 1 && s.hit_bytes == bytes && s.mismatch == 2 && s.excluded == 1);
    assert(il_offer(&s, &total, a, bytes, 2, 4739));
    assert(!il_tick(&s, &total, limit, 7728));
    assert(il_take(&s, &total, bytes, 4, 1, &type) == a);
    assert(il_offer(&s, &total, b, bytes, 31, 8000));
    assert(il_tick(&s, &total, 0, 8001) == b); // pressure
    assert(!il_tick(&s, &total, 0, 8002));
    assert(total == 16 * mib && s.trimmed == 1);
    assert(!il_tick(&s, &total, 448 * mib, 8003));
    assert(il_offer(&s, &total, a, IL_MAX, 2, 8004));
    assert(il_tick(&s, &total, limit, 8005) == a); // budget dropped
    assert(il_offer(&s, &total, b, bytes, 2, 8010));
    assert(!il_tick(&s, &total, limit, 8010 + IL_AGE - 1));
    assert(il_tick(&s, &total, limit, 8010 + IL_AGE) == b);
    assert(total == 16 * mib && s.expired == 1 && s.trimmed == 2);
    puts("large image spare: retirement, two 290 MiB transfers, TTL and memory limits passed");
    return 0;
}
