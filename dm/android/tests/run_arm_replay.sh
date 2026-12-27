#!/usr/bin/env bash
# Linux from the checkout. Requires Vulkan headers, AArch64 GCC and qemu-user.
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_pw_load.c -o "$tmp/t_pw_load"
"$tmp/t_pw_load"
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie dm/android/tests/t_idx_copy.c -o "$tmp"/t_idx_copy
"$tmp"/t_idx_copy
aarch64-linux-gnu-gcc -std=c11 -O2 -Wall -Wextra -Werror -static -march=armv8.2-a+lse dm/android/tests/t_idx_copy.c -o "$tmp"/t_idx_copy_arm
qemu-aarch64 "$tmp"/t_idx_copy_arm
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_rec_batch.c -o "$tmp"/t_rec_batch
"$tmp"/t_rec_batch
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_set_repeat.c -o "$tmp"/t_set_repeat
"$tmp"/t_set_repeat
DM_VK_SET_REPEAT=0 "$tmp"/t_set_repeat off
"$tmp"/t_set_repeat safe
for opt in 1 2; do
    for path in dm/gfx/tests/t_tex_layout.c dm/gfx/tex/tests/t_tex.c; do
        bin="$tmp/$(basename "$path" .c)-O$opt"
        aarch64-linux-gnu-gcc -std=gnu11 -O"$opt" -static -march=armv8.2-a+lse -fsigned-char \
            "$path" dm/gfx/nvn/nvn_tex.c dm/gfx/tex/nvn_deswizzle.c -lm -o "$bin"
        qemu-aarch64 "$bin" > "$bin.log"
        tail -n 1 "$bin.log"
    done
done
echo "PASS: AArch64 texture layout and deswizzle checks at -O1 and -O2"
