// SkyFlat draws both layers over the same RGB destination. The first
// contribution survives in proportion to the second layer's transparency.
// Keep the usual GS colour modulation and the 0..128 alpha scale.
half alphaOf(half a, float scale, float vertex) {
    float x = floor(floor(float(a) * scale + 0.5) * vertex / 128);
    return half(min(x / 128, 254.0 / 255) + (x >= 255 ? 1.0 / 255 : 0));
}
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D layer : TEXUNIT1,
            uniform float4 f[6]) : COLOR {
    half4 t = tex2D(tex, stq.xy);
    half4 l = tex2D(layer, extra.xy);
    float ca = floor(col.a * 255 + 0.5);
    half b = alphaOf(l.a, f[0].w, ca);
    half a = alphaOf(t.a, f[0].y, ca) * (1 - b);
    half3 x = saturate(half3(col.rgb) * t.rgb * half(f[0].x / 128) - half(0.499 / 255));
    half3 y = saturate(half3(col.rgb) * l.rgb * half(f[0].z / 128) - half(0.499 / 255));
    return float4((x * a + y * b) / max(a + b, half(1.0 / 256)), a + b);
}
