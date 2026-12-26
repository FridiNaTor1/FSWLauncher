// The PC version's display ramp (gamma.fp, PcGammaRamp) as a polynomial of
// degree 6 with the brightness folded into it (gxm_slim.h ToneParams):
// within one level of the table, without its three dependent reads.
//   k[0]: scale and offset of x, scale and offset of the linear part
//   k[1]: factors of x^6, x^4, x^2
half4 main(float2 uv : TEXCOORD0, uniform sampler2D frame : TEXUNIT0, uniform half4 k[2]) : COLOR {
    half4 c = tex2D(frame, uv);
    half4 x = c * k[0].x + k[0].y;
    half4 y = x * x;
    half4 q = c * k[0].z + k[0].w;
    return ((y * k[1].x + k[1].y) * y + k[1].z) * y + q;
}
