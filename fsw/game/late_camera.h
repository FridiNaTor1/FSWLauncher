#pragma once
// QoL (keyboard / mouse): the mouse's newest motion in the very next picture.
//
// The PC version runs its input, its camera and its drawing once per picture (ProcessGame 0x101c31e0), so a count of
// the mouse shows in the next one at any frame rate. The port simulates at a fixed rate and shows the pictures
// between two ticks one tick behind; the mouse waited for the next tick and then for the blend, up to three ticks.
// With the PC's camera behind the team (CMainCamera::Direct) the whole camera is a function of a few values
// (OrbitPose). At each picture they are blended between the two ticks as everything else is, except the part of the
// angles the mouse made, which is taken as new as the device has it. The simulation is not touched: the next tick
// takes the same counts to the same angles.
#ifndef __vita__
#include "game/camera.h"

namespace fsw::scene { class Scene; }
namespace fsw::game::late {

// The camera a picture `t` of the way from `before` to `now` is made with; `turn` / `tilt`: what the mouse has added
// since `now`.
scene::Mat4 Place(const OrbitPose& before, const OrbitPose& now, float t, float turn, float tilt);

// The tick being drawn (DrawMission, once the scene has its camera): remembers its camera and widens the scene's
// culling by what the view may turn until it is shown.
void Capture(scene::Scene& scene, const scene::Mat4& visual, bool draw);
// Before each picture's draws are posed (render::blend::late.place): the mouse counts since the last game tick's
// input came from the device, `t` as render::blend.
void Prepare(float t, int countsX, int countsY);

}  // namespace fsw::game::late
#endif
