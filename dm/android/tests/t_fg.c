// Synthetic Vulkan test. Verifies an actual in-between image, not just a
// successful dispatch, with odd extents and a whole-scene discontinuity.
#include <vulkan/vulkan.h>
#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include "fg_clock.h"

static VkPhysicalDevice g_pd;
static VkDevice g_dev;
static uint32_t g_qf;
static VkCommandBuffer g_cb;
static VkQueue queue;
static VkCommandPool pool;
static uint32_t vkb_mem_type(uint32_t bits, VkMemoryPropertyFlags flags) {
    VkPhysicalDeviceMemoryProperties p; vkGetPhysicalDeviceMemoryProperties(g_pd,&p);
    for (uint32_t i=0;i<p.memoryTypeCount;i++)
        if ((bits&(1u<<i)) && (p.memoryTypes[i].propertyFlags & flags)==flags) return i;
    return UINT32_MAX;
}
#include "gfx_vk_fg.inc"
#define OK(call) do { VkResult result=(call); if (result!=VK_SUCCESS) { fprintf(stderr,"%s failed (%d)\n",#call,result); abort(); } } while(0)

#include "fg_load.h"
static unsigned gpu_reads;
static double fake_gpu;
static double gpu_sample(void) { gpu_reads++; return fake_gpu; }

// Replay IDs are independent of presentation serials. The last eight
// frames in this fake backend are still in flight at a decision.
static uint64_t tag_first, tag_ready;
static unsigned tag_reads;
static double tagged_ms(uint64_t tag) {
    assert(tag>=tag_first && tag<tag_first+FG_LOAD_WINDOW-1);
    ++tag_reads;
    return tag<tag_ready ? fake_gpu : -1;
}
static int tagged_window(fg_load *l, uint64_t dt, double ms, unsigned ready, int duplicate) {
    fake_gpu=ms;
    tag_reads=0;
    tag_first=1000+l->serial+1+l->settle;
    tag_ready=tag_first+ready;
    unsigned intervals=l->settle+FG_LOAD_WINDOW;
    for (unsigned i=0;i<intervals;i++) {
        uint64_t tag=1000+l->serial+1;
        if (duplicate && i==intervals-1) --tag;
        if (!l->hold) ++l->pairs;
        fg_load_tick_source(l,1,l->serial+1,l->last+dt,tag,tagged_ms,NULL,1);
    }
    assert(tag_reads==(duplicate ? 0 : FG_LOAD_WINDOW-1));
    assert(l->gpu_samples==(duplicate ? 0 : ready));
    return l->hold;
}
static void tagged_load(void) {
    fg_load l={0};
    assert(!fg_load_tick_source(&l,1,1,1000000000,1001,tagged_ms,NULL,1));
    assert(!tagged_window(&l,39000000,32,8,0));
    assert(tagged_window(&l,39000000,32,8,0));
    assert(l.settle==2 && l.trial_gpu==32);
    assert(tagged_window(&l,34000000,20,8,0));
    assert(l.gpu_ms==20 && l.ready==1);
    assert(!tagged_window(&l,34000000,21,8,0));
    assert(!strcmp(l.reason,"headroom"));
    assert(!tagged_window(&l,34000000,32,7,0) && l.gpu_ms<0);
    assert(!tagged_window(&l,34000000,32,8,1) && l.gpu_ms<0);
    l=(fg_load){0};
    assert(!fg_load_tick_source(&l,1,1,1000000000,1001,tagged_ms,NULL,1));
    assert(!tagged_window(&l,39000000,32,8,0));
    assert(tagged_window(&l,39000000,32,8,0));
    assert(!tagged_window(&l,34000000,20,0,0));
    assert(!strcmp(l.reason,"no_sample") && !l.recent.failed_at);
    puts("PASS: adaptive FG uses completed, mode-local replay tags and fails open on sparse samples");
}
static int tick(fg_load *l, uint64_t step, int generated) {
    if (generated) l->pairs++;
    return fg_load_tick(l,1,l->serial+1,l->last+step,gpu_sample);
}
static int run_window(fg_load *l, uint64_t step, double ms, int generated) {
    fake_gpu=ms;
    unsigned before=gpu_reads;
    int held=l->hold;
    unsigned extra=l->settle;
    // These two intervals must not contribute to the estimate.
    for (unsigned i=0;i<extra;i++) {
        int h=tick(l,82000000,generated);
        assert(h==held && !l->n && !l->pairs && !l->reason);
    }
    for (unsigned i=0;i<FG_LOAD_WINDOW;i++) {
        int h=tick(l,step,generated);
        if (i+1<FG_LOAD_WINDOW) assert(h==held && !l->reason);
    }
    assert(gpu_reads==before+1);
    return l->hold;
}
static void trial(fg_load *l) {
    assert(!run_window(l,38000000,30,1));
    assert(run_window(l,40000000,31,1));
    assert(l->baseline_ms==39.0 && l->mean_ms==40.0 && l->settle==2);
    assert(l->reason && !strcmp(l->reason,"trial"));
}
static void rearm(fg_load *l) {
    assert(l->bypass);
    for (int i=0;i<2;i++) assert(!run_window(l,33333333,25,1) && l->bypass);
    assert(!run_window(l,33333333,25,1) && !l->bypass);
    assert(l->reason && !strcmp(l->reason,"rearmed"));
}

