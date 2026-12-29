#include <assert.h>
#include <stdio.h>
#include "../fg_clock.h"
#include "../fg_present.h"

static void check_delivery(void) {
    const uint64_t r=8333333, t=1000000000;
    fg_tracker h={0};
    // Two missing mids within 12 resolved pairs turn on a bounded
    // acquisition guard. Original target stays fixed, even after wrap.
    uint32_t start=UINT32_MAX-13u;
    for (uint32_t n=0;n<40;n++) {
        uint32_t id=start+2*n;
        uint64_t target=t+4*n*r;
        fg_track_submit(&h,id,FG_MID,target);
        fg_track_submit(&h,id+1u,FG_REAL,target+2*r);
        if (n>1) fg_track_report(&h,id,target+r/2,r);
        fg_track_report(&h,id+1u,target+2*r+r/2,r);
        if (n==14) assert(!h.guarded);
        if (n==15) {
            assert(h.guarded && h.spacing && h.count.mid_pending==2);
            assert(fg_guard_acquire(&h,target,target+3*r,r)==target+r);
            assert(fg_guard_acquire(&h,target,target+r/2,r)==target+r/2);
            assert(fg_guard_acquire(&h,target,target-1,r)==target);
            assert(fg_guard_acquire(&h,target,target+r,16666667)==target);
            assert(h.count.deferred==2);
            fg_track_report(&h,start,t+r/2,r);
            assert(h.count.mid_returned==1);
        }
        if (n==38) assert(h.guarded);
    }
    assert(!h.guarded && !h.spacing && h.count.missed[FG_MID]==1 && !h.count.missed[FG_REAL]);
    assert(fg_guard_acquire(&h,t,t+r,r)==t);
    assert(!fg_feedback_stale(&h,h.latest+250000000));
    assert(fg_feedback_stale(&h,h.latest+250000001));
    fg_relock(&h);
    assert(!h.latest && !h.guarded && h.count.relocks==1 && !fg_feedback_stale(&h,t));
    assert(fg_before_epoch(&h,t-1,t) && fg_before_epoch(&h,t,t));
    assert(!fg_before_epoch(&h,t+1,t) && h.count.stale==2);
    // With no timing information on either image, stale pressure must
    // decay. No false classification as a missing midpoint.
    h.guarded=1;
    for (uint32_t i=0;i<100;i++) fg_track_submit(&h,i,i%2 ? FG_REAL : FG_MID,t+i*r);
    assert(!h.guarded && h.count.mid_pending==2 && h.count.missed[FG_REAL]==18);
    puts("PASS: bounded 120 Hz pair pacing, feedback recovery, clock relock and stale reports");
}

static void check_spacing(void) {
    const uint64_t r=8333332, t=1000000000;
    fg_tracker h={0};
    // Late by a full refresh and visible for just one, followed by
    // regular two-refresh pairs. No missing IDs in this scenario.
    for (uint32_t n=0;n<16;n++) {
        uint64_t target=t+4*n*r;
        fg_track_submit(&h,2*n,FG_MID,target);
        fg_track_submit(&h,2*n+1,FG_REAL,target+2*r);
        fg_track_report(&h,2*n,target+r/2+(n<4 ? r : 0),r);
        fg_track_report(&h,2*n+1,target+2*r+r/2,r);
        if (n<15) assert(!h.spacing);
    }
    assert(h.spacing && !h.guarded && h.count.tight_pairs==4);
    const uint64_t vs=h.latest, mid=vs+r/2, target=mid+2*r;
    // Early finish, late finish, pressure capped at one refresh, delayed
    // wake, original already due, non-120 panel and no fresh feedback.
    assert(fg_space_real(&h,mid,vs,vs,mid,target,r)==vs+r);
    assert(fg_space_real(&h,mid,vs+r,vs+r,mid,target,r)==vs+2*r);
    assert(fg_space_real(&h,mid,vs+7*r/8,vs+7*r/8,mid,target,r)==vs+7*r/8+r);
    assert(fg_space_real(&h,mid,vs,vs+r+1,mid,target,r)==mid);
    assert(fg_space_real(&h,mid,target,target,mid,target,r)==mid);
    assert(fg_space_real(&h,mid,vs,vs,mid,target,2*r)==mid);
    assert(fg_space_real(&h,mid,vs,vs,mid,target+1,r)==mid);
    assert(h.count.spaced==3 && h.count.capped==1 && h.count.late_ready==3);
    assert(fg_space_real(&h,mid,vs+20*r,vs+20*r,mid+20*r,target+20*r,r)==mid);
    for (uint32_t n=16;n<40;n++) {
        uint64_t at=t+4*n*r;
        fg_track_submit(&h,2*n,FG_MID,at);
        fg_track_submit(&h,2*n+1,FG_REAL,at+2*r);
        fg_track_report(&h,2*n,at+r/2,r);
        fg_track_report(&h,2*n+1,at+2*r+r/2,r);
    }
    assert(!h.spacing && !h.count.mid_pending);
    assert(fg_space_real(&h,h.latest,h.latest,h.latest,h.latest+r/2,h.latest+5*r/2,r)==h.latest);
    fg_relock(&h);
    assert(!h.spacing && !h.latest && h.count.spaced==3);
    puts("PASS: GPU completion and scanout phase spacing, no unbounded delay");
}

