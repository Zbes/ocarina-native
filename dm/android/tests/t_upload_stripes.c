static int arrived, leave_hint, left;
// CPU-only upload tests. Invoke with "fail" in a fresh process for startup failure.
#include <assert.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#define BCDEC_BC4BC5_PRECISE
#include "../../third_party/bcdec/bcdec.h"

static int fail_start, fail_burst;
static int start_thread(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    if (fail_start || (arg && fail_burst)) return EAGAIN;
    return pthread_create(thread, attr, fn, arg);
}
#define pthread_create start_thread
#include "../upload_stripes.h"
#undef pthread_create
#include "../texture_async.h"   // both upload modules share the Android translation unit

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
static void compare_layers(nvn_texdesc d, unsigned level, int parallel) {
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
    assert(stats.jobs == (!fail_start && parallel ? 1u : 0u));
    assert(stats.bytes == (!fail_start && parallel ? size : 0) && stats.helper_bytes <= size);
    assert(stats.layout_hits == (parallel ? 0 : storage.layers - 1));
    for (unsigned y = 0; y < storage.layers; y++) {
        assert(!nvn_deswizzle(&d, level, y, src, ref, pitch));
        assert(!memcmp(ref, got + 31 + y * per, per));
    }
    for (size_t i = 0; i < 31; i++) assert(got[i] == 0xcd);
    for (size_t i = 31 + size; i < size + 64; i++) assert(got[i] == 0xcd);
    free(src); free(ref); free(got);
}

static void test_spread(void) {
    for (unsigned layers = 1; layers <= 16; ++layers)
        for (unsigned prepared = 0; prepared < layers; ++prepared)
            for (unsigned per = 1; per <= 33; ++per)
                for (unsigned lanes = 1; lanes <= 3; ++lanes) {
                    uint8_t seen[16 * 33] = {0};
                    unsigned first = prepared * per;
                    for (unsigned i = first; i < layers * per; ++i) {
                        unsigned k = up_layer_ticket(i, per, layers, prepared, lanes);
                        assert(k >= first && k < layers * per && !seen[k]);
                        if (i - first < lanes && i - first < layers - prepared)
                            assert(k == first + (i - first) * per);
                        seen[k] = 1;
                    }
                }
    nvn_row_layout r = {.th=4, .rows=1175, .row_bytes=3550};
    assert(up_bulk_step(&r, 0) == 40 && up_bulk_step(&r, 1) == 128);
    r.th = 0;
    assert(up_bulk_step(&r, 1) == 40);
    r.th = 4; r.row_bytes = 8192;
    assert(up_bulk_step(&r, 1) == 16);
    const size_t mb = 1u << 20, block = 16 * mb;
    uint64_t offset = 0;
    size_t per = 1775u * 1175 * 2;
    assert(up_tail_layers(2 * mb + 1, block, 256, per * 8, per, block, 1, &offset) == 3);
    assert(offset == 2 * mb + 256 && offset + per * 3 < block);
    assert(up_tail_layers(0, block, 256, per * 8, per, block, 1, &offset) == 3);
    assert(!up_tail_layers(10 * mb, block, 256, per * 8, per, block, 1, &offset));
    assert(up_tail_layers(10 * mb, block, 256, per * 8, per, block, 0, &offset) == 1);
    assert(!up_tail_layers(0, block, 256, block + mb, mb, block, 0, &offset));
    assert(!up_tail_layers(0, block, 0, block * 2, mb, block, 0, &offset));
    assert(!up_tail_layers(block + 1, block, 256, block * 2, mb, block, 0, &offset));
    assert(!up_tail_layers(block - 1, block, 256, block * 2, mb, block, 0, &offset));
    puts("PASS: independent layer windows, GOB alignment, bounded staging tails");
}

// Contiguous staging, including one array that exceeds the two-block
// surface cap. Change the source after staging the prefix so a redundant
// decode of any prepared layer is observable even in the tiny mip tails.
static void compare_stream_suffix(nvn_texdesc d, unsigned prepared) {
    nvn_texlayout t;
    nvn_tex_layout(&d,&t);
    assert(t.layers==d.depth && t.layer_size && prepared<t.layers);
    size_t n=0;
    nvn_row_layout rows[UP_MIP_LIMIT];
    for (unsigned l=0;l<d.levels;++l) {
        assert(!nvn_prepare_rows(&d,l,0,&rows[l]));
        n+=(size_t)rows[l].rows*rows[l].row_bytes*t.layers;
    }
    up_strip_stats stats={0};
    up_array_plan p;
    if (d.levels==1) assert(n>(32u<<20));
    assert(!up_plan_array(&d,t.layers,t.size,n,1,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size,n,prepared,0,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size,n,0,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size,n,t.layers,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size,n,t.layers-1,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size-1,n,prepared,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers,t.size,n-t.layers,prepared,1,&stats,&p));
    assert(!up_plan_stream_suffix(&d,t.layers-1,t.size,n,prepared,1,&stats,&p));
    nvn_texdesc bad=d;
    bad.flags|=0x10;
    assert(!up_plan_stream_suffix(&bad,t.layers,t.size,n,prepared,1,&stats,&p));
    bad=d; bad.width=8193;
    assert(!up_plan_stream_suffix(&bad,t.layers,t.size,n,prepared,1,&stats,&p));
    assert(up_plan_stream_suffix(&d,t.layers,t.size,n,prepared,1,&stats,&p));
    assert(!p.group && p.prepared_layers==prepared && p.src_stride==t.layer_size);
    uint8_t *src=malloc(t.size), *ref=malloc(n+64), *got=malloc(n+64);
    assert(src && ref && got);
    uint32_t seed=63;
    for (size_t i=0;i<t.size;++i) {
        seed=seed*1664525u+1013904223u;
        src[i]=(uint8_t)(seed>>24);
    }
    memset(ref,0xcd,n+64);
    memset(got,0xcd,n+64);
    size_t off=31;
    for (unsigned l=0;l<d.levels;++l) {
        size_t stride=(size_t)rows[l].rows*rows[l].row_bytes;
        for (unsigned y=0;y<t.layers;++y) {
            assert(!nvn_deswizzle(&d,l,y,src,ref+off,rows[l].row_bytes));
            if (y<prepared) memcpy(got+off,ref+off,stride);
            off+=stride;
        }
    }
    assert(off==n+31);
    up_array_plan whole;
    assert(!up_plan_contiguous(&d,t.layers,t.size-1,n,&stats,&whole));
    assert(!up_plan_contiguous(&d,t.layers,t.size,n-1,&stats,&whole));
    if (n >= (16u << 20)) {
        assert(up_plan_contiguous(&d,t.layers,t.size,n,&stats,&whole));
        up_strip_stats base = {0};
        uint8_t *full = malloc(n + 64);
        assert(full);
        memset(full,0xcd,n+64);
        assert(up_dispatch_array(&whole,src,full+31,n,&base,NULL)==1);
        assert(!memcmp(full,ref,n+64));
        free(full);
    }
    memset(src,0x19,prepared*t.layer_size);
    assert(up_dispatch_array(&p,src,got+31,n,&stats,NULL)==1);
    assert(stats.array_jobs==1 && stats.array_bytes==(n/t.layers)*(t.layers-prepared));
    assert(!memcmp(got,ref,n+64));
    free(got); free(ref); free(src);
}

