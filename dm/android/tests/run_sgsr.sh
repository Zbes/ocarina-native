#!/usr/bin/env bash
# Run with bash dm/android/tests/run_sgsr.sh from the checkout.
set -euo pipefail
baseline=
if [[ $# -gt 0 ]]; then baseline=$(realpath "$1"); fi
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
for icd in /usr/share/vulkan/icd.d/lvp*.json; do
    if test -f "$icd"; then export VK_ICD_FILENAMES="$icd"; break; fi
done
if test -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json; then
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
    export VK_LAYER_ENABLES=VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT
fi
run_suite() {
    local folder=$1 label=$2
    shift 2
    local flags=("$@")
    glslc --target-env=vulkan1.1 -O "${flags[@]}" -DUP_FINAL_DIRECT=1 -mfmt=c "$folder/up_fxaa.comp" -o "$tmp/post.inc"
    for shader in sgsr rcas fxaa; do
        if [[ "$shader" == rcas && "$label" != tiled ]]; then continue; fi
        case "$shader" in
            sgsr) define=UP_SGSR_DIRECT; test_mode=0 ;;
            rcas) define=UP_FINAL_DIRECT; test_mode=1 ;;
            fxaa) define=UP_FINAL_DIRECT; test_mode=2 ;;
        esac
        source="$folder/up_$shader.comp"
        for route in classic direct; do
            args=("${flags[@]}")
            if [[ "$route" == direct ]]; then args+=("-D$define=1"); fi
            glslc --target-env=vulkan1.1 -O "${args[@]}" "$source" -o "$tmp/$route.spv"
            spirv-val --target-env vulkan1.1 "$tmp/$route.spv"
            glslc --target-env=vulkan1.1 -O "${args[@]}" -mfmt=c "$source" -o "$tmp/$route.inc"
        done
        if cmp -s "$tmp/classic.spv" "$tmp/direct.spv"; then
            echo "$define must select a distinct storage image format" >&2
            exit 1
        fi
        cc -std=c11 -O2 -Wall -Wextra -Werror -DTEST_MODE="$test_mode" -I"$tmp" tests/t_sgsr.c -lvulkan -lm -o "$tmp/$shader"
        UP_TEST_DUMP="$tmp/$label-$shader.bin" "$tmp/$shader" 2>&1 | tee "$tmp/log"
        if grep -Eq 'VUID-|Validation Error|SYNC-HAZARD' "$tmp/log"; then exit 1; fi
    done
}

export UP_TEST_NARROW=1
run_suite shaders tiled
unset UP_TEST_NARROW
run_suite shaders plain -DUP_UNTILED=1
for shader in sgsr fxaa; do
    test -s "$tmp/tiled-$shader.bin"
    cmp "$tmp/tiled-$shader.bin" "$tmp/plain-$shader.bin"
done
echo "PASS: identical tiled and per-pixel GSR and FXAA output"
if [[ -n "$baseline" ]]; then
    run_suite "$baseline" reference
    for shader in sgsr fxaa; do
        cmp "$tmp/tiled-$shader.bin" "$tmp/reference-$shader.bin"
    done
    echo "PASS: bit-exact GSR, FXAA and GSR + Light FXAA against supplied reference"
fi
