// PC and Xbox DecalTL. The first draw multiplies the base texel by
// baked RGB lighting (draw.fp.in, combine 6). The second adds the lit
// base with fog. Both use the merged vertex program's colour pair.
// Scale and alpha parameters follow lmerge.fp.in. f[1].x is the
// lightmap's RGB range / 255 and f[1].y enables fog on the last pass.
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2, float4 col2 : TEXCOORD3,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D lightmap : TEXUNIT1,
            uniform float4 f[7]) : COLOR {
    float4 t = tex2Dproj(tex, stq.xyz);
    float3 l = tex2D(lightmap, extra.xy).rgb;
    float3 baked = saturate(col.rgb * t.rgb * (2 * f[0].rgb) * l * f[1].x);
    float3 lit = saturate(col2.rgb * t.rgb * f[2].rgb);
    if (f[1].y > 0) lit = lerp(f[3].rgb, lit * f[3].w, extra.z);
    float a = col2.a * f[4].x + t.a * (f[4].y + col2.a * f[4].w) + f[4].z;
    return float4(saturate(baked + lit * f[2].w + f[0].w),
                  min(a, 254.0 / 255) + (a >= 254.3 / 128 ? 1.0 / 255 : 0));
}
