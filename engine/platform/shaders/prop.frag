#version 450
// The pixels of what a headset's player holds in his hands (prop.vert). One texture says all: red how bright the paint
// is (128: as it is), green and blue the slope of the surface, alpha what it is, from dusty (0) over rubber and paint to
// bare, polished metal (255). The light is the men's: from everywhere, and from the sun; and one reflection of a sky, a
// horizon and a ground made of these two, which is sharper the smoother the surface.
// Of a lens the texture knows nothing: vUV is its own disc, -1..1 around (4, 0), an eyepiece's around (10, 0),
// a screen's around (13, 0).
precision mediump float;
precision highp int;
layout(location = 0) in highp vec2 vUV;
layout(location = 1) in vec4 vPaint;
layout(location = 2) in vec3 vNormal;
layout(location = 3) in vec4 vTangent;
layout(location = 4) in highp vec3 vEye;
layout(location = 5) in vec3 vLamps;
layout(location = 6) flat in vec3 vAmbient;
layout(location = 7) flat in vec3 vSun;
layout(location = 8) flat in vec3 vToSun;
layout(location = 9) flat in vec3 vUp;
layout(location = 10) flat in vec4 vDust;
layout(location = 11) in float vFog;
layout(set = 0, binding = 0) uniform sampler2D uTex;
layout(push_constant) uniform PC { layout(offset = 16) vec4 fogcol; } pc;
layout(constant_id = 2) const bool kCover = false;
layout(location = 0) out vec4 oColor;
layout(location = 1) out vec4 oAlpha;

// What comes from the direction r: `rough` widens the horizon
vec3 around(vec3 r, float rough) {
    float h = dot(r, vUp);
    float w = 0.04 + rough;
    vec3 sky = vAmbient * vec3(0.92, 1.0, 1.12) + vSun * 0.22;
    vec3 ground = vAmbient * 0.42 + vSun * vec3(0.20, 0.16, 0.11);
    return mix(ground, sky * (1.0 + 0.5 * (1.0 - clamp(h, 0.0, 1.0))), smoothstep(-w, w, h));
}

// One surface of coated glass: the colour of what it throws back changes with the angle
vec3 coated(vec3 n, vec3 e, vec3 straight, vec3 slant) {
    float ne = clamp(dot(n, e), 0.0, 1.0);
    vec3 r = 2.0 * ne * n - e;
    float h = dot(r, vUp);
    // roofs and walls before the sky
    float azimuth = r.x * 5.0 + r.y * 3.0 - r.z * 4.0;
    float line = 0.10 + 0.07 * sin(azimuth) + 0.05 * sin(azimuth * 2.7 + 1.0);
    vec3 light = mix(vAmbient * 0.35 + vSun * vec3(0.12, 0.09, 0.06), vAmbient * 1.25 + vSun * 0.5, smoothstep(line - 0.05, line + 0.05, h));
    float s = max(dot(r, vToSun), 0.0);
    s *= s, s *= s, s *= s, s *= s;
    s *= s, s *= s, s *= s;
    float edge = 1.0 - ne;
    edge *= edge, edge *= edge;
    return (light + vSun * (4.0 * s * s)) * mix(straight, slant, clamp(2.4 * (1.0 - ne), 0.0, 1.0)) * (1.0 + 7.0 * edge);
}

