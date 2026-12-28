#define _POSIX_C_SOURCE 200809L
#include "../pc_journal.h"
#include <assert.h>
#include <stdlib.h>
static char file[80] = "/tmp/ocarina-test-XXXXXX";
static int unavailable;
static FILE *open_list(const char *mode) { return unavailable ? NULL : fopen(file, mode); }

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
int main(void) {
    int fd = mkstemp(file);
    assert(fd >= 0 && !close(fd));
    journal(17); journal(53);
    assert(!unlink(file));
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
