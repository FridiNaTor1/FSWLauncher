// The bloom's mask (PSH_BloomMask): only the pixels that the game marked
// with alpha 255 (effect.fp mode 8). At half size a pixel's centre lies on
// the corner of four frame pixels; it takes the mean of two that lie across
// from each other (blur5.vp's offsets), which comes closer to the full-size
// bloom than any one of them.
half4 main(float2 a : TEXCOORD1, float2 b : TEXCOORD2, uniform sampler2D source : TEXUNIT0) : COLOR {
    half4 p = tex2D(source, a);
    half4 q = tex2D(source, b);
    return p * (half(.5) * step(half(.998), p.a)) + q * (half(.5) * step(half(.998), q.a));
}
