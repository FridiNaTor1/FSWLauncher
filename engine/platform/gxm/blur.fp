// One axis of the PC bloom / visibility blur as weighted bilinear taps.
// info.x 10: the bloom's final alpha (fx_pc.frag BLOOM_FINAL); info.y gain.
float4 main(float2 t0 : TEXCOORD0, float2 t1 : TEXCOORD1, float2 t2 : TEXCOORD2,
            float2 t3 : TEXCOORD3, float2 t4 : TEXCOORD4, float2 t5 : TEXCOORD5,
            float2 t6 : TEXCOORD6, float2 t7 : TEXCOORD7, float2 t8 : TEXCOORD8,
            uniform sampler2D source : TEXUNIT0, uniform float4 weights[3],
            uniform float4 info) : COLOR {
    float4 sum = tex2D(source, t0) * weights[0].x + tex2D(source, t1) * weights[0].y +
                 tex2D(source, t2) * weights[0].z + tex2D(source, t3) * weights[0].w +
                 tex2D(source, t4) * weights[1].x + tex2D(source, t5) * weights[1].y +
                 tex2D(source, t6) * weights[1].z + tex2D(source, t7) * weights[1].w +
                 tex2D(source, t8) * weights[2].x;
    sum = saturate(sum * info.y);
    if (info.x == 10) sum.a = min(16 * sum.a, 1);
    return sum;
}
