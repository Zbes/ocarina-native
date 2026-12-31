#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../texture_scene.h"

static void check_priority_arrays(void) {
    const size_t layer=4116u<<10, bytes=8*layer;
    assert(2*layer>(8u<<20) && 2*layer<SCENE_WIDE_SLOT);
    assert(scene_priority_shape(bytes,layer,8,1));
    assert(scene_priority_shape(48u<<20,6u<<20,8,1));
    assert(scene_priority_shape(24u<<20,3u<<20,8,1));
    assert(!scene_priority_shape(bytes-1,layer,8,1));
    assert(!scene_priority_shape(bytes,layer,7,1));
    assert(!scene_priority_shape(7*layer,layer,7,1));
    assert(!scene_priority_shape(bytes,layer,8,2));
    assert(!scene_priority_shape(bytes,layer,8,0));
    assert(!scene_priority_shape(24u<<20,2u<<20,12,1));
    assert(!scene_priority_shape(8*((6u<<20)+1),(6u<<20)+1,8,1));
    assert(!scene_priority_shape(33*layer,layer,33,1));
    assert(!scene_priority_shape(bytes,UINT64_MAX,8,1));
    assert(!scene_priority_shape(bytes,0,8,1));
    assert(!scene_priority_shape(bytes,layer,UINT32_MAX,1));
    for (unsigned mib=2048;mib<=3072;mib+=64) {
        size_t target=scene_priority_prefix(bytes,layer,8,1,mib,1,0,0,6,1);
        assert(target==2*layer);
        assert(scene_file_span(target-1,target,bytes,layer)==layer);
        assert(!scene_file_span(layer-1,target,bytes,layer));
        assert(scene_file_span(target,target,bytes,layer)==target);
        assert(scene_layer_fit(bytes,layer,8,8u<<20,target)==layer);
        assert(scene_layer_fit(bytes,layer,8,SCENE_WIDE_SLOT,target-1)==layer);
        assert(scene_layer_fit(bytes,layer,8,SCENE_WIDE_SLOT,target)==target);
    }
    assert(scene_priority_prefix(48u<<20,6u<<20,8,1,2100,1,0,2,4,1)==SCENE_WIDE_SLOT);
    // The history loader ages 6 to 5 before the first new demand.
    assert(scene_priority_prefix(bytes,layer,8,1,2200,1,0,0,5,1)==2*layer);
    assert(!scene_priority_prefix(bytes,layer,8,1,2200,1,0,0,4,1));
    assert(scene_priority_prefix(bytes,layer,8,1,2200,1,0,1,4,1)==2*layer);
    assert(!scene_priority_prefix(bytes,layer,8,1,2200,1,0,6,3,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,3000,1,0,-1,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,3000,1,0,6,12,0));
    assert(!scene_priority_prefix(bytes,layer,8,1,2047,1,0,6,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,0,1,0,6,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,4096,0,0,6,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,4096,1,1,6,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,1,4096,1,2,6,12,1));
    assert(!scene_priority_prefix(bytes,layer,8,2,4096,1,0,6,12,1));
    puts("PASS: costly single-level array priority, whole padded layers, low RAM and stale feedback");
}