static double gpu_outlier(uint64_t tag) { return tag==1002 ? 190.0 : 29.0; }
static void overload(void) {
    // A Y700 trace reached 50.01 ms/source and 42.19 ms/GPU, then
    // 43.72/32.29 with interpolation paused. A partial improvement
    // warrants a second sample, not a permanent switch to originals.
    fg_load l={0};
    assert(!fg_load_tick_source(&l,1,1,1000000000,1001,tagged_ms,NULL,1));
    assert(tagged_window(&l,50010000,42.19,15,0));
    assert(!strcmp(l.reason,"overload") && l.source_over24==16 && l.gpu_over30==15);
    assert(tagged_window(&l,43720000,32.29,15,0));
    assert(!strcmp(l.reason,"relief") && l.relief_windows==1);
    assert(tagged_window(&l,42800000,33.0,15,0));
    assert(!tagged_window(&l,42800000,33.0,15,0));
    assert(!strcmp(l.reason,"relief_limit") && l.relief_windows==2 && l.bypass);
    assert(!tagged_window(&l,50010000,42.19,15,0));
    rearm(&l);
    assert(tagged_window(&l,50010000,42.19,8,0));
    assert(!tagged_window(&l,49600000,30.0,8,0)); // GPU relief alone
    assert(l.recent.failed_at && !strcmp(l.reason,"no_gain"));
    rearm(&l);
    assert(!tagged_window(&l,50010000,42.19,8,0));
    assert(!tagged_window(&l,50010000,42.19,8,0));
    assert(!strcmp(l.reason,"repeat_load"));

    l=(fg_load){.serial=1,.last=1000000000};
    assert(!tagged_window(&l,50010000,42.19,7,0)); // incomplete timestamps
    assert(!tagged_window(&l,50010000,42.19,8,1)); // duplicate timestamp
    assert(!tagged_window(&l,50010000,22,15,0));   // CPU alone
    assert(!tagged_window(&l,33333333,42.19,15,0)); // source on time
    assert(tagged_window(&l,50010000,42.19,15,0));
    assert(!tagged_window(&l,43000000,41,15,0)); // source relief alone
    assert(l.bypass && !strcmp(l.reason,"no_gain"));

    // A single GPU spike, a disabled recovery path or too few actual
    // generated pairs must not start the early trial.
    for (unsigned test=0; test<3; ++test) {
        l=(fg_load){.serial=1,.last=1000000000};
        tag_first=1002; tag_ready=1017; fake_gpu=42.19;
        for (unsigned i=0; i<FG_LOAD_WINDOW; ++i) {
            if (test!=2 || i<3) ++l.pairs;
            assert(!fg_load_tick_source(&l,1,l.serial+1,l.last+50010000,1002+i,
                                         test==0 ? gpu_outlier : tagged_ms,NULL,test!=1));
        }
        assert(l.gpu_ms>36.5 && l.gpu_over30==(test==0 ? 1u : 15u));
    }
    puts("PASS: bounded FG overload probe, paired relief, cooldown and outlier rejection");
}

