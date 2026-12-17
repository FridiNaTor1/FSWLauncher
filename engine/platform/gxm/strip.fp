// PAL strip passes. Intermediates carry all eight alpha bits.
float4 main(float2 uv : TEXCOORD0, float4 pixel : WPOS, uniform sampler2D source : TEXUNIT0,
            uniform sampler2D depthMap : TEXUNIT1, uniform float4 settings[4]) : COLOR {
    float4 c = settings[0];
    float4 modes = settings[1]; // mode, frame source, frame destination, texture alpha
    float4 blend = settings[2]; // fixed scale, alpha override, test, reference
    float4 size = settings[3]; // source extent in full-size texture, depth threshold, bias
    float2 texel = float2(1.0 / 960, 1.0 / 544);
    float2 coord = clamp(uv * size.xy, texel * 0.5, size.xy - texel * 0.5);
    float4 t = floor(tex2D(source, coord) * 255 + 0.5);
    if (modes.y > 0 && t.a < 255) t.a = floor(t.a * (128.0 / 254.0) + 0.5);
    if (modes.x == 1) c = float4(t.rgb, modes.w > 0 ? t.a : c.a);
    if (modes.x == 2) {
        float4 m = floor(c * t / 128);
        c = min(float4(m.rgb, modes.w > 0 ? m.a : c.a), 255);
    }
    if (modes.x == 3 || modes.x == 5 || modes.x == 7) {
        float z = min(floor(tex2D(depthMap, uv).r * 16777216), 16777215);
        if (modes.x == 7 && size.z < 16777215 - z) discard;
        if (modes.x == 3) c.a = fmod(floor(z / 512), 128) * 2;
        if (modes.x == 5) c.rgb = fmod(floor(z / float3(1, 256, 65536)), 256);
    }
    if (modes.x == 4) {
        c.a = t.a < 2 ? 128 : floor(t.a * 0.5);
        c.rgb = tex2D(source, pixel.xy * texel).rgb * 255;
    }
    if (modes.x == 6) {
        float g = floor(t.r * c.r / 128);
        g = min(255, g + floor(g * c.g / 128));
        g = min(255, g + floor(g * c.b / 128));
        c = float4(g, g, g, t.a);
    }
    if ((blend.z == 4 && c.a != blend.w) || (blend.z == 2 && c.a >= blend.w)) discard;
    if (blend.x >= 0) c.rgb = floor(c.rgb * blend.x);
    float a = modes.z > 0 ? min(c.a / 128, 1) : c.a / 255;
    return float4(saturate((c.rgb - size.w) / 255), blend.y >= 0 ? blend.y : a);
}
