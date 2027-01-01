#pragma once
#define OCN_SCENE_LAB 1
// One selection per game process. The existing launcher file is read before
// the renderer starts. A missing or malformed switch always selects baseline.
#include <stdint.h>
#include <stdlib.h>
#include <stdatomic.h>
#include <string.h>
#ifdef __ANDROID__
#include <android/trace.h>
#include <sys/resource.h>
#include <time.h>
#endif

static inline char lab_parse(const char *s) {
    return s && s[0]>='A' && s[0]<='E' && !s[1] ? s[0] : 'A';
}
static inline char lab_mode(void) {
    static _Atomic int value;
    int mode=atomic_load_explicit(&value,memory_order_relaxed);
    if (!mode) {
        mode=lab_parse(getenv("DM_SCENE_LAB"));
        atomic_store_explicit(&value,mode,memory_order_relaxed);
    }
    return (char)mode;
}
// Lab 2 isolates three interventions. The old bypass and speculative pool
// placement remain off even in the combined test.
static inline int lab_prewarm_v2(void) { return lab_mode()=='B' || lab_mode()=='E'; }
static inline int lab_render_v2(void) { return lab_mode()=='C' || lab_mode()=='E'; }
static inline int lab_textures_v2(void) { return lab_mode()=='D' || lab_mode()=='E'; }
static inline int lab_gpu_enabled(void) { return lab_textures_v2(); }
static inline int lab_pool_enabled(void) { return 0; }
static inline const char *lab_profile(void) {
    const char *p=getenv("DM_LAB_PROFILE");
    return p && strlen(p)==8 && strspn(p,"0123456789abcdefABCDEF")==8 ? p : "0";
}
// Keep surface eligibility separate from the bypass being tested.
static inline int lab_surface(unsigned target,unsigned levels,unsigned layers,uint64_t bytes) {
    return target==4 && levels==1 && layers>=8 && bytes>=(24u<<20);
}
static inline int lab_direct(char mode,int offer) {
    (void)mode; (void)offer; return 0;
}
static inline int lab_trace_begin(const char *name) {
#ifdef __ANDROID__
    if (ATrace_isEnabled()) { ATrace_beginSection(name); return 1; }
#else
    (void)name;
#endif
    return 0;
}
static inline void lab_trace_end(int token) {
#ifdef __ANDROID__
    if (token) ATrace_endSection();
#else
    (void)token;
#endif
}

typedef struct {
    uint64_t ns,frames,over50,peak,display_over50,display_peak;
    uint64_t sample_ns,sample_frames,sample_late,sample_peak;
    uint32_t windows,valid,armed;
} lab_totals;

// Keep completed foreground windows only. The first window can straddle
// setup and 3D play, including after returning from the menu.
static inline int lab_append(lab_totals *a,int play,uint64_t ns,uint64_t frames,
                             unsigned late,uint64_t peak,int timing,unsigned slow,uint64_t gap) {
    if (!play || !frames || !ns) { a->armed=0; return 0; }
    if (!a->armed) { a->armed=1; return 0; }
    if (!a->windows) a->valid=1;
    a->windows++;
    a->ns+=ns; a->frames+=frames; a->over50+=late;
    if (peak>a->peak) a->peak=peak;
    // Freeze the first six complete five-second windows. A longer menu
    // return or an easy stretch at the end cannot dilute this comparison.
    if (a->windows==6) {
        a->sample_ns=a->ns; a->sample_frames=a->frames;
        a->sample_late=a->over50; a->sample_peak=a->peak;
    }
    if (!timing) a->valid=0;
    else {
        a->display_over50+=slow;
        if (gap>a->display_peak) a->display_peak=gap;
    }
    return 1;
}
