#include <assert.h>
#include <stdio.h>
#include "../fg_clock.h"
#include "../fg_present.h"
#include "../pace_borrow.h"

static void check_clock_credit(void) {
    const uint64_t r=8333333, t=1000000000;
    const fg_clock stable={.n=10,.at=t,.desired=t,.period=4*r,.stable=2};
    // Even with a credit the stalled frame CANNOT generate. The caller
    // clears its history, so the next source can only capture a new seed.
    for (int host=0;host<2;host++) {
        fg_tracker h={.latest=t};
        fg_clock c=stable, old=stable;
        uint64_t now=t+(host ? 8 : 7)*r, target=t+(host ? 4 : 7)*r;
        assert(!fg_timed_interval(&h,&c,11,now,target,r,r,1));
        assert(!fg_interval(&old,11,now,target,r));
        assert(c.stable==1 && !c.period && h.count.clock_credit==1);
        assert(!fg_interval(&old,12,now+4*r,target+4*r,r));
        assert(fg_timed_interval(&h,&c,12,now+4*r,target+4*r,r,0,0)==2*r);
        assert(fg_timed_interval(&h,&c,13,now+8*r,target+8*r,r,0,0)==2*r);
        assert(h.count.clock_credit==1 && h.credit_due==13);
        fg_track_mid(&h,1,now+9*r,now+9*r);
        fg_credit_submit(&h,1,13);
        fg_track_submit(&h,2,FG_REAL,now+11*r);
        fg_track_report(&h,1,now+10*r,r);
        fg_track_report(&h,2,now+12*r,r);
        fg_track_pair(&h,9);
        assert(!h.credit_due && h.count.credit_pair==1);
    }
    for (int i=0;i<10;i++) {
        fg_tracker h={.latest=i==7 ? t-12*r : t,.guarded=i==5,.suspect=i==6};
        fg_clock c=stable;
        if (i==8) c.stable=1;
        uint64_t rate=i==3 ? 16666667 : r;
        assert(!fg_timed_interval(&h,&c,i==1 ? 12 : 11,t+(i==2 ? 9 : 7)*r,
                                  t+(i==9 ? 8 : 7)*r,rate,i==4 ? 0 : rate,i!=0));
        assert(!h.count.clock_credit && !c.stable);
    }
    fg_tracker h={.latest=t};
    fg_clock c=stable;
    assert(!fg_timed_interval(&h,&c,11,t+7*r,t+7*r,r,r,1));
    assert(!fg_timed_interval(&h,&c,12,t+14*r,t+14*r,r,r,1));
    assert(!c.stable && h.count.clock_credit==1 && !h.credit_due);
    puts("PASS: isolated 30/120 hitch seeds one source earlier without crossing the gap");
}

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
    assert(fg_space_real(&h,mid,vs,vs,mid,target,r,0)==vs+r);
    assert(fg_space_real(&h,mid,vs+r,vs+r,mid,target,r,0)==vs+2*r);
    assert(fg_space_real(&h,mid,vs+7*r/8,vs+7*r/8,mid,target,r,0)==vs+7*r/8+r);
    assert(fg_space_real(&h,mid,vs,vs+r+1,mid,target,r,0)==mid);
    assert(fg_space_real(&h,mid,target,target,mid,target,r,0)==mid);
    assert(fg_space_real(&h,mid,vs,vs,mid,target,2*r,0)==mid);
    assert(fg_space_real(&h,mid,vs,vs,mid,target+1,r,0)==mid);
    assert(h.count.spaced==3 && h.count.capped==1 && h.count.late_ready==3);
    assert(fg_space_real(&h,mid,vs+20*r,vs+20*r,mid+20*r,target+20*r,r,0)==mid);
    for (uint32_t n=16;n<40;n++) {
        uint64_t at=t+4*n*r;
        fg_track_submit(&h,2*n,FG_MID,at);
        fg_track_submit(&h,2*n+1,FG_REAL,at+2*r);
        fg_track_report(&h,2*n,at+r/2,r);
        fg_track_report(&h,2*n+1,at+2*r+r/2,r);
    }
    assert(!h.spacing && !h.count.mid_pending);
    assert(fg_space_real(&h,h.latest,h.latest,h.latest,h.latest+r/2,h.latest+5*r/2,r,0)==h.latest);
    fg_relock(&h);
    assert(!h.spacing && !h.latest && h.count.spaced==3);
    puts("PASS: GPU completion and scanout phase spacing, no unbounded delay");
}

static void check_margin(void) {
    const uint64_t r=8333332, vs=1000000000, mid=vs+r/2, target=mid+2*r;
    fg_tracker h={.latest=vs,.spacing=1};
    fg_grid grid={.refresh=r};
    uint64_t done=vs+r;
    // A late midpoint's latch can coincide with the old acquisition cap.
    // Even a small prepare cost then forced the original to the next latch.
    uint64_t old=fg_space_real(&h,mid,done,done,mid,target,r,0);
    assert(old==target-r/2 && !h.wake_at);
    assert(fg_grid_real(&grid,target,old+1)==target+r);
    uint64_t at=fg_space_real(&h,mid,done,done,mid,target,r,1);
    assert(at==old-FG_MARGIN_MIN && h.wake_at==at && h.count.shaved==1);
    assert(fg_grid_real(&grid,target,at+980000)==target);
    fg_margin_sample(&h,at+670000,at+980000,0);
    assert(h.count.margin_n==1 && h.count.wake_ns==670000 && h.count.prep_ns==310000);
    assert(!h.wake_at && fg_margin_ns(&h)==FG_MARGIN_MIN);
    fg_margin_sample(&h,at+670000,at+980000,1);
    assert(h.count.margin_n==1); // No second sample from a retry.
    at=fg_space_real(&h,mid,done,done,mid,target,r,1);
    assert(fg_grid_real(&grid,target,at+1300000)==target+r);
    fg_margin_sample(&h,at+950000,at+1300000,1);
    assert(h.count.shifted==1 && fg_margin_ns(&h)==1500000);
    at=fg_space_real(&h,mid,done,done,mid,target,r,1);
    assert(at==old-1500000);
    fg_margin_sample(&h,at+9000000,at+9800000,1);
    assert(fg_margin_ns(&h)==FG_MARGIN_MAX);
    // Never pull an early latch forward or delay a pair already out of room.
    assert(fg_space_real(&h,mid,vs,vs,mid,target,r,1)==vs+r);
    assert(fg_space_real(&h,mid,done,old-1,mid,target,r,1)==mid && !h.wake_at);
    assert(fg_space_real(&h,mid,done,done,mid,target,2*r,1)==mid);
    assert(fg_space_real(&h,mid,done,done,mid,target,r,0)==old && !h.wake_at);
    for (unsigned i=0;i<6000;i++) {
        uint64_t prev=fg_margin_ns(&h);
        at=fg_space_real(&h,mid,done,done,mid,target,r,1);
        assert(at==old-prev && at>done && at<=done+r);
        uint64_t ready=at+(i%1001)*1000;
        assert(fg_grid_real(&grid,target,ready+240000)==target);
        fg_margin_sample(&h,ready,ready+240000,0);
        assert(fg_margin_ns(&h)>=FG_MARGIN_MIN && fg_margin_ns(&h)<=FG_MARGIN_MAX);
        if (!i) assert(fg_margin_ns(&h)<prev);
    }
    assert(h.count.margin_n==6003 && h.count.shifted==2);
    assert(fg_margin_ns(&h)<1500000);
    fg_space_real(&h,mid,done,done,mid,target,r,1);
    fg_relock(&h);
    assert(!h.wake_at && !h.margin_ns && h.count.margin_n==6003);
    puts("PASS: adaptive original margin, wake and prepare costs, recovery and rollback");
}

