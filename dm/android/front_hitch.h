#ifndef DM_ANDROID_FRONT_HITCH_H
#define DM_ANDROID_FRONT_HITCH_H

#include <stdint.h>
#include "hitch_burst.h"

// UI thread only. Like gap_max_ms, the interval runs between source
// submissions (queued timestamps). It includes the PREVIOUS present and
// source fence, any deferred real output, then the CURRENT submit. The
// remainder includes the producer, input, scheduling and intentional pacing.
struct front_window {
    uint64_t queued, frame;
    dm_hitch_gate gate;
    uint64_t async_wait, acquire, record, qwait, submit, present, copy;
    unsigned async_timeout, retry, extra;
};

static inline void front_queued(struct front_window *w, uint64_t frame, int mid, int extra,
                                uint64_t acquired, uint64_t locking, uint64_t locked,
                                uint64_t queued, uint64_t presented, uint64_t copy) {
    w->record += locking-acquired;
    w->qwait += locked-locking;
    w->submit += queued-locked;
    if (extra) {
        ++w->extra;
        w->present += presented-queued;
        return;
    }
    uint64_t gap = w->queued && queued >= w->queued ? queued-w->queued : 0;
    dm_hitch_skips skipped;
    int slot = dm_hitch_step(&w->gate, queued*1e-9, frame, gap*1e-6, &skipped);
    if (slot == DM_HITCH_TAIL) {
        LOG("[perf] hitch_tail stream=front suppressed=%u suppressed_frame=%llu suppressed_peak_ms=%.2f",
            skipped.count, (unsigned long long)skipped.frame, skipped.peak_ms);
    } else if (slot) {
        uint64_t known = w->async_wait+w->acquire+w->record+w->qwait+w->submit+w->present+w->copy;
        LOG("[perf] front_hitch frame=%llu prev_frame=%llu gap_ms=%.2f kind=%s extra=%u "
            "acquire_ms=%.2f retries=%u record_ms=%.2f qwait_ms=%.2f submit_ms=%.2f "
            "present_ms=%.2f copy_ms=%.2f async_ms=%.2f async_timeouts=%u other_ms=%.2f suppressed=%u "
            "hitch_slot=%d suppressed_frame=%llu suppressed_peak_ms=%.2f",
            (unsigned long long)frame,(unsigned long long)w->frame,gap*1e-6,mid?"mid":"real",w->extra,
            w->acquire*1e-6,w->retry,w->record*1e-6,w->qwait*1e-6,w->submit*1e-6,
            w->present*1e-6,w->copy*1e-6,w->async_wait*1e-6,w->async_timeout,
            (gap>known ? gap-known : 0)*1e-6,skipped.count,slot,
            (unsigned long long)skipped.frame, skipped.peak_ms);
    }
    *w=(struct front_window){.frame=frame,.queued=queued,.gate=w->gate,
        .present=presented-queued,.copy=copy};
}

#endif
