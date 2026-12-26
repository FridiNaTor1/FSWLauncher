#version 450
#extension GL_GOOGLE_include_directive : require
// The pixel programs of the Zero engine's materials. What the original looks up in helper textures (a cube that
// normalises, a volume with the way to a point light and its fall-off) is computed here. Every step keeps the range
// the original's registers have, 0..1 or -1..1: sums are cut off where they are cut off there.
#include "zero_modes.h"
#include "zero_blocks.glsl"

layout(constant_id = 2) const int kColour1 = COLOUR_NONE;  // as in zero.vert
layout(constant_id = 3) const int kSlot0 = SLOT_NONE;
layout(constant_id = 4) const int kSlot1 = SLOT_NONE;
layout(constant_id = 5) const int kSlot2 = SLOT_NONE;
layout(constant_id = 6) const int kSlot3 = SLOT_NONE;
layout(constant_id = 8) const int kPixel = PIXEL_TEXTURE;
layout(constant_id = 9) const int kWith = 0;
// 1 greater, 2 greater or equal, 3 less, 4 equal, 5 not equal, 6 less or equal,
layout(constant_id = 10) const int kAlphaTest = 0;
                                                       // + 8 where texture 0 has no alpha, + 16: the alpha is for the
                                                       // test alone, 0 is written

layout(constant_id = 12) const int kNoFog = 0;  // all of it lies before the fog

layout(push_constant) uniform Push { float alphaReference; } push;

layout(set = 1, binding = 0) uniform sampler2D texture0;
layout(set = 1, binding = 1) uniform sampler2D texture1;
layout(set = 1, binding = 2) uniform sampler2D texture2;
layout(set = 1, binding = 3) uniform sampler2D texture3;
layout(set = 1, binding = 4) uniform samplerCube surroundings;

// With anti-aliasing what tests its alpha or reads what the passes before it left on the screen runs for each sample
// (vk_gpu.cpp): edges in the texture get as smooth as the others, and a sample gets its own light, not the pixel's mean.
#ifdef SAMPLES
layout(constant_id = 31) const int kScreenStage = -1;  // the stage whose texture is the copy of the screen
layout(set = 2, binding = 0) uniform sampler2DMS screenSamples;
#define IN sample in
#else
#define IN in
#endif
layout(location = 0) IN vec4 inColour0;
layout(location = 1) IN vec4 inColour1;
layout(location = 2) IN vec4 inSlot[4];
layout(location = 6) IN float inDistance;
layout(location = 7) IN vec3 inPlace;
layout(location = 0) out vec4 outColour;

const int kKind = kWith >> WITH_POWER_SHIFT;

bool With(int bit) { return (kWith & bit) != 0; }
float Sat(float v) { return clamp(v, 0.0, 1.0); }
vec3 Sat(vec3 v) { return clamp(v, 0.0, 1.0); }
vec4 Sat(vec4 v) { return clamp(v, 0.0, 1.0); }
float Range(float v) { return clamp(v, -1.0, 1.0); }
vec3 Range(vec3 v) { return clamp(v, -1.0, 1.0); }
vec3 Unpack(vec3 v) { return 2.0 * max(v, 0.0) - 1.0; }
float Dot(vec3 a, vec3 b) { return Range(dot(a, b)); }
float Towards(vec3 a, vec3 b) { return Sat(dot(a, b)); }

int Mode(int stage) { return stage == 0 ? kSlot0 : stage == 1 ? kSlot1 : stage == 2 ? kSlot2 : kSlot3; }
bool IsDirection(int stage) { return Mode(stage) >= SLOT_NORMAL && Mode(stage) <= SLOT_HALF_TANGENT_FRONT; }
bool IsColour(int stage) { return Mode(stage) >= SLOT_LIGHT && Mode(stage) <= SLOT_POINT_LIGHTS; }
bool IsOnScreen(int stage) { return Mode(stage) == SLOT_SCREEN || Mode(stage) == SLOT_WATER_MIRROR
    || Mode(stage) == SLOT_WATER_BEHIND; }
