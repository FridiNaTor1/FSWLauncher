#version 450
#include "views.glsl"
// The last pass of a frame that vk_gs drew in one go (drawTileFrame): the picture, over the world the glow of the sky
// (half size, fx_blur.frag), then remap.frag's brightness, vignette and tone, into the headset's image.
precision mediump float;
precision highp int;
layout(set = 0, binding = 0) uniform SOURCE uFrame;  // alpha: tile.frag's cover
layout(set = 1, binding = 0) uniform SOURCE uGlow;
layout(push_constant) uniform PC {
    highp vec2 glow;   // glow image coordinates per pixel
    highp vec2 centre; // clip units per pixel
    float brightness, vignette;
} pc;
layout(constant_id = 0) const int kTone = 0;  // VideoOptions::tone
layout(constant_id = 1) const bool kGlow = true;
layout(location = 0) out vec4 oColor;

// remap.frag pcGamma
highp vec3 pcGamma(vec3 c) {
    highp vec3 i = floor(clamp(c, 0.0, 1.0) * 255.0 + 0.5);
    highp vec3 t = (i - 12.0) / 218.0;
    highp vec3 v = min((sin((t - 0.25) * 6.2831855) + 1.0) * 0.08 + (t + 1.0) * t * 0.5, vec3(1.0));
    v = mix(v, vec3(0.0), lessThanEqual(i, vec3(12.0)));
    v = mix(v, vec3(1.0), greaterThanEqual(i, vec3(230.0)));
    return floor(floor(v * 65535.0) / 256.0) / 255.0;
}

void main() {
    vec4 c = TEXEL(uFrame, ivec2(gl_FragCoord.xy));
    vec3 rgb = c.rgb;
    if (kGlow) {
        vec4 glow = LEVEL0(uGlow, gl_FragCoord.xy * pc.glow);
        rgb = min(rgb + glow.rgb * (glow.a * min(c.a * 2.55, 1.0)), 1.0);
    }
    rgb *= pc.brightness;
    if (pc.vignette > 0.0) rgb *= 1.0 - pc.vignette * smoothstep(0.58, 1.08, length(gl_FragCoord.xy * pc.centre - 1.0));
    if (kTone == 1) rgb = pow(max(rgb, vec3(0.0)), vec3(0.99235));
    oColor = vec4(kTone == 2 ? pcGamma(rgb) : rgb, 1.0);
}
