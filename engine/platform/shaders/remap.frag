#version 450
// MMI::RGBREMAP::DoRemap 0x3da148 at the output resolution (render/display_remap.h, Remap16Channel): every pixel of
// the PSMCT32 target plus the dither value of its 640 x 512 display pixel, clamped, cut to 5 bits per channel as the
// PSMCT16 display buffer stores it; the PCRTC shows c << 3.
layout(set = 0, binding = 0) uniform sampler2D uFrame;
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

// SafeHouse fsreasu.frag, FidelityFX Super Resolution 1 EASU (32-bit).
// Copyright (c) 2021 Advanced Micro Devices, Inc. MIT, see licenses/fidelityfx-fsr.txt.
ivec2 srcMin;
ivec2 srcMax;
vec4 caneLoad(ivec2 p) { return texelFetch(uFrame, p, 0); }

float caneRcpLo(float a) { return uintBitsToFloat(0x7ef07ebbu - floatBitsToUint(a)); }
float caneRsqLo(float a) { return uintBitsToFloat(0x5f347d74u - (floatBitsToUint(a) >> 1u)); }
vec3 caneTap(ivec2 p) { return caneLoad(clamp(p, srcMin, srcMax)).rgb; }

void caneTapF(inout vec3 aC, inout float aW, vec2 off, vec2 dir, vec2 len, float lob, float clp, vec3 c)
{
    vec2 v;
    v.x = (off.x * (dir.x)) + (off.y * dir.y);
    v.y = (off.x * (-dir.y)) + (off.y * dir.x);
    v *= len;
    float d2 = v.x * v.x + v.y * v.y;
    d2 = min(d2, clp);
    float wB = (2.0 / 5.0) * d2 + -1.0;
    float wA = lob * d2 + -1.0;
    wB *= wB;
    wA *= wA;
    wB = (25.0 / 16.0) * wB + -(25.0 / 16.0 - 1.0);
    float w = wB * wA;
    aC += c * w;
    aW += w;
}

void caneSetF(inout vec2 dir, inout float len, float w, float lA, float lB, float lC, float lD, float lE)
{
    float dc = lD - lC;
    float cb = lC - lB;
    float lenX = max(abs(dc), abs(cb));
    lenX = caneRcpLo(lenX);
    float dirX = lD - lB;
    dir.x += dirX * w;
    lenX = clamp(abs(dirX) * lenX, 0.0, 1.0);
    lenX *= lenX;
    len += lenX * w;
    float ec = lE - lC;
    float ca = lC - lA;
    float lenY = max(abs(ec), abs(ca));
    lenY = caneRcpLo(lenY);
    float dirY = lE - lA;
    dir.y += dirY * w;
    lenY = clamp(abs(dirY) * lenY, 0.0, 1.0);
    lenY *= lenY;
    len += lenY * w;
}

float caneLuma(vec3 c) { return c.b * 0.5 + (c.r * 0.5 + c.g); }

vec4 easu(vec2 source)
{
    vec2 pp = source;
    vec2 fp = floor(pp);
    pp -= fp;
    ivec2 f0 = ivec2(fp);
    //    b c
    //  e f g h
    //  i j k l
    //    n o
    vec3 b = caneTap(f0 + ivec2(0, -1)), c = caneTap(f0 + ivec2(1, -1));
    vec3 e = caneTap(f0 + ivec2(-1, 0)), g = caneTap(f0 + ivec2(1, 0)), h = caneTap(f0 + ivec2(2, 0));
    vec3 i = caneTap(f0 + ivec2(-1, 1)), j = caneTap(f0 + ivec2(0, 1)), k = caneTap(f0 + ivec2(1, 1)), l = caneTap(f0 + ivec2(2, 1));
    vec3 n = caneTap(f0 + ivec2(0, 2)), o = caneTap(f0 + ivec2(1, 2));
    vec4 fA = caneLoad(clamp(f0, srcMin, srcMax));
    vec3 f = fA.rgb;
    float bL = caneLuma(b), cL = caneLuma(c), eL = caneLuma(e), fL = caneLuma(f), gL = caneLuma(g), hL = caneLuma(h);
    float iL = caneLuma(i), jL = caneLuma(j), kL = caneLuma(k), lL = caneLuma(l), nL = caneLuma(n), oL = caneLuma(o);
    vec2 dir = vec2(0.0);
    float len = 0.0;
    caneSetF(dir, len, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);
    caneSetF(dir, len, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);
    caneSetF(dir, len, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);
    caneSetF(dir, len, pp.x * pp.y, gL, jL, kL, lL, oL);
    vec2 dir2 = dir * dir;
    float dirR = dir2.x + dir2.y;
    bool zro = dirR < (1.0 / 32768.0);
    dirR = caneRsqLo(dirR);
    dirR = zro ? 1.0 : dirR;
    dir.x = zro ? 1.0 : dir.x;
    dir *= vec2(dirR);
    len = len * 0.5;
    len *= len;
    float stretch = (dir.x * dir.x + dir.y * dir.y) * caneRcpLo(max(abs(dir.x), abs(dir.y)));
    vec2 len2 = vec2(1.0 + (stretch - 1.0) * len, 1.0 + -0.5 * len);
    float lob = 0.5 + ((1.0 / 4.0 - 0.04) - 0.5) * len;
    float clp = caneRcpLo(lob);
    vec3 min4 = min(min(min(f, g), j), k);
    vec3 max4 = max(max(max(f, g), j), k);
    vec3 aC = vec3(0.0);
    float aW = 0.0;
    caneTapF(aC, aW, vec2(0.0, -1.0) - pp, dir, len2, lob, clp, b);
    caneTapF(aC, aW, vec2(1.0, -1.0) - pp, dir, len2, lob, clp, c);
    caneTapF(aC, aW, vec2(-1.0, 1.0) - pp, dir, len2, lob, clp, i);
    caneTapF(aC, aW, vec2(0.0, 1.0) - pp, dir, len2, lob, clp, j);
    caneTapF(aC, aW, vec2(0.0, 0.0) - pp, dir, len2, lob, clp, f);
    caneTapF(aC, aW, vec2(-1.0, 0.0) - pp, dir, len2, lob, clp, e);
    caneTapF(aC, aW, vec2(1.0, 1.0) - pp, dir, len2, lob, clp, k);
    caneTapF(aC, aW, vec2(2.0, 1.0) - pp, dir, len2, lob, clp, l);
    caneTapF(aC, aW, vec2(2.0, 0.0) - pp, dir, len2, lob, clp, h);
    caneTapF(aC, aW, vec2(1.0, 0.0) - pp, dir, len2, lob, clp, g);
    caneTapF(aC, aW, vec2(1.0, 2.0) - pp, dir, len2, lob, clp, o);
    caneTapF(aC, aW, vec2(0.0, 2.0) - pp, dir, len2, lob, clp, n);
    // (the alpha: the nearest source texel's)
    return vec4(min(max4, max(min4, aC * vec3(1.0 / aW))), fA.a);
}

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
    ivec2 size = textureSize(uFrame, 0);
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
