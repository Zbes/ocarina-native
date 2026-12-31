// The backing file is unlinked and its offsets are assigned afresh each run.
// Remember only costly descriptor shapes. A hit can prioritize a read of the
// *current* verified file piece, never supply its address or any texture data.
// The caller serializes table access. File operations use a worker-local copy.
#pragma once
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

enum {
    UP_HISTORY_WAYS = 4, UP_HISTORY_BUCKETS = 32,
    UP_HISTORY_CAP = UP_HISTORY_BUCKETS * UP_HISTORY_WAYS,
    UP_HISTORY_MAX = 15, UP_HISTORY_QUIET = 8,
    UP_HISTORY_WORDS = 4 + 2 * UP_HISTORY_CAP
};
typedef struct { uint64_t key; unsigned score, quiet; } up_history_item;
typedef struct {
    unsigned count;
    up_history_item slots[UP_HISTORY_CAP];
} up_shape_history;

// Session-only predictions learn from actual uploads. Never train on
// speculative registrations, hold a file offset or change the v1 cache.
enum { UP_ORDER_CAP=128, UP_ORDER_TTL=60 };
typedef struct { uint64_t from,to; unsigned strength; } up_order_edge;
typedef struct {
    up_order_edge edges[UP_ORDER_CAP];
    uint64_t previous,frame;
} up_order;
static inline int up_order_note(up_order *o, uint64_t key, uint64_t frame) {
    if (!key) return 0;
    uint64_t prev=o->previous;
    int paired=prev && prev!=key && frame>=o->frame && frame-o->frame<=UP_ORDER_TTL;
    if (paired) {
        up_order_edge *e=&o->edges[prev%UP_ORDER_CAP];
        if (e->from==prev && e->to==key) {
            if (e->strength<3) ++e->strength;
        } else if (e->from==prev && e->strength>1) --e->strength;
        else *e=(up_order_edge){prev,key,1};
    }
    o->previous=key;
    o->frame=frame;
    return paired;
}
static inline int up_order_predict(const up_order *o, uint64_t key, uint64_t frame) {
    if (!key || !o->previous || frame<o->frame || frame-o->frame>UP_ORDER_TTL) return 0;
    const up_order_edge *e=&o->edges[o->previous%UP_ORDER_CAP];
    return e->from==o->previous && e->to==key;
}

// Session-local measurements have a different lifetime from the persisted
// cost history. Do not punish late jobs, I/O errors, memory-pressure purges
// or dirty data. Only *completed* work evicted or released unused is a miss.
enum { UP_YIELD_CAP=256 };
typedef struct { uint64_t key, next; int balance; } up_yield_entry;
typedef struct { up_yield_entry slot[UP_YIELD_CAP]; } up_yield_table;
static inline int up_yield_score(const up_yield_table *y, uint64_t key) {
    const up_yield_entry *e=&y->slot[key%UP_YIELD_CAP];
    return e->key==key ? e->balance : 0;
}
static inline unsigned up_yield_wait(int balance) {
    return balance<=-5 ? 240u : balance<=-2 ? 30u << (unsigned)(-2-balance) : 0;
}
static inline void up_yield_record(up_yield_table *y, uint64_t key, int hit, uint64_t frame) {
    up_yield_entry *e=&y->slot[key%UP_YIELD_CAP];
    if (!key) return;
    if (e->key!=key) *e=(up_yield_entry){key,0,0};
    if (hit) {
        // One verified recovery clears a penalty immediately. Positive
        // credit decays on unused copies, so a hot shape can cool again.
        e->balance=e->balance<1 ? 2 : e->balance>=4 ? 6 : e->balance+2;
        e->next=0;
    } else {
        if (e->balance>-5) --e->balance;
        e->next=frame+up_yield_wait(e->balance);
    }
}
static inline int up_yield_defer(const up_yield_table *y, uint64_t key, uint64_t frame) {
    const up_yield_entry *e=&y->slot[key%UP_YIELD_CAP];
    return key && e->key==key && e->balance<=-2 && frame<e->next;
}
static inline void up_yield_probe(up_yield_table *y, uint64_t key, uint64_t frame) {
    // Charge one probe only after successful admission. A full queue
    // must not postpone the next chance to recover.
    up_yield_entry *e=&y->slot[key%UP_YIELD_CAP];
    if (e->key==key && e->balance<=-2) e->next=frame+up_yield_wait(e->balance);
}
static inline int up_order_confident(const up_order *o, uint64_t key, uint64_t frame) {
    return up_order_predict(o,key,frame) && frame-o->frame<=12 &&
        o->edges[o->previous%UP_ORDER_CAP].strength>=2;
}

