// A mission's keyboard and mouse, and the pad's sticks beside them: the camera turns, the cursors lie where the pointer
// is, the orders are given, the radar and the menus take the pointer.
//   th_mouse_tests [--mission N] [--pictures DIR]
//   th_mouse_tests --vehicle DIR [--pictures DIR]   goes on from a profile kept by th_campaign_tests --keep, with a vehicle
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/HUDCursorVehicleMove.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadar.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/late_camera.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/utility/LocationStrings.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

std::filesystem::path g_Pictures;
int g_Shown;

void Show(const char *what) {
    HUDState *pState = g_HUDStateMachine->GetState();
    std::printf("%u %s, state %d: hud state %08x%s, use %d, camera %d %.3f %.3f\n", frame::Count(), what, static_cast<int>(State()), pState ? pState->GetStateName().crc : 0,
            g_HUDRadialMenu->_bEnabled ? " with a radial menu" : "", mission_mouse::GetUse(),
            static_cast<int>(g_CameraManager->GetViewedCameraID()), g_CameraManager->_CameraMain._Azimuth, g_CameraManager->_CameraMain._Inclination);
    if (!g_Pictures.empty()) {
        display::TakePicture(g_Pictures / (std::to_string(100 + g_Shown++) + "-" + what + ".png"));
        Frames(1);
    }
}

// The page with a hint stands beside the running game
bool Playing() {
    return State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_HINT;
}

bool Is(const char *state) {
    HUDState *pState = g_HUDStateMachine->GetState();
    return pState && pState->GetStateName() == CRC(state);
}

float Turned(float from, float to) {
    return std::remainder(to - from, 6.2831853f);
}

void Move(int x, int y, int frames) {
    for (int i = 0; i < frames; i++) {
        g_Input.kbm.mouseX += x;
        g_Input.kbm.mouseY += y;
        Frames(1);
    }
}

void Button(int button, int wait = 6) {
    g_Input.kbm.mouseButtons = 1u << button;
    Frames(2);
    g_Input.kbm.mouseButtons = 0;
    Frames(wait);
}

void Tap(int key, int wait = 6) {
    g_Input.kbm.setKey(key, true);
    Frames(2);
    g_Input.kbm.setKey(key, false);
    Frames(wait);
}

// How far the movement cursor's place is from the pointer, as a part of the picture's height
float BesidePointer() {
    const ZeroVector4 at = ZeroVideo::GetVideo()->CalcWorldToScreen(MovementCursor()._PresentLocationData._WorldPos);
    int width, height;
    display::TargetSize(width, height);
    float x, y;
    mission_mouse::GetPointer(x, y);
    return std::hypot(at.x - x * static_cast<float>(width), at.y - y * static_cast<float>(height)) / static_cast<float>(height);
}

// The camera a picture is shown with when the world moves under the step's by `moved`
struct Shown {
    ZeroVector3 eye, front, up;
};
Shown See(const ZeroMatrix &step, const float *moved) {
    const auto back = [moved](const ZeroVector3 &v) {
        return ZeroVector3(v.x * moved[0] + v.y * moved[4] + v.z * moved[8], v.x * moved[1] + v.y * moved[5] + v.z * moved[9],
                v.x * moved[2] + v.y * moved[6] + v.z * moved[10]);
    };
    return {back(ZeroVector3(step.posit___) - ZeroVector3(moved[3], moved[7], moved[11])), back(ZeroVector3(step.front___)),
            back(ZeroVector3(step.up___))};
}

float Apart(const Shown &a, const Shown &b) {
    return std::max(std::max((a.eye - b.eye).GetLength(), (a.front - b.front).GetLength()), (a.up - b.up).GetLength());
}