static void check_timing(void) {
    const uint64_t r=8333332, goal=1000000000, queued=goal+500000;
    fg_tracker h={0};
    fg_track_submit(&h,UINT32_MAX,FG_REAL,goal+r);
    fg_real_times(&h,UINT32_MAX,goal,queued-400000,queued-300000,queued,queued+200000,r,1);
    h.count=(fg_counts){0}; // Report arrives in the next logging interval.
    fg_track_report(&h,UINT32_MAX,goal+r+r/2,r);
    fg_counts *c=&h.count;
    assert(c->timed==1 && c->moved==1 && c->original_late==1 && !c->final_late);
    assert(c->lock_ns==100000 && c->submit_ns==300000 && c->present_ns==200000);
    assert(c->original_slack_ns==-500000 && c->final_slack_ns==(int64_t)r-500000);
    assert(c->to_display_ns==r+r/2-500000);
    fg_track_report(&h,UINT32_MAX,goal+2*r,r);
    fg_track_submit(&h,0,FG_REAL,goal);
    fg_real_times(&h,0,goal,goal,goal,goal,goal,r,1);
    fg_track_submit(&h,64,FG_REAL,goal);
    fg_real_times(&h,0,goal,goal,goal,goal,goal,r,1);
    fg_track_report(&h,0,goal+r,r);
    fg_track_report(&h,64,goal+r,r);
    assert(c->timed==1 && c->unknown==2 && c->expired==1);
    fg_count_gap(c,r,0);
    fg_count_gap(c,0,r);
    fg_count_gap(c,r+500,r);
    fg_count_gap(c,2*r-500,r);
    fg_count_gap(c,3*r,r);
    fg_count_gap(c,4*r,r);
    fg_count_gap(c,51*r,r);
    assert(c->gaps[0]==1 && c->gaps[1]==1 && c->gaps[2]==1 && c->gaps[3]==2);
    puts("PASS: matched original and final deadlines, signed submission slack and display gaps");
}

static void check_slack(int enabled) {
    const uint64_t r=8333332, t=1000000000;
    fg_tracker h={.spacing=1};
    for (uint32_t n=0;n<78;n++) {
        uint32_t id=n*2;
        uint64_t mid=t+4*n*r, goal=mid+2*r;
        // Every twelve pairs: four tight midpoints keep spacing active.
        // The next eight originals miss with limited submission slack.
        int tight=n%12<4;
        uint64_t queued=goal-(n<60 ? r/2 : r);
        fg_track_submit(&h,id,FG_MID,mid);
        if (n==15) assert(h.reserve_ns==(enabled ? 250000u : 0u));
        if (n==63) {
            assert(h.reserve_ns==(enabled ? 1000000u : 0u));
            uint64_t vs=h.latest, m=vs+r/2, target=m+2*r, done=vs+r;
            uint64_t next=fg_space_real(&h,m,done,done,m,target,r,1);
            assert(next==target-r/2-FG_MARGIN_MIN-h.reserve_ns);
            assert(h.count.trimmed==(unsigned)enabled && next>done);
            assert(fg_space_real(&h,m,vs,vs,m,target,r,1)==vs+r);
            assert(fg_space_real(&h,m,done,done,m,target,r,0)==target-r/2);
        }
        if (n==75) assert(h.reserve_ns==(enabled ? 875000u : 0u));
        if (n==76) assert(!h.reserve_ns && h.count.mid_pending==1);
        fg_track_submit(&h,id+1,FG_REAL,goal);
        fg_real_times(&h,id+1,goal,queued,queued,queued,queued,r,enabled);
        if (n!=72) fg_track_report(&h,id,mid+r/2+(tight ? r : 0),r);
        fg_track_report(&h,id+1,goal+r/2+(tight ? 0 : r),r);
    }
    assert(h.count.tight_late==(enabled ? 40u : 0u));
    assert(h.count.timed==78 && h.count.final_late==50);
    h.reserve_ns=1000000;
    fg_relock(&h);
    assert(!h.reserve_ns && !h.pressure);
    puts("PASS: bounded slack feedback, protection on missing midpoints and rollback");
}

static void check_phase(void) {
    const uint64_t r=8333332, t=1000000000;
    fg_tracker h={.phase_on=1,.spacing=1};
    // Consecutive 3/1 triples across the 32-bit ID boundary.
    uint32_t start=UINT32_MAX-4u;
    fg_track_submit(&h,start,FG_REAL,t-r/2);
    fg_track_report(&h,start,t,r);
    for (unsigned i=0;i<2;i++) {
        uint32_t id=start+1u+i*2u;
        uint64_t a=t+4*i*r;
        fg_track_submit(&h,id,FG_MID,a+3*r/2);
        fg_track_submit(&h,id+1u,FG_REAL,a+7*r/2);
        fg_real_times(&h,id+1u,a+7*r/2,a,a,a,a,r,1);
        fg_track_report(&h,id,a+3*r,r);
        fg_track_report(&h,id+1u,a+4*r,r);
        fg_track_pair(&h,id+8u);
        assert(h.phase_bias==(int)i+1);
    }
    uint64_t vs=t+8*r, mid=vs+5*r/2;
    assert(h.count.phase_31==2 && h.latest==vs);
    assert(fg_phase_mid(&h,0,mid,vs,r)==mid-r);
    assert(fg_phase_mid(&h,0,mid,vs+r+1,r)==mid); // insufficient lead
    assert(fg_phase_mid(&h,0,mid-r,vs+r,r)==mid-r); // no room for the subslot hint
    assert(fg_phase_mid(&h,0,mid-2*r,vs,r)==mid-2*r); // only one slot
    assert(fg_phase_mid(&h,1,mid,vs,r)==mid); // not adjacent
    assert(fg_phase_mid(&h,0,mid,vs,2*r)==mid);
    h.guarded=1;
    assert(fg_phase_mid(&h,0,mid,vs,r)==mid);
    h.guarded=0;
    h.phase_on=0;
    assert(fg_phase_mid(&h,0,mid,vs,r)==mid && h.count.phase_mid==1);
    h.phase_on=1;
    for (unsigned i=0;i<2;i++) {
        uint32_t id=i*2u;
        uint64_t a=vs+4*i*r;
        fg_track_submit(&h,id,FG_MID,a+r/2);
        fg_track_submit(&h,id+1u,FG_REAL,a+5*r/2);
        fg_real_times(&h,id+1u,a+5*r/2,a,a,a,a,r,1);
        fg_track_report(&h,id,a+r,r);
        fg_track_report(&h,id+1u,a+4*r,r);
        fg_track_pair(&h,id+8u);
        assert(h.phase_bias==-(int)i-1);
    }
    vs=h.latest;
    mid=vs+r/2;
    assert(h.count.phase_13==2);
    assert(fg_space_real(&h,vs,vs,vs,mid,mid+2*r,r,1)==vs+r-r/8);
    h.phase_on=0;
    assert(fg_space_real(&h,vs,vs,vs,mid,mid+2*r,r,1)==vs+r);
    h.phase_on=1;
    h.suspect=1;
    assert(fg_space_real(&h,vs,vs,vs,mid,mid+2*r,r,1)==vs+r);
    h.suspect=0;
    assert(fg_space_real(&h,vs,vs+r,vs+r,mid,mid+2*r,r,1)==mid+2*r-r/2-FG_MARGIN_MIN);
    assert(h.count.phase_real==1);
    fg_track_submit(&h,22,FG_MID,mid);
    fg_track_submit(&h,23,FG_REAL,mid+2*r);
    fg_real_times(&h,23,mid+2*r,vs,vs,vs,vs,r,1);
    fg_track_report(&h,23,vs+4*r,r);
    fg_track_pair(&h,30);
    assert(h.count.mid_pending==1 && !h.phase_bias);
    fg_relock(&h);
    assert(!h.phase_on && !h.phase_bias && h.count.phase_31==2);
    puts("PASS: ordered 3/1 and 1/3 triples, phase guard, ID rollover and rollback");
}

