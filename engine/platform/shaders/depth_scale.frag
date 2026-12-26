#version 450
// A depth buffer into one of another size (vk_gpu.cpp)
layout(set = 0, binding = 0) uniform sampler2D depth;
layout(push_constant) uniform Push { vec2 scale; } pc;  // texels for a pixel
void main() { gl_FragDepth = texelFetch(depth, ivec2(gl_FragCoord.xy * pc.scale), 0).r; }
