#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/nvn_caller.h"
#include "../../gfx/nvn/receipt_filter.h"

static void check_receipt_filter(void) {
    nq_filter f=nq_filter_begin(0,101,11);
    for (uintptr_t i=1; i<=2048; i++) {
        assert(nq_filter_skip(f,1,i)==(i!=101));
        assert(!nq_filter_skip(f,2,i));
        assert(!nq_filter_skip(f,0,i));
    }
    assert(!nq_filter_skip(f,1,0)); // generic notification
    nq_filter_rebind(&f,12,202);
    assert(f.receipt==101);
    nq_filter_rebind(&f,11,202);
    assert(!nq_filter_skip(f,1,202) && nq_filter_skip(f,1,101));
    nq_filter_rebind(&f,11,0);
    assert(!nq_filter_skip(f,1,303)); // release
    f=nq_filter_begin(1,101,11);
    assert(!nq_filter_skip(f,1,77)); // 2 clients -> 1, target unknown
    f=nq_filter_begin(0,707,0); // present retains a specific receipt
    nq_filter_rebind(&f,11,202);
    assert(!nq_filter_skip(f,1,707) && nq_filter_skip(f,1,202));
}
static void check_producer(void) {
    pw_point a={.wall=10000000,.cpu=200,.owner=4,.wait={0,0,400,0},.long_signals=2};
    pw_point b={.wall=310000000,.cpu=2000200,.owner=4,.wait={0,400,280000400,0},.long_signals=4};
    pw_producer p=pw_delta(a,b);
    assert(p.wall==300000000 && p.cpu==2000000 && p.wait[1]==400 && p.wait[2]==280000000);
    pw_secondary(&p,a.wall,b.wall,71,2000000,10000000);
    assert(p.secondary_tid==71 && p.secondary_ns==4000000);
    pw_history history={0};
    pw_remember(&history,PW_ADDRESS,1000000,546000000,146);
    for (unsigned i=0;i<16;++i)
        pw_remember(&history,PW_NATIVE,546000000+i*1000000,547000000+i*1000000,0);
    pw_chain c=pw_trace(&history,4000000,552000000,0);
    assert(c.span==548000000 && !c.cpu_plus_one && c.dependency==146);
    assert(c.blocked==542000000 && c.kind==PW_ADDRESS);
    c=pw_trace(&history,552000000,558000000,1);
    assert(c.kind==PW_NATIVE && c.blocked==1000000 && !c.dependency);
    assert(!pw_trace(&history,563000000,564000000,1).blocked);
    assert(!pw_trace(&history,563000000,562000000,1).span);
    p.chain=c;
    pw_secondary(&p,a.wall,b.wall,72,200000000,198000000);
    assert(!p.chain.span);
    assert(p.secondary_tid==72 && p.secondary_ns==108000000);
    pw_secondary(&p,a.wall,b.wall,73,UINT64_MAX,400000000);
    assert(p.secondary_tid==72);
    pw_stats s={.producer=p,.peak=4};
    pw_record(&s,PW_SLEEP,100,104,0,0,PW_RETURN);
    assert(s.producer.wall);
    pw_record(&s,PW_ADDRESS,100,110,0,0,PW_TIMEOUT);
    assert(!s.producer.wall);
    b.owner++;
    assert(!pw_delta(a,b).wall);
    b.owner=a.owner; b.cpu=100;
    assert(!pw_delta(a,b).wall);
    b.cpu=300; b.wait[2]=10;
    assert(!pw_delta(a,b).wall);
}

