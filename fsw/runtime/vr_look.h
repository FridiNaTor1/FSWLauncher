#pragma once
// Where the game's camera behind the team looks while its player wears a headset (LookStick, platform/xr_look.h). It is what the game goes by for the
// way a team is turned, for a lesson's "look west", for the sound and for the marks on the screen's edge.
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/input_map.h"
#include "platform/xr_input.h"
#include "platform/xr_look.h"
#include "platform/xr_screen.h"
#include "render/display_list.h"
#include "script/player_goals.h"
#include "script/script_manager.h"

namespace fsw::xr {
inline LookStick lookStick;
// An order that wants the camera to look another way first than the player does, and whether it does (level, in the level)
struct Steer {
    Vec3 way;
    bool on=false, there=false;
};
inline Steer steer;

inline Found lessonLook;

// Once a tick, after the hands' orders: the pad's right stick is the look's while the world stands round the player.
inline void look(input::PadState& pad, const game::CHUDCmd& hud, float dt) {
    using namespace game;
    const auto& s = sample();
    const bool lent = std::exchange(zoomLent,false);
    if (stereo::chase || !s.focused || !stereo::anchor.scene || stereo::anchor.serial != render::GetDisplay().shownSerial()) return lookStick.rest();
    if (hud.state == &CHUDGPSState::s_Instance) return lookStick.rest();
    // (the player's own stick turns the player)
    pad.rx = pad.ry = stick(0);
    steer.there = false;
    const auto* camera = CCameraManager::Get()->Main();
    const bool free = hud.state == &CHUDInactiveState::s_Instance || hud.state == &CHUDSoldierInactiveState::s_Instance;
    // (where the stick is locked or another cursor open the camera stays: nothing to wait for)
    if (!free || hud.flags & 0x1000 || script::CScriptManager::Get()->GetAnalogIsLocked(2,false)) { steer.there = steer.on; return lookStick.rest(); }
    // From one team to another the camera flies, which nobody sees here, and orders wait for it: a push on the stick ends that.
    if (hud.flags & 0x10) {
        lookStick.rest();
        if (camera->state == 3 || camera->state == 7) pad.rx = stick(Thumb::pushed(Thumb::most));
        return;
    }
    if (camera->state != 1) return lookStick.rest();
    const auto& flags = CameraInput().camFlags;
    const auto options = CInputMapManager::CameraSettings();
    const auto& picture = camera->GetWorldMatrix();
    const auto to = Normalize(TransformVector(s.head.Row(2)*-1,s.reference));
    Vec3 level = TransformVector(lookAlong(s.head),s.reference);
    float pitch = std::asin(std::clamp(to.y,-1.f,1.f));
    const bool zoom = camera->flags & 8u;
    const auto* scripts = script::CScriptManager::Get();
    const bool his = pad.buttons & kL1;
    const bool found = lessonLook.update(scripts->locksOn ? script::LessonLooks() : std::vector<Vec3>{},TransformPoint(s.head.Translation(),s.reference),to,his,dt);
    if (lessonLook.lent) pad.buttons |= kL1, SetPressuresFromButtons(pad);
    zoomLent = lessonLook.lent || (lent && !his && camera->GetZoom() > 1);
    if (steer.on) level = steer.way, pitch = 0;
    else if (found) {
        const Vec3 way = Normalize(lessonLook.at-picture.Translation());
        level = Normalize(Vec3{way.x,0,way.z}), pitch = std::asin(way.y);
    }
    // He looks up and down all the time, at his hands and at the ground before him: the camera goes with what is far off the horizon.
    else if (!zoom) pitch = std::copysign(std::max(0.f,std::abs(pitch)-.20f*std::clamp(1.6f-2.5f*std::abs(pitch),0.f,1.f)),pitch);
    if (std::abs(pitch) < .001f && !zoom) pitch = 0;
    const size_t view = size_t(camera->view);
    const LookStick::Camera now{camera->azimuth,camera->azimuthVel,camera->inclination,std::atan2(picture.m[0][2],picture.m[0][0]),
                                std::asin(std::clamp(picture.m[0][1],-1.f,1.f)),camera->azimuthAccel[view],camera->azimuthResist[view],
                                camera->defaultInclination[view],camera->minInclination,camera->maxInclination,camera->targInclinSpeed,zoom,
                                // (Input's map turns the sticks round by the player's options, before the camera has its own)
                                options.horizontal != bool(flags & 8u),options.vertical != bool(flags & 2u)};
    if (lookStick.update(now,std::atan2(level.z,level.x),pitch,dt)) pad.rx = stick(lookStick.x), pad.ry = stick(-lookStick.y);
    steer.there = steer.on && std::abs(lookStick.left) < .05f && std::abs(camera->azimuthVel) < .3f;
}
}
