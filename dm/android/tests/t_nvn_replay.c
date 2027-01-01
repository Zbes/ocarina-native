#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/nvn_replay_stats.h"

static void check_signal_lab(void) {
#if defined(__ANDROID__) || defined(OCN_ANDROID_SIGNALS_TEST)
    assert(nq_signal_lab(NULL));
#else
    assert(!nq_signal_lab(NULL));
#endif
    assert(!nq_signal_lab("") && !nq_signal_lab("A"));
    assert(!nq_signal_lab("B") && !nq_signal_lab("D") && !nq_signal_lab("CE"));
    assert(nq_signal_lab("C") && nq_signal_lab("E"));
    unsigned trained=NQ_NOTIFY_CONFIRM;
    assert(nq_signal_poll_ns(1000000,1,1,1,trained,2)==2000000);
    assert(nq_signal_poll_ns(1000000,0,1,1,trained,2)==1000000);
    assert(nq_signal_poll_ns(1000000,1,0,1,trained,2)==1000000);
    assert(nq_signal_poll_ns(1000000,1,1,0,trained,2)==1000000);
    assert(nq_signal_poll_ns(1000000,1,1,1,trained,1)==1000000);
    assert(nq_signal_poll_ns(1000000,1,1,1,nq_event_sample(trained,0,0),3)==1000000);
    nq_client_history h={0};
    nq_signal_note(&h,10,30,10,3);  // [20,30) receipt and [30,40) physical
    nq_signal_note(&h,45,10,0,1);   // direct
    nq_signal_note(&h,60,25,0,2);   // acquire clipped at publication
    nq_signal_cost s={0};
    nq_signal_cost_add(&s,20,70,&h);
    assert(s.api==1 && s.api_ns==50 && s.receipt==10 && s.fence==20 && s.acquire==10);
    nq_signal_cost_add(&s,10,30,NULL);
    assert(s.api_ns==50 && s.callback==1 && s.callback_ns==20);
    nq_signal_note(&h,80,15,18,3);
    nq_signal_note(&h,90,10,0,2);  // clips an overlap, oldest span evicted
    nq_signal_cost w={0};
    nq_signal_cost_add(&w,10,100,&h);
    assert(!w.receipt && w.fence==20 && w.acquire==30);
    nq_signal_cost_add(&w,100,20,&h);
    assert(w.api==1 && w.api_ns==90);
}

static void check_word_history(void) {
    nq_replay_frame f = {0};
    nq_poll_history history = {0};
    uintptr_t word = 0x4000, other = word + (1u << 20);
    assert(nq_word_slot(&history, word) == nq_word_slot(&history, other));
    assert(nq_word_poll_ns(&history, &f, word, 0) == 250000);
    nq_mapped_release(&history, &f, word, 0, 0, 1);
    assert(nq_word_poll_ns(&history, &f, word, 0) == 125000);
    assert(nq_word_poll_ns(&history, &f, word, 125000) == 250000);
    assert(nq_word_poll_ns(&history, &f, word, 250000) == 500000);
    assert(nq_word_poll_ns(&history, &f, word, 750000) == 1000000);
    nq_mapped_release(&history, &f, word, 1, 0, 0);
    nq_mapped_release(&history, &f, word, 1, 0, 0);
    assert(nq_word_poll_ns(&history, &f, word, 0) == 250000);
    nq_mapped_release(&history, &f, word, 1, 11, 1);
    assert(nq_word_poll_ns(&history, &f, word, 0) == 500000);
    assert(nq_word_poll_ns(&history, &f, word, 750000) == 1000000);
    assert(nq_word_poll_ns(&history, &f, other, 0) == 250000);
    nq_mapped_release(&history, &f, word, 0, 12, 1);
    nq_mapped_release(&history, &f, word, 0, 0, 0);
    assert(nq_word_poll_ns(&history, &f, word, 0) == 125000);
    nq_mapped_release(&history, &f, other, 1, 0, 0);
    assert(nq_word_poll_ns(&history, &f, word, 0) == 250000);
    assert(f.mapped_scan == 2 && f.mapped_scan_timeout == 1);
    assert(f.mapped_gpu == 1 && f.mapped_api == 3 && f.mapped_ordered == 1);
    assert(f.mapped_fast == 2 && f.mapped_relaxed == 1);
}

