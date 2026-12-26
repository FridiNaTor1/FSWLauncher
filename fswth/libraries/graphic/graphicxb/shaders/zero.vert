#version 450
#extension GL_GOOGLE_include_directive : require
// The vertex programs of the Zero engine's materials. The original has one program for each combination of
// (how the vertex moves) x (what each output holds); here a pipeline names the combination by its constants.
#include "zero_modes.h"
#include "zero_blocks.glsl"

layout(constant_id = 0) const int kPosition = POSITION_OBJECT;
layout(constant_id = 1) const int kColour0 = COLOUR_PAINT_DIFFUSE;
layout(constant_id = 2) const int kColour1 = COLOUR_NONE;
layout(constant_id = 3) const int kSlot0 = SLOT_NONE;
layout(constant_id = 4) const int kSlot1 = SLOT_NONE;
layout(constant_id = 5) const int kSlot2 = SLOT_NONE;
layout(constant_id = 6) const int kSlot3 = SLOT_NONE;
layout(constant_id = 7) const int kLights = 0;

layout(set = 0, binding = 3, std140) uniform Objects {
    vec4 row[144];  // three rows for each object or bone
} objects;

layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inDiffuse;
layout(location = 3) in vec4 inLight;
layout(location = 4) in vec3 inTangent;
layout(location = 5) in vec3 inBinormal;
layout(location = 6) in vec3 inUv[6];  // the third number: voxels alone
layout(location = 12) in vec2 inWeight;
layout(location = 13) in uvec4 inBone;
layout(location = 0) out vec4 outColour0;
layout(location = 1) out vec4 outColour1;
layout(location = 2) out vec4 outSlot[4];
layout(location = 6) out float outDistance;
layout(location = 7) out vec3 outPlace;  // in the world, for PIXEL_LAMPS
invariant gl_Position;  // the passes draw the same triangles again with "equal"

struct Point {
    vec3 position, normal, tangent, binormal, toEye;
    vec4 wave;     // the four angles
    float height;  // over the water
};

vec3 Turn(vec4 r[3], vec3 v) { return vec3(dot(r[0].xyz, v), dot(r[1].xyz, v), dot(r[2].xyz, v)); }
vec3 ToTangent(Point p, vec3 v) { return kFlat != 0 ? v : vec3(dot(v, p.tangent), dot(v, p.binormal), dot(v, p.normal)); }

vec3 PointLights(Point p) {
    vec3 sum = vec3(0);
    for (int i = 0; i < (kLights & 7); ++i) {
        const PointLight light = lighting.light[(kLights & LIGHTS_FROM_TWO) != 0 ? min(i, 1) : i];
        const vec3 way = light.position.xyz - p.position;
        const float range = length(way);
        sum += max(0.0, dot(way / range, p.normal)) * max(0.0, 1.0 - range / light.position.w) * light.colour.rgb;
    }
    return sum;
}

vec2 Uv(int code) {
    const int set = code & 7, scroll = code >> 3;
    // The vectors first: from surface.uvScale[..][set & 3] the Adreno compiler reads something else (tools/check_shaders.py)
    const vec4 scale = surface.uvScale[set >> 2], offset = surface.uvOffset[set >> 2];
    vec2 uv = inUv[set].xy * scale[set & 3] + offset[set & 3];
    if (scroll > 0) uv += surface.scroll[scroll - 1].xy;
    return uv;
}