// Every output byte must agree with the mip-major serial path, including
// the tiny compressed tails and a final group shorter than one ticket.
static void compare_grid(nvn_texdesc d, unsigned prefix) {
    nvn_texlayout t;
    nvn_tex_layout(&d,&t);
    nvn_row_layout rows[UP_MIP_LIMIT];
    size_t n=0;
    for (unsigned l=0;l<d.levels;l++) {
        assert(!nvn_prepare_rows(&d,l,0,&rows[l]));
        n+=(size_t)rows[l].rows*rows[l].row_bytes*t.layers;
    }
    uint8_t *src=malloc(t.size), *ref=malloc(n+64), *got=malloc(n+64);
    assert(src && ref && got && t.layers>prefix);
    up_strip_stats stats={0};
    assert(!up_dispatch_grid(&d,t.layers,t.size-1,src,got+31,n,prefix,&stats));
    assert(!up_dispatch_grid(&d,t.layers,t.size,src,got+31,n-1,prefix,&stats));
    assert(!up_dispatch_grid(&d,t.layers,t.size,src,got+31,n,t.layers,&stats));
    for (unsigned pass=0;pass<2;pass++) {
        memset(ref,0xb3,n+64);
        memset(got,0xb3,n+64);
        uint32_t seed=31+pass;
        for(size_t i=0;i<t.size;i++) { seed=seed*1664525u+1013904223u; src[i]=seed>>24; }
        size_t off=31;
        for(unsigned l=0;l<d.levels;++l) for(unsigned y=0;y<t.layers;++y) {
            // The prepared prefix must stay untouched, even if the source differs.
            if(y>=prefix) assert(!nvn_deswizzle(&d,l,y,src,ref+off,rows[l].row_bytes));
            off+=(size_t)rows[l].rows*rows[l].row_bytes;
        }
        assert(up_dispatch_grid(&d,t.layers,t.size,src,got+31,n,prefix,&stats)==1);
        assert(!memcmp(ref,got,n+64));
    }
    assert(stats.grid_jobs==2 && stats.grid_bytes==2*(n/t.layers)*(t.layers-prefix));
    assert(stats.grid_tickets>=8 && stats.grid_help<=stats.grid_bytes);
    free(src); free(ref); free(got);
}

