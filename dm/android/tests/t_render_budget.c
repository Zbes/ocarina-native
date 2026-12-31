#include <assert.h>
#include <stdio.h>
#include "../render_budget.h"
int main(void) {
    rb_gaps s = {0};
    for (unsigned i=1;i<=8;++i) {
        s.samples=32; s.gap_ns=170000;
        assert(rb_gap_close(&s,i)==(i<8 ? 0u : i));
    }
    assert(rb_extend(8,9,64,64,1,1));
    assert(rb_extend(8,10,79,64,1,1));
    assert(!rb_extend(8,10,80,64,1,1));
    assert(!rb_extend(8,11,64,64,1,1));
    assert(!rb_extend(8,7,64,64,1,1));
    assert(!rb_extend(0,0,64,64,1,1));
    assert(!rb_extend(8,8,64,64,0,1));
    assert(!rb_extend(8,8,64,64,1,0));
    s.samples=32; s.gap_ns=500001;
    assert(!rb_gap_close(&s,9) && s.backoff==30);
    for(unsigned i=10;i<=39;++i) { s.samples=32; assert(!rb_gap_close(&s,i)); }
    assert(!s.backoff);
    s.samples=32; assert(!rb_gap_close(&s,41) && s.backoff);
    s=(rb_gaps){.samples=7,.quiet=8};
    assert(!rb_gap_close(&s,1));
    for (unsigned m=0;m<32;++m) {
        unsigned budget=rb_cleanup_limit(m&1,m&2?4095:4096,m&4,m&8,m&16?3:0);
        assert(budget==(m ? UINT32_MAX : 64u));
    }
    // Recheck live objects: part of a deferred batch was reused before
    // the next pass. Never carry stale decisions into the forced drain.
    int live[500]={0};
    unsigned dropped=0;
    for (unsigned r=0;r<4;++r) {
        unsigned left=rb_cleanup_limit(0,5000,0,0,r), later=0;
        if (r==1) live[80]=2;
        for(unsigned j=0;j<500;++j) if(!live[j] && rb_admit(&left,&later)) {
            live[j]=1; ++dropped;
        }
        if (r<3) assert(later && dropped==64*(r+1));
        else assert(!later && dropped==499 && live[80]==2);
    }
    puts("PASS: recent gap grants, early cut, backoff, memory pressure and bounded live rescans");
}
