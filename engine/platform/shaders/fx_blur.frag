#version 450
#include "views.glsl"
// [display] fx_separable: one axis of the PC bloom / visibility blur chain (render/blur_kernel.h) as weighted
// bilinear taps, the Vita's blur.fp. Positions in the source image's pixels.
layout(set = 0, binding = 0) uniform SOURCE uColour;
layout(push_constant) uniform PC {
    vec4 rect;     // the lowest and highest texel centre of the source the view owns (x0, y0, x1, y1)
    vec4 weights;  // the centre tap's weight, the gain, fx.vert's Z (0)
    vec4 axis;     // xy: source pixels per kernel offset along the axis, z: source pixels per target pixel,
                   // w: 10 = the bloom's final alpha (fx_pc.frag BLOOM_FINAL)
    vec4 pairWeights;
    vec4 pairOffsets;
} pc;
layout(location = 0) out vec4 oColour;
layout(location = 1) out vec4 oAlpha;

vec4 tap(vec2 p) {
    return LEVEL0(uColour, clamp(p, pc.rect.xy, pc.rect.zw) / vec2(SIZE(uColour)));
}

void main() {
    const vec2 c = gl_FragCoord.xy * pc.axis.z;
    vec4 sum = tap(c) * pc.weights.x;
    const vec4 weights = pc.pairWeights, offsets = pc.pairOffsets;  // (tools/check_shaders.py)
    for (int i = 0; i < 4; ++i) {
        const vec2 o = pc.axis.xy * offsets[i];
        sum += (tap(c + o) + tap(c - o)) * weights[i];
    }
    sum = clamp(sum * pc.weights.y, 0.0, 1.0);
    if (pc.axis.w == 10.0) sum.a = min(16.0 * sum.a, 1.0);
    oColour = sum;
    oAlpha = vec4(0.0);
}
