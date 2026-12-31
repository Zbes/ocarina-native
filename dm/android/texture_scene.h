// Admission and timing for first-use array work. A retry keeps numbers only.
// A mapped address is a lookup key, never dereferenced by the worker.
#pragma once
#include <stdint.h>
#include <stddef.h>

enum { SCENE_RECENT=12, SCENE_RETRY=8, SCENE_TRIES=4 };
enum { SCENE_PAGE_RETRY=12, SCENE_PAGE_PROBES=2 };
// Avoid rechecking a missing backing range in the same present. Sparse
// mappings age out even when newer registrations keep the queue full.
static inline int scene_page_due(uint64_t now, uint64_t queued, uint64_t last,
                                 unsigned tries, int pressure) {
    if (pressure || now<queued || now-queued>SCENE_RECENT || tries>=SCENE_TRIES) return -1;
    return now>last && now>queued;
}
typedef struct {
    uint64_t start, until, quiet_until;
    unsigned active, frames, starts;
} scene_window;

// Heavy registration or a burst of real uploads signals a transition.
// Busy gameplay gets only a short tail, with a cooldown even if uploads
// remain high. Sparse menus alone never increase the budget.
static inline int scene_tick(scene_window *w, uint64_t frame, uint64_t draws, unsigned registrations,
                             uint64_t uploads, uint64_t bytes, int pressure) {
    if (pressure || frame<w->start) {
        w->active=0;
        w->until=0;
        w->quiet_until=0;
        w->start=0;
        return 0;
    }
    if (w->active && frame>=w->start+45) {
        w->active=0;
        w->quiet_until=frame+45;
    }
    if (frame<w->quiet_until) return 0;
    int burst = registrations>=16 || uploads>=24 || bytes>=(8u<<20) ||
                (draws<350 && (registrations>=4 || uploads>=8));
    if (burst) {
        if (!w->active) { w->start=frame; w->starts++; }
        w->active=1;
        w->until=frame+(draws>1400 ? 5u : SCENE_RECENT);
    } else if (frame>=w->until) w->active=0;
    w->frames+=w->active;
    return (int)w->active;
}

// A storage view need not be a render target. For large arrays allow
// file-backed work only, never a speculative read of the guest address.
// Virtual arrays must also be known to use the ordinary (non-sparse)
// upload path from their descriptor, without taking the sparse pool lock.
enum { SCENE_SKIP, SCENE_ORDINARY, SCENE_FILE_ONLY };
static inline int scene_source(int large, int linear, int virt, int image, int compressible) {
    if (linear || (virt && !image && !compressible)) return SCENE_SKIP;
    if (image || virt) return large ? SCENE_FILE_ONLY : SCENE_SKIP;
    return SCENE_ORDINARY;
}

// A one-level surface cannot be sampled from a smaller mip. Instead
// prepare its actual tiled bytes on the file worker. The small class
// uses the same low-priority probe interval as other unproven layouts.
// This is only a scheduling hint. The decoder recomputes the exact
// layout and replay still compares every byte of the source prefix.
static inline unsigned scene_single_rank(size_t bytes, unsigned w, unsigned h,
        unsigned depth, int bw, int bh, int bpb) {
    if (bytes<(32u<<10) || bytes>(128u<<20) || !depth || depth>2048 ||
        bytes%depth || !w || w>8192 || !h || h>8192) return 0;
    int block=bw>=4 && bw<=12 && bh>=4 && bh<=12 && (bpb==8 || bpb==16);
    int plain=bw==1 && bh==1 && (bpb==1 || bpb==2 || bpb==4 || bpb==8 || bpb==16);
    if (!block && !plain) return 0;
    size_t per=(size_t)((w+bw-1)/bw)*((h+bh-1)/bh)*bpb;
    if (per>bytes/depth) return 0;
    if (bytes>=(1536u<<10)) return 6;
    // Tiny or highly padded data should stay in the page-only queue.
    if (w<64 || h<64 || per*depth<(16u<<10)) return 0;
    return bytes>=(512u<<10) ? 3 : bytes>=(256u<<10) ? 2 : 1;
}
// First-use arrays with just a few layers used to miss both the full
// staging slots and the >=8 layer path. Try a single layer, subject to
// the existing first-layer headroom, cooldown and source bounds.
static inline size_t scene_single_prefix(size_t bytes, uint64_t layer, unsigned depth) {
    if (depth<2 || depth>=8 || !layer || layer>(6u<<20) || bytes<=(8u<<20) ||
        bytes>(128u<<20) || layer*depth!=bytes) return 0;
    return (size_t)layer;
}

