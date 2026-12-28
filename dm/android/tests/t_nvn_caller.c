#include <assert.h>
#include <stdio.h>
#include "../../gfx/nvn/nvn_caller.h"

int main(void) {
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
