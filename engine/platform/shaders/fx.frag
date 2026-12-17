#version 450
// One full-screen effect pass (render/fs_effects.h FxPass) on 8-bit GS values: the texture function or one of the
// FSBLUR tricks, the alpha test, the GS blend's product folded in where the blend is "Cs x FIX (+ Cd)" so that it
// truncates as the GS does, then the output: render targets keep the whole alpha as A / 255, frame passes write
// the frame's two attachments like gs.frag (min(A, 0x80) / 0x80 and A / 255).
layout(location = 0) in vec2 vUV;
layout(set = 0, binding = 0) uniform sampler2D uColour;  // the source's colour
layout(set = 0, binding = 1) uniform sampler2D uAlpha;   // the source's alpha: the frame's alpha attachment (.r) or
                                                         // the render target itself (.a)
#ifdef FSW_MS_DEPTH
// MSAA (vk_gs fx_ms.frag): the frame's depth is multisampled; its sample 0 stands for the pixel (a sample-zero
// depth resolve)
layout(set = 0, binding = 2) uniform sampler2DMS uDepth;
#define DEPTH_SIZE textureSize(uDepth)
#else
layout(set = 0, binding = 2) uniform sampler2D uDepth;   // the frame's depth (DepthAlpha)
#define DEPTH_SIZE textureSize(uDepth, 0)
#endif
layout(push_constant) uniform PC {
    vec4 colour;
    vec4 params;
    ivec4 mode;
} pc;
layout(location = 0) out vec4 oColour;
layout(location = 1) out vec4 oAlpha;

const int M_COLOUR = 0, M_DECAL = 1, M_MODULATE = 2, M_DEPTH_ALPHA = 3, M_ALPHA_CLUT = 4, M_DEPTH_COLOUR = 5,
          M_MONO_REMAP = 6, M_DEPTH_THRESHOLD = 7;
const int F_TCC = 1, F_FRAME_SOURCE = 2, F_FRAME_TARGET = 4, F_FOLD_FIX = 8, F_LINEAR = 16;

bool alphaTest(float a) {
    float r = float(pc.mode.w);
    switch (pc.mode.z) {
    case 0: return false;
    case 1: return true;
    case 2: return a < r;
    case 3: return a <= r;
    case 4: return a == r;
    case 5: return a >= r;
    case 6: return a > r;
    default: return a != r;
    }
}

// A source texel as 8-bit values: the frame's colour with its alpha attachment, or a render target
vec4 fetch(ivec2 p) {
    ivec2 hi = textureSize(uColour, 0) - 1;
    p = clamp(p, ivec2(0), hi);
    vec4 t = texelFetch(uColour, p, 0);
    t.a = (pc.mode.y & F_FRAME_SOURCE) != 0 ? texelFetch(uAlpha, p, 0).r : t.a;
    return floor(t * 255.0 + 0.5);
}

// FSBLUR's FOV CLUT on an alpha byte: entries 0 and 1 0x80, entry i i >> 1
float fovClut(float a) {
    int i = int(a);
    return i < 2 ? 128.0 : float(i >> 1);
}

// The GS's texture sampling (TEX1 MMAG / MMIN): nearest, or bilinear on the coordinate truncated to 1/16 texel with
// 4-bit weights, the sum truncated; `clut` puts each texel's alpha through the FOV CLUT first
vec4 gsSample(vec2 uv, bool clut) {
    vec2 p = uv * vec2(textureSize(uColour, 0));
    if ((pc.mode.y & F_LINEAR) == 0) {
        vec4 t = fetch(ivec2(floor(p + 1.0 / 1024.0)));
        if (clut) t.a = fovClut(t.a);
        return t;
    }
    // (a hair added: the interpolated coordinate lands a rounding error below the GS's exact 1/16 steps)
    ivec2 q = ivec2(floor(p * 16.0 + 1.0 / 64.0)) - 8;
    ivec2 i = q >> 4;
    vec2 f = vec2(q & 15);
    vec4 t00 = fetch(i), t10 = fetch(i + ivec2(1, 0)), t01 = fetch(i + ivec2(0, 1)), t11 = fetch(i + ivec2(1, 1));
    if (clut) {
        t00.a = fovClut(t00.a);
        t10.a = fovClut(t10.a);
        t01.a = fovClut(t01.a);
        t11.a = fovClut(t11.a);
    }
    vec4 s = t00 * ((16.0 - f.x) * (16.0 - f.y)) + t10 * (f.x * (16.0 - f.y)) + t01 * ((16.0 - f.x) * f.y) + t11 * (f.x * f.y);
    return min(floor(s / 256.0), vec4(255.0));
}

