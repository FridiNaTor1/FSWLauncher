#define DISCARD 0
#define TEXFN -1
#define FOG 0
#define SAMPLE 0
// Template of the short draw programs fv_<D><T><F><S>.fp
// (tools/vita/draw-variants.py writes them; the renderer uses them by
// default, `[display] fast_programs=0` keeps the dv_* programs).
//
// The SGX runs these programs once per covered pixel and layer, so the
// frame's GPU time follows the instruction count (console self-test:
// 20-instruction programs fill 72 Mpixel/s, 39 instructions 40). The dv_*
// programs redo the GS's 8-bit steps exactly: round the colour and the
// texel, floor(c * t / 128), clamp, fog with floor(.. / 256). Here the
// colour maths is one multiply-add in half precision, and the floors
// become a -0.499 / 255 bias before the output's rounding to 8 bits:
// floor(y) = round(y - 0.499) for y = c * t / 128, so most pixels keep
// their exact value and the rest move by one level. Alpha stays exact
// where a test reads it (the discard programs) and keeps the dv_*
// output encoding (A / 128 up to 254 / 255, 255 only for A = 255).
//
//   DISCARD 1: the alpha test (no scissor: draws that need the scissor
//              test keep the dv_* programs).
//   TEXFN   -1 untextured, 0 modulate, 1 decal, 2 highlight / highlight2.
//   FOG     1: vertex fog.
//   SAMPLE  0: texture read at stq.xy, a non-dependent read the GPU
//              fetches before the program runs (only where stq.z is 1:
//              mesh draws, display lists whose Q is 1 everywhere).
//           1: the original's LOD from w for mesh draws (stq.z is 1),
//              levels blended; 2: the same with the nearest level.
//           3: hardware LOD by a dependent read (tex2Dproj, as dv_*):
//              mipmapped textures and Q other than 1. The non-dependent
//              read is kept for single-level textures: on the sky's
//              mipmapped flat clouds its own LOD picked other levels.
//
// Parameters f[6] (gxm_renderer.cpp fastParams):
//   f[0] rgb: the colour product's scale, w: its bias
//   f[1] alpha: discard programs: (C.a, T.a, C.a * T.a) weights in xyw
//        and the texel alpha scale in z; others: x = A / 128 =
//        c.a * x + t.a * (y + c.a * w) + z
//   f[2] alpha test v = a * x + |a - w| * y + z, discard where v < 0
//   f[3] fog colour / 256 in rgb, 255 / 256 in w
//   f[4] x: the bias after fog; discard programs: output alpha a * y + z
//   f[5] LOD: K, 2^L, the top level
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1,
#if FOG
            float4 extra : TEXCOORD2,
#endif
            uniform sampler2D tex : TEXUNIT0, uniform float4 f[6]) : COLOR {
    float4 c = col;
#if TEXFN >= 0
#if SAMPLE == 0
    half4 t = tex2D(tex, stq.xy);
#elif SAMPLE == 3
    half4 t = tex2Dproj(tex, stq.xyz);
#else
    float level = clamp(f[5].x + log2(stq.w) * f[5].y, -1, f[5].z);
#if SAMPLE == 2
    level = floor(level);
#endif
    half4 t = tex2Dlod(tex, float4(stq.xy, 0, level));
#endif
#endif
    half4 h = half4(c);
#if TEXFN < 0
    half3 o = h.rgb;
#elif TEXFN == 0
    half3 o = h.rgb * t.rgb * half3(f[0].rgb) + half(f[0].w);
#elif TEXFN == 1
    half3 o = t.rgb * half(f[0].x) + half(f[0].w);
#else
    half3 o = h.rgb * t.rgb * half3(f[0].rgb) + (h.a + half(f[0].w));
#endif
#if FOG
    half g = half(extra.z);
    o = lerp(half3(f[3].rgb), saturate(o) * half(f[3].w), g) + half(f[4].x);
#endif
#if DISCARD
    float ca = floor(c.a * 255 + 0.5);
#if TEXFN < 0
    float a = ca;
#else
    float ta = floor(float(t.a) * f[1].z + 0.5);
    float a = min(floor(ca * f[1].x + ta * (f[1].y + ca * f[1].w)), 255);
#endif
    if (a * f[2].x + abs(a - f[2].w) * f[2].y + f[2].z < 0) discard;
    float x = a * f[4].y + f[4].z;
#elif TEXFN < 0
    float x = c.a * f[1].x + f[1].z;
#else
    float x = c.a * f[1].x + float(t.a) * (f[1].y + c.a * f[1].w) + f[1].z;
#endif
    // A = 255 (the bloom mask's marker): exact bytes in the discard
    // programs; elsewhere x carries the texel's half-precision error (up to
    // 0.12 levels) on top of the floor's -0.499 bias, so the marker is set
    // from A >= 254.8 (the 0.001 margin of 254.5 lost it in triangles of
    // the sky dome: Ca 255 x Ta 128 = exactly 255).
#if DISCARD
    const float mark = 254.5 / 128;
#else
    const float mark = 254.3 / 128;
#endif
    return float4(saturate(o), min(x, 254.0 / 255) + (x >= mark ? 1.0 / 255 : 0));
}
