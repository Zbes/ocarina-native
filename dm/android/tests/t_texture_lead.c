#include <assert.h>
#include <stdio.h>

enum { UP_HINT_LIMIT = 128u << 10, UP_HINT_MIN = 32u << 10, UP_MIP_LIMIT = 16 };
#include "../texture_lead.h"

static void test_surface(void) {
    const uint64_t k = 1024, layer = 1888 * k, limit = 8 * 1024 * k;
    assert(up_surface_range(7552 * k, 7552 * k, 1, 1, 1, 1));
    assert(up_surface_range(3 * layer, layer, 4, 3, 1, 0));
    assert(up_surface_range(15 * 344 * k, 344 * k, 4, 15, 10, 1));
    assert(up_surface_range(limit, limit / 16, 4, 16, UP_MIP_LIMIT, 1));
    assert(!up_surface_range(UP_MEDIUM_MAX, 0, 1, 1, 1, 1));
    assert(!up_surface_range(limit + 1, 0, 1, 1, 1, 1));
    assert(!up_surface_range(limit, 0, 1, 1, 2, 1));
    assert(!up_surface_range(limit, 0, 1, 2, 1, 1));
    assert(!up_surface_range(limit, 0, 1, 1, 1, 2));
    assert(!up_surface_range(3 * layer, layer, 2, 3, 1, 1));
    assert(!up_surface_range(3 * layer, layer, 4, 3, 1, 4));
    assert(!up_surface_range(3 * layer, layer, 4, 3, 7, 1));
    assert(!up_surface_range(3 * layer, layer, 4, 3, UP_MIP_LIMIT + 1, 1));
    assert(!up_surface_range(3 * layer, layer, 4, 4, 1, 1));
    assert(!up_surface_range(3 * layer, UINT64_MAX, 4, 3, 1, 1));
    assert(!up_surface_range(17 * 256 * k, 256 * k, 4, 17, 1, 1));
    // Three at once, then at most one additional attempt every 15 presents.
    _Atomic uint64_t next = 0;
    for (unsigned frame = 0; frame < 125; frame++) {
        unsigned expected = frame == 0 ? 3 : (frame % 15 == 0);
        assert(!up_surface_ticket(&next, frame, 1));
        for (unsigned i = 0; i < expected; i++) assert(up_surface_ticket(&next, frame, 0));
        assert(!up_surface_ticket(&next, frame, 0));
        assert(!up_surface_ticket(&next, 0, 0));
    }
    assert(up_surface_ticket(&next, 300, 0));
    assert(!up_surface_ticket(&next, 124, 0));
    assert(!up_surface_ticket(&next, UINT64_MAX, 0));
    for (size_t page = 4096; page <= 16384; page *= 2)
        assert(up_lead_pages(3*layer, 1, page, page, UP_HINT_LIMIT, UP_MEDIUM_UNITS) == 512*k);
    puts("PASS: bounded surface prefix advice, short arrays and burst refill");
}

static void test_cold(void) {
    const uint64_t stride = 0xa0a00, size = 90 * stride;
    const size_t n = UP_HINT_LIMIT;
    assert(up_cold_array(size, stride, 90));
    assert(up_cold_array(90 * 0xa1000, 0xa1000, 90));
    assert(up_cold_array(256u << 20, 1u << 20, 256));
    assert(!up_cold_array(8u << 20, 128u << 10, 64));
    assert(!up_cold_array(257u << 20, 1u << 20, 257));
    assert(!up_cold_array(63 * stride, stride, 63));
    assert(!up_cold_array(2049 * 32768, 32768, 2049));
    assert(!up_cold_array(128u << 20, 2u << 20, 64));
    assert(!up_cold_array(size, 0, 90));
    assert(!up_cold_array(size - 1, stride, 90));
    assert(!up_cold_array(UINT64_MAX, UINT64_MAX, UINT32_MAX));
    assert(up_lead_bytes(size, stride, 0, 0, 4096, n) == n);
    for (unsigned page = 4096; page <= 16384; page *= 2) {
        assert(up_lead_range(size, 1, page, page, n) == 2*n);
        assert(up_lead_range(size, 0, page, page, n) == n);
        assert(up_lead_range(size, page+1, page, page, n) == n);
        assert(up_lead_range(size, 0, 1, page, n) == n);
        assert(up_lead_range(size, 0, 0, page, n/2) == n/2);
        uint64_t end = (uint64_t)INT64_MAX + 1 - 2*n;
        assert(up_lead_range(size, end, end, page, n) == n);
    }
    assert(up_lead_range(UINT64_MAX, 0, 0, 4096, n) == n);
}