vec2 Place(int stage) { return IsOnScreen(stage) ? inSlot[stage].xy / inSlot[stage].w : inSlot[stage].xy; }

// What a stage gives: a texture, or a colour the vertex program made.
vec4 Stage(int stage) {
    if (IsColour(stage)) return Sat(inSlot[stage]);
    if (stage == kFlat - 1) return vec4(0.5 + 0.5 * surface.position.z * normalize(inSlot[stage].xyz), surface.position.w);
#ifdef SAMPLES
    if (stage == kScreenStage && (Mode(stage) == SLOT_SCREEN || kPixel == PIXEL_FOG_QUAD))
        return texelFetch(screenSamples, ivec2(gl_FragCoord.xy), gl_SampleID);
#endif
    const vec2 uv = Place(stage);
    switch (stage) {
    case 0: return texture(texture0, uv);
    case 1: return texture(texture1, uv);
    case 2: return texture(texture2, uv);
    }
    return texture(texture3, uv);
}
// A direction: interpolated, or from a normal map.
vec3 Direction(int stage) { return IsDirection(stage) ? normalize(inSlot[stage].xyz) : Unpack(Stage(stage).rgb); }
// A direction in a vertex colour: one step towards the length 1, as the original has it.
vec3 Direction(vec3 colour) {
    const vec3 v = Unpack(colour);
    return Range(v + (colour - 0.5) * (1.0 - Sat(dot(v, v))));
}

float FogFactor() {
    if (kNoFog != 0) return 1.0;
    const float d = abs(inDistance);
    switch (int(frame.fogRange.w)) {
    case 1: return Sat(exp(-d * frame.fogRange.z));
    case 2: return Sat(exp(-d * d * frame.fogRange.z * frame.fogRange.z));
    case 3: return Sat((frame.fogRange.y - d) / (frame.fogRange.y - frame.fogRange.x));
    }
    return 1.0;
}
vec3 Fog(vec3 colour) { return mix(frame.fogColour.rgb, Sat(colour), FogFactor()); }

// Behind a lit normal map lies the light of the whole scene (lightmap, baked, first pass) with its shadows: the darker
// of the two is right.
vec3 Darker(vec3 lit, vec3 scene) {
    const vec3 weight = surface.param[2].rgb;
    return Dot(Sat(lit), weight) >= Dot(Sat(scene), weight) ? Sat(scene) : Sat(lit);
}

vec4 Ambient(vec4 v0, vec4 v1) {
    const vec3 ambient = frame.ambient.rgb, sun = lighting.sunColour.rgb;
    const float base = With(WITH_BASE) ? Stage(0).a : surface.param[1].a;
    if (With(WITH_SUN) || With(WITH_SUN2)) {
        const vec3 normal = Direction(With(WITH_BUMP) || With(WITH_BASE) ? 1 : 0);
        const float s = Towards(normal, With(WITH_BUMP) ? Direction(2) : Unpack(lighting.sunBump.rgb));
        if (With(WITH_SUN)) return vec4(s * sun + ambient, With(WITH_BASE) ? base : 0.0);
        const float s2 = Towards(normal, With(WITH_BUMP) ? Direction(3) : Unpack(surface.param[1].rgb));
        return vec4(Sat(s * sun + s2 * surface.param[0].rgb) + ambient, With(WITH_BASE) ? base : s2);
    }
    const vec3 more = With(WITH_LIGHTMAP) ? Sat(v1.rgb) : vec3(0);
    if (!With(WITH_BUMP)) return vec4((With(WITH_LIGHTMAP) ? Sat(Stage(2).rgb + more) : Sat(v0.rgb)) + ambient, base);
    const vec3 scene = Stage(2).rgb;
    const vec3 lit = Towards(Direction(1), Direction(3)) * sun;
    return vec4((v1.a >= 0.5 ? Darker(lit, scene) : scene) + more + ambient, base);
}

