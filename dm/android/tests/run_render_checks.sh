#!/usr/bin/env bash
# Linux host with Vulkan headers. Set CHECK_ARM64=1 for an extra QEMU run.
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if [[ ${CHECK_ARM64:-0} == 1 ]]; then
    mkdir "$tmp/include"
    ln -s /usr/include/vulkan "$tmp/include/vulkan"
    ln -s /usr/include/vk_video "$tmp/include/vk_video"
fi
flags=(-std=c11 -O2 -Wall -Wextra -Werror)
for t in c2_rows rec_group stage_window pc_journal pw_recent draw_layout temporal_probe; do
    src="dm/android/tests/t_$t.c"
    cc "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie "$src" -lm -o "$tmp/$t"
    "$tmp/$t"
    if [[ ${CHECK_ARM64:-0} == 1 ]]; then
        aarch64-linux-gnu-gcc "${flags[@]}" -I"$tmp/include" -static "$src" -lm -o "$tmp/arm-$t"
        qemu-aarch64 "$tmp/arm-$t"
    fi
done