static void test_reload(void) {
    _Atomic uint64_t init = 0, replay = 0;
    const uint64_t size = 90u * 0xa0a00u;
    assert(up_reload_ticket(&init, 0) && up_reload_ticket(&init, 0));
    assert(!up_reload_ticket(&init, 0));
    for (uint64_t f = 1; f <= 256; ++f) {
        assert(up_reload_ticket(&init, f));
        assert(!up_reload_ticket(&init, f-1));
        assert(up_reload_ticket(&init, f));
        assert(!up_reload_ticket(&init, f));
        assert(up_reload_ticket(&replay, f) && up_reload_ticket(&replay, f));
        assert(!up_reload_ticket(&replay, f));
    }
    assert(!up_reload_ticket(&init, UINT64_MAX / 2));
    assert(!up_reload_ticket(&replay, UINT64_MAX));
    assert(!up_reload_width(UP_RELOAD_MIN-1, 1, 0, 1, 1, 2));
    assert(!up_reload_width(size, 0, 0, 1, 1, 2));
    assert(!up_reload_width(size, 1, 1, 1, 1, 2));
    assert(up_reload_width(UP_RELOAD_MIN, 1, 0, 0, 1, 0) == 2);
    assert(up_reload_width(size, 1, 0, 1, 1, 0) == 4);
    assert(up_reload_width(size, 1, 0, 1, 1, 2) == 8);
    assert(up_reload_width(size, 1, 0, 1, 2, 2) == 4);
    assert(up_reload_width(size, 1, 0, 0, 3, 2) == 2);
    size_t n = UP_HINT_LIMIT;
    for (size_t page = 4096; page <= 16384; page *= 2) {
        for (unsigned k = 2; k <= 8; k *= 2) {
            assert(up_lead_pages(size, 3, page, page, n, k) == n*k);
            assert(up_lead_pages(size, 0, 1, page, n, k) == n);
            assert(up_lead_pages(n*k, 1, page, page, n, k) == n*k-page);
            uint64_t end = (uint64_t)INT64_MAX + 1 - n*k;
            assert(up_lead_pages(size, end, end, page, n, k) == n);
        }
        assert(up_lead_pages(size, 0, 0, page, n, 16) == n);
    }
    puts("PASS: large array reload slots, pressure fallback and bounded extension");
}

static void test_prime(void) {
    _Atomic uint64_t next = 0, shared = 0;
    const size_t n = 176u << 10;
    assert(!up_prime_ticket(&next, 0, UP_HINT_LIMIT - 1, 10, 0));
    assert(!up_prime_ticket(&next, 0, UP_SMALL_MAX + 1, 10, 0));
    assert(!up_prime_ticket(&next, 0, UINT64_MAX, 10, 0));
    assert(!up_prime_ticket(&next, 0, n, 7, 0));
    assert(!up_prime_ticket(&next, 0, n, UP_MIP_LIMIT + 1, 0));
    assert(!up_prime_ticket(&next, 0, n, 10, 1));
    assert(!up_small_ticket(&shared, 0, 0, 0));
    assert(up_prime_ticket(&next, 0, n, 10, 0)); // before the first fault
    assert(!up_prime_ticket(&next, 0, n, 10, 0));
    assert(up_prime_ticket(&next, 1, UP_HINT_LIMIT, 8, 0));
    assert(up_small_ticket(&shared, 1, 60, 0)); // separate burst allowance
    assert(!up_prime_ticket(&next, 0, n, 10, 0));
    assert(up_prime_ticket(&next, 3, UP_SMALL_MAX, UP_MIP_LIMIT, 0));
    assert(!up_prime_ticket(&next, 2, n, 10, 0));
    assert(!up_prime_ticket(&next, UINT64_MAX, n, 10, 0));
    for (size_t page = 4096; page <= 16384; page *= 2) {
        assert(up_lead_pages(n, 0, 0, page, UP_HINT_LIMIT, 2) == n);
        assert(up_lead_pages(n, 3, page, page, UP_HINT_LIMIT, 2) == n - page);
    }
    puts("PASS: bounded small mip initialization advice before and during fault bursts");
}