// The pictures have the mouse's newest motion, and the steps come to the same camera without a jump
void LateCamera() {
    const CameraMain &camera = g_CameraManager->_CameraMain;
    float moved[12];
    Frames(60);
    CHECK(!late_camera::GetMotion(1.0f, moved) && !late_camera::GetMotion(0.5f, moved));
    for (const auto &[x, y] : {std::pair{30, 0}, {0, 12}, {-30, -12}}) {
        const ZeroMatrix start = camera._WorldMat;
        // 1. It came after the step
        late_camera::SetFresh(x, y);
        CHECK(late_camera::GetMotion(1.0f, moved));
        const Shown first = See(start, moved);
        CHECK(late_camera::GetMotion(0.25f, moved) && Apart(See(start, moved), first) < 1e-4f);  // the older camera is the same
        late_camera::SetFresh(0, 0);
        // 2. A step has read it, its camera shows only the tilt yet
        g_Input.kbm.mouseX += x;
        g_Input.kbm.mouseY += y;
        Frame();
        CHECK(x ? late_camera::GetMotion(1.0f, moved) : !late_camera::GetMotion(1.0f, moved));
        const Shown second = x ? See(camera._WorldMat, moved) : Shown{camera._WorldMat.posit___, camera._WorldMat.front___, camera._WorldMat.up___};
        // 3. The next one shows all of it, and its pictures begin where it is not yet
        Frame();
        CHECK(!late_camera::GetMotion(1.0f, moved));
        const Shown third{camera._WorldMat.posit___, camera._WorldMat.front___, camera._WorldMat.up___};
        CHECK(!x || late_camera::GetMotion(0.5f, moved));
        std::printf("newest motion %d %d: %.4f and %.4f beside where the steps come to, %.4f from where they were\n", x, y,
                Apart(first, third), Apart(second, third), Apart({start.posit___, start.front___, start.up___}, third));
        CHECK(Apart(first, third) < 0.02f && Apart(second, third) < 0.02f);
        Frames(20);
    }
    // Not for the pad's camera
    late_camera::SetFresh(30, 0);
    g_CameraManager->SetMouseInput(false);
    CHECK(!late_camera::GetMotion(1.0f, moved));
    g_CameraManager->SetMouseInput(true);
    late_camera::SetFresh(0, 0);
    Frames(20);
}

// Beside a wall the picture turns by itself, and is soon done with it
void AutoLook() {
    CameraMain &camera = g_CameraManager->_CameraMain;
    const float rest = camera._Physics._PanOffset;
    camera._Physics._PanOffset = rest + 0.3f;
    Frames(6);
    std::printf("turned aside by 0.3: %.3f left after 0.2 s\n", camera._Physics._PanOffset - rest);
    CHECK(std::fabs(camera._Physics._PanOffset - rest) < 0.06f);
    camera._Physics._PanOffset = rest;
    Frames(2);
}

// The last step's picture, `fraction` of the way to it: the first matrix of what the mouse holds and the view it is seen in
bool InPicture(float fraction, fsw::gpu::Held::Kind kind, bool bHand, float (&view)[20], float (&held)[12]) {
    fsw::gpu::Device &device = fsw::gpu::Get();
    const fsw::gpu::Frame &frame = device.Shown();
    fsw::gpu::Bytes uniforms = frame.uniforms, vertices = frame.vertices;
    fsw::gpu::Hand hand;
    float moved[12];
    device.SetFraction(fraction);
    device.SetLate(late_camera::GetMotion(fraction, moved) ? moved : nullptr);
    device.SetHand(late_camera::GetHand(fraction, hand) && bHand ? &hand : nullptr);
    device.BlendInto(uniforms.data(), vertices.data());
    device.SetLate(nullptr);
    device.SetHand(nullptr);
    device.SetFraction(1.0f);
    const auto thing = std::ranges::find(frame.held, kind, &fsw::gpu::Held::kind);
    if (thing == frame.held.end())
        return false;
    std::memcpy(held, uniforms.data() + thing->at, sizeof held);
    for (const fsw::gpu::Moving &m : frame.moving)
        if (m.kind == fsw::gpu::Moving::View && m.main) {
            std::memcpy(view, uniforms.data() + m.at, sizeof view);
            if (view[12] != 0.0f || view[13] != 0.0f || view[14] != 0.0f)
                return true;
        }
    return false;
}

