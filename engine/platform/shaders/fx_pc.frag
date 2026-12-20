#version 450
// Keep these passes separate from the PAL shader. Combining the two changed
// rounding in the PAL output even with the PC branch disabled on RADV.
layout(set = 0, binding = 0) uniform sampler2D uColour;
layout(set = 0, binding = 1) uniform sampler2D uAlpha;
layout(push_constant) uniform PC {
    vec4 colour;
    vec4 params;
    ivec4 mode;
} pc;
layout(location = 0) out vec4 oColour;
layout(location = 1) out vec4 oAlpha;

// D3D9 full-size intermediates use pixel centres directly. Keep alpha normalized for Vulkan blending.
const int BLOOM_MASK = 8, BLOOM_BLUR = 9, BLOOM_FINAL = 10, FOW_TRANSFER = 11, FOW_BLUR = 12, FOW_FINAL = 13;
vec4 corner(ivec2 p) {
    const int FX_LINEAR = 16;
    if ((pc.mode.y & FX_LINEAR) != 0) {
        // First blur only. Halfway to each diagonal neighbour gives a
        // separable [1 2 1]/4 filter with zero response at pixel parity.
        vec2 centre = (gl_FragCoord.xy + vec2(p) + 0.5) * 0.5;
        centre = clamp(centre, pc.colour.xy + 0.5, pc.colour.zw + 0.5);
        return textureLod(uColour, centre / vec2(textureSize(uColour, 0)), 0.0);
    }
    return texelFetch(uColour, clamp(p, ivec2(pc.colour.xy), ivec2(pc.colour.zw)), 0);
}

vec4 pcEffect(int mode, ivec2 p) {
    if (mode == BLOOM_BLUR || mode == FOW_BLUR) {
        // VSH_BloomBlurDX9 and VSH_FOWBlurDX9 add the four signed reciprocal-size offsets.
        vec4 sum = corner(p + ivec2(-1,-1)) + corner(p + ivec2(1,-1))
                 + corner(p + ivec2(1,1)) + corner(p + ivec2(-1,1));
        return sum * (mode == BLOOM_BLUR ? 0.26 : 0.25);
    }
    vec4 t = texelFetch(uColour, p, 0);
    if (mode == BLOOM_MASK) {
        // PSH_BloomBltDX9 selects the luminous pixels. The native sky marks them with 255
        // in the separate mask (ordinary opaque surfaces also have 1.0 in the blend attachment).
        return texelFetch(uAlpha, p, 0).r == 1.0 ? vec4(t.rgb, 1.0) : vec4(0.0);
    }
    if (mode == BLOOM_FINAL) {
        // PSH_BloomFinalDX9: add_x4 a,a followed by add a,a.
        t.a = min(16.0 * t.a, 1.0);
    } else if (mode == FOW_TRANSFER) {
        // Native visibility mask is one for seen. PC PSH_FOWTfrDX9 uses one for unseen.
        float unseen = 1.0 - t.a;
        float grey = dot(t.rgb, vec3(0.2125, 0.7154, 0.0721)) * 0.8;
        return vec4(mix(t.rgb, vec3(grey), unseen), unseen);
    }
    return t;
}

void main() {
    // FX_HALF ([display] half_bloom): the mask drawn at half size, one frame pixel of each 2 x 2
    const int FX_HALF = 32;
    ivec2 p = ivec2(gl_FragCoord.xy);
    if ((pc.mode.y & FX_HALF) != 0) p *= 2;
    oColour = pcEffect(pc.mode.x, p);
    oAlpha = vec4(0.0);
}
