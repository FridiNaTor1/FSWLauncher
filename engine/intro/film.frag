#version 450
// The start-up film (engine/intro/film.cpp puts it together). Pictures before the last pass hold sqrt(light / 2), so eight
// bits are enough for the dark wall and for light that glows.
#include "film_kinds.h"
layout(constant_id = 0) const int kKind = 0;
layout(location = 0) in vec4 uv;
layout(location = 1) in vec4 k;
layout(location = 2) in vec4 first;
layout(location = 3) in vec4 second;
layout(location = 0) out vec4 colour;
layout(set = 0, binding = 0, std140) uniform Numbers { vec4 a, b, c, d, e, f, g, h, i, j; } n;
layout(set = 1, binding = 0) uniform sampler2D tex0;
layout(set = 1, binding = 1) uniform sampler2D tex1;
layout(set = 1, binding = 2) uniform sampler2D tex2;
layout(set = 1, binding = 3) uniform sampler2D tex3;

const float kEdge = 128.0 / 255.0;                    // what a texture of distances holds at an outline
const float kUnits = 16.0 * 255.0 / 127.0;            // and so many units from 0 to 1
const vec3 GOLD = vec3(0.975, 0.485, 0.0060);         // #fcb904

float sat(float x) { return clamp(x, 0.0, 1.0); }
vec3 store(vec3 light) { return sqrt(max(light, 0.0) * 0.5); }
float boxDistance(vec2 p, vec2 half_, float r) {
    vec2 q = abs(p) - half_ + r;
    return min(max(q.x, q.y), 0.0) + length(max(q, 0.0)) - r;
}
// Gold under light: browner in the dark, from yellow to white when it is very bright
vec3 metal(float light) {
    float l = min(light, 1.15), more = max(light - 1.15, 0.0);
    return GOLD * vec3(l, l * sqrt(sqrt(l)), l * sqrt(l)) + vec3(0.35, 0.36, 0.30) * more;
}

// A drawing: its form in the first colour, a line along its edge in the second. k: steps a pixel, half the line's width in
// pixels, how much the form is grown in pixels, how much of the noise is in it
void ink() {
    float s = (dot(texture(tex0, uv.xy), n.a) - kEdge) * k.x + k.z;
    float form = sat(0.5 + s) * first.a, line = sat(0.5 + k.y - abs(s)) * second.a;
    form *= mix(1.0, texture(tex1, uv.zw).r * 1.7, k.w);
    colour = vec4(first.rgb * form * (1.0 - line) + second.rgb * line, 1.0 - (1.0 - form) * (1.0 - line));
}

// Snow, from the first colour to the second. k: where it begins, how steep, how much darker towards uv.zw = 1
void snow() {
    float s = sat((dot(texture(tex1, uv.xy), n.a) - k.x) * k.y);
    vec4 c = mix(first, second, s);
    c *= mix(1.0, sat(1.0 - dot(uv.zw, uv.zw)), k.z);
    colour = vec4(c.rgb * c.a, c.a);
}

// Light that falls off from uv.xy = 0 to 1
void light() {
    float f = sat(1.0 - length(uv.xy));
    f *= f;
    colour = vec4(first.rgb * (f * (k.x + k.y * f * f)), 0.0);
}

// A smaller picture: four places of the one before, as light
void smaller() {
    vec3 p = texture(tex0, uv.xy + n.a.xy).rgb, q = texture(tex0, uv.xy - n.a.xy).rgb;
    vec3 r = texture(tex0, uv.xy + n.a.zw).rgb, s = texture(tex0, uv.xy - n.a.zw).rgb;
    colour = vec4(sqrt(0.25 * (p * p + q * q + r * r + s * s)), 1.0);
}

