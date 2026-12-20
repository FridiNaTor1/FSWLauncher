#version 450
// Full-screen effect passes (render/fs_effects.h, drawn by vk_gs): quads already in the target's clip space with
// normalised texture coordinates (vk_gs maps the original's units), Z the pass's sprite Z.
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUV;
layout(push_constant) uniform PC {
    vec4 colour;  // RGBAQ, 0..255
    vec4 params;  // x: FIX folded into the pixel (GS Cs * FIX >> 7), y: output bias (0..255 units), z: Z (0..1)
    ivec4 mode;   // x: FxMode, y: flags, z: alpha test, w: alpha reference
} pc;
layout(location = 0) out vec2 vUV;
void main() {
    vUV = aUV;
    gl_Position = vec4(aPos, pc.params.z, 1.0);
}
