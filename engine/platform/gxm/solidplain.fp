// fv_1m00 with modulated alpha and a redundant alpha test. Keep the
// exact source alpha for blending, even when the target is RGB only.
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1,
            uniform sampler2D tex : TEXUNIT0, uniform float4 f[6]) : COLOR {
    float4 c = col;
    half4 t = tex2D(tex, stq.xy);
    half4 h = half4(c);
    half3 o = h.rgb * t.rgb * half3(f[0].rgb) + half(f[0].w);
    float ca = floor(c.a * 255 + 0.5);
    float ta = floor(float(t.a) * f[1].z + 0.5);
    float a = min(floor(ca * ta / 128), 255);
    float x = a * f[4].y + f[4].z;
    return float4(saturate(o), min(x, 254.0 / 255) + (x >= 254.5 / 128 ? 1.0 / 255 : 0));
}