static void check_phase_grid(void) {
    const uint64_t r=8333332, t=1000000000;
    fg_tracker h={.phase_on=1};
    fg_grid g={0};
    // Run the window's real order: choose the timestamp, submit both
    // images, learn from the pair eight IDs behind on later submissions.
    // A 2/2 schedule reaches the screen as 3/1 on three consecutive pairs.
    const uint32_t start=UINT32_MAX-14u;
    for (unsigned i=0;i<14;i++) {
        uint32_t id=start+2*i;
        uint64_t at=t+4*i*r, now=at-r;
        uint64_t mid=fg_grid_mid(&g,at,now,r,2*r,30);
        uint64_t hint=fg_phase_mid(&h,id,mid,now,r);
        int moved=i==7 || i==8;
        assert(mid==at && hint==(moved ? at-r/4 : at));
        assert(hint>=now+r/2);
        fg_track_mid(&h,id,hint,mid);
        assert(fg_mid_clock(&h.slot[id%FG_RECORDS])==at);
        fg_slot s=fg_plan(now,mid,2*r);
        uint64_t real=fg_grid_real(&g,s.target,mid+r);
        assert(s.target==at+2*r && real==s.target);
        fg_track_submit(&h,id+1u,FG_REAL,real);
        fg_real_times(&h,id+1u,real,mid,mid,mid,mid,r,1);
        fg_track_report(&h,id,at+r/2+((i>=1 && i<=3) || i==8 ? r : 0),r);
        fg_track_report(&h,id+1u,real+r/2,r);
    }
    assert(h.count.phase_mid==2 && h.count.phase_trim==2);
    assert(h.count.phase_seen==2 && h.count.phase_even==1);
    assert(h.count.tight_pairs==4 && h.count.phase_31==4);
    assert(!h.count.moved && !h.count.phase_low && !h.count.phase_blocked);
    // Already-late previous originals, a suspect pair, stale reports
    // and a short lead must not consume an additional slot.
    uint32_t id=start+28u;
    uint64_t m=t+56*r;
    h.phase_bias=2;
    h.suspect=1;
    assert(fg_phase_mid(&h,id,m,m-r,r)==m);
    h.suspect=0;
    assert(fg_phase_mid(&h,id,m,m-r/2,r)==m && h.count.phase_low==1);
    h.slot[(id-1u)%FG_RECORDS].actual+=r;
    assert(fg_phase_mid(&h,id,m,m-r,r)==m && h.count.phase_blocked==1);
    h.slot[(id-1u)%FG_RECORDS].actual-=r;
    h.latest-=17*r;
    assert(fg_phase_mid(&h,id,m,m-r,r)==m && h.count.phase_mid==2);
    puts("PASS: late 2/2 midpoint hints, preserved deadlines, matched feedback and safe fallback");
}

// Supply a previously detected 3/1 pattern at each eligible opportunity.
// Submit and report normally, including the eight-ID delay and rollover.
static void check_phase_trial(unsigned baseline, unsigned treated, int early, int win) {
    const uint64_t r=8333332, t=1000000000;
    const uint32_t start=UINT32_MAX-21u;
    fg_tracker h={.phase_on=1,.trial_on=1};
    fg_track_submit(&h,start-1u,FG_REAL,t-r/2);
    fg_real_times(&h,start-1u,t-r/2,t-r,t-r,t-r,t-r,r,0);
    fg_track_report(&h,start-1u,t,r);
    unsigned applied=0;
    for (unsigned i=0;i<32;i++) {
        uint32_t id=start+2*i;
        uint64_t at=t+4*i*r, mid=at+3*r/2, real=mid+2*r;
        h.phase_bias=2;
        uint64_t hint=fg_phase_mid(&h,id,mid,at,r);
        int adjusted=hint<mid;
        if (i<16) assert(!adjusted);
        if (i==16) assert(adjusted && h.count.ctrl_n==FG_TRIAL_N);
        if (adjusted) {
            assert(hint==mid-r/4);
            ++applied;
        }
        fg_track_mid(&h,id,hint,mid);
        assert(fg_mid_clock(&h.slot[id%FG_RECORDS])==mid);
        fg_track_submit(&h,id+1,FG_REAL,real);
        fg_real_times(&h,id+1,real,mid,mid,mid,mid,r,1);
        int even=adjusted ? applied<=treated : i<baseline;
        fg_track_report(&h,id,at+(even ? 2 : 3)*r,r);
        fg_track_report(&h,id+1,at+4*r,r);
    }
    assert(h.count.ctrl_n==12 && h.count.ctrl_even==baseline);
    assert(h.count.trial_n==(early ? 6u : 12u) && h.count.trial_even==treated);
    assert(h.count.rollbacks==(unsigned)!win);
    assert(applied==(early ? 10u : 16u)); // four reports still in flight
    assert(h.count.held==32-applied);
    assert(!h.trial.start && !h.trial.controls && !h.trial.attempts);
    if (!win) {
        uint64_t until=h.trial.until;
        // Decisions survive the next stats window. Unchanged controls
        // start afresh after the cooldown, with no immediate correction.
        h.count=(fg_counts){0};
        assert(!fg_trial_hint(&h,until-1) && !h.trial.pending);
        assert(!fg_trial_hint(&h,until) && h.trial.pending);
    } else assert(!h.trial.until);
}

static void check_trial_limits(void) {
    const uint64_t t=1000000000;
    fg_tracker h={.phase_on=1,.trial_on=1,.latest=t};
    assert(!fg_trial_hint(&h,t));
    fg_present_record m={.trial_epoch=h.trial.pending};
    h.guarded=1;
    fg_trial_score(&h,&m,2,2);
    h.guarded=0;
    h.suspect=1;
    fg_trial_score(&h,&m,2,2);
    h.suspect=0;
    assert(!h.trial.controls);
    // An incomplete baseline must be repeated after a long gap.
    assert(!fg_trial_hint(&h,t+4000000001ull));
    h.latest=t+4000000001ull;
    fg_trial_score(&h,&m,2,2);
    assert(!h.trial.controls && !h.count.rollbacks);
    h.trial.controls=FG_TRIAL_N;
    for (unsigned i=0;i<FG_TRIAL_LIMIT;i++) assert(fg_trial_hint(&h,h.latest+i));
    assert(!fg_trial_hint(&h,h.latest+100));
    // Missing reports cannot leave the experiment permanently on.
    assert(!fg_trial_hint(&h,h.latest+4000000001ull));
    assert(h.count.rollbacks==1 && !h.trial.pending);
    fg_relock(&h);
    assert(!h.trial.until && !h.trial.start);
    puts("PASS: matched 120 Hz control and adjusted observations, cooldown, sparse reports and rollback");
}

static void check_local_controls(void) {
    const uint64_t t=1000000000, r=8333332;
    for (unsigned win=0;win<2;win++) {
        fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1};
        for (unsigned i=0;i<24;i++) {
            uint64_t at=t+i*4*r;
            int hint=fg_trial_hint(&h,at);
            assert(hint==(int)((i/4)%2));
            fg_present_record m={.trial_epoch=h.trial.pending,.original=hint ? at : 0};
            h.latest=at+r;
            int even=i%4 < (hint && win ? 3u : 2u);
            fg_trial_score(&h,&m,even ? 2 : 3,even ? 2 : 1);
        }
        assert(h.count.ctrl_n==12 && h.count.ctrl_even==6);
        assert(h.count.trial_n==12 && h.count.trial_even==(win ? 9u : 6u));
        assert(h.count.rollbacks==1-win && !h.trial.start);
        if (!win) assert(h.trial.until==h.latest+8000000000ull);
    }
    // Missed and delayed controls must not lead to speculative bursts.
    fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1};
    for (unsigned i=0;i<12;i++) assert(!fg_trial_hint(&h,t+i*4*r));
    assert(!h.trial.attempts);
    fg_present_record m={.trial_epoch=h.trial.pending};
    h.latest=t+48*r;
    fg_trial_score(&h,&m,3,1);
    assert(fg_trial_hint(&h,h.latest));
    assert(!fg_trial_hint(&h,h.latest+4*r));
    puts("PASS: interleaved 120 Hz controls, gain threshold, late reports and no-gain cooldown");
}

