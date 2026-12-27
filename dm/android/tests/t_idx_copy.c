// Cross-check both native index widths with an independent scalar oracle.
// The same file runs under host sanitizers and Linux arm64 (native or QEMU).
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>
#include "../idx_copy.h"

#if defined(__aarch64__) && !IDX_HAVE_NEON
#error AArch64 test must exercise the fused path
#endif

static unsigned cases, fused_cases;

static void check(uint8_t *src, uint8_t *dst, unsigned n, int width, int rs, int pattern) {
    uint32_t restart = width == 2 ? UINT16_MAX : UINT32_MAX;
    uint32_t value = 0x55555555u + n, low = UINT32_MAX, high = 0;
    int any = 0;
    size_t bytes = (size_t)n * width;
    for (unsigned i = 0; i < n; i++) {
        value = value * 1664525u + 1013904223u;
        uint32_t x = value & restart;
        switch (pattern) {
        case 0: x = restart; break;
        case 1: if (!(i % 13)) x = restart; break;
        case 2: x = i == n - 1 ? restart - 1 : (i ? 32 : 0); break;
        case 3: x = i == n - 1 ? 17 : restart; break;
        case 4: x = (i & 1) ? 0 : restart; break;
        }
        if (width == 2) { uint16_t y = (uint16_t)x; memcpy(src + 2*i, &y, sizeof y); }
        else memcpy(src + 4*i, &x, sizeof x);
        if (x == restart && (width == 4 || rs)) continue;
        any = 1;
        if (x < low) low = x;
        if (x > high) high = x;
    }
    for (int on = 0; on < 2; on++) {
        uint32_t mn = 77, mx = 88;
        memset(dst - 1, 0xa5, bytes + 1);
        int fused = idx_copy_range(dst, src, n, width, rs, on, &mn, &mx);
        assert(fused == (IDX_HAVE_NEON && on && bytes >= IDX_NEON_MIN_BYTES));
        assert(!memcmp(dst, src, bytes) && dst[-1] == 0xa5);
        assert(mn == (any ? low : 77) && mx == (any ? high : 88));
        cases++;
        fused_cases += (unsigned)fused;
    }
}

int main(void) {
    // Misaligned pointers and exact allocation boundaries for sanitizer runs.
    for (int width = 2; width <= 4; width += 2)
    for (unsigned n = 0; n <= 270; ++n) {
        size_t bytes = (size_t)n * width, s = 1 + n % 16, d = 1 + (n * 7) % 16;
        uint8_t *a = malloc(s + bytes), *b = malloc(d + bytes);
        assert(a && b);
        for (int rs = 0; rs <= 1; rs++) for (int p = 0; p < 6; p++)
            check(a + s, b + d, n, width, rs, p);
        free(a);
        free(b);
    }

    // A forbidden page after each buffer catches out-of-range vector tails.
    long ps = sysconf(_SC_PAGESIZE);
    assert(ps >= 4096);
    size_t page = (size_t)ps;
    uint8_t *map = mmap(NULL, 4 * page, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    assert(map != MAP_FAILED);
    assert(mprotect(map + page, page, PROT_NONE) == 0);
    assert(mprotect(map + 3 * page, page, PROT_NONE) == 0);
    for (int width = 2; width <= 4; width += 2)
    for (unsigned n = 982; n <= 1023; n++) {
        size_t bytes = (size_t)n * width;
        for (int rs = 0; rs <= 1; rs++) for (int p = 0; p < 6; p++)
            check(map + page - bytes, map + 3 * page - bytes, n, width, rs, p);
    }
    assert(!munmap(map, 4 * page));
    assert((fused_cases > 0) == IDX_HAVE_NEON);
    printf("PASS: native index bytes, ranges, restarts and tails (%u cases, %u fused)\n", cases, fused_cases);
    return 0;
}
