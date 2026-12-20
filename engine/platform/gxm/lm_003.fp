#define FOG 0
#define SAMPLE 0
#define LSAMPLE 3
// Template of lm_<F><S><L>.fp (tools/vita/draw-variants.py): the lightmap
// shading's three passes in one opaque draw (render/lightmap_merge.h, the
// ml_*.vp vertex programs). Pass 0 writes the base texture times col, pass
// 1 multiplies the frame by the lightmap pass's output alpha (Zero,
// SrcAlpha), pass 2 adds the base texture times col2 with fog (One, One).
// The texture maths and the 8-bit steps are those of fast.fp.in; the
// frame's 8-bit roundings between the passes become one at the output.
//   F 1: fog on the last pass. S / L: the base texture's / the lightmap's
//   sampling: 0 direct read (non-dependent: single-level textures), 1 the
//   original's LOD from w, 2 its nearest level, 3 hardware LOD (a dependent
//   read like the dv_* programs': the non-dependent read's own LOD gave a
//   different level on the sky's mipmapped flat clouds).
// Parameters f[7] (gxm_renderer.cpp submitLightmap):
//   f[0] rgb: pass 0's product scale, w: the output bias
//   f[1] pass 1's alpha (A / 128 = c.a * x + l.a * (y + c.a * w) + z)
//   f[2] rgb: pass 2's product scale, w: its blend factor (FIX / 128, 1 for One)
//   f[3] fog colour / 256 in rgb, 255 / 256 in w
//   f[4] pass 2's alpha as f[1] with the base texel
//   f[5], f[6]: the LOD of the base texture and of the lightmap (K, 2^L, top level)
half4 sampleAt(sampler2D s, float2 uv, float q, float w, float4 lod, int mode) {
    if (mode == 0) return tex2D(s, uv);
    if (mode == 3) return tex2Dproj(s, float3(uv, q));
    float level = clamp(lod.x + log2(w) * lod.y, -1, lod.z);
    if (mode == 2) level = floor(level);
    return tex2Dlod(s, float4(uv, 0, level));
}

float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2, float4 col2 : TEXCOORD3,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D lightmap : TEXUNIT1,
            uniform float4 f[7]) : COLOR {
    float4 c0 = col;
    float4 c2 = col2;
#if SAMPLE == 0
    half4 t = tex2D(tex, stq.xy);
#else
    half4 t = sampleAt(tex, stq.xy, stq.z, stq.w, f[5], SAMPLE);
#endif
#if LSAMPLE == 0
    half4 l = tex2D(lightmap, extra.xy);
#else
    half4 l = sampleAt(lightmap, extra.xy, stq.z, stq.w, f[6], LSAMPLE);
#endif
    half3 p0 = saturate(half3(c0.rgb) * t.rgb * half3(f[0].rgb));
    float x1 = c0.a * f[1].x + float(l.a) * (f[1].y + c0.a * f[1].w) + f[1].z;
    half a1 = half(min(x1, 254.0 / 255) + (x1 >= 254.3 / 128 ? 1.0 / 255 : 0));
    half3 p2 = half3(c2.rgb) * t.rgb * half3(f[2].rgb);
#if FOG
    half g = half(extra.z);
    p2 = lerp(half3(f[3].rgb), saturate(p2) * half(f[3].w), g);
#endif
    half3 o = p0 * a1 + saturate(p2) * half(f[2].w) + half(f[0].w);
    float x2 = c2.a * f[4].x + float(t.a) * (f[4].y + c2.a * f[4].w) + f[4].z;
    return float4(saturate(o), min(x2, 254.0 / 255) + (x2 >= 254.3 / 128 ? 1.0 / 255 : 0));  // marker: fast.fp.in
}
