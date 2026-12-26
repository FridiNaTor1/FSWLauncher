#version 450
// Particles on tile GPUs (quad.vert): gs.frag's MODULATE with the texture's alpha, fog and alpha test in a few steps of half
// precision. Smoke in front of the face runs it twenty times for each pixel.
precision mediump float;
precision highp int;
layout(location = 0) in highp vec2 vUV;
layout(location = 1) flat in vec4 vFactor;
layout(location = 2) flat in vec4 vAdd;
layout(location = 3) flat in float vLevel;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(constant_id = 0) const bool kTest = true;
layout(constant_id = 1) const int kSampling = 0;  // 2: the texture unit's own level
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oAlpha;

void main() {
    vec4 t = kSampling == 2 ? texture(uTex, vUV) : textureLod(uTex, vUV, vLevel);
    float a = floor(floor(t.a * 255.0 + 0.5) * vFactor.a);
    if (kTest && a <= vAdd.w) discard;
    oColor = vec4(t.rgb * vFactor.rgb + vAdd.rgb, a * (1.0 / 128.0));
    oAlpha = vec4(a * (1.0 / 255.0));
}
