// Shared with t_rec_batch.c. The caller supplies a published R_UPDDS and
// releases its ring bytes only after this function returns.
#pragma once
#include <stdint.h>
#include "rec_desc.h"

typedef struct { uint32_t fn, n; VkCommandBuffer cb; } rq_hdr;   // n: the record's bytes, header included, a multiple of 16
typedef struct { uint32_t n, pad; } a_updds;

// rd_size has already rejected copies, pNext and oversized writes. The
// remaining records are ordered writes on the recorder's single device.
// Stop at the published cursor, the physical end, any other command or
// the fixed scratch limit. Never wait for a second update.
static inline uint32_t rq_desc_updates(VkDevice dev, const uint8_t *first, uint32_t published,
                                       uint32_t contiguous, int combine, uint32_t *saved) {
    const rq_hdr *h = (const void *)first;
    const uint32_t op = h->fn;
    const uint32_t limit = published < contiguous ? published : contiguous;
    VkWriteDescriptorSet writes[RD_MAX];
    uint32_t used = 0, count = 0, calls = 0;
    for (;;) {
        const a_updds *args = (const void *)(first + used + sizeof *h);
        if (args->n > RD_MAX - count) break;
        rd_unpack((const uint8_t *)(args + 1), args->n, writes + count);
        count += args->n;
        used += h->n;
        calls++;
        if (!combine || count == RD_MAX || limit - used < sizeof *h) break;
        h = (const void *)(first + used);
        if (h->fn != op || h->n > limit - used || h->n < sizeof *h + sizeof *args) break;
        // Bound aggregated driver work too. A valid first record can be
        // larger than RD_BYTES_MAX by its header and alignment padding.
        if (used + h->n > RD_BYTES_MAX) break;
    }
    vkUpdateDescriptorSets(dev, count, writes, 0, NULL);
    *saved = calls - 1;
    return used;
}