vec4 Texture(vec4 v0, vec4 v1) {
    vec4 c = v0;
    if (kSlot0 != SLOT_NONE) {
        const vec4 t0 = Stage(0), t1 = kSlot1 != SLOT_NONE ? Stage(1) : vec4(1);
        if (With(WITH_BLEND)) {
            const float front = Sat(dot(Direction(3), Direction(v1.rgb)));
            const vec4 paint = With(WITH_SECOND) ? Stage(2) * v0 : vec4(1);
            const vec3 near = With(WITH_SECOND) ? t0.rgb * paint.rgb : t0.rgb * v0.rgb;
            c.rgb = mix(t1.rgb * paint.rgb, near, front);
        } else {
            c = t0 * v0;
            if (With(WITH_SECOND)) c *= t1;
        }
    }
    return With(WITH_DISTANCE) ? vec4(c.rgb, FogFactor()) : vec4(With(WITH_CLEAR) ? Sat(c.rgb) : Fog(c.rgb), c.a);
}

vec4 Lit(vec4 v0, vec4 v1) {
    const vec4 t0 = Stage(0);
    const vec3 ambient = frame.ambient.rgb, sun = lighting.sunColour.rgb;
    const bool second = With(WITH_SECOND), blend = With(WITH_BLEND);
    const int next = second || blend ? 2 : 1;
    vec3 base = t0.rgb * v0.rgb;
    float alpha = t0.a * v0.a;
    if (second) {
        const vec4 t1 = Stage(1);
        base *= t1.rgb;
        if (!With(WITH_SCREEN)) alpha *= t1.a;
    }
    vec3 light;
    if (With(WITH_BUMP)) {
        const vec3 normal = Direction(next == 2 ? 2 : 1);
        vec3 lit = second ? Towards(normal, Direction(v1.rgb)) * sun
                          : Towards(normal, Direction(3)) * sun + Towards(normal,
                                  Direction(v1.rgb)) * surface.param[0].rgb;
        if (!second) lit = Sat(lit) + ambient;
        light = Darker(lit, Stage(second ? 3 : 2).rgb);
        return vec4(Fog(Sat(2.0 * light) * base), alpha);
    }
    if (With(WITH_SUN)) {
        // With two textures and no point light the original takes the second texture for the normal.
        const int stage = second && !With(WITH_POINT) ? 1 : next;
        light = Sat(Towards(Direction(stage), Unpack(lighting.sunBump.rgb)) * sun + ambient);
    } else {
        light = Stage(next).rgb;
        if (With(WITH_LIGHTMAP)) light = Sat(light + ambient);
    }
    const vec3 point = With(WITH_POINT) && Mode(next + 1) != SLOT_NONE ? Stage(next + 1).rgb : vec3(0);
    vec3 c;
    if (blend) {
        c = Sat(2.0 * t0.rgb * (light + point));
        const vec4 t1 = Stage(1);
        if (With(WITH_SCREEN)) c = mix(Sat(2.0 * t1.rgb * (light + point)), c, v1.a), alpha = t0.a;
        else alpha = mix(t1.a, t0.a, v1.a) * v0.a;  // the original blends the colours too and then does not use them
        c *= v0.rgb;
    } else {
        c = With(WITH_BRIGHT) ? Sat(2.0 * light) * base : Sat(2.0 * base * (light + point));
    }
    return vec4(Fog(c), With(WITH_ALPHA) ? alpha : v0.a);
}

vec4 Reflective(vec4 v0, vec4 v1) {
    const vec4 t0 = Stage(0);
    vec3 around = Stage(1).rgb * t0.rgb, light;
    float facing;
    if (With(WITH_GLOSS)) around *= t0.a;
    if (With(WITH_SUN)) {
        const vec3 normal = Direction(2);
        light = Towards(normal, Unpack(lighting.sunBump.rgb)) * lighting.sunColour.rgb;
        facing = Dot(normal, Direction(3));
    } else {
        light = Stage(2).rgb;
        facing = Dot(Direction(v1.rgb), Direction(3));
    }
    light = Sat(light + frame.ambient.rgb);
    if (!With(WITH_GLOSS) && (With(WITH_SUN) || With(WITH_ALPHA))) facing = Sat(facing);
    facing = Sat(facing + v0.r);
    return vec4(Fog(Sat(2.0 * light * t0.rgb) + (1.0 - facing) * around), With(WITH_ALPHA) ? t0.a : 0.0);
}

