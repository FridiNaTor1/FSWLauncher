// The texel as it is (effect.fp mode 0): the blurred bloom, added to the frame.
half4 main(float2 uv : TEXCOORD0, uniform sampler2D source : TEXUNIT0) : COLOR {
    return half4(tex2D(source, uv));
}