static void test_medium(void) {
    _Atomic uint64_t next = 0;
    const uint64_t layer = 46u << 10, array = 9 * layer, single = 1152u << 10;
    // Reject bad layout/target and pressure before spending a ticket.
    assert(!up_medium_ticket(&next, 0, UP_SMALL_MAX, 0, 1, 1, 10, 1, 0));
    assert(!up_medium_ticket(&next, 0, UP_MEDIUM_MAX+1, 0, 1, 1, 10, 1, 0));
    assert(!up_medium_ticket(&next, 0, single, 0, 1, 1, 7, 1, 0));
    assert(!up_medium_ticket(&next, 0, single, 0, 1, 1, UP_MIP_LIMIT+1, 1, 0));
    assert(!up_medium_ticket(&next, 0, single, 0, 1, 1, 11, 2, 0));
    assert(!up_medium_ticket(&next, 0, single, 0, 1, 1, 11, 1, 1));
    assert(!up_medium_ticket(&next, 0, array, layer, 2, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array, layer, 4, 0, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array, array, 4, 1, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, 17*layer, layer, 4, 17, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array, 0, 4, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array, UINT64_MAX, 4, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array-1, layer, 4, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array+1, layer, 4, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, array, layer, 4, 9, 9, 1, 1));
    assert(up_medium_ticket(&next, 0, array, layer, 4, 9, 9, 1, 0));
    assert(!up_medium_ticket(&next, 0, single, single, 1, 1, 11, 1, 0));
    assert(up_medium_ticket(&next, 1, single, single, 1, 1, 11, 1, 0));
    assert(!up_medium_ticket(&next, 1, array, layer, 4, 9, 9, 1, 0));
    assert(up_medium_ticket(&next, 3, UP_MEDIUM_MAX, 0, 1, 1, 8, 0, 0));
    assert(!up_medium_ticket(&next, 2, single, single, 1, 1, 11, 1, 0));
    assert(!up_medium_ticket(&next, UINT64_MAX, single, single, 1, 1, 11, 1, 0));
    for (size_t page = 4096; page <= 16384; page *= 2) {
        size_t n = up_lead_pages(array, 3, page, page, UP_HINT_LIMIT, UP_MEDIUM_UNITS);
        assert(!(n % page) && n+page-3 <= array && n+2*page-3 > array);
        assert(up_lead_pages(single, 0, 0, page, UP_HINT_LIMIT, UP_MEDIUM_UNITS) == (512u << 10));
    }
    puts("PASS: medium mip chains and short arrays share one bounded read-ahead ticket");
}

static void test_small(void) {
    const uint64_t start = 100, end = start + 720;
    _Atomic uint64_t next = 0;
    assert(up_small_range(32u << 10) && up_small_range(96u << 10));
    assert(up_small_range(236u << 10) && up_small_range(256u << 10));
    assert(!up_small_range((32u << 10)-1) && !up_small_range((256u << 10)+1));
    assert(!up_small_range(UINT64_MAX));
    assert(!up_small_window(start, 1, 1, 70000000, 0));
    assert(!up_small_window(start, 0, 1, 7999999, 1));
    assert(!up_small_window(start, 0, 0, 42000000, 1));
    assert(up_small_window(start, 1, 0, 4000000, 1) == end);
    assert(up_small_window(start, 0, 1, 8000000, 1) == end);
    assert(up_small_window(UINT64_MAX-1, 0, 1, 88000000, 1) == UINT64_MAX);
    assert(!up_small_ticket(&next, start, 0, 0));
    for (uint64_t f = start; f < end; f++) {
        assert(!up_small_ticket(&next, f, end, 1));
        assert(up_small_ticket(&next, f, end, 0));
        assert(!up_small_ticket(&next, f, end, 0));
        assert(!up_small_ticket(&next, f-1, end, 0));
    }
    assert(!up_small_ticket(&next, end, end, 0));
    assert(up_small_ticket(&next, UINT64_MAX-1, UINT64_MAX, 0));
    assert(!up_small_ticket(&next, UINT64_MAX, UINT64_MAX, 0));
    for (size_t page = 4096; page <= 16384; page *= 2) {
        size_t a = 96u << 10, b = 236u << 10;
        assert(up_lead_pages(a, 0, 0, page, a, 2) == a);
        size_t n = up_lead_pages(b, 1, page, page, UP_HINT_LIMIT, 2);
        assert(n > UP_HINT_LIMIT && !(n % page) && n + page - 1 <= b);
        assert(n + 2 * page - 1 > b);
    }
    puts("PASS: fault-gated small texture range, shared ticket and pressure fallback");
}

