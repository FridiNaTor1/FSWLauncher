#version 450
// The short pixel programs of tile GPUs: gs.frag's picture (at most a level or two beside it) for the meshes that take one
// texture (MODULATE or none), the vertex colour, fog and an alpha test. gs.frag's steps are the original's 8-bit ones with
// a floor after each; here the products stay fractions and `bias` brings the output's rounding down to those floors.
// FSW_LIGHTMAP: the lightmap shading's three passes in one opaque draw (render/lightmap_merge.h): the base texture, times
// the lightmap's alpha, plus the lit base texture with the fog.
// FSW_MSAA: with the alpha test as coverage (gs.frag).
// kCover: in a frame drawn in one go (vk_gs drawTileFrame) the colour's alpha says where the glow of the sky comes from
// and where it goes: 1 the sky (the original's alpha 0xff), about 1/2 the rest of the world, 0 what is drawn after the
// glow.
precision mediump float;
precision highp int;
layout(location = 0) noperspective in vec4 vColor;
layout(location = 1) in highp vec2 vUV;
layout(location = 2) noperspective in float vFog;
layout(location = 4) in vec4 vColorNear;  // these two: a triangle that reaches behind the camera (mesh.vert)
layout(location = 5) in vec2 vFogNear;
#ifdef FSW_LIGHTMAP
layout(location = 3) in highp vec2 vSecondUV;
layout(location = 6) noperspective in vec4 vLight;
layout(location = 7) in vec4 vLightNear;
layout(set = 2, binding = 0) uniform sampler2D uSecond;
#endif
layout(set = 0, binding = 0) uniform sampler2D uTex;
// vk_gs TileConstants: all colours 0..1
layout(push_constant) uniform PC {
    highp vec4 map;
    vec4 fog;           // rgb the fog's colour, w the share of a pixel the fog leaves of the picture at most
    vec4 factor;        // the texel's: rgb x, alpha y and offset z; w the output bias
    highp vec4 lod;     // K, 2^L, max level; w 1: no fog
    vec2 light;         // FSW_LIGHTMAP: the lightmap alpha's factor and offset
    float samples;      // the target's samples
    float add;          // FSW_LIGHTMAP: the last pass's factor
    highp vec2 test;    // the alpha test: passes where alpha * x + y > 0 (alpha 0..255)
    int mesh;           // (the vertex program's)
    float cover;        // kCover: the world's or 0
} pc;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oAlpha;
layout(constant_id = 0) const bool kTest = false;
layout(constant_id = 1) const int kSampling = 0;  // the mip level: 0 the original's (gs.frag gsLod), 1 its nearest one, 2 the texture unit's
layout(constant_id = 2) const bool kCover = false;

vec4 texel() {
    if (kSampling == 2) return texture(uTex, vUV);
    highp float level = min(pc.lod.x - log2(gl_FragCoord.w) * pc.lod.y, pc.lod.z);
    if (kSampling == 1) level = floor(level) + 1.0 / 4096.0;
    return textureLod(uTex, vUV, level);
}

void main() {
    bool near = vFogNear.y > 0.0;
    vec4 c = near ? vColorNear : vColor;
    vec4 t = texel();
    float fog = max(near ? vFogNear.x : vFog, pc.lod.w);
#ifdef FSW_LIGHTMAP
    vec4 last = near ? vLightNear : vLight;
    float shade = min(c.a * (texture(uSecond, vSecondUV).a * pc.light.x + pc.light.y), 1.0);
    vec3 rgb = min(last.rgb * t.rgb * pc.factor.x, 1.0);
    rgb = min(c.rgb * t.rgb * pc.factor.x, 1.0) * shade + (rgb * (fog * pc.fog.w) + pc.fog.rgb * (1.0 - fog)) * pc.add;
    float a = last.a * (t.a * pc.factor.y + pc.factor.z);
#else
    vec3 rgb = min(c.rgb * t.rgb * pc.factor.x, 1.0) * (fog * pc.fog.w) + pc.fog.rgb * (1.0 - fog);
    float a = c.a * (t.a * pc.factor.y + pc.factor.z);
#endif
    if (kTest) {
        highp float d = a * (255.0 * pc.test.x) + pc.test.y;
#ifdef FSW_MSAA
        int n = int(clamp(d / max(fwidth(a) * 255.0, 1.0) + 0.5, 0.0, 1.0) * pc.samples + 0.5);
        if (n == 0) discard;
        gl_SampleMask[0] = (1 << n) - 1;
#else
        if (d <= 0.0) discard;
#endif
    }
#ifdef FSW_MSAA
    else gl_SampleMask[0] = -1;
#endif
    oColor = vec4(rgb + pc.factor.w, !kCover ? a * (255.0 / 128.0) : a > 254.5 / 255.0 && pc.cover > 0.0 ? 1.0 : pc.cover);
    oAlpha = vec4(a);
}
