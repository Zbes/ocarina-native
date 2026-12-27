#!/usr/bin/env bash
# Run with bash dm/android/tests/run_sgsr.sh from the checkout.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for icd in /usr/share/vulkan/icd.d/lvp*.json; do
    if test -f "$icd"; then export VK_ICD_FILENAMES="$icd"; break; fi
done
if test -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json; then
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
fi
glslc --target-env=vulkan1.1 -O -DUP_FINAL_DIRECT=1 -mfmt=c shaders/up_fxaa.comp -o "$tmp/post.inc"
for shader in sgsr rcas fxaa; do
    case "$shader" in
        sgsr) define=UP_SGSR_DIRECT; test_mode=0 ;;
        rcas) define=UP_FINAL_DIRECT; test_mode=1 ;;
        fxaa) define=UP_FINAL_DIRECT; test_mode=2 ;;
    esac
    source="shaders/up_$shader.comp"
    for route in classic direct; do
        args=()
        if [[ "$route" == direct ]]; then args=("-D$define=1"); fi
        glslc --target-env=vulkan1.1 -O "${args[@]}" "$source" -o "$tmp/$route.spv"
        spirv-val --target-env vulkan1.1 "$tmp/$route.spv"
        glslc --target-env=vulkan1.1 -O "${args[@]}" -mfmt=c "$source" -o "$tmp/$route.inc"
    done
    if cmp -s "$tmp/classic.spv" "$tmp/direct.spv"; then
        echo "$define must select a distinct storage image format" >&2
        exit 1
    fi
    cc -std=c11 -O2 -Wall -Wextra -Werror -DTEST_MODE="$test_mode" -I"$tmp" tests/t_sgsr.c -lvulkan -lm -o "$tmp/$shader"
    "$tmp/$shader" 2>&1 | tee "$tmp/log"
    if grep -Eq 'VUID-|Validation Error|SYNC-HAZARD' "$tmp/log"; then exit 1; fi
done