static void test_feedback(void) {
    up_medium_feedback f = {0};
    assert(!up_medium_used(&f, 0, 0));
    for (unsigned i = 0; i < 32; ++i) {
        assert(!up_medium_queued(&f, i, 100+i));
        assert(!up_medium_used(&f, i, 200+i));
        if (i < 7) {
            assert(up_medium_used(&f, i, 100+i));
            assert(!up_medium_used(&f, i, 100+i));
        }
    }
    assert(!up_medium_used(&f, 39, 107)); // 32 presents old
    for (unsigned i = 32; i < 64; ++i) {
        assert(!up_medium_skip(&f, i, 0, 0));
        assert(up_medium_queued(&f, i, 100+i) == (i >= 39));
        if (i < 40) assert(up_medium_used(&f, i, 100+i));
    }
    assert(!up_medium_skip(&f, 64, 1, 0) && !up_medium_skip(&f, 64, 0, 1));
    assert(up_medium_skip(&f, 64, 0, 0));
    assert(!up_medium_skip(&f, 65, 0, 0));
    assert(!up_medium_skip(&f, 123, 0, 0));
    assert(!up_medium_queued(&f, 63, 999) && !up_medium_queued(&f, 61, 998));
    assert(up_feedback_enter(&f));
    assert(!up_medium_used(&f, 64, 163) && !up_medium_skip(&f, 66, 0, 0));
    assert(!up_medium_queued(&f, 64, 200));
    up_feedback_leave(&f);
    for (unsigned i = 64; i < 96; ++i) up_medium_queued(&f, i, 100+i);
    assert(!up_medium_skip(&f, 96, 0, 0)); // exactly 25% recovers
    assert(!up_medium_queued(&f, 500, 700));
    assert(up_medium_used(&f, 531, 700) && !up_medium_used(&f, 531, 195));
    assert(!up_medium_queued(&f, UINT64_MAX, 800));
    assert(!up_medium_skip(&f, UINT64_MAX, 0, 0));
    puts("PASS: bounded medium texture feedback, first use, throttling and recovery");
}

static void test_fine(void) {
    assert(up_fine_chain(UP_PAGES_FINE, 96u << 10, 1, 9, 1));
    assert(up_fine_chain(UP_PAGES_FINE, 12u << 10, 1, 8, 0));
    assert(!up_fine_chain(UP_PAGES_LEGACY, 96u << 10, 1, 9, 1));
    assert(!up_fine_chain(0, 96u << 10, 1, 9, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, UP_HINT_LIMIT, 1, 9, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, 4095, 1, 9, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, 4096, 1, 7, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, 4096, 1, 17, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, 8192, 4, 9, 1));
    assert(!up_fine_chain(UP_PAGES_FINE, 8192, 1, 9, 2));
    uint64_t off = 0;
    size_t n = 0;
    assert(up_fine_span(100, 40000, 0, 101, 12288, 4096, &off, &n));
    assert(off == 4096 && n == 8192);
    assert(!up_fine_span(100, 40000, 0, 101, 12288, 16384, &off, &n));
    assert(!up_fine_span(100, 40000, 0, 99, 12288, 4096, &off, &n));
    assert(!up_fine_span(100, 12000, 0, 101, 12288, 4096, &off, &n));
    assert(!up_fine_span(100, 40000, 0, 101, 12288, 0, &off, &n));
    assert(!up_fine_span(100, 40000, 0, 101, 12288, 6144, &off, &n));
    assert(!up_fine_span(100, 40000, INT64_MAX, 101, 12288, 4096, &off, &n));
    assert(!up_fine_span(100, 40000, INT64_MAX - 8192, 101, 12288, 4096, &off, &n));
    for (size_t p = 4096; p <= 16384; p *= 2) {
        for (size_t start = 0; start < p; start += 37) {
            for (size_t len = 4096; len < UP_HINT_MIN; len += 113) {
                int ok = up_fine_span(16, 65536, 0, start + 16, len, p, &off, &n);
                size_t skip = (p - start) % p;
                assert(ok == (skip + p <= len));
                if (ok) {
                    assert(off == start + skip && !(off % p) && !(n % p));
                    assert(n && n + skip <= len && n + skip + p > len);
                }
            }
        }
    }
    puts("PASS: fault-window small mip chains, aligned file spans and legacy mode");
}

