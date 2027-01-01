// Lab D/E. Fully decoded single-mip arrays may spend the gap between
// registration and first use in a private, unpublished image. Only the
// replay thread (g_bk) records Vulkan commands. The reader lends its two
// private snapshots, never an address in the game. No extra worker or queue.
#include "lab_gpu_vk.h"

typedef struct {
    up_async_slot *src;
    vtex *image;
    size_t cursor;
    unsigned texel;
    uint64_t born, build_ns, peak_ns;
} lab_gpu_entry;
static lab_gpu_entry g_lab_pre[UA_CHAIN-UA_PAIR];
static struct {
    unsigned starts, ready, hits, discarded, busy, idle_probes;
    uint64_t build_ns, check_ns;
    // Count observations on eligible presents, not unique textures.
    unsigned lock_busy, partial, layout, memory, occupied, header, demand_misses;
} g_lab_gpu_stats;

static void lab_gpu_report(const lab_gpu_entry *p, const char *event, uint64_t check_ns) {
    const up_async_slot *s=p->src;
    LOG("[perf] lab_gpu mode=%c event=%s frame=%llu tex_ref=%u size=%ux%u layers=%u kib=%zu "
        "build_ms=%.3f peak_step_ms=%.3f check_ms=%.3f starts=%u ready=%u hits=%u discarded=%u busy=%u",
        lab_mode(),event,(unsigned long long)atomic_load(&g_presents),(unsigned)(s->serial&0xffffffu),
        s->d.width,s->d.height,s->layers,p->cursor>>10,p->build_ns*1e-6,p->peak_ns*1e-6,check_ns*1e-6,
        g_lab_gpu_stats.starts,g_lab_gpu_stats.ready,g_lab_gpu_stats.hits,g_lab_gpu_stats.discarded,
        g_lab_gpu_stats.busy);
}

// A private image has no views or references in the guest tables. Queue
// its destruction and memory return on the current chunk, just like an
// ordinary image after its views have been detached. Never wait on a fence.
static void lab_gpu_discard(lab_gpu_entry *p, const char *reason, uint64_t ns) {
    ++g_lab_gpu_stats.discarded;
    g_lab_gpu_stats.check_ns+=ns;
    lab_gpu_report(p,reason,ns);
    if (p->image) vt_destroy_end(p->image);
    atomic_store(&p->src->state,UA_FREE);
    *p=(lab_gpu_entry){0};
}

static void lab_gpu_forget(uint64_t serial) {
    for (unsigned i=0;i<UA_CHAIN-UA_PAIR;++i) {
        lab_gpu_entry *p=&g_lab_pre[i];
        if (p->src && p->src->serial==serial) lab_gpu_discard(p,"released",0);
    }
}

// Borrow only a finished publication. No worker owns this storage now.
// The borrow prevents replacement or trim during recording and validation.
// Release and pressure can cancel it through the existing atomic flag.
static lab_gpu_entry *lab_gpu_borrow(uint64_t frame) {
    // Only inspect atomic state without the reader lock. A concurrent
    // publication can wait for the next tick. Recheck ownership under mu.
    unsigned first=UA_PAIR;
    while (first<UA_CHAIN && atomic_load_explicit(&g_async.slots[first].state,memory_order_relaxed)!=UA_DONE)
        ++first;
    if (first==UA_CHAIN) { ++g_lab_gpu_stats.idle_probes; return NULL; }
    if (pthread_mutex_trylock(&g_async.mu)) { ++g_lab_gpu_stats.lock_busy; return NULL; }
    lab_gpu_entry *pick=NULL;
    if (!g_async.stop && !g_async.purge && !g_async.pressure && !g_async.saver &&
        g_async.high_end && g_async.stats.stream_on) {
        for (unsigned i=UA_PAIR;i<UA_CHAIN;++i) {
            up_async_slot *s=&g_async.slots[i];
            if (s->state!=UA_DONE || !s->priority || s->cancelled || s->credit) continue;
            if (s->extend || s->layers!=s->d.depth || s->layers!=s->goal) {
                ++g_lab_gpu_stats.partial;
                continue;
            }
            if (!s->serial || !s->data || s->span>s->capacity ||
                s->capacity>UA_DEEP_MAX || frame<s->frame || frame-s->frame>UA_KEEP ||
                s->d.target!=4 || s->d.levels!=1 || s->d.samples>1 ||
                (s->d.flags & (NVN_TEXTURE_FLAGS_LINEAR|NVN_TEXTURE_FLAGS_LINEAR_RENDER_TARGET|
                               NVN_TEXTURE_FLAGS_COMPRESSIBLE|NVN_TEXTURE_FLAGS_SPARSE))) {
                ++g_lab_gpu_stats.header;
                continue;
            }
            if (nvn_hm_get(&g_tex,&s->serial)) { ++g_lab_gpu_stats.occupied; continue; }
            int bw=0,bh=0,texel=nvn_fmt_bpb(s->d.format,&bw,&bh);
            if (bw!=1 || bh!=1 || !lab_gpu_layout(s->d.width,s->d.height,s->layers,
                 (unsigned)texel,s->stride[0],s->total,s->span,s->bytes)) {
                ++g_lab_gpu_stats.layout;
                continue;
            }
            s->mip_borrow=1;
            s->state=UA_BORROWED;
            pick=&g_lab_pre[i-UA_PAIR];
            *pick=(lab_gpu_entry){.src=s,.texel=(unsigned)texel,.born=frame};
            break;
        }
    }
    pthread_mutex_unlock(&g_async.mu);
    return pick;
}

