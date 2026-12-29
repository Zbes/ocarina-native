#include <assert.h>
#include <limits.h>
#include "../pipe_priority.h"

// Two independent FIFO oracles. Deliberately wrap both the slot offsets
// and the unsigned ring counters, with occupancy ranging from 0 to 256.
static void exercise(unsigned start) {
    pipe_priority s;
    pp_init(&s);
    unsigned jobs[PP_CAP] = {0}, order[2][PP_CAP] = {{0}}, in[2] = {0}, out[2] = {0};
    unsigned head = start, tail = start, streak = 0, id = 0, rng = 17;
    for (unsigned tick = 0; tick < 100000 || head != tail; ++tick) {
        rng = rng * 1664525u + 1013904223u;
        unsigned count = head - tail;
        if (tick < 100000 && count < PP_CAP &&
            (!count || tick < PP_CAP || (rng >> 24) > (tick % 4096 < 2048 ? 60u : 190u))) {
            unsigned lane = (rng >> 16 & 7) != 0;
            if (!count) { pp_init(&s); streak = 0; }
            unsigned slot = pp_push(&s, tail, head, lane);
            assert(slot < PP_CAP && !jobs[slot]);
            jobs[slot] = order[lane][in[lane]++ % PP_CAP] = ++id;
            ++head;
        } else {
            unsigned lane = in[1] != out[1] && (streak < PP_BURST || in[0] == out[0]);
            streak = lane ? streak + 1 : 0;
            unsigned slot = pp_pop(&s, tail, head);
            assert(slot < PP_CAP && jobs[slot] && in[lane] > out[lane]);
            assert(jobs[slot] == order[lane][out[lane]++ % PP_CAP]);
            jobs[slot] = 0;
            ++tail;
        }
        assert(s.urgent == in[1] - out[1]);
        assert(head - tail == (in[0]-out[0]) + (in[1]-out[1]));
    }
    assert(head == tail && id > 45000);
}

static uint64_t key_hash(unsigned key) { return nvn_hm_hash(&key, sizeof key); }

static void hints(void) {
    pp_history h = {0}, copy = {0};
    unsigned keys[257];
    for (unsigned i = 0; i < 257; ++i) keys[i] = i;
    assert(!pp_note(&h, 0) && !pp_promote(&h, (uint8_t *)keys, 256, sizeof *keys));
    for (unsigned i = 0; i <= 256; i += 2) assert(pp_note(&h, key_hash(i)));
    assert(!pp_note(&h, key_hash(256)));
    assert(pp_note(&h, key_hash(190)));
    assert(h.hash[0] == key_hash(190) && h.hash[63] == key_hash(130));
    FILE *f = tmpfile();
    assert(f && fwrite(&h, 1, sizeof h - 1, f) == sizeof h - 1);
    rewind(f);
    pp_load(&copy, f);
    assert(!copy.hash[0]);
    rewind(f);
    assert(fwrite(&h, 1, sizeof h, f) == sizeof h);
    rewind(f);
    pp_load(&copy, f);
    assert(!memcmp(&h, &copy, sizeof h));
    assert(pp_promote(&copy, (uint8_t *)keys, 256, sizeof *keys) == 63);
    unsigned n = 0;
    for (unsigned i = 130; i < 256; i += 2) assert(keys[n++] == i);
    for (unsigned i = 0; i < 256; ++i) if (i < 130 || (i & 1)) assert(keys[n++] == i);
    assert(n == 256 && keys[256] == 256);   // a seed suffix stays put
    assert(!fseek(f, 0, SEEK_END) && fputc(0, f) == 0);
    rewind(f);
    pp_load(&copy, f);
    assert(!copy.hash[0]);
    fclose(f);
    assert(!pp_promote(&h, NULL, 1, 1));
    assert(!pp_promote(&h, (uint8_t *)keys, 257, 0));
    assert(!pp_promote(&h, (uint8_t *)keys, 65537, sizeof *keys));
    assert(pp_promote(&h, (uint8_t *)keys, 257, sizeof *keys) == 64 && keys[63] == 256);
}

int main(void) {
    exercise(0);
    exercise(UINT_MAX - 90);
    hints();
    assert(!pp_rotate(0, 1428) && !pp_rotate(100, 1428));
    assert(pp_rotate(64, 0) && pp_rotate(256, 1428) && pp_rotate(96, 320));
    puts("pipeline priority: FIFO, fairness, wrap, history and local-only promotion passed");
    return 0;
}