vec4 Slot(int slot, int mode, Point p, vec4 clip) {
    if (slot == kFlat - 1) return vec4(p.normal, 1);
    if (mode >= SLOT_UV) return vec4(Uv(mode - SLOT_UV) * (slot % 2 == 0
            ? surface.texel[slot / 2].xy : surface.texel[slot / 2].zw), 0, 1);
    if (mode == SLOT_VOXEL) {
        const vec3 uv = inUv[1], scroll = surface.custom[VOXEL_SCROLL + max(slot - 1, 0)].xyz;
        return vec4(slot == 1 ? uv.xy + scroll.xy : slot == 2 ? uv.zx + scroll.xy : scroll.xy - uv.yx, 0, 1);
    }
    if (mode >= SLOT_WATER) {
        const vec4 scroll = surface.custom[WATER_SCROLL];
        const vec4 screen = vec4(clip.xy * frame.screenTexture.xy + clip.w * frame.screenTexture.zw, 0, clip.w);
        switch (mode) {
        case SLOT_WATER: return vec4(Uv(0) + scroll.xy, 0, 1);
        case SLOT_WATER_SECOND: return vec4(Uv(3) * vec2(-1, 1) + scroll.zw * vec2(-1, 1), 0, 1);
        // the distortion is in texels of the mirror's picture, which has 256 x 256
        case SLOT_WATER_MIRROR: return screen + vec4(surface.custom[WATER_MISC].x / 256.0 * cos(p.wave.xy), 0, 0);
        case SLOT_WATER_BEHIND: return screen + vec4(surface.custom[WATER_REFRACT].zw * cos(p.wave.xy), 0, 0);
        }
        return vec4(0, p.height, 0, 1);
    }
    if (mode >= SLOT_GROUND) {
        const vec3 layer = surface.custom[SKY_FLAT_LAYER + mode - SLOT_GROUND].xyz;
        return vec4(p.position.xz * layer.z + layer.xy, 0, 1);
    }
    if (mode >= SLOT_RANGE_TANGENT) {
        const vec4 light = lighting.light[mode - SLOT_RANGE_TANGENT].position;
        return vec4(ToTangent(p, (light.xyz - p.position) / light.w) * 0.5 + 0.5, 1);
    }
    if (mode >= SLOT_RANGE) {
        const vec4 light = lighting.light[mode - SLOT_RANGE].position;
        return vec4((p.position - light.xyz) / light.w * 0.5 + 0.5, 1);
    }
    const vec3 sun = -frame.sunDirection.xyz;
    switch (mode) {
    case SLOT_NORMAL: return vec4(p.normal, 1);
    case SLOT_SUN: return vec4(sun, 1);
    case SLOT_SUN_TANGENT: return vec4(ToTangent(p, sun), 1);
    case SLOT_SUN2_TANGENT: return vec4(ToTangent(p, -lighting.sun2Direction.xyz), 1);
    case SLOT_HALF: return vec4(p.toEye + sun, 1);
    case SLOT_HALF_TANGENT: return vec4(ToTangent(p, p.toEye + sun), 1);
    case SLOT_EYE: return vec4(p.toEye, 1);
    case SLOT_HALF_TANGENT_FRONT: return vec4(dot(sun, p.normal) >= 0.0 ? ToTangent(p,
            normalize(p.toEye + sun)) : kFlat != 0 ? -p.normal : vec3(-1), 1);
    case SLOT_REFLECT: return vec4(normalize(2.0 * dot(p.toEye, p.normal) * p.normal - p.toEye) * 0.5 + 0.5, 1);
    case SLOT_LIGHT: return inLight;
    case SLOT_LIGHT_AMBIENT: return vec4(inLight.rgb + frame.ambient.rgb + PointLights(p), 1);
    case SLOT_POINT_LIGHTS: return vec4(PointLights(p), 1);
    case SLOT_SCREEN: return vec4(clip.xy * frame.screenTexture.xy + clip.w * frame.screenTexture.zw, 0, clip.w);
    case SLOT_SUNLIGHT: case SLOT_SUNLIGHT_AMBIENT: {
        const vec3 colour = lighting.sunColour.rgb;
        const float facing = surface.position.z * dot(normalize(p.normal), 2.0 * lighting.sunBump.xyz - 1.0);
        const vec4 light = facing * vec4(colour, max(dot(colour, surface.param[2].rgb), 0.001));  // (a side to look to without a sun, too)
        return mode == SLOT_SUNLIGHT ? light : light + vec4(frame.ambient.rgb, 0);
    }
    }
    return vec4(0, 0, 0, 1);
}

// The alpha of a palette mesh is not a colour: it names the object
vec4 Diffuse() { return kPosition == POSITION_PALETTE ? vec4(inDiffuse.rgb, 1) : inDiffuse; }

// The sunlight scattered into the way of 'distance' metres to the eye (Hoffman and Preetham). The original takes the
// three exponentials with an instruction that gives 2^floor(x), fract(x) and 2^x of one number; so does this.
vec3 Scatter(Point p, float distance) {
    const vec4 sun = surface.custom[SCATTER_SUN], phase = surface.custom[SCATTER_PHASE];
    const float c = -dot(p.toEye, frame.sunDirection.xyz);
    const vec3 power = surface.custom[SCATTER_SUM].xyz * -distance * 1.4426950;
    const vec3 left = vec3(exp2(floor(power.x)), fract(power.y), exp2(power.z));
    const float q = inversesqrt(abs(phase.z * c + phase.y));
    const vec3 both = surface.custom[SCATTER_RAYLEIGH_DASH].xyz * (1.0
            + c * c) + surface.custom[SCATTER_MIE_DASH].xyz * (q * q * q * phase.x);
    return both * (1.0 - left) * surface.custom[SCATTER_INVERSE_SUM].xyz * surface.custom[SCATTER_SCALE].y * sun.xyz * sun.w;
}