// The cursor's mesh is in every picture where the next step will put it
bool LateCursor() {
    fsw::gpu::Hand hand;
    if (!late_camera::GetHand(1.0f, hand) || !hand.follows) {
        std::printf("the pointer has no free ground: the cursor stays\n");
        return false;
    }
    bool bHeld = false;
    for (const auto &[x, y] : {std::pair{0, 0}, {5, 0}, {-4, 2}}) {
        float places[2][2][3], view[20], held[12];
        late_camera::SetFresh(x, y);
        for (int i = 0; i < 2; i++)
            for (const bool bHand : {false, true}) {
                CHECK(InPicture(i ? 1.0f : 0.3f, fsw::gpu::Held::Cursor, bHand, view, held));
                for (int r = 0; r < 3; r++)
                    places[bHand][i][r] = held[r * 4 + 3];
            }
        late_camera::SetFresh(0, 0);
        g_Input.kbm.mouseX += x;
        g_Input.kbm.mouseY += y;
        Frame();
        const ZeroVector3 at = MovementCursor()._PresentLocationData._WorldPos;
        const auto beside = [&](const float *place) { return (ZeroVector3(place[0], place[1], place[2]) - at).GetLength(); };
        const bool bFree = late_camera::GetHand(1.0f, hand) && hand.follows;
        std::printf("pointer %d %d on: cursor %.3f and %.3f m beside the next step's place, %.3f as the steps have it%s\n", x, y,
                beside(places[true][0]), beside(places[true][1]), beside(places[false][1]), bFree ? "" : ", which is no free ground");
        CHECK(!bFree || (beside(places[true][0]) < 0.1f && beside(places[true][1]) < 0.1f));
        bHeld |= bFree && x && beside(places[false][1]) > 0.1f;
        if (!bFree)
            break;
    }
    return bHeld;
}

// The aim is where the next step will have it
void LateAim() {
    float view[20], before[12], late[12], after[12];
    late_camera::SetFresh(12, -5);
    CHECK(InPicture(1.0f, fsw::gpu::Held::Aim, false, view, before) && InPicture(1.0f, fsw::gpu::Held::Aim, true, view, late));
    late_camera::SetFresh(0, 0);
    g_Input.kbm.mouseX += 12;
    g_Input.kbm.mouseY -= 5;
    Frame();
    CHECK(InPicture(1.0f, fsw::gpu::Held::Aim, false, view, after));
    float way = 0.0f, left = 0.0f;
    for (int i = 0; i < 12; i++)
        if (i % 4 != 3) {
            way = std::max(way, std::fabs(after[i] - before[i]));
            left = std::max(left, std::fabs(after[i] - late[i]));
        }
    std::printf("the aim's axes: %.5f from step to step, %.5f beside it in the picture before\n", way, left);
    CHECK(way > 1e-4f && left < way * 0.05f);
}