// A previously demanded array may stream complete layers into an existing
// slot. The caller limits slot_bytes by the live backing extent as well.
// The largest slot can grow on demand, but a single layer must always fit
// the ordinary slot. Source and decoded bytes each use one copy of the cap.
enum { SCENE_WIDE_SLOT=12u<<20 };
// A paced extension is another complete set of the prepared layers.
// Never include a partial mapping, a partial layer, or more than half
// the backing array. The replay path can consume the first group alone.
static inline int scene_wave_fit(size_t bytes, size_t span, size_t mapped, size_t slot,
                                 unsigned depth, unsigned layers) {
    return bytes>=(24u<<20) && depth>=8 && layers && layers<=depth/4 &&
           span>=(1u<<20) && span<=(6u<<20) && span<=slot/2 && span<=mapped/2;
}
// A file lookup is allowed to cover more than the first decode ticket.
// Count only complete layers within the same piece and the same image.
static inline size_t scene_wave_extent(uint64_t remaining, size_t bytes, uint64_t layer) {
    if (!layer || layer>bytes || bytes%layer) return 0;
    uint64_t end=remaining<bytes ? remaining : bytes;
    return (size_t)(end/layer*layer);
}
// The existing window still charges the first group. A bounded second
// read is useful only for recently offered shapes with a real head start.
static inline size_t scene_wave_budget(uint64_t available, int high, int saver) {
    if (!high || saver || available<2048) return 0;
    return available<2816 ? 6u<<20 : 12u<<20;
}
static inline size_t scene_layer_fit(size_t bytes, uint64_t layer, unsigned depth,
                                       size_t slot_bytes, size_t budget_bytes) {
    if (bytes<=(8u<<20) || bytes>(128u<<20) || depth<2 || depth>2048 ||
        !layer || layer>(8u<<20) || layer*depth!=bytes) return 0;
    size_t cap=slot_bytes<budget_bytes ? slot_bytes : budget_bytes;
    if (cap>SCENE_WIDE_SLOT) cap=SCENE_WIDE_SLOT;
    return cap/(size_t)layer*(size_t)layer;
}
static inline size_t scene_stream_span(size_t bytes, uint64_t layer, unsigned depth,
                                       size_t slot, size_t budget) {
    return scene_layer_fit(bytes,layer,depth,slot>(8u<<20) ? 8u<<20 : slot,budget);
}

// A large surface without a mip tail has to supply full layers on first
// use. Two padded layers can exceed the normal 8 MiB slot by a few pages.
// Bound a learned prefix to one quarter of the array and the existing
// wide slot. Reject invalid layouts before doing any multiplication.
static inline int scene_priority_shape(size_t bytes, uint64_t layer, unsigned depth,
                                       unsigned levels) {
    return levels==1 && depth>=8 && bytes>=(24u<<20) &&
           layer>(2u<<20) && layer<=SCENE_WIDE_SLOT/2 &&
           scene_layer_fit(bytes,layer,depth,SCENE_WIDE_SLOT,SCENE_WIDE_SLOT)>=2*layer;
}
// A costly observation scores six, decaying to five on the next run.
// A cheaper observation must also have delivered useful data this run.
// These scores grant scheduling priority only. The caller still limits
// the live file extent, tickets, bytes and slots and rechecks the source.
static inline size_t scene_priority_prefix(size_t bytes, uint64_t layer, unsigned depth,
        unsigned levels, uint64_t avail_mib, int high_end, unsigned saver,
        int balance, unsigned cost, int trusted_source) {
    if (!high_end || saver || avail_mib<2048 || !trusted_source || balance<0 ||
        (cost<5 && (cost<4 || balance==0)) ||
        !scene_priority_shape(bytes,layer,depth,levels)) return 0;
    return (size_t)(2*layer);
}