static void adaptive(void) {
    assert(fg_load_eligible(30,8333333) && fg_load_eligible(30,16666667));
    assert(fg_load_eligible(30,11111111) && fg_load_eligible(30,0));
    assert(!fg_load_eligible(30,20000000) && !fg_load_eligible(30,13333333));
    assert(!fg_load_eligible(24,8333333) && !fg_load_eligible(0,8333333));
    fg_load l={0};
    assert(!fg_load_tick(&l,1,1,1000000000,gpu_sample));
    for (int i=0;i<3;i++) assert(!run_window(&l,33333333,31,1)); // on time
    for (int i=0;i<3;i++) assert(!run_window(&l,39000000,18,1)); // CPU bound
    for (int i=0;i<3;i++) assert(!run_window(&l,39000000,-1,1)); // no timestamps
    for (int i=0;i<3;i++) assert(!run_window(&l,39000000,33,0)); // no pairs
    fake_gpu=33;
    for (int i=0;i<32;i++)
        assert(!tick(&l,i%16==0 ? 90000000 : 33333333,1));
    assert(l.mean_ms<33.34 && !l.slow);
    assert(!run_window(&l,38000000,30,1));
    assert(!run_window(&l,33333333,29,1)); // transient pressure

    // A heavy scene where disabling interpolation does not help.
    trial(&l);
    assert(!run_window(&l,40000000,32,0));
    assert(l.bypass && l.reason && !strcmp(l.reason,"no_gain"));
    assert(l.mean_ms==40.0 && l.baseline_ms==39.0 && l.gpu_ms==32.0);
    for (int i=0;i<40;i++) assert(!run_window(&l,39000000,31,1) && l.bypass);
    assert(!run_window(&l,33333333,22,1) && l.bypass);
    assert(!run_window(&l,33333333,22,1) && l.bypass);
    assert(!run_window(&l,39000000,30,1) && !l.ready);
    assert(!tick(&l,105000000,1) && l.bypass);
    rearm(&l);

    // Similar load returns after a short recovery. Keep interpolation
    // running instead of paying for another unhelpful hold and reset.
    assert(!run_window(&l,38000000,30,1));
    assert(!run_window(&l,40000000,31,1));
    assert(l.reason && !strcmp(l.reason,"repeat_load") && !l.settle && !l.bypass);
    for (int i=0;i<4;i++) assert(!run_window(&l,39000000,30,1) && !l.reason);
    // A new GPU-bound episode overrides the recent result immediately.
    assert(!run_window(&l,38000000,34,1));
    assert(run_window(&l,40000000,35,1));
    assert(l.reason && !strcmp(l.reason,"trial") && !l.recent.failed_at);
    assert(!run_window(&l,39500000,33,0));
    assert(l.recent.failed_at && l.bypass);
    rearm(&l);
    // Age out history on the monotonic clock, even across a gap.
    assert(!fg_load_tick(&l,1,l.serial+1,l.last+90000000000ull,gpu_sample));

    // Real improvement, source recovered at 33.3 ms with the GPU at
    // 29 ms: generation resumes after two such windows (1.9.8; before,
    // the gain over 4 ms preserved the hold until the stricter cool
    // test passed, 10-15 s of originals alone on the Y700).
    trial(&l);
    assert(run_window(&l,33333333,29,0));
    assert(!run_window(&l,33333333,29,0));
    assert(l.bypass && l.reason && !strcmp(l.reason,"gpu_recovered"));
    assert(l.holds && l.resumes && l.hold_windows==2);
    rearm(&l);
    // The old test, kept by DM_VK_FG_HOLD_RELAX=0 (no_relax): the same
    // windows hold, and only two cool windows resume.
    l.no_relax=1;
    trial(&l);
    for (int i=0;i<12;i++) assert(run_window(&l,33333333,29,0));
    assert(run_window(&l,33333333,25,0));
    assert(run_window(&l,33333333,29,0));
    assert(run_window(&l,33333333,25,0));
    assert(!run_window(&l,33333333,25,0));
    assert(l.bypass && l.reason && !strcmp(l.reason,"headroom"));
    l.no_relax=0;
    rearm(&l);
    // A hold that keeps helping but never recovers is capped (1.9.8):
    // source 34.8 ms, GPU 32 ms, gain over 4 ms. It says hold_wait on
    // the way and resumes at the cap, counted.
    trial(&l);
    for (int i=0;i<FG_HOLD_CAP-1;i++) assert(run_window(&l,34800000,32,0));
    assert(!run_window(&l,34800000,32,0));
    assert(l.bypass && l.reason && !strcmp(l.reason,"hold_cap") && l.caps==1);
    rearm(&l);
    trial(&l);
    assert(run_window(&l,34000000,30,0));
    assert(!run_window(&l,36500000,30,0)); // gained time but still far from 30
    assert(l.reason && !strcmp(l.reason,"no_gain") && !l.recent.failed_at);
    rearm(&l);

    assert(!run_window(&l,36000000,30,1));
    assert(run_window(&l,36000000,30,1));
    assert(!run_window(&l,34500000,29,0)); // gain below 2 ms
    assert(l.reason && !strcmp(l.reason,"no_gain") && l.recent.failed_at);
    rearm(&l);
    assert(!run_window(&l,36000000,30,1));
    assert(!run_window(&l,36000000,30,1));
    assert(l.reason && !strcmp(l.reason,"repeat_load"));
    // Reset on a changed cap even when a trial was suppressed.
    assert(!fg_load_tick(&l,0,l.serial+1,l.last+33333333,gpu_sample));
    assert(!l.recent.failed_at && !l.hold);
    assert(!tick(&l,33333333,0));
    trial(&l);
    assert(!run_window(&l,33333333,-1,0));
    assert(l.reason && !strcmp(l.reason,"no_sample") && !l.recent.failed_at);
    rearm(&l);
    trial(&l);
    assert(!fg_load_tick(&l,1,l.serial+2,l.last+33333333,gpu_sample));
    assert(l.reason && !strcmp(l.reason,"discontinuity") && l.bypass);
    rearm(&l);
    trial(&l);
    assert(!tick(&l,200000000,0) && l.bypass); // interrupted trial
    l=(fg_load){0}; // foreground / FG switch reseeds all state
    assert(!tick(&l,33333333,0) && !l.bypass && !l.n);
    trial(&l);
    assert(!fg_load_tick(&l,1,l.serial+1,l.last-1,gpu_sample)); // clock reset
    assert(!l.bypass && l.reason && !strcmp(l.reason,"clock_reset"));
    trial(&l);
    assert(!fg_load_tick(&l,0,l.serial+1,l.last+33333333,gpu_sample)); // changed cap
    assert(!l.last && !l.pairs && !l.hold && !l.bypass);
    assert(l.reason && !strcmp(l.reason,"ineligible"));
    puts("PASS: repeated FG pressure, expiry and stronger GPU pressure");
    puts("PASS: adaptive interpolation load, measured gain, bypass, recovery, pause and rate changes");
}