static void compare_array(nvn_texdesc d, int exclusive) {
    nvn_texlayout t;
    nvn_tex_layout(&d, &t);
    size_t n = 0;
    nvn_row_layout rows[UP_MIP_LIMIT];
    for (unsigned l = 0; l < d.levels; l++) {
        assert(!nvn_prepare_rows(&d, l, 0, &rows[l]));
        n += (size_t)rows[l].rows * rows[l].row_bytes * t.layers;
    }
    uint8_t *src = malloc(t.size), *ref = malloc(n + 64), *got = malloc(n + 64);
    assert(src && ref && got);
    uint32_t seed = 11;
    for (size_t i = 0; i < t.size; i++) {
        seed = seed * 1664525u + 1013904223u;
        src[i] = seed >> 24;
    }
    memset(ref, 0xcd, n + 64);
    memset(got, 0xcd, n + 64);
    up_strip_stats stats = {0};
    int single = t.layers == 1, wide = !single && t.layer_size > (128u << 10);
    if (single || wide) assert(!up_strip_array(&d, t.layers, src, t.size, got + 31, n, 1, 0, &stats, NULL));
    assert(!up_strip_array(&d, t.layers, src, t.size, got + 31, n, 0, 1, &stats, NULL));
    assert(!up_strip_array(&d, t.layers - 1, src, t.size, got + 31, n, 1, 1, &stats, NULL));
    assert(!up_strip_array(&d, t.layers, src, t.size - 1, got + 31, n, 1, 1, &stats, NULL));
    assert(!up_strip_array(&d, t.layers, src, t.size, got + 31, n - 1, 1, 1, &stats, NULL));
    assert(!up_strip_array(&d, t.layers, src, t.size, got + 31, n + 1, 1, 1, &stats, NULL));
    assert(!stats.jobs && !stats.array_jobs && !stats.single_jobs && !memcmp(ref, got, n + 64));
    for (int pass = 0; pass < 2; pass++) {
        if (pass) memset(src, 0x39, t.size);
        size_t off = 0;
        for (unsigned l = 0; l < d.levels; l++) {
            for (unsigned y = 0; y < t.layers; y++) {
                assert(!nvn_deswizzle(&d, l, y, src, ref + 31 + off, rows[l].row_bytes));
                off += (size_t)rows[l].row_bytes * rows[l].rows;
            }
        }
        assert(off == n);
        assert(up_strip_array(&d, t.layers, src, t.size, got + 31, n, 1, single || wide || pass, &stats, NULL) == 1);
        assert(!memcmp(ref, got, n + 64));
    }
    assert(stats.array_jobs == (single ? 0u : 2u) && stats.array_bytes == (single ? 0 : 2 * n));
    assert(stats.wide_jobs == (wide ? 2u : 0u));
    int surface = up_surface_shape(&d, t.layers, n);
    if (((d.width == 1365 && t.layers == 90) || surface) && up_bulk_enabled()) {
        assert(stats.bulk_arrays == 2 && stats.bulk_tickets > 2u * t.layers);
        assert(stats.bulk_join_ns == stats.wait_ns);
        if (exclusive && !fail_start && up_spread_enabled()) {
            assert(stats.spread_arrays == 2 && stats.spread_bytes == 2 * n);
        }
        if (fail_start || !up_spread_enabled()) assert(!stats.spread_arrays && !stats.spread_bytes);
        if (surface) {
            unsigned step = up_bulk_step(&rows[0], up_spread_enabled());
            assert(stats.bulk_tickets == 2u * t.layers * (1 + (rows[0].rows - 1) / step));
        }
    } else assert(!stats.bulk_arrays && !stats.bulk_tickets && !stats.bulk_join_ns);
    assert(stats.single_jobs == (single ? 2u : 0u) && stats.single_bytes == (single ? 2 * n : 0));
    if (single) assert(!stats.burst_bytes && stats.single_helper_bytes == stats.helper_bytes);
    assert(stats.burst_bytes <= stats.helper_bytes && stats.helper_bytes <= stats.bytes);
    if (exclusive) assert(stats.jobs == (fail_start ? 0u : 2u));
    if (fail_start || fail_burst) assert(!stats.burst_bytes);
    if (single) {
        const char *env = getenv("DM_VK_TEX_BURST");
        int burst = !(env && *env == '0');
        size_t base = (size_t)rows[0].rows * rows[0].row_bytes;
        assert(stats.burst_plans == (burst ? 1u : 0u));
        assert(stats.tail_first == (burst && n - base >= 48u * 1024 ? 2u : 0u));
        assert(stats.burst_join_ns == stats.wait_ns);
        // A cached geometry must never relax validation of either span.
        assert(!up_strip_array(&d, 1, src, t.size - 1, got + 31, n, 1, 1, &stats, NULL));
        assert(!up_strip_array(&d, 1, src, t.size, got + 31, n + 1, 1, 1, &stats, NULL));
        assert(!memcmp(ref, got, n + 64));
        up_strip_stats old = {0};
        memset(got, 0xcd, n + 64);
        assert(up_strip_array_mode(&d, 1, src, t.size, got + 31, n, 1, 1, 0, &old, NULL) == 1);
        assert(!old.burst_plans && !old.tail_first && !memcmp(ref, got, n + 64));
        // Test both the disabled path and a burst using the same validated
        // geometry. The helper's byte count depends on scheduling.
        up_chain_budget share = {0};
        for (int i = 0; i < 12; ++i) assert(!up_chain_permit(&share, 11));
        assert(up_chain_permit(&share, 11));
        for (int enabled = 0; enabled <= 1; ++enabled) {
            up_strip_stats streamed = {0};
            memset(got, 0xcd, n + 64);
            assert(up_strip_array_mode(&d, 1, src, t.size, got + 31, n, 1, 1, enabled, &streamed, &share) == 1);
            assert(!memcmp(ref, got, n + 64));
            assert(!streamed.burst_bytes && streamed.chain_second <= streamed.single_helper_bytes);
            assert(streamed.single_helper_bytes <= n && streamed.chain_backoff <= streamed.chain_offers);
            if (!enabled || up_burst_started <= 0) assert(!streamed.chain_offers && !streamed.chain_second);
            else if (d.format == 0x25) {
                assert(streamed.chain_offers == 1 && streamed.chain_split == 1);
                assert(streamed.chain_relief == (unsigned)(arrived && !leave_hint));
            }
        }
        // Same cache bucket, different number of levels, then original key.
        nvn_texdesc alt = d;
        alt.levels--;
        assert(!up_rows_for(&alt)->plan.layers);
        assert(!up_rows_for(&d)->plan.layers);
        puts("PASS: burst plan spans, replacement, fresh source bytes and ordinary upload order");
    }
    if (wide) {
        up_array_plan plan;
        assert(up_plan_array(&d, t.layers, t.size, n, 1, 1, &stats, &plan));
        up_layer_group g[UP_GROUP_MAX];
        for (unsigned parts = 1; parts <= UP_GROUP_MAX; parts *= 2) {
            size_t per = n / t.layers;
            for (unsigned i = 0; i < parts; ++i) {
                unsigned y = t.layers * i / parts, end = t.layers * (i + 1) / parts;
                g[i] = (up_layer_group){got + 31 + y * per, (end-y) * per, y, end-y};
            }
            assert(!up_group_array(&plan, g, 0, n));
            assert(!up_group_array(&plan, g, UP_GROUP_MAX + 1, n));
            ++g[parts-1].first;
            assert(!up_group_array(&plan, g, parts, n));
            --g[parts-1].first;
            --g[0].bytes;
            assert(!up_group_array(&plan, g, parts, n));
            ++g[0].bytes;
            assert(up_group_array(&plan, g, parts, n));
            // Use distinct layer bytes so swapping layers cannot pass.
            for (unsigned y = 0; y < t.layers; ++y)
                memset(src + y * t.layer_size, (int)(y + parts), t.layer_size);
            memset(got, 0xcd, n + 64);
            size_t out = 0;
            for (unsigned i = 0; i < parts; ++i)
                for (unsigned l = 0; l < d.levels; ++l)
                    for (unsigned y = 0; y < g[i].count; ++y) {
                        assert(!nvn_deswizzle(&d, l, g[i].first+y, src, ref + 31 + out, rows[l].row_bytes));
                        out += (size_t)rows[l].row_bytes * rows[l].rows;
                    }
            assert(out == n);
            assert(up_dispatch_array(&plan, src, NULL, n, &stats, NULL) == 1);
            assert(!memcmp(ref, got, n+64));
            // Seed a validated prefix of complete layers in each mip of
            // group zero. Poison those source layers to detect double work.
            unsigned prefix = g[0].count > 3 ? 3 : 1;
            memset(got, 0xcd, n + 64);
            size_t at = 31;
            for (unsigned l = 0; l < plan.levels; ++l) {
                memcpy(got + at, ref + at, plan.stride[l] * prefix);
                at += plan.stride[l] * g[0].count;
            }
            memset(src, 0xff, prefix * t.layer_size);
            plan.prepared_layers = g[0].count + 1;
            assert(up_dispatch_array(&plan, src, NULL, n, &stats, NULL) < 0);
            plan.prepared_layers = prefix;
            assert(up_dispatch_array(&plan, src, NULL, n, &stats, NULL) == 1);
            assert(!memcmp(ref, got, n+64));
            if (plan.levels==1 && parts>1) {
                // Explicitly prepared complete layers can cross a slice.
                for (unsigned done=4;done<=t.layers;done*=2) {
                    memset(got,0xcd,n+64);
                    memcpy(got+31,ref+31,done*per);
                    memset(src,0xff,done*t.layer_size);
                    plan.prepared_layers=done;
                    plan.prepared_groups=1;
                    assert(up_dispatch_array(&plan,src,NULL,n,&stats,NULL)==1);
                    assert(!memcmp(ref,got,n+64));
                }
                plan.prepared_groups=0;
            }
            plan.prepared_layers = 0;
        }
        puts("PASS: validated prefix layers survive striped and grouped upload");
        puts("PASS: grouped large arrays match serial reference across every mip and layer");
    }
    free(src); free(ref); free(got);
}

