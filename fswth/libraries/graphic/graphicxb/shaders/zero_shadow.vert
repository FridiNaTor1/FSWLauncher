#version 450
#extension GL_GOOGLE_include_directive : require
// The shadow volumes (VSH_S, VSH_Skin_S): what looks to the sun is moved along its light down to the ground.
#include "zero_modes.h"
#include "zero_blocks.glsl"

layout(constant_id = 0) const int kPosition = POSITION_OBJECT;

layout(set = 0, binding = 3, std140) uniform Objects {
    vec4 row[144];
} objects;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec4 inNormal;      // POSITION_SKIN: bytes, the bones of the third corner
layout(location = 4) in vec3 inPosition1;   // POSITION_SKIN: the other corners of the vertex' triangle
layout(location = 5) in vec3 inPosition2;
layout(location = 12) in vec4 inWeight01;
layout(location = 13) in uvec4 inBone0;
layout(location = 14) in vec4 inWeight2;
layout(location = 15) in uvec4 inBone1;

vec4 Local(vec3 p) { return vec4(p * surface.position.x + surface.position.y, 1); }

vec3 Skin(vec3 position, vec2 weights, uvec3 bones) {
    const vec4 local = Local(position);
    const vec3 weight = vec3(weights, 1.0 - weights.x - weights.y);
    vec3 p;
    for (uint i = 0; i < 3; ++i)
        p[i] = dot(local, weight.x * objects.row[3u * bones.x + i] + weight.y * objects.row[3u * bones.y + i] +
                              weight.z * objects.row[3u * bones.z + i]);
    return p;
}

void main() {
    vec3 p, normal;
    if (kPosition == POSITION_SKIN) {
        p = Skin(inPosition, inWeight01.xy, inBone0.xyz);
        const vec3 p1 = Skin(inPosition1, inWeight01.zw, inBone1.xyz);
        const vec3 p2 = Skin(inPosition2, inWeight2.xy, uvec3(inNormal.xyz * 255.0 + 0.5));
        normal = cross(p1 - p, p2 - p);
    } else {
        const vec4 local = Local(inPosition);
        const vec3 n = inNormal.xyz * surface.direction.x + surface.direction.y;
        for (uint i = 0; i < 3; ++i) p[i] = dot(objects.row[i], local), normal[i] = dot(objects.row[i].xyz, n);
    }
    const vec3 sun = frame.sunDirection.xyz;
    if (dot(sun, normal) < 0.0) p += (p.y - lighting.light[0].position.w) / -sun.y * sun;
    const vec4 world = vec4(p, 1);
    gl_Position = vec4(dot(frame.clipRow[0], world), dot(frame.clipRow[1], world), dot(frame.clipRow[2], world),
            dot(frame.clipRow[3], world));
}
