#define _GNU_SOURCE
#include "../texture_disk.h"
#include <assert.h>
#include <sys/wait.h>

enum { N=524329 }; // Two full 256 KiB slices and an unaligned tail.
static uint8_t src[N], plain[N], mixed[N], dst[N];
typedef struct { unsigned count, cancel; pthread_t reader; } probe;
static int service_upload(void *user) {
    probe *p=user;
    assert(pthread_equal(p->reader,pthread_self()));
    return ++p->count==p->cancel;
}
static void interrupt_reader(unsigned shape,const uint8_t *expected) {
    probe p={0,0,pthread_self()};
    tdc_set_yield(service_upload,&p);
    assert(tdc_get(shape,src,N,dst,N) && !memcmp(dst,expected,N));
    unsigned checkpoints=p.count;
    assert(checkpoints>=12);
    uint64_t req=tdc.stats.requests, stopped=tdc.stats.interrupted;
    // Interrupt every reader phase: source identity, payload, optional
    // expansion and checksum. A fallback must not overwrite the good entry.
    for (unsigned i=1;i<=checkpoints;i++) {
        p.count=0;
        p.cancel=i;
        assert(!tdc_get(shape,src,N,dst,N) && p.count==i);
        tdc_put(shape,src,N,src,N);
        assert(tdc.stats.requests==req && tdc.stats.interrupted==stopped+i);
        assert(!tdc.stats.corrupt && !tdc.stats.errors);
    }
    tdc_set_yield(NULL,NULL);
}
static void check_lru(void) {
    tdc_key k={.size=TDC_MIN};
    for (unsigned i=0;i<8192;i++) { k.a=i; tdc_trace(k); }
    uint64_t s4=tdc.stats.sim4,s8=tdc.stats.sim8,s16=tdc.stats.sim16;
    k.a=8192; tdc_trace(k); // same bucket as the evicted tail
    k.a=0; tdc_trace(k);
    assert(tdc.stats.sim4==s4);
    k.a=8192; tdc_trace(k);
    assert(tdc.stats.sim4==s4+1 && tdc.stats.sim8==s8+1 && tdc.stats.sim16==s16+1);
    k.size=TDC_MAX;
    for (unsigned i=1;i<=2049;i++) { k.a=i; tdc_trace(k); }
    s4=tdc.stats.sim4; s8=tdc.stats.sim8; s16=tdc.stats.sim16;
    // Exact stack distances. Every earlier probe was already more recent.
    unsigned distance[]={512,513,1024,1025,2048,2049};
    for (unsigned i=0;i<6;i++) { k.a=2050-distance[i]; tdc_trace(k); }
    assert(tdc.stats.sim4==s4+1 && tdc.stats.sim8==s8+3 && tdc.stats.sim16==s16+5);
}
static void competing_writer(const char *dir) {
    // Separate process, same advisory lock as the Java launcher.
    char path[256];
    snprintf(path,sizeof path,"%s/cache/textures-v1.lock",dir);
    int fd=open(path,O_RDWR|O_CREAT,0600);
    assert(fd>=0);
    struct flock guard={.l_type=F_WRLCK,.l_whence=SEEK_SET};
    assert(fcntl(fd,F_SETLK,&guard)==0);
    pid_t child=fork();
    assert(child>=0);
    if (!child) {
        tdc_open(dir);
        _exit(tdc_enabled() || !tdc.stats.errors);
    }
    int status;
    assert(waitpid(child,&status,0)==child && WIFEXITED(status) && !WEXITSTATUS(status));
    close(fd);
}
int main(void) {
    assert(!tdc_segment_layers(0) && !tdc_segment_layers(TDC_MAX+1));
    assert(tdc_segment_layers(TDC_MAX)==1 && tdc_segment_layers(5*TDC_MIB)==1);
    assert(tdc_segment_layers(512u<<10)==8);
    assert(tdc_gb(NULL)==4 && tdc_gb("")==4 && tdc_gb("1")==4 && tdc_gb("bad")==4);
    assert(tdc_gb("8")==8 && tdc_gb("32")==8);
    assert(!tdc_gb("0") && tdc_gb("2")==4 && tdc_gb("4")==4 && tdc_gb("16")==8);
    uint32_t x=14831;
    for (unsigned i=0;i<N;i++) {
        x=x*1664525u+1013904223u;
        src[i]=x>>23;
        plain[i]=x>>24;
        mixed[i]=(i/256)%3 ? (i&15) : plain[i];
    }
    // Preserve version 1.6 identities when chunking the hash. APK targets
    // and both test architectures are little-endian.
    tdc_key original=tdc_make_key(1,src,N,N);
    assert(original.a==UINT64_C(0x16ef6726f5b419ad) && original.b==UINT64_C(0xd6e0013e8e25719b));
    assert(tdc_fingerprint(plain,N,original.b)==UINT64_C(0x8a5d2bd64db4dd3f));
    uint8_t *buf;
    assert(tdc_pack(mixed,TDC_SLICE-1,&buf)==TDC_SLICE-1 && !buf);
    assert(tdc_pack(mixed,TDC_SLICE,&buf)<TDC_SLICE && buf);
    free(buf);
    assert(tdc_pack(plain,N,&buf)==N && !buf);
    size_t len=tdc_pack(mixed,N,&buf);
    assert(buf && len<N/2 && tdc_unpack(buf,len,dst,N) && !memcmp(mixed,dst,N));
    assert(!tdc_unpack(buf,1,dst,N) && !tdc_unpack(buf,len-1,dst,N));
    free(buf);
    char dir[]="/tmp/tdc-XXXXXX",path[256];
    assert(mkdtemp(dir));
    setenv("DM_VK_TEXTURE_CACHE_GB","0",1);
    tdc_open(dir);
    assert(!tdc_enabled());
    setenv("DM_VK_TEXTURE_CACHE_GB","8",1);
    tdc_open(dir);
    assert(tdc_enabled() && tdc.stats.limit+65536==8192*TDC_MIB);
    assert(!tdc_get(1,src,N,dst,1024) && !tdc.stats.requests);
    assert(!tdc_get(1,src,N,dst,N));
    tdc_put(1,src,N,plain,N);
    assert(!tdc_get(2,src,N,dst,N));
    tdc_put(2,src,N,mixed,N);
    tdc_close();
    assert(!tdc.stats.errors && tdc.stats.stored==2 && tdc.stats.packed==1);
    assert(tdc.stats.used==N+len+2*sizeof(tdc_header));
    // A switch from the old limit to 4 GB keeps valid cached entries.
    setenv("DM_VK_TEXTURE_CACHE_GB","4",1);
    competing_writer(dir);
    tdc_open(dir);
    assert(tdc_enabled() && tdc.stats.limit+65536==4096*TDC_MIB);
    memset(dst,0,N);
    assert(tdc_get(1,src,N,dst,N) && !memcmp(dst,plain,N));
    tdc_reused(N);
    assert(tdc_get(2,src,N,dst,N) && !memcmp(dst,mixed,N));
    assert(tdc.stats.delivered==1 && tdc.stats.delivered_bytes==N);
    assert(tdc.stats.hits==2 && tdc.stats.requests==4 && tdc.stats.sim8==2);
    interrupt_reader(1,plain);
    interrupt_reader(2,mixed);
    assert(!tdc_get(3,src,N,dst,N));
    probe p={0,2,pthread_self()};
    uint64_t stops=tdc.stats.interrupted;
    tdc_set_yield(service_upload,&p);
    tdc_put(3,src,N,mixed,N);
    assert(p.count==2 && tdc.stats.interrupted==stops+1);
    tdc_set_yield(NULL,NULL);
    tdc_put(3,src,N,mixed,N); // cancelled copy cannot be resubmitted
    tdc_close();
    assert(tdc.stats.stored==2 && !tdc.queued);
    tdc_open(dir);
    assert(tdc_enabled());
    assert(tdc_get(1,src,N,dst,N) && !memcmp(dst,plain,N));
    assert(tdc_get(2,src,N,dst,N) && !memcmp(dst,mixed,N));
    src[N/2]^=1;
    assert(!tdc_get(1,src,N,dst,N));
    src[N/2]^=1;
    assert(!tdc_get(3,src,N,dst,N));
    tdc_key k=tdc_make_key(2,src,N,N);
    char name[48]; tdc_name(name,&k);
    int fd=openat(tdc.dirfd,name,O_RDWR);
    assert(fd>=0 && pwrite(fd,"!",1,(off_t)sizeof(tdc_header)+5)==1);
    assert(!tdc_get(2,src,N,dst,N));
    assert(!ftruncate(fd,7));
    close(fd);
    assert(!tdc_get(2,src,N,dst,N) && tdc.stats.corrupt==2);
    tdc_close();
    snprintf(path,sizeof path,"%s/cache/textures-v1",dir);
    tdc.dirfd=open(path,O_RDONLY|O_DIRECTORY);
    assert(tdc.dirfd>=0);
    fd=openat(tdc.dirfd,"order.v1",O_WRONLY|O_CREAT,0600);
    assert(fd>=0); close(fd);
    assert(tdc_trim(0) && !tdc.stats.used && tdc.stats.evicted==2);
    assert(!unlinkat(tdc.dirfd,"order.v1",0));
    close(tdc.dirfd); tdc.dirfd=-1;
    assert(!rmdir(path));
    snprintf(path,sizeof path,"%s/cache/textures-v1.lock",dir);
    assert(!unlink(path));
    snprintf(path,sizeof path,"%s/cache",dir);
    assert(!rmdir(path) && !rmdir(dir));
    check_lru();
    // Hits in the first and last segment. The second group and unused
    // tail of the third must not increase staging delivery counts.
    uint64_t before=tdc.stats.delivered_bytes;
    tdc_segments_reused(5,4,9,1024);
    assert(tdc.stats.segment_delivered==2 && tdc.stats.segment_delivered_bytes==5120);
    assert(tdc.stats.delivered_bytes==before+5120);
    puts("PASS: texture cache restart, exact raw and packed bytes, contention, invalidation, corruption and eviction");
    puts("PASS: foreground upload preemption, cancelled write isolation, 1.6 keys and indexed LRU");
    return 0;
}
