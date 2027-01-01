#pragma once
#include <stdint.h>
#include <stdlib.h>

// Large packaged uploads compete for two independent slots on each sweep.
// Charge the actual Vulkan allocation, with room for alignment on a 40 MiB
// source. The two slots together cannot exceed 96 MiB. Images never leave
// the normal serial table, and only a real lookup renews the idle period.
//
// One slot may now hold a single allocation of up to 64 MiB, still inside
// the same 96 MiB total: the 2027-01-01 Y700 logs show a pair of 56 MiB
// source arrays (90 layers) remade at every scene change for 22-128 ms
// each, with no tex_reuse event at all, which means their allocations sat
// over the old 48 MiB limit and never became candidates. Holding one of
// the pair is all the total allows. DM_VK_IMAGE_RETAIN_BIG=0 restores the
// 48 MiB per-image limit; DM_VK_IMAGE_RETAIN=0 still disables retention.
enum { VT_LONG_SLOTS = 2, VT_LONG_LIMIT = 48u << 20, VT_LONG_BIG_LIMIT = 64u << 20,
       VT_LONG_TOTAL = 96u << 20, VT_LONG_IDLE = 3600 };
// MemAvailable lines for a long hold, in MiB: enter at 2304, keep an
// existing hold down to 2176. Between the hard floor (2048, the memory
// pressure low line) and those thresholds a candidate that fails only
// the available-memory test is not evicted at once: its eviction is
// deferred for up to VT_LONG_GRACE_FRAMES presents and re-evaluated
// each sweep, so a brief dip below the line does not remake a costly
// image that the next scene change needs again. The deferral is once
// per hold (a lookup that hits starts a new hold), is never renewed,
// and its bytes compete for the same two slots and 96 MiB total.
// Below the floor, or at critical pressure, eviction is immediate.
// Low pressure held only by its hysteresis band (available back at or
// above the 2304 entry line) does not block a hold: the available
// reading wins over the latched level. DM_VK_IMAGE_RETAIN_GRACE=0
// restores the pre-grace thresholds exactly.
enum { VT_LONG_ENTRY_MIB = 2304, VT_LONG_KEEP_MIB = 2176,
       VT_LONG_FLOOR_MIB = 2048, VT_LONG_GRACE_FRAMES = 300 };
enum { VT_LONG_NONE, VT_LONG_SLOW, VT_LONG_ARRAY, VT_LONG_PREPARED };
// Why a candidate was not held, for the eviction event's drop field.
enum { VT_LONG_DROP_NONE, VT_LONG_DROP_AVAIL_ENTRY, VT_LONG_DROP_AVAIL_EXIT,
       VT_LONG_DROP_HARD_FLOOR, VT_LONG_DROP_CRITICAL, VT_LONG_DROP_PRESSURE,
       VT_LONG_DROP_DISABLED, VT_LONG_DROP_PRIORITY, VT_LONG_DROP_TOTAL_CAP,
       VT_LONG_DROP_IDLE, VT_LONG_DROP_GRACE_EXPIRED };
static inline const char *vt_long_drop_name(unsigned drop) {
    static const char *const names[] = {
        "none", "avail_entry", "avail_exit", "hard_floor", "critical",
        "pressure", "disabled", "priority", "total_cap", "idle",
        "grace_expired",
    };
    return drop < sizeof names / sizeof *names ? names[drop] : "none";
}
static inline int vt_long_grace_on(void) {
    const char *e = getenv("DM_VK_IMAGE_RETAIN_GRACE");
    return !(e && *e == '0');
}
// slot_bytes is the selection's own accounting; bytes stays the caller's
// running total of the images it finally holds, for its log line.
typedef struct {
    unsigned priority[VT_LONG_SLOTS];
    uint64_t slot_bytes[VT_LONG_SLOTS];
    uint64_t bytes;
} vt_long_selection;

