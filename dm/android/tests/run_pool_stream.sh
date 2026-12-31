#!/usr/bin/env bash
# Generate fragments with real pool arrays, rewrite them, and validate every result.
set -euo pipefail
cd "$(dirname "$0")"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cc -std=c11 -O2 -no-pie -fsanitize=address,undefined -fno-sanitize-recover=all \
    t_pool_stream.c -o "$tmp/rewrite"
cat > "$tmp/pool.frag" <<'GLSL'
#version 450
layout(location=0) flat in uint id;
layout(location=1) flat in uint other;
layout(location=2) in vec2 uv;
layout(location=0) out vec4 color;
layout(set=0, binding=1) uniform sampler samplers[4096];
#if ARRAY
layout(set=0, binding=0) uniform texture2DArray images[1048576];
#define SOURCE(i) sampler2DArray(images[i], samplers[0])
#define COORD vec3(uv, 0.0)
#define TEXEL ivec3(0)
#else
layout(set=0, binding=0) uniform texture2D images[1048576];
#define SOURCE(i) sampler2D(images[i], samplers[0])
#define COORD uv
#define TEXEL ivec2(0)
#endif
void main() {
#if CASE == 1
    color = texelFetch(SOURCE(id), TEXEL, 0);
#elif CASE == 2
    color = vec4(float(textureSize(SOURCE(id), 0).x));
#elif CASE == 3
    color = textureLod(SOURCE(id), COORD, 0.0);
#else
    color = texture(SOURCE(id), COORD);
#if CASE == 4
    color += texelFetch(SOURCE(other), TEXEL, 0);
#elif CASE == 5
    color += vec4(float(textureSize(SOURCE(other), 0).x));
#elif CASE == 6
    if (color.a < 0.1) discard;
#endif
#endif
}
GLSL

check() {
    "$tmp/rewrite" "$input" "$tmp/out.spv" "$1" "$2"
    spirv-val --target-env vulkan1.2 "$tmp/out.spv"
}
for array in 0 1; do
    if ((array)); then exact=32; filtered=1024; else exact=2; filtered=512; fi
    for test_case in 0 1 2 3 4 5 6; do
        input="$tmp/pool-$array-$test_case.spv"
        glslc --target-env=vulkan1.2 -O0 -DARRAY="$array" -DCASE="$test_case" \
            "$tmp/pool.frag" -o "$input"
        spirv-val --target-env vulkan1.2 "$input"
        case "$test_case" in
            0) check 3 "$filtered" ;;
            4|5) check 3 "$((filtered | exact))" ;;
            *) check 3 "$exact" ;;
        esac
        check 1 "$exact"
        check 0 0
    done
done
echo "Pool stream marks: 42 fragment rewrites validated"
