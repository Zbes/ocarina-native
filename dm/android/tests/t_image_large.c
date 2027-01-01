// Exercise the production slot with synthetic handles. No real 290 MiB
// allocation is required to test the budget and ownership transitions.
#include <assert.h>
#include <stdio.h>
#include "../image_large.h"

static void first_scene_partial(void) {
    const uint64_t mib=UINT64_C(1)<<20;
    const VkDeviceMemory first=(VkDeviceMemory)(uintptr_t)1;
    const VkDeviceMemory a=(VkDeviceMemory)(uintptr_t)2, b=(VkDeviceMemory)(uintptr_t)3;
    // Replay the 1.8.7 Y700 free-memory samples. A new 290 MiB
    // prediction is still forbidden below 4608; following the accepted
    // prediction we can afford one block of each mid size under 448 MiB.
    const uint64_t avail[]={4943,4648,4504,4436};
    il_slot s={0};
    uint64_t total=16*mib;
    assert(IL_MID_MIN_MIB==4161);
    assert(!il_stage_window(330,0,0,avail[2],0));
    assert(!il_stage_window(330,0,0,4160,1));
    assert(il_stage_window(330,0,0,4161,1));
    assert(!il_stage_window(330,1,0,avail[2],1));
    assert(!il_stage_window(330,0,1,avail[2],1));
    assert(!il_stage_window(IL_FIRST_LAST+1,0,0,avail[2],1));
    for (unsigned i=0;i<4;i++) {
        uint64_t frame=300+30*i;
        uint64_t base=il_budget(1,1,0,0,avail[i],0);
        uint64_t cap=il_scene_held_limit(&s,base,0,1,frame,avail[i]);
        assert(cap==448*mib);
        assert(!il_tick(&s,&total,cap,frame));
        assert(!il_mid_trim(&s,&total,frame));
        assert(il_stage_window(frame,0,0,avail[i],i!=0));
        if (!i) {
            assert(!il_first_start(&s,total,avail[2]));
            assert(il_first_start(&s,total,avail[i]));
            assert(il_first_finish(&s,&total,first,2,frame,0));
        } else if (i<3) {
            assert(!il_first_start(&s,total,avail[i]));
            assert(il_mid_start(&s,total,avail[i])==(i==1 ? IL_MID_A : IL_MID_B));
            assert(il_mid_finish(&s,&total,i==1 ? a : b,2,0));
        } else assert(!il_mid_start(&s,total,avail[i]));
        assert(total<=cap);
    }
    assert(s.mid.kept==2 && s.mid.resumed==1 && s.mid.cap_skips==1 && s.mid.low_skips==0);
    assert(!s.mid.trimmed && !s.mid.failed);
    uint32_t type=99;
    assert(il_take(&s,&total,IL_FIRST_BYTES,4,1,&type)==first);
    assert(il_mid_take(&s,&total,IL_MID_B,4,1,&type)==b);
    assert(il_mid_take(&s,&total,IL_MID_A,4,1,&type)==a);
    assert(!il_mid_take(&s,&total,IL_MID_A,4,1,&type));
    assert(s.mid.hits_a==1 && s.mid.hits_b==1 && total==16*mib);
    // Neither an explicit cap nor a dip below the safety floor can be
    // bypassed by the continuation path, even inside a valid window.
    s=(il_slot){.limit=il_budget(1,1,0,0,4943,360*mib)};
    assert(il_first_start(&s,total,4943));
    assert(il_first_finish(&s,&total,first,2,300,0));
    assert(!il_mid_start(&s,total,4436) && s.mid.cap_skips==1);
    assert(!il_mid_start(&s,total,4000) && s.mid.low_skips==1);
    assert(!s.mid.pending && !s.mid.tried);
    assert(il_tick(&s,&total,0,330)==first && total==16*mib);
    puts("PASS: staged 290 MiB plus both distinct 64 MiB sizes across a falling 4943-4436 MiB budget");
}

