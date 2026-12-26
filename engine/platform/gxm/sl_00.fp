#define FOG 0
#define KIND 0
// Template of the slim draw programs sl_<F><K>.fp
// (tools/vita/draw-variants.py writes them): the common modulate draws of
// fast.fp.in with a direct texture read, in half precision and with every
// constant folded on the CPU (gxm_slim.h SlimParams). The colour
// maths, the 8-bit biases and the alpha encoding are those of fast.fp.in.
//
//   FOG   1: vertex fog.
//   KIND  0: no alpha test, and A = 255 (the bloom mask's marker) cannot
//            occur: the highest vertex and texel alphas are 128.
//         1: no alpha test, the marker is possible.
//         2: a blended draw without depth writes. Below the threshold the
//            colour and alpha are 0, which leaves the frame as it was (the
//            blend keeps the frame's alpha there): the same picture as a
//            discard, but the GPU keeps its hidden-surface order.
//         3: the alpha test drops the pixel (draws that write depth).
//
// Parameters f[5]:
//   f[0] the highest value of texel x colour: rgb 1 / K, a (254 / 255) / Ka
//   f[1] FOG 0: K in rgb, Ka in w. FOG 1: -fog colour / 256, K * 255 / 256
//   f[2] FOG 0: the biases. FOG 1: fog colour / 256 + bias in rgb, 0 in w
//   f[3] w: the threshold / Ka (KIND 1: the marker's); rgb 0 (KIND 1: 2),
//        so that only the alpha decides
//   f[4] x: Ka (FOG 1)
half4 main(half4 col : TEXCOORD0, float2 uv : TEXCOORD1,
#if FOG
           half4 extra : TEXCOORD2,
#endif
           uniform sampler2D tex : TEXUNIT0, uniform half4 f[5]) : COLOR {
    half4 p = half4(tex2D(tex, uv)) * col;
#if KIND == 3
    if (p.a < f[3].w) discard;
#endif
    half4 o = min(p, f[0]);
#if FOG
    half4 r = extra.zzzz * f[1] + f[2];
    half4 c = o * r.wwww + r;
    c.a = o.a * f[4].x;
#else
    half4 c = o * f[1] + f[2];
#endif
#if KIND == 1
    half4 d = p - f[3];
    c = d < half4(0) ? c : half4(1);
#elif KIND == 2
    half4 d = p - f[3];
    c = d < half4(0) ? half4(0) : c;
#endif
    return c;
}
