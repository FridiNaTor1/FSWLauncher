#pragma once
// QoL: the keyboard and mouse in a mission, with the PC version's commands (kbm_bindings.h) on the PS2 build's HUD.
//
// What the PC version does (FSW.dll 2004-10-07):
//   - Every key / mouse button of KeyMap.txt becomes a HUD command id (CHUDControlsRemap extended: +0x50 the key
//     table, FUN_10321730) handed to the HUD states like the pad's (CHUDCmd::HandleMsg -> state->HandleButton).
//   - CHUDCmdStateBase::BaseHandleButton 0x10304a30: MOVE_UP / DOWN / LEFT / RIGHT (24..27) count held keys into
//     DAT_10783520 (vertical) / DAT_1078351c (horizontal); ZOOM (15) press / release = the zoom on / off
//     (BaseHandleAxes 0x10304420, the PS2's L1 path), ZOOM_IN (16) on, ZOOM_OUT (17) off.
//   - FUN_10304620 (each HUD tick from the team state's Update FUN_10306830, and CHUDGrenadeState::Enter): the arrow
//     keys move the mouse pointer (step ((256 - 64) x CursorSensitivity / 256 + 64) x 4 / 3, x (int)(2.0 x dt x 150)
//     ticks, x 16 / 256 across and 21 / 256 down, pointer units 0..16384); then the pointer at the screen's edge turns
//     the main camera: inside the edge band (HUD float 0x164 = 0.1 of the width / 0x168 of the height) the azimuth
//     (+0x1b8) changes by (depth into the band / band) x 1.5 (0x16c) x 0.7 x dt, the inclination (+0x1c0) by the same
//     with 1.0 (0x170), clamped to the camera's limits; both x 0.35 (0x174) while zoomed. The pointer shows the
//     scroll arrows (UI_MOUSE_CURSOR_SCROLL_*).
//   - Elsewhere the pointer drives the movement cursor directly (CMovementCursor::Update's mouse branch 0x1030ee90:
//     a pick under the pointer). The bound MOVEMENT_CURSOR command toggles the cursor on release (HUD command 29).
//
// Port mapping (the PS2 HUD has no mouse picking and no commands above 14): each tick the bound keys become pad 1's
// buttons as the PS2 HUD knows them: ACTION -> Cross (in the team state the PC's meaning, the target cursor:
// CHUDInactiveState), FACING -> R3 (the PC's and PS2's command 8, the reorient), CANCEL -> Circle, SWITCH_TEAMS ->
// Triangle, SELECT_TL / G / AR / R -> D-pad Up / Down / Left / Right (the PC's HUD commands 1..4 are the pad's D-pad
// ids), GPS -> R2, REPORTING -> L2, ZOOM (held) or the ZOOM_IN / OUT latch -> L1, Escape -> Start. TAKE_COVER and
// FRAG / M203 / SMOKE / INDIRECT go to the HUD as the PC's own ids 18..22 (CHUDCmd::PcCommand), MOVEMENT_CURSOR as 29.
// The captured mouse turns the camera for point, suppression and M203 fire. Frag and smoke use raw counts
// to turn and adjust the throw. In the
// movement cursor (and the indirect-fire target) it is the pointer, held in the window, with the PC's edge scroll
// (above) on the port's CMainCamera. CHAT: bound and shown, online only (not mapped).
#include <array>
#include <cstdint>
#include <optional>

#include "platform/input_frame.h"
#include "scene/scene_math.h"

namespace fsw::render { struct FrameLayout; }
namespace fsw::game {
class CMainCamera;
struct ZeroCamera;
}

