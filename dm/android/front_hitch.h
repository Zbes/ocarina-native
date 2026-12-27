#ifndef DM_ANDROID_FRONT_HITCH_H
#define DM_ANDROID_FRONT_HITCH_H

#include <stdint.h>

// UI thread only. Like gap_max_ms, the interval runs between source
// submissions (queued timestamps). It includes the PREVIOUS present and
// source fence, any deferred real output, then the CURRENT submit. The
// remainder includes the producer, input, scheduling and intentional pacing.
struct front_window {
    uint64_t queued, frame, last_log;
    uint64_t async_wait, acquire, record, qwait, submit, present, copy;
    unsigned async_timeout, retry, extra, suppressed;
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
    uint64_t gap = queued-w->queued;
    if (w->queued && gap>100000000ull) {
        if (w->last_log && queued-w->last_log<1000000000ull) {
            ++w->suppressed;
        } else {
            uint64_t known = w->async_wait+w->acquire+w->record+w->qwait+w->submit+w->present+w->copy;
            LOG("[perf] front_hitch frame=%llu prev_frame=%llu gap_ms=%.2f kind=%s extra=%u "
                "acquire_ms=%.2f retries=%u record_ms=%.2f qwait_ms=%.2f submit_ms=%.2f "
                "present_ms=%.2f copy_ms=%.2f async_ms=%.2f async_timeouts=%u other_ms=%.2f suppressed=%u",
                (unsigned long long)frame,(unsigned long long)w->frame,gap*1e-6,mid?"mid":"real",w->extra,
                w->acquire*1e-6,w->retry,w->record*1e-6,w->qwait*1e-6,w->submit*1e-6,
                w->present*1e-6,w->copy*1e-6,w->async_wait*1e-6,w->async_timeout,
                (gap>known ? gap-known : 0)*1e-6,w->suppressed);
            w->last_log=queued;
            w->suppressed=0;
        }
    }
    *w=(struct front_window){.frame=frame,.queued=queued,.last_log=w->last_log,
        .suppressed=w->suppressed,.present=presented-queued,.copy=copy};
}

#endif
