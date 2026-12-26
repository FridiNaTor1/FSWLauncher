#version 450
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#endif
// The GS pixel pipeline for one draw, on 8-bit GS values (0x80 = 1.0): texture function (TEX0.TFX / TCC), fog,
// alpha test (TEST.ATE / ATST / AREF; the backend runs AFAIL's second pass with `invert`), then the output: colour
// as UNORM, alpha as min(A, 0x80) / 0x80 (render/draw_state.h; what DstAlpha blending reads), and the whole 8-bit
// alpha as A / 255 into the second attachment (what the full-screen effects read: fx.frag). Blending is the
// fixed-function blend state.
layout(location = 0) noperspective in vec4 vColor;
layout(location = 1) in vec3 vSTQ;
layout(location = 2) noperspective in float vFog;
layout(location = 3) in vec2 vSecondUV;
layout(location = 4) in vec4 vColorNear;  // these two: a triangle that reaches behind the camera (mesh.vert)
layout(location = 5) in vec2 vFogNear;
layout(set = 2, binding = 0) uniform sampler2D uSecond;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(set = 0, binding = 1, std430) readonly buffer Palette0 { uint table0[]; };
layout(set = 2, binding = 1, std430) readonly buffer Palette1 { uint table1[]; };
layout(push_constant) uniform PC {
    vec4 map;
    vec4 fogcol;
    vec4 region;
    vec4 lod;      // GS mip LOD (render/draw_state.h MipLod): K, 2^L, max level
    vec2 texSize;
    int flags;
    int tfx;
    int atst;
    int aref;
    int mesh;
    int sampling;
} pc;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oAlpha;
// Pipeline variants (vk_gs PipelineKey): the same pixels with less code. kTest false: the draw's alpha test cannot
// drop a pixel (no test, or one that passes every alpha the draw can produce), so the program has no discard and
// tile GPUs keep early depth / hidden-surface removal. kGeneral false: the draw needs none of the compact-texture
// sampling, region wrap or two-layer functions (tfx 0..3 on an RGBA texture or none).
layout(constant_id = 0) const bool kTest = true;
layout(constant_id = 1) const bool kGeneral = true;
layout(constant_id = 2) const bool kCover = false;  // the colour's alpha is tile.frag's cover (fogcol.w)

const int F_TEXTURED = 1, F_TCC = 2, F_FOG = 4, F_ATEST = 8, F_INVERT = 16, F_REGION_U = 32, F_REGION_V = 64,
          F_REPEAT_U = 128, F_REPEAT_V = 256, F_LOD_FIXED = 512, F_MIPMAP = 1024, F_MIP_NEAREST = 2048, F_GRADIENTS = 4096,
          F_COVERAGE = 8192, F_SAMPLES_SHIFT = 14;

// The GS's LOD (TEX1; render/draw_state.cpp MipLodLevel is the CPU reference): LCM ? K : log2(1 / Q) * 2^L + K, Q the
// pixel's GS Q (vSTQ.z interpolated as the GS does: times gl_FragCoord.w = 1 / w for 3D vertices, 1 for 2D). Below
// 0 the texture is magnified (Vulkan takes the mag filter for lambda <= 0); else the minifying filter at the level
// clamped to MXL, the integer part for *_MIPMAP_NEAREST (a hair above it so that lambda > 0 picks the min filter
// and the nearest-level rounding lands on it).
float gsLod() {
    float lod = (pc.flags & F_LOD_FIXED) != 0 ? pc.lod.x : log2(1.0 / (vSTQ.z * gl_FragCoord.w)) * pc.lod.y + pc.lod.x;
    if (lod < 0.0) return -1.0;
    if ((pc.flags & F_MIPMAP) == 0) return 1.0 / 4096.0;
    float l = min(lod, pc.lod.z);
    if ((pc.flags & F_MIP_NEAREST) != 0) l = floor(l);
    return max(l, 1.0 / 4096.0);
}