static void check_multi_history(void) {
    {
        nq_replay_frame p={0};
        unsigned streak=0;
        for (int i=0; i<64; ++i) streak=nq_event_sample(streak,0,7);
        assert(!streak);
        for (int i=0; i<NQ_NOTIFY_CONFIRM; ++i) {
            assert(nq_event_poll_ns(&p,1,1,streak,0)==500000);
            streak=nq_event_sample(streak,1,0);
        }
        assert(nq_event_sample(streak,1,0)==NQ_NOTIFY_CONFIRM);
        assert(nq_event_poll_ns(&p,1,0,streak,0)==500000);
        assert(nq_event_poll_ns(&p,0,1,streak,0)==250000);
        assert(nq_event_poll_ns(&p,1,1,streak,0)==1000000);
        assert(nq_event_poll_ns(&p,1,1,streak,500000)==1000000);
        assert(nq_event_poll_ns(&p,1,1,streak,750000)==1000000);
        assert(p.multi_notified==1);
        streak=nq_event_sample(streak,0,0);
        assert(!streak && nq_event_poll_ns(&p,1,1,streak,0)==500000);
    }
    nq_replay_frame f = {0};
    nq_multi_history a = {0}, b = {0};
    for (unsigned i = 0; i < NQ_MULTI_CONFIRM; ++i) {
        assert(!nq_multi_ready(&a, 4));
        nq_multi_release(&a, 4, 1, 0);
        nq_multi_release(&b, 8, 0, 77);
    }
    assert(nq_multi_ready(&a, 4) && nq_multi_ready(&b, 8));
    assert(nq_multi_poll_ns(&f, 1, 0) == 500000);
    assert(nq_multi_poll_ns(&f, 1, 250000) == 500000);
    assert(nq_multi_poll_ns(&f, 1, 500000) == 1000000);
    assert(nq_multi_poll_ns(&f, 1, 750000) == 1000000);
    nq_multi_release(&b, 8, 0, 0);
    assert(nq_multi_ready(&a, 4) && !nq_multi_ready(&b, 8));
    for (unsigned i = 0; i < NQ_MULTI_CONFIRM; ++i) nq_multi_release(&b, 12, 1, 13);
    assert(!nq_multi_ready(&b, 8) && nq_multi_ready(&b, 12));
    for (unsigned i = 0; i <= 1000000; i += 25000)
        assert(nq_multi_poll_ns(&f, 0, i) == nq_poll_ns(NQ_WAIT_MAPPED, i));
    assert(f.multi_relaxed == 2);
}

static void check_command_phases(void) {
    nq_replay_stats s = {.end=1000000000, .epoch=5};
    nq_replay_window report;
    nq_phase_cost invalid = {0};
    nq_command_split(&invalid, 100, 90, 130, 200, 200, 0);
    nq_command_split(&invalid, 100, 120, 130, 200, 99, 0);
    assert(invalid.packets == 2 && !invalid.commit && !invalid.begin);
    for (unsigned i = 0; i < 300; ++i) {
        // Longest interval is distinct from the oldest queued present.
        uint64_t interval = i == 25 ? 699000000 : 33000000;
        uint64_t age = i == 20 ? 810000000 : 22000000;
        uint64_t now = s.end + interval, start = now - 3000;
        s.frame.queued_frame = i + 4000;
        nq_multi_lead(&s.frame,100,1000,1200,1080,1);
        nq_multi_lead(&s.frame,0,1300,1400,1400,0);
        nq_multi_lead(&s.frame,50,1500,1550,0,1);
        nq_multi_lead(&s.frame,50,1500,1550,1499,0);
        nq_multi_lead(&s.frame,50,1500,1550,1551,0);
        assert(s.frame.multi_feed_ns==180 && s.frame.multi_latch_ns==100);
        s.frame.phases.enter = 50;
        s.frame.commands = 900;
        s.frame.commands_cpu = 500;
        nq_command_split(&s.frame.phases, 100, 120, 150, 500, 450, 1);
        nq_command_split(&s.frame.phases, 800, 820, 850, 1200, 450, 0);
        int ready = nq_replay_finish(&s, 5, now, start-age, start, &report);
        assert(ready == (i == 299));
        assert(!!s.stall.interval == (i == 20 || i == 25));
        assert(!s.frame.phases.enter && !s.frame.phases.packets);
    }
    assert(report.oldest_frame == 4020 && report.queue_peak == 810000000);
    assert(report.peak.queued_frame == 4025 && report.peak.interval == 699000000);
    assert(report.peak.feed==180 && report.peak.latch==100);
    assert(report.sum.multi_feed_ns==300*180 && report.sum.multi_latch_ns==300*100);
    assert(!s.window.sum.multi_feed_ns && !s.window.sum.multi_latch_ns);
    assert(report.peak.age == 22000000 && report.peak.cmd_cpu == 500);
    assert(report.peak.phases.execute == 700 && report.peak.phases.in_node == 1);
    const nq_phase_cost *p = &report.sum.phases;
    assert(p->packets == 600 && p->in_node == 300 && p->enter == 300*50);
    assert(p->begin == 300*40 && p->poll == 300*60 && p->execute == 300*700);
    assert(p->commit == 300*100);
    assert(p->begin + p->poll + p->execute + p->commit == report.sum.commands);
    assert(!s.window.peak.interval && !s.window.sum.phases.in_node);
    // Do not retain a long sample straddling a pause.
    s.frame.phases.execute = 93000000;
    assert(!nq_replay_finish(&s, 6, s.end + 999000000, s.end + 100, s.end + 200, &report));
    assert(!s.stall.interval && !s.window.peak.interval && !s.frame.phases.execute);
    puts("PASS: command phase accounting, queue peak identity, immediate stalls and pause exclusion");
}

