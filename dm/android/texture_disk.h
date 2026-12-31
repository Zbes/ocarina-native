// Process-local index, app-private persistent blocks. Only the texture reader
// calls get/put. All eviction, compression and file writes run on a second,
// low-priority thread. Dropping a write must never affect a rendered frame.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <pthread.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#ifdef __ANDROID__
#include <sys/resource.h>
#endif

#define TDC_MIB (UINT64_C(1)<<20)
#define TDC_MAX (8*TDC_MIB)
#define TDC_MIN (64*1024u)
#define TDC_MAGIC UINT64_C(0x31434f5400010001) // format, layout and codec revision
typedef struct {
    uint64_t magic, shape, span, size, a, b;
} tdc_key;
typedef struct {
    tdc_key key;
    uint64_t stored, check;
} tdc_header;
typedef struct {
    _Atomic uint64_t limit, used, requests, hits, delivered, delivered_bytes;
    _Atomic uint64_t stored, raw_bytes, file_bytes, packed, evicted, skipped, corrupt, errors;
    _Atomic uint64_t read_us, hit_us, write_us, lookup_bytes, hit_bytes, interrupted;
    _Atomic uint64_t segment_requests, segment_hits, segment_delivered, segment_delivered_bytes;
    _Atomic uint64_t sim4, sim8, sim16, simulated;
} tdc_stats;
typedef struct { tdc_key key; uint8_t *data; } tdc_write;
typedef struct {
    int dirfd, lockfd, running, stop;
    _Atomic int enabled;
    pthread_t worker;
    pthread_mutex_t mu;
    pthread_cond_t cv;
    tdc_write jobs[3];
    unsigned head, tail;
    size_t queued;
    tdc_stats stats;
} tdc_cache;
static tdc_cache tdc = {.dirfd=-1,.lockfd=-1,.mu=PTHREAD_MUTEX_INITIALIZER,.cv=PTHREAD_COND_INITIALIZER};
static inline int tdc_enabled(void) { return atomic_load(&tdc.enabled); }