vec4 Specular(vec4 v0) {
    const float d = Dot(Direction(1), Direction(2)), front = Sat(d);
    const vec4 t0 = With(WITH_MAP) || With(WITH_GLOSS) ? Stage(0) : vec4(1);
    // the exponent 1, 2 or, as a steep line, 16; without the sun the material may have a little shine too
    const float power = kKind == 2 ? Sat(4.0 * (front - surface.param[2].a))
            : kKind == 1 ? front * front * front * front : front * front;
    const bool shines = d + surface.param[1].b >= 0.5;
    float shine = Sat(shines ? power : -(kKind == 1 ? front * front : d) * surface.param[1].a);
    float glow = shine * shine;
    if (kKind > 0) glow *= glow;
    const bool sunlit = With(WITH_SUN), map = With(WITH_MAP), gloss = With(WITH_GLOSS);
    if (kKind == 2 && !(sunlit && ((!map && !gloss) || (map && gloss)))) glow *= glow;
    shine = Sat(shine + surface.param[2].b);
    if (kKind == 2 && sunlit && !map && !gloss) shine = glow = Sat(glow + surface.param[2].b);
    vec3 light = sunlit ? lighting.sunColour.rgb : Sat(Stage(3).rgb + surface.param[3].rgb);
    vec3 base = t0.rgb;
    if (!map || sunlit) light *= Sat(v0.rgb);
    else base *= Sat(v0.rgb);
    vec3 c = shine * light * (With(WITH_BRIGHT) ? 1.0 : 2.0);
    if (map) c = Sat(c) * base;
    if (gloss) c = Sat(c) * t0.a, glow = Sat((sunlit && map && kKind == 2 ? t0.a : 1.0) * (map && kKind == 2
            && With(WITH_BAKED) ? 1.0 : 2.0) * glow * t0.a);
    else if (map && sunlit && kKind == 2) glow *= lighting.sunColour.a;
    return vec4(c, glow);
}

vec4 Skin(vec4 v0, vec4 v1) {
    const vec4 t0 = Stage(0);
    const vec3 sun = lighting.sunColour.rgb;
    const float d = Towards(Direction(1), Direction(2));
    const float rim = Sat(v0.a) * (IsDirection(1) || kKind == 0 ? 1.0 : Stage(1).a);
    float s = d;
    if (kKind == 2) s = d * d;
    if (kKind == 0 || kKind == 3) s = Sat(4.0 * (d - surface.param[2].a)), s *= s;
    const vec3 shine = Sat(2.0 * s * sun) * t0.a, edge = rim * t0.rgb;
    return kKind == 0 ? vec4(shine + edge, 1) : vec4((shine + edge) * lighting.sunColour.a, v1.a);
}

vec4 Points(vec4 v0) {
    const int count = kKind + 1, first = count == 4 ? 0 : 1;
    const vec3 normal = count == 4 ? Direction(v0.rgb) : Direction(0);
    vec3 sum = vec3(0);
    for (int i = 0; i < count; ++i) {
        const vec3 way = inSlot[first + i].xyz * 2.0 - 1.0;
        const float range = length(way);
        const float s = Towards(normal, (With(WITH_BUMP) ? way : -way) / max(range, 1e-6));
        sum += s * Sat(1.0 - range) * lighting.light[i].colour.rgb;
    }
    return vec4(sum, 0);
}

