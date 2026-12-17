float wrap(float t, float size, float2 bounds, float mode) {
    if (mode < 2) return t;
    float x = t * size;
    if (mode == 2) return clamp(x, bounds.x + 0.5, bounds.y + 0.5) / size;
    return (((int(floor(x)) & int(bounds.x)) | int(bounds.y)) + frac(x)) / size;
}

float4 main(float4 pixel : WPOS, float4 col : TEXCOORD0, float4 stq : TEXCOORD1, float4 extra : TEXCOORD2,
            uniform sampler2D tex : TEXUNIT0, uniform sampler2D layer : TEXUNIT1,
            uniform float4 params[8]) : COLOR {
    if (any(pixel.xy < params[6].xy) || any(pixel.xy >= params[6].zw)) discard;
    float4 mode = params[0]; // texture function (-1 off), alpha enabled, fog enabled, blend override
    float4 test = params[1]; // comparison, reference, invert, constant alpha
    float4 fog = params[2];
    float4 region = params[3];
    float4 dims = params[4];
    float4 lod = params[5];
    float4 c = floor(col * 255 + 0.5);
    if (mode.x >= 0) {
        float2 uv = stq.xy / stq.z;
        uv.x = wrap(uv.x, dims.x, region.xy, dims.z);
        uv.y = wrap(uv.y, dims.y, region.zw, dims.w);
        float level = lod.x + log2(abs(stq.w / stq.z)) * lod.y;
        level = clamp(level, -1, lod.z);
        if (lod.w == 1) level = floor(level);
        float4 t = lod.w == 2 ? tex2D(tex, uv) : tex2Dlod(tex, float4(uv, 0, level));
        t = floor(t * params[7].xxxy + 0.5);
        if (mode.x == 4) c = float4(lerp(t.rgb, c.rgb, c.a / 255), 255);
        else if (mode.x == 5) {
            float4 l = tex2D(layer, extra.xy) * params[7].zzzw;
            c = float4(lerp(t.rgb, l.rgb, l.a / 128), c.a * (t.a + l.a) / 128);
        } else {
            float4 m = floor(c * t / 128);
            if (mode.x == 6) m.rgb = c.rgb * t.rgb * tex2D(layer, extra.xy).rgb * (params[7].z / (255 * 64.0));
            else if (mode.x == 1) m = t;
            else if (mode.x >= 2) m = float4(m.rgb + c.a, mode.x == 2 ? t.a + c.a : t.a);
            c = float4(m.rgb, mode.y > 0 ? m.a : c.a);
        }
        c = min(c, 255);
    }
    if (mode.z > 0) {
        float f = floor(extra.z * 255 + 0.5);
        c.rgb = floor((f * c.rgb + (255 - f) * fog.rgb) / 256);
    }
    float a = c.a, r = test.y;
    bool ok = test.x == 0 ? false : test.x == 1 ? true : test.x == 2 ? a < r :
              test.x == 3 ? a <= r : test.x == 4 ? a == r : test.x == 5 ? a >= r :
              test.x == 6 ? a > r : a != r;
    if (ok == (test.z > 0)) discard;
    return float4(c.rgb / 255, mode.w > 0 ? test.w : a == 255 ? 1 : min(a / 128, 254.0 / 255));
}
