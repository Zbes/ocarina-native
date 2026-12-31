#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
icds=(/usr/share/vulkan/icd.d/lvp_icd*.json)
[[ -f "${icds[0]}" ]] || { echo "Missing lavapipe ICD" >&2; exit 1; }
export VK_DRIVER_FILES="${icds[0]}" VK_ICD_FILENAMES="${icds[0]}"

# Explicit LOD makes the sampled subresource deterministic without derivatives.
# Check two positions in every visible mip of every array layer.
cat > "$tmp/sample.comp" <<'GLSL'
#version 450
layout(local_size_x=1) in;
layout(binding=0) uniform usampler2DArray src;
layout(std430,binding=1) writeonly buffer Output { uint result[]; };
void main() {
    uvec3 id=gl_GlobalInvocationID;
    uint n=id.x+gl_NumWorkGroups.x*(id.y+gl_NumWorkGroups.y*id.z);
    vec3 uv=vec3(id.z==0u ? 0.25 : 0.75, 0.5, float(id.x));
    result[n]=textureLod(src,uv,float(id.y)).r;
}
GLSL
glslc --target-env=vulkan1.0 "$tmp/sample.comp" -o "$tmp/sample.spv"
spirv-val --target-env vulkan1.0 "$tmp/sample.spv"
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra -Werror t_mip_vk.c -lvulkan -o "$tmp/test"
"$tmp/test" "$tmp/sample.spv"
"$tmp/test" "$tmp/sample.spv" subset