// With as many of the lights as the program has places for
vec4 SkyDome(vec4 v0, vec4 v1) {
    const vec4 t0 = Stage(0);
    vec4 c = vec4(With(WITH_GLOW) ? vec3(0) : t0.rgb * (1.0 - v0.a) + v0.rgb * v0.a + v1.rgb, t0.a);
    for (int i = 0; i < 3 && Mode(1 + i) != SLOT_NONE; ++i) {
        const vec4 light = lighting.light[i].colour;
        const float strength = Sat(1.0 - length(inSlot[1 + i].xyz * 2.0 - 1.0));
        c += vec4(light.rgb * strength, light.a * min(1.0, 16.0 * strength));
    }
    return c;
}

// How bright a light is, and which light that was: what is more than the ambient light has the colour of `own`, the light
// baked into the decal itself, and in the dark that of the sun.
const vec3 kBright = vec3(0.3, 0.59, 0.11);
vec3 FromBrightness(float b, vec3 own) {
    const vec3 ambient = frame.ambient.rgb, more = own + 0.02 * lighting.sunColour.rgb + 0.002;
    const float a = dot(ambient, kBright);
    return b <= a ? ambient * (b / a) : Sat(ambient + more * ((b - a) / dot(more, kBright)));
}
float left = 0.0;  // the alpha of a wall in one pass

// The passes of a lit thing in one: the light the first of them writes, the lamps', the texture in it and the fog. Cut
// off where they cut it off by writing it to the screen. Slot 0 and 1 have the base textures, 2 the light map, 3 the
// normal (or its map) or the point lights; colour 1 has the baked light or, in the sun's, the point lights.
vec4 Whole(vec4 v0, vec4 v1) {
    const vec4 t0 = Stage(0);
    vec3 base = t0.rgb * v0.rgb;
    if (With(WITH_SECOND)) base *= Stage(1).rgb;
    if (With(WITH_ALPHA)) {
        // A decal takes the light of what it lies on. The passes leave that in the picture until all of bucket 0 gets its
        // textures; what is lit at once (alpha 0 here) is finished by then, and the decal takes it as it is. Where there
        // is nothing yet (alpha 1) stands the colour of the fog.
        const vec4 wall = texelFetch(texture3, ivec2(gl_FragCoord.xy), 0);
        const vec3 own = With(WITH_LIGHTMAP) ? Stage(2).rgb : With(WITH_BAKED) ? v1.rgb : vec3(0);
        const vec3 behind = wall.a == 1.0 ? frame.fogColour.rgb : wall.a > 0.0 ? FromBrightness(wall.a, own) : wall.rgb;
        left = wall.a > 0.0 ? wall.a : t0.a * v0.a >= 0.04 ? clamp(dot(wall.rgb, kBright), 1.0 / 255.0, 254.0 / 255.0) : 0.0;
        return vec4(Fog(2.0 * base * (With(WITH_POINT) ? behind + Stage(3).rgb : behind)), t0.a * v0.a);
    }
    const vec3 towards = Unpack(lighting.sunBump.rgb), sun = lighting.sunColour.rgb;
    vec3 light = vec3(0);
    if (kSlot3 == SLOT_SUNLIGHT || kSlot3 == SLOT_SUNLIGHT_AMBIENT) {
        // What the sun gives comes from the corners. Without a light map the ambient light has joined both lights there
        const vec3 weight = surface.param[2].rgb;
        const vec4 sunny = inSlot[3];
        if (With(WITH_SUN)) {
            light = max(sunny.rgb - frame.ambient.rgb, 0.0);
        } else {
            const vec3 baked = kColour1 == COLOUR_ALL_LIGHT ? inColour1.rgb : v1.rgb;
            light = With(WITH_LIGHTMAP) ? Stage(2).rgb : baked;
            const float much = dot(light, weight) - (With(WITH_LIGHTMAP) ? 0.0 : dot(frame.ambient.rgb, weight));
            if (sunny.a >= 0.0 && much > sunny.a) light = sunny.rgb;
            if (With(WITH_LIGHTMAP) && kColour1 != COLOUR_NONE) light += baked;
            if (!With(WITH_LIGHTMAP) || kColour1 != COLOUR_NONE) light -= frame.ambient.rgb;
        }
    } else if (!With(WITH_SHADE)) {
        if (With(WITH_SUN)) {
            light = Towards(Direction(3), towards) * sun;
        } else {
            light = With(WITH_LIGHTMAP) ? Stage(2).rgb : v1.rgb;
            if (With(WITH_BUMP) && v1.a >= 0.5) light = Darker(Towards(Direction(3), towards) * sun, light);
            if (With(WITH_LIGHTMAP)) light += v1.rgb;
        }
    }
    light = Sat(light + frame.ambient.rgb);
    if (kPixel == PIXEL_LAMPS) {
        const vec3 normal = Direction(3);
        vec3 sum = vec3(0);
        for (int i = 0; i <= kKind; ++i) {
            const vec3 way = (lighting.light[i].position.xyz - inPlace) / lighting.light[i].position.w;
            const float range = length(way);
            sum += Towards(normal, way / max(range, 1e-6)) * Sat(1.0 - range) * lighting.light[i].colour.rgb;
        }
        light = Sat(light + Sat(sum));
    }
    if (With(WITH_POINT)) {
        light += kSlot3 == SLOT_POINT_LIGHTS ? Stage(3).rgb : v1.rgb;
    }
    if (With(WITH_BRIGHTNESS)) left = clamp(dot(Sat(light), kBright), 1.0 / 255.0, 254.0 / 255.0);
    if (With(WITH_NOTHING)) return vec4(0);
    return vec4(Fog(2.0 * base * light), t0.a);
}

