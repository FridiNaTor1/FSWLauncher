// blur5.fp in half precision: the taps of one distance share a weight, and
// the weights carry the gain (and the last pass's 16 for the alpha). The
// output limits the sum to 1.
half4 main(float2 t0 : TEXCOORD0, float2 t1 : TEXCOORD1, float2 t2 : TEXCOORD2, float2 t3 : TEXCOORD3,
           float2 t4 : TEXCOORD4, uniform sampler2D source : TEXUNIT0, uniform half4 weights[3]) : COLOR {
    half4 a = tex2D(source, t0);
    half4 b = half4(tex2D(source, t1)) + half4(tex2D(source, t2));
    half4 c = half4(tex2D(source, t3)) + half4(tex2D(source, t4));
    return a * weights[0] + b * weights[1] + c * weights[2];
}
