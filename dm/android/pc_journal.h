// Shared by the Android replay and the host/ARM64 tests. All journal and
// scheduling state belongs to the replay lock. The snapshot worker sees only
// its own request and never takes the replay lock.
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <errno.h>

#define PC_SECOND 1000000000ull
enum { PC_EVERY = 64, PC_RETRY_CAP = 64, PC_RETRY_FRAMES = 120 };
typedef struct {
    uint64_t since, last;
    unsigned int count;
} pc_schedule;

// A paced checkpoint may leave small growth on disk's old generation. Even
// one compile must eventually request a full growth check. Do not reset its
// age when more pipelines arrive. No I/O or worker creation on a clean tick.
static inline void pc_note(pc_schedule *s, unsigned weight, uint64_t now) {
    if (!s->since) s->since = now;
    if (s->count < PC_EVERY) s->count += weight;
}
static inline int pc_due(const pc_schedule *s, uint64_t now) {
    if (!s->since || (s->last && now - s->last < 30 * PC_SECOND)) return 0;
    if (now - s->since >= 120 * PC_SECOND) return 2;
    return s->count >= PC_EVERY;
}
static inline void pc_issued(pc_schedule *s, int kind, uint64_t now) {
    s->last = now;
    if (kind) s->count = 0;
    if (kind == 2) s->since = 0;
}

// The two on-device journals are fixed-size records without a header.
// Truncate only a torn suffix, before the first append after open/reopen.
// Use a single unbuffered write. A short write closes the file so its
// incomplete record is trimmed on retry, even after process death.
static inline int pc_append(FILE **out, FILE *(*opener)(const char *),
                            const void *record, size_t bytes) {
    if (!*out) {
        FILE *f = opener("ab");
        if (!f) return 0;
        struct stat st;
        if (fstat(fileno(f), &st) || !S_ISREG(st.st_mode) ||
            (st.st_size % (off_t)bytes &&
             ftruncate(fileno(f), st.st_size - st.st_size % (off_t)bytes))) {
            fclose(f);
            return 0;
        }
        *out = f;
    }
    ssize_t n;
    do { n = write(fileno(*out), record, bytes); } while (n < 0 && errno == EINTR);
    if (n == (ssize_t)bytes) return 1;
    fclose(*out);
    *out = NULL;
    return 0;
}

// Local compute records are fixed-width hex plus LF. Supplied seeds can
// have CRLF or an unterminated last line. Use the same rule for lean copies.
static inline int pc_compute_line(const char *line, int seed) {
    return strcspn(line, "\r\n") == 16 && (seed || line[16] == '\n') &&
           strspn(line, "0123456789abcdefABCDEF") == 16;
}

// Bounded outage buffer. No scan or copy during normal successful appends.
enum { PC_RETRY_HIGH = PC_RETRY_CAP * 3 / 4 };
typedef struct { unsigned head, count, delay, dropped, probed; } pc_backlog;
static inline int pc_queued(const pc_backlog *q, const void *storage, const void *r, size_t bytes) {
    const unsigned char *data = storage;
    for (unsigned i = 0; i < q->count; i++)
        if (!memcmp(data + ((q->head + i) % PC_RETRY_CAP) * bytes, r, bytes)) return 1;
    return 0;
}

// A loading burst can fill the queue before the next present. Give a fresh
// record one early write attempt at high water, then respect the frame delay
// on failure. On recovery write fresh records directly while old ones drain.
// The caller adds the key to its listed set only when this write succeeded.
static inline int pc_append_live(pc_backlog *q, const void *storage, FILE **out,
                                 FILE *(*opener)(const char *), const void *r, size_t bytes) {
    if (!q->count) return pc_append(out, opener, r, bytes);
    if (q->delay && (q->probed || q->count < PC_RETRY_HIGH)) return 0;
    if (pc_queued(q, storage, r, bytes)) return 0;
    int ok = pc_append(out, opener, r, bytes);
    q->probed = !ok;
    q->delay = ok ? 0 : PC_RETRY_FRAMES;
    return ok;
}
static inline int pc_defer(pc_backlog *q, void *storage, const void *r, size_t bytes) {
    unsigned char *data = storage;
    if (pc_queued(q, storage, r, bytes)) return 0;
    if (q->count == PC_RETRY_CAP) { q->dropped++; return -1; }
    memcpy(data + ((q->head + q->count) % PC_RETRY_CAP) * bytes, r, bytes);
    if (!q->count++) { q->delay = PC_RETRY_FRAMES; q->probed = 0; }
    return 1;
}
static inline int pc_retry_due(pc_backlog *q) {
    if (!q->count) return 0;
    if (q->delay) { q->delay--; return 0; }
    return 1;
}
static inline void pc_retried(pc_backlog *q, int ok) {
    q->probed = !ok;
    q->delay = ok ? 0 : PC_RETRY_FRAMES;
    if (!ok) return;
    q->count--;
    q->head = (q->head + 1) % PC_RETRY_CAP;
}

// Replace a deduplicated journal or a complete driver snapshot only after
// all writes and the final close succeed. Never truncate the previous copy.
static inline int pc_replace(const char *path, const void *data, size_t bytes) {
    char tmp[736];
    int len = snprintf(tmp, sizeof tmp, "%s.new", path);
    if (len < 0 || (size_t)len >= sizeof tmp) return 0;
    FILE *f = fopen(tmp, "wb");
    if (!f) return 0;
    int ok = !bytes || fwrite(data, 1, bytes, f) == bytes;
    if (fclose(f) == 0 && ok && !rename(tmp, path)) return 1;
    remove(tmp);
    return 0;
}
