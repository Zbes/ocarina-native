#!/usr/bin/env bash
# Host sanitizers plus the AArch64 fast path. Run with bash from the repository.
set -euo pipefail
cd "$(dirname "$0")/../../.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
src="dm/android/tests/t_upload_stripes.c dm/gfx/nvn/nvn_tex.c dm/gfx/tex/nvn_deswizzle.c"
cc -std=gnu11 -O2 -pthread -fno-omit-frame-pointer -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all $src -lm -o "$tmp/stripes"
"$tmp/stripes"
"$tmp/stripes" fail
aarch64-linux-gnu-gcc -std=gnu11 -O2 -static -fsigned-char -march=armv8.2-a+lse -pthread $src -lm -o "$tmp/arm"
qemu-aarch64 "$tmp/arm"
qemu-aarch64 "$tmp/arm" fail
async_src="dm/android/tests/t_texture_async.c dm/gfx/nvn/nvn_tex.c dm/gfx/tex/nvn_deswizzle.c"
cc -std=gnu11 -O2 -pthread -fno-omit-frame-pointer -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all $async_src -lm -o "$tmp/async"
"$tmp/async"
aarch64-linux-gnu-gcc -std=gnu11 -O2 -static -fsigned-char -march=armv8.2-a+lse -pthread $async_src -lm -o "$tmp/async-arm"
qemu-aarch64 "$tmp/async-arm"
seg_src="dm/android/tests/t_texture_segments.c dm/gfx/nvn/nvn_tex.c dm/gfx/tex/nvn_deswizzle.c"
cc -std=gnu11 -O2 -pthread -fno-omit-frame-pointer -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all $seg_src -lm -o "$tmp/segments"
"$tmp/segments"
aarch64-linux-gnu-gcc -std=gnu11 -O2 -static -fsigned-char -march=armv8.2-a+lse -pthread $seg_src -lm -o "$tmp/segments-arm"
qemu-aarch64 "$tmp/segments-arm"
for test in history_upgrade history_worker; do
    sources=("dm/android/tests/t_$test.c")
    if [[ $test == history_worker ]]; then
        sources+=(dm/gfx/nvn/nvn_tex.c dm/gfx/tex/nvn_deswizzle.c)
    fi
    cc -std=gnu11 -O2 -pthread -fno-omit-frame-pointer -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all "${sources[@]}" -lm -o "$tmp/$test"
    "$tmp/$test"
    aarch64-linux-gnu-gcc -std=gnu11 -O2 -static -fsigned-char -march=armv8.2-a+lse -pthread "${sources[@]}" -lm -o "$tmp/$test-arm"
    qemu-aarch64 "$tmp/$test-arm"
done
