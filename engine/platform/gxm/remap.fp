// RGBREMAP::DoRemap at native resolution. rect is the rounded 4:3
// rectangle in pixels. controls = brightness multiplier, tone (1 PS2,
// 2 PC), dither.
// PC: the high bytes of the 256-entry display ramp (PcGammaRamp).
float4 main(float2 uv : TEXCOORD0, uniform sampler2D frame : TEXUNIT0,
            uniform sampler2D ramp : TEXUNIT1, uniform float4 rect, uniform float3 controls) : COLOR {
    float3 rgb = tex2D(frame, uv).rgb * controls.x;
    if (controls.y > 0.5 && controls.y < 1.5) rgb = pow(max(rgb, 0.0), 0.99235);
    if (controls.z > 0) {
        float2 pixel = floor(uv * float2(960, 544)) + 0.5;
        float2 d = floor((pixel - rect.xy) * float2(640, 512) / rect.zw);
        d -= floor(d * 0.25) * 4;
        float4 ditherRow = d.y < 1 ? float4(-4, 2, -3, 3) :
                     d.y < 2 ? float4(0, -2, 1, -1) :
                     d.y < 3 ? float4(-3, 3, -4, 2) : float4(1, -1, 0, -2);
        float bias = d.x < 1 ? ditherRow.x : d.x < 2 ? ditherRow.y : d.x < 3 ? ditherRow.z : ditherRow.w;
        rgb = floor(clamp(floor(rgb * 255 + 0.5) + bias, 0, 255) / 8) * (8.0 / 255.0);
    }
    if (controls.y > 1.5) {
        // Nearest at (c * 255 + 0.5) / 256 selects round(c * 255).
        float3 u = saturate(rgb) * (255.0 / 256.0) + (0.5 / 256.0);
        rgb = float3(tex2D(ramp, float2(u.r, 0.5)).r,
                     tex2D(ramp, float2(u.g, 0.5)).r,
                     tex2D(ramp, float2(u.b, 0.5)).r);
    }
    return float4(rgb, 1);
}