// A real demand qualifies a layout for a small trial, not a full slot.
// Two validated hits earn the usual 4 MiB lead. Spend more only on costly
// copies with headroom. Keep one large indivisible layer possible there.
// The caller still enforces file, slot, per-window and pressure checks.
static inline size_t scene_stream_lead(size_t bytes, uint64_t layer, unsigned depth,
                                      size_t slot, uint64_t avail_mib, unsigned saver,
                                      int balance, unsigned cost) {
    if (avail_mib && avail_mib<2048) return 0;
    size_t cap=2u<<20;
    int room=!saver && avail_mib>=3584;
    if (!saver && balance>=4 && avail_mib>=2560) {
        cap=4u<<20;
        if (room && cost>=4) cap=bytes>(32u<<20) ? 6u<<20 : 8u<<20;
    }
    if (saver && cap>slot/2) cap=slot/2;
    // The yield table applies timed backoff to misses. Keep a one-layer
    // retry possible once that timer expires, even with negative credit.
    // A previously eligible single-layer prefix must not disappear after
    // the first demand, even when one layer exceeds the smaller lead cap.
    int surface=!saver && avail_mib>=2304 && depth>=8 && depth<=32 &&
                bytes>(16u<<20) && bytes<=(33u<<20);
    if ((room || surface) && layer>cap && layer<=slot) cap=(size_t)layer;
    return scene_stream_span(bytes,layer,depth,slot,cap);
}

// A file-backed array outside the old cold families can try ONE layer.
// Its first encounter gets neither the extra demand lane nor a bigger slot.
static inline size_t scene_first_layer(size_t bytes, uint64_t layer, unsigned depth) {
    if (depth<8 || layer>(6u<<20)) return 0;
    return scene_layer_fit(bytes,layer,depth,(size_t)layer,(size_t)layer);
}
static inline int scene_first_room(uint64_t mib, size_t layer, int high_end, unsigned saver) {
    // Only one speculative layer in an existing slot. Below 2 GiB the
    // worker still stops even on high-memory devices.
    return high_end && !saver && layer && layer<=(6u<<20) && mib>=2048;
}

// Called only after an upload of this exact layout. A 4-6 MiB layer may
// exceed every speculative tier at typical scene-entry headroom. Grant one
// whole layer first. Only a validated transfer can earn the larger slot.
static inline size_t scene_demand_lead(size_t bytes, uint64_t layer, unsigned depth,
                                      size_t slot, uint64_t mib, unsigned saver,
                                      int balance, unsigned cost, int high_end, int packaged) {
    size_t lead=scene_stream_lead(bytes,layer,depth,slot,mib,saver,balance,cost);
    if (!high_end || saver || mib<2048 || layer>(6u<<20)) return lead;
    if (packaged && bytes>(16u<<20) && mib>=2560 && balance>=2 && (cost>=4 || balance>=4))
        return scene_layer_fit(bytes,layer,depth,SCENE_WIDE_SLOT,SCENE_WIDE_SLOT);
    // Preserve the cold 4 MiB prefix on expensive, tightly packed arrays
    // after first use. Otherwise a 90-layer chain shrinks from six to
    // three layers and can no longer reuse its original disk segment.
    // A failed trial reverts to the smaller lead. Never shorten a lead
    // already justified by sustained transfers and more free memory.
    if (depth>=64 && bytes>=(32u<<20) && layer<=(1u<<20) &&
        cost>=6 && balance>=0 && lead<(4u<<20))
        return scene_layer_fit(bytes,layer,depth,slot,4u<<20);
    // Small arrays (e.g. four 3 MiB layers) previously could never fit
    // the default 2 MiB trial. Admit one *whole* layer on actual demand.
    // Do not open the wider packaged slot to these short arrays.
    if (depth<8 || bytes<=(16u<<20))
        return lead ? lead : scene_layer_fit(bytes,layer,depth,slot,(size_t)layer);
    if (!lead && depth>=8 && ((depth<=32 && bytes<=(48u<<20)) ||
        (mib>=2560 && bytes<=(128u<<20))))
        return scene_layer_fit(bytes,layer,depth,slot,(size_t)layer);
    return lead;
}