// The frame's Z inverted (ZBufferInvert: 0xffffff - z) as three bytes
vec3 invZBytes(ivec2 p) {
    p = clamp(p, ivec2(0), DEPTH_SIZE - 1);
    float d = texelFetch(uDepth, p, 0).r;
    uint z = 0xffffffu - uint(min(floor(max(d, 0.0) * 16777216.0), 16777215.0));
    return vec3(float(z & 0xffu), float((z >> 8) & 0xffu), float(z >> 16));
}

void main() {
    vec4 c = pc.colour;
    int mode = pc.mode.x;
    bool tcc = (pc.mode.y & F_TCC) != 0;
    if (mode == M_DEPTH_COLOUR) {
        float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
        uint z = uint(min(floor(max(d, 0.0) * 16777216.0), 16777215.0));
        c = vec4(float(z & 0xffu), float((z >> 8) & 0xffu), float(z >> 16), 128.0);
    } else if (mode == M_DEPTH_ALPHA) {
        // the Z buffer's bits 9..15 into alpha bits 1..7 (bit 0 left out: nothing reads it, render/fs_effects.h)
        float d = texelFetch(uDepth, ivec2(gl_FragCoord.xy), 0).r;
        uint z = uint(min(floor(max(d, 0.0) * 16777216.0), 16777215.0));
        c = vec4(0.0, 0.0, 0.0, float((z >> 8) & 0xfeu));
    } else if (mode == M_DEPTH_THRESHOLD) {
        // FSFOW: the inverted Z as the PSMZ24 copy holds it (bilinear per byte with the GS's 4-bit weights), the
        // sprite (Z = params.z) kept where its Z >= that (TEST GEQUAL)
        vec2 p = vUV * vec2(DEPTH_SIZE);
        ivec2 q = ivec2(floor(p * 16.0 + 1.0 / 64.0)) - 8;
        ivec2 i = q >> 4;
        vec2 f = vec2(q & 15);
        vec3 s = invZBytes(i) * ((16.0 - f.x) * (16.0 - f.y)) + invZBytes(i + ivec2(1, 0)) * (f.x * (16.0 - f.y)) +
                 invZBytes(i + ivec2(0, 1)) * ((16.0 - f.x) * f.y) + invZBytes(i + ivec2(1, 1)) * (f.x * f.y);
        uvec3 b = uvec3(min(floor(s / 256.0), vec3(255.0)));
        uint zs = b.x | (b.y << 8) | (b.z << 16);
        uint zp = uint(pc.params.z * 16777216.0 + 0.5);
        if (zp < zs) discard;
    } else if (mode == M_MONO_REMAP) {
        // FSFOW's in-place monochrome RGBREMAP: each pass reads what the previous one wrote (fs_effects.h)
        vec4 t = gsSample(vUV, false);
        float g = floor(t.r * c.r / 128.0);
        g = min(255.0, g + floor(g * c.g / 128.0));
        g = min(255.0, g + floor(g * c.b / 128.0));
        c = vec4(g, g, g, t.a);
    } else if (mode == M_ALPHA_CLUT) {
        // each texel's alpha through the CLUT, then filtered; the colour stays the target pixel's own
        c.a = gsSample(vUV, true).a;
        c.rgb = floor(texelFetch(uColour, clamp(ivec2(gl_FragCoord.xy), ivec2(0), textureSize(uColour, 0) - 1), 0).rgb * 255.0 + 0.5);
    } else if (mode != M_COLOUR) {
        vec4 t = gsSample(vUV, false);
        if (mode == M_DECAL) {
            c.rgb = t.rgb;
            c.a = tcc ? t.a : c.a;
        } else {
            c.rgb = floor(c.rgb * t.rgb / 128.0);
            c.a = tcc ? floor(c.a * t.a / 128.0) : c.a;
        }
        c = min(c, vec4(255.0));
    }
    if (!alphaTest(c.a)) discard;
    vec3 rgb = c.rgb;
    if ((pc.mode.y & F_FOLD_FIX) != 0) rgb = floor(rgb * pc.params.x / 128.0);
    rgb = clamp(rgb - pc.params.y, 0.0, 255.0) / 255.0;
    if ((pc.mode.y & F_FRAME_TARGET) != 0) {
        oColour = vec4(rgb, min(c.a, 128.0) / 128.0);
        oAlpha = vec4(c.a / 255.0);
    } else {
        oColour = vec4(rgb, c.a / 255.0);
        oAlpha = vec4(0.0);
    }
}
