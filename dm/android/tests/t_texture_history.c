#define _GNU_SOURCE
#include <assert.h>
#include "../texture_history.h"

static void check_order(void) {
    up_order o={0};
    assert(!up_order_predict(&o,12,1));
    assert(!up_order_note(&o,11,1));
    assert(!up_order_note(&o,11,2));
    assert(up_order_note(&o,12,2));
    assert(up_order_note(&o,11,3));
    assert(up_order_predict(&o,12,3) && !up_order_predict(&o,11,3));
    assert(!up_order_predict(&o,12,2) && !up_order_predict(&o,12,64));
    assert(up_order_note(&o,12,4) && up_order_note(&o,11,5));
    assert(up_order_note(&o,13,6) && up_order_note(&o,11,7));
    assert(up_order_predict(&o,12,7)); // one outlier after two observations
    assert(up_order_note(&o,13,8) && up_order_note(&o,11,9));
    assert(up_order_predict(&o,13,9));
    assert(!up_order_note(&o,11+UP_ORDER_CAP,200));
    assert(!up_order_predict(&o,13,200)); // same bucket, different predecessor
}

static void check_feedback(void) {
    up_yield_table y={0};
    up_yield_record(&y,11,0,1);
    assert(!up_yield_defer(&y,11,1));
    up_yield_record(&y,11,0,2);
    assert(up_yield_defer(&y,11,31) && !up_yield_defer(&y,11,32));
    assert(!up_yield_defer(&y,11+UP_YIELD_CAP,31));
    up_yield_probe(&y,11,32);
    assert(up_yield_defer(&y,11,33));
    for (unsigned i=0;i<12;++i) up_yield_record(&y,11,0,33);
    assert(up_yield_defer(&y,11,272) && !up_yield_defer(&y,11,273));
    up_yield_record(&y,11,1,34);
    assert(!up_yield_defer(&y,11,34) && up_yield_score(&y,11)>0);
    assert(!up_yield_score(&y,11+UP_YIELD_CAP));
    up_yield_record(&y,11+UP_YIELD_CAP,0,35);
    assert(!up_yield_score(&y,11));
    up_order o={0};
    up_order_note(&o,1,4);
    up_order_note(&o,2,5);
    up_order_note(&o,1,6);
    assert(up_order_predict(&o,2,6) && !up_order_confident(&o,2,6));
    up_order_note(&o,2,7);
    up_order_note(&o,1,8);
    assert(up_order_confident(&o,2,20) && !up_order_confident(&o,2,21));
    puts("PASS: prefetch feedback, bounded retries and confirmed order");
}

static void check_priority(void) {
    up_shape_history h = {0};
    uint64_t k = up_history_key(256,256,1,42,1,9,131072,131072);
    assert(k && !up_history_score(&h,k));
    assert(!up_history_key(0,256,1,42,1,9,131072,131072));
    assert(k != up_history_key(256,256,1,43,1,9,131072,131072));
    assert(k != up_history_key(256,256,1,42,1,8,131072,131072));
    assert(k != up_history_key(256,256,1,42,1,9,147456,131072));
    assert(k != up_history_key(256,256,1,42,1,9,131072,65536));
    assert(!up_history_observe(&h,0,100000000,1));
    assert(!up_history_observe(&h,k,7999999,0));
    assert(up_history_observe(&h,k,8000000,0) && h.count==1);
    assert(up_history_score(&h,k)==4);
    assert(up_history_observe(&h,k,0,1) && h.count==1 && up_history_score(&h,k)==8);
    assert(up_history_observe(&h,k,24000000,-1) && up_history_score(&h,k)==14);
    assert(up_history_observe(&h,k,1,2) && !up_history_observe(&h,k,1,2));
    assert(up_history_score(&h,k)==UP_HISTORY_MAX);
    for (unsigned i=0;i<UP_HISTORY_QUIET-1;++i) assert(!up_history_observe(&h,k,1000000,0));
    assert(!up_history_observe(&h,k,4000000,0));
    for (unsigned i=0;i<UP_HISTORY_MAX*UP_HISTORY_QUIET;++i) {
        assert(up_history_score(&h,k)==UP_HISTORY_MAX-i/UP_HISTORY_QUIET);
        assert(up_history_observe(&h,k,1000,0)==((i+1)%UP_HISTORY_QUIET==0));
    }
    assert(!h.count && !up_history_score(&h,k));
    // Fill all four ways of each bucket. Replacement cannot evict the
    // repeatedly slow first key while a weaker entry is available.
    for (unsigned i=1;i<=UP_HISTORY_CAP;++i) assert(up_history_observe(&h,i,0,1));
    assert(h.count==UP_HISTORY_CAP);
    assert(up_history_observe(&h,1,0,1));
    for (unsigned i=1;i<=10000;++i) {
        uint64_t key = UP_HISTORY_CAP+i;
        assert(up_history_observe(&h,key,0,1));
        assert(h.count==UP_HISTORY_CAP && up_history_score(&h,key)==4);
    }
    assert(up_history_score(&h,1)==8);
}