namespace fsw::game::kbm {

struct Bindings;

// One player's keyboard / mouse state across ticks.
struct PlayerInput {
    bool have = false;
    input::KbmState prev;
    bool zoomLatch = false;          // ZOOM_IN / ZOOM_OUT (BaseHandleButton's 16 / 17)
    int moveH = 0, moveV = 0;        // DAT_1078351c / DAT_10783520: the held MOVE_* keys (-1..1 each)
    int gpsX = 0, gpsY = 0;          // DAT_10783530 / 34: the held SELECT_AR / R and SELECT_G / TL (the GPS scroll)
    int pointerX = 8192, pointerY = 8192;  // the pointer, 0..16384 of the view (FUN_104546b0's units)
    bool pointerMoved = false;       // pointer position acquired since the mission HUD took input
    int pointerViewWidth = 0, pointerViewHeight = 0;
    bool movementCursorHeld = false; // bound PC HUD command 29
    bool movementCursorReleased = false;
    // the PC's own HUD commands without a PS2 button (TAKE_COVER 18, FRAG / M203 / SMOKE grenade 19..21, INDIRECT_FIRE
    // 22): bit (id - 18) latched until the next HUD tick
    uint32_t pcDown = 0, pcUp = 0;
    // mouse look (the PC's mouse axes on the camera outside the pointer states): this tick's motion in mouse counts
    int lookX = 0, lookY = 0;
    bool lookMode = false;           // the mouse is captured for the camera (relative motion), not a pointer
    // Escape already down when the HUD took the input (the press that closed the pause menu as its Back): no Start
    // until it is let go, so one press does not close the menu and open it again
    bool escapeFromMenu = false;
    bool actionFromMenu = false;     // the same for ACTION, whose key or button had answered a question in the mission
    bool cursorFromMenu = false;     // and for MOVEMENT_CURSOR: the right click that was the pause menu's Back
};

// Is the key down in this frame's state (mouse buttons and the wheel included: a wheel notch is down for one tick).
bool KeyDown(const input::KbmState& now, const input::KbmState& prev, int key);
bool CommandDown(const Bindings& b, int command, const input::KbmState& now, const input::KbmState& prev);

// The tick's pad from the keyboard and mouse (OR-ed into `pad`): the port mapping above. `viewW` / `viewH`: the
// viewport size in window pixels. Captured counts move the PC pointer within it (0..16383).
void MapToPad(PlayerInput& p, const Bindings& b, const input::KbmState& now, int viewW, int viewH,
              input::PadState& pad);

// World-space unit direction through the pointer, empty outside the scene viewport.
std::optional<scene::Vec3> PointerDirection(const PlayerInput& p, const ZeroCamera& camera,
                                            const render::FrameLayout& layout);

// The other way round: the output pixel a place in the world is drawn at (it can lie outside), empty behind the camera.
std::optional<std::array<float, 2>> PointAt(const scene::Vec3& world, const ZeroCamera& camera,
                                            const render::FrameLayout& layout);

// FUN_10304620 on the port's main camera (a HUD tick of `dt` seconds): the arrow keys' pointer step, then the edge
// scroll. `cursorSensitivity`: CSettings +0x244 (0..256, default 192). Returns the PC's pointer shape (1 arrow, 3 up,
// 4 right, 5 down, 6 left).
int EdgeScroll(PlayerInput& p, CMainCamera& cam, float dt, int cursorSensitivity = 192);

// The PC's HUD floats (0x106ded90 + 89 x 4 ..: the PC table extends the PS2's THUDConfigFloat 0x4fe4d0 x 89)
struct EdgeConfig {
    float edgeX = 0.1f, edgeY = 0.1f;          // +0x164 / +0x168
    float speedAzimuth = 1.5f, speedIncl = 1.0f;  // +0x16c / +0x170
    float zoomFactor = 0.35f;                  // +0x174
    float pointerSpeed = 2.0f;                 // +0x178
};
const EdgeConfig& Edge();

// The runtime's hook: player 1's state and the frame (main loop, before the pads are built). `missionHud`: a mission
// with the HUD taking input (no pause menu): only then do the bindings drive pad 1.
PlayerInput& Player(int player = 0);
void SetMissionHud(bool on);
bool MissionHud();
// The pointer drives the movement cursor (CMovementCursor::UpdatePointer, the edge scroll): keyboard and mouse, or
// the touch screen (ui/touch_ui.h: the finger is the pointer). KeyboardPointer: keyboard and mouse only, for the PC's
// own button meanings (ACTION opens the fire sector, the D-pad leaves the grenade menu, the captured mouse look).
bool UsingPointer();
bool KeyboardPointer();
// QoL (Android touch, notes/TOUCH.md): the touch screen is the device in use (the runtime sets it every VBlank).
void SetTouch(bool on);
bool Touch();
// The touch controls' pointer (window pixels of a `viewW` x `viewH` view): held = a finger places the cursor; a
// lifted finger leaves the cursor where it is and stops the edge scroll. `release`: the MOVE button (the PC's
// MOVEMENT_CURSOR command, 29, on its release) this tick.
void TouchPointer(bool held, float x, float y, int viewW, int viewH, bool release);
// The PC shows and moves its pointer only in CHUDMoveCursorState (Enter 0x10306890: FUN_101ad990(1), the pointer
// centred) and in the grenade state's indirect-fire target (CHUDGrenadeState::Enter 0x103058a0, HUD flag 0x2000);
// everywhere else the mouse is captured (DirectInput exclusive) and its axes turn the camera
// (CInputMapManager::Update 0x1032f1f0 copies the mouse axes to the camera's). True: the HUD wants the pointer.
bool PointerState();
// Centre the pointer (FUN_10454db0) when the pointer state opens.
void CentrePointer();
// The PC version's mission camera is in use: the keyboard and mouse are the device used last (player 1, not the touch
// screen, a headset or a replay). Its camera stands where the mouse puts it, without the pad camera's springs and pulls
// (CMainCamera::Direct).
bool MouseCamera();
// The input half of a frame (after CInput::Update, before the cameras' SimUpdate, as CInputMapManager::Update
// 0x1032f1f0 on the PC): the captured mouse and the arrow keys as the HUD's camera axes (axes 2). dt 0: paused.
void CameraTick(float dt);
// The last game tick's mouse look, for the pictures before the next one (game/late_camera.h)
struct LookStep {
    bool open = false;         // the mouse turned the camera (or would have): later counts will too
    float turn = 0, tilt = 0;  // what it added to the azimuth and the inclination (0 where an arrow key was held)
};
const LookStep& Look();
// What the counts no tick has used yet will turn the camera by: those of the last input poll and `countsX` / `countsY`
void PendingLook(int countsX, int countsY, float* turn, float* tilt);
// The camera axes of this moment come from CameraTick, not from the pad (CHUDCmdStateBase::BaseHandleAxes)
bool SendingAxes();
// CHUDCmd::Update's hook (the HUD tick): the edge scroll of player 1 while the keyboard / mouse is in use.
void HudTick(float dt);
// The captured mouse (and the arrow keys) drive the camera this tick: the pointer is not shown and the HUD is not in
// the GPS or throwing a hand grenade. The pad's camera axes (the PS2's right stick, CMainCamera::HandleAxes) stand aside
// meanwhile, as the PC's camera axes are the mouse's (CInputMapManager::Update 0x1032f1f0).
bool MouseLooks();

}  // namespace fsw::game::kbm