static void lab_gpu_step(lab_gpu_entry *p) {
    up_async_slot *s=p->src;
    uint64_t t0=clock_gettime_nsec_np(CLOCK_MONOTONIC);
    // Use the current submission's ordering and staging lifetime. Do not
    // start another submission or hand any staging pointer to the reader.
    VkCommandBuffer cmd=cb();
    if (!cmd) { lab_gpu_discard(p,"record_failed",0); return; }
    if (!p->image) {
        // Just the descriptor and serial. No pool, lookup or guest memory.
        tex_t desc={.serial=s->serial,.d=s->d,.has_layout=1};
        nvn_tex_layout(&desc.d,&desc.L);
        uint32_t prior=g_ih_cls;
        g_ih_cls=0;
        vtex *im=p->image=vt_create(&desc);
        g_ih_cls=prior;
        ++g_lab_gpu_stats.starts;
        if (!im || im->type!=VK_IMAGE_TYPE_2D || im->aspect!=VK_IMAGE_ASPECT_COLOR_BIT ||
            im->layers!=s->layers || im->levels!=1 || im->conv || (im->rbx && p->texel!=2) ||
            !(im->usage&VK_IMAGE_USAGE_TRANSFER_DST_BIT) || im->mem_bytes>(64u<<20)) {
            lab_gpu_discard(p,"image_failed",0);
            return;
        }
    } else {
        lab_gpu_rows r;
        if (!lab_gpu_next(p->cursor,s->total,s->stride[0],(size_t)s->d.width*p->texel,&r)) {
            lab_gpu_discard(p,"layout_failed",0);
            return;
        }
        const uint8_t *decoded=s->data+s->capacity+r.offset;
        if (ua_resident(decoded,r.bytes,ua_page_bytes())!=1) {
            lab_gpu_discard(p,"cold_build",0);
            return;
        }
        stg_sl st=stg_take(r.bytes,(int)p->texel);
        if (!st.p) { lab_gpu_discard(p,"staging_failed",0); return; }
        memcpy(st.p,decoded,r.bytes);
        // Mirror vt_upload_ for packed RGB formats. Only exchange channels
        // on the staging copy. The source and reader stay byte-exact.
        if (p->image->rbx) rb16_rows(st.p,r.bytes,1,r.bytes,p->image->rbx);
        lab_gpu_record(cmd,st.b,st.off,p->image->img,s->d.width,r);
        cb_barrier();
        p->cursor+=r.bytes;
        g_up_bytes+=r.bytes;
    }
    uint64_t ns=clock_gettime_nsec_np(CLOCK_MONOTONIC)-t0;
    g_lab_gpu_stats.build_ns+=ns;
    p->build_ns+=ns;
    if (p->peak_ns<ns) p->peak_ns=ns;
    if (!p->cursor) lab_gpu_report(p,"start",0);
    if (p->cursor==s->total) {
        ++g_lab_gpu_stats.ready;
        lab_gpu_report(p,"ready",0);
    }
}

// One allocation OR one <= 1 MiB row slice per eligible present. Never
// insert work in the middle of a draw. A real upload burst takes priority.
static void lab_gpu_tick(uint64_t frame, uint64_t draws) {
    static uint64_t prev_draws,prev_bytes;
    uint64_t issued=draws-prev_draws, bytes=g_up_bytes-prev_bytes;
    prev_draws=draws;
    prev_bytes=g_up_bytes;
    if (!g_async.ready) return;
    int pressure=g_mp_level || g_async.pressure || g_mp_avail<2048;
    if (pressure || g_mp_avail<2304) ++g_lab_gpu_stats.memory;
    if (frame && frame%300==0) {
        LOG("[perf] lab_gpu_status mode=%c frame=%llu starts=%u ready=%u hits=%u discarded=%u "
            "busy_frames=%u memory_frames=%u lock_busy=%u partial_obs=%u layout_obs=%u "
            "header_obs=%u occupied_obs=%u demand_misses=%u disk_skipped=%u "
            "empty_skips=%u build_us=%llu check_us=%llu",
            lab_mode(),(unsigned long long)frame,g_lab_gpu_stats.starts,g_lab_gpu_stats.ready,
            g_lab_gpu_stats.hits,g_lab_gpu_stats.discarded,g_lab_gpu_stats.busy,g_lab_gpu_stats.memory,
            g_lab_gpu_stats.lock_busy,g_lab_gpu_stats.partial,g_lab_gpu_stats.layout,
            g_lab_gpu_stats.header,g_lab_gpu_stats.occupied,g_lab_gpu_stats.demand_misses,
            atomic_load(&g_async.lab_disk_skipped),g_lab_gpu_stats.idle_probes,
            (unsigned long long)(g_lab_gpu_stats.build_ns/1000),
            (unsigned long long)(g_lab_gpu_stats.check_ns/1000));
    }
    lab_gpu_entry *next=NULL;
    for (unsigned i=0;i<UA_CHAIN-UA_PAIR;++i) {
        lab_gpu_entry *p=&g_lab_pre[i];
        if (!p->src) continue;
        if (pressure || p->src->cancelled || frame<p->born || frame-p->born>UA_KEEP) {
            lab_gpu_discard(p,pressure?"pressure":p->src->cancelled?"cancelled":"expired",0);
        } else if (p->cursor<p->src->total) next=p;
    }
    if (pressure || vk_safe() || g_drawing || g_mg_pend || issued>=900 || bytes>=(4u<<20)) {
        ++g_lab_gpu_stats.busy;
        return;
    }
    if (!next && g_mp_avail>=2304) next=lab_gpu_borrow(frame);
    if (next) {
        int trace=lab_trace_begin("OCN prepare GPU slice");
        lab_gpu_step(next);
        lab_trace_end(trace);
    }
}

