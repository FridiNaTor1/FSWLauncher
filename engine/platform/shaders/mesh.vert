#version 450
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#endif
// Mesh draws (render/display_list.h DrawKind::Mesh): the original's VU1 mesh programs as vertex shading. The math and
// its sources are documented in engine/scene/mesh_shading.h (whose ShadeVertex is the CPU reference of this shader).
// Outputs go to gs.frag exactly as 2D vertices do: colour bytes / 255 and fog / 255 interpolated linearly in screen
// space (noperspective), (U, V, 1) perspective-correct so that gs.frag's S / Q equals U and its Q is 1 / w.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aUV;        // first layer xy, second layer zw
layout(location = 3) in vec2 aUVLightmap;
layout(location = 4) in uint aFlags;     // 1 uniform colour; bits 8..9 bone count
layout(location = 5) in uvec4 aBones;
layout(location = 6) in vec2 aWeights;  // third weight: 1 - x - y
layout(location = 7) in uvec4 aColour;   // the vertex colour, 0..255

struct MeshUniforms {
    vec4 modelView[4];
    vec4 proj[4];
    vec4 frame;          // xy offset, z fog scale, w fog offset
    vec4 ambient;
    vec4 dirColour[4];
    vec4 pointColour[4];
    vec4 atten[3];
    vec4 dirAxis[3];
    vec4 pointAxis[3];
    vec4 material;
    vec4 texMatrix[3];
    vec4 texMatrix2[3];
    ivec4 mode;          // program, pass, flags, bone base
    ivec4 lights;        // directional on, point count
};
#ifdef FSW_ROWS
// Tile GPUs keep small uniform buffers in registers. A storage buffer is read from memory for every vertex, once when the
// triangles are sorted into tiles and again in the tiles. So a draw sees one object's row and bones.
layout(constant_id = 3) const int kBones = 1;  // 1: none
layout(std140, set = 1, binding = 2) uniform Uniforms { MeshUniforms u; };
layout(std140, set = 1, binding = 3) uniform Bones { mat4 bones[kBones]; };
#else
layout(std430, set = 1, binding = 0) readonly buffer Uniforms { MeshUniforms u[]; };
layout(std430, set = 1, binding = 1) readonly buffer Bones { mat4 bones[]; };
#endif

layout(push_constant) uniform PC {
    vec4 map;
    vec4 fogcol;
    vec4 region;
    vec4 lod;
    vec2 texSize;
    int flags;
    int tfx;
    int atst;
    int aref;
    int mesh;
#ifdef FSW_MULTIVIEW
    // Both eyes in one pass: the right one's picture from the left one's (vk_gs PushConstants, render/eye_step.h)
    layout(offset = 96) vec4 eyeScale;
    vec4 eyeShift;
#endif
} pc;

layout(location = 0) noperspective out vec4 vColor;
// the passes of a mesh draw the same triangles again with an equal-depth test: their positions must match exactly
invariant gl_Position;
#ifdef FSW_TILE
layout(location = 1) out vec2 vUV;  // (tile.frag)
#else
layout(location = 1) out vec3 vSTQ;
#endif
layout(location = 2) noperspective out float vFog;
// The same, perspective-correct, for a triangle with a corner behind the camera (vFogNear.y > 0 on it): its corners have no
// place on the screen to interpolate between, and the hardware's result runs away towards the camera.
layout(location = 4) out vec4 vColorNear;
layout(location = 5) out vec2 vFogNear;
#if !defined(FSW_TILE) || defined(FSW_LIGHTMAP)
layout(location = 3) out vec2 vSecondUV;
#endif
#ifdef FSW_LIGHTMAP
// The three passes of the lightmap program in one draw (render/lightmap_merge.h): vColor is the first two's colour, this
// the last one's
layout(location = 6) noperspective out vec4 vLight;
layout(location = 7) out vec4 vLightNear;
#endif

const int PROG_LIT = 0, PROG_DUAL = 1, PROG_LIGHTMAP = 2, PROG_SHADOW = 3;
const int F_UNLIT = 1, F_LIGHT_ONLY = 2, F_ADDITIVE = 4, F_FOG = 8, F_SKINNED = 16, F_ENV = 32;