// The wall behind the plate. uv: the picture's place in heights, and that of the big soft shape. a: the shapes' share, b: the
// place of the light, c: bands of the signal
vec3 wallSoft(vec2 q, vec2 at) {
    vec2 s = q - n.b.xy;
    float spot = exp(-dot(s, s) * n.b.z);
    vec3 c = mix(vec3(0.0016, 0.0042, 0.0062), vec3(0.0095, 0.0260, 0.0330) * n.b.w, spot);
    vec4 d = texture(tex0, at);
    c *= 0.86 + 0.42 * dot(d.rg, n.a.xy);
    vec4 dust = texture(tex1, q * vec2(0.7, 0.7) + n.c.xy);
    c *= 0.93 + 0.14 * dust.b;
    float roll = fract(q.y * 0.5 - n.c.z);
    return c * (0.90 + 0.35 * exp(-pow((roll - 0.5) * 11.0, 2.0)));
}
vec3 wallGrain(vec2 q) {
    float grain = texture(tex1, q * 1.4 + n.c.zw * 7.3).a;
    grain *= grain, grain *= grain;
    return vec3(0.010, 0.030, 0.040) * grain * grain * 0.42;
}
float wallLines(vec2 q) { return 0.72 + 0.42 * sat(1.5 - 3.0 * abs(fract(q.y * 270.0) - 0.5)); }
// the plate's shadow
float wallShadow(vec2 q) { return 1.0 - n.d.x * exp(-max(boxDistance(q - n.e.xy, n.e.zw, n.d.z), 0.0) * n.d.y); }
void wall() {
    vec3 c = (wallSoft(uv.xy, uv.zw) + wallGrain(uv.xy)) * wallLines(uv.xy) * wallShadow(uv.xy);
    colour = vec4(store(c * n.d.w), 1.0);
}
// In two steps: what is soft into a small picture, its light in the last channel, and the rest over it
void back() {
    float light = wallShadow(uv.xy) * n.d.w;
    colour = vec4(store(wallSoft(uv.xy, uv.zw) * light), light);
}
void behind() {
    vec4 soft = texture(tex0, uv.zw);
    colour = vec4(store((soft.rgb * soft.rgb * 2.0 + wallGrain(uv.xy) * soft.a) * wallLines(uv.xy)), 1.0);
}

// The plate's side, one slice of it: k.x the light on it
void side() {
    float d = boxDistance(uv.xy - n.a.xy, n.a.zw, n.b.x);
    vec2 g = vec2(dFdx(d), dFdy(d)) * n.b.y;
    float lit = 0.10 + 0.30 * sat(dot(g, vec2(-0.6, -0.8))) + k.x;
    float cover = sat(0.5 - d * n.b.y) * k.y;
    colour = vec4(store(metal(lit) * k.z) * cover, cover);
}

// The plate's face. uv: the plate's units.
//   a: the outline's middle and half size; b: its corners, pixels a unit, share of this picture (the slam's shutter), panel below
//   c: the thin line's half size and corners, w: the lamp's ground light; d: the lamp's place, its strength, the hit's light
//   e, f: which channels of tex0 / tex1 hold the picture; g: scale and offset into tex0; h: into tex1
//   i: the sweeps' places, the line of light's place and strength; j: the light that runs along the edge, its strength
//   The PS Vita's two halves (FILM_FACE, FILM_PANEL) need no switch in b.w: the running light's strength is there, and
//   j.zw is the way to the lamp from the corner across.
void plate(bool mask, bool panel) {
    bool halves = kKind != FILM_PLATE;
    vec2 P = uv.xy;
    float px = n.b.y;
    float d = boxDistance(P - n.a.xy, n.a.zw, n.b.x);
    float cover = sat(0.5 - d * px);
    vec2 rise = vec2(dFdx(d), dFdy(d));
    float s = 8.0;                                     // positive: yellow
    if (mask) {
        vec2 F = clamp(P, vec2(1.0, 16.0), vec2(959.0, 974.0));
        s = (dot(texture(tex0, F * n.g.xy + n.g.zw), n.e) + dot(texture(tex1, F * n.h.xy + n.h.zw), n.f) - kEdge) * kUnits;
    }
    float thin = abs(boxDistance(P - vec2(480.0, 495.0), n.c.xy, n.c.z)) - 2.5;
    if (panel && (halves || n.b.w > 0.5)) {
        vec2 q = abs(P - vec2(480.0, 1201.5)) - vec2(454.0, 212.5);
        float name = (texture(tex2, uv.zw).r - kEdge) * kUnits;
        s = P.y > 989.0 ? max(name, max(q.x, q.y)) : P.y > 975.0 ? 8.0 : s;
    }
    vec2 slope = vec2(dFdx(s), dFdy(s)) * px;
    s = min(s, thin);
    float yellow = sat(0.5 + s * px);
    // the face: enamel, the black a little lower than the yellow, a fine grain in the metal
    vec2 to = P - n.d.xy;
    float lamp = (n.c.w + 0.86 * exp(-dot(to, to) * 1.85e-6) + n.d.w) * n.d.z;
    float grain = texture(tex3, P * vec2(0.0014, 0.0075)).b - 0.5;
    vec3 gold = metal(max(0.02, lamp * (1.0 + 0.05 * grain)));
    vec3 face = mix(vec3(0.0016) * (0.5 + 1.2 * lamp), gold, yellow);
    float lip = dot(slope, vec2(-0.6, -0.8)) * sat(1.0 - abs(s) * 0.55);
    face += GOLD * vec3(1.0, 1.15, 6.0) * max(-lip, 0.0) * 0.30 * lamp;
    face *= 1.0 - 0.45 * max(lip, 0.0);
    // the bevelled edge and the light that runs along it
    float bevel = sat((11.0 + d) * 0.4);
    if (bevel > 0.0) {
        vec2 out_ = normalize(rise + 1e-6);
        float facing = 0.5 + 0.5 * dot(out_, (halves ? n.j.zw : normalize(n.d.xy - vec2(780.0, 1395.0))));
        vec3 edge = metal(0.16 + 0.95 * facing * facing * (0.6 + 0.6 * lamp));
        vec2 from = normalize(P - n.a.xy);
        float one = max(dot(from, n.j.xy), 0.0);
        one *= one, one *= one, one *= one, one *= one;
        edge += vec3(1.0, 0.82, 0.42) * one * one * (halves ? n.b.w : n.j.z);
        face = mix(face, edge, bevel);
    }
    // the sweeps over the face
    float along = dot(P - vec2(480.0, 700.0), vec2(0.864, 0.503));
    float s1 = along - n.i.x, s2 = s1 + 150.0;
    float sweep = (exp(-s1 * s1 / 9000.0) + 0.6 * exp(-s2 * s2 / 700.0)) * n.i.y;
    face += mix(vec3(0.030, 0.028, 0.022), vec3(0.75, 0.585, 0.225), yellow) * sweep;
    // the line of light the change follows down
    float dy = P.y - n.i.z;
    face += vec3(1.0, 0.86, 0.50) * n.i.w * (1.5 * exp(-abs(dy) * 0.31) + 0.20 * exp(min(dy, 0.0) * 0.0167) * step(dy, 0.0));
    colour = vec4(store(face) * cover, cover) * n.b.z;
}