static void test_pages(void) {
    const size_t size = 544u << 10, min = UP_HINT_MIN, limit = UP_HINT_LIMIT;
    assert(up_page_kind(min, 1, 1, 1, 8, 9, 0, 0) == UP_PAGE_SINGLE);
    assert(!up_page_kind(min - 1, 1, 1, 1, 8, 9, 0, 1));
    assert(!up_page_kind(limit, 1, 1, 1, 8, 9, 0, 1));
    assert(!up_page_kind(min, 1, 1, 1, 9, 9, 0, 1));
    assert(!up_page_kind(min, 1, 1, 1, 8, 9, 1, 1));
    assert(up_page_kind(size, 1, 10, 1, 8, 9, 0, 1) == UP_PAGE_TAIL);
    assert(up_page_kind(UP_PAGE_CAP, 1, 8, 1, 8, 9, 0, 1) == UP_PAGE_TAIL);
    assert(!up_page_kind(4 * limit, 1, 10, 1, 8, 9, 0, 1));
    assert(!up_page_kind(UP_PAGE_CAP + 1, 1, 10, 1, 8, 9, 0, 1));
    assert(!up_page_kind(size, 1, 10, 1, 8, 9, 0, 0));
    assert(!up_page_kind(size, 1, 10, 1, 8, 9, 1, 1));
    assert(!up_page_kind(size, 1, 10, 2, 8, 9, 0, 1));
    assert(!up_page_kind(size, 4, 10, 1, 8, 9, 0, 1));
    assert(!up_page_kind(size, 1, 7, 1, 8, 9, 0, 1));
    _Atomic uint64_t ticket = 0;
    assert(up_small_ticket(&ticket, 8, 9, 0) && !up_small_ticket(&ticket, 8, 9, 0));
    assert(!up_small_ticket(&ticket, 9, 9, 0));
    for (size_t page = 4096; page <= 16384; page *= 2) {
        assert(up_lead_pages(size, 0, 0, page, limit, 8) == size);
        assert(up_lead_pages(size, 1, page, page, limit, 8) == size - page);
    }
    puts("PASS: fault-window single-level and medium tail coverage, page and pressure limits");
}
int main(void) {
    // Two observed patterns: a parked 170 KiB chain without a major
    // fault, and a 530 KiB chain with one. Joins and busy CPU do not arm.
    assert(up_stream_stall(174080, 10, 101530000, 2560, 1, 0));
    assert(up_stream_stall(542720, 10, 103400000, 530, 5, 0));
    assert(!up_stream_stall(174080, 10, 100000000, 25001, 1, 0));
    assert(!up_stream_stall(174080, 10, 100000000, -1, 1, 0));
    assert(!up_stream_stall(174080, 10, 100000000, 530, 1, 1000000));
    assert(!up_stream_stall(174080, 10, 100000000, 530, 0, 0));
    assert(!up_stream_stall(174080, 10, 15999999, 530, 2, 0));
    assert(up_stream_accept(119, 120, 0, 174080, 10));
    assert(!up_stream_accept(120, 120, 0, 174080, 10));
    assert(!up_stream_accept(119, 120, 1, 174080, 10));
    assert(!up_stream_accept(119, 120, 0, 174080, 1));
    assert(!up_stream_accept(119, 120, 0, UP_PAGE_CAP+1, 10));
    puts("PASS: bounded read-ahead for parked readers, pressure and CPU exclusions");
    test_fine();
    test_pages();
    test_feedback();
    test_prime();
    test_medium();
    test_small();
    test_surface();
    test_cold();
    test_reload();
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