static void check_caller_waits(void) {
    nc_caller c = {0};
    nc_begin(&c, 101, 8, (nc_clock){100, 100});
    pw_stats *p = &c.s.waits;
    assert(!pw_active(NULL) && pw_active(p));
    pw_record(p, PW_LOCK, 115, 112, 0, 0, PW_RETURN); // broken clocks
    pw_record(p, PW_SYNC, 0, 125, 0, 0, PW_RETURN);
    ++p->api_depth;
    pw_record(p, PW_SYNC, 115, 145, 141, 5, PW_RETURN); // part of an API
    --p->api_depth;
    assert(!p->n);
    p->native_start = 150;
    pw_record(p, PW_COND, 160, 170, 168, 4, PW_RETURN); // nested
    pw_native_end(p, 190);
    pw_record(p, PW_SLEEP, 200, 250, 0, 0, PW_RETURN);
    pw_record(p, PW_ADDRESS, 260, 800, 730, 51, PW_RETURN);
    pw_record(p, PW_ADDRESS, 810, 850, 832, 42, PW_RETURN);
    pw_record(p, PW_LOCK, 880, 900, 890, 24, PW_RETURN);
    pw_record(p, PW_COND, 910, 980, 0, 0, PW_TIMEOUT);
    assert(p->n == 6 && p->timeouts == 1 && p->ns[PW_NATIVE] == 40);
    assert(p->ns[PW_ADDRESS] == 580 && p->ns[PW_SLEEP] == 50 && p->ns[PW_COND] == 70);
    nc_sample s = nc_end(&c, 101, 8, (nc_clock){1000, 152});
    assert(s.waits.kind == PW_ADDRESS && s.waits.sender == 51 && s.waits.peak == 540);
    assert(s.waits.before_signal == 470 && s.waits.after_signal == 70);
    pw_record(p, PW_SYNC, 1100, 1800, 1600, 99, PW_CANCEL);
    assert(p->reason == PW_CANCEL && p->sender == 99 && p->after_signal == 200);
    pw_record(p, PW_SYNC, 1900, 2900, 0, 0, PW_TIMEOUT);
    assert(p->reason == PW_TIMEOUT && p->timeouts == 2 && !p->sender);
    assert(!p->before_signal && !p->after_signal);
    assert(!nc_end(&c, 101, 9, (nc_clock){3000, 200}).waits.n); // resume
    nc_begin(&c, 102, 9, (nc_clock){3100, 215});
    assert(!p->n && !p->peak && !p->timeouts && !p->ns[PW_ADDRESS]);
}

int main(void) {
    check_producer();
    check_receipt_filter();
    check_caller_waits();
    nc_caller c = {0};
    nc_window w = {0};
    nc_sample empty = nc_end(&c, 1, 0, (nc_clock){1000, 100});
    assert(!empty.wall);
    nc_begin(&c, 11, 2, (nc_clock){1000, 100});
    nc_api(&c, NC_ACQUIRE, (nc_clock){1100, 120}, (nc_clock){1600, 130});
    nc_api(&c, NC_SUBMIT, (nc_clock){1750, 230}, (nc_clock){1940, 305});
    nc_copy(&c, 100, 80, 73);
    nc_api(&c, NC_SUBMIT, (nc_clock){2100, 340}, (nc_clock){2300, 420});
    nc_copy(&c, 110, 75, 71);
    nc_api(&c, NC_WAIT, (nc_clock){2600, 520}, (nc_clock){2720, 525});
    nc_clock end = {3000, 600};
    nc_sample s = nc_end(&c, 11, 2, end);
    assert(s.wall == 2000 && s.cpu == 500 && s.submits == 2);
    assert(s.api[NC_SUBMIT] == 390 && s.lock == 210 && s.copy == 155 && s.copy_cpu == 144);
    assert(s.wall - nc_api_wall(&s) == 990 && s.cpu - s.api_cpu == 330);
    assert(nc_offcpu(s.wall - nc_api_wall(&s), s.cpu - s.api_cpu) == 660);
    assert(nc_offcpu(nc_api_wall(&s), s.api_cpu) == 840);
    assert(nc_offcpu(30, 31) == 0);
    assert(!nc_end(&c, 12, 2, end).wall);  // another presenter advanced the frame
    assert(!nc_end(&c, 11, 3, end).wall);  // suspend
    assert(!nc_end(&c, 11, 2, (nc_clock){3000, 0}).wall);
    assert(!nc_end(&c, 11, 2, (nc_clock){999, 600}).wall);
    nc_add(&w, &empty);
    for (int i=0; i<299; ++i) nc_add(&w, &s);
    assert(w.n == 299 && w.missed == 1 && w.sum.submits == 598);
    assert(w.sum.cpu == 299 * 500 && w.sum.api_cpu == 299 * 170);
    assert(nc_api_wall(&w.sum) == 299 * 1010);
    nc_api(&c, NC_WAIT, (nc_clock){0, 1}, (nc_clock){4000, 2});
    assert(!nc_end(&c, 11, 2, end).wall);
    nc_begin(&c, 12, 3, (nc_clock){1500, 200});
    assert(nc_end(&c, 12, 3, end).wall == 1500 && !nc_end(&c, 12, 3, end).submits);
    nc_api(&c, NC_WAIT, (nc_clock){1600, 220}, (nc_clock){1800, 0});
    assert(!nc_end(&c, 12, 3, end).wall);
    puts("PASS: presenting-thread CPU, API subsets, missed samples and suspend");
}
