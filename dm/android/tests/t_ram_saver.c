#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include "../ram_saver.h"

int main(void) {
    const uint64_t gib = UINT64_C(1) << 30;
    assert(!ram_phys_bytes(-1,4096) && !ram_phys_bytes(1,-1) && !ram_phys_bytes(1,0));
#if LONG_MAX > 2147483647L
    assert(!ram_phys_bytes(LONG_MAX,16384));
#endif
    assert(ram_phys_bytes(4194304,4096) == 16*gib);
    assert(ram_phys_bytes(786432,16384) == 12*gib);
    assert(ram_select("auto",16*gib) == 0 && ram_select(NULL,15*gib) == 0);
    assert(!ram_select("auto",0) && !ram_select("auto",12*gib+1));
    assert(ram_select("auto",12*gib) == 1 && ram_select(NULL,8*gib+1) == 1);
    assert(ram_select("",8*gib) == 2 && ram_select("auto",6*gib) == 2);
    assert(ram_select("0",8*gib) == 0 && ram_select("1",16*gib) == 1);
    assert(ram_select("2",16*gib) == 2 && ram_select("2",0) == 2);
    assert(ram_select("2x",12*gib) == 1 && ram_select("3",16*gib) == 0);
    assert(ram_gc_mib(0)==512 && ram_gc_mib(1)==256 && ram_gc_mib(2)==128);
    assert(ram_spare_mib(0)==256 && ram_spare_mib(1)==96 && ram_spare_mib(2)==64);
    assert(ram_idle_frames(0)==600 && ram_idle_frames(1)==300 && ram_idle_frames(2)==150);
    assert(ram_empty_frames(0)==120 && ram_empty_frames(1)==60 && ram_empty_frames(2)==30);
    for (int level=0; level<=2; ++level) {
        int keep = level ? 1 : 2;
        assert(ram_reserve_blocks(level,0)==keep && ram_reserve_blocks(level,9)==keep);
        assert(ram_keep_blocks(level,1)==keep);
        assert(ram_reserve_blocks(level,3)==3 && ram_keep_blocks(level,3)==3);
    }
    assert(!setenv("DM_VK_RAM_SAVER","2",1) && ram_level()==2);
    assert(!setenv("DM_VK_RAM_SAVER","0",1) && ram_level()==2);
    puts("PASS: physical RAM classes, manual overrides and reclaimable cache limits");
    return 0;
}