vec4 SkyFlat() {
    const vec4 t0 = Stage(0), t1 = Stage(1), fade = surface.custom[SKY_FLAT_FADE];
    return vec4(mix(t0.rgb, t1.rgb, t1.a), Sat(t0.a + t1.a) * (1.0 - Sat(inDistance * fade.x + fade.y)));
}

// Two moving normal maps; the mirror's picture, more of the water's own colour the steeper the eye looks at it, the
// shine of the sun where the mirror has nothing bright of its own (its alpha).
vec4 Water(vec4 v0, vec4 v1) {
    const vec4 shine = surface.param[1], steep = surface.param[2], flat_ = surface.param[3];
    const vec4 t2 = Stage(2), t3 = Stage(3);
    const vec3 normal = Range(shine.a * Unpack(Stage(0).rgb) + shine.a * Unpack(t2.rgb));
    const bool mirror = With(WITH_SCREEN), behind = With(WITH_BEHIND);
    const float s = Towards(normal, behind ? Direction(v0.rgb) : Direction(1));
    float front = Towards(normal, Unpack(v1.rgb));
    if (!behind) front = Sat(front * flat_.a + front);
    vec3 c = mix(t3.rgb * flat_.rgb, steep.rgb, front);
    float glow = Sat(4.0 * (s * s - steep.a));
    glow *= glow;
    if (mirror) glow *= 1.0 - t3.a;
    if (behind) {
        const float own = Sat((1.0 - front) * (1.0 - front) + (1.0 - front) * t2.a);
        return vec4(Sat(Fog(mix(Stage(1).rgb, c, own)) + glow * shine.rgb * (1.0 - front)), 1);
    }
    return vec4(Sat(Fog(c * v0.rgb) + glow * shine.rgb), With(WITH_ALPHA) ? (1.0 - front) * (1.0 - front)
            + t2.a : 4.0 * glow);
}

