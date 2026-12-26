// gsclouds.fp in half precision. Both layers over the same destination:
// x * a * (1 - b) + y * b over the frame times 1 - a * (1 - b) - b, so the
// colour leaves premultiplied (blend One, OneMinusSrcAlpha) and needs no
// division. RGB only (the draw's mask), colours up to 128.
//   f[0] rgb: the first layer's scale K, w: its alpha scale
//   f[1] the same for the second layer
//   f[2] x: the colour bias, y: the alpha bias
half4 main(half4 col : TEXCOORD0, float2 uv : TEXCOORD1, float2 uv2 : TEXCOORD2,
           uniform sampler2D tex : TEXUNIT0, uniform sampler2D layer : TEXUNIT1, uniform half4 f[3]) : COLOR {
    half4 x = half4(tex2D(tex, uv)) * col * f[0] + f[2].xxxy;
    half4 y = half4(tex2D(layer, uv2)) * col * f[1] + f[2].xxxy;
    x.a = x.a - x.a * y.a;
    half3 c = x.rgb * x.a + y.rgb * y.a;
    return half4(c, x.a + y.a);
}