// Where the plate's face is nothing but its picture: k: the places in tex0 and tex1, the rest as above
void inside() {
    vec2 P = uv.xy;
    float s = (dot(texture(tex0, k.xy), n.e) + dot(texture(tex1, k.zw), n.f) - kEdge) * kUnits;
    float lip = dot(vec2(dFdx(s), dFdy(s)) * n.b.y, vec2(-0.6, -0.8)) * sat(1.0 - abs(s) * 0.55), yellow = sat(0.5 + s * n.b.y);
    vec2 to = P - n.d.xy;
    float lamp = (n.c.w + 0.86 * exp(-dot(to, to) * 1.85e-6) + n.d.w) * n.d.z;
    float grain = texture(tex3, P * vec2(0.0014, 0.0075)).b - 0.5;
    vec3 face = mix(vec3(0.0016) * (0.5 + 1.2 * lamp), metal(max(0.02, lamp * (1.0 + 0.05 * grain))), yellow);
    face += GOLD * vec3(1.0, 1.15, 6.0) * max(-lip, 0.0) * 0.30 * lamp;
    face *= 1.0 - 0.45 * max(lip, 0.0);
    if (kKind == FILM_INSIDE_SWEEP) {
        float s1 = dot(P - vec2(480.0, 700.0), vec2(0.864, 0.503)) - n.i.x, s2 = s1 + 150.0;
        face += mix(vec3(0.030, 0.028, 0.022), vec3(0.75, 0.585, 0.225), yellow) * (exp(-s1 * s1 / 9000.0) + 0.6 * exp(-s2 * s2 / 700.0)) * n.i.y;
    } else if (kKind == FILM_INSIDE_LINE) {
        float dy = P.y - n.i.z;
        face += vec3(1.0, 0.86, 0.50) * n.i.w * (1.5 * exp(-abs(dy) * 0.31) + 0.20 * exp(min(dy, 0.0) * 0.0167) * step(dy, 0.0));
    }
    colour = vec4(store(face), 1.0) * n.b.z;
}

// Letters with light on them: k: steps a pixel, the lamp, how much light comes on top, the share that is shown
void word() {
    float s = (dot(texture(tex2, uv.xy), n.a) - kEdge) * kUnits;
    float letters = sat(0.5 + s * k.x), rim = sat(0.5 + (s + 11.0) * k.x) * second.a;
    vec3 c = first.a > 0.5 ? metal(k.y) : first.rgb * k.y;
    float at = uv.z - n.b.x;
    c += second.rgb * (k.z + 0.6 * exp(-at * at / 9000.0));
    colour = vec4(store(mix(vec3(0.0012), c, letters)) * max(letters, rim), max(letters, rim)) * k.w;
}

