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
static int reject, restrict_mask, fast, thermal, alternate, lost;
static double gpu = 26.0;
static uint64_t first_cpu = 405000000, runner_wait = 150000000;
static uint64_t first_late = 60000000, runner_late = 44000000;
static unsigned probes;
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
static void tick(uint64_t sender) {
    elapsed += UINT64_C(5000000000);
    cpu[0] += first_cpu;
    cpu[1] += 465000000;
    frame += 150;
    gc_stats s = {.n = 150, .slow = 16};
    s.slow_frames[0] = 8;
    s.slow_frames[1] = alternate ? 6 : 0;
    s.wake_lost = lost;
    s.senders[0] = (gc_sender){sender,350000000,60};
    s.senders[1] = (gc_sender){sender == 41 ? 42 : 41,runner_wait,30};
    s.slow_excess[0] = first_late;
    s.slow_excess[1] = alternate ? runner_late : 0;
    dm_guest_worker_window(&s,frame,30,gpu);
}
int main(void) {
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
    tick(41); tick(41); tick(41);
    assert(!gw_active && !gw_choice.last && !probes && masks[0]==0x3e);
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
    assert(logs==5);
    // Comparable alternation starts one trial, sustained change drops
    // the incumbent before a new trial. Only one mask expands at a time.
    alternate=1; runner_wait=245000000;
    tick(41); tick(41); tick(42);
    assert(gw_choice.bridged && gw_active==&gw_self && masks[0]==0xfe && masks[1]==0x3f);
    tick(42); assert(!gw_choice.bridged && !gw_active && masks[0]==0x3e);
    tick(42); assert(gw_active==&second && masks[1]==0xff && masks[0]==0x3e);
    tick(41); assert(gw_active==&second && gw_choice.bridged);
    tick(42); assert(!gw_active && gw_choice.cooldown==6 && masks[1]==0x3f);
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
    tick(41); tick(41); assert(gw_active==&gw_self);
    gpu=30.1;
    tick(41); assert(!gw_active && masks[0]==0x3e);
    gpu=26.0;
    tick(41); tick(41); assert(gw_active==&gw_self);
    lost=1;
    tick(41); assert(!gw_active && masks[0]==0x3e);
    lost=0;
    tick(41); tick(41); assert(gw_active==&gw_self);
    tick(41); tick(41);
    assert(!gw_active && masks[0]==0x3e && gw_choice.cooldown==6);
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
