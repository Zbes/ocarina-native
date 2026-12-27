#!/usr/bin/env bash
# Build the same compute shaders the APK embeds. No game, device or assets.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/shaders"
for s in fg_flow.comp fg_warp.comp; do
    glslc --target-env=vulkan1.1 -O "shaders/$s" -o "$tmp/$s.spv"
    spirv-val --target-env vulkan1.1 "$tmp/$s.spv"
    glslc --target-env=vulkan1.1 -O -mfmt=c "shaders/$s" -o "$tmp/shaders/$s.inc"
done
glslc --target-env=vulkan1.1 -O -DFG_UNORM=1 shaders/fg_warp.comp -o "$tmp/fg_warp8.spv"
spirv-val --target-env vulkan1.1 "$tmp/fg_warp8.spv"
glslc --target-env=vulkan1.1 -O -DFG_UNORM=1 -mfmt=c shaders/fg_warp.comp -o "$tmp/shaders/fg_warp8.comp.inc"
glslc --target-env=vulkan1.1 -O -DFG_LEGACY=1 -mfmt=c shaders/fg_flow.comp -o "$tmp/shaders/fg_legacy.comp.inc"
for variant in fg_warp fg_warp8; do
    flags=(-DFG_WARP_PLAIN=1)
    if [[ "$variant" == fg_warp8 ]]; then flags+=(-DFG_UNORM=1); fi
    glslc --target-env=vulkan1.1 -O "${flags[@]}" shaders/fg_warp.comp -o "$tmp/${variant}_plain.spv"
    spirv-val --target-env vulkan1.1 "$tmp/${variant}_plain.spv"
    glslc --target-env=vulkan1.1 -O "${flags[@]}" -mfmt=c shaders/fg_warp.comp -o "$tmp/shaders/${variant}_plain.comp.inc"
done
cc -std=c11 -O2 -Wall -Wextra -Werror -I. -I"$tmp" tests/t_fg.c -lvulkan -o "$tmp/fg"
for icd in /usr/share/vulkan/icd.d/lvp*.json; do
    if test -f "$icd"; then export VK_ICD_FILENAMES="$icd"; break; fi
done
if test -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json; then
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
fi
"$tmp/fg" 2>&1 | tee "$tmp/log"
TEST_FG_SPLIT=1 "$tmp/fg" 2>&1 | tee -a "$tmp/log"
DM_VK_FG_TILE=0 "$tmp/fg" 2>&1 | tee -a "$tmp/log"
DM_VK_FG_SHARED=0 "$tmp/fg" 2>&1 | tee -a "$tmp/log"
if grep -Eq 'VUID-|Validation Error|SYNC-HAZARD' "$tmp/log"; then exit 1; fi