// The last pass: the picture on its tube. uv: the place in the picture, and on the screen. k: light, how far the colours lie apart,
// a: dots over the height, their strength, the lines' strength, how coarse; b: glow near and far, dark corners, width over height
// c: grain and its place; d: size of a coarse dot; e: the most light around a place
vec3 stage(vec2 at) {
    if (n.a.w > 0.0) at = mix(at, (floor(at * n.d.xy) + 0.5) * n.d.zw, n.a.w);
    vec3 p = vec3(texture(tex0, at + vec2(k.y, 0.0)).r, texture(tex0, at).g, texture(tex0, at - vec2(k.y, 0.0)).b);
    return p * p * 2.0;
}
// The glow, and how much of all light may stay: nowhere more than that on the whole, whatever is drawn: lines stay white, a
// place that comes and goes is no flash
vec4 veilOf(vec2 at) {
    vec3 near = texture(tex1, at).rgb, far = texture(tex2, at).rgb;
    return vec4(near * near * n.b.x + far * far * n.b.y, n.e.x / max(dot(far * far, vec3(0.42, 1.43, 0.15)), n.e.x));
}
vec3 glowing(vec3 c, vec4 veil) {
    float shine = dot(veil.rgb, vec3(0.6, 1.2, 0.2));
    c += veil.rgb * 2.0 * mix(0.10, 1.0, sat(shine * 0.9 + dot(c, vec3(0.2, 0.4, 0.07))));
    return c * k.x * veil.a;
}
// three colours a dot, dark between the lines
vec3 dotted(vec3 c) {
    vec2 dot_ = fract(uv.zw * vec2(n.b.w, 1.0) * n.a.x);
    vec3 off = abs(dot_.x - vec3(0.17, 0.5, 0.83));
    vec3 three = clamp((0.36 - off) * 7.2, 0.0, 1.0) * 1.55 + 0.25;
    c *= mix(vec3(1.0), three, n.a.y);
    return c * mix(1.0, 0.62 + 0.62 * sat(1.5 - 3.0 * abs(fract(uv.w * n.a.x * 1.5) - 0.5)), n.a.z);
}
vec3 cornered(vec3 c) {
    vec2 v = (uv.zw - 0.5) * vec2(min(n.b.w, 1.9), 1.0);
    return c * (1.0 - n.b.z * dot(v, v) * (0.35 + dot(v, v)));
}
vec3 grained(vec3 c) { return c + (texture(tex3, uv.zw * vec2(n.b.w, 1.0) * n.c.y + n.c.zw).a - 0.5) * n.c.x; }
void tube() {
    vec3 c = cornered(dotted(glowing(stage(uv.xy), veilOf(uv.xy))));
    // brighter than the screen can: softly to white
    vec3 over = max(c - 0.72, 0.0);
    c = min(c, 0.72) + 0.28 * over / (over + 0.42);
    c = mix(c * 12.92, 1.055 * pow(max(c, vec3(1e-5)), vec3(1.0 / 2.4)) - 0.055, step(0.0031308, c));
    colour = vec4(grained(c), 1.0);
}
// The two curves of light above as one: at most 2.2 of 255 steps beside them
vec3 shown(vec3 c) {
    vec3 x = sqrt(c);
    return (((1.55959 * x - 2.15028) * x + 1.43293) * x - 0.0269957) / (((1.26187 * x - 0.738776) * x - 0.643525) * x + 1.0);
}
void veil() {
    vec4 v = veilOf(uv.xy);
    colour = vec4(store(v.rgb), v.a);
}
void tubeSmall(bool calm) {
    vec4 v = texture(tex1, uv.xy);
    v.rgb *= v.rgb * 2.0;
    vec3 p = calm ? texture(tex0, uv.xy).rgb : vec3(0.0);
    vec3 c = glowing(calm ? p * p * 2.0 : stage(uv.xy), v);
    colour = vec4(grained(shown(cornered(calm ? c : dotted(c)))), 1.0);
}

void main() {
    if (kKind == FILM_INK || kKind == FILM_FORM) ink();
    else if (kKind == FILM_SNOW) snow();
    else if (kKind == FILM_LIGHT) light();
    else if (kKind == FILM_SMALLER) smaller();
    else if (kKind == FILM_WALL) wall();
    else if (kKind == FILM_SIDE) side();
    else if (kKind == FILM_PLATE) plate(true, true);
    else if (kKind == FILM_WORD) word();
    else if (kKind == FILM_TUBE) tube();
    else if (kKind == FILM_BACK) back();
    else if (kKind == FILM_BEHIND) behind();
    else if (kKind == FILM_VEIL) veil();
    else if (kKind == FILM_TUBE_SMALL || kKind == FILM_TUBE_COARSE) tubeSmall(false);
    else if (kKind == FILM_TUBE_CALM) tubeSmall(true);
    else if (kKind >= FILM_INSIDE && kKind <= FILM_INSIDE_LINE) inside();
    else plate(kKind == FILM_FACE, kKind == FILM_PANEL);
}