int main(void) {
    check_signal_lab();
    check_command_phases();
    check_word_history();
    check_multi_history();
    assert(nq_can_dispatch(2, 1, 0, 100, 0, 3, 3));
    assert(nq_can_dispatch(NQ_RECHECK_MAX, 1, 0, 100, 0, 3, 3));
    assert(!nq_can_dispatch(2, 1, 0, 0, 0, 3, 3));   // no matching publication
    assert(!nq_can_dispatch(2, 1, 0, 100, 1, 3, 3)); // new queue, even after a latch
    assert(!nq_can_dispatch(2, 1, 0, 100, 0, 3, 4)); // possible new GPU writer
    assert(!nq_can_dispatch(2, 0, 0, 100, 0, 3, 3));
    assert(!nq_can_dispatch(2, 1, 1, 100, 0, 3, 3));
    assert(!nq_can_dispatch(2, 1, 0, 100, 0, UINT64_MAX, UINT64_MAX));
    assert(nq_can_recheck(2, 1, 1, 0, 0, 3, 3));
    assert(nq_can_recheck(NQ_RECHECK_MAX, 1, 1, 0, 0, 3, 3));
    assert(!nq_can_recheck(NQ_RECHECK_MAX+1, 1, 1, 0, 0, 3, 3));
    assert(!nq_can_recheck(1, 1, 1, 0, 0, 3, 3));
    assert(!nq_can_recheck(2, 0, 1, 0, 0, 3, 3));
    assert(!nq_can_recheck(2, 1, 0, 0, 0, 3, 3));
    assert(!nq_can_recheck(2, 1, 1, 1, 0, 3, 3));
    assert(!nq_can_recheck(2, 1, 1, 0, 1, 3, 3));
    assert(!nq_can_recheck(2, 1, 1, 0, 0, 3, 4));
    assert(!nq_can_recheck(2, 1, 1, 0, 0, UINT64_MAX, UINT64_MAX));
    assert(nq_poll_ns(NQ_WAIT_MAPPED, 0) == 250000);
    assert(nq_poll_ns(NQ_WAIT_MAPPED | NQ_WAIT_RECEIPT, 250000) == 500000);
    assert(nq_poll_ns(NQ_WAIT_MAPPED, 750000) == 1000000);
    assert(nq_poll_ns(NQ_WAIT_GPU_EVENT, 0) == 1000000);
    nq_replay_stats s = {0};
    nq_replay_window report;
    assert(!nq_replay_finish(&s, 0, 1000, 800, 950, &report));   // no previous boundary
    s.frame.commands = 99999;
    assert(!nq_replay_finish(&s, 2, 50000, 1200, 45000, &report));   // suspend
    assert(!nq_replay_finish(&s, 2, 51000, 0, 50500, &report));      // queued before suspend
    assert(!nq_replay_finish(&s, 2, 52000, 51000, 50900, &report));   // broken clock
    for (unsigned i = 0; i < 296; ++i) {
        uint64_t end = s.end + 1000;
        assert(!s.frame.commands && !s.frame.empty && !s.frame.poll_timeouts && !s.frame.mapped_api);
        s.frame = (nq_replay_frame){.commands=450, .commands_cpu=400,
                                    .present=100, .present_cpu=32, .pace=270, .pace_cpu=5,
                                    .empty=0, .blocked=0};
        nq_replay_park(&s.frame, 0, 80, 0);
        nq_replay_park(&s.frame, NQ_WAIT_MAPPED, 17, 1);
        nq_replay_park(&s.frame, NQ_WAIT_MAPPED, 10, 0);
        nq_replay_park(&s.frame, NQ_WAIT_MAPPED, 20, 1);
        nq_multi_park(&s.frame, 2, 80, 90, 0, 85, 1);
        nq_multi_park(&s.frame, 3, 90, 110, 1, 0, 0);
        s.frame.multi_rechecks=3; s.frame.multi_hits=1; s.frame.multi_direct=1;
        s.frame.signal=(nq_signal_cost){.relaxed=3,.expired=2,.scanned=1,.api_ns=7};
        assert(nq_multi_poll_ns(&s.frame, 1, 0)==500000);
        nq_replay_park(&s.frame, NQ_WAIT_GPU_EVENT, 8, 0);
        nq_replay_park(&s.frame, NQ_WAIT_RECEIPT, 6, 0);
        nq_replay_park(&s.frame, NQ_WAIT_RECEIPT | NQ_WAIT_MAPPED, 4, 0);
        nq_wait_cost(&s.frame, 1, 0, 8);
        nq_wait_cost(&s.frame, 1, 1, 2);
        nq_wait_cost(&s.frame, 0, 4, 6);
        nq_wait_cost(&s.frame, 0, 0, 1);
        s.frame.wake_ns = 5;
        s.frame.wake_count = 1;
        s.frame.turns_saved = 6;
        s.frame.mapped_api = 2;
        s.frame.mapped_gpu = 3;
        s.frame.mapped_ordered = 4;
        s.frame.mapped_scan = 5;
        s.frame.mapped_scan_timeout = 2;
        s.frame.mapped_fast = 6;
        s.frame.mapped_relaxed = 7;
        int ready = nq_replay_finish(&s, 2, end, end - 700 - i, end - 400, &report);
        assert(ready == (i == 295));
    }
    assert(report.samples == 296 && report.missed == 4 && report.elapsed == 296000);
    assert(report.sum.commands == 296 * 450 && report.sum.commands_cpu == 296 * 400);
    assert(report.sum.present == 296 * 100 && report.sum.present_cpu == 296 * 32);
    assert(report.sum.pace == 296 * 270 && report.sum.pace_cpu == 296 * 5);
    assert(report.sum.empty == 296 * 80 && report.sum.blocked == 296 * 65);
    assert(report.sum.mapped == 296 * 47 && report.sum.gpu_event == 296 * 8);
    assert(report.sum.receipt == 296 * 6 && report.sum.mixed == 296 * 4);
    assert(report.sum.poll_timeouts == 296 * 2);
    assert(report.sum.multi_ns == 296 * 30 && report.sum.multi_parks == 296 * 2);
    assert(report.sum.multi_heads == 296 * 5 && report.sum.multi_timeouts == 296);
    assert(report.sum.multi_rechecks == 296 * 3 && report.sum.multi_hits == 296);
    assert(report.sum.signal.relaxed==296*3 && report.sum.signal.expired==296*2);
    assert(report.sum.signal.scanned==296 && report.sum.signal.api_ns==296*7);
    assert(!s.frame.signal.relaxed && !s.window.sum.signal.api_ns);
    assert(report.sum.multi_direct == 296 && !s.window.sum.multi_direct);
    assert(report.sum.multi_wakes == 296 && report.sum.multi_submits == 296);
    assert(report.sum.multi_wake_ns == 296 * 5 && report.sum.multi_relaxed == 296);
    assert(report.sum.mapped_api_ns == 296 * 8 && report.sum.mapped_gpu_ns == 296 * 2);
    assert(report.sum.mapped_ordered_ns == 296 * 6 && report.sum.mapped_scan_ns == 296);
    assert(report.sum.turns_saved == 296 * 6 && report.sum.wake_ns == 296 * 5);
    assert(report.sum.wake_count == 296);
    assert(report.sum.mapped_api == 296 * 2 && report.sum.mapped_gpu == 296 * 3);
    assert(report.sum.mapped_ordered == 296 * 4 && report.sum.mapped_scan == 296 * 5);
    assert(report.sum.mapped_scan_timeout == 296 * 2);
    assert(report.sum.mapped_fast == 296 * 6 && report.sum.mapped_relaxed == 296 * 7);
    assert(report.sum.blocked == report.sum.mapped + report.sum.gpu_event +
                                 report.sum.receipt + report.sum.mixed);
    assert(report.queue_age == (300 + 595) * 148 && report.queue_peak == 595);
    assert(!s.window.samples && !s.window.missed && !s.window.queue_peak);
    assert(nq_offcpu(report.sum.commands, report.sum.commands_cpu) == 296 * 50);
    assert(nq_offcpu(10, 11) == 0);
    // Work queued during the previous interval is valid. Age can exceed
    // this interval when the presenter gets ahead of replay.
    uint64_t now = s.end + 1000;
    assert(!nq_replay_finish(&s, 2, now, now - 3000, now - 200, &report));
    assert(s.window.samples == 1 && s.window.queue_age == 2800);
    puts("PASS: replay CPU, queue waits, backlog age, pacing and suspend boundaries");
}
