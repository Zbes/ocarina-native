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

// Exact equality already went through replay_state_matches(). For unequal
// bindings with the same width, only the live prefix can have changed.
// Both reset and the general path zero the suffix. A width change, unknown
// state, or a count needing clamping must go through draw_state_op().
static inline int replay_vertex_update(uint32_t op, const void *a) {
    if (!g_d_init) return 0;
    if (op == OP_BIND_VATTR) {
        const p_bind_vattr *b = a;
        if ((unsigned)b->n > 16 || b->n != D.nattr) return 0;
        memcpy(D.attr, b->st, (size_t)b->n * sizeof D.attr[0]);
    } else if (op == OP_BIND_VSTREAM) {
        const p_bind_vstream *b = a;
        if ((unsigned)b->n > 16 || b->n != D.nstream) return 0;
        memcpy(D.stream, b->st, (size_t)b->n * sizeof D.stream[0]);
    } else return 0;
    if (pso_memo_on()) g_pso_gen++;
    return 1;
}

// Only one-slot records with inline data. They have no PSO invalidation,
// guest reads or pass effects. Do not hoist a pool, pointer or a binding
// out of the command stream. In particular the short texture form has no
// trailing base fields, so use the shared record decoder.
static inline int replay_compact(uint32_t op, const void *a) {
    switch (op) {
        case OP_BIND_VBUF1: {
            const p_bind_vbuf1 *b = a;
            if (b->index < 16) D.vbuf[b->index] = (NVNbufferRange){b->addr,b->size};
            return 1;
        }
        case OP_BIND_UBO_SMALL: {
            const p_bind_ubo_small *b = a;
            if (b->stage < 6 && b->index < 16)
                D.ubo[b->stage][b->index] = (p_bind_buf){b->stage,b->index,b->addr,b->size};
            return 1;
        }
        case OP_BIND_TEX1: {
            p_bind_handles tmp;
            const p_bind_handles *b = bind_rec(op,a,&tmp);
            if ((unsigned)b->stage < 6 && (unsigned)b->first < NTEX)
                D.tex[b->stage][b->first] = b->h[0];
            return 1;
        }
        default: return 0;
    }
}

// A deferred command can carry an older frame number. Use a monotonic
// reporting cursor so a one-frame reversal cannot wrap the unsigned age.
static inline uint64_t replay_cursor(uint64_t previous, uint64_t incoming) {
    return incoming > previous ? incoming : previous;
}

enum replay_phase { RP_SETUP, RP_GRAPHICS, RP_TRANSFER, RP_COMPUTE, RP_TARGET, RP_PHASES };
typedef struct {
    uint64_t ns[RP_PHASES], work[RP_PHASES], packets, transitions, checked, reused;
    uint64_t image_ns, upload_ns, wait_ns, fast_binds, vertex_updates;
    uint64_t compact, groups, mid_ns, target_ns, peak_ns;
} replay_totals;

static inline void replay_submit_time(replay_totals *t, uint64_t ns, int target) {
    if (target) t->target_ns += ns;
    else t->mid_ns += ns;
    if (t->peak_ns < ns) t->peak_ns = ns;
}
typedef struct {
    replay_totals *stats;
    uint64_t start;
    enum replay_phase phase;
    int reuse, fast;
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
    sum->image_ns += s->image_ns;
    sum->upload_ns += s->upload_ns;
    sum->wait_ns += s->wait_ns;
    sum->fast_binds += s->fast_binds;
    sum->vertex_updates += s->vertex_updates;
    sum->compact += s->compact;
    sum->groups += s->groups;
    sum->mid_ns += s->mid_ns;
    sum->target_ns += s->target_ns;
    if (sum->peak_ns < s->peak_ns) sum->peak_ns = s->peak_ns;
}

static inline uint64_t replay_elapsed(const replay_totals *s) {
    return s->ns[RP_SETUP] + s->ns[RP_GRAPHICS] + s->ns[RP_TRANSFER] + s->ns[RP_COMPUTE] + s->ns[RP_TARGET];
}
#endif
