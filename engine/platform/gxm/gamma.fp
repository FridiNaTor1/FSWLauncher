// Native-size PC output at neutral brightness. The source is RGBA8,
// so texel centers in the 256-entry ramp are (channel + 0.5) / 256.
float4 main(float2 uv : TEXCOORD0, uniform sampler2D frame : TEXUNIT0,
            uniform sampler2D ramp : TEXUNIT1) : COLOR {
    float3 u = tex2D(frame, uv).rgb * (255.0 / 256.0) + (0.5 / 256.0);
    return float4(tex2D(ramp, float2(u.r, 0.5)).r,
                  tex2D(ramp, float2(u.g, 0.5)).r,
                  tex2D(ramp, float2(u.b, 0.5)).r, 1);
}