static void timing(void) {
    _Atomic unsigned mode=0;
    assert(fg_select(&mode,-1)==0 && fg_select(&mode,0)==0);
    assert(fg_select(&mode,1)==1 && fg_select(&mode,-1)==1);
    assert(fg_select(&mode,1)==1 && fg_select(&mode,2)==1);
    assert(fg_select(&mode,0)==2 && fg_select(&mode,1)==3);
    assert(fg_select(&mode,-1)==3); // still enabled, different history
    fg_clock c={0}; uint64_t t=1000000000;
    for (unsigned i=1;i<=5;i++) {
        t+=33333334;
        uint64_t gap=fg_interval(&c,i,t,t+5000000,16666667);
        assert(gap==(i>=3 ? 16666667u : 0u));
    }
    assert(!fg_interval(&c,7,t+=33333334,0,0)); // missed a frame
    assert(!fg_interval(&c,8,t+=200000000,0,0)); // pause
    for (unsigned i=9;i<19;i++) assert(!fg_interval(&c,i,t+=16666667,0,0)); // native 60
    for (unsigned i=19;i<29;i++) assert(!fg_interval(&c,i,t+=33333334,0,33333334)); // 30 Hz panel
    for (unsigned i=29;i<36;i++) {
        t+=33333334;
        uint64_t gap=fg_interval(&c,i,t,0,0);
        if (i>=32) assert(gap==16666667);
    }
    const uint64_t half=16666667;
    fg_slot early=fg_plan(t,t+20000000,half);
    assert(early.acquire==t && early.target==t+20000000+half);
    assert(!fg_overdue(early,t+26000000,half,1)); // 25 ms from acquire was too early
    assert(fg_overdue(early,early.target,half,1));
    assert(!fg_overdue(early,early.target+half-1,half,0));
    assert(fg_overdue(early,early.target+half,half,0));
    fg_slot host=fg_plan(t,0,half);
    assert(host.acquire==t+half && host.target==host.acquire);
    assert(!fg_overdue(host,t+half-1,half,1));
    assert(fg_overdue(host,t+half,half,1));
    assert(fg_plan(t,t-half,half).acquire==t+half); // expired target
    assert(fg_plan(t,t+50000000,half).acquire==t+half); // outlier
    assert(!fg_supported(VK_FORMAT_R8G8B8A8_UNORM,4096,4096));
    assert(!fg_supported(VK_FORMAT_D32_SFLOAT,1920,1080));
    assert(fg_visible(2560,1440,(int[]){320,180,1920,1080}));
    assert(!fg_visible(2560,1440,(int[]){-1,0,1920,1080}));
    assert(!fg_visible(2560,1440,(int[]){0,361,1920,1080}));
    assert(!fg_visible(2560,1440,(int[]){0,0,0,1080}));
    assert(!fg_visible(2560,1440,(int[]){INT32_MAX,0,INT32_MAX,1080}));
    puts("PASS: frame rate gates, deadlines, frame loss and resume");
}