static void check_mid_ready(void) {
    const uint64_t r=8320000, t=1000000000, now=t+r/2, mid=now+r;
    for (unsigned i=0;i<5;i++) {
        fg_tracker h={.phase_on=1,.phase_bias=2,.trial_on=1,.match_on=i!=4,.latest=t};
        h.slot[0]=(fg_present_record){.id=0,.seen=1,.kind=FG_REAL,.target=t-r/2,
                                     .original=t-r/2,.actual=t};
        h.trial=(fg_trial){.epoch=1,.start=t,.controls=FG_TRIAL_N};
        uint64_t start=t-(i==3 ? 12 : 3)*r;
        uint64_t cost=i==0 ? 3*r/4 : i==1 ? 7*r/8 : r;
        h.mid_start=start;
        assert(fg_space_real(&h,start,start+cost,start+cost,start+r,start+3*r,r,1)==start);
        assert(!h.mid_start && h.ready_cost==cost && h.ready_at==start+cost);
        uint64_t hint=fg_phase_mid(&h,1,mid,now,r);
        uint64_t advance=i==2 ? 0 : i==1 ? r/8 : r/4;
        assert(hint==mid-advance && hint>=now+r/2);
        assert(h.count.ready_short==(i==1) && h.count.ready_skip==(i==2));
        assert(h.trial.attempts==(i!=2) && h.trial.pending==(i!=2));
        fg_track_mid(&h,1,hint,mid);
        assert(fg_mid_clock(&h.slot[1])==mid && !h.trial.pending);
        fg_relock(&h);
        assert(!h.ready_cost && !h.ready_at && !h.mid_start);
    }
    puts("PASS: late midpoint fence shortens or suppresses hints without delaying originals");
}

static void check_mid_headroom(void) {
    const uint64_t r=8320000, t=1000000000, mid=t+3*r/2;
    for (unsigned i=0;i<11;i++) {
        fg_tracker h={.phase_on=1,.phase_bias=2,.match_on=1,.trial_on=1,.headroom_on=i!=3,
                      .latest=t,.ready_at=t-r,.ready_cost=r/2,.guarded=i==4,.suspect=i==5};
        h.slot[0]=(fg_present_record){.id=0,.seen=1,.kind=FG_REAL,.target=t-r/2,
                                     .original=t-r/2,.actual=t};
        h.trial=(fg_trial){.epoch=1,.start=t,.controls=i==7 ? 0 : FG_TRIAL_N};
        uint64_t lead=i==0 ? 11*r/16 : 9*r/16+125000;
        if (i==2) { lead=r; h.ready_cost=7*r/8+1; }
        if (i==6) h.ready_at=t-9*r;
        if (i==8) --lead;
        if (i==9) h.trial.until=mid+r;
        if (i==10) h.phase_bias=1;
        uint64_t now=mid-lead, hint=fg_phase_mid(&h,1,mid,now,r);
        uint64_t advance=i==0 ? r/8 : i<=2 ? r/16 : 0;
        assert(hint==mid-advance);
        assert(hint>=now+r/2);
        if (advance) assert(hint-now>=h.ready_cost+125000);
        assert(h.trial.attempts==(i<=2));
        assert(h.trial.pending==(i<=2 || i==7));
        fg_track_mid(&h,1,hint,mid);
        assert(fg_mid_clock(&h.slot[1])==mid && !h.lead_pending);
        fg_track_submit(&h,2,FG_REAL,mid+2*r);
        fg_real_times(&h,2,mid+2*r,t+r,t+r,t+r,t+r,r,0);
        fg_track_report(&h,1,t+(i==2 ? 3 : 2)*r,r);
        fg_track_report(&h,2,t+4*r,r);
        fg_track_pair(&h,9);
        assert(h.count.lead_hint==(i<=2) && h.count.lead_seen==(i<=2));
        assert(h.count.lead_even==(i<2) && h.slot[2].target==mid+2*r);
    }
    puts("PASS: measured midpoint headroom, matched controls, original deadlines and rollback");
}

static void check_sparse_mid(void) {
    const uint64_t r=8320000, t=1000000000, vs=t+28*r, mid=vs+3*r/2;
    for (unsigned i=0;i<14;i++) {
        fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1,.headroom_on=1};
        uint32_t base=UINT32_MAX-9u;
        fg_track_submit(&h,base,FG_REAL,t-r/2);
        fg_track_report(&h,base,t,r);
        for (unsigned j=0;j<3;j++) {
            uint32_t key=base+1u+2*j;
            uint64_t at=t+4*j*r;
            fg_track_submit(&h,key,FG_MID,at+3*r/2);
            fg_track_submit(&h,key+1u,FG_REAL,at+7*r/2);
            fg_real_times(&h,key+1u,at+7*r/2,at,at,at,at,r,1);
            uint64_t first=j==1 ? (i==10 ? 1u : 2u) : 3u;
            if (i!=11 || j!=1) fg_track_report(&h,key,at+first*r,r);
            fg_track_report(&h,key+1u,at+4*r,r);
            fg_track_pair(&h,key+8u);
        }
        assert((h.phase_history==FG_PATTERN_31_22_31)==(i!=10 && i!=11));
        uint32_t id=base+15u+(i==12 ? 2u : 0u);
        h.slot[(id-1u)%FG_RECORDS]=(fg_present_record){.id=id-1u,.kind=FG_REAL,
            .seen=1,.target=vs-r/2,.original=vs-r/2,.actual=vs};
        h.latest=vs;
        h.ready_at=vs-(i==3 ? 9 : 1)*r;
        h.ready_cost=i==4 ? 0 : 3*r/4;
        h.guarded=i==5;
        if (i==6) h.suspect=1;
        if (i==7) h.headroom_on=0;
        h.trial=(fg_trial){.epoch=1,.start=vs,.controls=i==8 ? 0 : 1,.opportunities=1};
        if (i==9) h.trial.until=mid+r;
        uint64_t now=mid-3*r/4-125000-r/16+(i==2);
        uint64_t nominal=mid+(i==13 ? r : 0u);
        uint64_t hint=fg_phase_mid(&h,id,nominal,now,r);
        assert(hint==nominal-(i<2 ? r/16 : 0));
        assert(h.trial.attempts==(i<2));
        assert(h.count.sparse_stale==(i==3 || i==4));
        assert(h.count.sparse_tight==(i==2));
        fg_track_mid(&h,id,hint,nominal);
        assert(fg_mid_clock(&h.slot[id%FG_RECORDS])==nominal);
        fg_track_submit(&h,id+1u,FG_REAL,nominal+2*r);
        fg_real_times(&h,id+1u,nominal+2*r,vs+r,vs+r,vs+r,vs+r,r,0);
        fg_track_report(&h,id,vs+(i==1 ? 3 : 2)*r,r);
        fg_track_report(&h,id+1u,vs+4*r,r);
        fg_track_pair(&h,id+8u);
        assert(h.count.sparse_hint==(i<2) && h.count.sparse_seen==(i<2));
        assert(h.count.sparse_even==(i==0) && h.slot[(id+1u)%FG_RECORDS].target==nominal+2*r);
    }
    fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1,.headroom_on=1};
    assert(!fg_trial_hint(&h,t));
    assert(!fg_trial_hint(&h,t+4*r)); // baseline report still missing
    fg_present_record m={.trial_epoch=h.trial.pending};
    h.latest=t+5*r;
    fg_trial_score(&h,&m,3,1);
    assert(!fg_trial_hint(&h,t+8*r));
    assert(fg_trial_hint(&h,t+12*r));
    assert(!fg_trial_hint(&h,t+16*r) && !fg_trial_hint(&h,t+20*r));
    puts("PASS: intermittent 3/1 headroom, paired baseline, ID continuity and safe fallback");
}