// Use the same BC4/5 decoder as the host. Test both cropped edges and the
// output pointer passed to every stripe against a whole-level conversion.
static void convert(int sign, const uint8_t *src, size_t pitch, uint32_t w, uint32_t h,
                    uint8_t *dst, size_t stride, int px) {
    uint8_t tile[32];
    for (unsigned y = 0; y < h; y += 4) for (unsigned x = 0; x < w; x += 4) {
        const uint8_t *b = src + (y / 4) * pitch + (x / 4) * 8 * px;
        if (px == 1) bcdec_bc4(b, tile, 4, sign);
        else bcdec_bc5(b, tile, 8, sign);
        size_t n = (w - x < 4 ? w - x : 4) * px;
        for (unsigned r = 0; r < 4 && y + r < h; r++)
            memcpy(dst + (y + r) * stride + x * px, tile + r * 4 * px, n);
    }
}

static void compare_bc(nvn_texdesc d, unsigned level, unsigned layer) {
    nvn_texlayout storage;
    nvn_tex_layout(&d, &storage);
    nvn_row_layout r;
    assert(!nvn_prepare_rows(&d, level, layer, &r));
    unsigned w = d.width >> level, h = d.height >> level;
    int px = d.format >= 0x4b ? 2 : 1, sign = !(d.format & 1);
    size_t pitch = r.row_bytes, raw = pitch * r.rows, out = (size_t)w * h * px;
    uint8_t *src = malloc(storage.size), *tmp = malloc(raw + 64), *ref = malloc(out + 64), *got = malloc(out + 64);
    assert(src && tmp && ref && got);
    uint32_t seed = 9;
    for (size_t k = 0; k < storage.size; k++) {
        seed = seed * 1664525u + 1013904223u;
        src[k] = seed >> 24;
    }
    memset(tmp, 0xcd, raw + 64);
    memset(ref, 0xef, out + 64);
    memset(got, 0xef, out + 64);
    assert(!nvn_deswizzle(&d, level, layer, src, tmp + 32, pitch));
    convert(sign, tmp + 32, pitch, w, h, ref + 31, w * px, px);
    memset(tmp, 0xcd, raw + 64);
    up_bc bc = {convert, got + 31, w, h, sign, px};
    up_strip_stats stats = {0};
    assert(!up_strip_bc(&d, level, layer, src, tmp + 32, pitch, bc, 0, &stats));
    assert(!up_strip_bc(&d, level, layer, src, tmp + 32, pitch + 1, bc, 1, &stats));
    assert(up_strip_bc(&d, level, layer, src, tmp + 32, pitch, bc, 1, &stats) == 1);
    assert(stats.bc_jobs == !fail_start && stats.helper_bytes <= raw);
    assert(!memcmp(ref, got, out + 64));
    for (unsigned k = 0; k < 32; k++)
        assert(tmp[k] == 0xcd && tmp[32 + raw + k] == 0xcd);
    free(src); free(tmp); free(ref); free(got);
}

static void compare_cached(void) {
    nvn_texdesc d = {1, 0x7b, 0, 0, 1536, 1536, 1, 11, 0};
    up_strip_stats stats = {0};
    for (int variant = 0; variant < 3; variant++) {
        d.flags = variant == 1 ? 0x20 : 0;
        d.pkg_block_h = variant == 2 ? 1 : 0;
        uint64_t old = stats.layout_hits;
        for (int pass = 0; pass < 2; pass++) {
            for (unsigned l = 0; l < d.levels; l++) {
                nvn_row_layout got, ref;
                assert(!nvn_prepare_rows(&d, l, 0, &ref));
                assert(!up_strip_prepare(&d, l, 0, &got, &stats));
                assert(got.base == ref.base && got.storage_width == ref.storage_width &&
                       got.row_bytes == ref.row_bytes && got.rows == ref.rows &&
                       got.slices == ref.slices && got.th == ref.th && got.td == ref.td);
            }
            assert(stats.layout_hits == old + pass * d.levels);
        }
        nvn_row_layout unused;
        assert(up_strip_prepare(&d, d.levels, 0, &unused, &stats) == -1);
        assert(up_strip_prepare(&d, 0, 1, &unused, &stats) == -1);
    }
}