// Partial read-ahead is valid only for an already eligible layered prefix.
// The normal path still requires every source byte of a single texture.
static inline size_t scene_file_span(uint64_t remaining, size_t want, size_t bytes, uint64_t layer) {
    if (!layer || !want || want>bytes || want%layer || bytes%layer) return 0;
    if (remaining>=want) return want;
    if (want==bytes || remaining<layer) return 0;
    return (size_t)((remaining/layer)*layer);
}

static inline int scene_high_end(int saver, uint64_t physical) {
    return !saver && physical>=(UINT64_C(14)<<30);
}
// Warm small surfaces even below the decode-slot minimum. Abandoned
// reads stay charged until the budget resets after 30 presents.
static inline size_t scene_small_budget(uint64_t available, int high_end, unsigned saver) {
    if (!high_end || saver || available<2048) return 0;
    return (size_t)(available>=3072 ? 4 : available>=2304 ? 2 : 1)<<20;
}
// Only speculative 2D pages. Never take decode slots or the small
// surface allowance. Capacity is per 30 presents, including cancellations.
static inline size_t scene_mid_budget(uint64_t available, int high_end, unsigned saver) {
    if (!high_end || saver || available<2304) return 0;
    return (size_t)(available>=3072 ? 4 : 2)<<20;
}
// Soft page-cache reads are separate from the fixed decoded slots. Keep
// the first part of an array hot even when there is no room to decode a
// whole layer. Charge the entire requested range, even if replay arrives
// before the reader finishes. Never widen a short or fragmented mapping.
static inline size_t scene_read_budget(uint64_t available, int high_end, unsigned saver) {
    if (!high_end || saver || available<2048) return 0;
    return (size_t)(available>=4096 ? 32 : available>=2816 ? 16 : available>=2304 ? 8 : 4)<<20;
}
static inline size_t scene_read_range(size_t bytes, size_t already, uint64_t remaining,
                                      size_t budget, size_t spent) {
    if (bytes<=(8u<<20) || bytes>(128u<<20) || bytes>remaining || already>=bytes ||
        !budget || spent>=budget) return 0;
    size_t n=bytes-already;
    if (n>budget/2) n=budget/2;
    if (n>budget-spent) n=budget-spent;
    return n;
}
static inline int scene_first_touch(int high, uint64_t avail, int pressure, unsigned made,
                                    uint64_t elapsed_ns, long page) {
    return high && !pressure && avail>=5120 && made<2 && elapsed_ns<4000000 &&
           (page==4096 || page==16384 || page==65536);
}
// Each page belongs exclusively to a newly mapped coherent transfer block.
// Touch one byte per page before publishing it. Never touch returned blocks.
static inline size_t scene_touch_pages(uint8_t *p, size_t n, size_t page) {
    if (!p || !page || n>=(size_t)-1-page) return 0;
    size_t count=0;
    for (size_t i=0;i<n;i+=page) { p[i]=0; ++count; }
    return count;
}