// Drive the same eight-present feedback lag as the window thread. The
// mock GPU only makes its desired latch if work really starts earlier.
// Delivery can also stay late despite that (rollback), or go missing.
static void check_preroll(void) {
    const uint64_t r=8333333, t=1000000000, period=4*r;
    const uint32_t start=UINT32_MAX-8u;
    for (unsigned mode=0;mode<4;mode++) {
        fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1,.headroom_on=1};
        fg_grid g={0};
        uint64_t until=0;
        fg_track_submit(&h,start-1u,FG_REAL,t-2*r);
        fg_real_times(&h,start-1u,t-2*r,t-3*r,t-3*r,t-3*r,t-3*r,r,1);
        fg_track_report(&h,start-1u,t-2*r+r/2,r);
        unsigned length=mode ? 28 : 6000;
        for (unsigned i=0;i<length;i++) {
            uint32_t id=start+i*2u;
            uint64_t at=t+i*period, nominal=at-r;
            uint64_t wake=fg_preroll_wake(nominal,nominal-10000000,period,r,until);
            uint64_t early=nominal-wake;
            assert(early==0 || early==3000000);
            if (i<6) assert(!early);
            if (i>=6 && !mode) assert(early);
            uint64_t now=at-r/2-early;
            assert(h.latest<=now);
            uint64_t mid=fg_grid_mid(&g,at,now,r,2*r,30);
            assert(mid==at);
            fg_track_mid(&h,id,mid,mid);
            h.slot[id%FG_RECORDS].preroll=!!early;
            until=fg_preroll_request(&h,now,r);
            uint64_t real=fg_grid_real(&g,mid+2*r,mid+r);
            assert(real==at+2*r);
            fg_track_submit(&h,id+1u,FG_REAL,real);
            fg_real_times(&h,id+1u,real,mid+r,mid+r,mid+r,mid+r,r,1);
            if (!(early && mode==2))
                fg_track_report(&h,id,early && mode!=1 ?
                    (mode==3 ? mid-r/2 : mid+r/2) : mid+r+r/2,r);
            fg_track_report(&h,id+1u,real+r/2,r);
        }
        assert(h.count.preroll_trials==1);
        if (!mode) {
            assert(h.count.preroll_seen==5990 && h.count.preroll_even==5990);
            assert(!h.count.preroll_backoff && until);
        } else if (mode==2) {
            assert(!h.count.preroll_seen && !until);
        } else {
            assert(h.count.preroll_backoff==1 && !until);
            assert(h.count.preroll_seen && !h.count.preroll_even);
        }
        fg_relock(&h);
        assert(!h.early.start && !h.early.until);
    }

    uint64_t next=t+12000000;
    assert(fg_preroll_wake(next,t,period,r,t+55000000)==next-3000000);
    assert(fg_preroll_wake(next,t,period,r,t)==next);
    assert(fg_preroll_wake(next,t,period,r,t+55000001)==next);
    assert(fg_preroll_wake(next,t,period,2*r,t+10000000)==next);
    assert(fg_preroll_wake(next,t,5*r,r,t+10000000)==next);
    assert(fg_preroll_wake(next,next,period,r,next+10000000)==next);
    assert(fg_preroll_wake(next,next-3500000,period,r,next+10000000)==next-3000000);
    assert(fg_preroll_wake(next,next-3499999,period,r,next+10000000)==next-2999998);
    assert(fg_preroll_wake(next,next-2000001,period,r,next+10000000)==next-2);
    assert(fg_preroll_wake(next,next-2000000,period,r,next+10000000)==next);
    assert(fg_preroll_wake(next,next-1999999,period,r,next+10000000)==next);
    for (uint64_t refresh=6000000;refresh<=14000000;refresh+=250000) {
        uint64_t last=next;
        for (uint64_t left=1500000;left<=4000000;left+=1000) {
            uint64_t wake=fg_preroll_wake(next,next-left,4*refresh,refresh,next+10000000);
            assert(wake<=last && last-wake<=3000 && wake>=next-left+500000);
            last=wake;
        }
    }
    for (unsigned j=0;j<10;j++) {
        fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1,.headroom_on=1,.latest=t};
        h.early.start=t-1;
        if (j==0) h.phase_on=0;
        if (j==1) h.trial_on=0;
        if (j==2) h.match_on=0;
        if (j==3) h.headroom_on=0;
        if (j==4) h.suspect=1;
        if (j==5) h.guarded=1;
        if (j==6) h.latest=t-17*r;
        if (j==7) h.latest=t+1;
        if (j==8) h.early.start=t-900000001;
        assert(!fg_preroll_request(&h,t,j==9 ? 2*r : r));
        assert(!h.early.start);
    }
    puts("PASS: 6000 30/120 source wakes, unchanged real targets, wrap, stale feedback and no-gain rollback");
}