void main() {
    highp vec3 e = normalize(vEye);
    vec3 n = normalize(vNormal);
    vec3 rgb;
    if (vUV.x > 11.5) {
        // a lit screen: its paint is what it shows, a little darker towards the edges, behind a dull pane
        vec2 p = vec2(vUV.x - 13.0, vUV.y);
        p *= p;
        rgb = vPaint.rgb * (1.06 - 0.14 * dot(p, p)) + around(2.0 * dot(n, e) * n - e, 0.3) * 0.03;
    } else if (vUV.x > 1.5) {
        bool eyepiece = vUV.x > 6.0;
        vec2 p = vec2(vUV.x - (eyepiece ? 10.0 : 4.0), vUV.y);
        vec3 t = normalize(vTangent.xyz), b = cross(n, t) * vTangent.w;
        float r2 = dot(p, p);
        // into the glass, in radii for each radius of depth
        vec3 axis = vec3(0.0, 0.0, eyepiece ? 1.0 : -1.0);
        vec2 slant = vec2(e.x, e.y) / max(dot(e, axis), 0.15);
        // the tube's walls and the rings of glass far down
        vec2 deep = p - slant * 0.55;
        float tube = smoothstep(1.02, 0.80, length(deep));
        rgb = (vAmbient + vSun * 0.15) * vec3(0.060, 0.062, 0.068) * (1.0 - 0.7 * tube);
        float ring = length(p - slant * 0.32);
        rgb += (vAmbient + vSun * 0.2) * 0.05 * smoothstep(0.05, 0.0, abs(ring - 0.93)) * step(r2, 1.0);
        if (eyepiece) {
            // the small bright disc that stands before an eyepiece and goes with the eye: as bright as what the glasses
            // look at, so hanging down they have none
            vec2 pupil = p + slant * 1.35;
            float d = length(pupil);
            float ahead = smoothstep(0.75, 0.1, dot(vUp, axis));
            rgb += (vAmbient * vec3(0.17, 0.17, 0.16) + vSun * vec3(0.13, 0.12, 0.09)) * (0.9 * ahead * smoothstep(0.34, 0.14, d));
        }
        // the front of the glass, and behind it a hollow one that shows the same things upside down
        vec3 hollow = normalize(axis - 0.55 * vec3(p, 0.0));
        vec3 bulge = normalize(axis + (eyepiece ? 0.30 : 0.36) * vec3(p, 0.0));
        rgb += coated(bulge, e, vec3(0.080, 0.150, 0.105), vec3(0.140, 0.105, 0.160));
        rgb += coated(hollow, e, vec3(0.200, 0.118, 0.045), vec3(0.105, 0.078, 0.130)) * (1.0 - 0.5 * r2);
        // dust and a wiped edge
        float dust = 0.012 + 0.05 * smoothstep(0.72, 1.0, r2);
        rgb += vDust.rgb * dust * (vAmbient + vSun * max(dot(n, vToSun), 0.0));
        rgb *= mix(0.35, 1.0, vPaint.a);
    } else {
        vec4 tex = texture(uTex, vUV);
        vec3 t = normalize(vTangent.xyz), b = cross(n, t) * vTangent.w;
        vec2 slope = (tex.gb - 128.0 / 255.0) * 2.0;
        n = normalize(n + t * slope.x + b * slope.y);
        float smoothness = tex.a;
        float metal = smoothstep(0.62, 0.80, smoothness), dusty = 1.0 - smoothstep(0.06, 0.24, smoothness);
        float bright = tex.r * (255.0 / 128.0);
        vec3 paint = vPaint.rgb * bright;
        paint = mix(paint, vDust.rgb * bright, dusty);
        paint = mix(paint, vec3(0.50, 0.49, 0.46) * bright, metal);
        float open = vPaint.a;
        vec3 direct = vSun * max(dot(n, vToSun), 0.0) + vLamps;
        vec3 fill = vAmbient * (0.15 + 0.85 * open) * (0.88 + 0.12 * dot(n, vUp));
        rgb = paint * min(fill + direct * (0.35 + 0.65 * open), 1.35) * (1.0 - 0.45 * metal);
        // the reflection
        float ne = clamp(dot(n, e), 0.0, 1.0);
        vec3 r = 2.0 * ne * n - e;
        float slant = 1.0 - ne;
        slant *= slant * slant;
        float rough = 1.0 - smoothness;
        float f = mix(0.035 + 0.30 * slant * smoothness, 0.55 + 0.4 * slant, metal) * (1.0 - 0.8 * dusty);
        vec3 h = normalize(vToSun + e);
        float power = exp2(2.5 + 8.0 * smoothness);
        float sun = pow(max(dot(n, h), 0.0), power) * (power * 0.10 + 0.4) * step(0.0, dot(vNormal, vToSun));
        rgb += (around(r, rough) + vSun * sun) * f * open * min(bright, 1.2) * mix(vec3(1.0), vPaint.rgb * 0.4 + 0.75, metal);
    }
    rgb = mix(pc.fogcol.rgb * (1.0 / 255.0), min(rgb, vec3(1.0)), vFog);
    oColor = vec4(rgb, kCover ? pc.fogcol.w : vDust.a);
    oAlpha = vec4(128.0 / 255.0);
}