bool alphaTest(float a) {
    float r = float(pc.aref);
    switch (pc.atst) {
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

float wrapRegion(float t, float size, float lo, float hi, bool repeat) {
    float texel = t * size;
    if (repeat) {  // REGION_REPEAT: (u & MINU) | MAXU
        int u = int(floor(texel));
        return (float((u & int(lo)) | int(hi)) + fract(texel)) / size;
    }
    return clamp(texel, lo + 0.5, hi + 0.5) / size;  // REGION_CLAMP: MINU..MAXU inclusive
}

// The palette lookup precedes filtering, including between mip levels.
// Sample at texel centres so the bound sampler applies its usual edge modes.
vec4 unpackPixel(sampler2D tex, vec2 uv, int level, int mode, bool second) {
    uvec2 pair = uvec2(textureLod(tex, uv, float(level)).rg * 255.0 + 0.5);
    if ((mode & 3) == 1) {
        uint c = second ? table1[pair.x] : table0[pair.x];
        return unpackUnorm4x8(c);
    }
    uint c = pair.x | (pair.y << 8);
    return vec4(uvec4(c & 31u, (c >> 5) & 31u, (c >> 10) & 31u, (c >> 15) * 16u)) * (8.0 / 255.0);
}

vec4 filteredLevel(sampler2D tex, vec2 uv, int level, int mode, bool second, bool linear) {
    vec2 size = vec2(textureSize(tex, level));
    vec2 p = uv * size;
    if (!linear) return unpackPixel(tex, (floor(p) + 0.5) / size, level, mode, second);
    vec2 base = floor(p - 0.5) + 0.5;
    vec2 f = fract(p - 0.5);
    vec4 a = unpackPixel(tex, base / size, level, mode, second);
    vec4 b = unpackPixel(tex, (base + vec2(1,0)) / size, level, mode, second);
    vec4 c = unpackPixel(tex, (base + vec2(0,1)) / size, level, mode, second);
    vec4 d = unpackPixel(tex, (base + 1.0) / size, level, mode, second);
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

vec4 sampleLayer(sampler2D tex, vec2 uv, int mode, bool second) {
    bool gradient = second || (pc.flags & F_GRADIENTS) != 0;
    if (!kGeneral || mode == 0) return gradient ? texture(tex, uv) : textureLod(tex, uv, gsLod());
    float lod = gradient ? textureQueryLod(tex, uv).y : gsLod();
    int last = (mode & 32) != 0 ? textureQueryLevels(tex) - 1 : 0;
    float l = clamp(lod, float(mode >> 6), float(last));
    bool linear = (mode & (l > 0.0 ? 8 : 4)) != 0;
    if ((mode & 16) == 0) return filteredLevel(tex, uv, int(floor(l + 0.5)), mode, second, linear);
    vec4 low = filteredLevel(tex, uv, int(l), mode, second, linear);
    if (fract(l) == 0.0) return low;
    return mix(low, filteredLevel(tex, uv, int(l) + 1, mode, second, linear), fract(l));
}

void main() {
    vec4 cf = floor((vFogNear.y > 0.0 ? vColorNear : vColor) * 255.0 + 0.5);
    vec4 c = cf;
    if ((pc.flags & F_TEXTURED) != 0) {
        vec2 uv = vSTQ.xy / vSTQ.z;
        if (kGeneral && pc.tfx == 8) {
            // Scene refraction. Clamp to this view's texel centres, including along a split-screen seam.
            vec2 pixel = gl_FragCoord.xy + uv * pc.region.zw;
            uv = clamp(pixel, pc.region.xy + 0.5, pc.region.xy + pc.region.zw - 0.5) / pc.texSize;
#ifdef FSW_MULTIVIEW
            uv.x += float(gl_ViewIndex) * 0.5;  // the eyes' copies lie side by side
#endif
        }
        if (kGeneral && (pc.flags & F_REGION_U) != 0) uv.x = wrapRegion(uv.x, pc.texSize.x, pc.region.x, pc.region.y, (pc.flags & F_REPEAT_U) != 0);
        if (kGeneral && (pc.flags & F_REGION_V) != 0) uv.y = wrapRegion(uv.y, pc.texSize.y, pc.region.z, pc.region.w, (pc.flags & F_REPEAT_V) != 0);
        vec4 sample0 = sampleLayer(uTex, uv, pc.sampling & 65535, false);
        vec4 ct = floor(sample0 * 255.0 + 0.5);
        bool tcc = (pc.flags & F_TCC) != 0;
        if (kGeneral && pc.tfx == 4) {         // Dome, SkyDomePSH 0x1063e450
            // The opaque dome marks sky pixels for BloomPasses. Xbox stores zero alpha.
            c = vec4(mix(ct.rgb, cf.rgb, cf.a / 255.0), 255.0);
        } else if (kGeneral && pc.tfx == 5) {  // Clouds, SkyFlatPSH 0x1063e8c8
            vec4 layer = sampleLayer(uSecond, vSecondUV, pc.sampling >> 16, true) * 255.0;
            c.rgb = mix(ct.rgb, layer.rgb, layer.a / 128.0);
            c.a = cf.a * (ct.a + layer.a) / 128.0;
        } else if (kGeneral && pc.tfx == 6) {  // RGB lightmap. The alpha block can contain animation keys.
            c.rgb = cf.rgb * ct.rgb * sampleLayer(uSecond, vSecondUV, pc.sampling >> 16, true).rgb / 64.0;
            c.a = tcc ? cf.a * ct.a / 128.0 : cf.a;
        } else if (kGeneral && pc.tfx == 7) {  // Env, PSH_T1_*_Env (FSW.dll): t0 x t1, the environment map
            vec4 e = sampleLayer(uSecond, vSecondUV, pc.sampling >> 16, true);
            c.rgb = ct.rgb * e.rgb;
            c.a = cf.a;
        } else if (pc.tfx == 0) {         // MODULATE
            c.rgb = floor(cf.rgb * ct.rgb / 128.0);
            c.a = tcc ? floor(cf.a * ct.a / 128.0) : cf.a;
        } else if (pc.tfx == 1 || pc.tfx == 8) {  // DECAL / refracted scene
            c.rgb = ct.rgb;
            c.a = tcc ? ct.a : cf.a;
        } else if (pc.tfx == 2) {  // HIGHLIGHT
            c.rgb = floor(cf.rgb * ct.rgb / 128.0) + cf.a;
            c.a = tcc ? ct.a + cf.a : cf.a;
        } else {                   // HIGHLIGHT2
            c.rgb = floor(cf.rgb * ct.rgb / 128.0) + cf.a;
            c.a = tcc ? ct.a : cf.a;
        }
        c = min(c, vec4(255.0));
    }
    if ((pc.flags & F_FOG) != 0) {
        float f = floor((vFogNear.y > 0.0 ? vFogNear.x : vFog) * 255.0 + 0.5);
        c.rgb = floor((f * c.rgb + (255.0 - f) * pc.fogcol.rgb) / 256.0);
    }
#ifdef FSW_MSAA
    // (gs_ms.frag: the pipelines drawn at more than one sample; every path sets the sample mask)
    gl_SampleMask[0] = -1;
    if (kTest && (pc.flags & F_COVERAGE) != 0) {
        // MSAA alpha to coverage (vk_gs: single-pass LESS / LEQUAL / GEQUAL / GREATER tests): `d` > 0 exactly where
        // the test passes on the integer alpha (+-0.5 at the reference), spread over the alpha's change across the
        // pixel. Where the alpha changes by at most 1 per pixel the samples are all or none: the plain test.
        float r = float(pc.aref);
        float d = pc.atst == 2 ? r - c.a - 0.5 : pc.atst == 3 ? r - c.a + 0.5 : pc.atst == 5 ? c.a - r + 0.5 : c.a - r - 0.5;
        float coverage = clamp(d / max(fwidth(c.a), 1.0) + 0.5, 0.0, 1.0);
        int samples = (pc.flags >> F_SAMPLES_SHIFT) & 15;
        int n = int(coverage * float(samples) + 0.5);
        if (n == 0) discard;
        gl_SampleMask[0] = (1 << n) - 1;
    } else
#endif
    if (kTest && (pc.flags & F_ATEST) != 0) {
        bool pass = alphaTest(c.a);
        if ((pc.flags & F_INVERT) != 0) pass = !pass;
        if (!pass) discard;
    }
    oColor = vec4(clamp(c.rgb, 0.0, 255.0) / 255.0,
                  !kCover ? min(c.a, 128.0) / 128.0 : c.a > 254.5 && pc.fogcol.w > 0.0 ? 1.0 : pc.fogcol.w);
    oAlpha = vec4(clamp(c.a, 0.0, 255.0) / 255.0);
}
