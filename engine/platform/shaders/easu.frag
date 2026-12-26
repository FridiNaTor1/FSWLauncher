#version 450
#extension GL_GOOGLE_include_directive : require
// A picture made larger with FSR 1 (vk_gpu.cpp)
layout(set = 0, binding = 0) uniform sampler2D uFrame;
layout(push_constant) uniform Push { vec2 scale; } pc;  // texels for a pixel
layout(location = 0) out vec4 oColor;
#include "fsr_easu.glsl"

void main() {
    srcMin = ivec2(0);
    srcMax = textureSize(uFrame, 0) - 1;
    oColor = easu(gl_FragCoord.xy * pc.scale - 0.5);
}
