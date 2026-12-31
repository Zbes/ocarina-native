// Real file round-trip for the Android worker's first launch after an APK update.
#define _GNU_SOURCE
#include <assert.h>
#include "../texture_history.h"

static void replace_words(const char *path, const uint64_t *w, size_t bytes) {
    int fd = open(path, O_WRONLY | O_TRUNC | O_CLOEXEC);
    assert(fd >= 0);
    assert(write(fd, w, bytes) == (ssize_t)bytes);
    assert(!close(fd));
}

static void rejected(const char *dir) {
    up_shape_history empty = {0};
    up_shape_history got;
    memset(&got, 0xa5, sizeof got);
    assert(up_history_restore(&got, dir, up_history_profile()) == UP_HISTORY_NONE);
    assert(got.count == empty.count);
    for (unsigned i = 0; i < UP_HISTORY_CAP; ++i)
        assert(!got.slots[i].key && !got.slots[i].score && !got.slots[i].quiet);
}

int main(void) {
    char dir[] = "/tmp/ocarina-history-upgrade-XXXXXX";
    char cache[UP_HISTORY_PATH], path[UP_HISTORY_PATH];
    assert(mkdtemp(dir));
    int n = snprintf(cache, sizeof cache, "%s/cache", dir);
    assert(n > 0 && (size_t)n < sizeof cache && !mkdir(cache, 0700));
    assert(up_history_path(path, dir, ""));
    const uint64_t prior = up_history_id("ocarina-native", "5765ca2d75ab (v1.80.4)");
    const uint64_t stable = up_history_profile();
    const uint64_t other = up_history_id("another-title", "texture-shape-v1");
    assert(stable == up_history_id("ocarina-native", "texture-shape-v1"));
    assert(prior && stable && prior != stable && stable != other);
    up_shape_history h = {0}, got = {0};
    uint64_t key = up_history_key(1024, 512, 8, 6, 4, 1, 8388608, 1048576);
    assert(up_history_observe(&h, key, 100000000, 1));
    assert(up_history_score(&h, key) == 6);
    rejected(dir);
    assert(up_history_save(&h, dir, prior));
    assert(!up_history_load(&got, dir, stable));
    assert(up_history_restore(&got, dir, other) == UP_HISTORY_NONE && !got.count);
    assert(up_history_restore(&got, dir, stable) == UP_HISTORY_IMPORTED);
    assert(got.count == 1 && up_history_score(&got, key) == 5);
    // No new training is needed for the atomic rewrite to survive a restart.
    assert(!up_history_load(&got, dir, prior));
    assert(up_history_restore(&got, dir, stable) == UP_HISTORY_CURRENT);
    assert(got.count == 1 && up_history_score(&got, key) == 4);
    assert(up_history_observe(&got, key, 120000000, 0));
    assert(up_history_save(&got, dir, stable));
    assert(up_history_restore(&got, dir, stable) == UP_HISTORY_CURRENT);
    assert(up_history_score(&got, key) == 9);
    up_shape_history empty = {0};
    assert(up_history_save(&empty, dir, stable));
    assert(up_history_restore(&got, dir, stable) == UP_HISTORY_CURRENT && !got.count);

    const uint64_t unrelated[] = {
        other, up_history_id("another-title", "5765ca2d75ab (v1.80.4)"),
        up_history_id("ocarina-native", "5765ca2d75ab"),
        up_history_id("ocarina-native", "5765ca2d75ab+dirty (v1.80.4)"),
        up_history_id("ocarina-native", "texture-shape-v2")
    };
    for (unsigned i = 0; i < sizeof unrelated / sizeof *unrelated; ++i) {
        assert(up_history_save(&h, dir, unrelated[i]));
        rejected(dir);
        assert(up_history_load(&got, dir, unrelated[i]));
    }
    for (unsigned i = 0; i < 2; ++i) {
        uint64_t w[UP_HISTORY_WORDS];
        assert(up_history_save(&h, dir, i ? stable : prior));
        assert(up_history_read_words(w, dir));
        replace_words(path, w, sizeof w - 1);
        rejected(dir);
        w[UP_HISTORY_WORDS-1] ^= 1;
        replace_words(path, w, sizeof w);
        rejected(dir);
        // A valid check word alone cannot authorize a malformed shape score.
        w[4 + 2 * up_history_bucket(key)] = UP_HISTORY_MAX + 1;
        w[UP_HISTORY_WORDS-1] = up_history_check(w);
        replace_words(path, w, sizeof w);
        rejected(dir);
    }
    assert(!unlink(path) && !rmdir(cache) && !rmdir(dir));
    puts("PASS: 1.8.4 texture history migration, stable reload, newer state and foreign/corrupt rejection");
    return 0;
}
