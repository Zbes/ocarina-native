#include <assert.h>
#include "../../gfx/nvn/ul_recover.h"
int main(void) {
    uint64_t last = 0;
    assert(ul_late_sample(1.25,3.51,7.62,71,&last) == 7.62);
    assert(ul_late_sample(1.25,3.51,7.62,71,&last) == 3.51);
    assert(ul_late_sample(5.5,3.51,7.62,70,&last) == 5.5);
    assert(ul_late_sample(1,2,7.25,72,&last) == 7.25);
    assert(ul_late_sample(1,5,0,0,&last) == 5 && last == 72);
    uint64_t now = 46613000000ull, end = 46444000000ull;
    assert(ul_resume_trial(120,2,4,8,1,0,7.62,now,end,0));
    for (int hz=60;hz<=240;hz++) for (int n=2;n<=12;n++)
        assert(ul_resume_trial(hz,2,2,n,1,0,3,now,end,0) == (hz==120 && n>4 && n<=9));
    assert(!ul_resume_trial(120,4,4,8,1,0,7,now,end,0));
    assert(!ul_resume_trial(120,2,0,8,1,0,7,now,end,0));
    assert(!ul_resume_trial(120,2,5,8,1,0,7,now,end,0));
    assert(!ul_resume_trial(120,2,4,8,0,0,7,now,end,0));
    assert(!ul_resume_trial(120,2,4,8,1,0.7,7,now,end,0));
    assert(!ul_resume_trial(120,2,4,8,1,0,0,now,end,0));
    assert(!ul_resume_trial(120,2,4,8,1,0,7,now,end,now+1));
    assert(!ul_resume_trial(120,2,4,8,1,0,7,end,now,0));
    assert(!ul_resume_trial(120,2,4,8,1,0,7,end+1000000000ull,end,0));
    return 0;
}
