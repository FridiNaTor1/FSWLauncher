// Same gain and final alpha as blur.fp.
float4 main(float2 t0 : TEXCOORD0, float2 t1 : TEXCOORD1, float2 t2 : TEXCOORD2,
            float2 t3 : TEXCOORD3, float2 t4 : TEXCOORD4,
            uniform sampler2D source : TEXUNIT0, uniform float4 weights[2],
            uniform float4 info) : COLOR {
    float4 sum = tex2D(source, t0) * weights[0].x + tex2D(source, t1) * weights[0].y +
                 tex2D(source, t2) * weights[0].z + tex2D(source, t3) * weights[0].w +
                 tex2D(source, t4) * weights[1].x;
    sum = saturate(sum * info.y);
    if (info.x == 10) sum.a = min(16 * sum.a, 1);
    return sum;
}