// Stage cold and warm chains into a tightly packed, guarded allocation.
// A changed source must be read even on a full layout hit. Evict the key
// between planning and copying to exercise the replay-local snapshot.
static void compare_small_mips(nvn_texdesc d) {
    nvn_texlayout storage;
    nvn_tex_layout(&d, &storage);
    uint8_t *src = malloc(storage.size);
    assert(src);
    nvn_row_layout rows[UP_MIP_LIMIT], other[UP_MIP_LIMIT];
    up_strip_stats stats = {0};
    assert(!up_small_mips(&d, rows, 0, &stats));
    nvn_gob_switch2 = 0;
    assert(!up_small_mips(&d, rows, 1, &stats));
    nvn_gob_switch2 = 1;
    for (unsigned pass = 0; pass < 2; pass++) {
        uint64_t old = stats.layout_hits;
        size_t total = up_small_mips(&d, rows, 1, &stats);
        assert(total && total < UP_SERIAL_BYTES);
        if (pass) {
            assert(stats.layout_hits == old + d.levels);
            nvn_texdesc alt = d;
            alt.pkg_block_h = 1;
            assert(up_small_mips(&alt, other, 1, &stats));
            assert(stats.layout_hits == old + d.levels);
        }
        for (size_t i = 0; i < storage.size; i++) src[i] = (uint8_t)(i * 37 + (i >> 8) + pass);
        uint8_t *ref = malloc(total + 64), *got = malloc(total + 64);
        assert(ref && got);
        memset(ref, 0xcd, total + 64);
        memset(got, 0xcd, total + 64);
        size_t off = 0;
        for (unsigned l = 0; l < d.levels; l++) {
            nvn_row_layout r;
            assert(!nvn_prepare_rows(&d, l, 0, &r));
            size_t n = (size_t)r.row_bytes * r.rows;
            assert(n <= total - off);
            assert(!nvn_deswizzle(&d, l, 0, src, ref + 31 + off, r.row_bytes));
            assert(!nvn_deswizzle_rows(&rows[l], src, got + 31 + off, rows[l].row_bytes, 0, rows[l].rows));
            off += n;
        }
        assert(off == total && !memcmp(ref, got, total + 64));
        free(got);
        free(ref);
    }
    assert(!stats.jobs);
    free(src);
}

static void small_mip_fallback(void) {
    nvn_row_layout rows[UP_MIP_LIMIT];
    up_strip_stats stats = {0};
    nvn_texdesc d = {1, 0x49, 0, 0, 256, 256, 1, 9, 0};
    d.flags = 0x10;
    assert(!up_small_mips(&d, rows, 1, &stats));
    d.flags = 0;
    d.target = 4;
    assert(!up_small_mips(&d, rows, 1, &stats));
    d.target = 1;
    d.levels = UP_MIP_LIMIT + 1;
    assert(!up_small_mips(&d, rows, 1, &stats));
    d.levels = 1;
    assert(!up_small_mips(&d, rows, 1, &stats));
    d.levels = 11;
    d.width = d.height = 1024;
    assert(!up_small_mips(&d, rows, 1, &stats));
    // A partial cache entry from a rejected chain cannot authorize a batch.
    assert(!up_small_mips(&d, rows, 1, &stats));
}

// The helper is deliberately stalled inside a fake filesystem. A real
// parallel upload must finish with identical bytes before the hint returns.
#include <unistd.h>
static pthread_mutex_t hint_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t hint_cv = PTHREAD_COND_INITIALIZER;

static void stalled_advice(int fd, uint64_t off, size_t n) {
    assert(fd == 41 && off == 16384 && n == UP_HINT_LIMIT);
    pthread_mutex_lock(&hint_mu);
    arrived = 1;
    pthread_cond_signal(&hint_cv);
    while (!leave_hint) pthread_cond_wait(&hint_cv, &hint_mu);
    left = 1;
    pthread_cond_signal(&hint_cv);
    pthread_mutex_unlock(&hint_mu);
}

static void test_fault_watch(void) {
    up_watch_budget sample = {0};
    up_watch_stats late = {0};
    up_hint_budget hints = {0};
    for (unsigned i = 0; i < UP_SLOW_LOG_LIMIT; i++)
        assert(!up_watch_slow(&hints, NULL, i, 0));
    assert(!hints.until && !late.slow);
    // A burst of medium uploads cannot exhaust the large-upload reserve.
    assert(!up_watch_permit(&sample, 100, UP_WATCH_MIN - 1));
    for (unsigned i = 0; i < UP_WATCH_MAX - UP_WATCH_RESERVED; ++i)
        assert(up_watch_permit(&sample, 100, UP_WATCH_MIN));
    assert(!up_watch_permit(&sample, 100, UP_WATCH_LARGE - 1));
    for (unsigned i = 0; i < UP_WATCH_RESERVED; ++i)
        assert(up_watch_permit(&sample, 100, UP_WATCH_LARGE));
    assert(!up_watch_permit(&sample, 100, UINT64_MAX));
    assert(up_watch_permit(&sample, 101, UP_WATCH_MIN));
    assert(!up_watch_slow(&hints, &late, 101, 0));
    assert(!up_hint_permit(&hints, 101));
    assert(up_watch_slow(&hints, &late, 102, 31));
    for (unsigned i = 0; i < UP_HINT_PER_FRAME; ++i) assert(up_hint_permit(&hints, 102));
    assert(up_watch_slow(&hints, &late, 102, 1));
    assert(!up_hint_permit(&hints, 102));
    assert(up_watch_slow(&hints, &late, 104, 2));
    assert(up_hint_permit(&hints, 223) && !up_hint_permit(&hints, 224));
    assert(!up_watch_slow(&hints, &late, 224, -1));
    assert(!up_hint_permit(&hints, 224));
    assert(up_watch_slow(&hints, &late, 224, 1));
    assert(up_hint_permit(&hints, 224));
    assert(late.slow == 6 && late.faults == 4 && late.rearms == 2);
    assert(!up_hint_permit(&hints, 108000));
    assert(up_watch_permit(&sample, 108000, UP_WATCH_LARGE));
    assert(up_watch_slow(&hints, &late, 108000, 1));
    assert(late.rearms == 3 && up_hint_permit(&hints, 108000));
    puts("PASS: bounded post-log fault sampling, large-upload reserve and late read-ahead reactivation");
}