static void first_scene(void) {
    const uint64_t mib=UINT64_C(1)<<20, base=448*mib;
    const VkDeviceMemory first=(VkDeviceMemory)(uintptr_t)1;
    const VkDeviceMemory a=(VkDeviceMemory)(uintptr_t)2, b=(VkDeviceMemory)(uintptr_t)3, c=(VkDeviceMemory)(uintptr_t)4;
    const VkDeviceMemory handles[]={a,b,c};
    uint64_t total=16*mib;
    uint32_t type=99;
    assert(il_scene_limit(0,0,1,300,6000)==0);
    assert(il_scene_limit(base,0,0,300,6000)==base);
    assert(il_scene_limit(base,0,1,300,5119)==base);
    assert(il_scene_limit(base,0,1,IL_FIRST_LAST+1,6000)==base);
    assert(il_scene_limit(base,470*mib,1,300,6000)==470*mib);
    il_slot s={.limit=il_scene_limit(base,0,1,300,5120)};
    assert(s.limit==512*mib);
    assert(!il_mid_start(&s,total,6000));
    assert(il_first_start(&s,total,6000));
    assert(il_first_finish(&s,&total,first,2,301,0));
    assert(!il_mid_start(&s,total,IL_MID_MIN_MIB-1));
    assert(!il_mid_start(&s,s.limit-IL_MID_A+1,6000));
    for (unsigned i=0;i<IL_MID_COUNT;i++) {
        uint64_t n=i==1 ? IL_MID_B : IL_MID_A;
        assert(il_mid_start(&s,total,5600)==n);
        assert(!il_mid_start(&s,total,5600));
        assert(il_combined_cap(&s,UINT64_MAX)==s.limit-n);
        assert(il_mid_finish(&s,&total,handles[i],2,0));
    }
    assert(!il_mid_start(&s,total,5600));
    assert(total==16*mib+IL_FIRST_BYTES+2*IL_MID_A+IL_MID_B);
    il_slot copy=s;
    uint64_t saved=total;
    // When the 1.8.6 profile drops from 5762 to 5040 MiB free, retain
    // exactly the predictions already paid for, never extra budget.
    uint64_t retained=il_scene_held_limit(&s,base,0,1,600,5040);
    assert(retained==IL_FIRST_BYTES+2*IL_MID_A+IL_MID_B);
    assert(il_scene_held_limit(&s,base,470*mib,1,600,5040)==base);
    assert(il_scene_held_limit(&s,base,0,1,600,4607)==base);
    assert(il_scene_held_limit(&s,0,0,1,600,5040)==0);
    assert(il_scene_held_limit(&s,base,0,1,IL_FIRST_LAST+1,5040)==base);
    assert(!il_tick(&s,&total,retained,600));
    assert(!il_mid_trim(&s,&total,600) && !s.mid.trimmed);
    assert(il_combined_cap(&s,256*mib)==retained);
    // A different size, a dedicated image and an unsupported type cannot consume the prediction.
    assert(!il_mid_take(&s,&total,IL_MID_A-1,4,1,&type));
    assert(!il_mid_take(&s,&total,IL_MID_A,4,0,&type));
    assert(!il_mid_take(&s,&total,IL_MID_B,8,1,&type));
    assert(type==99 && total==saved && s.mid.excluded==1 && s.mid.mismatch==1);
    assert(il_mid_take(&s,&total,IL_MID_B,4,1,&type)==b && type==2);
    assert(il_take(&s,&total,IL_FIRST_BYTES,4,1,&type)==first);
    assert(il_mid_take(&s,&total,IL_MID_A,4,1,&type)==a);
    assert(il_mid_take(&s,&total,IL_MID_A,4,1,&type)==c);
    assert(!il_mid_take(&s,&total,IL_MID_A,4,1,&type));
    assert(!s.mid.held && total==16*mib && s.mid.hits_a==2 && s.mid.hits_b==1);
    // Shrinking headroom drops redundant slot first. Pressure drops all.
    s=copy; total=saved;
    assert(!il_tick(&s,&total,base,480));
    assert(il_mid_trim(&s,&total,480)==c && !il_mid_trim(&s,&total,480));
    assert(il_tick(&s,&total,0,490)==first);
    assert(il_mid_trim(&s,&total,490)==b && il_mid_trim(&s,&total,490)==a);
    assert(!il_mid_trim(&s,&total,490) && total==16*mib);
    s=copy; total=saved;
    assert(!il_mid_trim(&s,&total,IL_FIRST_LAST));
    assert(il_mid_trim(&s,&total,IL_FIRST_LAST+1)==c);
    assert(il_mid_trim(&s,&total,IL_FIRST_LAST+1)==b);
    assert(il_mid_trim(&s,&total,IL_FIRST_LAST+1)==a);
    assert(!il_mid_trim(&s,&total,IL_FIRST_LAST+1));
    // Worker completion after the real request, a pressure pulse or failure
    // never leaves memory owned by both the worker and the replay thread.
    for (int mode=0;mode<3;mode++) {
        s=(il_slot){.limit=base}; total=0;
        assert(il_first_start(&s,total,6000));
        assert(il_first_finish(&s,&total,first,2,301,0));
        assert(il_mid_start(&s,total,5500)==IL_MID_A);
        if (!mode) assert(!il_mid_take(&s,&total,IL_MID_A,4,1,&type));
        if (mode==1) {
            assert(il_tick(&s,&total,0,350)==first);
            assert(!il_mid_trim(&s,&total,350) && s.mid.cancelled);
            assert(!il_tick(&s,&total,base,351));
        }
        assert(!il_mid_finish(&s,&total,mode==2 ? VK_NULL_HANDLE : a,2,0));
        assert(!s.mid.held && !s.mid.pending && s.mid.failed==1 && total==s.bytes);
    }
}

