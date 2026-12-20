#include "mmi/controller.h"
#include "platform/tick_rate.h"

#include "mmi/audio.h"

#include <cstring>

namespace MMI {

PS2PAD sPs2pads[kMaxPorts * 4];
uint32_t BOLTOptions = 1;
int BOLTMaxControllers = 0;
uint32_t BOLTActiveControllers = 0;
uint32_t BOLTActiveControllersMask = 0xff;
uint32_t BOLTUnsupportedControllers = 0;
int gNumAttachedControllers = 0;
int DisallowDualshock1 = 0, PadType4Support = 0, PadType5Support = 0, PadType5Ignore = 0;
CONTROLLERDATA gController[4];
volatile uint32_t BOLTVBlankCount = 0;
volatile int DoBackgroundChoresFlag = 0;
ControllerSlot BOLTControllerData[8];

namespace {
CONTROLLERDATA sControllerState[4];  // 0x739f80: what __ReadControllers updates
// MotorProfile 0x744e80 (8 bytes a controller): +0 the VBlank of the last switch, +4 the small motor's profile (0: none,
// else (level >> 4) + 1), +5 the small motor is on, +6 the big motor
struct MotorProfile {
    uint32_t since = 0;
    uint8_t profile = 0;
    bool on = false;
    uint8_t big = 0;
};
MotorProfile sMotors[8];
// 0x501800 / 0x501848: VBlanks on / off for each profile (index 0 and 17 unused)
constexpr uint8_t kMotorOn[18] = {0, 1, 2, 2, 2, 3, 3, 4, 4, 5, 6, 7, 7, 8, 8, 9, 10, 0};
constexpr uint8_t kMotorOff[18] = {0, 16, 16, 15, 14, 13, 12, 12, 11, 10, 9, 9, 8, 8, 7, 7, 6, 0};
MotorOutput sMotorOutput = nullptr;
// PS2PAD_DirectActuators: the actuator bytes of the pad (+0x102 small on / off, +0x103 big)
void DirectActuators(int port, bool small, int big) {
    if (sMotorOutput) sMotorOutput(port, small, big);
}
bool MotorController(int c) {
    return c >= 0 && c < BOLTMaxControllers && c < 8 && ((BOLTActiveControllers >> c) & 1);
}
int sVBlankRate = 50;
uint32_t sRateBaseCount = 0, sRateBaseMs = 0;  // the clock where the rate last changed

uint32_t ClockAt(uint32_t count) {
    return sRateBaseMs + uint32_t(uint64_t(count - sRateBaseCount) * 1000u / unsigned(sVBlankRate));
}
}  // namespace

void SetMotorOutput(MotorOutput out) { sMotorOutput = out; }

// 0x3efe20
void BOLTControllerSetMotors(int c, int small, int big) {
    if (!MotorController(c)) return;
    MotorProfile& m = sMotors[c];
    m.profile = 0;
    m.on = small != 0;
    if (unsigned(big) < 0x100) m.big = uint8_t(big);
    DirectActuators(BOLTControllerData[c].port, m.on, m.big);
}

// 0x3f0038. Keep profiles indexed by logical controller in the native
// split-screen mode. PAL writes port * 4 + slot but updates by player.
void BOLTControllerSetMotorsProfile(int c, int small, int big) {
    if (!MotorController(c)) return;
    MotorProfile& m = sMotors[c];
    m.big = uint8_t(big);
    bool send;
    if (small == 0 && big == 0) {
        m.profile = 0;
        send = true;
    } else {
        send = m.profile == 0;
        if (send) {
            m.on = small != 0;
            m.since = BOLTVBlankCount;
        }
        m.profile = uint8_t(((small < 0 ? small + 0xf : small) >> 4) + 1);
    }
    if (send) DirectActuators(BOLTControllerData[c].port, small != 0, uint8_t(big));
}

// MMI::ElapsedTicks 0x3d1f18 uses the unsigned distance in either
// direction. A counter wrap therefore expires the current motor pulse.
static constexpr uint32_t ElapsedTicks(uint32_t now, uint32_t since) {
    return now < since ? since - now : now - since;
}
static_assert(ElapsedTicks(16, 12) == 4 && ElapsedTicks(12, 16) == 4);
static_assert(ElapsedTicks(0, 0xffffffffu) == 0xffffffffu);

// 0x3efec8
void UpdateMotorFromProfile(int c) {
    if (c < 0 || c >= 8) return;
    MotorProfile& m = sMotors[c];
    bool send = false;
    const uint32_t elapsed = ElapsedTicks(BOLTVBlankCount, m.since);
    if (unsigned(m.profile - 1) < 0x10u) {
        if (!m.on) {
            if (kMotorOff[m.profile] <= elapsed) {
                m.since = BOLTVBlankCount;
                if (kMotorOn[m.profile] != 0) {
                    send = true;
                    m.on = true;
                }
            }
        } else if (kMotorOn[m.profile] <= elapsed) {
            m.since = BOLTVBlankCount;
            if (kMotorOff[m.profile] != 0) {
                m.on = false;
                send = true;
            }
        }
    } else {
        m.on = false;
        send = true;
        m.big = 0;
    }
    if (send) DirectActuators(BOLTControllerData[c].port, m.on, m.big);
}

int VBlankRate() { return sVBlankRate; }

void SetVBlankRate(int hz) {
    if (!fsw::validTickRate(hz)) hz = 50;
    if (hz == sVBlankRate) return;
    sRateBaseMs = ClockAt(BOLTVBlankCount);
    sRateBaseCount = BOLTVBlankCount;
    sVBlankRate = hz;
}

uint32_t VBlankClockMs() { return ClockAt(BOLTVBlankCount); }

uint32_t VBlankStepMs() {
    const uint32_t n = BOLTVBlankCount;
    if (n == sRateBaseCount) return 1000u / unsigned(sVBlankRate);
    return ClockAt(n) - ClockAt(n - 1);
}

// 0x3cf438
void CONTROLLERDATA::Update(uint8_t* p) {
    const uint8_t id = p[1] >> 4, halfwords = p[1] & 0xf;
    if (id == 7 && halfwords >= 3) {
        lx = float(int(p[6]) - 0x80) * 0.0078125f;
        ly = float(int(p[7]) - 0x80) * -0.0078125f;
        rx = float(int(p[4]) - 0x80) * 0.0078125f;
        ry = float(int(p[5]) - 0x80) * -0.0078125f;
    } else {
        lx = ly = rx = ry = 0;
    }
    buttons = 0;
    p[2] = uint8_t(0xff - p[2]);
    p[3] = uint8_t(0xff - p[3]);
    const uint8_t a = p[2], b = p[3];
    if (a & 0x80) buttons |= kButtonLeft;
    else if (a & 0x20) buttons |= kButtonRight;
    if (a & 0x10) buttons |= kButtonUp;
    else if (a & 0x40) buttons |= kButtonDown;
    if (a & 0x08) buttons |= kButtonStart;
    if (a & 0x01) buttons |= kButtonSelect;
    if (b & 0x40) buttons |= kButtonCross;
    if (b & 0x80) buttons |= kButtonSquare;
    if (b & 0x20) buttons |= kButtonCircle;
    if (b & 0x10) buttons |= kButtonTriangle;
    if (b & 0x08) buttons |= kButtonR1;
    if (b & 0x04) buttons |= kButtonL1;
    if (b & 0x02) buttons |= kButtonR2;
    if (b & 0x01) buttons |= kButtonL2;
    if (a & 0x04) buttons |= kButtonR3;
    if (a & 0x02) buttons |= kButtonL3;
    for (int i = 0; i < 18; ++i) analog[i] = (buttons & (1u << i)) ? 1.0f : 0.0f;
    if (p[0] == 0 && id == 7 && halfwords > 8) {
        // bit index of each pressure byte 8..19
        static const int kBit[12] = {1, 0, 2, 3, 9, 8, 6, 7, 12, 14, 13, 15};
        for (int i = 0; i < 12; ++i) analog[kBit[i]] = float(p[8 + i]) / 255.0f;
    }
}

// 0x3cf848
void CONTROLLERDATA::CopyToUser(CONTROLLERDATA& user) {
    std::memcpy(&user, this, sizeof(CONTROLLERDATA));
    user.pressed = buttons & ~last;
    user.released = ~buttons & last;
    released = 0;
    pressed = 0;
    last = buttons;
}

// 0x3eedd8 (the controller table; libmc / libmtap / libpad initialisation is the platform's)
bool InitInput() {
    if (BOLTOptions & 0x80) {
        if (BOLTMaxControllers == 0 || BOLTMaxControllers > 2) BOLTMaxControllers = 2;
        for (int i = 0; i < BOLTMaxControllers; ++i) BOLTControllerData[i] = {i, 0};
    } else {
        // Multitap: 4 slots per port when a tap is present. The platform has no taps: one slot per port, as the
        // original with scePadGetSlotMax == 1 on both ports.
        BOLTMaxControllers = 0;
        for (int port = 0; port < kMaxPorts; ++port) BOLTControllerData[BOLTMaxControllers++] = {port, 0};
    }
    return true;
}

bool InputInit() { return true; }  // 0x3cf930

void Bolt3d_UpdateController(int controller, uint8_t* padData) { sControllerState[controller].Update(padData); }  // 0x3cfab0

// 0x3efa38 (without the multitap re-probing and the motors)
uint32_t __ReadControllers() {
    uint32_t bit = 1;
    for (int i = 0; i < BOLTMaxControllers; ++i, bit <<= 1) {
        if (!(BOLTActiveControllersMask & bit)) continue;
        bool supported = false;
        PS2PAD& pad = sPs2pads[BOLTControllerData[i].port * 4 + BOLTControllerData[i].slot];
        BOLTUnsupportedControllers &= ~bit;
        if (pad.ready) {
            if (pad.curId == 5) {
                if (PadType5Support) supported = true;
                else if (PadType5Ignore) BOLTActiveControllers |= bit;
                else BOLTUnsupportedControllers |= bit;
            } else if (pad.curId == 4 && PadType4Support) {
                supported = true;
            } else if (pad.curId == 7) {
                if (pad.type == 4) supported = true;
                else if (pad.type == 3) supported = DisallowDualshock1 == 0;
            } else {
                BOLTUnsupportedControllers |= bit;
            }
        }
        if (supported) {
            BOLTActiveControllers |= bit;
            Bolt3d_UpdateController(i, pad.data);
            if (i < 8 && sMotors[i].profile != 0) UpdateMotorFromProfile(i);
        } else {
            if (i < 8) sMotors[i].profile = 0;
            BOLTActiveControllers &= ~bit;
        }
    }
    return BOLTActiveControllers;
}

// 0x3cf938
void InputUpdate() {
    DoBackgroundChores();
    gNumAttachedControllers = int(BOLTActiveControllers);
    for (int i = 0; i < BOLTMaxControllers; ++i) {
        if ((BOLTActiveControllers >> i) & 1) {
            sControllerState[i].CopyToUser(gController[i]);
        } else {
            CONTROLLERDATA& c = gController[i];
            c.lx = c.ly = c.rx = c.ry = 0;
            c.buttons = c.pressed = c.released = 0;
            for (float& f : c.analog) f = 0;
        }
    }
}

// 0x3db1e8 (the display swap it also does belongs to the renderer)
void VSyncInterrupt() {
    BOLTVBlankCount = BOLTVBlankCount + 1;
    DoBackgroundChoresFlag = DoBackgroundChoresFlag + 1;
}

// 0x3f7510 (the original also checks that it runs on the main thread; the port has one game thread)
void DoBackgroundChores() {
    if (DoBackgroundChoresFlag != 0) {
        Housekeeping();
        DoBackgroundChoresFlag = 0;
    }
}

// 0x3ea780: the controller read, then the audio voices and the IOP flush (mmi/audio.h). (The user HouseCall hook and
// KickStreamCheck, the data stream ticket queue, have no users in the port.)
void Housekeeping() {
    __ReadControllers();
    AudioHousekeeping();
}

void ResetControllers() {
    for (auto& p : sPs2pads) p = PS2PAD{};
    for (auto& c : sControllerState) c = CONTROLLERDATA{};
    for (auto& c : gController) c = CONTROLLERDATA{};
    BOLTOptions = 1;
    BOLTMaxControllers = 0;
    BOLTActiveControllers = 0;
    BOLTActiveControllersMask = 0xff;
    BOLTUnsupportedControllers = 0;
    gNumAttachedControllers = 0;
    BOLTVBlankCount = 0;
    DoBackgroundChoresFlag = 0;
    for (auto& m : sMotors) m = MotorProfile{};
    sRateBaseCount = sRateBaseMs = 0;
}

}  // namespace MMI
