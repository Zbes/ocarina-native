// Included after the NVN op definitions and live draw state (D). The test
// supplies a small stand-in for those and a deterministic replay_clock_ns().
#ifndef DM_REPLAY_OPS_H
#define DM_REPLAY_OPS_H
#include <stdint.h>
#include <string.h>

// Only immutable, inline state. Always compare the LIVE replay state, never
// a command address, cached guest pointer or previous command. A difference
// (including padding) falls back to the normal PSO invalidation and store.
static inline int replay_state_matches(uint32_t op, const void *a) {
    if (!g_d_init) return 0;
    if (op == OP_BIND_STATE) {
        const p_bind_state *b = a;
        switch (b->kind) {
            case 0: {
                blend_st bs;
                memcpy(&bs, b->bytes, sizeof bs);
                return !memcmp(&D.blend[bs.target & 7], b->bytes, sizeof bs);
            }
            case 1: return !memcmp(&D.color, b->bytes, sizeof D.color);
            case 2: return !memcmp(&D.chmask, b->bytes, sizeof D.chmask);
            case 3: return !memcmp(&D.ms, b->bytes, sizeof D.ms);
            case 4: return !memcmp(&D.poly, b->bytes, sizeof D.poly);
            case 5: return !memcmp(&D.ds, b->bytes, sizeof D.ds);
            default: return 0;
        }
    }
    // draw_state_reset and each full binding zero the inactive suffix.
    // Changing count must take the regular path even for identical prefixes.
    if (op == OP_BIND_VATTR) {
        const p_bind_vattr *b = a;
        return (unsigned)b->n <= 16 && b->n == D.nattr &&
               !memcmp(D.attr, b->st, (size_t)b->n * sizeof D.attr[0]);
    }
    if (op == OP_BIND_VSTREAM) {
        const p_bind_vstream *b = a;
        return (unsigned)b->n <= 16 && b->n == D.nstream &&
               !memcmp(D.stream, b->st, (size_t)b->n * sizeof D.stream[0]);
    }
    return 0;
}

enum replay_phase { RP_SETUP, RP_GRAPHICS, RP_TRANSFER, RP_COMPUTE, RP_PHASES };
typedef struct {
    uint64_t ns[RP_PHASES], work[RP_PHASES], packets, transitions, checked, reused;
} replay_totals;
typedef struct {
    replay_totals *stats;
    uint64_t start;
    enum replay_phase phase;
    int reuse;
} replay_walk;

static inline void replay_account(replay_walk *w, uint64_t now) {
    w->stats->ns[w->phase] += now - w->start;
    w->start = now;
}

// A phase is a run of like work, not a timing probe on each draw. Bindings,
// uniform writes, barriers and list control flow stay in the current phase.
// Setup is the initial span before any classified work in a top-level list.
static inline void replay_work(replay_walk *w, enum replay_phase phase) {
    ++w->stats->work[phase];
    if (phase == w->phase) return;
    replay_account(w, replay_clock_ns());
    w->phase = phase;
    ++w->stats->transitions;
}

static inline void replay_accumulate(replay_totals *sum, const replay_totals *s) {
    for (int i = 0; i < RP_PHASES; ++i) {
        sum->ns[i] += s->ns[i];
        sum->work[i] += s->work[i];
    }
    sum->packets += s->packets;
    sum->transitions += s->transitions;
    sum->checked += s->checked;
    sum->reused += s->reused;
}

static inline uint64_t replay_elapsed(const replay_totals *s) {
    return s->ns[RP_SETUP] + s->ns[RP_GRAPHICS] + s->ns[RP_TRANSFER] + s->ns[RP_COMPUTE];
}
#endif
