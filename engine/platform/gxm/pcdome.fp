// SkyDomePSH (0x1063e450). The dome's vertex alpha interpolates
// between the texture and the sky lights. Mark the result for bloom.
float4 main(float4 col : TEXCOORD0, float4 stq : TEXCOORD1,
            uniform sampler2D tex : TEXUNIT0, uniform float4 f[6]) : COLOR {
    float4 c = floor(col * 255 + 0.5);
    float3 t = floor(tex2D(tex, stq.xy).rgb * f[0].x + 0.5);
    return float4(lerp(t, c.rgb, c.a / 255) / 255, 1);
}