// the low 8 bits of the truncated value
float byteOf(float v) { return float(int(v) & 255); }

float fastRsqrt(float x) {
    float guess = 1597463007.0 + float(floatBitsToInt(x)) * -0.5;
    float y = intBitsToFloat(int(guess));
    float xyyy = (y * y) * (y * x);
    return y * 1.5 - xyyy * 0.5;
}

vec3 directional4(MeshUniforms m, vec3 n, vec3 s) {
    for (int i = 0; i < 4; ++i) {
        float d = max(m.dirAxis[0][i] * n.x + m.dirAxis[1][i] * n.y + m.dirAxis[2][i] * n.z, 0.0);
        s += m.dirColour[i].xyz * d;
    }
    return s;
}

vec3 lightLit(MeshUniforms m, vec3 p, vec3 n) {
    int points = m.lights.y;
    vec3 lit = vec3(0.0);
    if (points > 0) {
        lit = directional4(m, n, vec3(0.0));
        int lanes = points == 1 ? 1 : 4;
        for (int j = 0; j < lanes; ++j) {
            vec3 d = vec3(m.pointAxis[0][j], m.pointAxis[1][j], m.pointAxis[2][j]) - p;
            float d2 = d.x * d.x + d.y * d.y + d.z * d.z;
            float rs = points == 1 ? 1.0 / sqrt(d2) : fastRsqrt(d2);
            float dist = d2 * rs;
            float ndl = max((d.x * n.x + d.y * n.y + d.z * n.z) * rs, 0.0);
            float att = max(m.atten[0][j] + m.atten[2][j] * d2 + m.atten[1][j] * dist, 1.0);
            lit += m.pointColour[j].xyz * (ndl / att);
        }
    } else if (m.lights.x != 0) {
        lit = directional4(m, n, vec3(0.0));
    }
    return min(lit + m.ambient.xyz, vec3(1.0));
}

float pointTerm(MeshUniforms m, int j, vec3 p, vec3 n) {
    vec3 l = vec3(m.pointAxis[0][j], m.pointAxis[1][j], m.pointAxis[2][j]) - p;
    float d2 = l.x * l.x + l.y * l.y + l.z * l.z;
    return max(l.x * n.x + l.y * n.y + l.z * n.z, 0.0) / max(m.atten[1][j] * d2, 1.0);
}

vec3 lightDual(MeshUniforms m, vec3 p, vec3 n) {
    int points = m.lights.y;
    vec3 a = m.ambient.xyz;
    float dl = max(m.dirAxis[0].x * n.x + m.dirAxis[1].x * n.y + m.dirAxis[2].x * n.z, 0.0);
    if (points == 1) return min(a + m.pointColour[0].xyz * pointTerm(m, 0, p, n) + m.dirColour[0].xyz * dl, vec3(1.0));
    if (points > 1) {
        vec3 s = a;
        for (int j = 0; j < 4; ++j) s += m.pointColour[j].xyz * pointTerm(m, j, p, n);
        return min(s + m.dirColour[0].xyz * dl, vec3(1.0));
    }
    if (m.lights.x != 0) return min(directional4(m, n, a), vec3(1.0));
    return a;
}

vec3 lightLightmap(MeshUniforms m, vec3 p, vec3 n) {
    int points = m.lights.y;
    vec3 a = m.ambient.xyz;
    if (points == 1) return min(a + m.pointColour[0].xyz * pointTerm(m, 0, p, n), vec3(1.0));
    if (points > 1) {
        vec3 s = vec3(0.0);
        for (int j = 0; j < 4; ++j) s += m.pointColour[j].xyz * pointTerm(m, j, p, n);
        return min(s + a, vec3(1.0));
    }
    return a;
}

