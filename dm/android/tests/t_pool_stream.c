// Check actual marks written by rewritten, compiled fragment shaders.
#include "../spv_pool.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static uint32_t stored_bits(const uint32_t *w, size_t n) {
    // Inspect the stores, not just the constants. Filtered-only shaders
    // also declare the ordinary mask for the same image type.
    uint32_t *literal = calloc(w[3], sizeof *literal);
    uint32_t *or_mask = calloc(w[3], sizeof *or_mask);
    assert(literal && or_mask);
    uint32_t bits = 0;
    for (size_t i = 5; i < n; ) {
        unsigned len = w[i] >> 16, op = w[i] & 65535;
        assert(len && i + len <= n);
        if (op == 43 && len == 4) literal[w[i+2]] = w[i+3]; // OpConstant
        if (op == 197 && len == 5) or_mask[w[i+2]] = literal[w[i+4]]; // OpBitwiseOr
        if (op == 62 && len >= 3) bits |= or_mask[w[i+2]]; // OpStore
        if (op == 241 && len == 7) bits |= literal[w[i+6]]; // OpAtomicOr
        i += len;
    }
    free(or_mask);
    free(literal);
    return bits;
}

int main(int argc, char **argv) {
    assert(argc == 5);
    FILE *in = fopen(argv[1], "rb");
    assert(in && !fseek(in, 0, SEEK_END));
    long bytes = ftell(in);
    assert(bytes >= 20 && !(bytes % 4));
    rewind(in);
    size_t n = (size_t)bytes / 4;
    uint32_t *w = malloc((size_t)bytes);
    assert(w && fread(w, sizeof *w, n, in) == n);
    fclose(in);
    struct spv_pool_cfg cfg = {4096, 2, 0, 1, 2, 3, atoi(argv[3]), 0};
    unsigned expected = (unsigned)strtoul(argv[4], NULL, 0);
    uint32_t *scratch = calloc((size_t)w[3] * SPV_POOL_SCRATCH, sizeof *scratch);
    int info = 0;
    size_t cap = 0, need = 0;
    assert(scratch && !spv_pool(w, n, &cfg, scratch, NULL, 0, &cap, &info) && cap > n);
    uint32_t *out = calloc(cap, sizeof *out);
    assert(out);
    size_t len = spv_pool(w, n, &cfg, scratch, out, cap, &need, &info);
    assert(len && len <= cap && (info & SPV_POOL_IMG) && !(info & SPV_POOL_FAIL));
    assert(!!(info & SPV_POOL_MARK) == !!cfg.mark);
    unsigned actual = stored_bits(out, len);
    if (actual != expected) {
        fprintf(stderr, "%s mark=%d wrote %#x, expected %#x\n", argv[1], cfg.mark, actual, expected);
        return 1;
    }
    FILE *f = fopen(argv[2], "wb");
    assert(f && fwrite(out, sizeof *out, len, f) == len && !fclose(f));
    free(out);
    free(scratch);
    free(w);
    return 0;
}