// At a window: the mouse turns the view while a sector is chosen, and in the pictures between the steps too
void Window() {
    CameraWindow &camera = g_CameraManager->_CameraWindow;
    camera.Activate(g_CameraManager->_CameraMain._WorldMat);
    if (!camera._bProcessUpdates)
        return;
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_WINDOW);
    Frames(3);
    CHECK(g_CameraManager->GetViewedCameraID() == CAMERA_ID_WINDOW);
    const float pan = camera._Pan;
    Move(10, 0, 5);
    std::printf("at a window: turned by %.3f\n", Turned(pan, camera._Pan));
    CHECK(std::fabs(Turned(pan, camera._Pan)) > 0.1f);
    Frames(3);
    const ZeroMatrix start = camera._WorldMat;
    float moved[12];
    CHECK(!late_camera::GetMotion(1.0f, moved));
    late_camera::SetFresh(20, 6);
    CHECK(late_camera::GetMotion(1.0f, moved));
    late_camera::SetFresh(0, 0);
    const Shown first = See(start, moved);
    g_Input.kbm.mouseX += 20;
    g_Input.kbm.mouseY += 6;
    Frame();
    const Shown second{camera._WorldMat.posit___, camera._WorldMat.front___, camera._WorldMat.up___};
    CHECK(!late_camera::GetMotion(1.0f, moved) && late_camera::GetMotion(0.5f, moved));
    std::printf("at a window: %.4f beside where the next step comes to\n", Apart(first, second));
    CHECK(Apart(first, second) < 0.02f);
    camera.Deactivate();
    g_CameraManager->SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_MAIN);
    Frames(3);
}

}  // namespace

// To the place on the picture, 0..1
void PointTo(float x, float y) {
    for (int i = 0; i < 40; i++) {
        float atX, atY;
        mission_mouse::GetPointer(atX, atY);
        const float wayX = (x - atX) * 640.0f, wayY = (y - atY) * 480.0f;
        if (std::hypot(wayX, wayY) < 3.0f)
            break;
        Move(static_cast<int>(std::clamp(wayX, -20.0f, 20.0f)), static_cast<int>(std::clamp(wayY, -20.0f, 20.0f)), 1);
    }
    Frames(2);
}

