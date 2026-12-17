#define DISCARD 0
#define TEXFN -1
#define FOG 1
#define SAMPLE 0
#define HALF 1
// Template of the draw_*.fp variants (tools/vita/draw-variants.py writes
// them with the four switches below defined; draw.fp is the general
// program the variants specialise, kept for the GPU self-test).
//   DISCARD 1: scissor rectangle and alpha test (punch-through); 0: neither
//              can drop a pixel, so the GPU keeps hidden-surface removal.
//   TEXFN   -1 untextured, 0 modulate, 1 decal, 2 highlight / highlight2,
//            3 the combine modes (4..6 in params[0].x).
//   FOG     1: vertex fog.
//   HALF    1: colour maths in half precision (sampling 0 programs only;
//              [display] half_programs, off by default: values up to
//              255 x 255 lose exactness, about one level in bright texels).
//   SAMPLE  0: hardware sampling (projective, non-dependent read) where it
//              equals the exact path: derivative LOD, or one level with
//              equal min / mag filters; 1: the original's LOD from Q;
//              2: as 1 with region clamp / repeat.
#ifndef HALF
#define HALF 0
#endif
#if HALF
#define real half
#define real4 half4
#define real3 half3
#else
#define real float
#define real4 float4
#define real3 float3
#endif
#if SAMPLE == 2
float wrap(float t, float size, float2 bounds, float mode) {
    if (mode < 2) return t;
    float x = t * size;
    if (mode == 2) return clamp(x, bounds.x + 0.5, bounds.y + 0.5) / size;
    return (((int(floor(x)) & int(bounds.x)) | int(bounds.y)) + frac(x)) / size;
}
#endif

float4 main(
#if DISCARD
            float4 pixel : WPOS,
#endif
            float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D layer : TEXUNIT1,
            uniform float4 params[8]) : COLOR {
#if DISCARD
    if (any(pixel.xy < params[6].xy) || any(pixel.xy >= params[6].zw)) discard;
#endif
    float4 mode = params[0]; // texture function, alpha enabled, fog enabled, blend override
    float4 test = params[1]; // comparison, reference, invert, constant alpha
    real4 c = floor(real4(col * 255) + 0.5);
#if TEXFN >= 0
#if SAMPLE == 0
    real4 t = real4(tex2Dproj(tex, stq.xyz));
#else
    float4 dims = params[4];
    float4 lod = params[5];
    float2 uv = stq.xy / stq.z;
#if SAMPLE == 2
    float4 region = params[3];
    uv.x = wrap(uv.x, dims.x, region.xy, dims.z);
    uv.y = wrap(uv.y, dims.y, region.zw, dims.w);
#endif
    float level = lod.x + log2(abs(stq.w / stq.z)) * lod.y;
    level = clamp(level, -1, lod.z);
    if (lod.w == 1) level = floor(level);
    real4 t = lod.w == 2 ? tex2D(tex, uv) : tex2Dlod(tex, float4(uv, 0, level));
#endif
    t = floor(t * real4(params[7].xxxy) + 0.5);
#if TEXFN == 0
    real4 m = floor(c * t / 128);
    c = real4(m.rgb, mode.y > 0 ? m.a : c.a);
#elif TEXFN == 1
    c = real4(t.rgb, mode.y > 0 ? t.a : c.a);
#elif TEXFN == 2
    real4 m = floor(c * t / 128);
    m = real4(m.rgb + c.a, mode.x == 2 ? t.a + c.a : t.a);
    c = real4(m.rgb, mode.y > 0 ? m.a : c.a);
#else
    if (mode.x == 4) c = float4(lerp(t.rgb, c.rgb, c.a / 255), 255);
    else if (mode.x == 5) {
        float4 l = tex2D(layer, extra.xy) * params[7].zzzw;
        c = float4(lerp(t.rgb, l.rgb, l.a / 128), c.a * (t.a + l.a) / 128);
    } else {
        float4 m = floor(c * t / 128);
        m.rgb = c.rgb * t.rgb * tex2D(layer, extra.xy).rgb * (params[7].z / (255 * 64.0));
        c = float4(m.rgb, mode.y > 0 ? m.a : c.a);
    }
#endif
    c = min(c, 255);
#endif
#if FOG
    float4 fog = params[2];
    real f = floor(real(extra.z * 255) + 0.5);
    c.rgb = floor((f * c.rgb + (255 - f) * real3(fog.rgb)) / 256);
#endif
    real a = c.a;
#if DISCARD
    float r = test.y;
    bool ok = test.x == 0 ? false : test.x == 1 ? true : test.x == 2 ? a < r :
              test.x == 3 ? a <= r : test.x == 4 ? a == r : test.x == 5 ? a >= r :
              test.x == 6 ? a > r : a != r;
    if (ok == (test.z > 0)) discard;
#endif
    return float4(c.rgb / 255, mode.w > 0 ? test.w : a == 255 ? 1 : min(a / 128, 254.0 / 255));
}
