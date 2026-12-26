// lmerge.fp.in (the lightmap's three passes in one draw) for direct reads
// of both textures, in half precision with the constants folded on the
// CPU (gxm_slim.h SlimLightParams). Only where A = 255 cannot occur.
//   f[0] rgb: 1 / the first pass's scale K0
//   f[1] rgb: 1 / the last pass's scale K2, w: (254 / 255) / Ka
//   f[2] lightmap alpha x colour alpha: scale and bias (both x K0), the
//        cap K0; w: Ka
//   f[3] fog: -fog colour / 256, K2 * 255 / 256; no fog: 0
//   f[4] fog: fog colour / 256, 0; no fog: 0, K2; plus the output bias.
//        Both times the last pass's blend factor.
half4 main(half4 col : TEXCOORD0, float2 uv : TEXCOORD1, half4 extra : TEXCOORD2, half4 col2 : TEXCOORD3,
           uniform sampler2D tex : TEXUNIT0, uniform sampler2D lightmap : TEXUNIT1,
           uniform half4 f[5]) : COLOR {
    half4 t = tex2D(tex, uv);
    half4 l = tex2D(lightmap, extra.xy);
    half4 p = min(t * col, f[0]);
    half4 q = min(t * col2, f[1]);
    half m = min(l.a * col.a * f[2].x + f[2].y, f[2].z);
    half4 r = extra.zzzz * f[3] + f[4];
    half4 c = q * r.wwww + r;
    c = p * m + c;
    return half4(c.rgb, q.a * f[2].w);
}
