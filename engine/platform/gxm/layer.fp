// A textured display-list draw whose pixels all count (layer.vp).
half4 main(half4 mul : TEXCOORD0, float2 uv : TEXCOORD1, half4 add : TEXCOORD2,
           uniform sampler2D tex : TEXUNIT0) : COLOR {
    return half4(tex2D(tex, uv)) * mul + add;
}
