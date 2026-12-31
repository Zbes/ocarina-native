#include "../npu_pipeline.h"
#include <assert.h>
#include <stdio.h>

static unsigned selected;
static int network(const char *key) {
    return (selected >> (key[0] - '0')) & 1u;
}

int main(void) {
    char keys[8 * 17], before[8 * 17];
    for (size_t i = 0; i < 8; i++) {
        memset(before + i * 17, '0' + (int)i, 16);
        before[i * 17 + 16] = 0;
    }
    // Own list, scheduled seed and already-compiled seed. Promote a network
    // exactly once, keep non-network order and never requeue the other keys.
    for (size_t n = 0; n <= 8; n++)
    for (size_t kept = 0; kept <= n; kept++)
    for (size_t jobs = kept; jobs <= n; jobs++)
    for (selected = 0; selected < (1u << n); selected++) {
        memcpy(keys, before, sizeof keys);
        size_t want_keep = 0, want_jobs = 0;
        for (size_t i = 0; i < n; i++) {
            const int hit = network(before + i * 17);
            want_keep += hit || i < kept;
            want_jobs += hit || i < jobs;
        }
        size_t own = kept;
        assert(npu_promote_keys(keys, jobs, n, &own, network) == want_jobs);
        assert(own == want_keep);
        size_t j = 0;
        for (int hit = 1; hit >= 0; hit--)
            for (size_t i = 0; i < n; i++)
                if (network(before + i * 17) == hit) {
                    assert(!memcmp(keys + j * 17, before + i * 17, 17));
                    j++;
                }
        assert(j == n);
        assert(!memcmp(keys + n * 17, before + n * 17, sizeof keys - n * 17));
    }
    puts("NPU pipeline priority and retained seed checks passed");
    return 0;
}
