#version 450
// Match the center-to-center mapping of a linear blit, including flip.
layout(binding=0) uniform sampler2D picture;
layout(push_constant) uniform Bounds { vec2 origin; vec2 scale; } pc;
layout(location=0) out vec4 pixel;
void main() {
    pixel = textureLod(picture, (gl_FragCoord.xy - pc.origin) * pc.scale, 0.0);
}
