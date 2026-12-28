#include <assert.h>
#include <stdint.h>
#include <stdio.h>
typedef struct { uint64_t n, used; } stg_t;
#include "../staging_fit.h"

enum { MIB = 1u << 20, CAP = 16u << 20 };
static int replay(int reuse) {
    // 14 MiB leaves a 2 MiB tail. A 15 MiB upload opens block 2.
    // A 1.98 MiB upload then fits only in the first block's tail.
    stg_t blocks[8] = {0};
    unsigned sizes[] = {14 * MIB, 15 * MIB, 2028 * 1024, MIB};
    int count = 0;
    for (unsigned j = 0; j < sizeof sizes / sizeof sizes[0]; ++j) {
        uint64_t off = 0;
        int i = sp_pick_tail(blocks, count, sizes[j], 256, reuse, &off);
        if (i < 0) { assert(count < 8); i = count++; blocks[i].n = CAP; }
        assert(off >= blocks[i].used && off % 256 == 0);
        assert(off + sizes[j] <= blocks[i].n);
        blocks[i].used = off + sizes[j];
    }
    return count;
}

int main(void) {
    assert(replay(0) == 3 && replay(1) == 2);
    stg_t b[] = {{CAP, CAP - MIB}, {CAP, CAP - 2 * MIB}, {CAP, 0}};
    uint64_t o = 0;
    assert(sp_pick_tail(b, 3, MIB, 64, 1, &o) == 0 && o == CAP - MIB);
    assert(sp_pick_tail(b, 3, MIB, 64, 0, &o) == 2 && o == 0);
    assert(sp_pick_tail(b, 3, 32, 64, 1, &o) == 2);
    assert(sp_pick_tail(b, 3, CAP + 1, 256, 1, &o) < 0);
    assert(sp_pick_tail(b, 3, 1, 0, 1, &o) < 0);
    assert(sp_pick_tail(b, 3, 0, 64, 1, &o) < 0);
    assert(sp_pick_tail(NULL, 0, MIB, 64, 1, &o) < 0);
    // A three-byte texel needs non-power-of-two alignment. An apparent
    // fit that runs past the end after padding must fail.
    stg_t odd[] = {{576, 193}, {575, 193}};
    assert(sp_pick_tail(odd, 2, 192, 192, 1, &o) == 0 && o == 384);
    assert(sp_pick_tail(odd, 2, 192, 192, 0, &o) < 0);
    assert(sp_pick_tail(odd, 2, 193, 192, 1, &o) < 0);
    stg_t wrap[] = {{UINT64_MAX, UINT64_MAX - 1}, {5, 6}};
    assert(sp_pick_tail(wrap, 2, 1, 64, 1, &o) < 0);

    unsigned grace = SP_GRACE_WINDOWS;
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(5, &grace) == 4);
    assert(sp_trim_count(1, &grace) == 1);
    grace = SP_GRACE_WINDOWS;
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(0, &grace) == 0);
    assert(sp_trim_count(2, &grace) == 2);
    puts("staging tail fit and trim bounds OK");
    return 0;
}