vec4 Colour(int mode, Point p, float distance) {
    const vec4 diffuse = Diffuse();
    const vec4 paint = surface.paint;
    const float facing = 0.5 - 0.5 * dot(frame.sunDirection.xyz, p.normal);
    switch (mode) {
    case COLOUR_PAINT_DIFFUSE: return paint * diffuse;
    case COLOUR_PAINT_RED: return paint * diffuse.xxxw;
    case COLOUR_PAINT: return paint;
    case COLOUR_PAINT_DIFFUSE_SOLID: return paint * vec4(diffuse.rgb, 1);
    case COLOUR_PAINT_GREEN_ALPHA: return paint * vec4(1, 1, 1, diffuse.y);
    case COLOUR_PAINT_ALPHA: return paint * vec4(1, 1, 1, diffuse.w);
    case COLOUR_DIFFUSE: return diffuse;
    case COLOUR_LIGHT: return inLight;
    case COLOUR_NORMAL: return vec4(p.normal * 0.5 + 0.5, 1);
    case COLOUR_RIM: {
        const float rim = 1.0 - dot(p.toEye, p.normal);
        return vec4(vec3(rim), rim * rim);
    }
    case COLOUR_WOUND: {
        const float a = diffuse.w;
        const bool wound = a >= surface.damage.w && a < surface.damage.z && a > surface.damage.y;
        return wound ? vec4(paint.rgb * diffuse.rgb, paint.a) : paint;
    }
    case COLOUR_BACK: return vec4(1);
    case COLOUR_LIGHT_FACING: return vec4(inLight.rgb, facing);
    case COLOUR_FACING: return vec4(0, 0, 0, facing);
    case COLOUR_EYE: return vec4(dot(p.toEye, p.normal));
    case COLOUR_SUN_TANGENT: return vec4(ToTangent(p, -frame.sunDirection.xyz) * 0.5 + 0.5, 1);
    case COLOUR_SUN2_TANGENT: return vec4(ToTangent(p, -lighting.sun2Direction.xyz) * 0.5 + 0.5, 1);
    case COLOUR_LIGHT_AMBIENT:
    case COLOUR_ALL_LIGHT: return inLight + frame.ambient;
    case COLOUR_HALF: return vec4(normalize(p.toEye - frame.sunDirection.xyz) * 0.5 + 0.5, diffuse.w);
    case COLOUR_TO_EYE: return vec4(p.toEye * 0.5 + 0.5, 1);
    case COLOUR_HEIGHT: return vec4(vec3(0), kPosition == POSITION_MIRROR_SKIN ? 1.0 : min(1.0,
            p.height / surface.damage.w));
    case COLOUR_SCATTER: return vec4(Scatter(p, distance), 1);
    case COLOUR_POINT_LIGHTS: return vec4(PointLights(p), 1);
    }
    return vec4(0);
}

void main() {
    Point p;
    vec4 clip;
    p.wave = vec4(0), p.height = 0.0;
    if (kPosition == POSITION_SCREEN) {
        // the depth is in the original's units: 24 bits
        clip = vec4(inPosition.xy * frame.pixel.xy + frame.pixel.zw, inPosition.z * (1.0 / 16777215.0), 1);
        p.position = inPosition, p.normal = p.tangent = p.binormal = p.toEye = vec3(0);
    } else {
        vec4 r[3];
        if (kPosition == POSITION_SKIN || kPosition == POSITION_MIRROR_SKIN) {
            const vec3 weight = vec3(inWeight, 1.0 - inWeight.x - inWeight.y);
            const uvec3 bone = 3u * inBone.xyz;
            for (uint i = 0; i < 3; ++i)
                r[i] = weight.x * objects.row[bone.x + i] + weight.y * objects.row[bone.y
                        + i] + weight.z * objects.row[bone.z + i];
        } else {
            const uint object = kPosition == POSITION_PALETTE ? 3u * uint(inDiffuse.w * 255.0 + 0.5) : 0u;
            for (uint i = 0; i < 3; ++i) r[i] = objects.row[object + i];
        }
        const vec4 local = vec4(inPosition * surface.position.x + surface.position.y, 1);
        p.position = vec3(dot(r[0], local), dot(r[1], local), dot(r[2], local));
        const vec4 d = surface.direction;
        p.normal = Turn(r, inNormal * d.x + d.y);
        p.tangent = Turn(r, inTangent * d.z + d.w), p.binormal = Turn(r, inBinormal * d.z + d.w);
        if (kPosition == POSITION_WATER || kPosition == POSITION_WATER_FLAT) {
            const float second = kPosition == POSITION_WATER ? p.position.z : p.position.y;
            const vec4 phase = surface.custom[WATER_FREQUENCY_S] * p.position.x
                    + surface.custom[WATER_FREQUENCY_T] * second +
                surface.custom[WATER_SPEED] * surface.custom[WATER_MISC].w;
            p.wave = (fract(phase) - 0.5) * surface.custom[WATER_MISC].z;
            p.position += p.normal * dot(sin(p.wave), surface.custom[WATER_HEIGHT]);
        }
        if (kPosition == POSITION_MIRROR || kPosition == POSITION_MIRROR_SKIN) {
            p.height = p.position.y - surface.damage.y;
            p.position.y = surface.damage.x * surface.damage.y - p.position.y;
        }
        p.toEye = normalize(frame.camera.xyz - p.position);
        const vec4 world = vec4(p.position, 1);
        clip = vec4(dot(frame.clipRow[0], world), dot(frame.clipRow[1], world), dot(frame.clipRow[2], world),
                dot(frame.clipRow[3], world));
    }
    gl_Position = clip;
    outColour0 = Colour(kColour0, p, clip.w);
    outColour1 = Colour(kColour1, p, clip.w);
    outSlot[0] = Slot(0, kSlot0, p, clip);
    outSlot[1] = Slot(1, kSlot1, p, clip);
    outSlot[2] = Slot(2, kSlot2, p, clip);
    outSlot[3] = Slot(3, kSlot3, p, clip);
    outDistance = clip.w;
    outPlace = p.position;
}
