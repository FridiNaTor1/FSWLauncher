#include "game/kbm_input.h"
#include "game/players.h"

#include <algorithm>
#include <cmath>

#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/kbm_bindings.h"
#include "main/settings.h"
#include "script/script_manager.h"
#include "main/mission_handler.h"
#include "render/stereo.h"
#include "render/frame_layout.h"
#include "scene/viewport.h"
#include "ui/ui_kbm.h"

namespace fsw::game::kbm {
namespace {

bool gMissionHud = false;
bool gTouch = false;
bool gSending = false;
LookStep gLook;

bool RawDown(const input::KbmState& s, int key) {
    if (key < 0) return false;
    if (key < 512) return s.key(key);
    if (key >= kMouseBase + 1 && key < kMouseBase + 32 && key < kWheelUp) return (s.mouseButtons >> (key - kMouseBase)) & 1;
    return false;
}

int Clamp16384(int v) { return std::clamp(v, 0, 16383); }

int NormalizePointer(int32_t pixel, int extent) {
    return Clamp16384(int(int64_t(std::clamp(pixel, 0, extent)) * 16384 / extent));
}

}  // namespace

const EdgeConfig& Edge() {
    static const EdgeConfig c;
    return c;
}

bool KeyDown(const input::KbmState& now, const input::KbmState& prev, int key) {
    if (key == kWheelUp) return now.wheel > prev.wheel;
    if (key == kWheelDown) return now.wheel < prev.wheel;
    return RawDown(now, key);
}

bool CommandDown(const Bindings& b, int command, const input::KbmState& now, const input::KbmState& prev) {
    for (int k : b.keys[size_t(command)])
        if (KeyDown(now, prev, k)) return true;
    return false;
}

void MapToPad(PlayerInput& p, const Bindings& b, const input::KbmState& now, int viewW, int viewH,
              input::PadState& pad) {
    using namespace input;
    const bool clicked = (now.mouseButtons & ~p.prev.mouseButtons) != 0;
    if (!p.have) {
        p.prev = now;
        p.have = true;
        p.pointerMoved = false;
        p.escapeFromMenu = now.key(41);
        p.actionFromMenu = CommandDown(b, kActionButton, now, now);
        p.cursorFromMenu = CommandDown(b, kMovementCursor, now, now);
    }
    const KbmState& prev = p.prev;
    const bool keyboard = KeyboardPointer();
    p.lookMode = keyboard && !PointerState();
    auto down = [&](int c) { return CommandDown(b, c, now, prev); };
    uint16_t bits = 0;
    // ACTION is the PS2's Cross in every HUD state; the team state's own PC meaning (the target cursor) is
    // CHUDInactiveState's. FACING is the PC's HUD command 8, the PS2's R3 (CHUDTeamState::DefaultHandleButton: the
    // reorient). With the movement cursor open it is the PS2's L3, the facing at the destination, which the PC release
    // has no key for: the pointer then says where the men look (CMovementCursor::UpdatePointer).
    if (!down(kActionButton)) p.actionFromMenu = false;
    else if (!p.actionFromMenu) bits |= kCross;
    if (down(kFacing))
        bits |= keyboard && CHUDCmd::Get()->State() == &CHUDMoveCursorState::s_Instance ? kL3 : kR3;
    if (down(kSoldierView)) bits |= kR1; // CHUDTeamState 0x1f9ce8, release returns to team view
    if (down(kCancel)) bits |= kCircle;
    if (down(kSwitchTeams)) bits |= kTriangle;
    if (down(kSelectTL)) bits |= kUp;
    if (down(kSelectG)) bits |= kDown;
    if (down(kSelectAR)) bits |= kLeft;
    if (down(kSelectR)) bits |= kRight;
    if (down(kGps)) bits |= kR2;
    if (down(kReporting)) bits |= kL2;
    // BaseHandleButton 16 / 17: zoom on / off; 15 held: the zoom while held (and its release ends the latch too)
    if (down(kZoomIn)) p.zoomLatch = true;
    if (down(kZoomOut)) p.zoomLatch = false;
    const bool zoomHeld = down(kZoom);
    if (!zoomHeld && CommandDown(b, kZoom, prev, prev)) p.zoomLatch = false;
    if (zoomHeld || p.zoomLatch) bits |= kL1;
    if (!now.key(41)) p.escapeFromMenu = false;
    if (now.key(41) && !p.escapeFromMenu) bits |= kStart;  // Escape: the PC's HUD command 5 (Start), not rebindable
    // the held MOVE_* keys (BaseHandleButton 24..27 count presses minus releases)
    p.moveH = (down(kMoveRight) ? 1 : 0) - (down(kMoveLeft) ? 1 : 0);
    p.moveV = (down(kMoveDown) ? 1 : 0) - (down(kMoveUp) ? 1 : 0);
    // the held SELECT_* keys as CHUDGPSState::HandleButton 0x10305460 counts them (1 TL y + 1, 2 G y - 1, 3 AR x - 1,
    // 4 R x + 1)
    p.gpsX = (down(kSelectR) ? 1 : 0) - (down(kSelectAR) ? 1 : 0);
    p.gpsY = (down(kSelectTL) ? 1 : 0) - (down(kSelectG) ? 1 : 0);
    // TAKE_COVER and the grenade / indirect commands: the PC's own HUD ids 18..22, edges for CHUDCmd::Update
    // A lockstep wait can poll several times before the next HUD tick consumes these edges.
    if (!keyboard) p.pcDown = p.pcUp = 0;
    for (int c = kTakeCover, id = 18; id <= 22; c = c == kTakeCover ? kFragGrenade : c + 1, ++id) {
        const bool was = CommandDown(b, c, prev, prev), is = down(c);
        if (is && !was) p.pcDown |= 1u << (id - 18);
        if (was && !is) p.pcUp |= 1u << (id - 18);
    }
    // Captured mouse: the motion is the camera's (the window layer reports relative motion as a running position).
    if (!p.lookMode) p.lookX = p.lookY = 0;
    if (keyboard) {
        p.pointerViewWidth = viewW;
        p.pointerViewHeight = viewH;
        if (now.hasMousePosition && prev.hasMousePosition) {
            auto delta = [](int a, int b) { return int(std::clamp<int64_t>(int64_t(a) - b, -32768, 32767)); };
            const int dx = delta(now.mouseX, prev.mouseX), dy = delta(now.mouseY, prev.mouseY);
            if (p.lookMode) {
                // Several VBlanks can pass during a LAN frame wait. Input::Query consumes
                // all motion since the last game tick, once.
                p.lookX = std::clamp(p.lookX + dx, -32768, 32767);
                p.lookY = std::clamp(p.lookY + dy, -32768, 32767);
            } else if (viewW > 0 && viewH > 0) {
                // DirectInput 0x10454e00 -> 0x10454ca0: scale the count delta in pixels, then
                // clamp and convert to 14-bit pointer coordinates. Round back to the nearest
                // pixel before the next step so a stationary axis never drifts.
                const int gain = 64 + 192 * std::min(b.cursorSensitivity, 255) / 256;
                auto move = [gain](int pos, int counts, int extent) {
                    if (!counts) return pos;
                    const int pixel = int((int64_t(pos) * extent + 8192) / 16384);
                    return NormalizePointer(std::clamp(pixel + counts * gain / 192, 0, extent - 1), extent);
                };
                p.pointerX = move(p.pointerX, dx, viewW);
                p.pointerY = move(p.pointerY, dy, viewH);
                p.pointerMoved |= dx != 0 || dy != 0;
            }
        }
    } else if (!gTouch) {
        // The first absolute position can also arrive with a stationary click.
        const bool resized = viewW != p.pointerViewWidth || viewH != p.pointerViewHeight;
        if (viewW > 0 && viewH > 0 &&
            ((now.hasMousePosition && (clicked || !prev.hasMousePosition || resized)) ||
             now.mouseX != prev.mouseX || now.mouseY != prev.mouseY)) {
            p.pointerX = NormalizePointer(now.mouseX, viewW);
            p.pointerY = NormalizePointer(now.mouseY, viewH);
            p.pointerMoved = true;
            p.pointerViewWidth = viewW;
            p.pointerViewHeight = viewH;
        }
    }
    // TouchPointer supplies its own MOVEMENT_CURSOR edges.
    if (!gTouch) {
        if (!down(kMovementCursor)) p.cursorFromMenu = false;
        const bool cursorHeld = down(kMovementCursor) && !p.cursorFromMenu;
        p.movementCursorReleased = (keyboard && p.movementCursorReleased) || (p.movementCursorHeld && !cursorHeld);
        p.movementCursorHeld = cursorHeld;
    }
    pad.buttons |= bits;
    pad.connected = true;
    SetPressuresFromButtons(pad);
    p.prev = now;
}

std::optional<scene::Vec3> PointerDirection(const PlayerInput& p, const ZeroCamera& camera,
                                            const render::FrameLayout& layout) {
    if (!p.pointerMoved || layout.outW <= 0 || layout.outH <= 0) return std::nullopt;
    const float x = float(p.pointerX) * float(layout.outW) / 16384.0f;
    const float y = float(p.pointerY) * float(layout.outH) / 16384.0f;
    if (y < layout.rectY || y >= layout.rectY + layout.rectH) return std::nullopt;

    // Invert the scene projection in frame coordinates. Wide output exposes more of the same projection.
    scene::ViewportState viewport;
    scene::XbSetCamera(&viewport, camera.View(camera.farZ));
    const scene::Mat4& proj = viewport.proj;
    const float side = ((x - layout.centreX) / layout.scaleX + 2048.0f - proj.m[2][0]) / proj.m[0][0];
    const float up = ((y - layout.centreY) / layout.scaleY + 2048.0f - proj.m[2][1]) / proj.m[1][1];
    return scene::Normalize(scene::TransformVector({1.0f, up, side}, camera.local));
}

int EdgeScroll(PlayerInput& p, CMainCamera& cam, float dt, int cursorSensitivity) {
    const EdgeConfig& e = Edge();
    // the arrow keys move the pointer (DAT_106de12c = 64: the slowest step)
    if (p.moveH != 0 || p.moveV != 0) {
        constexpr int kMinStep = 64;
        int step = (0x100 - kMinStep) * cursorSensitivity;
        step = ((((step + ((step >> 31) & 0xff)) >> 8) + kMinStep) * 4) / 3;
        int n = int(e.pointerSpeed * dt * 150.0f);
        if (n < 1) n = 1;
        const int dx = p.moveH * n * step * 0x10, dy = p.moveV * n * step * 0x15;
        p.pointerX = Clamp16384(p.pointerX + ((dx + ((dx >> 31) & 0xff)) >> 8));
        p.pointerY = Clamp16384(p.pointerY + ((dy + ((dy >> 31) & 0xff)) >> 8));
        p.pointerMoved = true;
    }
    if (!p.pointerMoved) return 1;
    const float x = float(p.pointerX) * 6.1035156e-05f, y = float(p.pointerY) * 6.1035156e-05f;
    const float zoom = ((cam.flags >> 3) & 1) ? e.zoomFactor : 1.0f;
    const float sa = e.speedAzimuth * zoom * 0.7f, si = e.speedIncl * zoom * 0.7f;
    int shape = 1;
    if (x < e.edgeX) {
        cam.azimuth += ((x - e.edgeX) / e.edgeX) * sa * dt;
        CFCamMisc::RenormAng(&cam.azimuth);
        shape = 6;
    } else if (1.0f - e.edgeX < x) {
        cam.azimuth += ((x - (1.0f - e.edgeX)) / e.edgeX) * sa * dt;
        CFCamMisc::RenormAng(&cam.azimuth);
        shape = 4;
    }
    float incl = cam.inclination;
    bool moved = false;
    if (y < e.edgeY) {
        incl -= ((y - e.edgeY) / e.edgeY) * si * dt;
        moved = true;
        if (shape == 1) shape = 3;
    } else if (1.0f - e.edgeY < y) {
        incl -= ((y - (1.0f - e.edgeY)) / e.edgeY) * si * dt;
        moved = true;
        if (shape == 1) shape = 5;
    }
    if (moved) cam.inclination = std::clamp(incl, cam.minInclination, cam.maxInclination);
    return shape;
}

std::optional<std::array<float, 2>> PointAt(const scene::Vec3& world, const ZeroCamera& camera,
                                            const render::FrameLayout& layout) {
    const scene::Vec3 d = world - camera.local.Translation();
    const float ahead = scene::Dot(d, camera.local.Row(0));
    if (ahead < 0.1f) return std::nullopt;
    scene::ViewportState viewport;
    scene::XbSetCamera(&viewport, camera.View(camera.farZ));
    const scene::Mat4& proj = viewport.proj;
    const float up = scene::Dot(d, camera.local.Row(1)) / ahead, side = scene::Dot(d, camera.local.Row(2)) / ahead;
    return std::array<float, 2>{(side * proj.m[0][0] + proj.m[2][0] - 2048.0f) * layout.scaleX + layout.centreX,
                                (up * proj.m[1][1] + proj.m[2][1] - 2048.0f) * layout.scaleY + layout.centreY};
}

PlayerInput& Player(int player) {
    static PlayerInput p[2];
    return p[player <= 0 ? 0 : 1];
}

void SetMissionHud(bool on) {
    if (on && !gMissionHud) Player(0) = PlayerInput{};  // a new mission (or back from the pause menu): fresh state
    gMissionHud = on;
}
bool MissionHud() { return gMissionHud; }
bool KeyboardPointer() {
    return (!coop::Split() || coop::Index() == 0) && gMissionHud && !gTouch &&
           ui::kbm::LastDevice() == ui::kbm::Device::Keyboard;
}
bool MouseCamera() {
    return (!coop::Split() || coop::Index() == 0) && !gTouch && !stereo::enabled && !MissionHandler::PlayingReplay() &&
           ui::kbm::LastDevice() == ui::kbm::Device::Keyboard;
}
bool SendingAxes() { return gSending; }
const LookStep& Look() { return gLook; }
bool UsingPointer() { return KeyboardPointer() || ((!coop::Split() || coop::Index() == 0) && gMissionHud && gTouch); }
void SetTouch(bool on) { gTouch = on; }
bool Touch() { return gTouch; }

void TouchPointer(bool held, float x, float y, int viewW, int viewH, bool release) {
    PlayerInput& p = Player(0);
    p.movementCursorReleased = release;
    p.movementCursorHeld = false;
    if (!held || viewW <= 0 || viewH <= 0) {
        p.pointerMoved = false;
        return;
    }
    p.pointerX = NormalizePointer(int32_t(x), viewW);
    p.pointerY = NormalizePointer(int32_t(y), viewH);
    p.pointerViewWidth = viewW;
    p.pointerViewHeight = viewH;
    p.pointerMoved = true;
}

bool PointerState() {
    const CHUDCmd* h = CHUDCmd::Get();
    if (!h->State()) return false;
    if (h->State() == &CHUDMoveCursorState::s_Instance) return true;
    return h->State() == &CHUDGrenadeState::s_Instance && (h->flags & 0x2000);
}

void CentrePointer() {
    PlayerInput& p = Player(0);
    p.pointerX = p.pointerY = 8192;
    p.pointerMoved = true;  // (DAT_106de168 = -1: the cursor picks under the pointer at once)
}

// The PC's camera axes from the mouse (CInputMapManager::Update 0x1032f1f0): the tick's mouse counts (the DirectInput
// poll FUN_10454e00 sums lX / lY into DAT_10a23844 / 48, Input::Query hands them over and clears them), each
// replaced by 450 (DAT_106df088) x dt, truncated, while its arrow keys are held (right / down add, left / up
// subtract), kept as shorts; CameraHData / CameraVData negate them (FUN_1032de60), FUN_1032de80 scales them by the
// camera sensitivity (CSettings +0x248, 0xc0 from DefaultControlsMenu 0x101a14f0):
// (((256 - 64) x s / 256 + 64) x v) / 256, both divisions truncating; FUN_1032ef20 sends each as v x 0.0091552455
// (MAxisMove) to the camera: CMainCamera::HandleAxes 0x101ffe50 (HandlePcAxes).
// The mouse keeps the fraction the second division drops: it costs a slow drag of one count a frame the whole
// motion, and more the higher the PC's frame rate.
constexpr float kAxisScale = 0.0091552455f;
float PcMouseScale(int v, int sensitivity) { return float((0x100 - 64) * sensitivity / 256 + 64) * float(v) / 256.0f; }
int PcAxisScale(int v, int sensitivity) {
    int s = (0x100 - 64) * sensitivity;
    s = (s + ((s >> 31) & 0xff)) >> 8;
    const int r = (s + 64) * v;
    return (r + ((r >> 31) & 0xff)) >> 8;
}
int PcAxisInvert(int v) { return v == -0x8000 ? 0x7fff : -v; }

bool MouseInvertY() {
    const auto& b = PlayerBindings();
    const CSettings* st = CSettings::Get();
    return b.mouseInvertY < 0 ? st && st->cameraV : b.mouseInvertY != 0;
}

// The camera axes the counts make
void MouseAxes(int countsX, int countsY, float* x, float* y) {
    const auto& b = PlayerBindings();
    const CSettings* st = CSettings::Get();
    *x = kAxisScale * PcMouseScale(st && st->cameraH ? -countsX : countsX, b.cameraSensitivity);
    *y = kAxisScale * PcMouseScale(MouseInvertY() ? -countsY : countsY, b.cameraSensitivity);
}

void PendingLook(int countsX, int countsY, float* turn, float* tilt) {
    const PlayerInput& p = Player(0);
    *turn = *tilt = 0;
    if (!MouseLooks()) return;
    float x, y;
    MouseAxes(p.lookX + countsX, p.lookY + countsY, &x, &y);
    CCameraManager::Get()->Main()->PcTurn(p.moveH ? 0 : x, p.moveV ? 0 : y, turn, tilt);
}

void CameraTick(float dt) {
    if (coop::Split() && coop::Index()) return;
    gLook = {};
    if (dt <= 0.0f) return;
    PlayerInput& p = Player();
    if (!MouseLooks() || !CCameraManager::Get()) return;
    const auto& b = PlayerBindings();
    const CSettings* st = CSettings::Get();
    // the camera axes every tick, as FUN_1032ef20 sends them (zero included)
    float x, y;
    MouseAxes(p.lookX, p.lookY, &x, &y);
    p.lookX = p.lookY = 0;
    const int step = int(450.0f * dt);
    auto key = [&](int held, bool invert) {
        return kAxisScale * float(PcAxisScale(invert ? -held * step : held * step, b.cameraSensitivity));
    };
    if (p.moveH) x = key(p.moveH, st && st->cameraH);
    if (p.moveV) y = key(p.moveV, st && st->cameraV);
    // CHUDCmd::HandleMsg(MAxisMove) 0x102fda50: the lesson scripts' locks, then the state's axes
    CHUDCmd* h = CHUDCmd::Get();
    if (!h->State() || !(h->flags & 1)) return;
    if (script::CScriptManager::Get()->GetAnalogIsLocked(2, 0.55f < std::fabs(x) || 0.55f < std::fabs(y))) return;
    const CMainCamera& cam = *CCameraManager::Get()->Main();
    const float azimuth = cam.azimuth, inclination = cam.inclination;
    const uint32_t cuts = cameraCuts;
    gSending = true;
    h->State()->HandleAxes(*h, 2, x, y, dt);
    gSending = false;
    // (a flight's end cuts to the soldier: nothing to carry over)
    gLook.open = cuts == cameraCuts && cam.state == 1;
    if (gLook.open && !p.moveH) gLook.turn = SubtractAngles(cam.azimuth, azimuth);
    if (gLook.open && !p.moveV) gLook.tilt = cam.inclination - inclination;
}

void HudTick(float dt) {
    if (coop::Split() && coop::Index()) return;
    PlayerInput& p = Player();
    int x = p.lookX, y = p.lookY;
    p.lookX = p.lookY = 0;
    if (!UsingPointer()) return;
    CCameraManager* m = CCameraManager::Get();
    if (!m) return;
    // CHUDGPSState::HandleAxes 0x10305360: the PC's GPS map scrolls by the held SELECT_* counts each tick, as the
    // camera stick does on the PS2 (CHUDGPS::HandleAxes, axes 2); the mouse does not move it
    CHUDCmd* gps = CHUDCmd::Get();
    if (gps->State() == &CHUDGPSState::s_Instance) {
        if (p.gpsX || p.gpsY) gps->State()->HandleAxes(*gps, 2, float(p.gpsX), float(p.gpsY), dt);
        return;
    }
    // FUN_10304620 runs from CHUDMoveCursorState's Update (0x10306830) and the grenade state's: the edge scroll
    if (PointerState()) {
        EdgeScroll(p, *m->Main(), dt, PlayerBindings().cursorSensitivity);
        return;
    }
    // the grenade state (CHUDGrenadeState::Enter 0x103058a0 each tick): the held arrow keys (BaseHandleButton's
    // MOVE_* counts) aim the grenade arc as the PS2's left stick
    CHUDCmd* h = CHUDCmd::Get();
    if (h->State() == &CHUDGrenadeState::s_Instance && !CTargetCursor::Get()->active) {
        if (p.moveH || p.moveV) h->State()->HandleAxes(*h, 1, float(p.moveH), float(p.moveV), dt);
        if ((x || y) && KeyboardPointer() && !script::CScriptManager::Get()->GetAnalogIsLocked(1, true))
            h->grenade.HandleMouse(x, MouseInvertY() ? PcAxisInvert(y) : y);
    }
}

bool MouseLooks() {
    if (!UsingPointer() || PointerState() || !Player(0).lookMode) return false;
    const CHUDCmd* h = CHUDCmd::Get();
    return h->State() != &CHUDGPSState::s_Instance &&
           (h->State() != &CHUDGrenadeState::s_Instance || CTargetCursor::Get()->active);
}

}  // namespace fsw::game::kbm
