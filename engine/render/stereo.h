#pragma once
#include "render/eye_step.h"
#include "scene/anim.h"
#include <cmath>
#include <cstdint>
#include <atomic>

namespace fsw::stereo {
using scene::Mat4;
using scene::Vec3;
// Presentation metadata for a single local view. No headset data is written to the game camera.
struct Anchor {
    uint32_t scene = 0;  // Scene::Number()
    uint64_t serial = 0;
    int observer = -1;
    Vec3 origin, forward;  // the eyes of a player in the middle of his room
    // First person: the ground that carries him, and the eyes' height above it if he sits, now and one tick before.
    bool stands = false, sits = false;
    Vec3 feet, before;
    float seat = 0, seatBefore = 0;
    // His eyes, `share` of the way from the last tick to this one. `height`: those of one who stands
    Vec3 eyes(float height, float share) const {
        if (!stands) return origin;
        return before + (feet - before) * share + Vec3{0, sits ? seatBefore + (seat - seatBefore) * share : height, 0};
    }
    // What he carries was placed where he is at the end of the tick: from there to where the picture shows him
    Vec3 lag(float share) const { return eyes(0, share) - eyes(0, 1); }
};
// How far the picture is between the last two ticks (vkgs::setPoseFraction): 1, the newest
inline float between = 1;
// Which way the pointing hand of this picture goes, in the level; {}: none
inline Vec3 pointing{};
// The end of that hand's line as a tick has it. A picture is made with a newer hand: there the end lies `shift` further on.
struct Pointed {
    Vec3 way{};         // the line's in the tick, in the level
    Vec3 across, down;  // so many metres the end goes for a radian across, and one downwards
    float share = 0;    // 1: the hand is on its way, 0: the end keeps its place
    Vec3 shift() const {
        const float now = std::hypot(pointing.x, pointing.z), then = std::hypot(way.x, way.z);
        if (!(share > 0) || now < .05f || then < .05f) return {};
        const float turn = std::remainder(std::atan2(pointing.z, pointing.x) - std::atan2(way.z, way.x), 6.2831853f);
        const float sink = std::atan2(-pointing.y, now) - std::atan2(-way.y, then);
        // (further than eight degrees no hand gets in that time: it is another place)
        if (std::fabs(turn) > .14f || std::fabs(sink) > .14f) return {};
        return (across * turn + down * sink) * share;
    }
};
struct Eye {
    Mat4 view;
    float left, right, up, down; // tangents
    float vignette = 0;
    Vec3 move{};  // the right eye: where the left one's view space lies in its own
};
inline std::atomic<bool> enabled{false}; // the lobby worker also reads this
inline bool chase = false;
inline Anchor anchor;
inline bool immersive() { return enabled && anchor.scene; }
// Reserved vertex camera for unprojected world-space triangles.
inline constexpr uint16_t worldCamera = UINT16_MAX;
inline const Eye* current = nullptr;
// One pass draws both eyes (render/eye_step.h): `current` is the left one, this the right one. Null: one eye at a time.
inline const Eye* second = nullptr;

// Local +X right, +Y up, -Z forward. The game renders in right/up/forward order after XbSetCamera.
inline Mat4 basis(Vec3 forward, Vec3 origin) {
    forward.y = 0;
    forward = scene::Normalize(forward);
    Vec3 up{0,1,0}, side = Cross(forward, up);
    return {{{side.x,side.y,side.z,0}, {0,1,0,0}, {-forward.x,0,-forward.z,0},
             {origin.x,origin.y,origin.z,1}}};
}
inline Mat4 eyeView(const Mat4& local, const Mat4& reference) {
    Mat4 world = Mul(local, reference), view;
    for (int i = 0; i < 3; ++i) world.m[2][i] *= -1;
    Inverse(world, &view);
    return view;
}
inline void project(double (&p)[4][4], const Eye& eye, double width, double height) {
    // Rebuild SetPerspective's reversed depth with a 4 cm near plane. Recover
    // the original far distance separately for the sky and scene.
    if (p[3][2]>0 && p[2][2]<8192.) {
        constexpr double nearZ=.04;
        const double farZ=p[3][2]/(8192.-p[2][2]);
        if (farZ>nearZ) {
            p[2][2]=(8192.*farZ-16769023.*nearZ)/(farZ-nearZ);
            p[3][2]=16760831.*nearZ*farZ/(farZ-nearZ);
        }
    }
    // Account for the half-pixel centre in the draw mapping.
    p[0][0] = width / (eye.right - eye.left);
    p[1][1] = -height / (eye.up - eye.down);
    p[2][0] = 2047.5 - (eye.right + eye.left) * .5 * p[0][0];
    p[2][1] = 2047.5 - (eye.up + eye.down) * .5 * p[1][1];
}
} // namespace fsw::stereo
