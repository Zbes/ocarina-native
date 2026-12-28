#include <assert.h>
#include <stdio.h>
#include "../fg_clock.h"
#include "../fg_present.h"

int main(void) {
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
