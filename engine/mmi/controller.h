#pragma once
// Bolt3d's pad layer (MMI::, SLES_531.14 0x3cf438.., 0x3eedd8.., 0x3db1e8..), ported:
//   MMI::CONTROLLERDATA::Update 0x3cf438     one scePadRead buffer -> sticks, button bits, pressures
//   MMI::CONTROLLERDATA::CopyToUser 0x3cf848 internal state -> the game's copy, with pressed / released edges
//   Bolt3d_UpdateController 0x3cfab0         Update on the internal slot of a controller
//   MMI::InputInit 0x3cf930, MMI::InputUpdate 0x3cf938 (internal -> gController, cleared when inactive)
//   MMI::InitInput 0x3eedd8                  controller table: with BOLTOptions & 0x80 (FSW sets 0x280) no multitap:
//                                            BOLTMaxControllers = 2, controller i = port i, slot 0
//   MMI::__ReadControllers 0x3efa38          which pads count (BOLTActiveControllers) and Update for each
//   MMI::VSyncInterrupt 0x3db1e8             BOLTVBlankCount, DoBackgroundChoresFlag (the VBlank interrupt)
//   MMI::DoBackgroundChores 0x3f7510, MMI::Housekeeping 0x3ea780 (the controller part)
//
// The pad hardware below scePadRead is the platform's: `PS2PAD` keeps the original's fields the layer reads (the
// 32-byte read buffer, the current terminal id +0x20 and the derived pad type +0x24); the platform fills it each
// VBlank (engine/platform/pad.h builds DualShock 2 buffers from SDL game controllers and the keyboard). Cut: libpad /
// libmtap (scePadPortOpen, the PS2PAD_StateMachine mode/actuator handshake 0x3ef3f0..0x3ef808, the multitap probing)
// and BOLTPS2_SumMotorVoltages 0x3f0148 (PAL loops over the slot count without reading motor data). Housekeeping's audio part is in mmi/audio.h.
// The motors:
//   BOLTControllerSetMotors 0x3efe20         small motor on / off and big motor 0..255 now, profile off
//   BOLTControllerSetMotorsProfile 0x3f0038  small motor level 0..255 as a pulse profile ((level >> 4) + 1: on for
//                                            kMotorOn[p] VBlanks, off for kMotorOff[p]), big motor 0..255
//   UpdateMotorFromProfile 0x3efec8          __ReadControllers' per-VBlank step of a controller's profile
// PS2PAD_DirectActuators (the actuator bytes +0x102 / +0x103 sent to libpad) is the platform's MotorOutput.
#include <cstdint>

namespace MMI {

// One controller's state (0x68 bytes in the original).
struct CONTROLLERDATA {
    uint32_t last;        // +0x00 buttons at the previous CopyToUser
    float lx, ly;         // +0x04, +0x08 left stick (-1..1, y up)
    float rx, ry;         // +0x0c, +0x10 right stick
    uint32_t buttons;     // +0x14 kButton* bits held
    uint32_t pressed;     // +0x18 (the game's copy) went down since the previous copy
    uint32_t released;    // +0x1c (the game's copy) went up
    float analog[18];     // +0x20 per button bit: 0 / 1, or the pressure 0..1 in pressure mode

