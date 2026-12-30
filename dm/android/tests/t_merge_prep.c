#include <assert.h>
#include <stdio.h>
#include "../merge_prep.h"

int main(void) {
    unsigned char buf[4098] = {1};
    buf[4097] = 1;
    unsigned char *p = buf + 1;
    assert(!gm_page_has_data(p));
    for (int i = 0; i < 4096; ++i) {
        p[i] = 128;
        assert(gm_page_has_data(p));
        p[i] = 0;
    }
    assert(!gm_page_has_data(p));
    for (int s = 0; s <= 3; ++s) {
        assert(!gm_queue_merge(s, 0, 0, 100));
        assert(gm_queue_merge(s, 1, 99, 100) == (s == 1 || s == 2));
        assert(!gm_queue_merge(s, 1, 100, 100));
        assert(!gm_queue_merge(s, 1, UINT64_MAX, 100));
    }
    puts("PASS: sparse page restore, merge owner priority and timeout");
    return 0;
}