static void check_codec(void) {
    up_shape_history h = {0};
    uint64_t id=up_history_id("title","build");
    assert(id && !up_history_id("", "build") && !up_history_id("title",NULL));
    assert(up_history_id("a","bc")!=up_history_id("ab","c"));
    uint64_t w[UP_HISTORY_WORDS] = {UP_HISTORY_V1,id,1,UP_HISTORY_BUCKETS,4};
    w[UP_HISTORY_WORDS-1] = up_history_check(w);
    assert(up_history_decode(&h,w,id) && h.count==1 && up_history_score(&h,UP_HISTORY_BUCKETS)==3);
    assert(!up_history_decode(&h,w,up_history_id("title","other")));
    assert(!up_history_decode(&h,w,up_history_id("other","build")));
    w[4]=3; // intact range, broken check word
    assert(!up_history_decode(&h,w,id));
#define REJECT() do { w[UP_HISTORY_WORDS-1]=up_history_check(w); \
    assert(!up_history_decode(&h,w,id)); } while (0)
    w[0]++; REJECT(); w[0]--;
    w[2]=UP_HISTORY_CAP+1; REJECT();
    w[2]=2; REJECT();
    w[5]=w[3]; w[6]=1; REJECT(); // duplicate
    w[2]=1; w[5]=0; w[6]=0;
    w[3]=1; REJECT(); // wrong bucket
    w[3]=0; REJECT();
    w[3]=UP_HISTORY_BUCKETS; w[4]=0; REJECT();
    w[4]=UP_HISTORY_MAX+1; REJECT();
    w[4]=UINT64_MAX; REJECT();
#undef REJECT
}

static void check_disk(void) {
    char dir[]="/tmp/ocarina-tex-history-XXXXXX", cache[128], path[UP_HISTORY_PATH];
    assert(mkdtemp(dir));
    assert(snprintf(cache,sizeof cache,"%s/cache",dir)>0);
    assert(up_history_path(path,dir,""));
    up_shape_history h={0}, readback={0};
    uint64_t id=up_history_id("title","app");
    assert(up_history_observe(&h,100,8000000,0));
    assert(up_history_observe(&h,101,2000000,1));
    assert(!up_history_save(&h,NULL,id) && !up_history_save(&h,"relative",id));
    assert(!up_history_save(&h,dir,id)); // no cache directory
    assert(!mkdir(cache,0700));
    assert(!up_history_load(&readback,dir,id));
    assert(up_history_save(&h,dir,id));
    struct stat st;
    assert(!stat(path,&st) && !(st.st_mode&077) && st.st_size==UP_HISTORY_WORDS*8);
    assert(up_history_load(&readback,dir,id) && readback.count==2);
    assert(up_history_score(&readback,100)==3 && up_history_score(&readback,101)==3);
    assert(!up_history_observe(&readback,101,200000,0) && up_history_score(&readback,101)==3);
    assert(up_history_observe(&h,101,9000000,0));
    assert(up_history_save(&h,dir,id) && up_history_load(&readback,dir,id));
    assert(up_history_score(&readback,101)==7);
    assert(!up_history_load(&readback,dir,id+1) && !readback.count);
    assert(!truncate(path,st.st_size+1) && !up_history_load(&readback,dir,id));
    assert(!truncate(path,st.st_size-1) && !up_history_load(&readback,dir,id));
    assert(!unlink(path) && !symlink("texture-history.v1",path));
    assert(!up_history_load(&readback,dir,id));
    assert(!unlink(path) && !rmdir(cache) && !rmdir(dir));
}
int main(void) {
    check_order();
    check_feedback();
    check_priority();
    check_codec();
    check_disk();
    puts("PASS: bounded texture priorities, identity validation and private cache replacement");
    return 0;
}
