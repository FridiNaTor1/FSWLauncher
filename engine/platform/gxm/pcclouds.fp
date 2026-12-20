// SkyFlatPSH (0x1063e8c8). The cloud grid writes RGB with source
// alpha blending. A zero product already leaves the target intact.
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D layer : TEXUNIT1,
            uniform float4 f[6]) : COLOR {
    float4 t = floor(tex2D(tex, stq.xy) * f[0].xxxy + 0.5);
    float4 l = tex2D(layer, extra.xy) * f[0].zzzw;
    float a = min(floor(col.a * 255 + 0.5) * (t.a + l.a) / 128, 255);
    return float4(lerp(t.rgb, l.rgb, l.a / 128) / 255, a == 255 ? 1 : min(a / 128, 254.0 / 255));
}
