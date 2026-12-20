// GPU self-test only: a constant colour, the frame's cost without the
// per-pixel program work (same parameter layout as fast.fp.in).
float4 main(uniform float4 f[6]) : COLOR {
    return f[3];
}
