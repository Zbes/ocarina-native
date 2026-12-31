// cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_rec_group.c -o /tmp/t_rec_group
// The same consumer as vk-record, with a stand-in for the driver call.
#include <assert.h>
#include <stdio.h>
#include "../rec_group.h"

enum { N = 64, STRIDE = 64 };
_Alignas(16) static uint8_t ring[N * STRIDE];
static uint32_t called[N], calls, end;
static rq_group_stats stats;
static const VkCommandBuffer cb = (VkCommandBuffer)(uintptr_t)1;
static uint32_t rq_make(const uint8_t *rec, uint32_t published) {
    const rq_hdr *h = (const void *)rec;
    assert(calls < N && h->n <= published && rec + published == ring + end);
    called[calls++] = (uint32_t)(rec - ring);
    return h->n;
}
static rq_hdr *hdr(uint32_t idx) { return (void *)(ring + idx * STRIDE); }
static a_barrier *args(uint32_t idx) { return (void *)(hdr(idx) + 1); }
static VkMemoryBarrier *dep(uint32_t idx) { return (void *)(args(idx) + 1); }
static void put(uint32_t idx, uint32_t op) {
    *hdr(idx) = (rq_hdr){op, STRIDE, cb};
    if (op != R_BARRIER) return;
    *args(idx) = (a_barrier){VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 1, 0, 0};
    *dep(idx) = (VkMemoryBarrier){VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_MEMORY_WRITE_BIT,
                                 VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT};
}
static void check(uint32_t published, uint32_t contiguous, int fold, int small,
                  uint32_t records, uint32_t dispatched) {
    calls = 0;
    end = published;
    stats = (rq_group_stats){0};
    uint32_t bytes = rq_group(ring, published, contiguous, fold, small, &stats);
    assert(bytes == records * STRIDE && calls == dispatched);
    for (uint32_t i = 0; i < calls; ++i) assert(called[i] == i * STRIDE);
    assert(stats.folded == records - dispatched && stats.extra == dispatched - 1);
    assert(stats.groups == (dispatched > 1));
}
static void stop(void) { check(2 * STRIDE, 2 * STRIDE, 1, 1, 1, 1); }

static void barrier_tests(void) {
    for (uint32_t i = 0; i < N; ++i) put(i, R_BARRIER);
    check(sizeof ring, sizeof ring, 1, 1, RQ_GROUP_MAX, 1);
    assert(stats.barriers == RQ_GROUP_MAX);
    check(2 * STRIDE, 2 * STRIDE, 0, 1, 1, 1);
    check(2 * STRIDE, 2 * STRIDE, 1, 0, 2, 1);
    check(2 * STRIDE - 1, sizeof ring, 1, 1, 1, 1);
    check(sizeof ring, STRIDE, 1, 1, 1, 1);
    for (uint32_t i = 0; i < 2; ++i) {
        hdr(i)->cb = VK_NULL_HANDLE; stop(); put(i, R_BARRIER);
        hdr(i)->cb = (VkCommandBuffer)(uintptr_t)2; stop(); put(i, R_BARRIER);
        args(i)->nm = 0; stop(); put(i, R_BARRIER);
        args(i)->nm = 2; stop(); put(i, R_BARRIER);
        args(i)->nb = 1; stop(); put(i, R_BARRIER);
        args(i)->ni = 1; stop(); put(i, R_BARRIER);
        args(i)->df = VK_DEPENDENCY_BY_REGION_BIT; stop(); put(i, R_BARRIER);
        args(i)->ds = VK_PIPELINE_STAGE_HOST_BIT; stop(); put(i, R_BARRIER);
        args(i)->ss = VK_PIPELINE_STAGE_TRANSFER_BIT; stop(); put(i, R_BARRIER);
        dep(i)->pNext = ring; stop(); put(i, R_BARRIER);
        dep(i)->srcAccessMask = 0; stop(); put(i, R_BARRIER);
        dep(i)->dstAccessMask = VK_ACCESS_MEMORY_READ_BIT; stop(); put(i, R_BARRIER);
        dep(i)->sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER; stop(); put(i, R_BARRIER);
    }
    hdr(1)->n = 48; stop();
    put(1, R_SCISSOR);
    check(3 * STRIDE, 3 * STRIDE, 1, 1, 3, 2);
    assert(stats.barriers == 2);
    check(3 * STRIDE, 3 * STRIDE, 1, 0, 1, 1);
    check(3 * STRIDE - 1, 3 * STRIDE, 1, 1, 1, 1);
    check(3 * STRIDE, 3 * STRIDE - 1, 1, 1, 1, 1);
    hdr(2)->cb = (VkCommandBuffer)(uintptr_t)2;
    check(3 * STRIDE, 3 * STRIDE, 1, 1, 1, 1);
    put(2,R_BARRIER); args(2)->nb = 1;
    check(3 * STRIDE, 3 * STRIDE, 1, 1, 1, 1);
    put(2,R_BARRIER);
    put(1,R_BINDDS);
    check(3 * STRIDE, 3 * STRIDE, 1, 1, 1, 1);
    put(1, R_DRAW);
    check(3 * STRIDE, 3 * STRIDE, 1, 1, 1, 1);
    // Two acquisitions separated by a direct drain must both reach the driver.
    put(1, R_BARRIER);
    calls = 0; end = STRIDE;
    assert(rq_group(ring, STRIDE, STRIDE, 1, 1, &stats) == STRIDE);
    end += STRIDE;
    assert(rq_group(ring + STRIDE, STRIDE, STRIDE, 1, 1, &stats) == STRIDE);
    assert(calls == 2);
}
static void short_tests(void) {
    for (uint32_t i = 0; i < N; ++i) put(i, i % 2 ? R_DRAWIDX : R_BINDDS);
    check(sizeof ring, sizeof ring, 1, 1, RQ_GROUP_MAX, RQ_GROUP_MAX);
    check(sizeof ring, sizeof ring, 1, 0, 1, 1);
    check(sizeof ring, sizeof ring, 0, 1, RQ_GROUP_MAX, RQ_GROUP_MAX);
    check(3 * STRIDE, sizeof ring, 1, 1, 3, 3);
    check(sizeof ring, 2 * STRIDE, 1, 1, 2, 2);
    check(STRIDE + sizeof(rq_hdr) - 1, sizeof ring, 1, 1, 1, 1);
    hdr(1)->cb = (VkCommandBuffer)(uintptr_t)2; stop();
    hdr(1)->cb = VK_NULL_HANDLE; stop();
    put(1, R_PUSH);
    hdr(1)->n = 0; stop();
    hdr(1)->n = 17; stop();
    hdr(1)->n = RQ_SHORT_MAX + 16; check(sizeof ring, sizeof ring, 1, 1, 1, 1);
    const uint32_t boundary[] = {R_BARRIER, R_SUBMIT, R_BEGINCB, R_ENDCB, R_TS, R_BEGINQ, R_ENDQ,
                                 R_SETEV, R_RESETEV, R_WAITEV, R_BINDPW, R_UPDDS, R_WRAP, R_ENDRP, R_BEGINRP};
    for (uint32_t i = 0; i < sizeof boundary / sizeof *boundary; ++i) {
        put(1, boundary[i]); stop();
        put(0, boundary[i]); put(1, R_DRAW); stop();
        put(0, R_BINDDS);
    }
}