vec4 Shade() {
    const vec4 v0 = Sat(inColour0), v1 = Sat(inColour1);
    switch (kPixel) {
    case PIXEL_TEXTURE: return Texture(v0, v1);
    case PIXEL_AMBIENT: return Ambient(v0, v1);
    case PIXEL_LIT: return Lit(v0, v1);
    case PIXEL_WHOLE: case PIXEL_LAMPS: return Whole(v0, v1);
    case PIXEL_REFLECTIVE: return Reflective(kSlot2 != SLOT_NONE && !gl_FrontFacing ? v0 : vec4(0), v1);
    case PIXEL_SPECULAR: return Specular(v0);
    case PIXEL_SKIN: return Skin(v0, v1);
    case PIXEL_POINT_LIGHTS: return Points(v0);
    case PIXEL_RAMP: {
        // XBVideo::CreateMinnaertMap: the ramp by the angles of the normal to the sun and to the eye
        const vec3 n = Direction(0);
        const vec3 ramp = texture(texture2, vec2(dot(n, inSlot[1].xyz), dot(n, inSlot[2].xyz))).rgb;
        return vec4(Sat(Towards(n, Unpack(lighting.sunBump.rgb)) * ramp * lighting.sunColour.rgb) + frame.ambient.rgb,
                surface.param[1].a);
    }
    case PIXEL_COLOUR: return vec4(frame.ambient.rgb, 1);
    case PIXEL_FOG_QUAD: {
        const vec4 t = Stage(0);
        return vec4(mix(frame.fogColour.rgb, t.rgb, t.a), 0);
    }
    case PIXEL_FONT: {
        // four letters share a texel, one in each channel: the vertex colour picks the channel
        const vec4 t = Stage(0);
        return vec4(surface.param[1].rgb, Sat(dot(v0.rgb, t.rgb)) + v0.a * t.a);
    }
    case PIXEL_BLACK: return vec4(0);
    case PIXEL_COPY: return Stage(0);
    case PIXEL_SKY_DOME: return SkyDome(v0, v1);
    case PIXEL_SKY_FLAT: return SkyFlat();
    case PIXEL_GAMMA: {
        const ivec3 c = ivec3(Stage(0).rgb * 255.0 + 0.5);
        return vec4(texelFetch(texture1, ivec2(c.r, 0), 0).r, texelFetch(texture1, ivec2(c.g, 0), 0).g,
                    texelFetch(texture1, ivec2(c.b, 0), 0).b, 1);
    }
    case PIXEL_CURVE: {
        // FixedGamma (effects/xbeffects/WarmEffect.h); gxm/zero.fp.in says how
        const vec2 range = 1.00013832 * (surface.custom[CURVE_RANGE].xy - vec2(0.0, 0.5));
        const vec3 t = min(Stage(0).rgb * range.x + range.y, 0.5), s = t * t - 0.906926316;
        return vec4(((s * -4.83793827 - 8.24990184) * s - 4.092619) * s + t, 1);
    }
    case PIXEL_BLOOM_COPY: {
        // zw: from which line on the picture has anything, and to which
        const vec4 d = surface.custom[BLOOM_OFFSETS];
        const vec2 uv = inSlot[0].xy, x = uv.x + vec2(-d.x, d.x), y = clamp(uv.y + vec2(-d.y, d.y), d.z, d.w);
        return (texture(texture0, vec2(x.x, y.x)) + texture(texture0, vec2(x.y, y.y)) + texture(texture0, vec2(x.x, y.y)) +
                texture(texture0, vec2(x.y, y.x))) * 0.25;
    }
    case PIXEL_BLOOM_BLUR: {
        const vec2 uv = inSlot[0].xy;
        const vec4 d = surface.custom[BLOOM_OFFSETS];
        return Sat(texture(texture0, uv + d.xy) * surface.param[0] + texture(texture0, uv + d.zw) * surface.param[2]) +
            texture(texture0, uv) * surface.param[1];
    }
    case PIXEL_BLOOM_AXIS: {
        // Two texels in each read. The 24 steps make a nearly round spot: this is its section, to 4 % the same
        const vec2 uv = inSlot[0].xy, d = surface.custom[BLOOM_OFFSETS].xy;
        const vec2 a = d * 1.45924, b = d * 3.40625, c = d * 5.356037, e = d * 7.309229;
        return texture(texture0, uv) * 0.1591799 + (texture(texture0, uv - a) + texture(texture0, uv + a)) * 0.2787425 +
            (texture(texture0, uv - b) + texture(texture0, uv + b)) * 0.1642857 +
            (texture(texture0, uv - c) + texture(texture0, uv + c)) * 0.0637217 +
            (texture(texture0, uv - e) + texture(texture0, uv + e)) * 0.0163377;
    }
    case PIXEL_BLOOM_ADD: {
        const vec4 c = Stage(0) * vec4(1, 1, 1, 2);
        return With(WITH_SCENE) ? texture(texture1, inSlot[0].xy) + Sat(c) * Sat(c.a) : c;
    }
    case PIXEL_WATER: return Water(v0, v1);
    case PIXEL_MIRROR: {
        if (inSlot[1].y < 0.0) discard;
        const vec3 c = Stage(0).rgb;
        return vec4(Fog(mix(c, c * surface.param[1].a, v0.a)), surface.param[3].b);
    }
    case PIXEL_SKY_PLANET: {
        const vec4 t0 = Stage(0), t1 = Stage(1);
        return vec4(mix(t0.rgb, t1.rgb, t1.a), 1);
    }
    case PIXEL_SEPIA: return vec4(vec3(dot(Stage(0).rgb, surface.param[0].rgb)) * v0.rgb, v0.a);
    case PIXEL_HEAT_MAP: {
        // the middle one of the depth's three bytes, squared: goes round near the eye, steady from some 25 m on
        const ivec2 size = textureSize(texture1, 0);
        const uint depth = uint(texelFetch(texture1, clamp(ivec2(inSlot[1].xy * vec2(size)), ivec2(0), size - 1),
                0).r * 16777215.0);
        const float strength = float(depth >> 8 & 255u) / 255.0;
        return vec4(strength * strength * (Stage(0).rgb - 0.5) + surface.param[1].rgb, 1);
    }
    case PIXEL_HEAT: {
        const vec4 way = Stage(0);
        const vec3 d = (way.rgb * 255.0 - 128.0) / 127.0;
        return vec4(texture(texture2, inSlot[2].xy * d.b + inSlot[1].xy * d.rg * surface.texel[1].xy).rgb * v0.rgb,
                    dot(way.rgb, surface.param[1].rgb) * 0.5);
    }
    case PIXEL_SCATTERED: {
        const vec4 t0 = Stage(0);
        if (With(WITH_SUN)) return vec4(t0.rgb + v1.rgb, t0.a);
        vec3 light = With(WITH_BAKED) ? inSlot[1].rgb : Stage(1).rgb;
        if (With(WITH_AMBIENT)) light = Sat(light + frame.ambient.rgb);
        const vec3 c = Sat(2.0 * t0.rgb * light + inSlot[2].rgb);
        return vec4(mix(Sat(frame.fogColour.rgb + v1.rgb), c, FogFactor()), t0.a);
    }
    case PIXEL_VOXEL: {
        const float noise = ((Stage(1).b + Stage(2).b) * 0.5 + Stage(3).b) * 0.5;
        const vec4 c = Stage(0);
        return vec4(Fog(c.rgb), noise * (1.0 - c.a) * v0.a);
    }
    case PIXEL_DECAL: {
        // the whole part of u is the decal's age
        const vec4 c = Stage(0);
        return vec4(Fog(c.rgb), c.a * clamp(inSlot[0].x * surface.custom[0].x + surface.custom[0].y, 0.0, 1.0));
    }
    }
    return vec4(1, 0, 1, 1);
}

void main() {
    if ((kAlphaTest & 8) != 0 && kSlot0 != SLOT_NONE && Stage(0).a <= 0.0) discard;
    const vec4 c = Sat(Shade());
    const float a = floor(c.a * 255.0 + 0.5), r = push.alphaReference;
    const int test = kAlphaTest & 7;
    if (test == 1 && a <= r || test == 2 && a < r || test == 3 && a >= r || test == 4
            && a != r || test == 5 && a == r ||
        test == 6 && a > r)
        discard;
    outColour = vec4(c.rgb, (kAlphaTest & 16) != 0 ? left : c.a);
}
