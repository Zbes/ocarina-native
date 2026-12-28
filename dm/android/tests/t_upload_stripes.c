// CPU-only upload tests. Invoke with "fail" in a fresh process for startup failure.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fail_start;
static int start_thread(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    if (fail_start) return EAGAIN;
    return pthread_create(thread, attr, fn, arg);
}
#define pthread_create start_thread
#include "../upload_stripes.h"
#undef pthread_create

static void compare(nvn_texdesc d, size_t pad, int enabled, int expect_job) {
    nvn_texlayout storage;
    nvn_tex_layout(&d, &storage);
    uint8_t *src = malloc(storage.size);
    assert(src);
    uint32_t x = 1;
    for (size_t i = 0; i < storage.size; i++) {
        x = x * 1664525u + 1013904223u;
        src[i] = x >> 24;
    }
    up_strip_stats stats = {0};
    for (unsigned layer = 0; layer < storage.layers; layer++) {
        for (unsigned level = 0; level < d.levels; level++) {
            nvn_row_layout r;
            assert(!nvn_prepare_rows(&d, level, layer, &r));
            size_t pitch = r.row_bytes + pad, n = pitch * r.rows * r.slices, size = n + 64;
            uint8_t *ref = malloc(size), *got = malloc(size);
            assert(ref && got);
            memset(ref, 0xcd, size);
            memset(got, 0xcd, size);
            assert(!nvn_deswizzle(&d, level, layer, src, ref + 31, pitch));
            assert(!up_strip_decode(&d, level, layer, src, got + 31, pitch, n, enabled, &stats));
            assert(!memcmp(got, ref, size));
            // Isolate the end range first, including partial rows and column tails.
            if (r.rows > 8) {
                memset(got, 0xcd, size);
                assert(nvn_deswizzle_rows(&r, src, got + 31, pitch, 1, r.rows) < 0);
                assert(nvn_deswizzle_rows(&r, src, got + 31, pitch, 0, 7) < 0);
                assert(nvn_deswizzle_rows(&r, src, got + 31, pitch, 0, r.rows + 1) < 0);
                assert(nvn_deswizzle_rows(&r, src, got + 31, r.row_bytes - 1, 0, r.rows) < 0);
                assert(!nvn_deswizzle_rows(&r, src, got + 31, pitch, 8, r.rows));
                for (size_t i = 0; i < 31 + 8 * pitch; i++) assert(got[i] == 0xcd);
                assert(!nvn_deswizzle_rows(&r, src, got + 31, pitch, 0, 8));
                assert(!memcmp(got, ref, size));
            }
            free(got);
            free(ref);
        }
    }
    free(src);
    assert(stats.helper_bytes <= stats.bytes);
    if (expect_job >= 0) assert((stats.jobs != 0) == (expect_job && !fail_start));
}

// Tiled storage is layer-major. Staging is mip-major. Compare every
// destination layer against the serial decoder, including odd ASTC tails.
static void compare_layers(nvn_texdesc d, unsigned level) {
    nvn_texlayout storage;
    nvn_tex_layout(&d, &storage);
    nvn_row_layout r;
    assert(!nvn_prepare_rows(&d, level, 0, &r));
    size_t pitch = r.row_bytes, per = pitch * r.rows, size = per * storage.layers;
    uint8_t *src = malloc(storage.size), *ref = malloc(per), *got = malloc(size + 64);
    assert(src && ref && got);
    uint32_t x = 7;
    for (size_t i = 0; i < storage.size; i++) {
        x = x * 1664525u + 1013904223u;
        src[i] = x >> 24;
    }
    memset(got, 0xcd, size + 64);
    up_strip_stats stats = {0};
    assert(!up_strip_layers(&d, level, storage.layers, src, got + 31, pitch, per, 0, &stats));
    assert(!up_strip_layers(&d, level, storage.layers, src, got + 31, pitch, per - 1, 1, &stats));
    assert(!up_strip_layers(&d, level, storage.layers - 1, src, got + 31, pitch, per, 1, &stats));
    assert(!stats.jobs);
    assert(up_strip_layers(&d, level, storage.layers, src, got + 31, pitch, per, 1, &stats) == 1);
    assert(stats.jobs == (fail_start ? 0u : 1u));
    assert(stats.bytes == (fail_start ? 0 : size) && stats.helper_bytes <= size);
    for (unsigned y = 0; y < storage.layers; y++) {
        assert(!nvn_deswizzle(&d, level, y, src, ref, pitch));
        assert(!memcmp(ref, got + 31 + y * per, per));
    }
    for (size_t i = 0; i < 31; i++) assert(got[i] == 0xcd);
    for (size_t i = 31 + size; i < size + 64; i++) assert(got[i] == 0xcd);
    free(src); free(ref); free(got);
}

static void *contend(void *unused) {
    (void)unused;
    for (int i = 0; i < 4; i++)
        compare((nvn_texdesc){1, 0x25, 0, 0, 512, 512, 1, 1, 0}, i, 1, -1);
    return NULL;
}

int main(int argc, char **argv) {
    fail_start = argc > 1 && !strcmp(argv[1], "fail");
    nvn_texdesc rgba = {1, 0x25, 0, 0, 1024, 1024, 1, 5, 0};
    nvn_gob_switch2 = 0;
    compare(rgba, 0, 1, 0);
    nvn_gob_switch2 = 1;
    compare(rgba, 0, 0, 0);
    compare((nvn_texdesc){1, 0x25, 0, 0, 512, 255, 1, 1, 0}, 0, 1, 0);
    compare((nvn_texdesc){2, 0x25, 0, 0, 512, 257, 3, 2, 0}, 9, 1, 0);
    assert(!up_strip_started);
    compare(rgba, 0, 1, 1);
    assert(up_strip_started == (fail_start ? -1 : 1));
    compare((nvn_texdesc){4, 0x01, 0, 0, 1025, 513, 2, 4, 0}, 3, 1, 1);
    compare((nvn_texdesc){1, 0x19, 0, 0, 671, 385, 1, 3, 0}, 11, 1, 1);
    compare((nvn_texdesc){1, 0x42, 0, 0, 1443, 859, 1, 3, 0}, 5, 1, 1);
    compare((nvn_texdesc){1, 0x4f, 0, 0, 1024, 512, 1, 1, 0}, 0, 1, 1);
    nvn_texdesc astc = {1, 0x7d, 0, 0, 1531, 1027, 1, 4, 0};
    astc.flags = 0x20;
    compare(astc, 7, 1, 1);
    // 56.47 MiB in all. A single level-zero layer is only 467,856 bytes.
    compare_layers((nvn_texdesc){4, 0x8e, 0, 0, 1365, 1365, 90, 11, 0, 1}, 0);
    compare_layers((nvn_texdesc){9, 0x80, 0, 0, 1365, 1365, 12, 5, 0}, 1);
    compare_layers((nvn_texdesc){8, 0x25, 0, 0, 256, 256, 1, 3, 0}, 0);
    compare_layers((nvn_texdesc){4, 0x7d, 0x20, 0, 1323, 993, 4, 3, 0}, 0);
    pthread_t threads[4];
    for (unsigned i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, contend, NULL));
    for (unsigned i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    puts(fail_start ? "PASS: upload serial fallback" : "PASS: upload stripes, array and cube mips, guards and concurrent callers");
    return 0;
}