// A long mixed stream with changing snapshot limits. Compare the sequence
// of driver calls to the original offsets except for redundant duplicate
// dependencies in the same group.
static void mixed(void) {
    uint32_t seed = 9183;
    uint64_t folded = 0, extra = 0;
    for (uint32_t iter = 0; iter < 4096; ++iter) {
        const uint32_t ops[] = {R_BARRIER, R_BARRIER, R_VIEWPORT, R_DRAW, R_SUBMIT, R_BINDIB, R_BINDDS, R_WRAP};
        for (uint32_t i = 0; i < N; ++i) {
            seed = 1664525u * seed + 1013904223u;
            put(i, ops[seed >> 29]);
        }
        calls = 0;
        stats = (rq_group_stats){0};
        uint32_t pos = 0;
        while (pos < sizeof ring) {
            uint32_t max = 1 + ((seed ^ pos ^ iter) % 12);
            end = pos + max * STRIDE;
            if (end > sizeof ring) end = sizeof ring;
            uint32_t before = calls;
            uint32_t used = rq_group(ring + pos, end - pos, sizeof ring - pos, 1, 1, &stats);
            assert(used && used % STRIDE == 0 && used <= end - pos && used <= STRIDE * RQ_GROUP_MAX);
            uint32_t count = used / STRIDE;
            if (calls - before != count) {
                assert(called[before] == pos && hdr(pos / STRIDE)->fn == R_BARRIER);
                uint32_t seen = before + 1;
                for (uint32_t j = 1; j < count; ++j) {
                    uint32_t fn = hdr(pos / STRIDE + j)->fn;
                    if (fn == R_BARRIER) continue;
                    assert(fn == R_VIEWPORT && seen < calls && called[seen++] == pos + j * STRIDE);
                    assert(j + 1 < count && hdr(pos / STRIDE + j + 1)->fn == R_BARRIER);
                }
                assert(seen == calls);
            } else {
                for (uint32_t j = 0; j < count; ++j) assert(called[before + j] == pos + j * STRIDE);
            }
            pos += used;
        }
        assert(calls + stats.folded == N);
        folded += stats.folded;
        extra += stats.extra;
    }
    assert(folded && extra);
    printf("PASS: 262144 mixed records, %llu duplicates folded, %llu short-command cursor updates saved\n",
           (unsigned long long)folded, (unsigned long long)extra);
}
int main(void) {
    _Static_assert(sizeof(rq_hdr) + sizeof(a_barrier) + sizeof(VkMemoryBarrier) == STRIDE, "64-bit recorder layout");
    barrier_tests();
    short_tests();
    mixed();
    return 0;
}