// The generalised pace borrow (pace_borrow.h): no generation input at
// all, so the same simulation is the FG-off solo path; the slot count
// covers even and odd holds. A consistently late original earns a
// lease, borrowed originals that keep the nominal gap renew it, and
// crowding (short gaps) backs off.
static void check_pace_borrow(void) {
    const uint64_t r=8333333, t=1000000000;
    for (unsigned slots=2;slots<=7;slots++) {
        pb_tracker h={0};
        uint64_t period=slots*r;
        // One late original starts the trial since 1.9.11 (the phase
        // stays latched late behind a single slip; scoring judges it).
        for (unsigned i=0;i<2;i++) {
            uint64_t target=t+i*period;
            pb_observe(&h,target,target+r/2+r,r,PB_PLAIN,1);
            assert(h.start!=0);
        }
        assert(h.trials==1);
        uint64_t until=pb_request(&h,h.latest+r,r,1);
        assert(until==h.latest+r+55000000);
        // Borrowed originals land on time. The first gap is a refresh
        // short (its predecessor was late); the rest are nominal, so
        // the trial renews at twelve with eleven good.
        for (unsigned i=2;i<14;i++) {
            uint64_t target=t+i*period, now=h.latest+r, next=now+16000000;
            until=pb_request(&h,now,r,1);
            assert(until);
            int why=-1;
            uint64_t wake=pb_wake(next,now,period,r,until,3000000,&why);
            assert(why==CW_BORROWED && wake==next-3000000);
            pb_observe(&h,target,target+r/2,r,PB_BORROWED,1);
        }
        assert(h.seen_total==12 && h.good_total==11 && !h.backoffs && h.start);
        // Guarded/tight lends nothing, but the trial survives it
        // since 1.9.12, so the lease returns when the guard clears.
        assert(!pb_request(&h,h.latest+r,r,0) && h.start);
        assert(pb_request(&h,h.latest+r,r,1));
    }
    // One late starts a trial at once; lates the preroll borrowed
    // do not, and the two-late pattern (lease_span 4) still waits
    // for the second.
    {
        pb_tracker h={0};
        pb_observe(&h,t,t+r/2+r,r,PB_PLAIN,1);
        assert(h.start && h.trials==1);
        pb_tracker w={0}; w.lease_span=4;
        pb_observe(&w,t,t+r/2+r,r,PB_PLAIN,1);
        pb_observe(&w,t+4*r,t+4*r+r/2,r,PB_PLAIN,1);
        assert(!w.start);
        pb_observe(&w,t+8*r,t+8*r+r/2+r,r,PB_PLAIN,1);
        assert(w.start && w.trials==1);
        pb_tracker g={0};
        pb_observe(&g,t,t+r/2+r,r,PB_OTHER,1);
        pb_observe(&g,t+4*r,t+4*r+r/2+r,r,PB_OTHER,1);
        assert(!g.start && !g.trials);
    }
    // Two lates spanning four originals earn a lease under the
    // lease_span 4 way back; the span of three does not take them.
    {
        pb_tracker h={0}; h.lease_span=4;
        pb_observe(&h,t,t+r/2+r,r,PB_PLAIN,1);          // late
        pb_observe(&h,t+4*r,t+4*r+r/2,r,PB_PLAIN,1);    // on time
        pb_observe(&h,t+8*r,t+8*r+r/2,r,PB_PLAIN,1);    // on time
        assert(!h.start);
        pb_observe(&h,t+12*r,t+12*r+r/2+r,r,PB_PLAIN,1);   // late: two in four
        assert(h.start && h.trials==1);
        pb_tracker g={0}; g.lease_span=3;
        pb_observe(&g,t,t+r/2+r,r,PB_PLAIN,1);
        pb_observe(&g,t+4*r,t+4*r+r/2,r,PB_PLAIN,1);
        pb_observe(&g,t+8*r,t+8*r+r/2,r,PB_PLAIN,1);
        pb_observe(&g,t+12*r,t+12*r+r/2+r,r,PB_PLAIN,1);
        assert(!g.start && !g.trials);
        pb_tracker one={0}; one.lease_span=4;
        pb_observe(&one,t,t+r/2+r,r,PB_PLAIN,1);
        pb_observe(&one,t+4*r,t+4*r+r/2,r,PB_PLAIN,1);
        pb_observe(&one,t+8*r,t+8*r+r/2,r,PB_PLAIN,1);
        pb_observe(&one,t+12*r,t+12*r+r/2,r,PB_PLAIN,1);
        assert(!one.start);   // under the way back, a single late is a hitch
    }
    // Evenness worsening under borrow: crowding gaps back off, the
    // lease dies, and no new trial starts until the backoff passes
    // and the late pattern repeats.
    {
        pb_tracker h={0};
        for (unsigned i=0;i<2;i++)
            pb_observe(&h,t+i*4*r,t+i*4*r+r/2+r,r,PB_PLAIN,1);
        assert(h.start);
        uint64_t actual=h.latest;
        for (unsigned i=2;i<6 && h.start;i++) {
            actual+=3*r;   // a refresh short of the nominal gap, every time
            pb_observe(&h,t+i*4*r,actual,r,PB_BORROWED,1);
        }
        assert(!h.start && h.backoffs==1 && h.backoff_until>actual);
        assert(!pb_request(&h,actual+r,r,1));
        uint64_t base=h.backoff_until;
        // Lates inside the backoff count towards the pattern but
        // cannot start a trial until it has passed.
        pb_observe(&h,base-8*r,base-8*r+r/2+r,r,PB_PLAIN,1);
        assert(!h.start);
        pb_observe(&h,base-4*r,base-4*r+r/2+r,r,PB_PLAIN,1);
        assert(!h.start);   // two lates, still cooling down
        pb_observe(&h,base,base+r/2+r,r,PB_PLAIN,1);
        assert(h.start && h.trials==2);
    }
    // A trial whose borrowed frames never arrive (the sleep stayed
    // short in the heavy stretch) renews since 1.9.12 instead of
    // backing off: no evidence is not bad evidence, and the lease is
    // there when the sleep returns. The legacy switch restores the
    // expiry backoff and the guarded stop.
    {
        pb_tracker h={0};
        for (unsigned i=0;i<2;i++)
            pb_observe(&h,t+i*4*r,t+i*4*r+r/2+r,r,PB_PLAIN,1);
        h.latest=h.start+900000001ull;
        assert(pb_request(&h,h.latest,r,1) && !h.backoffs && h.start==h.latest && h.renewals==1);
        // Guarded originals do not kill it either.
        pb_observe(&h,h.latest+4*r,h.latest+4*r+r/2+r,r,PB_PLAIN,0);
        assert(h.start && pb_request(&h,h.latest+r,r,1));
        pb_tracker g={0}; g.legacy_backoff=1;
        for (unsigned i=0;i<2;i++)
            pb_observe(&g,t+i*4*r,t+i*4*r+r/2+r,r,PB_PLAIN,1);
        g.latest=g.start+900000001ull;
        assert(!pb_request(&g,g.latest,r,1) && g.backoffs==1 && !g.start);
        pb_tracker k={0}; k.legacy_backoff=1;
        pb_observe(&k,t,t+r/2+r,r,PB_PLAIN,1);
        assert(k.start && !pb_request(&k,k.latest+r,r,0) && !k.start);
    }
    // The wake itself: sleep floor, cap, period range, stale lease,
    // and the grid point never moves (only the wake inside it).
    {
        int why=-1;
        uint64_t next=t+30000000, until=t+55000000;
        assert(pb_wake(next,next-2000000,4*r,r,until,3000000,&why)==next && why==CW_WHY_SLEEP);
        assert(pb_wake(next,next-1999999,4*r,r,until,3000000,&why)==next && why==CW_WHY_SLEEP);
        assert(pb_wake(next,t,4*r,r,until,1000000,&why)==next-1000000 && why==CW_BORROWED);
        assert(pb_wake(next,t,4*r,r,until,0,&why)==next && why==CW_WHY_OFF);
        assert(pb_wake(next,t,r,r,until,3000000,&why)==next && why==CW_WHY_PERIOD);
        assert(pb_wake(next,t,8*r,r,until,3000000,&why)==next && why==CW_WHY_PERIOD);
        assert(pb_wake(next,next-16000000,3*r,r,until,3000000,&why)==next-3000000 && why==CW_BORROWED);
        assert(pb_wake(next,t,4*r,r,t,3000000,&why)==next && why==CW_WHY_STALE);
        for (uint64_t sleep=1500000;sleep<=20000000;sleep+=1000) {
            uint64_t wake=pb_wake(next,next-sleep,4*r,r,until,3000000,&why);
            assert(wake<=next && next-wake<=3000000);
            assert(wake==next || wake-(next-sleep)>=500000);
            assert(sleep<=2000000 ? wake==next : wake<next);
        }
    }
    // The chain window's bins and reasons (chain_window.h).
    {
        cw_acc a={0};
        for (unsigned i=0;i<CW_FRAMES;i++) {
            cw_add_sleep(&a,i<150?10000000:17000000,i%3?CW_WHY_NO_LEASE:CW_BORROWED);
            cw_add_queue(&a,i%4);
            cw_add_wake_publish(&a,20000000);
            cw_add_margin(&a,i<30?-1000000:5000000);
        }
        assert(cw_full(&a) && a.sleep_ge2==CW_FRAMES && a.queue_max==3);
        assert(a.why[CW_BORROWED]==100 && a.why[CW_WHY_NO_LEASE]==200);
        double p50=cw_quantile(a.sleep_h,a.sleep_n,0.5,0);
        double p95=cw_quantile(a.sleep_h,a.sleep_n,0.95,0);
        assert(p50>9.5 && p50<10.5 && p95>16.5 && p95<17.5);
        double m50=cw_quantile(a.margin_h,a.margin_n,0.5,40.0);
        assert(m50>4.5 && m50<5.5 && a.margin_late==30);
        a.mapped_parks0=7; a.mapped_seen=1;
        cw_reset(&a);
        assert(!a.n && a.mapped_parks0==7 && a.mapped_seen);
    }
    puts("PASS: pace borrow lease (one late since 1.9.11, two-late spans on request), renewal, evenness backoff, sleep floor, odd holds, chain window");
}

static void check_alternating_wakes(void) {
    const uint64_t r=8333333, t=1000000000;
    for (int mode=0;mode<9;mode++) {
        fg_tracker h={.phase_on=1,.trial_on=1,.match_on=1,.headroom_on=1};
        // Two late intermediates separated by exactly one clean pair.
        for (unsigned i=0;i<3;i++) {
            uint64_t at=t+i*4*r;
            fg_present_record m={.id=UINT32_MAX-2u+2*i,.target=at,
                                 .actual=at+r/2+(i==1 ? 0 : r)};
            fg_present_record p={.target=at+2*r,.original=at+2*r,
                                 .actual=at+2*r+r/2,.refresh=r};
            h.latest=p.actual;
            if (i==1) {
                if (mode==2) m.id+=2;
                if (mode==3) m.preroll=1;
                if (mode==4) p.target++;
                if (mode==5) m.from_credit=1;
                if (mode==6) m.original=at;
                if (mode==7) h.guarded=1;
                if (mode==8) m.actual+=r;
            } else h.guarded=0;
            fg_preroll_score(&h,&m,&p,i==1 ? 2 : 3,i==1 ? 2 : 1);
            if (i<2) assert(!h.early.start);
        }
        if (mode>=2) { assert(!h.early.start && !h.count.alternating_trials); continue; }
        assert(h.early.start && h.count.alternating_trials==1);
        for (unsigned i=0;i<12;i++) {
            h.latest+=4*r;
            fg_present_record m={.preroll=1,.target=h.latest-2*r};
            fg_present_record p={.refresh=r};
            int good=i<(mode ? 7u : 8u);
            fg_preroll_score(&h,&m,&p,good ? 2 : 3,good ? 2 : 1);
        }
        assert(h.count.alternating_seen==12 && h.count.alternating_even==(mode ? 7u : 8u));
        assert((h.early.start!=0)==!mode);
        if (mode) assert(h.count.preroll_backoff==1 && h.early.until>h.latest);
    }
    puts("PASS: alternating late latches, short sleeps, feedback isolation and rollback");
}

