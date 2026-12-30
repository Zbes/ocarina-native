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
static int reject, restrict_mask;
static unsigned logs;
static uint64_t fake_ns(clockid_t id) {
    if (id == CLOCK_MONOTONIC) return elapsed;
    assert(id == 100 || id == 101);
    return cpu[id - 100];
}
#define LOG(...) do { char line[1024]; int n = snprintf(line,sizeof line,__VA_ARGS__); \
    assert(n>0 && n<(int)sizeof line && strstr(line, "[perf] game_workers ")); ++logs; } while (0)
#define gc_time_ns fake_ns
#include "../../host/worker_watch.inc"
#undef gc_time_ns

int dm_thermal_now(void) { return 0; }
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
static void tick(uint64_t sender) {
    elapsed += UINT64_C(5000000000);
    cpu[0] += 1000000000;
    cpu[1] += 1200000000;
    frame += 150;
    gc_stats s = {.n = 150, .slow = 16};
    s.slow_frames[0] = 8;
    s.senders[0] = (gc_sender){sender,350000000,60};
    s.senders[1] = (gc_sender){sender == 41 ? 42 : 41,150000000,30};
    dm_guest_worker_window(&s,frame,30,26.0);
}
int main(void) {
    unsetenv("DM_13_BASELINE");
    setenv("DM_WORKER_CORES","1",1);
    gw_init(1);
    // Registration and unregistration do not use the guest ID as a tid.
    gw_register(91);
    assert(gw_list == &gw_self && gw_self.id == 91);
    gw_unregister();
    assert(!gw_list);
    gw_slot second = {.id=42,.tid=8,.clock=101};
    gw_self = (gw_slot){.id=41,.tid=7,.clock=100,.next=&second};
    gw_list = &gw_self;
    masks[0]=0x3e; masks[1]=0x3f;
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
    assert(logs==5);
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
    setenv("DM_13_BASELINE","1",1);
    gw_init(1);
    assert(!gw_extra && !gw_requested);
    puts("PASS: game workers, mask restoration, filtered masks, suspend and retirement");
    return 0;
}
