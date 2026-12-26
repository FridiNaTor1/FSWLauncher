#version 450
#ifdef FSW_MULTIVIEW
#extension GL_EXT_multiview : require
#endif
// What a headset's player holds in his hands (TextureCombine::Prop, prop.frag): the place of a mesh as mesh.vert's, and
// what the pixels need to light it, all in the thing's own space. Reads the mesh uniforms (render/mesh_uniforms.h) so:
//   ambient          the light from everywhere
//   dirColour[0]     the sun's, dirAxis' lane 0 the way to it
//   dirColour[1..3]  up to three lamps or flashes, as far as they reach here, and the ways to them
//   material         the dust's colour; how much of the thing there is to see (blended)
//   texMatrix2[0]    which way is up
// What bends (mode.z, 16: a glove) has one to three bones a vertex, and its own space is then the world.
// The vertex: uv.xy the picture, uv.zw and uvLightmap.x the tangent, uvLightmap.y the side of the third axis; its colour
// the paint, alpha how open the place is to the light. A picture beside the texture (uv.x from 3 on): a lens.
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;
layout(location = 2) in vec4 aUV;
layout(location = 3) in vec2 aMore;
layout(location = 4) in uint aFlags;     // bits 8..9 bone count
layout(location = 5) in uvec4 aBones;
layout(location = 6) in vec2 aWeights;  // third weight: 1 - x - y
layout(location = 7) in uvec4 aColour;

struct MeshUniforms {
    vec4 modelView[4];
    vec4 proj[4];
    vec4 frame;
    vec4 ambient;
    vec4 dirColour[4];
    vec4 pointColour[4];
    vec4 atten[3];
    vec4 dirAxis[3];
    vec4 pointAxis[3];
    vec4 material;
    vec4 texMatrix[3];
    vec4 texMatrix2[3];
    ivec4 mode;
    ivec4 lights;
};
layout(std430, set = 1, binding = 0) readonly buffer Uniforms { MeshUniforms u[]; };
layout(std430, set = 1, binding = 1) readonly buffer Bones { mat4 bones[]; };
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
    layout(offset = 96) vec4 eyeScale;
    vec4 eyeShift;
#endif
} pc;

layout(location = 0) out vec2 vUV;
layout(location = 1) out vec4 vPaint;
layout(location = 2) out vec3 vNormal;
layout(location = 3) out vec4 vTangent;
layout(location = 4) out vec3 vEye;
layout(location = 5) out vec3 vLamps;
layout(location = 6) flat out vec3 vAmbient;
layout(location = 7) flat out vec3 vSun;
layout(location = 8) flat out vec3 vToSun;
layout(location = 9) flat out vec3 vUp;
layout(location = 10) flat out vec4 vDust;
layout(location = 11) out float vFog;  // the share of the picture that the fog leaves

void main() {
    MeshUniforms m = u[pc.mesh + gl_InstanceIndex];
    vUV = aUV.xy;
    vPaint = vec4(aColour) / 255.0;
    vec3 at = aPos, normal = aNormal, tangent = vec3(aUV.zw, aMore.x);
    if ((m.mode.z & 16) != 0) {
        int count = int((aFlags >> 8) & 3u);
        vec3 weight = count < 2 ? vec3(1.0, 0.0, 0.0) : count < 3 ? vec3(aWeights.x, 1.0 - aWeights.x, 0.0)
                                                                 : vec3(aWeights, 1.0 - aWeights.x - aWeights.y);
        mat4 b = bones[m.mode.w + int(aBones.x)] * weight.x;
        if (count > 1) b += bones[m.mode.w + int(aBones.y)] * weight.y;
        if (count > 2) b += bones[m.mode.w + int(aBones.z)] * weight.z;
        at = b[3].xyz + mat3(b) * aPos;
        normal = normalize(mat3(b) * aNormal);
        tangent = mat3(b) * tangent;
        // the third axis' fourth number: how far the finger's inner side is shut from the light
        vPaint.a *= 1.0 - b[2].w * smoothstep(-0.6, 0.2, -aNormal.z);
    }
    vNormal = normal;
    vTangent = vec4(tangent, aMore.y);
    vec3 lamps = vec3(0.0);
    for (int i = 1; i < 4; ++i)
        lamps += m.dirColour[i].xyz * max(m.dirAxis[0][i] * normal.x + m.dirAxis[1][i] * normal.y + m.dirAxis[2][i] * normal.z, 0.0);
    vLamps = lamps;
    vAmbient = m.ambient.xyz;
    vSun = m.dirColour[0].xyz;
    vToSun = vec3(m.dirAxis[0].x, m.dirAxis[1].x, m.dirAxis[2].x);
    vUp = m.texMatrix2[0].xyz;
    vDust = m.material;

    vec3 v = m.modelView[3].xyz + m.modelView[0].xyz * at.x + m.modelView[1].xyz * at.y + m.modelView[2].xyz * at.z;
    // from here to the eye: in view space, then back along the thing's axes (they are of length 1)
    vec3 e = -v;
#ifdef FSW_MULTIVIEW
    if (gl_ViewIndex != 0) e.xy -= pc.eyeShift.zw;
#endif
    vEye = vec3(dot(e, m.modelView[0].xyz), dot(e, m.modelView[1].xyz), dot(e, m.modelView[2].xyz));

    vFog = clamp((v.z * m.frame.z + m.frame.w) / 255.0, 0.0, 1.0);
    vec4 clip = m.proj[3] + m.proj[0] * v.x + m.proj[1] * v.y + m.proj[2] * v.z;
    vec2 xy = clip.xy - m.frame.xy * clip.w;
    gl_Position = vec4(xy * pc.map.xy + pc.map.zw * clip.w, clip.z * (1.0 / 16777216.0), clip.w);
#ifdef FSW_MULTIVIEW
    if (gl_ViewIndex != 0)
        gl_Position.xy = gl_Position.xy * pc.eyeScale.xy + pc.eyeScale.zw * gl_Position.w + pc.eyeShift.xy;
#endif
}