// Different panels can expose an identical source period with a different
// number of scanouts. Only a true four-slot pair trains the 3/1 controller.
static void check_refresh_modes(void) {
    const uint64_t t=1000000000;
    static const struct { unsigned hz,cap,slots; } modes[] = {
        {60,30,2}, {60,40,2}, {72,24,3}, {90,30,3}, {90,23,4},
        {96,24,4}, {100,25,4}, {120,30,4}, {120,40,3}, {120,24,5}, {120,20,6},
        {144,36,4}, {144,30,5}, {144,24,6}, {165,41,4}, {165,33,5},
        {165,28,6}, {165,21,8}
    };
    for (unsigned j=0;j<sizeof modes/sizeof modes[0];j++) {
        unsigned cap=modes[j].cap, k=modes[j].slots;
        uint64_t r=(1000000000ull+modes[j].hz/2)/modes[j].hz, period=k*r;
        assert(fg_source_slots(cap,r)==k);
        fg_tracker h={0};
        fg_clock c={0};
        fg_grid g={0};
        for (unsigned i=0;i<300;i++) {
            uint64_t now=t+i*period, at=now+r+(i%2 ? 4000 : 0);
            uint64_t half=fg_source_interval(&h,&c,i+1,now,at,r,g.refresh,1,cap);
            if (i<2) { assert(!half); continue; }
            // A 4 us jitter should disappear on even holds only. Odd holds
            // retain the existing generic timer instead of claiming 2/2.
            if (k&1u) assert(half==(i%2 ? period+4000 : period-4000)/2);
            else assert(half==period/2);
            uint64_t mid=fg_grid_mid(&g,at,now,r,half,cap);
            assert(mid==at && g.refresh==(k==4 ? r : 0));
            fg_slot slot=fg_plan(now,mid,half);
            assert(slot.target==mid+half && slot.acquire==now);
            assert(fg_grid_real(&g,slot.target,mid+r/2)==slot.target);
            if (k==4) {
                uint64_t wake=fg_preroll_wake(at,now,period,r,now+55000000);
                assert(wake<at && at-wake<=3000000 && at-wake<=3*r/8);
                assert(fg_preroll_wake(at,now,period,r,now)==at);
            }
        }
        assert(h.count.relocks==0 && !h.count.clock_credit);
    }
    assert(!fg_source_slots(0,8333333) && !fg_source_slots(30,0));
    assert(!fg_source_slots(30,UINT64_MAX) && !fg_source_slots(240,4000000));
    assert(fg_source_slots(30,8282000)==4); // 120.74 Hz
    assert(fg_source_slots(22,11111111)==5);
    // A valid mode switch and an in-place cap change each require fresh
    // contiguous frames. A fitted-clock nudge must not reset the stream.
    const uint64_t r1=8333333,r2=6944444;
    fg_tracker h={0};
    fg_clock c={0};
    uint64_t at=t;
    for (unsigned i=1;i<=12;i++) {
        uint64_t r=i<=3 ? r1 : i<=6 ? r2 : r2+500;
        int cap=i<=3 ? 30 : i<=9 ? 36 : 24;
        uint64_t period=(i<=9 ? 4 : 6)*r;
        at+=period;
        if (i==4 || i==10) {
            h.early.start=t;
            h.phase_bias=2;
            h.credit_due=i;
            fg_track_submit(&h,20,FG_MID,t);
        }
        uint64_t half=fg_source_interval(&h,&c,i,at,at,r,r1,0,cap);
        assert(half==((i==3 || (i>=6 && i<=9) || i==12) ? period/2 : 0));
        if (i==4 || i==10) {
            assert(!h.phase_bias && !h.early.start && !h.credit_due && !h.slot[20].used);
            fg_track_report(&h,20,t,r1);
        }
    }
    assert(h.count.relocks==2 && h.count.unknown==2);
    // Do not quantize trajectories in unlocked mode or at unknown rates.
    for (unsigned j=0;j<2;j++) {
        uint64_t r=j ? r1 : 0;
        h=(fg_tracker){0}; c=(fg_clock){0};
        for (unsigned i=0;i<4;i++) {
            at+=33111111;
            uint64_t half=fg_source_interval(&h,&c,1+i,at,at,r,0,0,j ? 0 : 30);
            assert(half==(i>=2 ? 33111111/2 : 0));
        }
    }
    puts("PASS: 60/72/90/96/100/120/144/165 Hz frame generation, odd holds and live mode changes");
}

static void check_refresh_train(void) {
    const uint64_t t=1000000000;
    uint64_t periods[]={11111111,8333333,6944444,6060606};
    for (unsigned j=0;j<sizeof periods/sizeof periods[0];j++) {
        uint64_t r=periods[j];
        fg_tracker h={.phase_on=1};
        fg_track_submit(&h,0,FG_REAL,t-r/2);
        fg_track_report(&h,0,t,r);
        for (unsigned i=0;i<12;i++) {
            unsigned id=1+i*2;
            uint64_t start=t+i*4*r, mid=start+2*r-r/2, real=mid+2*r;
            fg_track_submit(&h,id,FG_MID,mid);
            fg_track_submit(&h,id+1,FG_REAL,real);
            fg_real_times(&h,id+1,real,mid,mid,mid,mid,r,1);
            fg_track_report(&h,id,start+(i<4 ? 3 : 2)*r,r);
            fg_track_report(&h,id+1,start+4*r,r);
        }
        assert(h.count.phase_31==4 && h.count.phase_22==4 && h.count.tight_pairs==4);
        // No phase correction for an interleaved non-four-slot pair even
        // if the ready times happen to mimic a 3/1 display sequence.
        uint64_t a=t+48*r;
        fg_track_submit(&h,25,FG_MID,a+r);
        fg_track_submit(&h,26,FG_REAL,a+5*r/2);
        fg_real_times(&h,26,a+5*r/2,a,a,a,a,r,1);
        fg_track_report(&h,25,a+3*r,r);
        fg_track_report(&h,26,a+4*r,r);
        fg_track_pair(&h,33);
        assert(h.count.phase_31==4 && !h.phase_bias);
    }
    puts("PASS: four-slot learning across 90/120/144/165 Hz with uneven-ratio rejection");
}

