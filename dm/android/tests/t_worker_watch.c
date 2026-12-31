#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>
#include "../../host/game_clock.h"

// Run the same window and registration code with deterministic per-thread
// clocks and simulated kernel masks. No changes to the host's real CPUs.
static uint64_t elapsed, cpu[3], masks[3];
static int reject, restrict_mask, fast, thermal, alternate, lost, relay;
static double gpu = 26.0;
static uint64_t first_cpu = 405000000, runner_wait = 150000000;
static uint64_t first_late = 60000000, runner_late = 44000000;
static unsigned probes;
static unsigned logs;
static char latest[1024];
static uint64_t fake_ns(clockid_t id) {
    if (id == CLOCK_MONOTONIC) return elapsed;
    assert(id == 100 || id == 101 || id == 102);
    return cpu[id - 100];
}
#define LOG(...) do { char line[1024]; int n = snprintf(line,sizeof line,__VA_ARGS__); \
    assert(n>0 && n<(int)sizeof line && strstr(line, "[perf] game_workers ")); \
    assert(strstr(line,"decision_span=30 ") && strstr(line,"active_steps=")); \
    assert(strstr(line,"skip_work=") && strstr(line,"eligible_steps=")); \
    memcpy(latest,line,n+1); ++logs; } while (0)
#define gc_time_ns fake_ns
#include "../../host/worker_watch.inc"
#undef gc_time_ns

