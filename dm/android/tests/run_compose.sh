#!/usr/bin/env bash
# Build the same graphics shaders the APK embeds. No game, device or assets.
set -euo pipefail
cd "$(dirname "$0")/.."
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/shaders"
for s in hud.vert compose.frag; do
    glslc --target-env=vulkan1.1 -O "shaders/$s" -o "$tmp/$s.spv"
    spirv-val --target-env vulkan1.1 "$tmp/$s.spv"
    glslc --target-env=vulkan1.1 -O -mfmt=c "shaders/$s" -o "$tmp/shaders/$s.inc"
done
cp gfx_vk_compose.inc "$tmp/"
cc -std=c11 -O2 -Wall -Wextra -Werror -I"$tmp" -I. tests/t_compose.c -lvulkan -o "$tmp/compose"
for icd in /usr/share/vulkan/icd.d/lvp*.json; do
    if test -f "$icd"; then export VK_ICD_FILENAMES="$icd"; break; fi
done
if test -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json; then
    export VK_INSTANCE_LAYERS=VK_LAYER_KHRONOS_validation
fi
"$tmp/compose" 2>&1 | tee "$tmp/log"
if grep -Eq 'VUID-|Validation Error|SYNC-HAZARD' "$tmp/log"; then exit 1; fi
echo "PASS: composition matches filtered blit"
