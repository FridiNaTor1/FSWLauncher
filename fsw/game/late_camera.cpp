#include "game/late_camera.h"

#ifndef __vita__
#include <algorithm>
#include <cmath>
#include <cstring>

#include "game/kbm_input.h"
#include "game/players.h"
#include "render/pose_blend.h"
#include "render/stereo.h"
#include "scene/scene.h"

namespace fsw::game::late {
namespace {

struct Drawn {
    bool valid = false, look = false;
    uint32_t cuts = 0;
    int reference = -1;
    OrbitPose pose;
    float turn = 0, tilt = 0;    // the mouse's part of this tick's angles
    scene::Mat4 made, visual;    // the pose's own matrix, the camera drawn (with the vibration)
    float view[4][4]{};          // as the display list has it
};
Drawn before, now;

scene::Vec3 Mix(const scene::Vec3& a, const scene::Vec3& b, float t) { return a + (b - a) * t; }
float Mix(float a, float b, float t) { return a + (b - a) * t; }

}  // namespace

scene::Mat4 Place(const OrbitPose& a, const OrbitPose& b, float t, float turn, float tilt) {
    OrbitPose p = b;
    p.reference = Mix(a.reference, b.reference, t), p.viewed = Mix(a.viewed, b.viewed, t);
    p.offset = Mix(a.offset, b.offset, t);
    p.radius = Mix(a.radius, b.radius, t), p.vertical = Mix(a.vertical, b.vertical, t);
    p.lookHeight = Mix(a.lookHeight, b.lookHeight, t);
    p.side = Mix(a.side, b.side, t), p.lookSide = Mix(a.lookSide, b.lookSide, t);
    p.azimuthOffset = Mix(a.azimuthOffset, b.azimuthOffset, t);
    p.inclOffset = Mix(a.inclOffset, b.inclOffset, t);
    p.azimuth = b.azimuth + SubtractAngles(a.azimuth, b.azimuth) * (1 - t) + turn;
    p.inclination = std::clamp(Mix(a.inclination, b.inclination, t) + tilt, b.minInclination, b.maxInclination);
    return p.Matrix();
}

void Capture(scene::Scene& scene, const scene::Mat4& visual, bool draw) {
    if (coop::Split() && coop::Index()) return;
    const CCameraManager& m = *CCameraManager::Get();
    const CMainCamera& cam = *CCameraManager::Get()->Main();
    Drawn d;
    d.valid = m.Viewed() == kCamMain && cam.Direct() && !stereo::enabled;
    scene.turnMargin = scene.tiltMargin = 0;
    if (d.valid) {
        const auto& look = kbm::Look();
        d.look = look.open;
        d.turn = look.turn, d.tilt = look.tilt;
        d.cuts = cameraCuts;
        d.reference = cam.reference;
        d.pose = cam.Orbit();
        d.made = d.pose.Matrix();
        d.visual = visual;
        std::memcpy(d.view, scene.ListView().m, sizeof d.view);
        // (a script or a developer's camera moved it after its update)
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < 3; ++c)
                if (!(std::fabs(d.made.m[r][c] - m.CurrentMatrix().m[r][c]) < 2e-3f)) d.valid = false;
        // The picture can be as much as two ticks of motion ahead of this tick's camera.
        if (d.valid && d.look) {
            scene.turnMargin = std::min(0.05f + 2.5f * std::fabs(d.turn), 0.6f);
            scene.tiltMargin = std::min(0.05f + 2.5f * std::fabs(d.tilt), 0.6f);
        }
    }
    if (!draw) return;
    before = now;
    now = d;
}

void Prepare(float t, int countsX, int countsY) {
    auto& out = render::blend::late;
    out.valid = false;
    if (!now.valid) return;
    const Drawn* from = &before;
    if (!before.valid || before.cuts != now.cuts || before.reference != now.reference) from = &now, t = 1;
    // The mouse's part of the newest tick's angles counts as made before it: only the rest is blended.
    OrbitPose a = from->pose;
    if (from != &now) a.azimuth += now.turn, a.inclination += now.tilt;
    float turn = 0, tilt = 0;
    if (now.look) kbm::PendingLook(countsX, countsY, &turn, &tilt);
    const scene::Mat4 placed = Place(a, now.pose, std::clamp(t, 0.0f, 1.0f), turn, tilt);
    // visual = shake x made, so the late camera is shake x placed; world -> late camera -> this tick's world is
    // inverse(shake x placed) x visual.
    using namespace render::blend;
    M4 made, inverse, visual, shake, late;
    LoadAffine(made, now.made.m), LoadAffine(visual, now.visual.m), LoadAffine(late, placed.m);
    if (!Invert(inverse, made)) return;
    Mul(shake, visual, inverse);
    Mul(late, shake, late);
    if (!Invert(inverse, late)) return;
    Mul(out.moved, inverse, visual);
    std::memcpy(out.view, now.view, sizeof out.view);
    out.valid = true;
}

}  // namespace fsw::game::late
#endif
