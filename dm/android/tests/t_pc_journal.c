#define _POSIX_C_SOURCE 200809L
#include "../pc_journal.h"
#include <assert.h>
#include <stdlib.h>
static char file[80] = "/tmp/ocarina-test-XXXXXX";
static int unavailable, attempts;
static FILE *open_list(const char *mode) { ++attempts; return unavailable ? NULL : fopen(file, mode); }

static void journal(size_t width) {
    FILE *f = NULL;
    unsigned char data[128], got[128];
    for (unsigned i = 0; i < sizeof data; ++i) data[i] = (unsigned char)(17 + i);
    for (size_t cut = 0; cut < width; ++cut) {
        assert(pc_replace(file, data, width + cut));
        unavailable = 1;
        assert(!pc_append(&f, open_list, data + width, width) && !f);
        unavailable = 0;
        assert(pc_append(&f, open_list, data + width, width));
        assert(!fclose(f));
        f = open_list("rb");
        assert(f && fread(got, 1, sizeof got, f) == 2 * width);
        assert(!memcmp(got, data, 2 * width));
        assert(!fclose(f));
        f = NULL;
    }
    // Temp file cannot be created. The last completed file survives.
    char tmp[100];
    snprintf(tmp, sizeof tmp, "%s.new", file);
    assert(!mkdir(tmp, 0700));
    assert(!pc_replace(file, data, 1));
    assert(!rmdir(tmp));
    f = open_list("rb");
    assert(f && fread(got, 1, sizeof got, f) == 2 * width);
    assert(!memcmp(got, data, 2 * width));
    assert(!fclose(f));
}
// Simulate a burst without a single present. The first append fails. An
// early recovery should keep accepting new keys with a non-empty queue.
static void burst(int recover) {
    assert(pc_replace(file, NULL, 0));
    pc_backlog q = {0};
    FILE *out = NULL;
    int pending[PC_RETRY_CAP];
    attempts = 0;
    for (int i = 0; i < PC_RETRY_CAP; ++i) {
        unavailable = !recover || !i;
        int ok = pc_append_live(&q, pending, &out, open_list, &i, sizeof i);
        assert(ok == (recover && i >= PC_RETRY_HIGH));
        if (!ok) assert(pc_defer(&q, pending, &i, sizeof i) == 1);
    }
    assert(attempts == 2 && !q.dropped);
    assert(q.count == (unsigned)(recover ? PC_RETRY_HIGH : PC_RETRY_CAP));
    int duplicate = 0;
    assert(!pc_append_live(&q, pending, &out, open_list, &duplicate, sizeof duplicate));
    assert(!pc_defer(&q, pending, &duplicate, sizeof duplicate));
    unavailable = 0;
    if (!recover) {
        for (int i = 0; i < PC_RETRY_FRAMES; ++i) assert(!pc_retry_due(&q));
    }
    while (q.count) {
        assert(pc_retry_due(&q));
        assert(pc_append(&out, open_list, pending + q.head, sizeof *pending));
        pc_retried(&q, 1);
    }
    assert(out && !fclose(out));
    FILE *in = open_list("rb");
    assert(in);
    int seen[PC_RETRY_CAP] = {0};
    for (int i = 0; i < PC_RETRY_CAP; ++i) {
        int k;
        assert(fread(&k, sizeof k, 1, in) == 1);
        assert(k >= 0 && k < PC_RETRY_CAP && !seen[k]);
        seen[k] = 1;
    }
    assert(fgetc(in) == EOF && !ferror(in) && !fclose(in));
}
int main(void) {
    int fd = mkstemp(file);
    assert(fd >= 0 && !close(fd));
    journal(17); journal(53);
    burst(0); burst(1);
    assert(!unlink(file));
    assert(pc_compute_line("0123456789ABCDef\n", 0));
    assert(!pc_compute_line("0123456789ABCDef", 0));
    assert(!pc_compute_line("0123456789ABCDef\r\n", 0));
    assert(pc_compute_line("0123456789ABCDef", 1));
    assert(pc_compute_line("0123456789ABCDef\r\n", 1));
    assert(!pc_compute_line("0123456789ABCDEg\n", 0));
    assert(!pc_compute_line("1234\n", 1));
    pc_schedule s = {0};
    uint64_t start = 4 * PC_SECOND;
    assert(!pc_due(&s, start));
    pc_note(&s, 1, start);
    assert(!pc_due(&s, start + 119 * PC_SECOND));
    assert(pc_due(&s, start + 120 * PC_SECOND) == 2);
    pc_issued(&s, 2, start + 120 * PC_SECOND);
    assert(!pc_due(&s, start + 240 * PC_SECOND));
    start += 300 * PC_SECOND;
    pc_note(&s, PC_EVERY, start);
    assert(pc_due(&s, start) == 1);
    pc_issued(&s, 0, start);  // worker creation failed, still owed
    assert(!pc_due(&s, start + 29 * PC_SECOND));
    assert(pc_due(&s, start + 30 * PC_SECOND) == 1);
    pc_issued(&s, 1, start + 30 * PC_SECOND);
    pc_note(&s, 1, start + 75 * PC_SECOND);
    assert(pc_due(&s, start + 120 * PC_SECOND) == 2);
    pc_backlog q = {0};
    int buf[PC_RETRY_CAP];
    for (int i = 0; i < PC_RETRY_CAP; ++i) {
        assert(pc_defer(&q, buf, &i, sizeof i) == 1);
        assert(!pc_defer(&q, buf, &i, sizeof i));
    }
    int next = PC_RETRY_CAP;
    assert(pc_defer(&q, buf, &next, sizeof next) == -1 && q.dropped == 1);
    for (int attempt = 0; attempt < 2; ++attempt) {
        for (int i = 0; i < PC_RETRY_FRAMES; ++i) assert(!pc_retry_due(&q));
        assert(pc_retry_due(&q) && buf[q.head] == 0);
        pc_retried(&q, attempt);
    }
    assert(pc_defer(&q, buf, &next, sizeof next) == 1);
    for (int i = 1; i <= PC_RETRY_CAP; ++i) {
        assert(pc_retry_due(&q) && buf[q.head] == i);
        pc_retried(&q, 1);
    }
    assert(!pc_retry_due(&q));
    puts("PASS: torn journal suffixes, retry and wraparound, snapshot replacement and sparse checkpoints");
    return 0;
}