static void check_late_sources(void) {
    const uint64_t r=8333333, mid=1000000000, real=mid+2*r;
    fg_tracker t={.latest=mid-r,.source_refresh=r,.source_cap=30};
    fg_grid g={.refresh=r,.last_real=mid-2*r};
    // Recover only after the earliest possible midpoint would have
    // crossed the original's nominal slot. A solo clears the old grid.
    uint64_t edge=real-r/2;
    assert(!fg_late_seed(&t,&g,mid-r,mid,r,2*r));
    assert(!fg_late_seed(&t,&g,edge,mid,r,2*r));
    assert(fg_late_seed(&t,&g,edge+1,mid,r,2*r));
    assert(!fg_late_seed(&t,&g,mid+4*r+1,mid,r,2*r));
    assert(!fg_late_seed(&t,&g,edge+1,0,r,2*r));
    assert(!fg_late_seed(&t,&g,edge+1,mid,r,3*r));
    g=(fg_grid){0};
    assert(!fg_late_seed(&t,&g,edge+1,mid,r,2*r));
    assert(t.count.late_seed==1);
    assert(fg_grid_mid(&g,mid+4*r,mid+3*r,r,2*r,30)==mid+4*r);

    // An already accepted midpoint still gets its original. No added
    // host half-step, no accelerated overdue decision, no timing debt.
    uint64_t queued=real+r/4;
    fg_slot slot=fg_plan(queued,mid,2*r), old=slot;
    assert(slot.acquire==queued+2*r);
    assert(fg_late_acquire(&t,&slot,queued,mid,r,2*r)==real);
    assert(slot.acquire==queued && slot.target==old.target);
    assert(!fg_overdue(slot,queued+2*r-1,2*r,1));
    assert(!fg_overdue(slot,queued+4*r-1,2*r,0));
    assert(fg_grid_real(&g,real,queued)==real+r);
    assert(fg_grid_mid(&g,mid+4*r,mid+3*r,r,2*r,30)==mid+4*r);
    slot=fg_plan(real-1,mid,2*r);
    assert(!fg_late_acquire(&t,&slot,real-1,mid,r,2*r));
    assert(!fg_late_acquire(&t,&old,queued,0,r,2*r));
    assert(t.count.submit_late==1);

    // Wake jitter near the latch can retain the existing real slot
    // only if a completed midpoint still has its own display opportunity.
    uint64_t wake=real-r/4;
    assert(fg_grid_real(&g,real,wake)==real+r);
    assert(fg_keep_real(&t,&g,real,wake,mid)==real && g.last_real==real);
    assert(fg_keep_real(&t,&g,real,wake+1,mid)==real+r);
    assert(fg_keep_real(&t,&g,real,wake,mid+1)==real+r);
    assert(fg_keep_real(&t,&g,real,wake,0)==real+r);
    assert(fg_keep_real(&t,&g,real,edge,mid)==real);
    assert(t.count.slot_kept==1);

    // Stale, untrusted or replaced clocks must use the old policy.
    for (int i=0;i<8;i++) {
        fg_tracker u=t;
        if (i==0) u.guarded=1;
        if (i==1) u.suspect=1;
        if (i==2) u.latest=0;
        if (i==3) u.latest=queued+1;
        if (i==4) u.latest=mid-16*r;
        if (i==5) u.source_cap=0;
        if (i==6) u.source_cap=40;
        if (i==7) u.source_refresh=11111111;
        g=(fg_grid){.refresh=r,.last_real=mid-2*r};
        slot=old;
        assert(!fg_late_seed(&u,&g,edge+1,mid,r,2*r));
        assert(!fg_late_acquire(&u,&slot,queued,mid,r,2*r) && slot.acquire==old.acquire);
        assert(fg_keep_real(&u,&g,real,wake,mid)==real+r);
    }
}


// DM_VK_FG_ODD_GRID: a three-slot pair (40 fps at 120 Hz) snapped to
// the grid, its original two refreshes after the midpoint; a late
// pair only with DM_VK_FG_REBASE. Evenness reads the same split as
// uneven against the promised 12.5 ms, and 30 fps generation as even.
static void check_odd_grid(void) {
    const uint64_t r=8333333, t=1000000000, half=12500000;
    fg_grid g={0};
    assert(fg_odd_eligible(40,r,half) && !fg_odd_eligible(30,r,2*r));
    assert(!fg_odd_eligible(40,r,2*r) && !fg_odd_eligible(40,16666667,half));
    // Midpoint target on a vsync (t+r/2 is the grid phase): snapped
    // forward to the next grid phase, original two refreshes later.
    uint64_t at=t+r, mid=fg_odd_grid_mid(&g,at,t,r,half,40,0);
    assert(g.odd && g.refresh==r && mid==at-r/2);
    assert(fg_grid_real(&g,mid+2*r,mid)==mid+2*r && g.last_real==mid+2*r);
    // The next pair keeps the same phase, one source period on.
    g=(fg_grid){0};
    assert(fg_odd_grid_mid(&g,t+4*r,t+3*r,r,half,40,0)==t+4*r-r/2 && g.odd);
    // A late pair (target in the past) is left alone without rebase,
    // and rebased to the next grid phase with it; a stall never is.
    g=(fg_grid){0};
    assert(fg_odd_grid_mid(&g,t,t+6000000,r,half,40,0)==t && !g.odd && !g.refresh);
    g=(fg_grid){0};
    uint64_t rebased=fg_odd_grid_mid(&g,t,t+6000000,r,half,40,1);
    assert(g.odd && rebased>t+6000000 && (rebased-(t-r/2))%r==0);
    g=(fg_grid){0};
    assert(fg_odd_grid_mid(&g,t,t+5*r,r,half,40,1)==t && !g.odd);
    // The four-slot grid still refuses three-slot pairs, and vice versa.
    g=(fg_grid){0};
    assert(fg_grid_mid(&g,t+r,t,r,half,40)==t+r && !g.refresh);
    fg_counts c={0};
    fg_count_even(&c,r,r,40,1); fg_count_even(&c,2*r,r,40,1);
    assert(c.even_n==2 && !c.even);
    fg_count_even(&c,2*r,r,30,1); fg_count_even(&c,4*r,r,30,0);
    assert(c.even_n==4 && c.even==2);
    fg_count_even(&c,2*r,r,0,1); fg_count_even(&c,0,r,30,1);
    assert(c.even_n==4);
    // Five slots (30 fps at 144 Hz, 24 at 120): same snap, original
    // three refreshes after the midpoint, gaps of two then three.
    const uint64_t r5=6944444;
    g=(fg_grid){0};
    assert(fg_odd_eligible(30,r5,5*r5/2));
    uint64_t mid5=fg_odd_grid_mid(&g,t+2*r5,t,r5,5*r5/2,30,0);
    assert(g.odd==5 && fg_odd_real_slots(&g)==3 && mid5==t+2*r5-r5/2);
    assert(fg_grid_real(&g,mid5+3*r5,mid5)==mid5+3*r5);
    // An even pair after an odd one: the four-slot grid clears the odd
    // count, so its original sits two refreshes on, not three.
    assert(fg_grid_mid(&g,t+4*r,t+3*r,r,2*r,30)==t+4*r && !g.odd && fg_odd_real_slots(&g)==2);
    // Quality fallback gate: a full window, under 35% even.
    assert(!fg_quality_hold(0,239) && fg_quality_hold(0,240));
    assert(fg_quality_hold(83,240) && !fg_quality_hold(84,240));
    assert(!fg_quality_hold(240,240));
    // ... and even holds only: at an odd hold (40 at 120 Hz, 24 at 120) the gaps are uneven by
    // construction, so the gate must not judge them, however low the even share sits
    assert(fg_quality_eligible(30,r) && fg_quality_eligible(60,r));
    assert(!fg_quality_eligible(40,r) && !fg_quality_eligible(24,r));
    assert(!fg_quality_eligible(30,r5));   // five slots at 144 Hz
    assert(!fg_quality_eligible(0,r) && !fg_quality_eligible(30,0));
    // EVEN permille past the 32-bit wrap, and the capped window.
    assert(fg_even_permille(5000000u,10000000u)==500);
    assert(fg_even_permille(0,0)==-1 && fg_even_permille(3,4)==750);
    unsigned ok=6000, n=8000; fg_even_window(&ok,&n);
    assert(ok==3000 && n==4000);
    ok=100; n=200; fg_even_window(&ok,&n);
    assert(ok==100 && n==200);
    puts("PASS: odd-slot grid snap, late-pair rebase gate and even-gap counting");
}

int main(void) {
    check_odd_grid();
    check_late_sources();
    check_refresh_modes();
    check_refresh_train();
    check_preroll();
    check_pace_borrow();
    check_alternating_wakes();
    check_sparse_mid();
    check_mid_headroom();
    check_clock_credit();
    check_local_controls();
    check_mid_ready();
    check_phase_trial(5,0,1,0);
    check_phase_trial(8,8,0,0);
    check_phase_trial(4,9,0,1);
    check_trial_limits();
    check_phase_grid();
    check_phase();
    check_timing();
    check_slack(0);
    check_slack(1);
    check_margin();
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
