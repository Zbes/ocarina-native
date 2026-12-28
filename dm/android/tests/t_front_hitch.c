#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned logs;
static char line[768];
#define LOG(...) do { ++logs; snprintf(line,sizeof line,__VA_ARGS__); } while (0)
#include "../front_hitch.h"

#define MS(t) ((t)*1000000ull)
static void sample(struct front_window *w, unsigned id, int mid, int extra, unsigned ms) {
    uint64_t q=MS(ms);
    front_queued(w,id,mid,extra,q-MS(6),q-MS(5),q-MS(3),q,q+MS(4),extra?0:MS(5));
}

int main(void) {
    struct front_window w={0};
    sample(&w,1,0,0,3000);
    sample(&w,2,1,0,3100);
    assert(!logs);
    w.async_wait+=MS(2); w.async_timeout++;
    w.acquire+=MS(1); w.retry++;
    sample(&w,2,0,1,3120);
    assert(!logs && w.frame==2 && w.queued==MS(3100));
    w.async_wait+=MS(1); w.acquire+=MS(4);
    sample(&w,3,1,0,3220);
    assert(logs==1);
    assert(strstr(line,"frame=3 prev_frame=2 gap_ms=120.00 kind=mid extra=1"));
    assert(strstr(line,"acquire_ms=5.00 retries=1 record_ms=2.00 qwait_ms=4.00 submit_ms=6.00"));
    assert(strstr(line,"present_ms=8.00 copy_ms=5.00 async_ms=3.00 async_timeouts=1 other_ms=87.00"));
    sample(&w,4,0,0,3400);
    sample(&w,5,0,0,3450);
    assert(logs==1 && w.gate.skipped.count==1);
    sample(&w,6,0,0,4220);
    assert(logs==2 && strstr(line,"prev_frame=5 gap_ms=770.00 kind=real extra=0"));
    assert(strstr(line,"async_timeouts=0 other_ms=755.00 suppressed=1"));
    assert(strstr(line,"hitch_slot=1 suppressed_frame=4 suppressed_peak_ms=180.00"));
    sample(&w,7,0,0,4480);
    assert(logs==3 && strstr(line,"hitch_slot=2"));
    sample(&w,8,0,0,5010);
    assert(logs==4 && strstr(line,"frame=8 prev_frame=7 gap_ms=530.00"));
    assert(strstr(line,"hitch_slot=3"));
    sample(&w,9,0,0,5140);
    assert(logs==4);
    for (unsigned ms=5190;ms<=6190;ms+=50) sample(&w,10,0,0,ms);
    assert(logs==5 && strstr(line,"hitch_tail stream=front suppressed=1 suppressed_frame=9 suppressed_peak_ms=130.00"));
    w=(struct front_window){0};
    sample(&w,7,0,0,20000);
    assert(logs==5);
    puts("front_hitch PASS");
    return 0;
}