// Only the reader may service a foreground upload. The independent writer
// and standalone codec calls never invoke a reader's callback.
#define TDC_SLICE (256u<<10)
static _Thread_local int (*tdc_yield_fn)(void *);
static _Thread_local void *tdc_yield_user;
static inline void tdc_set_yield(int (*fn)(void *),void *user) {
    tdc_yield_fn=fn;
    tdc_yield_user=user;
}
static inline int tdc_poll(int *stop) {
    if (!stop) return 0;
    if (!*stop && tdc_yield_fn && tdc_yield_fn(tdc_yield_user)) {
        *stop=1;
        ++tdc.stats.interrupted;
    }
    return *stop;
}
static inline unsigned tdc_gb(const char *v) {
    if (v && !strcmp(v,"0")) return 0;
    if (v && (!strcmp(v,"8") || !strcmp(v,"16") || !strcmp(v,"32"))) return 8;
    return 4;
}
static inline uint64_t tdc_now(void) {
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC,&ts);
    return (uint64_t)ts.tv_sec*1000000u+(uint64_t)ts.tv_nsec/1000u;
}
// Non-security content fingerprints. Include the complete source, never a
// transient file offset, pointer or object serial. The normal live byte
// comparison and dirty checks at take time are still mandatory.
static inline uint64_t tdc_mix(uint64_t x) {
    x ^= x>>30; x *= UINT64_C(0xbf58476d1ce4e5b9);
    x ^= x>>27; x *= UINT64_C(0x94d049bb133111eb);
    return x^(x>>31);
}
static inline uint64_t tdc_digest(const void *buf,size_t n,uint64_t seed,int *stop) {
    const unsigned char *p=buf;
    uint64_t a=seed^n, b=~seed+n, c=seed+7, d=seed-3;
    const uint64_t m=UINT64_C(0x9e3779b185ebca87);
    while (n>=32) {
        if (tdc_poll(stop)) return 0;
        size_t chunk=n>TDC_SLICE ? TDC_SLICE : n-n%32;
        n-=chunk;
        for (;chunk;chunk-=32,p+=32) {
            uint64_t v[4]; memcpy(v,p,32);
            a=(a^v[0])*m; b=(b^v[1])*m; c=(c^v[2])*m; d=(d^v[3])*m;
            a=(a<<21)|(a>>43); b=(b<<19)|(b>>45);
            c=(c<<17)|(c>>47); d=(d<<27)|(d>>37);
        }
    }
    a=tdc_mix(a+tdc_mix(b))^tdc_mix(c+tdc_mix(d));
    for (size_t i=0;i<n;i++) a=(a^p[i])*m;
    return tdc_mix(a);
}
static inline uint64_t tdc_fingerprint(const void *buf,size_t n,uint64_t seed) {
    return tdc_digest(buf,n,seed,NULL);
}
static inline tdc_key tdc_build_key(uint64_t shape,const void *src,size_t span,size_t size,int *stop) {
    tdc_key k={TDC_MAGIC,shape,span,size,0,0};
    k.a=tdc_digest(src,span,shape,stop);
    k.b=tdc_digest(src,span,k.a^TDC_MAGIC,stop);
    return k;
}
static inline tdc_key tdc_make_key(uint64_t shape,const void *src,size_t span,size_t size) {
    return tdc_build_key(shape,src,span,size,NULL);
}
static inline void tdc_name(char name[48], const tdc_key *k) {
    snprintf(name,48,"%016llx%016llx.tdc",(unsigned long long)k->a,
             (unsigned long long)(k->b^tdc_mix(k->shape+k->size)));
}
static inline int tdc_file_name(const char *p) {
    return strlen(p)==36 && !strcmp(p+32,".tdc") && strspn(p,"0123456789abcdef")==32;
}
// Preserve the GPU-native format. In 256-byte chunks one bit selects
// a repeated 16-byte motif (including zero padding) instead of a literal.
// Test a small sample first. No general-purpose compressor on random data.
static inline int tdc_repeat(const uint8_t *p) {
    return !memcmp(p,p+16,16) && !memcmp(p,p+16,240);
}
static inline size_t tdc_pack(const uint8_t *src,size_t n,uint8_t **result) {
    *result=NULL;
    size_t blocks=n/256, map=(blocks+7)/8;
    if (n<TDC_SLICE) return n; // Keep small entries literal. Older packed entries remain readable.
    unsigned good=0;
    for (size_t i=0;i<32;i++) good+=tdc_repeat(src+(i*blocks/32)*256);
    if (good<2) return n;
    uint8_t *buf=malloc(n+map); if (!buf) return n;
    memset(buf,0,map);
    size_t at=map;
    for (size_t i=0;i<blocks;i++,src+=256) {
        int run=tdc_repeat(src);
        if (run) buf[i/8]|=(uint8_t)(1u<<(i%8));
        size_t len=run ? 16 : 256;
        memcpy(buf+at,src,len); at+=len;
    }
    memcpy(buf+at,src,n%256); at+=n%256;
    if (at>=n-n/20) { free(buf); return n; }
    *result=buf; return at;
}
static inline int tdc_expand(const uint8_t *src,size_t len,uint8_t *dst,size_t n,int *stop) {
    size_t blocks=n/256, at=(blocks+7)/8;
    if (at>len) return 0;
    for (size_t i=0;i<blocks;i++,dst+=256) {
        if (i%(TDC_SLICE/256)==0 && tdc_poll(stop)) return 0;
        size_t take=(src[i/8]&(1u<<(i%8)))?16u:256u;
        if (take>len-at) return 0;
        if (take==16) {
            for (size_t j=0;j<256;j+=16) memcpy(dst+j,src+at,16);
        } else memcpy(dst,src+at,256);
        at+=take;
    }
    if (len-at!=n%256) return 0;
    memcpy(dst,src+at,n%256); return 1;
}
static inline int tdc_unpack(const uint8_t *src,size_t len,uint8_t *dst,size_t n) {
    return tdc_expand(src,len,dst,n,NULL);
}
static inline int tdc_io(int fd,void *buf,size_t n,int put) {
    uint8_t *p=buf;
    while (n) {
        ssize_t k=put?write(fd,p,n):read(fd,p,n);
        if (k<0 && errno==EINTR) continue;
        if (k<=0) return 0;
        p+=k; n-=(size_t)k;
    }
    return 1;
}

