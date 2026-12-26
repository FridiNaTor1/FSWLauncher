// layer.fp for a blended draw with an alpha test and no depth writes:
// 0 below the threshold f.w leaves the frame as it was (slim.fp.in KIND 2).
half4 main(half4 mul : TEXCOORD0, float2 uv : TEXCOORD1, half4 add : TEXCOORD2,
           uniform sampler2D tex : TEXUNIT0, uniform half4 f) : COLOR {
    half4 o = half4(tex2D(tex, uv)) * mul + add;
    half4 d = o - f;
    return d < half4(0) ? half4(0) : o;
}