static _Atomic int drained;
static void count_advice(int fd, uint64_t off, size_t n) {
    assert(fd == 62 && off == 4096 && n == 131072);
    atomic_fetch_add(&drained, 1);
}

static void test_hints(nvn_texdesc rgba) {
    up_hint_queue q = {0};
    up_file_hint x = {count_advice, 62, 4096, 131072};
    up_file_hint y = x;
    y.offset += x.bytes;
    assert(up_hint_push(&q, x, 72, 100));
    assert(!up_hint_push(&q, x, 73, 110));
    assert(up_hint_push(&q, y, 73, 120));
    up_file_hint z = y; z.fd++;
    assert(!up_hint_push(&q, z, 73, 121));
    up_hint_prune(&q, 100 + UP_HINT_LIFE_NS);
    assert(q.n == 1 && up_hint_queued(&q, y) && !up_hint_queued(&q, x));
    assert(up_hint_pop(&q).frame == 73 && !q.n);
    assert(atomic_exchange(&up_hint_expired, 0) == 1);
    assert(up_hint_push(&q, y, 75, 1000));
    assert(up_hint_push(&q, x, 76, 1001));
    assert(up_hint_pop(&q).frame == 75 && up_hint_pop(&q).frame == 76 && !q.n);
    z.bytes = 1024*1024;
    assert(!up_hint_push(&q, z, 80, 1100));
    fb_piece p = {.lo = 0x10000, .hi = 0x110000, .off = 0};
    up_file_hint hint = {.fd = 41, .issue = stalled_advice};
    assert(!up_hint_span(&p, p.lo - 1, 65536, 4096, &hint));
    assert(!up_hint_span(&p, p.hi - 4096, 65536, 4096, &hint));
    assert(!up_hint_span(&p, p.lo, UINT64_MAX, 4096, &hint));
    assert(!up_hint_span(&p, p.lo, 4096, 4096, &hint));
    assert(!up_hint_span(&p, p.lo, 65536, 0, &hint));
    assert(!up_hint_span(&p, p.lo, 65536, 6144, &hint));
    p.off = INT64_MAX - 4096;
    assert(!up_hint_span(&p, p.lo, 65536, 4096, &hint));
    p.off = 8192;
    assert(up_hint_span(&p, p.lo + 1, 40960, 4096, &hint));
    assert(hint.offset == 12288 && hint.bytes == 36864);
    p.off = 0;
    assert(up_hint_span(&p, p.lo + 13, 512 * 1024, 16384, &hint));
    assert(hint.offset == 16384 && hint.bytes == UP_HINT_LIMIT);
    _Atomic uint64_t next = 0;
    assert(!up_ahead_ticket(&next, 0, 0));
    for (int i = 0; i < UP_AHEAD_ATTEMPTS; ++i) assert(up_ahead_ticket(&next, 300, 540));
    assert(!up_ahead_ticket(&next, 300, 540) && !up_ahead_ticket(&next, 299, 540));
    assert(up_ahead_ticket(&next, 301, 540) && up_ahead_ticket(&next, 539, 540));
    assert(!up_ahead_ticket(&next, 540, 540));
    assert(!up_ahead_ticket(&next, UINT64_MAX - 1, UINT64_MAX));
    up_ahead_history history = {0};
    assert(!up_ahead_seen(&history, hint, 50));
    up_ahead_save(&history, hint, 50);
    assert(up_ahead_seen(&history, hint, 50) && up_ahead_seen(&history, hint, 57));
    assert(!up_ahead_seen(&history, hint, 58) && !up_ahead_seen(&history, hint, 49));
    up_file_hint other = hint;
    other.fd++;
    assert(!up_ahead_seen(&history, other, 51));
    other = hint; other.bytes++;
    assert(!up_ahead_seen(&history, other, 51));
    other = hint; other.bytes /= 2;
    assert(up_ahead_seen(&history, other, 51));
    for (unsigned i = 0; i < UP_AHEAD_RECENT; ++i) {
        other.offset += 16384;
        up_ahead_save(&history, other, 51);
    }
    assert(!up_ahead_seen(&history, hint, 51));
    up_hint_budget b = {0};
    assert(!up_hint_permit(&b, 1000));
    up_hint_fault(&b, 1000);
    for (int i = 0; i < UP_HINT_PER_FRAME; ++i) assert(up_hint_permit(&b, 1000));
    assert(!up_hint_permit(&b, 1000) && up_hint_permit(&b, 1001));
    assert(up_hint_permit(&b, 1119) && !up_hint_permit(&b, 1120));
    if (fail_start) {
        assert(!up_hint_offer(hint));
        return;
    }
    alarm(30);
    while (up_hint_submit(hint, 60, 1) != UP_HINT_SENT) usleep(100);
    pthread_mutex_lock(&hint_mu);
    while (!arrived) pthread_cond_wait(&hint_cv, &hint_mu);
    pthread_mutex_unlock(&hint_mu);
    assert(up_hint_submit(hint, 61, 0) == UP_HINT_RECENT);
    assert(up_hint_submit(hint, 68, 0) == UP_HINT_BUSY);
    assert(!up_hint_offer(hint));
    puts("PASS: early file advice, bounded attempts, deduplication and expiry");
    compare(rgba, 0, 1, 1);
    compare_array((nvn_texdesc){4, 0x4b, 0, 0, 128, 128, 200, 8, 0}, 1);
    // While advice is stalled the spare helper can take medium
    // chains without requiring the first one to return.
    compare_array((nvn_texdesc){1, 0x25, 0, 0, 256, 256, 1, 9, 0}, 1);
    while (up_hint_send(x, 80, 1, 1) == UP_HINT_BUSY) usleep(100);
    pthread_mutex_lock(&hint_mu);
    leave_hint = 1;
    pthread_cond_signal(&hint_cv);
    while (!left) pthread_cond_wait(&hint_cv, &hint_mu);
    pthread_mutex_unlock(&hint_mu);
    // A delayed worker is allowed to drop a stale entry. Either
    // completion or expiry must be visible and release the queue.
    for (;;) {
        pthread_mutex_lock(&up_strip_mu);
        int done = !up_hint_deferred.n && !up_hint_active;
        pthread_mutex_unlock(&up_strip_mu);
        if (done) break;
        usleep(100);
    }
    assert(atomic_load(&up_hint_buffered) == 1);
    assert(atomic_load(&up_hint_drained) == (unsigned)atomic_load(&drained));
    assert(atomic_load(&up_hint_drained) + atomic_load(&up_hint_expired) == 1);
    alarm(0);
    puts("PASS: bounded pool file hints, guarded ranges, no upload wait on stalled advice");
}

