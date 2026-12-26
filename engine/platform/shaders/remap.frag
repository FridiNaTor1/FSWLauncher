#version 450
#extension GL_GOOGLE_include_directive : require
#include "views.glsl"
// MMI::RGBREMAP::DoRemap 0x3da148 at the output resolution (render/display_remap.h, Remap16Channel): every pixel of
// the PSMCT32 target plus the dither value of its 640 x 512 display pixel, clamped, cut to 5 bits per channel as the
// PSMCT16 display buffer stores it; the PCRTC shows c << 3.
layout(set = 0, binding = 0) uniform SOURCE uFrame;
layout(push_constant) uniform PC {
    ivec4 rect;      // the 4:3 frame rectangle in output pixels: x, y, w, h (rounded)
    ivec2 display;   // display buffer size (640, 512)
    ivec2 controls;
    ivec4 outputSize;
    ivec4 sourceRect; // active source pixels, exclusive upper bounds
    ivec4 outputRect; // independently rounded at presentation resolution
    ivec4 dither;    // the dither matrix (render/display_remap.h kDitherMatrix): component y = row y, byte x (signed)
} pc;
layout(location = 0) out vec4 oColor;

#include "fsr_easu.glsl"

// The PC version's display gamma ramp (render/display_remap.h PcGammaRamp: FUN_1019f5e0 -> SetGammaRamp), indexed by
// the 8-bit frame value; the DAC shows the ramp's high byte. Low 12, top 230 (a new PC profile's gamma).
vec3 pcGamma(vec3 c) {
    vec3 i = floor(clamp(c, 0.0, 1.0) * 255.0 + 0.5);
    vec3 t = (i - 12.0) / 218.0;
    vec3 v = min((sin((t - 0.25) * 6.2831855) + 1.0) * 0.08 + (t + 1.0) * t * 0.5, vec3(1.0));
    v = mix(v, vec3(0.0), lessThanEqual(i, vec3(12.0)));
    v = mix(v, vec3(1.0), greaterThanEqual(i, vec3(230.0)));
    return floor(floor(v * 65535.0) / 256.0) / 255.0;
}

void main() {
    ivec2 size = SIZE(uFrame);
    srcMin = pc.sourceRect.xy;
    srcMax = pc.sourceRect.zw - 1;
    vec2 source = gl_FragCoord.xy * vec2(size) / vec2(pc.outputSize.xy) - 0.5;
    if ((pc.controls.y & 16) != 0) {
        vec2 pos = (gl_FragCoord.xy - vec2(pc.outputRect.xy)) / vec2(pc.outputRect.zw - pc.outputRect.xy);
        if (any(lessThan(pos, vec2(0))) || any(greaterThanEqual(pos, vec2(1)))) {
            oColor = vec4(0, 0, 0, 1);
            return;
        }
        source = vec2(srcMin) + pos * vec2(pc.sourceRect.zw - srcMin) - 0.5;
    }
    ivec2 p = ivec2(source + 0.5);
    // Scaling a rounded source bar can add or remove a column as resolution changes.
    // Classify at output resolution and keep any overlay already drawn in the bars.
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    bvec2 before = lessThan(pixel, pc.outputRect.xy);
    bvec2 after = greaterThanEqual(pixel, pc.outputRect.zw);
    if (any(before) || any(after)) {
        p = mix(p, min(p, srcMin - 1), before);
        p = mix(p, max(p, srcMax + 1), after);
        if (any(lessThan(p, ivec2(0))) || any(greaterThanEqual(p, size))) {
            oColor = vec4(0, 0, 0, 1);
            return;
        }
        srcMin = p;
        srcMax = p;
    } else {
        p = clamp(p, srcMin, srcMax);
    }
    vec3 rgb;
    if (all(equal(size, pc.outputSize.xy))) rgb = caneLoad(p).rgb;
    else if ((pc.controls.y & 4) != 0) rgb = easu(source).rgb;
    else {
        ivec2 a = ivec2(floor(source));
        vec2 w = fract(source);
        rgb = mix(mix(caneTap(a), caneTap(a + ivec2(1,0)), w.x),
                  mix(caneTap(a + ivec2(0,1)), caneTap(a + 1), w.x), w.y);
    }
    rgb *= float(pc.controls.x) * 0.01;
    if (pc.controls.y >= 256) {
        vec2 radius = 2.0 * gl_FragCoord.xy / vec2(pc.outputSize.xy) - 1.0;
        float strength = float(pc.controls.y >> 8) / 255.0;
        rgb *= 1.0 - strength * smoothstep(0.58, 1.08, length(radius));
    }
    // PAL menu midtone fit (Play, Options and Extra Content, 4:3 software reference).
    if ((pc.controls.y & 1) != 0) rgb = pow(max(rgb, vec3(0)), vec3(0.99235));
    vec4 c = vec4(rgb, 1.0);
    // Keep the full RGB channels after scaling, brightness and the independent tone control (PC: the display ramp last,
    // as the PC's DAC applies it to the finished frame).
    if ((pc.controls.y & 8) == 0) {
        oColor = (pc.controls.y & 32) != 0 ? vec4(pcGamma(c.rgb), 1.0) : c;
        return;
    }
    // display pixel of this output pixel's centre: floor((p + 0.5 - rect.xy) * display / rect.zw), exact in integers
    ivec2 n = ((ivec2(gl_FragCoord.xy) - pc.rect.xy) * 2 + 1) * pc.display, den = pc.rect.zw * 2;
    ivec2 d = ivec2(floor(vec2(n) / vec2(den)));
    d += ivec2(lessThan(d * den, n - den + 1)) - ivec2(greaterThan(d * den, n));
    int y = d.y & 3;
    int row = y == 0 ? pc.dither.x : y == 1 ? pc.dither.y : y == 2 ? pc.dither.z : pc.dither.w;
    int dither = bitfieldExtract(row, (d.x & 3) * 8, 8);
    ivec3 v = clamp(ivec3(floor(c.rgb * 255.0 + 0.5)) + dither, 0, 255) & 0xf8;
    oColor = vec4(vec3(v) / 255.0, 1.0);
    if ((pc.controls.y & 32) != 0) oColor.rgb = pcGamma(oColor.rgb);
}