enum { W=149,H=99,N=W*H };
static uint32_t pattern(int x,int y) {
    uint32_t u=(uint32_t)y*0x528d59f3u+(uint32_t)x*0x179a6321u;
    u=(u^(u>>16))*0x7feb352du;
    u=(u^(u>>15))*0x846ca68bu;
    return 0xff000000u | ((u^(u>>16)) & 0xffffffu);
}
static void submit(uint32_t *data, VkBuffer io, fg_image *src, fg_image *dst, int step, int left, int top, int flip) {
    int w=(int)fg.w, h=(int)fg.h, crop[4]={left,top,w,h};
    for (int y=0;y<H;y++) for (int x=0;x<W;x++)
        data[y*W+x]=step<2 ? pattern(x-step*4,y) : (step==2 ? 0xff0000ff : 0xffff0000);
    OK(vkResetCommandBuffer(g_cb,0));
    VkCommandBufferBeginInfo start={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    OK(vkBeginCommandBuffer(g_cb,&start));
    VkBufferImageCopy copy={.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1},.imageExtent={W,H,1}};
    fg_barrier(src,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
    vkCmdCopyBufferToImage(g_cb,io,src->img,VK_IMAGE_LAYOUT_GENERAL,1,&copy);
    fg_barrier(src,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    if (fg_prefix) {
        OK(vkEndCommandBuffer(g_cb));
        VkSubmitInfo upload={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&g_cb};
        OK(vkQueueSubmit(queue,1,&upload,VK_NULL_HANDLE)); OK(vkQueueWaitIdle(queue));
        OK(vkResetCommandBuffer(g_cb,0)); OK(vkBeginCommandBuffer(g_cb,&start));
    }
    int generated=fg_record(src->img,W,H,crop,flip);
    assert(crop[0]==(generated ? 0 : left) && crop[1]==(generated ? 0 : top));
    assert(generated==(step!=0 && step!=4));
    fg_barrier(dst,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_WRITE_BIT);
    VkImageBlit bl={.srcSubresource=copy.imageSubresource,.dstSubresource=copy.imageSubresource,
        .srcOffsets={{crop[0],crop[1]+(flip?h:0),0},{crop[0]+w,crop[1]+(flip?0:h),1}},
        .dstOffsets={{0,0,0},{w,h,1}}};
    vkCmdBlitImage(g_cb,generated ? fg.mid.img : src->img,VK_IMAGE_LAYOUT_GENERAL,dst->img,VK_IMAGE_LAYOUT_GENERAL,1,&bl,VK_FILTER_LINEAR);
    fg_barrier(dst,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_ACCESS_TRANSFER_READ_BIT);
    copy.imageExtent.width=fg.w; copy.imageExtent.height=fg.h;
    copy.bufferOffset=N*4;
    vkCmdCopyImageToBuffer(g_cb,dst->img,VK_IMAGE_LAYOUT_GENERAL,io,1,&copy);
    copy.bufferOffset=N*8;
    vkCmdCopyImageToBuffer(g_cb,fg.history[fg.index].img,VK_IMAGE_LAYOUT_GENERAL,io,1,&copy);
    VkMemoryBarrier read={.sType=VK_STRUCTURE_TYPE_MEMORY_BARRIER,.srcAccessMask=VK_ACCESS_TRANSFER_WRITE_BIT,.dstAccessMask=VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(g_cb,VK_PIPELINE_STAGE_TRANSFER_BIT,VK_PIPELINE_STAGE_HOST_BIT,0,1,&read,0,NULL,0,NULL);
    OK(vkEndCommandBuffer(g_cb));
    VkSubmitInfo si={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&g_cb};
    assert(fg_split==(generated && fg_prefix!=VK_NULL_HANDLE));
    VkFence capture=VK_NULL_HANDLE;
    if (fg_split) {
        VkFenceCreateInfo fc={.sType=VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        OK(vkCreateFence(g_dev,&fc,NULL,&capture));
        VkSubmitInfo prefix={.sType=VK_STRUCTURE_TYPE_SUBMIT_INFO,.commandBufferCount=1,.pCommandBuffers=&fg_prefix};
        OK(vkQueueSubmit(queue,1,&prefix,capture));
    }
    OK(vkQueueSubmit(queue,1,&si,VK_NULL_HANDLE));
    if (capture) {
        OK(vkWaitForFences(g_dev,1,&capture,1,UINT64_MAX));
        vkDestroyFence(g_dev,capture,NULL);
    }
    OK(vkQueueWaitIdle(queue));
    unsigned pending=fg.time_pending, previous=fg.time_count;
    if (fg.times && step==1 && fg.pairs==1) assert(pending);
    fg_collect_times();
    assert(!fg.time_pending && fg.time_count==previous+pending);
    fg_collect_times();
    assert(fg.time_count==previous+pending);
    for (int y=0;y<h;y++) {
        // The real image queued for the following present is unchanged.
        assert(!memcmp(data+(top+y)*W+left,data+N*2+y*w,(size_t)w*4));
        if (step==0 || step>=3)
            assert(!memcmp(data+(top+(flip ? h-1-y : y))*W+left,data+N+y*w,(size_t)w*4));
    }
    if (step==1) {
        int hits=0,total=0;
        for (int y=16;y<h-16;y++) for (int x=16;x<w-16;x++) {
            uint32_t ref=pattern(left+x-2,top+(flip ? h-1-y : y)), actual=data[N+y*w+x];
            int good=1;
            for (int i=0;i<3;i++) {
                int d=(int)((ref>>(8*i))&255)-(int)((actual>>(8*i))&255);
                if (abs(d)>2) good=0;
            }
            hits+=good; total++;
        }
        printf("4 pixel translation, correct midpoint %d of %d\n",hits,total);
        assert(hits*10>total*9);
    }
}
static void scenario(VkFormat fmt,VkBuffer io,uint32_t *data) {
    assert(fg_setup(fmt,W,H));
    assert(fg.compact == (fmt == VK_FORMAT_R8G8B8A8_UNORM));
    fg_image a={0},b={0};
    assert(fg_make_image(&a,fmt,0) && fg_make_image(&b,fmt,0));
    for (int i=0;i<6;i++) {
        if (i==4) fg.valid=0;
        submit(data,io,&a,&b,i,0,0,0);
    }
    // Disable after the last submission drains, then enable with no old
    // pair. The first frame seeds the new history, the second interpolates.
    fg_gpu_down();
    assert(!fg.valid && !fg.mid.img && !fg.history[0].img && !fg.history[1].img);
    assert(fg_setup(fmt,W,H));
    submit(data,io,&a,&b,0,0,0,0);
    submit(data,io,&a,&b,1,0,0,0);
    // Retain full-size source and destination, but copy and interpolate just
    // an odd, offset rectangle. Every move or flip must reseed both formats.
    fg_gpu_down();
    assert(fg_setup(fmt,117,77));
    for (int n=0; n<3; ++n) {
        int x=n==0 ? 3 : 13, y=n==0 ? 11 : 5;
        submit(data,io,&a,&b,0,x,y,n==2);
        submit(data,io,&a,&b,1,x,y,n==2);
    }
    puts("PASS: cropped original and midpoint, moved origin, bottom-up flip");
    fg_image_free(&a); fg_image_free(&b);
    fg_gpu_down(); fg_gpu_down();
    if (fmt == VK_FORMAT_R8G8B8A8_UNORM) {
        assert(fg_setup_format(fmt,W,H,0) && !fg.compact);
        fg_gpu_down();
    }
}
int main(void) {
    timing();
    adaptive();
    tagged_load();
    overload();
    VkApplicationInfo app={.sType=VK_STRUCTURE_TYPE_APPLICATION_INFO,.apiVersion=VK_API_VERSION_1_1};
    VkInstanceCreateInfo ci={.sType=VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,.pApplicationInfo=&app};
    VkInstance inst;
    OK(vkCreateInstance(&ci,NULL,&inst));
    uint32_t count=1;
    VkResult r=vkEnumeratePhysicalDevices(inst,&count,&g_pd);
    assert((r==VK_SUCCESS || r==VK_INCOMPLETE) && count && g_pd);
    VkQueueFamilyProperties props[32]; count=32;
    vkGetPhysicalDeviceQueueFamilyProperties(g_pd,&count,props);
    for (g_qf=0;g_qf<count;g_qf++) if (props[g_qf].queueFlags&VK_QUEUE_COMPUTE_BIT) break;
    assert(g_qf<count);
    float priority=1;
    VkDeviceQueueCreateInfo q={.sType=VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,.queueFamilyIndex=g_qf,.queueCount=1,.pQueuePriorities=&priority};
    VkDeviceCreateInfo d={.sType=VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,.queueCreateInfoCount=1,.pQueueCreateInfos=&q};
    OK(vkCreateDevice(g_pd,&d,NULL,&g_dev)); vkGetDeviceQueue(g_dev,g_qf,0,&queue);
    VkCommandPoolCreateInfo p={.sType=VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,.queueFamilyIndex=g_qf,.flags=VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    OK(vkCreateCommandPool(g_dev,&p,NULL,&pool));
    VkCommandBufferAllocateInfo cb={.sType=VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,.commandPool=pool,.commandBufferCount=1,.level=VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    OK(vkAllocateCommandBuffers(g_dev,&cb,&g_cb));
    if (getenv("TEST_FG_SPLIT")) { OK(vkAllocateCommandBuffers(g_dev,&cb,&fg_prefix)); }
    VkBufferCreateInfo b={.sType=VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,.size=N*12,.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT|VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VkBuffer io;
    OK(vkCreateBuffer(g_dev,&b,NULL,&io));
    VkMemoryRequirements req; vkGetBufferMemoryRequirements(g_dev,io,&req);
    uint32_t mt=vkb_mem_type(req.memoryTypeBits,VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT|VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    assert(mt!=UINT32_MAX);
    VkMemoryAllocateInfo m={.sType=VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,.allocationSize=req.size,.memoryTypeIndex=mt};
    VkDeviceMemory mem;
    OK(vkAllocateMemory(g_dev,&m,NULL,&mem)); OK(vkBindBufferMemory(g_dev,io,mem,0));
    void *data;
    OK(vkMapMemory(g_dev,mem,0,VK_WHOLE_SIZE,0,&data));
    scenario(VK_FORMAT_R8G8B8A8_UNORM,io,data);
    scenario(VK_FORMAT_R8G8B8A8_SRGB,io,data);
    vkUnmapMemory(g_dev,mem);
    vkDestroyBuffer(g_dev,io,NULL); vkFreeMemory(g_dev,mem,NULL);
    vkDestroyCommandPool(g_dev,pool,NULL); vkDestroyDevice(g_dev,NULL); vkDestroyInstance(inst,NULL);
    puts("PASS: Vulkan motion interpolation, scene cut, history reset, unchanged real image, UNORM and sRGB");
    return 0;
}
