#define _GNU_SOURCE
#include "../texture_disk.h"
#include <assert.h>
#include <sys/wait.h>

enum { N=131113 };
static uint8_t src[N], plain[N], mixed[N], dst[N];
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
    assert(tdc_gb(NULL)==8 && tdc_gb("8")==8 && tdc_gb("1")==8 && tdc_gb("32")==32);
    assert(!tdc_gb("0") && tdc_gb("2")==2 && tdc_gb("4")==4 && tdc_gb("16")==16);
    uint32_t x=14831;
    for (unsigned i=0;i<N;i++) {
        x=x*1664525u+1013904223u;
        src[i]=x>>23;
        plain[i]=x>>24;
        mixed[i]=(i/256)%3 ? (i&15) : plain[i];
    }
    uint8_t *buf;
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
    competing_writer(dir);
    tdc_open(dir);
    assert(tdc_enabled());
    memset(dst,0,N);
    assert(tdc_get(1,src,N,dst,N) && !memcmp(dst,plain,N));
    tdc_reused(N);
    assert(tdc_get(2,src,N,dst,N) && !memcmp(dst,mixed,N));
    assert(tdc.stats.delivered==1 && tdc.stats.delivered_bytes==N);
    assert(tdc.stats.hits==2 && tdc.stats.requests==4 && tdc.stats.sim8==2);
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
    puts("PASS: texture cache restart, exact raw and packed bytes, contention, invalidation, corruption and eviction");
    return 0;
}
