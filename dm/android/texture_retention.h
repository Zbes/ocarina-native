#pragma once
#include <stdint.h>

// Replay owns this bounded evidence table. It contains no image pointers,
// guest addresses or pixels. A collision only forfeits an age extension.
enum { VT_KEEP_SLOTS = 1024, VT_KEEP_MAX = 8, VT_KEEP_EXTRA = 300,
       VT_KEEP_RECENT = 900, VT_KEEP_TRIAL = 90 };
typedef struct {
    uint64_t serial, at;
    int returned;
} vt_keep_record;
typedef struct { uint64_t serial, last, stamp; int trial; } vt_keep_watch;
typedef struct {
    vt_keep_record history[VT_KEEP_SLOTS];
    vt_keep_watch watch[VT_KEEP_MAX];
    uint64_t cap, bytes, drops, returns, near_returns, deferred, revisited;
    uint64_t demand_at, demand_bytes, trial_bytes, trial_deferrals, trial_revisits;
    unsigned n, trials;
    int adaptive;
} vt_keep_state;

static inline vt_keep_record *vt_keep_slot(vt_keep_state *s, uint64_t serial) {
    return &s->history[(serial ^ (serial >> 16)) & (VT_KEEP_SLOTS - 1)];
}
static inline uint64_t vt_keep_cap(uint64_t available_mib, int pressure,
                                   int enabled, int explicit_budget) {
    if (!enabled || pressure || explicit_budget || available_mib < 3072) return 0;
    return (available_mib >= 4096 ? 32u : 16u) << 20;
}
// Ignore tiny images, huge allocations and anything without ordinary
// dirty-page tracking. The caller also requires the normal clean test.
static inline int vt_keep_size(uint64_t bytes) {
    return bytes >= (128u << 10) && bytes <= (8u << 20);
}
static inline void vt_keep_drop(vt_keep_state *s, uint64_t serial, uint64_t now, int aged) {
    if (!serial) return;
    vt_keep_record *r = vt_keep_slot(s, serial);
    if (aged) {
        *r = (vt_keep_record){serial, now, 0};
        ++s->drops;
    } else if (r->serial == serial) r->serial = 0;
}
// Recreating an image soon after an age eviction shows that extra time
// could have helped this particular texture. Count the evidence once.
static inline int vt_keep_return(vt_keep_state *s, uint64_t serial, uint64_t now) {
    vt_keep_record *r = vt_keep_slot(s, serial);
    if (!serial || r->serial != serial || r->returned || now < r->at) return 0;
    ++s->returns;
    if (now - r->at >= VT_KEEP_EXTRA) { r->serial = 0; return 0; }
    r->at = now;
    r->returned = 1;
    ++s->near_returns;
    s->demand_at = now;
    s->demand_bytes = 0;
    return 1;
}
static inline void vt_keep_begin(vt_keep_state *s, uint64_t cap) {
    s->cap = cap;
    s->bytes = s->n = 0;
    s->trial_bytes = s->trials = 0;
    s->adaptive = 0;
}
// One recent, confirmed return opens a bounded window for 16 GB class
// devices. Keep 128 MiB between each entry and exit threshold to avoid
// evicting on small fluctuations. Pressure takes precedence over the band.
static inline void vt_keep_scan(vt_keep_state *s, uint64_t now, uint64_t total_mib,
                                uint64_t available_mib, int pressure, int enabled,
                                int explicit_budget, int allow_adaptive) {
    uint64_t cap = vt_keep_cap(available_mib, pressure, enabled, explicit_budget);
    int adaptive = allow_adaptive && enabled && !pressure && !explicit_budget &&
                   total_mib >= 14336 && s->near_returns && now >= s->demand_at &&
                   now - s->demand_at < VT_KEEP_RECENT;
    if (adaptive) {
        const unsigned entry[] = {2496, 2816, 3840, 5120};
        const unsigned limit[] = {8, 16, 32, 48};
        for (unsigned i = 0; i < sizeof entry / sizeof *entry; ++i) {
            uint64_t band = (uint64_t)limit[i] << 20;
            unsigned exit_gap = s->adaptive && s->cap >= band ? 128u : 0u;
            if (available_mib < entry[i] - exit_gap) break;
            cap = band;
        }
    }
    vt_keep_begin(s, cap);
    s->adaptive = adaptive && cap != 0;
}
// Re-evaluate every sweep. Never update the image's last lookup time:
// a deferral cannot extend itself. Byte and count caps cover all holds.
static inline int vt_keep_defer(vt_keep_state *s, uint64_t serial, uint64_t bytes,
                                uint64_t last, uint64_t stamp, uint64_t now, uint64_t age) {
    if (!serial || s->n >= VT_KEEP_MAX || !vt_keep_size(bytes) || bytes > s->cap - s->bytes ||
        now < last || now - last < age || now - last - age >= VT_KEEP_EXTRA) return 0;
    const vt_keep_record *r = vt_keep_slot(s, serial);
    int trial = r->serial != serial;
    if (trial) {
        // A nearby same-size image may belong to the same returning set.
        // A size match can defer eviction only, never substitute data. Keep
        // at least six slots and three quarters of the bytes for proven hits.
        if (!s->adaptive || s->trials >= 2 || bytes != s->demand_bytes ||
            s->trial_bytes + bytes > s->cap / 4 || now - last - age >= VT_KEEP_TRIAL) return 0;
        ++s->trials;
        s->trial_bytes += bytes;
        ++s->trial_deferrals;
    } else if (!r->returned || last < r->at) return 0;
    s->watch[s->n++] = (vt_keep_watch){serial, last, stamp, trial};
    s->bytes += bytes;
    ++s->deferred;
    return 1;
}
static inline int vt_keep_revisited(const vt_keep_watch *w, uint64_t serial,
                                    uint64_t last, uint64_t stamp) {
    return w->serial == serial && last > w->last && stamp == w->stamp;
}