    void Update(uint8_t* padData);  // padData: the scePadRead buffer (bytes 2 and 3 are inverted in place, as the original)
    void CopyToUser(CONTROLLERDATA& user);
};
static_assert(sizeof(CONTROLLERDATA) == 0x68);

// CONTROLLERDATA::buttons bits (from Update; dpad pairs are exclusive: left wins over right, up over down).
enum : uint32_t {
    kButtonLeft = 0x1, kButtonRight = 0x2, kButtonUp = 0x4, kButtonDown = 0x8,
    kButtonStart = 0x10, kButtonSelect = 0x20, kButtonCross = 0x40, kButtonSquare = 0x80,
    kButtonCircle = 0x100, kButtonTriangle = 0x200,
    kButtonL1 = 0x1000, kButtonL2 = 0x2000, kButtonR1 = 0x4000, kButtonR2 = 0x8000,
    kButtonL3 = 0x10000, kButtonR3 = 0x20000,
};

// scePadRead's buffer, as libpad fills it (DualShock 2): [0] status (0 = ok), [1] terminal id << 4 | data length / 2
// (0x79: DualShock 2 in pressure mode), [2] [3] buttons, active low ([2]: Select 0x01, L3 0x02, R3 0x04, Start 0x08,
// Up 0x10, Right 0x20, Down 0x40, Left 0x80; [3]: L2 0x01, R2 0x02, L1 0x04, R1 0x08, Triangle 0x10, Circle 0x20,
// Cross 0x40, Square 0x80), [4] [5] right stick x y, [6] [7] left stick x y (0..255, 0x80 centre, y down),
// [8..19] pressures: Right Left Up Down Triangle Circle Cross Square L1 R1 L2 R2.
struct PS2PAD {
    uint8_t data[32] = {};  // +0x00 the read buffer
    int curId = 0;          // +0x20 scePadInfoMode(CURID): 7 = DualShock (analog), 4 = digital, 5 = joystick, 2 = neGcon
    int type = 8;           // +0x24 FUN_003ef1b8: 3 DualShock, 4 DualShock 2 in pressure mode, 2 digital, 8 none
    bool ready = false;     // PS2PAD_IsReady: the libpad handshake has finished (the platform: a pad is attached)
};

inline constexpr int kMaxPorts = 2;  // ports 0 and 1, slot 0 (no multitap)
extern PS2PAD sPs2pads[kMaxPorts * 4];  // [port * 4 + slot]

extern uint32_t BOLTOptions;                // 0x70fd48 (default 1; main sets | 0x280)
extern int BOLTMaxControllers;              // 0x7116c8
extern uint32_t BOLTActiveControllers;      // bit i: controller i is attached and supported
extern uint32_t BOLTActiveControllersMask;  // 0x70fce8 (0xff)
extern uint32_t BOLTUnsupportedControllers;
extern int gNumAttachedControllers;         // (= BOLTActiveControllers, set by InputUpdate)
extern int DisallowDualshock1, PadType4Support, PadType5Support, PadType5Ignore;  // 0x7116d4.. (0)
extern CONTROLLERDATA gController[4];       // the game's copy (0x73a120)
extern volatile uint32_t BOLTVBlankCount;   // 0x71176c, PAL: 50 per second, NTSC: 60
extern volatile int DoBackgroundChoresFlag;

struct ControllerSlot {
    int port, slot;
};
extern ControllerSlot BOLTControllerData[8];

bool InitInput();       // MMI::InitInput: the controller table (pad hardware init cut)
bool InputInit();       // MMI::InputInit (returns 1)
uint32_t __ReadControllers();
void InputUpdate();
void VSyncInterrupt();  // one VBlank
void DoBackgroundChores();
void Housekeeping();
void Bolt3d_UpdateController(int controller, uint8_t* padData);
void BOLTControllerSetMotors(int controller, int small, int big);
void BOLTControllerSetMotorsProfile(int controller, int small, int big);
void UpdateMotorFromProfile(int controller);
// PS2PAD_DirectActuators: the platform drives a port's motors (small: on / off, big: 0..255). None set: no motors.
using MotorOutput = void (*)(int port, bool small, int big);
void SetMotorOutput(MotorOutput out);
void ResetControllers();  // tests: everything back to the power-on state

// The VBlank rate the platform runs the game at: 50 (PAL, SLES-531.14) or 60 (NTSC, SLUS-211.45). Both executables
// run the same frame-locked loop (MMI::WaitVSync) and measure their frame time with the EE timer (ZeroTime::Update);
// the NTSC one simply gets a VBlank every 16.7 ms instead of every 20 ms (its speed bar in MMI::DISPLAY::EndFrame
// divides by 0x4b1338 EE cycles per frame, the PAL one by 0x5a0000). The port's clock is the VBlank counter, so the
// rate decides how many milliseconds a VBlank is (VBlankClockMs). notes/TIMING.md has the full comparison.
int VBlankRate();
// 30, 50 or 60 (anything else defaults to 50). The clock stays continuous: the milliseconds so far are kept as the new base.
void SetVBlankRate(int hz);
// The platform clock in milliseconds at the current VBlank: 20 per VBlank at 50 Hz, 1000 / 60 at 60 Hz (rounded
// down, so the steps run 16, 17, 17 like the NTSC game's measured millisecond steps).
uint32_t VBlankClockMs();
// The milliseconds between the previous VBlank and this one (33 or 34 at 30 Hz, 20 at 50 Hz, 16 or 17 at 60 Hz).
uint32_t VBlankStepMs();

}  // namespace MMI