// Numeric fields only. In particular do not hash a struct with padding,
// addresses, pool IDs or pointers. No part of this key is used for rendering.
static inline uint64_t up_history_mix(uint64_t h, uint64_t v) {
    h = (h ^ v) * UINT64_C(0x9e3779b97f4a7c15);
    return h ^ (h >> 32);
}
static inline uint64_t up_history_key(unsigned width, unsigned height, unsigned depth,
                                      unsigned format, unsigned target, unsigned levels,
                                      uint64_t bytes, uint64_t layer_size) {
    if (!width || !height || !levels || !bytes) return 0;
    uint64_t h = up_history_mix(1, ((uint64_t)width << 32) | height);
    h = up_history_mix(h, ((uint64_t)depth << 32) | format);
    h = up_history_mix(h, ((uint64_t)target << 32) | levels);
    h = up_history_mix(up_history_mix(h, bytes), layer_size);
    return h ? h : 1;
}
static inline uint64_t up_history_id(const char *title, const char *build) {
    if (!title || !*title || !build || !*build) return 0;
    uint64_t h = 1;
    for (; *title; ++title) h = up_history_mix(h, (unsigned char)*title);
    h = up_history_mix(h, 0);
    for (; *build; ++build) h = up_history_mix(h, (unsigned char)*build);
    return h ? h : 1;
}
// A rebuild does not change the meaning of a descriptor's cost. Bump this
// domain when the shape key, scoring policy or supported game profile changes.
// The on-disk format itself is checked separately by up_history_decode.
static inline uint64_t up_history_profile(void) {
    return up_history_id("ocarina-native", "texture-shape-v1");
}
static inline unsigned up_history_bucket(uint64_t key) {
    return (unsigned)(key % UP_HISTORY_BUCKETS) * UP_HISTORY_WAYS;
}
static inline unsigned up_history_score(const up_shape_history *h, uint64_t key) {
    if (!key) return 0;
    const up_history_item *bucket = &h->slots[up_history_bucket(key)];
    for (unsigned i = 0; i < UP_HISTORY_WAYS; ++i)
        if (bucket[i].key == key) return bucket[i].score;
    return 0;
}

// One slow copy qualifies on the next launch. Prefer repeat offenders, but
// avoid treating one fast, possibly preloaded copy as negative evidence.
// Report changes of priority only so the worker can batch snapshots.
static inline int up_history_observe(up_shape_history *h, uint64_t key, uint64_t copy_ns, long major) {
    if (!key) return 0;
    up_history_item *bucket = &h->slots[up_history_bucket(key)], *s = bucket;
    for (unsigned i = 0; i < UP_HISTORY_WAYS; ++i) {
        up_history_item *p = &bucket[i];
        if (p->key == key) { s = p; break; }
        if (p->score < s->score || (p->score == s->score && p->quiet > s->quiet)) s = p;
    }
    if (major > 0 || copy_ns >= 8000000) {
        unsigned old = s->key == key ? s->score : 0;
        unsigned gain = major > 1 || copy_ns >= 24000000 ? 6 : 4;
        unsigned score = old + gain;
        if (!s->key) ++h->count;
        *s = (up_history_item){key, score < UP_HISTORY_MAX ? score : UP_HISTORY_MAX, 0};
        return old != s->score;
    }
    if (s->key != key || !copy_ns || major < 0) return 0;
    if (copy_ns >= 4000000) { s->quiet = 0; return 0; }
    if (++s->quiet < UP_HISTORY_QUIET) return 0;
    s->quiet = 0;
    if (!--s->score) { s->key = 0; --h->count; }
    return 1;
}

// Fixed-size, native-endian cache. Version/byte-order marker, profile identity,
// occupied count, shape/score pairs and a check word. Reject the whole cache
// on malformed metadata. Never deserialize offsets, sizes or allocations.
#define UP_HISTORY_V1 UINT64_C(0x5550484953540001)
static inline uint64_t up_history_check(const uint64_t *w) {
    uint64_t h = 1;
    for (unsigned i = 0; i < UP_HISTORY_WORDS - 1; ++i) h = up_history_mix(h, w[i]);
    return h;
}
static inline int up_history_decode(up_shape_history *h, const uint64_t *w, uint64_t id) {
    if (!id || w[0] != UP_HISTORY_V1 || w[1] != id || w[2] > UP_HISTORY_CAP ||
        w[UP_HISTORY_WORDS-1] != up_history_check(w)) return 0;
    up_shape_history loaded = {0};
    unsigned count = 0;
    for (unsigned i = 0; i < UP_HISTORY_CAP; ++i) {
        uint64_t key = w[3+2*i], score = w[4+2*i];
        if (!key && !score) continue;
        if (!key || !score || score > UP_HISTORY_MAX ||
            up_history_bucket(key) != i - i % UP_HISTORY_WAYS) return 0;
        for (unsigned j = up_history_bucket(key); j < i; ++j)
            if (w[3+2*j] == key) return 0;
        ++count;
        // Age on load, including entries not sampled during the previous run.
        if (score > 1) {
            loaded.slots[i] = (up_history_item){key, (unsigned)score-1, 0};
            ++loaded.count;
        }
    }
    if (count != w[2]) return 0;
    *h = loaded;
    return 1;
}

