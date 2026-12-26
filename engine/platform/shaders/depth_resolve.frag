#version 450
// The first sample of a multisampled depth buffer (vk_gpu.cpp)
layout(set = 0, binding = 0) uniform sampler2DMS depth;
void main() { gl_FragDepth = texelFetch(depth, ivec2(gl_FragCoord.xy), 0).r; }
