#include <assert.h>
#include <stdio.h>

enum { UP_HINT_LIMIT = 128u << 10, UP_HINT_MIN = 32u << 10 };
#include "../texture_lead.h"

int main(void) {
    up_lead_state s = {0};
    assert(!up_lead_early(0, 1, 5000000));
    assert(!up_lead_early(1, 0, 5000000));
    assert(!up_lead_early(1, 1, 3999999));
    assert(up_lead_early(1, 1, 4000000));
    assert(up_lead_early(1, 1, 7999999));
    assert(!up_lead_early(1, 1, 8000000));
    assert(!up_lead_fault(&s, 0, -1) && !s.valid);
    assert(!up_lead_fault(&s, 0, 1));
    assert(!up_lead_fault(&s, 100, 0));
    assert(!up_lead_fault(&s, 100, 1));
    assert(up_lead_fault(&s, 145, 1) == 205);
    assert(up_lead_fault(&s, 145, 1) == 205);
    assert(!up_lead_fault(&s, 191, 1));
    assert(up_lead_fault(&s, 290, 2) == 350);
    assert(!up_lead_fault(&s, 2, 1));
    assert(up_lead_fault(&s, UINT64_MAX - 1, 2) == UINT64_MAX);

    const size_t k = 1024, n = UP_HINT_LIMIT;
    assert(up_lead_bytes(768*k, 768*k, 0, 0, 4096, n) == 2*n);
    assert(up_lead_bytes(5*1024*k, 16*k, 0, 0, 16384, n) == 2*n);
    assert(up_lead_bytes(5*1024*k, 5*1024*k, 0, 0, 16384, n) == n);
    assert(up_lead_bytes(9*1024*k, 16*k, 0, 0, 4096, n) == n);
    assert(up_lead_bytes(192*k, 0, 13, 16384, 16384, n) == 176*k);
    assert(up_lead_bytes(132*k, 0, 13, 4096, 4096, n) == n);
    assert(up_lead_bytes(192*k, 0, 0, 0, 6144, n) == n);
    assert(up_lead_bytes(192*k, 0, 0, 0, 0, n) == n);
    assert(up_lead_bytes(192*k, 0, 0, 0, 4096, 64*k) == 64*k);
    uint64_t near_end = (uint64_t)INT64_MAX + 1 - 144*k;
    assert(up_lead_bytes(192*k, 0, near_end, near_end, 4096, n) == n);
    for (unsigned page = 4096; page <= 16384; page *= 2) {
        for (unsigned skip = 0; skip < page; skip += 53) {
            for (size_t size = n + skip; size < 3*n; size += 811) {
                size_t bytes = up_lead_bytes(size, 0, page-skip, page, page, n);
                assert(bytes >= n && bytes <= 2*n && bytes % page == 0 && bytes + skip <= size);
            }
        }
    }
    puts("PASS: bounded texture lead, fault bursts and aligned file ranges");
    return 0;
}
