#!/usr/bin/env bash
# Compare every vec4 and midpoint byte. Use a full checkout or pass the
# directory with the two reference .comp files for a shallow checkout.
set -euo pipefail
if (( $# > 1 )); then echo "usage: $0 [reference-shaders-dir]" >&2; exit 2; fi
if (( $# == 1 )); then baseline=$(cd "$1" && pwd); fi
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
if (( $# == 0 )); then
    baseline="$tmp/base"
    mkdir "$baseline"
    ref=1dd3e4195db536f353b84c715c6655e8ba0e37a5
    for s in fg_flow.comp fg_warp.comp; do
        git show "$ref:dm/android/shaders/$s" > "$baseline/$s"
    done
fi
for icd in /usr/share/vulkan/icd.d/lvp*.json; do
    if test -f "$icd"; then export VK_ICD_FILENAMES="$icd"; break; fi
done
if test -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json; then
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
fi

for run in baseline current; do
    src=shaders
    if [[ "$run" == baseline ]]; then src="$baseline"; fi
    dst="$tmp/$run"
    mkdir -p "$dst/shaders"
    for variant in fg_flow fg_warp fg_warp8; do
        flags=()
        shader="$src/$variant.comp"
        if [[ "$variant" == fg_warp8 ]]; then
            flags=(-DFG_UNORM=1)
            shader="$src/fg_warp.comp"
        fi
        glslc --target-env=vulkan1.1 -O "${flags[@]}" "$shader" -o "$dst/$variant.spv"
        spirv-val --target-env vulkan1.1 "$dst/$variant.spv"
        glslc --target-env=vulkan1.1 -O -mfmt=c "${flags[@]}" "$shader" -o "$dst/shaders/$variant.comp.inc"
    done
    # Resolve quoted shader includes in the run's private build directory.
    cp "$dst/shaders/fg_flow.comp.inc" "$dst/shaders/fg_legacy.comp.inc"
    cp gfx_vk_fg.inc "$dst/"
    cc -std=c11 -O2 -Wall -Wextra -Werror -I"$dst" -I. tests/t_fg_ab.c -lvulkan -o "$dst/ab"
    "$dst/ab" "$dst/out" 2>&1 | tee "$dst/log"
    if grep -Eq 'VUID-|Validation Error|SYNC-HAZARD' "$dst/log"; then exit 1; fi
done
cmp "$tmp/baseline/out" "$tmp/current/out"
echo "PASS: identical motion vectors and midpoint images"
