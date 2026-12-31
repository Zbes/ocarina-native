#pragma once
#include <stddef.h>
#include <string.h>

// 17-byte compute keys: own list, scheduled seed, cached seed. An older seed
// marker says nothing about the new dispatch-base flag. Promote just the
// network keys, also keeping their pipelines live as we do for the own list.
// No disk journal or seed digest changes. Each key occurs once in ck_load.
static inline size_t npu_promote_keys(char *keys, size_t scheduled, size_t full, size_t *own,
                                      int (*network)(const char *)) {
    size_t front = 0;
    for (size_t i = 0; i < full; i++) {
        char *key = keys + i * 17;
        if (!network(key)) continue;
        if (i >= *own) (*own)++;
        if (i >= scheduled) scheduled++;
        if (i > front) {
            char save[17];
            memcpy(save, key, sizeof save);
            memmove(keys + (front + 1) * 17, keys + front * 17, (i - front) * 17);
            memcpy(keys + front * 17, save, sizeof save);
        }
        front++;
    }
    return scheduled;
}