// The squad's vehicle, taken over on the radar with the pointer: its cursor, a way to drive, the sector, the aim
void Vehicle() {
    CFactionManager &factions = CFactionManager::Get();
    CCore *pCore = nullptr;
    for (const CRC group : {factions.GetLocalAlpha(), factions.GetLocalBravo(), factions.GetLocalCharlie(), factions.GetLocalDelta()})
        if (!pCore && group != CRC(0) && (pCore = HUDFacade::FindUserVehicle(group)) && !HUDUtil::IsVehicleControllable(pCore))
            pCore = nullptr;
    CHECK(pCore);
    if (!pCore)
        return;
    g_Input.kbm.hasMousePosition = true;
    g_Input.kbm.mouseX = g_Input.kbm.mouseY = 5000;
    Frames(5);
    Move(2, 0, 3);
    if (CHUDCmd::Get().GetViewedCore() != pCore) {
        g_Input.kbm.setKey(SDL_SCANCODE_TAB, true);
        Frames(40);
        Show("vehicle-radar");
        int width, height;
        display::TargetSize(width, height);
        for (int i = 0; i < g_HUDRadar->_buttonCount; i++) {
            const HUDRadar::RadarButton &button = g_HUDRadar->_buttonList[i];
            std::printf("button %d type %d: %.1f %.1f to %.1f %.1f\n", i, static_cast<int>(button._type), button._min.x, button._min.y,
                    button._max.x, button._max.y);
            if (button._pCore != pCore)
                continue;
            const float wide = static_cast<float>(width) / static_cast<float>(height) * 0.75f;
            PointTo(((button._min.x + button._max.x) / 1280.0f - 0.5f) / wide + 0.5f, (button._min.y + button._max.y) / 960.0f);
            Show("vehicle-radar-pointer");
            Button(SDL_BUTTON_LEFT, 10);
            break;
        }
        g_Input.kbm.setKey(SDL_SCANCODE_TAB, false);
        Frames(60);
    }
    Show("vehicle");
    CHECK(CHUDCmd::Get().GetViewedCore() == pCore && Is("HUDStateVehicleInactive"));
    CHECK(mission_mouse::GetUse() == mission_mouse::CAPTURED);
    float azimuth = g_CameraManager->GetViewedCamera()->_WorldMat.front___.x;
    Move(10, 0, 20);
    Frames(5);
    CHECK(std::fabs(g_CameraManager->GetViewedCamera()->_WorldMat.front___.x - azimuth) > 0.01f);
    Show("vehicle-turned");

    Button(SDL_BUTTON_RIGHT, 12);
    Show("vehicle-cursor");
    HUDCursorVehicleMove &cursor = *g_HUDCursorVehicleMove;
    CHECK(Is("HUDStateVehicleMove") && cursor.IsActive() && mission_mouse::GetUse() == mission_mouse::POINTER);
    int close = 0;
    for (const auto &[x, y] : {std::pair{0.4f, 0.5f}, {0.6f, 0.55f}, {0.5f, 0.65f}, {0.5f, 0.45f}}) {
        PointTo(x, y);
        Frames(20);
        int width, height;
        display::TargetSize(width, height);
        const ZeroVector3 pos = cursor._PresentLocationData._WorldPos;
        const ZeroVector4 at = ZeroVideo::GetVideo()->CalcWorldToScreen(pos);
        const float beside = std::hypot(at.x - x * static_cast<float>(width), at.y - y * static_cast<float>(height)) / static_cast<float>(height);
        std::printf("vehicle cursor at %.2f %.2f %.2f, %.3f of the height beside the pointer\n", pos.x, pos.y, pos.z, beside);
        close += beside < 0.12f;
        Show("vehicle-cursor-at");
    }
    CHECK(close >= 2);
    const ZeroVector3 before = pCore->_pActor->GetWorldPos(), goal = cursor._PresentLocationData._WorldPos;
    Button(SDL_BUTTON_LEFT, 10);
    CHECK(!cursor.IsActive());
    Frames(300);
    const ZeroVector3 after = pCore->_pActor->GetWorldPos();
    std::printf("vehicle ordered %.1f m away, %.1f m gone, %.1f m left\n", (goal - before).GetLength(), (after - before).GetLength(), (goal - after).GetLength());
    CHECK((after - before).GetLength() > 1.0f);
    Show("vehicle-moved");

    Button(SDL_BUTTON_LEFT, 8);
    Show("vehicle-targeting");
    if (g_HUDRadialMenu->_bEnabled)
        Button(SDL_BUTTON_LEFT, 8);
    Show("vehicle-sector");
    CHECK(Is("HUDStateVehicleTarget"));
    Move(10, 0, 10);
    Show("vehicle-sector-turned");
    Tap(SDL_SCANCODE_SPACE);
    CHECK(Is("HUDStateVehicleInactive"));
    g_Input.kbm.setKey(SDL_SCANCODE_E, true);
    Frames(40);
    CHECK(Is("HUDStateVehiclePrecision"));
    const ZeroVector3 aim = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___;
    Move(10, 0, 10);
    Frames(5);
    CHECK(aim.Dot(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___) < 0.9999f);
    Show("vehicle-aim");
    g_Input.kbm.setKey(SDL_SCANCODE_E, false);
    Frames(30);
    CHECK(Is("HUDStateVehicleInactive"));
}