int dm_worker_cores_on(void) { return fast; }
int dm_thermal_now(void) { ++probes; return thermal; }
float dm_thermal_headroom(void) { return 0.50f; }
uint64_t dm_worker_extra_cpus(void) { return 0xc0; }
uint64_t dm_worker_affinity(int32_t tid) {
    assert(tid == 7 || tid == 8);
    return masks[tid-7];
}
int dm_worker_set_cpus(int32_t tid,uint64_t mask) {
    assert(tid == 7 || tid == 8);
    if (reject) return 0;
    masks[tid-7] = restrict_mask ? mask & 63 : mask;
    return 1;
}
static uint64_t frame;
static gc_stats s;
static void check_signal(void) {
    const uint64_t address = 4096;
    gw_probing = 1;
    cpu[0] = 100000;
    gw_probe_wait(address,100);
    gw_probe_signal(address,100,5000100,41); // learn signaller
    assert(!gw_self.evidence);
    gw_probe_wait(address,6000000);
    cpu[0] += 20000; // busy elsewhere, blocked during this wait
    gw_probe_signal(address,6000000,11000000,41);
    assert(gw_self.evidence == gw_evidence(1,0,0));
    gw_probe_wait(address,12000000);
    cpu[0] += 2000000;
    gw_probe_signal(address,12000000,17000000,41);
    assert(gw_self.evidence == gw_evidence(2,1,2000)+gw_burst_bit());
    gw_probe_wait(address,18000000);
    gw_probe_signal(address,18000000,19000000,41); // below 2 ms
    gw_probe_signal(address,18000000,23000000,42); // foreign signal
    gw_probe_signal(address,24000000,29000000,41); // no matching start
    assert(gw_self.evidence == gw_evidence(2,1,2000)+gw_burst_bit());
    // Two addresses share the same bucket. The second borrows a known
    // clock; the first keeps its own history across the collision.
    const uint64_t next = address + 64;
    assert(gw_address_for(next) == gw_address_for(address));
    gw_probe_wait(next,30000000);
    cpu[0] += 1000000;
    gw_probe_signal(next,30000000,40000000,41);
    assert(gw_self.evidence == gw_evidence(3,2,3000)+gw_burst_bit());
    gw_latest = (gw_probe){0};
    gw_probe_wait(address,41000000);
    cpu[0] += 1000000;
    gw_probe_signal(address,41000000,51000000,41);
    assert(gw_self.evidence == gw_evidence(4,3,4000)+gw_burst_bit());
    gw_probing = 0;
    gw_probe_wait(address,30000000);
    gw_probe_signal(address,30000000,35000000,41);
    assert(gw_self.evidence == gw_evidence(4,3,4000)+gw_burst_bit());
    gw_probing = 1;
    // A worker spent nearly the complete stall waiting for another guest.
    // Even 2 ms of actual CPU time cannot justify promoting this sender.
    gw_probe_wait(address,60000000);
    pw_remember(&gw_blocks,PW_ADDRESS,61000000,603000000,146);
    cpu[0] += 2000000;
    pw_chain c=gw_probe_signal(address,60000000,608000000,41);
    assert(c.span==548000000 && c.cpu_plus_one==2000001);
    assert(c.kind==PW_ADDRESS && c.dependency==146 && c.blocked==542000000);
    assert(gw_self.evidence == gw_evidence(5,3,4000)+gw_burst_bit());
    gw_probe_wait(address,610000000);
    pw_remember(&gw_blocks,PW_SLEEP,610000000,613000000,0);
    cpu[0] += 2000000;
    c=gw_probe_signal(address,610000000,615000000,41);
    assert(c.kind==PW_SLEEP && !c.dependency && c.blocked==3000000);
    assert(gw_self.evidence == gw_evidence(6,3,4000)+gw_burst_bit());
    gw_probing=0;
    gw_self.evidence=0;
}
static void check_tail(void) {
    // A cold address, CPU trials disabled, no clock predicted for the
    // signaller. Sampling must not block the event loop or change masks.
    const uint64_t addr=4096, start=UINT64_C(2000000000);
    const uint64_t first=cpu[0];
    assert(first && !gw_probing && !gw_self.evidence);
    gc_open(&g_guest_clock,101);
    gc_enter(&g_guest_clock,PW_ADDRESS,start);
    elapsed=start+39999999;
    dm_guest_producer_tick();
    assert(!gw_self.tail_tag);
    elapsed=start+42000000;
    assert(!pthread_mutex_lock(&gw_lock));
    dm_guest_producer_tick();
    assert(!pthread_mutex_unlock(&gw_lock));
    assert(!gw_self.tail_tag);
    dm_guest_producer_tick();
    assert(gw_self.tail_tag==start && gw_self.tail_wall==elapsed);
    elapsed=start+285599000;
    cpu[0]+=230000000;
    dm_guest_producer_tick();
    assert(gw_self.tail_cpu==first); // one sample, not a rolling baseline
    assert(!gw_probe_signal(addr,start,elapsed,42).span);
    assert(!gw_probe_signal(addr,start+1,elapsed,41).tail_ns);
    pw_chain c=gw_probe_signal(addr,start,elapsed,41);
    assert(c.span==285599000 && !c.cpu_plus_one && !c.blocked);
    assert(c.tail_ns==243599000 && c.tail_cpu_plus_one==230000001);
    assert(!gw_self.evidence && !gw_active && masks[0]==0x3e && masks[1]==0x3f);
    gc_signal_from(&g_guest_clock,elapsed,41);
    assert(!gw_main_address());
    gc_leave(&g_guest_clock,elapsed+1);

    uint64_t next=elapsed+5000000;
    gc_enter(&g_guest_clock,PW_ADDRESS,next);
    elapsed=next+41000000;
    dm_guest_producer_tick();
    c=gw_probe_signal(addr,next,next+145000000,41);
    assert(c.tail_ns==104000000 && c.tail_cpu_plus_one==1); // measured idle
    cpu[0]+=120000000;
    assert(!gw_probe_signal(addr,next,next+145000000,41).tail_ns); // invalid skew
    cpu[0]-=120000000;
    dm_guest_workers_pause(1);
    dm_guest_workers_pause(0);
    assert(!gw_probe_signal(addr,next,next+145000000,41).tail_ns);
    gc_leave(&g_guest_clock,next+145000000);

    // Full interval evidence, when available, always wins.
    next+=200000000;
    gc_enter(&g_guest_clock,PW_ADDRESS,next);
    gw_probing=1;
    gw_probe_wait(addr,next);
    elapsed=next+41000000;
    dm_guest_producer_tick();
    assert(gw_self.tail_tag==next);
    cpu[0]+=10000000;
    c=gw_probe_signal(addr,next,next+90000000,41);
    assert(c.cpu_plus_one==10000001 && !c.tail_ns && !c.tail_cpu_plus_one);
    gc_leave(&g_guest_clock,next+90000000);
    gc_close(&g_guest_clock);
    gw_self.evidence=0;
    gw_probing=0;
    cpu[0]=first;
    elapsed=0;
}
// Match an address wait handed from the presenter to the main guest and
// then to a previously unknown, CPU-bound worker. The main guest is idle.
static void check_secondary(void) {
    const uint64_t addr=8192;
    gw_primary_set(81,9,102);
    gc_open(&g_guest_clock,102);
    cpu[0]=cpu[1]=cpu[2]=100000;
    for (int i=0;i<12;++i) {
        uint64_t start=UINT64_C(100000000000)+i*UINT64_C(3000000000);
        elapsed=gw_step_wall=start;
        fast=i!=3;
        gw_probing=1;
        gw_help_permit=i!=2;
        pw_point p={.wall=start-1000000,.cpu=cpu[2]};
        gw_watch_producer(p,p.wall-1000000);
        assert(gw_pending==p.wall);
        gc_enter(&g_guest_clock,PW_ADDRESS,start);
        elapsed=start+42000000;
        dm_guest_producer_tick();
        assert(!gw_trial_on && gw_self.tail_tag==start && !gw_active);
        elapsed+=25000000;
        cpu[0]+=i==0 ? 18000000 : 24000000;
        if (i==1) cpu[1]+=13000000; // no unambiguous secondary
        if (i==4) gw_next_help=elapsed+20000000;
        if (i==5) gw_choice.cooldown=1;
        if (i==6) gw_step_wall-=UINT64_C(2500000000);
        dm_guest_producer_tick();
        if (i<7) {
            assert(!gw_active && !gw_trial_on);
        } else {
            assert(gw_active==&gw_self && gw_trial_on && masks[0]==0xfe);
            assert(!gw_help_on && masks[1]==0x3f);
            elapsed+=25000000;
            if (i!=8) cpu[0]+=24000000;
            if (i==9) fast=0;
            if (i==10) elapsed=start+480000000;
            if (i==11) dm_guest_workers_pause(1);
            dm_guest_producer_tick();
            assert(!!gw_trial_on==(i==7));
            if (i==7 || i==8) {
                elapsed+=110000000;
                cpu[0]+=100000000;
                dm_guest_producer_tick();
                assert(!!gw_trial_on==(i==7)); // a blocked trial cannot restart
                pw_chain c=gw_probe_signal(addr,start,elapsed,41);
                assert(c.trial_tid==41 && c.trial_ns==(i==7 ? 135000000 : 25000000));
                assert(c.tail_ns==160000000);
            }
        }
        gc_signal_from(&g_guest_clock,elapsed,41);
        assert(!gw_finish_producer(p.wall,elapsed));
        dm_guest_producer_tick();
        assert(!gw_active && !gw_trial_on && masks[0]==0x3e);
        gc_leave(&g_guest_clock,elapsed+1);
        dm_guest_workers_pause(0);
    }
    gc_close(&g_guest_clock);
    gw_primary_set(0,0,0);
    fast=0;
    elapsed=cpu[0]=cpu[1]=cpu[2]=0;
}
static void tick(uint64_t sender) {
    elapsed += UINT64_C(1000000000);
    cpu[0] += first_cpu/5;
    cpu[1] += 93000000;
    frame += GW_STEP;
    if (s.n == GW_FRAMES) s = (gc_stats){0};
    s.n += GW_STEP;
    s.slow += 16;
    s.wake_lost += lost;
    for (unsigned j=0;j<2;++j) {
        gc_sender *v = &s.senders[j];
        v->tid=41+j;
        int leader = sender==v->tid;
        v->n += leader ? 60 : 30;
        v->ns += (leader ? 350000000 : runner_wait)/5;
        s.slow_frames[j] += leader ? 8 : alternate ? 6 : 0;
        s.slow_excess[j] += leader ? first_late : alternate ? runner_late : 0;
        if (v->ns > s.senders[s.top].ns) s.top=j;
    }
    if (gw_probing) {
        for (gw_slot *w=gw_list;w;w=w->next) {
            if (relay==4 || relay==5)
                w->evidence += gw_evidence(38,3,6000) + (relay==4 ? 3 : 2)*gw_burst_bit();
            else if (relay==2) w->evidence += gw_evidence(24,3,3000);
            else if (relay==3) w->evidence += gw_evidence(3,3,3000);
            else w->evidence += relay ? gw_evidence(24,1,4000) : gw_evidence(24,20,20000);
        }
    }
    dm_guest_worker_window(&s,frame,30,gpu);
}
static void check_producer(void) {
    fast = 1;
    gw_primary_set(81,7,100);
    elapsed = gw_step_wall = UINT64_C(1000000000);
    masks[0] = 0x3f;
    cpu[0] = 100000;
    gw_probing = gw_help_permit = 1;
    pw_point p = {.wall=elapsed, .cpu=cpu[0]};
    gw_watch_producer(p,0); // no recent signal
    assert(!gw_pending);
    gw_watch_producer(p,elapsed-1);
    elapsed += 39000000; cpu[0] += 30000000;
    dm_guest_producer_tick();
    assert(!gw_active);
    elapsed += 2000000; cpu[0] += 1500000;
    // Past CPU use no longer justifies a trial once the main guest
    // has entered an address wait. Recheck after the real signal.
    gc_open(&g_guest_clock,100);
    gc_enter(&g_guest_clock,PW_ADDRESS,elapsed-3000000);
    dm_guest_producer_tick();
    assert(!gw_active && !gw_help_on && masks[0]==0x3f);
    gc_signal_from(&g_guest_clock,elapsed,41);
    dm_guest_producer_tick();
    gc_leave(&g_guest_clock,elapsed);
    gc_close(&g_guest_clock);
    assert(gw_active==&gw_primary && masks[0]==0xff && gw_help_on);
    elapsed += 25000000; cpu[0] += 21000000;
    dm_guest_producer_tick();
    assert(gw_active==&gw_primary);
    elapsed += 25000000; // the main guest started waiting on another guest
    dm_guest_producer_tick();
    assert(!gw_active && masks[0]==0x3f && !gw_help_on);
    assert(gw_finish_producer(p.wall,elapsed+1)==50000000);

    for (unsigned i=0;i<6;++i) {
        elapsed += UINT64_C(3000000000);
        gw_step_wall = elapsed;
        gw_help_permit = i!=1;
        fast = i!=2;
        p = (pw_point){.wall=elapsed, .cpu=cpu[0]};
        gw_watch_producer(p,elapsed-1);
        elapsed += 41000000;
        cpu[0] += i==0 ? 1000000 : 32000000;
        dm_guest_producer_tick();
        if (i<3) { // idle relay, unsafe previous window, live switch off
            assert(!gw_active && !gw_finish_producer(p.wall,elapsed));
        } else {
            assert(gw_active==&gw_primary);
            if (i==3) {
                elapsed += 10000000;
                assert(gw_finish_producer(p.wall,elapsed)==10000000);
                dm_guest_producer_tick();
            } else if (i==4) {
                elapsed += 440000000; cpu[0] += 390000000;
                dm_guest_producer_tick();
                assert(gw_finish_producer(p.wall,elapsed)==440000000);
            } else dm_guest_workers_pause(1);
            assert(!gw_active && masks[0]==0x3f && !gw_pending && !gw_help_on);
        }
    }
    pw_producer w = {.wall=550663000,.cpu=438355000};
    assert(!strcmp(pw_producer_kind(&w),"cpu"));
    w.cpu=1642000; w.wait[2]=531744000;
    assert(!strcmp(pw_producer_kind(&w),"wait"));
    w.secondary_ns=529744000;
    assert(!strcmp(pw_producer_kind(&w),"secondary"));
    gw_primary_set(0,0,0);
    dm_guest_workers_pause(0);
    fast=0;
    elapsed=cpu[0]=0;
}
int main(void) {
    gw_init(1);
    check_producer();
    // Registration and unregistration do not use the guest ID as a tid.
    gw_register(91);
    assert(gw_list == &gw_self && gw_self.id == 91);
    gw_unregister();
    assert(!gw_list);
    gw_slot second = {.id=42,.tid=8,.clock=101};
    gw_self = (gw_slot){.id=41,.tid=7,.clock=100,.next=&second};
    gw_list = &gw_self;
    masks[0]=0x3e; masks[1]=0x3f;
    check_signal();
    check_tail();
    check_secondary();
    tick(41); tick(41); tick(41); tick(41); tick(41);
    assert(!gw_active && !gw_choice.last && !probes && masks[0]==0x3e && logs==1);
    assert(strstr(latest,"skip_off=5 "));
    logs = 0;
    fast=1;
    dm_guest_workers_pause(-1);
    tick(41); tick(41); assert(!gw_active);
    tick(41); assert(gw_active==&gw_self && masks[0]==0xfe && masks[1]==0x3f);
    tick(42); assert(!gw_active && masks[0]==0x3e);
    tick(42); assert(gw_active==&second && masks[1]==0xff);
    dm_guest_workers_pause(1);
    assert(!gw_active && masks[1]==0x3f && gw_paused);
    tick(42);
    dm_guest_workers_pause(-1);
    assert(gw_paused);
    dm_guest_workers_pause(0);
    assert(!pthread_mutex_lock(&gw_lock));
    tick(41); // presenter skips a busy list
    assert(!pthread_mutex_unlock(&gw_lock));
    assert(logs==1);
    // Heavy CPU outside the actual waits does not qualify a relay.
    relay=1;
    tick(41); tick(41); tick(41);
    assert(!gw_active && !gw_choice.last && masks[0]==0x3e);
    assert(strstr(latest,"skip_work=2 "));
    dm_guest_workers_pause(-1);
    relay=3;
    tick(41); tick(41); tick(41); tick(41); tick(41);
    assert(!gw_active && !gw_choice.last && strstr(latest,"skip_cover=4 "));
    relay=5; // mostly relays, only two strong CPU samples
    dm_guest_workers_pause(-1);
    tick(41); tick(41); tick(41); assert(!gw_active && !gw_choice.last);
    relay=4; // three distinct strong samples with the same late-frame burden
    tick(41); assert(!gw_active && gw_choice.last==41);
    tick(41); assert(gw_active==&gw_self && masks[0]==0xfe);
    gpu=31; tick(41); assert(!gw_active && masks[0]==0x3e);
    gpu=26;
    dm_guest_workers_pause(-1);
    relay=3; tick(41); tick(41); tick(41); tick(41);
    // A few substantial bursts amid many unrelated signals may now
    // qualify. One sender, two observations, no persistence on regression.
    relay=2;
    tick(41); assert(!gw_active && gw_choice.last==41);
    tick(41); assert(gw_active==&gw_self && masks[1]==0x3f);
    tick(41); tick(41); assert(!gw_active && gw_choice.cooldown==GW_COOLDOWN);
    tick(41); assert(strstr(latest,"regressions=1") && strstr(latest,"active_steps=2 "));
    relay=0;
    dm_guest_workers_pause(-1);
    // Comparable alternation starts one trial, sustained change drops
    // the incumbent before a new trial. Only one mask expands at a time.
    alternate=1; runner_wait=245000000;
    tick(41); tick(41); tick(42);
    assert(gw_choice.bridged && gw_active==&gw_self && masks[0]==0xfe && masks[1]==0x3f);
    tick(42); assert(!gw_choice.bridged && !gw_active && masks[0]==0x3e);
    tick(42); assert(gw_active==&second && masks[1]==0xff && masks[0]==0x3e);
    tick(41); assert(gw_active==&second && gw_choice.bridged);
    tick(42); assert(!gw_active && gw_choice.cooldown==GW_COOLDOWN && masks[1]==0x3f);
    dm_guest_workers_pause(-1);
    tick(41); tick(41);
    thermal=2; tick(42); assert(!gw_active && !gw_choice.last && !gw_choice.bridged);
    thermal=0; runner_wait=150000000;
    dm_guest_workers_pause(-1);
    // A worker with fewer total waits but more late-frame burden wins.
    // A loading stall must then release its mask rather than extend it.
    first_late=15000000; runner_late=80000000;
    tick(41); tick(41); tick(41);
    assert(gw_active==&second && masks[1]==0xff && masks[0]==0x3e);
    runner_wait=250000000; runner_late=220000000;
    tick(41);
    assert(!gw_active && gw_choice.last==41 && masks[1]==0x3f);
    first_late=300000000; tick(41);
    assert(!gw_active && !gw_choice.last && masks[0]==0x3e && masks[1]==0x3f);
    first_late=60000000; runner_late=44000000; runner_wait=150000000;
    dm_guest_workers_pause(-1);
    // A relay remains the largest source of delay. Only the secondary
    // sender has enough CPU work to move, and only while the switch is on.
    first_cpu=1000000; alternate=1;
    tick(41); tick(41); tick(41);
    assert(gw_active==&second && masks[1]==0xff && masks[0]==0x3e);
    fast=0;
    dm_guest_workers_pause(-1);
    assert(!gw_active && !gw_choice.last && masks[1]==0x3f);
    fast=1;
    dm_guest_workers_pause(-1);
    first_cpu=405000000; alternate=0;
    tick(41); tick(41); tick(41);
    assert(gw_active==&gw_self);
    thermal=2;
    tick(41); assert(!gw_active && masks[0]==0x3e);
    thermal=0;
    tick(41); tick(41); tick(41); assert(gw_active==&gw_self);
    gpu=30.1;
    tick(41); assert(!gw_active && masks[0]==0x3e && gw_probing);
    gpu=26.0;
    tick(41); assert(!gw_active && gw_choice.last==41);
    tick(41); assert(gw_active==&gw_self);
    lost=1;
    tick(41); assert(!gw_active && masks[0]==0x3e);
    lost=0;
    tick(41); tick(41); assert(gw_active==&gw_self);
    tick(41); tick(41);
    assert(!gw_active && masks[0]==0x3e && gw_choice.cooldown==GW_COOLDOWN);
    dm_guest_workers_pause(-1);
    tick(41); tick(41); tick(41);
    assert(gw_active==&gw_self);
    gw_unregister();
    assert(gw_list==&second && masks[0]==0x3e && !gw_active && !gw_choice.last);
    tick(42); tick(42);
    assert(gw_active==&second);
    reject=1;
    dm_guest_workers_pause(-1);
    assert(gw_active==&second && gw_refused);
    reject=0;
    dm_guest_workers_pause(-1);
    assert(!gw_active && masks[1]==0x3f);
    gw_refused=0; restrict_mask=1;
    tick(42); tick(42); tick(42);
    assert(gw_refused && !gw_active && masks[1]==0x3f);
    gw_list=NULL;
    gw_init(0);
    assert(!gw_enabled && !gw_extra);
    puts("PASS: live core switch, worker trials, thermal/GPU gates, filtered masks, suspend and retirement");
    return 0;
}
