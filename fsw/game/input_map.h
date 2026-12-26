#pragma once
// The game's input devices (C:/FSW/FSW/Input/InputMap.cpp; SLES_531.14 0x1772b0-0x178ff8), ported:
//   CDevice::CDevice 0x1772b0, the device table 0x716fd8 (FUN_00178df0: 11 devices of 0x2c bytes),
//   CInputMapManager::CInputMapManager 0x1773b0, Reset 0x177448, Clear 0x177520, Filter 0x177568, Update 0x177998,
//   GetCapture / SetCapture 0x177e58 / 0x177e90, GetDigital 0x177ec8, GetAnalog 0x177f38, MapDigital 0x178060,
//   MapAnalog 0x1783b8; CInput::Update / GetEnable / SetEnable / GetDigital / GetAnalog / SetCapture (0x178a08..).
// Rumble: SetRumble 0x178638 (Input::SetInputFeedback on the UI's controller, nothing with RumbleData off),
//   SetRumbleModifyMode 0x1786e8 / SetRumblePlayMode 0x1786f8 (which of the two CRumble the Start* calls change /
//   which one drives the pad: 0 the game's, 1 the options page's), StartLinearFallofRumble 0x178740 (each motor from a
//   strength down to 0 over its time), StartRumbleInterval 0x178828 / AdjustRumbleIntervalStrength 0x1788c0 /
//   StopRumbleInterval 0x178938 (the motors take turns every interval), KillRumble 0x178990; CRumble::Reset 0x178c00 /
//   Update 0x178c40 (Update's last step, outside replay playback or in the pause menu). None of it during replay
//   playback.
// Each tick Update queries the input layer (Input::Query: 25 axes, 0x138 buttons), zeroes the axes within +-0x1ff
// (Filter), then for devices 1..6 maps their slice of the buttons / axes into the device's state and sends the
// device's captor the messages: MButtonDown / MButtonUp on changes, MButtonRepeat while held (first after 0.5 s, then
// every 0.25 s), MAxisMove for every axis every tick (value and change, / 32768). Devices 1..4 are the pads (axes
// 1 + 6 x pad: left x / y, right x / y, L1, R1; buttons 0x100 + 14 x pad, ids 0x138..0x145), device 5 all pads
// together (a button held on any pad, the axis value of largest magnitude), device 6 the keyboard (0xee buttons, no
// captor in a mission), 7..11 the live viewer pads during replay playback.
// The original sends the messages through ZeroMsgManager to the captor's ZeroID (DispatchMsg<MAxisMove> ...); the
// port keeps the captor as the handler object itself (CInputCaptor), with the same handler results.
#include <array>
#include <cstdint>
#include <vector>

class CBitStream;

namespace fsw::game {

class CAISoldier;

struct MButtonMsg {  // MButtonDown / MButtonUp / MButtonRepeat
    int device = 0;  // the device's TDeviceID
    int button = 0;  // TDigitalID: the device's digital base + the index (pads: 0x138 + the button byte)
    int count = 0;   // repeats so far (MButtonUp / MButtonRepeat)
};
struct MAxisMove {
    int device = 0;
    int axis = 0;  // TAnalogID: the device's analog base + the index (pads: 0 left x, 1 left y, 2 right x, 3 right y, 4 L1, 5 R1)
    float value = 0, delta = 0, dt = 0;
};

// ZeroMsgHandlerResult as the handlers return it (2: not for me, 3: handled, 4: handled and locked)
class CInputCaptor {
public:
    virtual ~CInputCaptor() = default;
    virtual int OnButtonDown(const MButtonMsg&) { return 1; }
    virtual int OnButtonUp(const MButtonMsg&) { return 1; }
    virtual int OnButtonRepeat(const MButtonMsg&) { return 1; }
    virtual int OnAxisMove(const MAxisMove&) { return 1; }
};

class CInputMapManager {
public:
    static constexpr int kAxes = 25, kButtons = 0x138, kDevices = 12;
    struct ReplayInput {
        std::array<short, kAxes> axes{};
        std::array<bool, kButtons> buttons{};
        uint32_t rifle = 0;
        uint64_t point = 0;  // platform/point_input.h
    };
    struct CameraInversion { bool horizontal, vertical; };
    static CameraInversion CameraSettings();
    static bool Write(CBitStream& bits, ReplayInput& now, const ReplayInput& previous, bool cameraH, bool cameraV);
    static bool Read(CBitStream& bits, ReplayInput& state, bool multiplayer = false);
    struct Digital { bool down = false; int count = 0; float timer = 0; };  // 0xc bytes each
    struct CDevice {
        int type = 0;
        CInputCaptor* captor = nullptr;  // +4 (a ZeroID in the original)
        int digitalBase = 0, digitalFirst = 0;
        std::vector<Digital> digital;  // +0x10 count, +0x14 array
        int analogBase = 0, analogFirst = 0;
        std::vector<short> analog;  // +0x20 count, +0x24 array
    };