int main(int argc, char **argv) {
    int mission = 5;
    std::filesystem::path kept;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--mission"))
            mission = std::atoi(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--pictures"))
            g_Pictures = argv[i + 1];
        else if (!std::strcmp(argv[i], "--vehicle"))
            kept = argv[i + 1];
    }
    SDL_setenv("SUBFRAMES", "2:0-0", 0);  // pictures between the steps
    Install();
    const std::filesystem::path user = NewUserFolder();
    if (!kept.empty())
        std::filesystem::copy(kept, user, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
    CHECK(Start(user, g_Pictures.empty() ? g_Pictures : g_Pictures / "x"));
    if (kept.empty())
        CHECK(ChooseMission(mission));
    CHECK(Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    if (failures)
        End(failures, user);
    for (int i = 0; i < 3000 && CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE); i++)
        Frame();
    for (int i = 0; i < 90; i++)
        Frame();
    if (!kept.empty()) {
        Vehicle();
        End(failures, user);
    }
    CameraMain &camera = g_CameraManager->_CameraMain;

    // The sticks
    Show("start");
    float azimuth = camera._Azimuth, tilt = camera._Inclination;
    g_Pad.rightX = 32767;
    for (int i = 0; i < 30; i++)
        Frame();
    g_Pad = {};
    std::printf("right stick, one second: %.3f\n", Turned(azimuth, camera._Azimuth));
    CHECK(std::fabs(Turned(azimuth, camera._Azimuth)) > 0.5f);
    CHECK(!g_CameraManager->IsMouseInput() && mission_mouse::GetUse() == mission_mouse::NONE);
    for (int i = 0; i < 30; i++)
        Frame();

    // The mouse turns the camera, by its way and not by the time
    g_Input.kbm.hasMousePosition = true;
    g_Input.kbm.mouseX = g_Input.kbm.mouseY = 5000;
    Frames(5);
    float way[2];
    for (int pass = 0; pass < 2; pass++) {
        azimuth = camera._Azimuth;
        tilt = camera._Inclination;
        pass ? Move(5, 1, 40) : Move(20, 4, 10);
        Frames(10);
        way[pass] = Turned(azimuth, camera._Azimuth);
        std::printf("mouse, 200 to the right and 40 down: %.3f and %.3f\n", way[pass], camera._Inclination - tilt);
    }
    CHECK(std::fabs(way[0]) > 0.5f && std::fabs(way[0] - way[1]) < 0.02f);
    CHECK(g_CameraManager->IsMouseInput() && mission_mouse::GetUse() == mission_mouse::CAPTURED);
    Show("turned");

    LateCamera();
    AutoLook();

    // The cursor lies where the pointer is
    Button(SDL_BUTTON_RIGHT, 12);
    Show("cursor");
    CHECK(Is("HUDStateTeamMovementCursor") && MovementCursor()._State != CMovementCursor::INACTIVE_ACTST);
    CHECK(mission_mouse::GetUse() == mission_mouse::POINTER);
    azimuth = camera._Azimuth;
    int close = 0, held = 0;
    for (const auto &[x, y] : {std::pair{12, 3}, {-24, 2}, {-6, 2}, {12, 4}}) {
        Move(x, y, 10);
        Frames(15);
        const float beside = BesidePointer();
        const ZeroVector3 at = MovementCursor()._PresentLocationData._WorldPos;
        std::printf("cursor at %.2f %.2f %.2f, %.3f of the height beside the pointer\n", at.x, at.y, at.z, beside);
        close += beside < 0.12f;
        held += LateCursor();
        Show("cursor-at");
    }
    CHECK(held > 0);
    CHECK(close >= 2);  // the others lie behind something that stands in the pointer's way
    CHECK(std::fabs(Turned(azimuth, camera._Azimuth)) < 0.02f);
    Show("cursor-moved");
    Move(200, 0, 12);  // to the picture's right edge
    Frames(20);
    std::printf("at the edge: %.3f\n", Turned(azimuth, camera._Azimuth));
    CHECK(std::fabs(Turned(azimuth, camera._Azimuth)) > 0.2f);
    Move(-80, 0, 12);
    Frames(20);

    // An order to move
    CAITeam *pTeam = g_HUD->GetTeam();
    const ZeroVector3 before = pTeam->GetLeader()->GetFeetPos(), goal = MovementCursor()._PresentLocationData._WorldPos;
    Button(SDL_BUTTON_LEFT, 10);
    Show("order");
    if (g_HUDRadialMenu->_bEnabled) {
        Tap(SDL_SCANCODE_W);
        Button(SDL_BUTTON_LEFT, 10);
    }
    Frames(240);
    const ZeroVector3 after = pTeam->GetLeader()->GetFeetPos();
    std::printf("ordered %.1f m away, %.1f m gone, %.1f m left\n", (goal - before).GetLength(), (after - before).GetLength(), (goal - after).GetLength());
    CHECK((after - before).GetLength() > 1.0f);
    CHECK(MovementCursor()._State == CMovementCursor::INACTIVE_ACTST);
    Show("moved");

    // A sector of fire: the menu by a flick of the mouse
    Button(SDL_BUTTON_LEFT, 8);
    Show("targeting");
    if (g_HUDRadialMenu->_bEnabled) {
        azimuth = camera._Azimuth;
        Move(0, -10, 5);
        CHECK(std::fabs(Turned(azimuth, camera._Azimuth)) < 0.02f);
        Show("targeting-flick");
        Button(SDL_BUTTON_LEFT, 8);
    }
    Show("sector");
    CHECK(Is("HUDStateTeamTargetSector"));
    azimuth = camera._Azimuth;
    Move(10, 0, 10);
    CHECK(std::fabs(Turned(azimuth, camera._Azimuth)) > 0.2f);
    Show("sector-turned");
    Window();
    Tap(SDL_SCANCODE_SPACE);
    CHECK(Is("HUDStateTeamInactive"));

    // The aim, while the key is held
    g_Input.kbm.setKey(SDL_SCANCODE_E, true);
    Frames(40);
    Show("precision");
    CHECK(Is("HUDStatePrecision"));
    const ZeroVector3 aim = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___;
    Move(10, 0, 10);
    Frames(5);
    const ZeroVector3 aimed = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___;
    std::printf("aim turned by %.3f\n", std::acos(std::min(1.0f, aim.Dot(aimed))));
    CHECK(aim.Dot(aimed) < 0.9999f);
    LateAim();
    Show("precision-moved");
    g_Input.kbm.setKey(SDL_SCANCODE_E, false);
    Frames(30);
    CHECK(Is("HUDStateTeamInactive"));

    // Grenades
    Tap(SDL_SCANCODE_F, 30);
    Show("grenade");
    if (Is("HUDStateGrenade")) {
        Move(10, 0, 10);
        Frames(5);
        Show("grenade-aside");
        Move(0, -10, 10);
        Frames(5);
        Show("grenade-farther");
        Tap(SDL_SCANCODE_SPACE);
    }
    CHECK(Is("HUDStateTeamInactive"));

    // The team's soldiers, the zoom, the radar
    for (int key : {SDL_SCANCODE_D, SDL_SCANCODE_S, SDL_SCANCODE_A, SDL_SCANCODE_W}) {
        CCore *pBefore = CHUDCmd::Get().GetViewedCore();
        Tap(key, 30);
        std::printf("key %d: %s\n", key, CHUDCmd::Get().GetViewedCore() != pBefore ? "another man" : "the same man");
    }
    g_Input.kbm.wheel += 1;
    Frames(20);
    Show("zoomed");
    g_Input.kbm.wheel -= 1;
    Frames(20);
    g_Input.kbm.setKey(SDL_SCANCODE_TAB, true);
    Frames(40);
    Show("radar");
    CHECK(g_HUDRadar->_bVisible && mission_mouse::GetUse() == mission_mouse::POINTER);
    Move(5, 5, 10);
    Show("radar-pointer");
    g_Input.kbm.setKey(SDL_SCANCODE_TAB, false);
    Frames(40);
    CHECK(!g_HUDRadar->_bVisible);

    // "Previous" at the first man to come back stays with him, "next" at the last one too
    HUDRadar &radar = *g_HUDRadar;
    for (int i = 0; i < 3; i++)
        radar._spawnCharacterList.Append(CSpawnMapCharacter());
    radar._bBlockSpawn = false;
    radar._curCharacterSel = 0;
    for (const auto &[dir, want] : {std::pair(-1, 0), {1, 1}, {1, 2}, {1, 2}, {-1, 1}}) {
        radar._selectCharacterTimer = 0.0f;
        radar.SelectSpawnCharacter(dir);
        CHECK(radar._curCharacterSel == want);
    }
    radar._spawnCharacterList.RemoveAll();
    radar._selectCharacterTimer = 0.0f;

    // Pause and back
    Tap(SDL_SCANCODE_ESCAPE, 40);
    Show("pause");
    CHECK(State() == NETSTATE_SINGLEPLAYERPAUSEMENU && mission_mouse::GetUse() == mission_mouse::NONE);
    // The port's DISPLAY page over a mission: the language stays
    Tap(SDL_SCANCODE_RIGHT, 10);
    Tap(SDL_SCANCODE_RETURN, 40);
    Show("options");
    CHECK(State() == NETSTATE_OPTIONS);
    Tap(SDL_SCANCODE_RIGHT, 10);
    Tap(SDL_SCANCODE_DOWN, 10);
    Tap(SDL_SCANCODE_RETURN, 40);
    CHECK(State() == NETSTATE_VIDEOOPTIONSRESOLUTION);
    for (int k = 0; k < 4; k++)
        Tap(SDL_SCANCODE_DOWN, 10);
    Tap(SDL_SCANCODE_RIGHT, 10);
    CHECK(LocationCurrLanguage() == LANGUAGE_ENGLISH);
    Show("display");
    Tap(SDL_SCANCODE_ESCAPE, 40);
    CHECK(State() == NETSTATE_OPTIONS);
    Tap(SDL_SCANCODE_ESCAPE, 40);
    CHECK(State() == NETSTATE_SINGLEPLAYERPAUSEMENU);
    Tap(SDL_SCANCODE_ESCAPE, 40);
    CHECK(Playing());
    for (int i = 0; i < 300 && !g_HUD->GetTeam()->IsIdleDeep(); i++)  // refused while one of them makes a gesture
        Frames(1);
    CHECK(g_HUD->GetTeam()->IsIdleDeep());
    Tap(SDL_SCANCODE_LCTRL);
    for (int i = 0; i < 150 && Playing(); i++)  // the leader takes out his device
        Frames(1);
    Frames(30);
    Show("reports");
    CHECK(!Playing());

    // Its map
    const CHUDGPS &map = g_HUD->GetTeam()->GetRoot()->_pHUDTeamData->_GPS;
    g_Input.kbm.wheel += 4;
    Frames(60);
    Show("map-nearer");
    CHECK(map._ZoomLevel > 0.35f && State() == NETSTATE_REPORTING);
    ZeroVector2 place = map._CamPosOffset;
    g_Input.kbm.mouseButtons = 1u << SDL_BUTTON_MIDDLE;
    Frames(2);
    Move(10, 10, 12);
    g_Input.kbm.mouseButtons = 0;
    Frames(40);
    Show("map-dragged");
    std::printf("map dragged by %.4f %.4f\n", map._CamPosOffset.x - place.x, map._CamPosOffset.y - place.y);
    CHECK(std::fabs(map._CamPosOffset.x - place.x) > 0.01f && std::fabs(map._CamPosOffset.y - place.y) > 0.01f);
    place = map._CamPosOffset;
    g_Input.kbm.setKey(SDL_SCANCODE_D, true);
    Frames(8);
    g_Input.kbm.setKey(SDL_SCANCODE_D, false);
    Frames(40);
    Show("map-key");
    CHECK(std::fabs(map._CamPosOffset.x - place.x) > 0.01f);
    g_Input.kbm.wheel -= 4;
    Frames(90);
    CHECK(map._ZoomLevel < 0.05f);
    Tap(SDL_SCANCODE_ESCAPE, 40);
    CHECK(Playing());

    // The pad again
    g_Input.pad[0].connected = true;
    g_Input.pad[0].buttons = fsw::input::kCircle;
    Frames(3);
    g_Input.pad[0].buttons = 0;
    Frames(40);
    CHECK(mission_mouse::GetUse() == mission_mouse::NONE);
    Show("pad");
    End(failures, user);
}