int main(void) {
    first_scene_partial();
    first_scene();
    const uint64_t mib = UINT64_C(1) << 20, bytes = UINT64_C(297216) << 10;
    const uint64_t limit = il_budget(1, 1, 0, 0, 2300, 0);
    assert(limit == 320 * mib);
    assert(!il_budget(1, 1, 0, 0, 0, 0));
    assert(!il_budget(1, 1, 0, 0, 2239, 0));
    assert(!il_budget(0, 1, 0, 0, 4096, 0));
    assert(!il_budget(1, 0, 0, 0, 4096, 0));
    assert(!il_budget(1, 1, 1, 0, 4096, 0));
    assert(!il_budget(1, 1, 2, 0, 4096, 0));
    assert(!il_budget(1, 1, 0, 1, 4096, 0));
    assert(!il_budget(1, 1, 0, 2, 4096, 0));
    assert(!il_budget(1, 1, 0, 0, 4096, 256 * mib));
    assert(il_budget(1, 1, 0, 0, 2560, 0) == 384 * mib);
    assert(il_budget(1, 1, 0, 0, 3072, 0) == 448 * mib);
    assert(il_budget(1, 1, 0, 0, 8192, 300 * mib) == 300 * mib);

    const VkDeviceMemory a = (VkDeviceMemory)(uintptr_t)1, b = (VkDeviceMemory)(uintptr_t)2;
    il_slot s = {0};
    uint64_t total = 16 * mib;
    uint32_t type = 99;
    assert(!il_offer(&s, &total, a, bytes, 2, 0)); // unavailable until a RAM sample
    assert(!il_tick(&s, &total, limit, 1));
    assert(!il_offer(&s, &total, a, IL_MIN, 2, 1));
    assert(!il_offer(&s, &total, a, IL_MAX + 1, 2, 1));
    assert(!il_offer(&s, &total, a, bytes, 32, 1));
    assert(!il_offer(&s, &total, a, limit + 1, 2, 1));
    assert(!il_take(&s, &total, bytes, 4, 1, &type)); // nothing retired yet
    assert(il_combined_cap(&s, 256 * mib) == 256 * mib);
    assert(il_offer(&s, &total, a, bytes, 2, 1638));
    assert(il_combined_cap(&s, 256 * mib) == limit);
    assert(il_combined_cap(&s, 16 * mib) == bytes + 16 * mib);
    assert(!il_offer(&s, &total, b, bytes, 2, 1639)); // one idle handle maximum
    assert(!il_take(&s, &total, bytes, 4, 0, &type));
    assert(!il_take(&s, &total, bytes - 4096, 4, 1, &type));
    assert(!il_take(&s, &total, bytes, 2, 1, &type));
    assert(type == 99 && total == 16 * mib + bytes);
    assert(!il_tick(&s, &total, limit, 4219));
    assert(il_take(&s, &total, bytes, 4, 1, &type) == a);
    assert(type == 2 && total == 16 * mib && !s.mem);
    assert(!il_take(&s, &total, bytes, 4, 1, &type));
    assert(s.hits == 1 && s.hit_bytes == bytes && s.mismatch == 2 && s.excluded == 1);
    assert(il_offer(&s, &total, a, bytes, 2, 4739));
    assert(!il_tick(&s, &total, limit, 7728));
    assert(il_take(&s, &total, bytes, 4, 1, &type) == a);
    assert(il_offer(&s, &total, b, bytes, 31, 8000));
    assert(il_tick(&s, &total, 0, 8001) == b); // pressure
    assert(!il_tick(&s, &total, 0, 8002));
    assert(total == 16 * mib && s.trimmed == 1);
    assert(!il_tick(&s, &total, 448 * mib, 8003));
    assert(il_offer(&s, &total, a, IL_MAX, 2, 8004));
    assert(il_tick(&s, &total, limit, 8005) == a); // budget dropped
    assert(il_offer(&s, &total, b, bytes, 2, 8010));
    assert(!il_tick(&s, &total, limit, 8010 + IL_AGE - 1));
    assert(il_tick(&s, &total, limit, 8010 + IL_AGE) == b);
    assert(total == 16 * mib && s.expired == 1 && s.trimmed == 2);
    // A staged allocation shares the real spare's cap from the instant
    // it is requested. The foreground always wins a race with the worker.
    il_slot w = {.limit=448*mib};
    assert(!il_first_window(299,0,0,5200));
    assert(!il_first_window(300,1,0,5200));
    assert(!il_first_window(300,0,1,5200));
    assert(!il_first_window(300,0,0,4607));
    assert(il_first_window(300,0,0,4608));
    assert(il_first_window(1350,0,0,5200));
    assert(!il_first_window(IL_FIRST_LAST+1,0,0,5200));
    assert(!il_first_start(&w, total, 4607));
    assert(!il_first_start(&w, w.limit+1, 6000));
    assert(!il_first_start(&w, w.limit-bytes+1, 6000));
    assert(il_first_start(&w, total, 4608));
    assert(!il_first_start(&w, total, 4608));
    assert(w.pending==bytes && il_combined_cap(&w, 256*mib)==w.limit-bytes);
    assert(!il_offer(&w, &total, b, bytes, 2, 301));
    assert(il_first_finish(&w, &total, a, 2, 302, 0));
    assert(w.staged && !w.pending && total==16*mib+bytes);
    assert(il_take(&w, &total, bytes, 4, 1, &type)==a);
    assert(w.staged_hits==1 && !w.staged && type==2 && total==16*mib);
    assert(!il_first_start(&w, total, 6000));
    assert(il_offer(&w, &total, b, bytes, 2, 501));
    assert(il_take(&w, &total, bytes, 4, 1, &type)==b && w.staged_hits==1);
    w=(il_slot){.limit=448*mib};
    assert(il_first_start(&w, total, 6000));
    assert(!il_take(&w, &total, bytes, 4, 1, &type));
    assert(!il_first_finish(&w, &total, a, 2, 302, 0));
    assert(!w.mem && !w.pending && total==16*mib);
    w=(il_slot){.limit=448*mib};
    assert(il_first_start(&w, total, 6000));
    assert(!il_tick(&w, &total, 0, 302));
    assert(!il_combined_cap(&w, 256*mib));
    assert(!il_tick(&w, &total, 448*mib, 303));
    assert(!il_first_finish(&w, &total, a, 2, 304, 0)); // pressure latched
    assert(!w.mem && !w.pending && total==16*mib);
    w=(il_slot){.limit=448*mib};
    assert(il_first_start(&w, total, 6000));
    assert(!il_first_finish(&w, &total, VK_NULL_HANDLE, 2, 304, 0));
    assert(!w.mem && !w.pending && total==16*mib);
    puts("large image spare: retirement, two 290 MiB transfers, TTL and memory limits passed");
    return 0;
}
