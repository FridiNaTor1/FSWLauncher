// fv_1m10 with texture alpha and a forward > or >= test, with the
// half-step threshold from fastParams. Saturate before testing
// (including > 255).
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2,
            uniform sampler2D tex : TEXUNIT0, uniform float4 f[6]) : COLOR {
    float4 c = col;
    half4 t = tex2D(tex, stq.xy);
    half4 h = half4(c);
    half3 o = h.rgb * t.rgb * half3(f[0].rgb) + half(f[0].w);
    half g = half(extra.z);
    o = lerp(half3(f[3].rgb), saturate(o) * half(f[3].w), g) + half(f[4].x);
    // The alpha product in float (native): the PS2's rounded bytes and
    // floor only move the cut edge by under one alpha level.
    float a = min(c.a * float(t.a) * f[1].z * (255.0 / 128), 255);
    if (a + f[2].z < 0) discard;
    float x = a * f[4].y + f[4].z;
    return float4(saturate(o), min(x, 254.0 / 255) + (x >= 254.5 / 128 ? 1.0 / 255 : 0));
}
