// A single atomic ticket covers both lists. A returned index below compute
// selects a compute key, otherwise subtract compute for the graphics index.
// Move only the graphics prefix that will stay resident ahead of cached
// compute seeds. The lists, their keep flags and their markers stay intact.
#pragma once
#include <stddef.h>

static inline size_t pw_order(size_t ticket, size_t compute, size_t local, size_t early) {
    if (!early || ticket < local || ticket >= compute + early) return ticket;
    if (ticket - local < early) return compute + (ticket - local);
    return ticket - early;
}