static inline uint64_t vt_long_limit(void) {
    const char *e = getenv("DM_VK_IMAGE_RETAIN_BIG");
    return e && *e == '0' ? VT_LONG_LIMIT : VT_LONG_BIG_LIMIT;
}
static inline unsigned vt_long_class(uint64_t bytes, uint64_t ns, int array, int prepared) {
    if (bytes <= (8u << 20) || bytes > vt_long_limit()) return VT_LONG_NONE;
    return prepared ? VT_LONG_PREPARED : array ? VT_LONG_ARRAY :
           ns >= 8000000 ? VT_LONG_SLOW : VT_LONG_NONE;
}
// Admit above the pressure threshold by 256 MiB. In the hysteresis band
// only existing holds survive. Never override the user's eviction policy.
static inline int vt_long_enabled(uint64_t total_mib, uint64_t available_mib, int pressure,
                                  int enabled, int explicit_budget, int held) {
    return enabled && !pressure && !explicit_budget && total_mib >= 14336 &&
           available_mib >= (held ? VT_LONG_KEEP_MIB : VT_LONG_ENTRY_MIB);
}
// Eligibility with the grace deferral: 1 = hold normally, 0 = fails
// only the available-memory entry/keep test above the hard floor, so
// the caller may defer eviction once (vt_long_grace_defer), -1 = evict
// now. *drop says why, for the eviction event. Pressure is the memory
// pressure level (0 none, 1 low, 2 critical).
static inline int vt_long_eligibility(uint64_t total_mib, uint64_t available_mib, int pressure,
                                      int enabled, int explicit_budget, int held, int grace_on,
                                      unsigned *drop) {
    unsigned avail_drop = held ? VT_LONG_DROP_AVAIL_EXIT : VT_LONG_DROP_AVAIL_ENTRY;
    if (!enabled || explicit_budget || total_mib < 14336) {
        *drop = VT_LONG_DROP_DISABLED;
        return -1;
    }
    if (pressure >= 2) {
        *drop = VT_LONG_DROP_CRITICAL;
        return -1;
    }
    if (available_mib < VT_LONG_FLOOR_MIB) {
        *drop = VT_LONG_DROP_HARD_FLOOR;
        return -1;
    }
    if (pressure == 1) {
        // Low held by hysteresis alone: available is back at the entry
        // line, so it wins over the latched level.
        if (grace_on && available_mib >= VT_LONG_ENTRY_MIB) return 1;
        if (grace_on && available_mib < VT_LONG_ENTRY_MIB) {
            *drop = avail_drop;
            return 0;
        }
        *drop = VT_LONG_DROP_PRESSURE;
        return -1;
    }
    if (available_mib >= (held ? VT_LONG_KEEP_MIB : VT_LONG_ENTRY_MIB)) return 1;
    *drop = avail_drop;
    return grace_on ? 0 : -1;
}
// The once-per-hold deferral state the caller keeps per image:
// *until is the present the grace runs out (0: not in grace), *used
// records that this hold already spent its grace. Returns 1 while
// eviction stays deferred. Recovery to a normal hold clears *until
// but not *used; a hit clears both (a new hold). Expiry reports
// VT_LONG_DROP_GRACE_EXPIRED through *drop and never renews.
static inline int vt_long_grace_defer(uint64_t *until, int *used, uint64_t now, unsigned *drop) {
    if (*until) {
        if (now < *until) return 1;
        *until = 0;
        *drop = VT_LONG_DROP_GRACE_EXPIRED;
        return 0;
    }
    if (*used) return 0;   // *drop already names the available test
    *until = now + VT_LONG_GRACE_FRAMES;
    *used = 1;
    return 1;
}
// Return the winning slot or -1. The caller passes any displaced image
// straight back to normal eviction. Favor existing holds within a class,
// then the larger allocation, whose remake is the dearer one. The pair
// never exceeds VT_LONG_TOTAL, so admitting one 64 MiB image leaves at
// most 32 MiB for the other slot instead of the old 48 + 48.
static inline int vt_long_offer_drop(vt_long_selection *s, unsigned kind, int held, uint64_t bytes,
                                     uint64_t last, uint64_t now, uint64_t age, unsigned *drop) {
    if (!kind || bytes <= (8u << 20) || bytes > vt_long_limit() || now < last ||
        now - last < age) {
        *drop = VT_LONG_DROP_DISABLED;
        return -1;
    }
    if (now - last >= VT_LONG_IDLE) {
        *drop = VT_LONG_DROP_IDLE;
        return -1;
    }
    unsigned priority = kind * 2u + !!held;
    unsigned slot = s->priority[1] < s->priority[0] ||
                    (s->priority[1] == s->priority[0] && s->slot_bytes[1] < s->slot_bytes[0])
                        ? 1 : 0;
    if (priority < s->priority[slot] ||
        (priority == s->priority[slot] && bytes <= s->slot_bytes[slot])) {
        *drop = VT_LONG_DROP_PRIORITY;
        return -1;
    }
    if (bytes > VT_LONG_TOTAL - s->slot_bytes[slot ^ 1]) {
        *drop = VT_LONG_DROP_TOTAL_CAP;
        return -1;
    }
    s->priority[slot] = priority;
    s->slot_bytes[slot] = bytes;
    return (int)slot;
}
static inline int vt_long_offer(vt_long_selection *s, unsigned kind, int held, uint64_t bytes,
                                uint64_t last, uint64_t now, uint64_t age) {
    unsigned drop = VT_LONG_DROP_NONE;
    return vt_long_offer_drop(s, kind, held, bytes, last, now, age, &drop);
}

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