int main(void) {
    check_spacing();
    check_delivery();
    const uint64_t r=8333333, t=1000000000;
    fg_grid grid={0};
    // On-time output, one missed latch and a late GPU completion.
    assert(fg_grid_mid(&grid,t,t-r,r,2*r,30)==t);
    assert(fg_grid_real(&grid,t+2*r,t+r)==t+2*r);
    uint64_t now=t+4*r+12000000;
    uint64_t mid=fg_grid_mid(&grid,t+4*r,now,r,5*r/2,30);
    assert(mid==t+6*r);
    fg_slot slot=fg_plan(now,mid,2*r);
    assert(slot.acquire==now && slot.target==mid+2*r);
    assert(fg_grid_real(&grid,slot.target,mid+2*r)==mid+3*r);
    assert(fg_grid_mid(&grid,t+8*r,t+7*r,r,3*r/2,30)==mid+4*r);
    // No carry across a movie, an absent clock, or a different panel.
    assert(fg_grid_mid(&grid,t,t+1,r,2*r,60)==t && !grid.refresh);
    assert(fg_grid_mid(&grid,t,t+1,16666667,16666667,30)==t && !grid.refresh);
    assert(fg_grid_mid(&grid,t,t+1,11111111,16666667,30)==t && !grid.refresh);
    assert(fg_grid_mid(&grid,t,t+1,0,2*r,30)==t && !grid.refresh);
    assert(fg_grid_mid(&grid,t,t+6*r,r,2*r,30)==t && !grid.refresh);
    assert(!fg_grid_mid(&grid,0,t,r,2*r,30) && !grid.refresh);
    assert(fg_grid_real(&grid,t,t+2*r)==t);
    assert(fg_plan(t,0,2*r).acquire==t+2*r);

    // Feed consecutive early/late sources. All pairs stay on the same
    // refresh grid, with no clock debt and no accumulated latency.
    uint64_t prev=0;
    for (unsigned k=0;k<6000;k++) {
        uint64_t req=t+4*k*r;
        now=req-r+(k%5)*r/2;
        mid=fg_grid_mid(&grid,req,now,r,(3+k%3)*r/2,30);
        assert(grid.refresh==r && mid>prev && (mid-t)%r==0);
        assert(mid>=now+r/2 && mid<=now+4*r);
        slot=fg_plan(now,mid,2*r);
        assert(slot.acquire==now && slot.target==mid+2*r);
        prev=fg_grid_real(&grid,slot.target,now+(k%3)*r);
        assert(prev>=mid+2*r && (prev-mid)%r==0);
    }
    int prompt=1;
    assert(fg_poll_ms(&prompt,1,t,t)==0);
    assert(fg_poll_ms(&prompt,1,t,t)==1);
    prompt=1;
    assert(fg_poll_ms(&prompt,1,t+2*r,t)==4);
    assert(fg_poll_ms(&prompt,1,t+1234567,t)==2);
    assert(fg_poll_ms(&prompt,0,t,t)==4);
    prompt=1;
    assert(fg_poll_ms(&prompt,0,t,t)==0 && !prompt);

    fg_tracker tr={0};
    fg_track_submit(&tr,UINT32_MAX,FG_MID,t);
    fg_track_submit(&tr,0,FG_REAL,t+2*r);
    assert(tr.count.sent[FG_MID]==1 && tr.count.sent[FG_REAL]==1);
    tr.count=(fg_counts){0};
    fg_track_report(&tr,UINT32_MAX,t+2*r,r);
    fg_track_report(&tr,0,t+2*r,r);
    assert(tr.count.seen[FG_MID]==1 && tr.count.late[FG_MID]==1);
    assert(tr.count.seen[FG_REAL]==1 && tr.count.late[FG_REAL]==0 && tr.count.same==1);
    fg_track_submit(&tr,1,FG_SOLO,0);
    fg_track_submit(&tr,65,FG_REAL,0);
    fg_track_report(&tr,1,t+3*r,r);
    fg_track_report(&tr,65,0,r);
    fg_track_report(&tr,65,t+3*r,r);
    assert(tr.count.expired==1 && tr.count.unknown==2 && tr.count.zero==1);
    fg_track_submit(&tr,66,FG_SOLO,0);
    fg_track_report(&tr,66,t+r,r);
    assert(tr.count.older==1 && tr.latest==t+2*r && !tr.count.late[FG_SOLO]);
    puts("PASS: 6000 timed FG pairs, late GPU, poll backoff, delayed and missing presentation IDs");
    return 0;
}