void main() {
    // Each object of a draw has a row of its own (vk_gs: the draw's first instance)
#ifdef FSW_ROWS
    MeshUniforms m = u;
    const bool skinned = kBones > 1;
    const int palette = 0;
#else
    MeshUniforms m = u[pc.mesh + gl_InstanceIndex];
    bool skinned = (m.mode.z & F_SKINNED) != 0;
    int palette = m.mode.w;
#endif
#ifdef FSW_LIGHTMAP
    const int program = PROG_LIGHTMAP, pass = 0;
    int fl = m.mode.z;
#else
    int program = m.mode.x, pass = m.mode.y, fl = m.mode.z;
#endif
    bool unlit = (fl & F_UNLIT) != 0, lightOnly = (fl & F_LIGHT_ONLY) != 0, additive = (fl & F_ADDITIVE) != 0;
    vec3 p = aPos, n = aNormal;
    if (skinned) {
        // one to three bone matrices (row vectors: p * M), then the skinning output's normal precision
        int count = int((aFlags >> 8) & 3u);
        vec3 sp[3], sn[3];
        for (int i = 0; i < count; ++i) {
            mat4 b = bones[palette + int(aBones[i])];
            sp[i] = b[3].xyz + b[0].xyz * aPos.x + b[1].xyz * aPos.y + b[2].xyz * aPos.z;
            sn[i] = b[0].xyz * aNormal.x + b[1].xyz * aNormal.y + b[2].xyz * aNormal.z;
        }
        vec3 rn;
        if (count == 1) {
            p = sp[0], rn = sn[0];
        } else if (count == 2) {
            p = sp[1] + (sp[0] - sp[1]) * aWeights.x;
            rn = sn[1] + (sn[0] - sn[1]) * aWeights.x;
        } else {
            const float w2 = 1.0 - aWeights.x - aWeights.y;
            p = (sp[0] * aWeights.x + sp[1] * aWeights.y) + sp[2] * w2;
            rn = (sn[0] * aWeights.x + sn[1] * aWeights.y) + sn[2] * w2;
        }
        float len2 = rn.x * rn.x;
        len2 = len2 + rn.y * rn.y;
        len2 = len2 + rn.z * rn.z;
        float q = len2 > 0.0 ? 120.0 / sqrt(len2) : 3.402823e38;
        ivec3 c = (ivec3(rn * q + 120.0) >> 3) & 31;
        n = vec3(c << 3) * 0.00806452 - 1.0;
    }
    vec4 vc = vec4(aColour);
    vec4 mat = m.material;
    vec4 rgba;
    if (program == PROG_SHADOW) {
        // vu1shadowvolume 0x0dc0: L = rows 41..43 x, the dot by MULAx / MADDAy / MADDz, the move when its sign flag
        // stays clear (the vertex is drawn into the stencil count only)
        vec3 L = vec3(m.dirAxis[0][0], m.dirAxis[1][0], m.dirAxis[2][0]);
        float d = L.x * n.x;
        d = d + L.y * n.y;
        d = d + L.z * n.z;
        if (floatBitsToInt(d) >= 0) p = p + L * -m.material.x;
        rgba = vec4(0.0);
    } else if (program == PROG_LIT) {
        vec3 l = unlit ? vec3(1.0) : lightLit(m, p, n);
        vec4 c;
        if (unlit) c = lightOnly ? vec4(255.0, 255.0, 255.0, 128.0) : vc;
        else if (lightOnly) c = vec4(255.0 * l, 128.0);
        else if (additive) {
            if ((aFlags & 1u) != 0u) c = vec4(min(vc.xyz + l * 128.0, vec3(128.0)), min(vc.w, 128.0));
            else c = vec4(min(vc.xyz + l * 255.0, vec3(128.0)), min(vc.w + 128.0, 128.0));
        } else c = vec4(vc.xyz * l, vc.w);
        rgba = c * mat;
    } else if (program == PROG_DUAL) {
        vec4 c;
        bool clampIt = true;
        if (unlit) {
            c = lightOnly ? vec4(128.0) : vc;
            clampIt = false;
        } else {
            vec3 l = lightDual(m, p, n);
            if (lightOnly) {
                c = vec4(128.0 * l, 128.0);
                clampIt = false;
            } else if (additive) c = vec4(vc.xyz + l * 128.0, vc.w);
            else c = vec4(vc.xyz * l, vc.w);
        }
        rgba = c * mat;
        if (clampIt && pass == 0) rgba = min(rgba, vec4(255.0));
    } else {
        if (pass == 2) rgba = min(vec4(vc.xyz * lightLightmap(m, p, n), vc.w), vec4(255.0));
        else rgba = vc * mat;
    }
#ifdef FSW_LIGHTMAP
    vec4 last = min(vec4(vc.xyz * lightLightmap(m, p, n), vc.w), vec4(255.0));
    vLight = vec4(byteOf(last.x), byteOf(last.y), byteOf(last.z), byteOf(last.w)) / 255.0;
    vLightNear = vLight;
#endif
    // the PC build's environment layer (render/mesh_uniforms.h kMeshEnv): the term is t0 x t1, no vertex colour
#ifdef FSW_TILE
    const bool env = false;  // (gs.frag draws it)
#else
    bool env = (fl & F_ENV) != 0 && pass == 1;
#endif
    if (env) rgba = vec4(128.0);
    vColor = vec4(byteOf(rgba.x), byteOf(rgba.y), byteOf(rgba.z), byteOf(rgba.w)) / 255.0;

    vec3 v = m.modelView[3].xyz + m.modelView[0].xyz * p.x + m.modelView[1].xyz * p.y + m.modelView[2].xyz * p.z;
    vec4 clip = m.proj[3] + m.proj[0] * v.x + m.proj[1] * v.y + m.proj[2] * v.z;

    vec2 uv;
    if (env) uv = m.texMatrix[2].xy + m.texMatrix[0].xy * aUV.x + m.texMatrix[1].xy * aUV.y;
    else if (program == PROG_LIT) uv = aUV.xy;
    else if (program == PROG_DUAL && pass == 1)
        uv = m.texMatrix2[2].xy + m.texMatrix2[0].xy * aUV.z + m.texMatrix2[1].xy * aUV.w;
    else if (program == PROG_LIGHTMAP && pass == 1) uv = aUVLightmap;
    else uv = m.texMatrix[2].xy + m.texMatrix[0].xy * aUV.x + m.texMatrix[1].xy * aUV.y;
#ifdef FSW_LIGHTMAP
    vSecondUV = aUVLightmap;
#endif
#ifndef FSW_TILE
    vSecondUV = program == PROG_LIGHTMAP ? aUVLightmap :
        m.texMatrix2[2].xy + m.texMatrix2[0].xy * aUV.z + m.texMatrix2[1].xy * aUV.w;
    if (env) {
        // VSH_T1_TL_Env / VL_Env (FSW.dll): the world normal, the unit vector to the camera, R = 2 n (n . e) - e,
        // normalised, oT1.xy = R.xy x c31.w + c31.w (c31 = (0, 0, 0, 0.5)); here in view space, then to world space
        vec3 nv = normalize(m.modelView[0].xyz * n.x + m.modelView[1].xyz * n.y + m.modelView[2].xyz * n.z);
        vec3 e = normalize(-v);
#ifdef FSW_MULTIVIEW
        if (gl_ViewIndex != 0) e = normalize(-vec3(v.xy + pc.eyeShift.zw, v.z));
#endif
        vec3 r = nv * (2.0 * dot(nv, e)) - e;
        vec3 w = normalize(vec3(dot(r, m.texMatrix2[0].xyz), dot(r, m.texMatrix2[1].xyz), dot(r, m.texMatrix2[2].xyz)));
        vSecondUV = w.xy * 0.5 + 0.5;
    }
    vSTQ = vec3(uv, 1.0);
#else
    vUV = uv;
#endif

    float f = 0.0;
    if ((fl & F_FOG) != 0) f = floor(clamp(v.z * m.frame.z + m.frame.w, 0.0, 255.0));
    vFog = f / 255.0;
    vColorNear = vColor;
    vFogNear = vec2(vFog, clip.w > 0.0 ? 0.0 : 1.0);

    // frame pixels (the 2048-centred offset removed) times w, then the frame -> output mapping as gs.vert
    vec2 xy = clip.xy - m.frame.xy * clip.w;
    gl_Position = vec4(xy * pc.map.xy + pc.map.zw * clip.w, clip.z * (1.0 / 16777216.0), clip.w);
#ifdef FSW_MULTIVIEW
    if (gl_ViewIndex != 0)
        gl_Position.xy = gl_Position.xy * pc.eyeScale.xy + pc.eyeScale.zw * gl_Position.w + pc.eyeShift.xy;
#endif
}
