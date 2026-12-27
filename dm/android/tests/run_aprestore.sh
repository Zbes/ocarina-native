#!/bin/sh
# Run the real submission / handover functions with a deterministic fake driver.
set -eu
cd "$(dirname "$0")"
d=$(mktemp -d)
trap 'rm -rf "$d"' EXIT
sed -n '
  /^typedef struct { pipe_t res;.*} apw_t;/p
  /^typedef struct { pipe_key k;.*} apw_rec;/,/^}/p
  /^static void apw_unref(/p
  /^static int apw_take(/,/^}/p
  /^static void apw_rec_drain(/,/^}/p
  /^static VkPipeline apw_rec_wait(/,/^}/p
' ../gfx_vk_draw.inc > "$d/handoff.inc"
"${CC:-cc}" -std=c11 -Wall -Wextra -Werror -pthread -g -O1 \
  -fno-omit-frame-pointer -fsanitize=address,undefined -I"$d" t_aprestore.c -o "$d/test"
DM_VK_ASYNC_RESTORE=1 "$d/test"
DM_VK_ASYNC_RESTORE=0 "$d/test" sync