// Use the internal directory supplied by Android, not an overridable
// pipeline-cache location. start_host already creates the cache directory.
enum { UP_HISTORY_PATH = 1024 };
static inline int up_history_path(char *path, const char *root, const char *suffix) {
    if (!root || root[0] != '/' || !root[1]) return 0;
    int n = snprintf(path, UP_HISTORY_PATH, "%s/cache/texture-history.v1%s", root, suffix);
    return n > 0 && n < UP_HISTORY_PATH;
}
static inline int up_history_read_words(uint64_t *w, const char *internal_dir) {
    char path[UP_HISTORY_PATH];
    if (!up_history_path(path, internal_dir, "")) return 0;
    int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_NONBLOCK);
    if (fd < 0) return 0;
    struct stat st;
    const size_t bytes = UP_HISTORY_WORDS * sizeof *w;
    size_t n = 0;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size == (off_t)bytes) {
        while (n < bytes) {
            ssize_t got = read(fd, (unsigned char *)w+n, bytes-n);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) break;
            n += (size_t)got;
        }
    }
    close(fd);
    return n == bytes;
}
static inline int up_history_load(up_shape_history *h, const char *internal_dir, uint64_t id) {
    *h = (up_shape_history){0};
    uint64_t w[UP_HISTORY_WORDS];
    return id && up_history_read_words(w, internal_dir) && up_history_decode(h, w, id);
}
static inline int up_history_save(const up_shape_history *h, const char *internal_dir, uint64_t id) {
    char path[UP_HISTORY_PATH], tmp[UP_HISTORY_PATH];
    if (!id || !up_history_path(path, internal_dir, "") ||
        !up_history_path(tmp, internal_dir, ".XXXXXX")) return 0;
    uint64_t w[UP_HISTORY_WORDS] = {UP_HISTORY_V1, id, h->count};
    for (unsigned i = 0; i < UP_HISTORY_CAP; ++i) {
        w[3+2*i] = h->slots[i].key;
        w[4+2*i] = h->slots[i].score;
    }
    w[UP_HISTORY_WORDS-1] = up_history_check(w);
    int fd = mkstemp(tmp);
    if (fd < 0) return 0;
    size_t n = 0;
    while (n < sizeof w) {
        ssize_t sent = write(fd, (const unsigned char *)w+n, sizeof w-n);
        if (sent < 0 && errno == EINTR) continue;
        if (sent <= 0) break;
        n += (size_t)sent;
    }
    if (!close(fd) && n == sizeof w && !rename(tmp, path)) return 1;
    unlink(tmp);
    return 0;
}

enum {
    UP_HISTORY_NONE, UP_HISTORY_CURRENT, UP_HISTORY_IMPORTED, UP_HISTORY_IMPORT_UNSAVED
};
// Only the startup worker calls this, before it publishes its table. The old
// identity was the entire shipped host stamp, including the version suffix.
// These files contain only shape priorities. The texture and order caches
// have their own identities and validation.
static inline int up_history_restore(up_shape_history *h, const char *internal_dir, uint64_t id) {
    *h = (up_shape_history){0};
    uint64_t w[UP_HISTORY_WORDS];
    if (!id || !up_history_read_words(w, internal_dir)) return UP_HISTORY_NONE;
    if (w[1] == id)
        return up_history_decode(h, w, id) ? UP_HISTORY_CURRENT : UP_HISTORY_NONE;
    const uint64_t prior = up_history_id("ocarina-native", "5765ca2d75ab (v1.80.4)");
    if (id != up_history_profile() || !up_history_decode(h, w, prior)) return UP_HISTORY_NONE;
    // Replace the single file atomically even if no new uploads are observed.
    // A failed write leaves the old file available for the next launch.
    return up_history_save(h, internal_dir, id) ? UP_HISTORY_IMPORTED : UP_HISTORY_IMPORT_UNSAVED;
}