int main(void) {
    check_priority_arrays();
    // One actual mip, packed or ordinary colour. Never manufacture a
    // smaller mip by reading beyond the padded layer or backing piece.
    assert(scene_single_rank(32u<<10,256,256,1,4,4,8)==1);
    assert(scene_single_rank(256u<<10,512,512,1,4,4,16)==2);
    assert(scene_single_rank(512u<<10,512,512,1,1,1,2)==3);
    assert(scene_single_rank(2u<<20,1024,512,1,1,1,4)==6);
    assert(scene_single_rank(1u<<20,512,512,4,4,4,16)==3);
    assert(!scene_single_rank(32u<<10,512,256,1,4,4,8));
    assert(!scene_single_rank(32u<<10,32,32,1,1,1,2));
    assert(!scene_single_rank(32u<<10,256,256,1,0,4,8));
    assert(!scene_single_rank(32u<<10,256,256,0,4,4,8));
    assert(scene_single_prefix(12u<<20,3u<<20,4)==(3u<<20));
    assert(!scene_single_prefix(12u<<20,3u<<20,3));
    assert(!scene_single_prefix(8u<<20,2u<<20,4));
    assert(!scene_single_prefix(14u<<20,7u<<20,2));
    assert(!scene_single_prefix(24u<<20,3u<<20,8));
    assert(!scene_single_prefix(12u<<20,UINT64_MAX,4));
    puts("PASS: single-level block and colour preparation, layer size and admission bounds");
    for (unsigned mask=0;mask<32;++mask) {
        int result=scene_source(mask&1,mask&2,mask&4,mask&8,mask&16);
        if (mask&2) assert(result==SCENE_SKIP);
        else if (!(mask&12)) assert(result==SCENE_ORDINARY);
        else if (!(mask&1) || !(mask&24)) assert(result==SCENE_SKIP);
        else assert(result==SCENE_FILE_ONLY);
    }
    puts("PASS: large storage views require file backing and non-sparse layout");
    scene_window w={0};
    assert(!scene_tick(&w,1,1,0,0,0,0));
    assert(scene_tick(&w,2,90,4,0,0,0));
    assert(scene_tick(&w,13,2500,0,0,0,0));
    assert(!scene_tick(&w,14,2500,0,0,0,0));
    assert(!scene_tick(&w,15,2000,5,4,5000,0));
    for (unsigned f=16;f<61;f++) assert(scene_tick(&w,f,2200,17,1,0,0));
    assert(!scene_tick(&w,61,2200,50,1,0,0));
    assert(!scene_tick(&w,105,2200,20,1,0,0));
    assert(scene_tick(&w,106,2200,0,0,8u<<20,0));
    assert(!scene_tick(&w,107,2200,200,64,0,1));
    assert(w.starts==3 && w.frames==48);
    size_t layer=657920;
    assert(scene_wave_extent(12*layer-1,90*layer,layer)==11*layer);
    assert(scene_wave_extent(UINT64_MAX,90*layer,layer)==90*layer);
    assert(!scene_wave_extent(12*layer,90*layer+1,layer));
    assert(!scene_wave_extent(12*layer,90*layer,0));
    assert(scene_wave_fit(90*layer,6*layer,12*layer,8u<<20,90,6));
    assert(!scene_wave_fit(90*layer,6*layer,12*layer-1,8u<<20,90,6));
    assert(!scene_wave_fit(90*layer,6*layer,12*layer,4u<<20,90,6));
    assert(scene_wave_fit(8*4214784,4214784,2*4214784,SCENE_WIDE_SLOT,8,1));
    assert(!scene_wave_fit(8*4214784,4214784,2*4214784,8u<<20,8,1));
    assert(!scene_wave_budget(2047,1,0) && !scene_wave_budget(3200,1,1));
    assert(!scene_wave_budget(3200,0,0) && scene_wave_budget(2200,1,0)==(6u<<20));
    assert(scene_wave_budget(2816,1,0)==(12u<<20));
    assert(!scene_stream_lead(90*layer,layer,90,8u<<20,2047,0,6,6));
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,0,0,6,6)==3*layer);
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,2560,0,0,6)==3*layer);
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,4096,0,2,6)==3*layer);
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,2560,0,4,6)==6*layer);
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,4096,0,4,0)==6*layer);
    assert(scene_stream_lead(90*layer,layer,90,8u<<20,4096,0,4,4)==9*layer);
    assert(scene_stream_lead(30*layer,layer,30,8u<<20,4096,0,4,4)==12*layer);
    assert(scene_stream_lead(90*layer,layer,90,2u<<20,4096,2,6,6)==layer);
    assert(!scene_stream_lead(90*layer,layer,91,8u<<20,4096,0,6,6));
    assert(scene_stream_span(90*layer,layer,90,8u<<20,12u<<20)==12*layer);
    assert(scene_stream_span(90*layer,layer,90,6u<<20,12u<<20)==9*layer);
    assert(scene_stream_span(90*layer,layer,90,8u<<20,4u<<20)==6*layer);
    assert(scene_stream_span(90*layer,layer,90,2*layer-1,8u<<20)==layer);
    assert(!scene_stream_span(90*layer,layer,90,8u<<20,layer-1));
    assert(!scene_stream_span(90*layer,layer,91,8u<<20,8u<<20));
    assert(!scene_stream_span(90*layer,UINT64_MAX,90,8u<<20,8u<<20));
    assert(!scene_stream_span(8u<<20,1u<<20,8,8u<<20,8u<<20));
    assert(!scene_stream_span(129u<<20,1u<<20,129,8u<<20,8u<<20));
    size_t surface=4214784;
    assert(scene_stream_lead(8*surface,surface,8,8u<<20,2560,0,0,4)==surface);
    assert(!scene_stream_lead(8*surface,surface,8,8u<<20,2303,0,0,4));
    assert(!scene_stream_lead(8*surface,surface,8,8u<<20,2560,1,0,4));
    assert(!scene_stream_lead(8*surface,surface,8,4u<<20,2560,0,0,4));
    assert(!scene_stream_lead(8*5046272u,5046272,8,8u<<20,2560,0,0,4));
    assert(scene_stream_lead(8*surface,surface,8,8u<<20,4096,0,-2,4)==surface);
    assert(scene_stream_lead(8*surface,surface,8,8u<<20,4096,0,0,4)==surface);
    assert(scene_stream_span(8*surface,surface,8,8u<<20,8u<<20)==surface);
    assert(!scene_stream_span(8*surface,surface,8,4u<<20,8u<<20));
    assert(scene_stream_span(8*5046272u,5046272,8,SIZE_MAX,SIZE_MAX)==5046272);
    // The ordinary and saver tiers retain their smaller ceilings. A high
    // memory device can now use one 4.8 MiB layer at typical live headroom.
    assert(scene_demand_lead(8*5046272u,5046272,8,8u<<20,2048,0,0,0,1,0)==5046272);
    assert(scene_demand_lead(8*surface,surface,8,8u<<20,2048,0,0,0,1,1)==surface);
    assert(!scene_demand_lead(8*5046272u,5046272,8,8u<<20,2047,0,6,6,1,1));
    assert(!scene_demand_lead(8*5046272u,5046272,8,8u<<20,2500,0,0,0,0,1));
    assert(!scene_demand_lead(8*5046272u,5046272,8,4u<<20,4096,1,6,6,1,1));
    assert(scene_demand_lead(8*5046272u,5046272,8,8u<<20,2560,0,2,4,1,1)==2*5046272u);
    assert(scene_demand_lead(8*5046272u,5046272,8,8u<<20,2560,0,2,4,1,0)==5046272);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2560,0,4,4,1,1)==(SCENE_WIDE_SLOT/layer)*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2200,0,0,6,1,0)==6*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2200,0,0,6,1,1)==6*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2200,0,0,4,1,0)==3*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2200,0,-1,6,1,0)==3*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,2200,0,0,6,0,0)==3*layer);
    assert(scene_demand_lead(90*layer,layer,90,2u<<20,2200,0,0,6,1,0)==3*layer);
    assert(scene_demand_lead(90*layer,layer,90,8u<<20,4096,0,4,6,1,0)==9*layer);
    assert(scene_layer_fit(90*layer,layer,90,SIZE_MAX,SIZE_MAX)==(SCENE_WIDE_SLOT/layer)*layer);
    assert(!scene_layer_fit(90*layer,layer,89,SCENE_WIDE_SLOT,SCENE_WIDE_SLOT));
    assert(!scene_layer_fit(8*5046272u,5046272,8,SCENE_WIDE_SLOT,5046271));
    puts("PASS: streaming spans obey physical slots, whole layers and admission budgets");
    assert(scene_file_span(3*layer-1,6*layer,90*layer,layer)==2*layer);
    assert(scene_file_span(layer-1,6*layer,90*layer,layer)==0);
    assert(scene_file_span(6*layer,6*layer,90*layer,layer)==6*layer);
    assert(scene_file_span(9,10,10,1)==0 && !scene_file_span(3,4,8,0));
    assert(scene_high_end(0,15153ull<<20) && !scene_high_end(1,15153ull<<20));
    assert(!scene_high_end(0,12ull<<30));
    assert(!scene_read_budget(4096,1,1) && !scene_read_budget(4096,1,2));
    assert(!scene_read_budget(5000,0,0) && !scene_read_budget(2047,1,0));
    assert(scene_read_budget(2048,1,0)==(4u<<20) && scene_read_budget(2303,1,0)==(4u<<20));
    assert(scene_demand_lead(12u<<20,3u<<20,4,8u<<20,2200,0,0,0,1,1)==(3u<<20));
    assert(!scene_demand_lead(12u<<20,3u<<20,4,8u<<20,2047,0,0,0,1,1));
    assert(!scene_demand_lead(12u<<20,3u<<20,4,8u<<20,2200,0,0,0,0,1));
    assert(!scene_demand_lead(12u<<20,3u<<20,4,8u<<20,2200,1,0,0,1,1));
    assert(!scene_demand_lead(12u<<20,3u<<20,5,8u<<20,2200,0,0,0,1,1));
    assert(scene_read_budget(2304,1,0)==(8u<<20));
    assert(scene_first_layer(40u<<20,5u<<20,8)==(5u<<20));
    assert(!scene_first_layer(40u<<20,5u<<20,7) && !scene_first_layer(56u<<20,7u<<20,8));
    assert(scene_first_room(2048,5u<<20,1,0) && !scene_first_room(2047,5u<<20,1,0));
    assert(!scene_first_room(4096,1u<<20,1,1) && !scene_first_room(4096,1u<<20,0,0));
    assert(scene_demand_lead(80u<<20,5u<<20,16,8u<<20,2560,0,0,0,1,0)==(5u<<20));
    assert(scene_read_budget(2816,1,0)==(16u<<20));
    assert(scene_read_budget(4096,1,0)==(32u<<20));
    assert(scene_read_range(8*surface,surface,8*surface,8u<<20,0)==(4u<<20));
    assert(!scene_read_range(8*surface,0,8*surface-1,8u<<20,0));
    assert(!scene_read_range(8*surface,0,8*surface,8u<<20,8u<<20));
    assert(!scene_read_range(8*surface,8*surface,8*surface,8u<<20,0));
    assert(!scene_read_range(8*surface,SIZE_MAX,8*surface,8u<<20,0));
    assert(scene_read_range(90*layer,0,90*layer,8u<<20,7u<<20)==(1u<<20));
    assert(scene_first_touch(1,5120,0,0,100,4096));
    assert(!scene_first_touch(1,5120,0,2,100,4096));
    assert(!scene_first_touch(1,5120,1,0,100,4096));
    assert(!scene_first_touch(1,5120,0,1,4000000,4096));
    assert(!scene_first_touch(1,4000,0,0,100,16384));
    unsigned char buf[32770]; memset(buf,0x35,sizeof(buf));
    assert(scene_touch_pages(buf+1,32768,16384)==2);
    for (unsigned i=0;i<sizeof(buf);i++) assert(buf[i]==((i==1||i==16385)?0:0x35));
    puts("PASS: transition budget, complete layer ranges and exclusive staging page touch");
}