// Validation runs only at first demand under the same protection as a
// normal tracked upload. File offsets, dimensions and serials are never
// proof of content. A stale/partial image never enters g_tex.
static vtex *lab_gpu_take(const tex_t *t) {
    for (unsigned i=0;i<UA_CHAIN-UA_PAIR;++i) {
        lab_gpu_entry *p=&g_lab_pre[i];
        up_async_slot *s=p->src;
        if (!s || s->serial!=t->serial) continue;
        if (!p->image || !lab_gpu_complete(p->cursor,s->total,s->span,t->L.size,
                                          s->cancelled,g_mp_level || g_async.pressure) ||
            !ua_same(&s->d,&t->d) || !t->mem || !t->has_layout || !t->pool ||
            t->pool->magic!=MAGIC('P','O','O','L') || sparse_tex(t) ||
            t->L.layer_size!=s->span/s->layers || t->L.layers!=s->layers ||
            ((t->pool->flags&NVN_MEMORY_POOL_FLAGS_VIRTUAL) &&
             !mtl_addr((uint64_t)(uintptr_t)t->mem,t->L.size,NULL,NULL))) {
            lab_gpu_discard(p,"partial_or_ineligible",0);
            return NULL;
        }
        uint64_t t0=clock_gettime_nsec_np(CLOCK_MONOTONIC);
        vtex *im=p->image;
        up_view(im,t);
        const void *span=nvn_dirty_span(t->mem,s->span);
        if (!span || ua_resident(s->data,s->span,ua_page_bytes())!=1) {
            lab_gpu_discard(p,span?"cold":"untracked",clock_gettime_nsec_np(CLOCK_MONOTONIC)-t0);
            return NULL;
        }
        uint64_t stamp=nvn_dirty_now();
        nvn_dirty_protect_span(span,t->mem,s->span);
        int trace=lab_trace_begin("OCN verify GPU image");
        int equal=!memcmp(t->mem,s->data,s->span);
        lab_trace_end(trace);
        int changed=!equal || nvn_dirty_since_span(span,t->mem,s->span,stamp) ||
                    span!=nvn_dirty_span(t->mem,s->span);
        uint64_t ns=clock_gettime_nsec_np(CLOCK_MONOTONIC)-t0;
        t_replay_cost.upload+=ns;
        atomic_fetch_add(&g_up_ns,ns);
        if (changed || s->cancelled || g_async.pressure) {
            if (!equal) ua_file_feedback(&g_async,s,0);
            lab_gpu_discard(p,changed?"changed":"cancelled",ns);
            return NULL;
        }
        im->pool=t->pool;
        im->store=t->mem;
        im->pkg=1;
        im->span=span;
        im->seen=im->stamp=stamp;
        uint64_t frame=atomic_load(&g_presents);
        up_retry_forget(t->serial);
        up_async_demand(&g_async,&t->d,t->L.size,t->L.layer_size,frame);
        ua_file_feedback(&g_async,s,1);
        ua_transfer(&g_async,s,frame,s->total);
        atomic_fetch_add(&g_async.pair_full,1);
        if (s->layers>=8) atomic_fetch_add(&g_async.used8,1);
        else if (s->layers>=4) atomic_fetch_add(&g_async.used4,1);
        if (s->disk_hit) tdc_reused(s->total);
        if (s->disk_step && atomic_load(&s->disk_mask))
            tdc_segments_reused(atomic_load(&s->disk_mask),s->disk_step,s->layers,s->total/s->layers);
        ++g_lab_gpu_stats.hits;
        g_lab_gpu_stats.check_ns+=ns;
        lab_gpu_report(p,"hit",ns);
        atomic_store(&s->state,UA_FREE);
        *p=(lab_gpu_entry){0};
        return im;
    }
    if (lab_surface(t->d.target,t->d.levels,t->d.depth,t->L.size))
        ++g_lab_gpu_stats.demand_misses;
    return NULL;
}