static void *contend(void *unused) {
    (void)unused;
    for (int i = 0; i < 4; i++)
        compare((nvn_texdesc){1, 0x25, 0, 0, 512, 512, 1, 1, 0}, i, 1, -1);
    compare_array((nvn_texdesc){4, 0x48, 0, 0, 129, 123, 101, 8, 0}, 0);
    return NULL;
}

static void check_copy_priority(void) {
    // Run before any real worker starts. Simulate a copy arriving between
    // the first and second chunks of a file hint.
    up_stripes job={0};
    up_file_hint h={count_advice,62,4096,3*UP_HINT_LIMIT};
    up_ahead_save(&up_history,h,10);
    assert(!up_hint_yield_copy(h.fd,h.offset,UP_HINT_LIMIT));
    assert(up_ahead_seen(&up_history,h,10));
    up_strip_pending=&job;
    assert(up_hint_yield_copy(h.fd,h.offset,UP_HINT_LIMIT));
    up_strip_pending=NULL;
    assert(!up_ahead_seen(&up_history,h,10));
    h.bytes=UP_HINT_LIMIT;
    assert(up_ahead_seen(&up_history,h,10));
    up_history=(up_ahead_history){0};
    puts("PASS: copy preempts speculative advice and keeps only the completed range");
}
int main(int argc, char **argv) {
    check_copy_priority();
    fail_start = argc > 1 && !strcmp(argv[1], "fail");
    up_chain_budget budget = {0};
    for (int i = 0; i < 12; ++i) assert(!up_chain_permit(&budget, 0));
    assert(up_chain_permit(&budget, 0));
    for (int i = 0; i < 3; ++i) assert(!up_chain_feedback(&budget, 0, 0));
    assert(!up_chain_feedback(&budget, 4096, 149999) && !budget.misses);
    for (int i = 0; i < 4; ++i) assert(up_chain_feedback(&budget, 0, 0) == (i == 3));
    for (int i = 0; i < 16; ++i) assert(!up_chain_permit(&budget, 0));
    assert(up_chain_permit(&budget, 0));
    assert(up_chain_feedback(&budget, 4096, 150000));
    assert(!up_chain_permit(&budget, 1) && budget.chains == 1 && !budget.skip);
    nvn_texdesc rgba = {1, 0x25, 0, 0, 1024, 1024, 1, 5, 0};
    nvn_gob_switch2 = 0;
    compare(rgba, 0, 1, 0);
    nvn_gob_switch2 = 1;
    test_spread();
    for (unsigned count = 4; count <= 24; ++count) {
        unsigned covered = 0;
        for (unsigned i = 0; i < count; ++i) {
            assert(up_mip_ticket(i, count, 0) == i);
            unsigned ticket = up_mip_ticket(i, count, 1);
            assert(ticket < count && !(covered & (1u << ticket)));
            if (!i) assert(ticket == count - 1);
            covered |= 1u << ticket;
        }
        assert(covered == (1u << count) - 1);
    }
    compare_cached();
    compare_small_mips((nvn_texdesc){1, 0x49, 0, 0, 256, 256, 1, 9, 0});
    compare_small_mips((nvn_texdesc){1, 0x7d, 0, 0, 253, 129, 1, 8, 0});
    compare_small_mips((nvn_texdesc){1, 0x25, 0, 0, 137, 99, 1, 8, 0});
    small_mip_fallback();
    puts("PASS: small mip chains, source updates, layout eviction and fallbacks");
    compare(rgba, 0, 0, 0);
    compare((nvn_texdesc){1, 0x25, 0, 0, 512, 255, 1, 1, 0}, 0, 1, 0);
    compare((nvn_texdesc){2, 0x25, 0, 0, 512, 257, 3, 2, 0}, 9, 1, 0);
    assert(!up_strip_started);
    compare(rgba, 0, 1, 1);
    assert(up_strip_started == (fail_start ? -1 : 1));
    up_strip_stats small = {0};
    nvn_texdesc tiny = {1, 0x49, 0, 0, 256, 256, 1, 9, 0};
    assert(!up_strip_array(&tiny, 1, NULL, 0, NULL, UP_CHAIN_MIN - 1, 1, 1, &small, NULL));
    assert(!up_strip_array(&tiny, 1, NULL, 0, NULL, UP_CHAIN_MAX + 1, 1, 1, &small, NULL));
    compare_array((nvn_texdesc){1, 0x49, 0, 0, 576, 576, 1, 10, 0}, 1);
    compare_array((nvn_texdesc){1, 0x8c, 0, 0, 1024, 1024, 1, 11, 0}, 1);
    compare_array((nvn_texdesc){1, 0x25, 0, 0, 256, 256, 1, 9, 0}, 1);
    assert(!up_burst_started);
    // Simulate extra worker creation failure before any array helper runs.
    fail_burst = 1;
    nvn_texdesc surface = {4, 0x06, 0, 0, 1180, 1740, 8, 1, 0, 1};
    assert(up_surface_shape(&surface, 8, 1180u * 1740 * 8 * 2));
    assert(up_surface_shape(&surface, 8, 1775u * 1175 * 8 * 2));
    assert(!up_surface_shape(&surface, 8, 16u << 20));
    assert(!up_surface_shape(&surface, 8, (32u << 20) + 32));
    assert(!up_surface_shape(&surface, 7, 21u << 20));
    assert(!up_surface_shape(&surface, 9, 9u * 3600000));
    surface.samples = 2;
    assert(!up_surface_shape(&surface, 8, 24u << 20));
    surface.samples = 1;
    compare_array(surface, 1);
    compare_array((nvn_texdesc){1, 0x25, 0, 0, 256, 256, 1, 9, 0}, 1);
    compare_array((nvn_texdesc){4, 0x48, 0, 0, 128, 128, 200, 8, 0}, 1);
    compare_array((nvn_texdesc){4, 0x80, 0, 0, 1365, 1365, 90, 11, 0, 1}, 1);
    pthread_mutex_lock(&up_strip_mu);
    assert(up_burst_started == (fail_start ? 0 : -1));
    up_burst_started = 0;  // only the failed launch is reset for this test
    pthread_mutex_unlock(&up_strip_mu);
    fail_burst = 0;
    compare_array((nvn_texdesc){4, 0x06, 0, 0, 1775, 1175, 8, 1, 0, 1}, 1);
    puts("PASS: two-slice 2D surfaces, partial last stripe, second helper fallback");
    compare_stream_suffix((nvn_texdesc){4,0x06,0,0,1800,1380,8,1,0,1},1);
    compare_stream_suffix((nvn_texdesc){4,0x80,0,0,1365,1365,24,11,0,1},3);
    puts("PASS: prepared streaming suffix, oversized surface and mip-major byte parity");
    compare_grid((nvn_texdesc){1,0x25,0,0,1025,769,1,10,0},0);
    compare_grid((nvn_texdesc){1,0x4b,0,0,4096,4096,1,1,0},0);
    compare_grid((nvn_texdesc){4,0x80,0,0,1024,1024,4,11,0,1},1);
    compare_grid((nvn_texdesc){4,0x25,0,0,513,511,7,9,0,1},2);
    puts("PASS: combined mip schedule, 4K, odd sizes, prepared layers and serial parity");
    compare_array((nvn_texdesc){1, 0x25, 0, 0, 256, 256, 1, 9, 0}, 1);
    puts("PASS: streamed mip burst admission, existing helper reuse, bounded backoff and exact output");
    test_fault_watch();
    test_hints(rgba);
    compare_array((nvn_texdesc){4, 0x8e, 0, 0, 1365, 1365, 90, 11, 0, 1}, 1);
    puts("PASS: large array scheduling, complete byte comparison and helper fallback");
    puts("PASS: 576/1024 medium chains and 1365x1365x90 wide arrays with serial fallback");
    compare_array((nvn_texdesc){4, 0x48, 0, 0, 128, 128, 378, 8, 0}, 1);
    compare_array((nvn_texdesc){4, 0x4b, 0, 0, 128, 128, 200, 8, 0}, 1);
    assert(up_burst_started == (fail_start ? 0 : 1));
    puts("PASS: array chains, guarded mip order, refreshed sources and worker failure");
    compare((nvn_texdesc){4, 0x01, 0, 0, 1025, 513, 2, 4, 0}, 3, 1, 1);
    compare((nvn_texdesc){1, 0x19, 0, 0, 671, 385, 1, 3, 0}, 11, 1, 1);
    compare((nvn_texdesc){1, 0x42, 0, 0, 1443, 859, 1, 3, 0}, 5, 1, 1);
    compare((nvn_texdesc){1, 0x4f, 0, 0, 1024, 512, 1, 1, 0}, 0, 1, 1);
    nvn_texdesc astc = {1, 0x7d, 0, 0, 1531, 1027, 1, 4, 0};
    astc.flags = 0x20;
    compare(astc, 7, 1, 1);
    // 56.47 MiB in all. A single level-zero layer is only 467,856 bytes.
    compare_layers((nvn_texdesc){4, 0x8e, 0, 0, 1365, 1365, 90, 11, 0, 1}, 0, 1);
    compare_layers((nvn_texdesc){9, 0x80, 0, 0, 1365, 1365, 12, 5, 0}, 1, 1);
    compare_layers((nvn_texdesc){8, 0x25, 0, 0, 256, 256, 1, 3, 0}, 0, 1);
    compare_layers((nvn_texdesc){4, 0x7d, 0x20, 0, 1323, 993, 4, 3, 0}, 0, 1);
    compare_layers((nvn_texdesc){4, 0x8e, 0, 0, 131, 131, 90, 8, 0, 1}, 7, 0);
    compare_layers((nvn_texdesc){8, 0x25, 0, 0, 256, 256, 1, 3, 0}, 2, 0);
    compare_bc((nvn_texdesc){1, 0x49, 0, 0, 512, 512, 1, 10, 0}, 0, 0);
    compare_bc((nvn_texdesc){1, 0x49, 0, 0, 1152, 1152, 1, 11, 0}, 0, 0);
    compare_bc((nvn_texdesc){4, 0x4c, 0, 0, 1311, 1031, 2, 4, 0}, 1, 1);
    puts("PASS: software BC stripes, cached and layered mip tails");
    pthread_t threads[4];
    for (unsigned i = 0; i < 4; i++) assert(!pthread_create(&threads[i], NULL, contend, NULL));
    for (unsigned i = 0; i < 4; i++) assert(!pthread_join(threads[i], NULL));
    puts(fail_start ? "PASS: upload serial fallback" : "PASS: upload stripes, array and cube mips, guards and concurrent callers");
    return 0;
}
