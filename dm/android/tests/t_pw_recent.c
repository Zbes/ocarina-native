// cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_pw_recent.c -o /tmp/t_pw_recent && /tmp/t_pw_recent
#include "../pw_recent.h"
#include <assert.h>

enum { N = 192, WIDTH = 4 };
static uint8_t keys[N][WIDTH];
static void reset(void) {
    for (unsigned i = 0; i < N; ++i) {
        keys[i][0] = 42; keys[i][1] = (uint8_t)i; keys[i][2] = 0; keys[i][3] = 17;
    }
}
static int norm(uint8_t *r) {
    if (r[0] != 42 || r[3] != 17) return 0;
    r[2] = 0;
    return 1;
}
static FILE *history(unsigned start, unsigned count) {
    FILE *f = tmpfile();
    assert(f);
    // Reverse order and varying dynamic state should not change tie order.
    while (count) {
        uint8_t r[] = {42, (uint8_t)(start + --count), 99, 17};
        assert(fwrite(r, 1, WIDTH, f) == WIDTH);
    }
    return f;
}
static pw_history run(FILE *latest, FILE *prior) {
    reset();
    if (latest) rewind(latest);
    if (prior) rewind(prior);
    pw_history h = pw_recent_rank((uint8_t *)keys, N, WIDTH, latest, prior, norm);
    if (latest) fclose(latest);
    if (prior) fclose(prior);
    return h;
}
static size_t pos;
static void expect(unsigned first, unsigned end) {
    for (unsigned i = first; i < end; ++i) {
        uint8_t r[] = {42, (uint8_t)i, 0, 17};
        assert(pos < N && !memcmp(keys[pos], r, WIDTH));
        ++pos;
    }
    if (pos == N) pos = 0;
}

int main(void) {
    reset();
    FILE *last = history(64, 96), *prior = history(16, 96);
    rewind(last); rewind(prior);
    pw_history route = pw_recent_plan((uint8_t *)keys, N, WIDTH, last, prior, norm, 1);
    assert(route.latest == 96 && route.prior == 96 && route.repeated == 48);
    for (unsigned i = 0; i < 96; i++) assert(keys[i][1] == 159-i);
    pos = 96;
    expect(16, 64); expect(0, 16); expect(160, N);
    reset();
    assert(fseek(last, 0, SEEK_END) == 0 && fputc(42, last) != EOF);
    rewind(last); rewind(prior);
    route = pw_recent_plan((uint8_t *)keys, N, WIDTH, last, prior, norm, 1);
    assert(!route.latest && route.prior == 96 && !route.repeated);
    expect(16, 112); expect(0, 16); expect(112, N);
    fclose(last); fclose(prior);
    pw_history h = run(history(64, 96), history(16, 96));
    assert(h.latest == 96 && h.prior == 96 && h.repeated == 48);
    expect(64, 112); expect(112, 160); expect(16, 64); expect(0, 16); expect(160, N);

    // Recent only, with 32 unknown records. No history record can add a key.
    h = run(history(128, 96), NULL);
    assert(h.latest == 64 && !h.prior && !h.repeated);
    expect(128, N); expect(0, 128);

    for (int bad = 0; bad < 5; ++bad) {
        FILE *f = history(64, bad == 0 ? 63 : 96);
        if (bad == 1) assert(fputc(42, f) != EOF);    // torn tail after enough matches
        if (bad == 2) assert(fwrite("xxxx", 1, WIDTH, f) == WIDTH);
        if (bad == 3) { fclose(f); f = NULL; }
        if (bad == 4) {
            fclose(f); f = history(64, 63);
            uint8_t same[] = {42, 64, 4, 17};
            for (int i = 0; i < 10; ++i) assert(fwrite(same, 1, WIDTH, f) == WIDTH);
        }
        h = run(f, history(16, 96));
        assert(!h.latest && h.prior == 96 && !h.repeated);
        expect(16, 112); expect(0, 16); expect(112, N);
    }
    h = run(history(0, PW_HISTORY_LIMIT + 1), NULL);
    assert(!h.latest && !h.prior && !h.repeated);
    expect(0, N);
    h = run(NULL, NULL);
    assert(!h.latest && !h.prior && !h.repeated);
    expect(0, N);
    puts("PASS: recent pipeline reuse, stable ties, incomplete and oversized histories");
    return 0;
}
