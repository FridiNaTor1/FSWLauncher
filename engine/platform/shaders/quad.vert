#version 450
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#endif
// Particles on tile GPUs (render/quad_cutout.h WholeQuads: one texture, colour and fog for each quad): gs.vert's places,
// and what quad.frag needs worked out once for each corner instead of for each pixel.
layout(location = 0) in vec3 aPos;     // frame x, y; z normalised (larger = nearer); times aW
layout(location = 1) in vec4 aColor;   // RGBAQ bytes / 255
layout(location = 2) in vec3 aSTQ;
layout(location = 3) in float aFog;    // FOG / 255
layout(location = 4) in float aW;      // clip w
layout(push_constant) uniform PC {
    vec4 map;      // ndc.xy = pos.xy * map.xy + map.zw
    vec4 fogcol;   // FOGCOL, 0..255
    vec4 region;
    vec4 lod;      // GS mip LOD: K, 2^L, max level
    vec2 texSize;
    int flags;
    int tfx;
    int atst;
    int aref;
#ifdef FSW_MULTIVIEW
    layout(offset = 96) vec4 eyeScale;
    vec4 eyeShift;
#endif
} pc;
layout(location = 0) out vec2 vUV;
layout(location = 1) flat out vec4 vFactor;  // the texel's: rgb, and the alpha's in whole numbers of 0x80
layout(location = 2) flat out vec4 vAdd;     // rgb: the fog's share; w: what the alpha has to exceed
layout(location = 3) flat out float vLevel;  // gs.frag gsLod

void main() {
    vUV = aSTQ.xy;  // (Q is 1)
    vec4 c = floor(aColor * 255.0 + 0.5) / 128.0;
    float fog = (pc.flags & 4) != 0 ? floor(aFog * 255.0 + 0.5) : 256.0;
    // gs.frag's floors take half a step of the colour on average
    vFactor = vec4(c.rgb * (fog / 256.0), c.a);
    vAdd = vec4(pc.fogcol.rgb * (max(255.0 - fog, 0.0) / (255.0 * 256.0)) - 0.499 / 255.0, pc.atst == 6 ? float(pc.aref) : pc.atst == 5 ? float(pc.aref) - 0.5 : -1.0);
    float level = (pc.flags & 512) != 0 ? pc.lod.x : log2(max(aW, 1e-6)) * pc.lod.y + pc.lod.x;
    if (level >= 0.0) {
        level = (pc.flags & 1024) != 0 ? min(level, pc.lod.z) : 0.0;
        if ((pc.flags & 2048) != 0) level = floor(level);
        level = max(level, 1.0 / 4096.0);
    }
    vLevel = level;
    gl_Position = vec4(aPos.xy * pc.map.xy + pc.map.zw * aW, aPos.z, aW);
#ifdef FSW_MULTIVIEW
    if (gl_ViewIndex != 0)
        gl_Position.xy = gl_Position.xy * pc.eyeScale.xy + pc.eyeScale.zw * gl_Position.w + pc.eyeShift.xy;
#endif
}
