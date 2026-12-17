// Native full-resolution bloom and visibility passes shared with fx_pc.frag.
float4 main(float2 uv : TEXCOORD0, uniform sampler2D source : TEXUNIT0,
            uniform float4 filterInfo) : COLOR {
    float mode = filterInfo.x;
    if (mode == 9 || mode == 12) {
        float2 d = filterInfo.yz;
        float4 sum = tex2D(source, uv - d) + tex2D(source, uv + d) +
                     tex2D(source, uv + float2(d.x, -d.y)) + tex2D(source, uv + float2(-d.x, d.y));
        return sum * (mode == 9 ? 0.26 : 0.25);
    }
    float4 t = tex2D(source, uv);
    if (mode == 8) return t.a == 1 ? t : float4(0, 0, 0, 0);
    if (mode == 10) t.a = min(16 * t.a, 1);
    if (mode == 11) {
        float unseen = 1 - saturate(t.a * (255.0 / 254.0));
        float grey = dot(t.rgb, float3(0.2125, 0.7154, 0.0721)) * 0.8;
        return float4(lerp(t.rgb, grey.xxx, unseen), unseen);
    }
    return t;
}