static inline int tdc_read_payload(int fd,void *buf,size_t n,int *stop) {
    uint8_t *p=buf;
    while (n) {
        size_t step=n>TDC_SLICE ? TDC_SLICE : n;
        if (tdc_poll(stop) || !tdc_io(fd,p,step,0)) return 0;
        n-=step; p+=step;
    }
    return 1;
}

typedef struct { time_t when; uint64_t bytes; char name[37]; } tdc_item;
static inline int tdc_oldest(const void *a,const void *b) {
    const tdc_item *x=a,*y=b;
    return x->when<y->when ? -1 : x->when>y->when;
}
// Limit accounting covers completed blocks, including their headers. Only the
// writer mutates the directory. Re-open '.' for a fresh scan offset.
static inline int tdc_trim(uint64_t keep) {
    int fd=openat(tdc.dirfd,".",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if (fd<0) return 0;
    DIR *dir=fdopendir(fd);
    if (!dir) { close(fd); return 0; }
    size_t cap=0,n=0; uint64_t used=0;
    struct dirent *ent; tdc_item *items=NULL; int ok=1;
    for (;;) {
        errno=0; ent=readdir(dir);
        if (!ent) { if (errno) ok=0; break; }
        if (!tdc_file_name(ent->d_name)) continue;
        struct stat st;
        if (fstatat(fd,ent->d_name,&st,AT_SYMLINK_NOFOLLOW)) { ok=0; break; }
        if (!S_ISREG(st.st_mode)) continue;
        if (n==cap) {
            cap=cap ? cap*2 : 256;
            if (cap>524288) { ok=0; break; }
            tdc_item *more=realloc(items,cap*sizeof *items);
            if (!more) { ok=0; break; }
            items=more;
        }
        items[n].when=st.st_mtime; items[n].bytes=(uint64_t)st.st_size;
        memcpy(items[n].name,ent->d_name,37); used+=items[n++].bytes;
    }
    closedir(dir);
    if (ok && used>keep && n) {
        qsort(items,n,sizeof *items,tdc_oldest);
        for (size_t i=0;i<n && used>keep;i++) {
            if (unlinkat(tdc.dirfd,items[i].name,0)) continue;
            used-=items[i].bytes; ++tdc.stats.evicted;
        }
    }
    free(items);
    if (ok) atomic_store(&tdc.stats.used,used);
    return ok && used<=keep;
}

static inline int tdc_space(uint64_t want) {
    struct statvfs fs;
    return !fstatvfs(tdc.dirfd,&fs) && (uint64_t)fs.f_bavail*fs.f_frsize >= want + 1024*TDC_MIB;
}
static inline void tdc_save(const tdc_write *j) {
    uint64_t max=atomic_load(&tdc.stats.limit), raw=j->key.size;
    if (!tdc_space(raw)) { ++tdc.stats.skipped; return; }
    char name[48]; tdc_name(name,&j->key);
    struct stat old;
    uint64_t replace=0;
    if (!fstatat(tdc.dirfd,name,&old,AT_SYMLINK_NOFOLLOW)) {
        if (!S_ISREG(old.st_mode)) { ++tdc.stats.skipped; return; }
        replace=(uint64_t)old.st_size;
    }
    uint8_t *packed=NULL;
    size_t len=tdc_pack(j->data,raw,&packed);
    tdc_header h={j->key,len,tdc_fingerprint(j->data,raw,j->key.b)};
    uint64_t size=sizeof h+len;
    // Maintain headroom for metadata and evict a batch, not one directory
    // traversal for every new texture. Never remove unrelated files.
    if (size>max || (atomic_load(&tdc.stats.used)+size>max &&
        !tdc_trim(max-size-(max-size)/32))) { free(packed); ++tdc.stats.skipped; return; }
    // The old block may have been among those evicted.
    if (replace && fstatat(tdc.dirfd,name,&old,AT_SYMLINK_NOFOLLOW)) replace=0;
    int fd=openat(tdc.dirfd,".writing",O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    int ok=fd>=0 && tdc_io(fd,&h,sizeof h,1) && tdc_io(fd,packed?packed:j->data,len,1);
    if (fd>=0 && close(fd)) ok=0;
    if (ok && !renameat(tdc.dirfd,".writing",tdc.dirfd,name)) {
        atomic_fetch_add(&tdc.stats.used,size);
        atomic_fetch_sub(&tdc.stats.used,replace);
        ++tdc.stats.stored;
        if (packed) ++tdc.stats.packed;
        atomic_fetch_add(&tdc.stats.raw_bytes,raw); atomic_fetch_add(&tdc.stats.file_bytes,size);
    } else {
        if (fd>=0) unlinkat(tdc.dirfd,".writing",0);
        ++tdc.stats.errors;
    }
    free(packed);
}
static inline void *tdc_worker(void *unused) {
    (void)unused;
#ifdef __ANDROID__
    pthread_setname_np(pthread_self(),"dm_tex_save");
    (void)setpriority(PRIO_PROCESS,0,12);
#endif
    unlinkat(tdc.dirfd,".writing",0);
    const int allow=tdc_trim(atomic_load(&tdc.stats.limit));
    if (!allow) ++tdc.stats.errors;
    for (;;) {
        pthread_mutex_lock(&tdc.mu);
        while (tdc.head==tdc.tail && !tdc.stop) pthread_cond_wait(&tdc.cv,&tdc.mu);
        if (tdc.head==tdc.tail && tdc.stop) { pthread_mutex_unlock(&tdc.mu); break; }
        tdc_write j=tdc.jobs[tdc.head++%3];
        pthread_mutex_unlock(&tdc.mu);
        uint64_t start=tdc_now();
        if (allow) tdc_save(&j); else ++tdc.stats.skipped;
        atomic_fetch_add(&tdc.stats.write_us,tdc_now()-start);
        free(j.data);
        pthread_mutex_lock(&tdc.mu);
        tdc.queued-=j.key.size;
        pthread_mutex_unlock(&tdc.mu);
    }
    return NULL;
}
// One cache per game process. FileChannel.tryLock() in the launcher uses
// the same OS record lock. No shared storage permission is involved.
static inline void tdc_open(const char *dir) {
    const char *s=getenv("DM_VK_TEXTURE_CACHE_GB");
#ifndef __ANDROID__
    if (!s) return;
#endif
    unsigned gb=tdc_gb(s);
    if (!gb || !dir || !*dir || tdc.running) return;
    char path[1200];
    int n=snprintf(path,sizeof path,"%s/cache",dir);
    if (n<1 || n>=(int)sizeof path) return;
    if (mkdir(path,0700) && errno!=EEXIST) { ++tdc.stats.errors; return; }
    int parent=open(path,O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (parent<0) { ++tdc.stats.errors; return; }
    int lock=openat(parent,"textures-v1.lock",O_RDWR|O_CREAT|O_CLOEXEC|O_NOFOLLOW,0600);
    struct flock guard={.l_type=F_WRLCK,.l_whence=SEEK_SET,.l_len=0};
    if (lock<0 || fcntl(lock,F_SETLK,&guard)) goto fail;
    if (mkdirat(parent,"textures-v1",0700) && errno!=EEXIST) goto fail;
    tdc.dirfd=openat(parent,"textures-v1",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
    if (tdc.dirfd<0) goto fail;
    atomic_store(&tdc.stats.limit,(uint64_t)gb*1024*TDC_MIB-65536);
    tdc.stop=0;
    if (pthread_create(&tdc.worker,NULL,tdc_worker,NULL)) {
        close(tdc.dirfd); tdc.dirfd=-1; goto fail;
    }
    tdc.lockfd=lock; tdc.running=1;
    close(parent);
    atomic_store(&tdc.enabled,1);
    return;
fail:
    if (lock>=0) close(lock);
    close(parent); ++tdc.stats.errors;
}
// The optional drain belongs to a stopped reader or a test, never replay.
static inline void tdc_close(void) {
    if (!tdc.running) return;
    atomic_store(&tdc.enabled,0);
    pthread_mutex_lock(&tdc.mu); tdc.stop=1;
    pthread_cond_signal(&tdc.cv); pthread_mutex_unlock(&tdc.mu);
    pthread_join(tdc.worker,NULL);
    close(tdc.dirfd); close(tdc.lockfd);
    tdc.dirfd=tdc.lockfd=-1; tdc.running=0;
}

// Reference-only cold LRU estimates, independent of real cache hits. Bounded
// history of requested decoded sizes. No game data is retained by this model.
// Keep a hash index and LRU links rather than shifting up to 128 KiB per
// lookup. Zero is the end marker. Only hits in a working set larger than
// 4 GiB need a stack-distance walk.
typedef struct { uint64_t id; uint32_t size; uint16_t newer,older; } tdc_reference;
static inline void tdc_trace(tdc_key k) {
    enum { N=8192, B=4096 };
    static tdc_reference recent[N+1];
    static uint16_t bucket[B], chain[N+1], count, newest, oldest;
    static uint64_t total;
    uint64_t hash=k.a^k.b;
    uint16_t *slot=&bucket[hash%B], j=*slot;
    while (j && (recent[j].id!=hash || recent[j].size!=k.size)) j=chain[j];
    if (j) {
        uint64_t distance=k.size;
        if (total>4096*TDC_MIB) {
            for (uint16_t i=newest;i && i!=j && distance<=16384*TDC_MIB;i=recent[i].older)
                distance+=recent[i].size;
        }
        if (distance<=4096*TDC_MIB) ++tdc.stats.sim4;
        if (distance<=8192*TDC_MIB) ++tdc.stats.sim8;
        if (distance<=16384*TDC_MIB) ++tdc.stats.sim16;
    } else {
        if (count<N) j=++count;
        else {
            j=oldest;
            uint16_t *previous=&bucket[recent[j].id%B];
            while (*previous!=j) previous=&chain[*previous];
            *previous=chain[j];
            total-=recent[j].size;
        }
        chain[j]=*slot; *slot=j;
        recent[j].id=hash; recent[j].size=(uint32_t)k.size;
        total+=k.size;
    }
    ++tdc.stats.simulated;
    if (j==newest) return;
    if (recent[j].newer) recent[recent[j].newer].older=recent[j].older;
    if (recent[j].older) recent[recent[j].older].newer=recent[j].newer;
    if (oldest==j) oldest=recent[j].newer;
    recent[j].older=newest; recent[j].newer=0;
    if (newest) recent[newest].newer=j;
    newest=j;
    if (!oldest) oldest=j;
}
static _Thread_local tdc_key tdc_miss;
static _Thread_local const void *tdc_source;
static inline int tdc_lookup(uint64_t shape,const void *src,size_t span,void *out,size_t bytes,int segment) {
    tdc_source=NULL;
    if (!tdc_enabled() || !src || !out || !shape || bytes<TDC_MIN || bytes>TDC_MAX ||
        !span || span>TDC_MAX) return 0;
    uint64_t start=tdc_now();
    int stop=0;
    tdc_key key=tdc_build_key(shape,src,span,bytes,&stop);
    if (tdc_poll(&stop)) {
        atomic_fetch_add(&tdc.stats.read_us,tdc_now()-start);
        return 0;
    }
    char name[48]; tdc_name(name,&key);
    int fd=openat(tdc.dirfd,name,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    int ok=0;
    if (fd>=0) {
        tdc_header h; struct stat st;
        if (!fstat(fd,&st) && S_ISREG(st.st_mode) && tdc_io(fd,&h,sizeof h,0) &&
            !memcmp(&key,&h.key,sizeof key) && h.stored && h.stored<=bytes &&
            (uint64_t)st.st_size==sizeof h+h.stored) {
            if (h.stored==bytes) ok=tdc_read_payload(fd,out,bytes,&stop);
            else {
                uint8_t *data=malloc(h.stored);
                ok=data && tdc_read_payload(fd,data,h.stored,&stop) &&
                   tdc_expand(data,h.stored,out,bytes,&stop);
                free(data);
            }
            if (ok) ok=tdc_digest(out,bytes,key.b,&stop)==h.check && !stop;
            if (ok && time(NULL)-st.st_mtime>3600) (void)futimens(fd,NULL);
        }
        if (!ok && !stop) ++tdc.stats.corrupt;
        close(fd);
    } else if (errno!=ENOENT) ++tdc.stats.errors;
    uint64_t dt=tdc_now()-start;
    atomic_fetch_add(&tdc.stats.read_us,dt);
    // A cancelled read never grants permission to overwrite an existing
    // entry, nor does it depress the hit rate for completed lookups.
    if (stop) return 0;
    tdc_trace(key);
    ++tdc.stats.requests;
    if (segment) ++tdc.stats.segment_requests;
    atomic_fetch_add(&tdc.stats.lookup_bytes,bytes);
    if (ok) {
        ++tdc.stats.hits; atomic_fetch_add(&tdc.stats.hit_bytes,bytes);
        if (segment) ++tdc.stats.segment_hits;
        atomic_fetch_add(&tdc.stats.hit_us,dt);
    } else { tdc_source=src; tdc_miss=key; }
    return ok;
}
static inline int tdc_get(uint64_t shape,const void *src,size_t span,void *out,size_t bytes) {
    return tdc_lookup(shape,src,span,out,bytes,0);
}

// A segment contains complete layer chains. Its boundaries depend only
// on the physical layer size, not on the current frame's admission budget.
// A 12 MiB window needs at most six pieces even at the worst rounding.
// The key also carries the actual count, so a short tail cannot stand in
// for a complete piece. Each piece uses the existing atomic .tdc format.
static inline unsigned tdc_segment_layers(size_t layer) {
    if (!layer || layer>TDC_MAX) return 0;
    return layer>4*TDC_MIB ? 1u : (unsigned)(4*TDC_MIB/layer);
}
static inline void tdc_segments_reused(unsigned mask,unsigned step,unsigned layers,size_t stride) {
    if (!step) return;
    // Called once per live byte-checked transfer. Partial consumption
    // counts only the disk-backed layers actually copied to staging.
    unsigned blocks=0, used=0;
    while (layers && mask) {
        unsigned n=step<layers ? step : layers;
        if (mask&1u) { ++blocks; used+=n; }
        mask>>=1;
        layers-=n;
    }
    if (blocks) {
        atomic_fetch_add(&tdc.stats.segment_delivered,blocks);
        atomic_fetch_add(&tdc.stats.segment_delivered_bytes,used*stride);
        atomic_fetch_add(&tdc.stats.delivered,blocks);
        atomic_fetch_add(&tdc.stats.delivered_bytes,used*stride);
    }
}
// Called only on the same worker immediately after decoding a missed source.
// Copy into bounded, owned memory: renderer slots may be cancelled or reused.
static inline void tdc_put(uint64_t shape,const void *src,size_t span,const void *out,size_t bytes) {
    if (!tdc_enabled() || !src || !out || tdc_source!=src ||
        shape!=tdc_miss.shape || span!=tdc_miss.span || bytes!=tdc_miss.size) return;
    tdc_source=NULL;
    pthread_mutex_lock(&tdc.mu);
    int full=tdc.stop || tdc.tail-tdc.head>=3 || tdc.queued+bytes>12*TDC_MIB;
    pthread_mutex_unlock(&tdc.mu);
    if (full) { ++tdc.stats.skipped; return; }
    uint8_t *copy=malloc(bytes);
    if (!copy) { ++tdc.stats.skipped; return; }
    int stop=0;
    for (size_t at=0;at<bytes;) {
        if (tdc_poll(&stop)) { free(copy); return; }
        size_t n=bytes-at>TDC_SLICE ? TDC_SLICE : bytes-at;
        memcpy(copy+at,(const uint8_t *)out+at,n);
        at+=n;
    }
    if (tdc_poll(&stop)) { free(copy); return; }
    pthread_mutex_lock(&tdc.mu);
    tdc.jobs[tdc.tail++%3]=(tdc_write){tdc_miss,copy};
    tdc.queued+=bytes;
    pthread_cond_signal(&tdc.cv); pthread_mutex_unlock(&tdc.mu);
}
static inline void tdc_reused(size_t bytes) {
    ++tdc.stats.delivered;
    atomic_fetch_add(&tdc.stats.delivered_bytes,bytes);
}