    static CInputMapManager* Get();
    CInputMapManager();
    void Reset();
    void Update(float dt);
    void UpdateReplay(float dt);
    void MapViewer(const ReplayInput& live, float dt);
    // Update with a recorded tick's filtered axes / buttons instead of Input::Query (tests: PCSX2 traces)
    void UpdateFrom(const short* axes, const bool* buttons, float dt);
    void SetCapture(int device, CInputCaptor* captor);
    CInputCaptor* GetCapture(int device) const;
    bool GetDigital(int device, int id) const;
    float GetAnalog(int device, int id) const;
    bool enable = true;  // +0 (CInput::GetEnable / SetEnable)

    // CRumble (0x30): +0 its mode, +4 / +8 the falloff time left (big / small motor), +0xc / +0x10 their strength per
    // second, +0x14 / +0x18 their strength, +0x1c the interval is on, +0x1d its phase, +0x20 / +0x24 the interval's
    // strengths, +0x28 the interval, +0x2c its time left
    struct CRumble {
        int mode = 0;
        float time[2] = {}, rate[2] = {}, strength[2] = {};
        bool interval = false, phase = true;
        float intervalStrength[2] = {}, period = 0, left = 0;
        void Reset(int m);
        void Update(CInputMapManager& map, float dt);
    };
    void ResetRumble();
    static void SoldierHitRumble(const CAISoldier& target);  // FireBulletFX 0x1387ac
    void SetRumble(float big, float small);
    void SetRumbleModifyMode(bool options) { m_rumbleModify = options; }
    void SetRumblePlayMode(bool options);
    void StartLinearFallofRumble(float big, float bigTime, float small, float smallTime);
    void StartRumbleInterval(float big, float small, float interval);
    void AdjustRumbleIntervalStrength(float big, float small);
    void StopRumbleInterval();
    void KillRumble() { SetRumble(0, 0); }
    const CRumble& Rumble(int mode) const { return m_rumble[mode & 1]; }
    ReplayInput Snapshot() const { return {m_axes, m_buttons}; }
    void SetButtonMessages(bool send) { m_send = send; }
    // 0x177998 gives Write two identical digital arrays while focus is changing.
    // Keep the last recorded buttons so even an earlier held key generates no delta.
    ReplayInput RecordingSnapshot(const ReplayInput& previous) const {
        return {m_axes, m_send ? m_buttons : previous.buttons};
    }
    const short* Axes() const { return m_axes.data(); }

private:
    void Clear(short* axes, bool* buttons);
    static void Filter(short* axes);
    void Map(float dt, bool send, bool playback = false);
    void MapDigital(CDevice& d, const bool* in, bool send, float dt);
    void MapAnalog(CDevice& d, const short* in, float dt);
    float m_repeatDelay = 0.5f, m_repeatRate = 0.25f;  // +4, +8
    std::array<short, kAxes> m_axes{};                 // +0xc
    std::array<bool, kButtons> m_buttons{};            // +0x3e
    bool m_send = true;                                // +0x1e0
    std::array<CDevice, kDevices> m_devices;           // 0x716fd8 (index = TDeviceID)
    bool m_rumblePlay = false;                         // +0x178
    bool m_rumbleModify = false;                       // +0x17c
    CRumble m_rumble[2];                               // +0x180 / +0x1b0
};

// CInput: the game's front of the manager
namespace CInput {
inline void Update(float dt) { CInputMapManager::Get()->Update(dt); }
inline bool GetEnable() { return CInputMapManager::Get()->enable; }
inline void SetEnable(bool on) { CInputMapManager::Get()->enable = on; }
inline bool GetDigital(int device, int id) { return CInputMapManager::Get()->GetDigital(device, id); }
inline float GetAnalog(int device, int id) { return CInputMapManager::Get()->GetAnalog(device, id); }
inline void SetCapture(int device, CInputCaptor* c) { CInputMapManager::Get()->SetCapture(device, c); }
}  // namespace CInput

}  // namespace fsw::game
