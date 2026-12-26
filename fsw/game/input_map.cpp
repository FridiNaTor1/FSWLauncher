#include "game/players.h"
#include "game/input_map.h"

#include <cstdlib>

#include "game/ai.h"
#include "main/mission_handler.h"
#include "main/settings.h"
#include "ui/profile.h"
#include "ui/ui_menu.h"
#include "mmi/controller.h"
#include "platform/point_input.h"
#include "zero/input.h"

namespace fsw::game {

namespace {
// CDevice::CDevice(type, digital base, digital first, digital count, analog base, analog first, analog count)
CInputMapManager::CDevice MakeDevice(int type, int dBase, int dFirst, int dCount, int aBase, int aFirst, int aCount) {
    CInputMapManager::CDevice d;
    d.type = type;
    d.digitalBase = dBase, d.digitalFirst = dFirst, d.digital.resize(size_t(dCount));
    d.analogBase = aBase, d.analogFirst = aFirst, d.analog.resize(size_t(aCount));
    return d;
}
}  // namespace

CInputMapManager* CInputMapManager::Get() {
    static CInputMapManager m[2];
    return &m[coop::Index()];
}

// 0x1773b0 + the device table of FUN_00178df0
CInputMapManager::CInputMapManager() {
    m_devices[0] = MakeDevice(0, 0, 0, 0, 0, 0, 0);
    for (int p = 0; p < 4; ++p) {
        m_devices[size_t(1 + p)] = MakeDevice(1 + p, 0x138, 0x100 + 14 * p, 14, 0, 1 + 6 * p, 6);
        m_devices[size_t(7 + p)] = MakeDevice(7 + p, 0x138, 0x100 + 14 * p, 14, 0, 1 + 6 * p, 6);
    }
    m_devices[5] = MakeDevice(5, 0x138, 0, 14, 0, 0, 6);
    m_devices[6] = MakeDevice(6, 0, 0, 0xee, 0, 0, 0);
    m_devices[11] = MakeDevice(11, 0x138, 0, 14, 0, 0, 6);
    ResetRumble();
}

void CInputMapManager::ResetRumble() {
    m_rumbleModify = m_rumblePlay = false;
    m_rumble[0].Reset(0);
    m_rumble[1].Reset(1);
}

// ---- rumble

namespace {
// The active controller is on port zero even for the guest. Only local split play uses two ports.
int RumblePort() { return coop::Split() ? coop::Index() : 0; }

const CGameOptions* SecondProfile() {
    if (!coop::Split() || !coop::Index() || coop::splitProfile < 0) return nullptr;
    auto* profiles = CProfileManager::Get();
    return coop::splitProfile < profiles->GetProfileCount() ? &profiles->Profile(coop::splitProfile).options : nullptr;
}

// Write (0x177730) changes the filtered axes in place before Update
// (0x177998) maps them. Pad Y is positive up, camera Y positive down.
void CameraAxes(std::array<short, CInputMapManager::kAxes>& axes, bool horizontal, bool vertical) {
    auto flip = [](short& v) { v = v == -32768 ? 32767 : short(-v); };
    for (int i = 3; i < CInputMapManager::kAxes; i += 6) {
        if (horizontal) flip(axes[i]);
        if (!vertical) flip(axes[i + 1]);
    }
}
// CReplayManager +4 == 2 with +8: a replay plays
bool RumbleLocked() { return MissionHandler::PlayingReplay(); }
}  // namespace

// 0x178638: the motors of the UI's controller (CUIInputManager slot 0x2c: 5 = every pad, port 0; else port + 1)
void CInputMapManager::SetRumble(float big, float small) {
    const auto* second = SecondProfile();
    if (!(second ? second->rumble : CSettings::Get()->rumble)) big = small = 0;
    Input::SetInputFeedback(unsigned(RumblePort()), big, small);
}

// 0x1786f8
void CInputMapManager::SetRumblePlayMode(bool options) {
    if (options) MMI::BOLTControllerSetMotors(RumblePort(), 0, 0);
    m_rumblePlay = options;
}

// CNetFacade::IsLocalPlayerSoldier 0x21d528 and CAITeam::IsBravo 0x250ea8. Only Bravo
// (including its two buddy teams) belongs to the guest. Solo and continuation own all teams.
void CInputMapManager::SoldierHitRumble(const CAISoldier& target) {
    if (target.side != 0 || target.IsDeadOrKnockedOut()) return;
    const auto* team = target.ActiveTeam();
    const bool bravo = team && (team->crc == kTeam1 || team->crc == 0x9c4788d1 || team->crc == 0x98869566);
    const auto player = coop::Owner(bravo ? 2 : 1);
    if (coop::Lockstep() && player != coop::machine) return;
    coop::PlayerScope scope(player);
    Get()->StartLinearFallofRumble(0.1f, 0.01f, 1.0f, 0.01f);
}

// 0x178740
void CInputMapManager::StartLinearFallofRumble(float big, float bigTime, float small, float smallTime) {
    if (!IsInPauseMenu() && RumbleLocked()) return;
    CRumble& r = m_rumble[m_rumbleModify];
    r.rate[0] = big / bigTime;
    r.rate[1] = small / smallTime;
    r.strength[1] = small;
    r.time[0] = bigTime;
    r.time[1] = smallTime;
    r.strength[0] = big;
    if (m_rumbleModify == m_rumblePlay) SetRumble(big, small);
}

// 0x178828
void CInputMapManager::StartRumbleInterval(float big, float small, float interval) {
    if (RumbleLocked()) return;
    CRumble& r = m_rumble[m_rumbleModify];
    r.period = interval;
    r.phase = true;
    r.intervalStrength[0] = big;
    r.intervalStrength[1] = small;
    r.interval = true;
    r.left = 0;
}

// 0x1788c0
void CInputMapManager::AdjustRumbleIntervalStrength(float big, float small) {
    if (RumbleLocked()) return;
    CRumble& r = m_rumble[m_rumbleModify];
    r.intervalStrength[1] = small;
    r.intervalStrength[0] = big;
}

// 0x178938
void CInputMapManager::StopRumbleInterval() {
    if (RumbleLocked()) return;
    m_rumble[m_rumbleModify].interval = false;
}

// 0x178c00
void CInputMapManager::CRumble::Reset(int m) {
    *this = CRumble{};
    mode = m;
    phase = true;
}

// 0x178c40: each motor's falloff, else the interval's turns, else the motors off (only the played CRumble's reach the
// pad)
void CInputMapManager::CRumble::Update(CInputMapManager& map, float dt) {
    const bool played = mode == int(Get()->m_rumblePlay);
    bool falling = false;
    for (int i = 0; i < 2; ++i) {
        if (0.0f < time[i]) {
            falling = true;
            strength[i] = strength[i] - rate[i] * dt;
            if (strength[i] < 0.0f) strength[i] = 0;
            time[i] = time[i] - dt;
        } else {
            time[i] = 0;
            strength[i] = 0;
        }
    }
    // 0x178c40 only returns early when this channel drives the motors.
    // The other channel's interval keeps its phase during a preview.
    if (falling && played) {
        map.SetRumble(strength[0], strength[1]);
        return;
    }
    if (!interval) {
        if (played) map.SetRumble(0, 0);
        return;
    }
    const float t = left;
    left = t - dt;
    if (t - dt <= 0.0f) {
        left = period;
        if (!phase) {
            phase = true;
            if (played) map.SetRumble(intervalStrength[0], 0);
        } else {
            phase = false;
            if (played) map.SetRumble(0, intervalStrength[1]);
        }
    }
}

// 0x177448
void CInputMapManager::Reset() {
    m_buttons.fill(false);
    m_axes.fill(0);
    for (int i = 1; i < kDevices; ++i) {
        for (Digital& b : m_devices[size_t(i)].digital) b = Digital{};
        for (short& a : m_devices[size_t(i)].analog) a = 0;
    }
    Input::Reset();
}

// 0x177520
void CInputMapManager::Clear(short* axes, bool* buttons) {
    Input::Reset();
    Input::Query(1.0f, axes, buttons);
}

// 0x177568: the axes' dead band
void CInputMapManager::Filter(short* axes) {
    for (int i = 0; i < kAxes; ++i)
        if (uint16_t(axes[i] + 0x1ff) < 0x3ff) axes[i] = 0;
}

void CInputMapManager::SetCapture(int device, CInputCaptor* captor) {
    if (unsigned(device - 1) < 11u) m_devices[size_t(device)].captor = captor;
}

CInputCaptor* CInputMapManager::GetCapture(int device) const {
    return unsigned(device - 1) < 11u ? m_devices[size_t(device)].captor : nullptr;
}

bool CInputMapManager::GetDigital(int device, int id) const {
    if (unsigned(device - 1) >= 11u || unsigned(id - 1) >= 0x146u) return false;
    const CDevice& d = m_devices[size_t(device)];
    const int i = id - d.digitalBase;
    return i >= 0 && i < int(d.digital.size()) && d.digital[size_t(i)].down;
}

float CInputMapManager::GetAnalog(int device, int id) const {
    if (unsigned(device - 1) >= 11u) return 0.0f;
    const CDevice& d = m_devices[size_t(device)];
    const int i = id - d.analogBase;
    return i >= 0 && i < int(d.analog.size()) ? float(int(d.analog[size_t(i)])) * 3.0517578e-05f : 0.0f;
}

// CInputMapManager::Write 0x177730. Store only changes, in pad order.
// Normalize camera axes before comparing with the previous recorded state.
bool CInputMapManager::Write(CBitStream& bits, ReplayInput& now, const ReplayInput& previous,
                             bool cameraH, bool cameraV) {
    auto axes = now.axes;
    CameraAxes(axes, cameraH, cameraV);
    size_t analog = 0, digital = 0;
    for (int i = 0; i < kAxes; ++i)
        if (axes[i] != previous.axes[i]) ++analog;
    auto changed = [&](int i) {
        return i % 14 != Input::kStart && now.buttons[0x100 + i] != previous.buttons[0x100 + i];
    };
    for (int i = 0; i < 56; ++i)
        if (changed(i)) ++digital;
    const bool rifle = now.rifle != previous.rifle, point = now.point != previous.point;
    const size_t required = (rifle ? 35 : 0) + (point ? 67 : 0) + (analog ? 3 + 22 * analog : 0) + (digital ? 3 + 8 * digital : 0);
    if (required && bits.Remaining() < required + 3) return false;
    now.axes = axes;
    if (analog) {
        bits.WriteBits(5, 3);
        for (int i = 0; i < kAxes; ++i) {
            if (axes[i] == previous.axes[i]) continue;
            bits.WriteBits(i, 5);
            bits.WriteBits(uint16_t(axes[i]), 16);
            bits.WriteBit(--analog != 0);
        }
    }
    if (digital) {
        bits.WriteBits(4, 3);
        for (int i = 0; i < 56; ++i) {
            if (!changed(i)) continue;
            bits.WriteBit(now.buttons[0x100 + i]);
            bits.WriteBits(i, 6);
            bits.WriteBit(--digital != 0);
        }
    }
    if (rifle) {
        bits.WriteBits(3, 3);
        bits.WriteBits(now.rifle, 32);
    }
    if (point) {
        // The rifle's tag: its word is 0 or has bit 31, a place has bit 30 instead. No place any more: that bit alone.
        const uint64_t word = now.point ? now.point : input::point::set;
        bits.WriteBits(3, 3);
        bits.WriteBits(uint32_t(word >> 32), 32);
        bits.WriteBits(uint32_t(word), 32);
    }
    if (required) bits.WriteBits(0, 3);
    return true;
}

// Read 0x1775a0. Unchanged frames have no input record. Leave the
// following timing tag in place, including on a malformed input group.
bool CInputMapManager::Read(CBitStream& bits, ReplayInput& state, bool multiplayer) {
    const auto start = bits.Position();
    auto next = state;
    while (bits.Remaining() >= 3) {
        const auto tag = bits.ReadBits(3);
        if (tag == 0) {
            state = next;
            return true;
        }
        if (tag == 3 && bits.Remaining() >= 32) {
            const uint32_t word = bits.Read32Bits();
            if (word >> 30 != 1) {
                next.rifle = word;
                continue;
            }
            if (bits.Remaining() < 32) {
                bits.SeekBit(start);
                return false;
            }
            next.point = uint64_t(word) << 32 | bits.Read32Bits();
            if (next.point == input::point::set) next.point = 0;
            continue;
        }
        if (tag != 4 && tag != 5) {
            const bool unchanged = bits.Position() == start + 3 && (tag == 1 || tag == 2 || tag == 6 || (multiplayer && tag == 7));
            bits.SeekBit(start);
            return unchanged;
        }
        do {
            if (bits.Remaining() < (tag == 5 ? 22u : 8u)) {
                bits.SeekBit(start);
                return false;
            }
            const bool down = tag == 4 && bits.ReadBit();
            const auto index = bits.ReadBits(tag == 5 ? 5 : 6);
            if (index >= (tag == 5 ? kAxes : 56)) {
                bits.SeekBit(start);
                return false;
            }
            if (tag == 5) next.axes[index] = int16_t(bits.ReadBits(16));
            else next.buttons[0x100 + index] = down;
        } while (bits.ReadBit());
    }
    bits.SeekBit(start);
    return false;
}

// UpdateReplay 0x177d80. The viewer gets the live, unfiltered pads even
// when gameplay input is disabled. Keep the recorded snapshot intact.
void CInputMapManager::UpdateReplay(float dt) {
    ReplayInput live;
    Input::Query(dt, live.axes.data(), live.buttons.data());
    MapViewer(live, dt);
}

void CInputMapManager::MapViewer(const ReplayInput& live, float dt) {
    for (int i = 7; i < kDevices; ++i) {
        auto& device = m_devices[size_t(i)];
        MapDigital(device, live.buttons.data(), m_send, dt);
        MapAnalog(device, live.axes.data(), dt);
    }
}

// 0x177998 (single player, live input)
void CInputMapManager::Update(float dt) {
    if (dt < 0.0001f) return;
    if (!enable) {
        Clear(m_axes.data(), m_buttons.data());
    } else {
        Input::Query(dt, m_axes.data(), m_buttons.data());
        Filter(m_axes.data());
    }
    if (coop::Split() && GetCapture(5) && coop::Index() == 0) {
        // Query consumes button releases. Fan out this single sample before
        // device 5 combines the pad devices for the active HUD.
        const ReplayInput sample = Snapshot();
        coop::ForEachView([&] {
            auto* map = Get();
            const int port = coop::Index();
            map->m_axes.fill(0);
            map->m_buttons.fill(false);
            for (int i = 0; i < 6; ++i) map->m_axes[1 + i] = sample.axes[1 + port * 6 + i];
            for (int i = 0; i < 14; ++i) map->m_buttons[0x100 + i] = sample.buttons[0x100 + port * 14 + i];
            map->Map(dt, map->m_send);
            map->m_rumble[0].Update(*map, dt);
            map->m_rumble[1].Update(*map, dt);
        });
    } else {
        Map(dt, m_send);
        // (the live branch: no replay plays)
        m_rumble[0].Update(*this, dt);
        m_rumble[1].Update(*this, dt);
    }
}

void CInputMapManager::UpdateFrom(const short* axes, const bool* buttons, float dt) {
    if (dt < 0.0001f) return;
    for (int i = 0; i < kAxes; ++i) m_axes[size_t(i)] = axes[i];
    for (int i = 0; i < kButtons; ++i) m_buttons[size_t(i)] = buttons ? buttons[i] : false;
    // 0x177998: recorded events still dispatch while the viewer waits for a release.
    Map(dt, true, true);
    if (IsInPauseMenu()) {  // 0x177d34: allow the options preview during replay pause
        m_rumble[0].Update(*this, dt);
        m_rumble[1].Update(*this, dt);
    }
}

CInputMapManager::CameraInversion CInputMapManager::CameraSettings() {
    if (const auto* second = SecondProfile()) return {second->cameraH != 0, second->cameraV != 0};
    const auto* s = CSettings::Get();
    return {s->cameraH != 0, s->cameraV != 0};
}

void CInputMapManager::Map(float dt, bool send, bool playback) {
    // RecordingSnapshot needs the raw sample for Write. Playback already
    // contains the recorded signs, regardless of the viewer's settings.
    auto axes = m_axes;
    if (!playback) {
        const auto inversion = CameraSettings();
        CameraAxes(axes, inversion.horizontal, inversion.vertical);
    }
    for (int i = 1; i < 7; ++i) {
        MapDigital(m_devices[size_t(i)], m_buttons.data(), send, dt);
        MapAnalog(m_devices[size_t(i)], axes.data(), dt);
    }
}

// 0x178060
void CInputMapManager::MapDigital(CDevice& d, const bool* in, bool send, float dt) {
    if (d.digital.empty()) return;
    const int n = int(d.digital.size());
    bool state[0x100];
    for (int i = 0; i < n; ++i) {
        if (d.type == 5 || d.type == 11) {
            const int first = d.type == 5 ? 1 : 7;
            state[i] = false;
            for (int k = first; k < first + 4; ++k)
                if (m_devices[size_t(k)].digital[size_t(i)].down) state[i] = true;
        } else {
            state[i] = in[i + d.digitalFirst];
        }
    }
    for (int i = 0; i < n; ++i) {
        Digital& b = d.digital[size_t(i)];
        const MButtonMsg msg{d.type, d.digitalBase + i, 0};
        if (b.down != state[i]) {
            if (!state[i]) {
                if (d.captor && send) d.captor->OnButtonUp({msg.device, msg.button, b.count});
                b.count = 0;
                b.timer = 0;
            } else {
                b.count = 0;
                b.timer = m_repeatDelay;
                if (d.captor && send) d.captor->OnButtonDown(msg);
            }
            b.down = state[i];
        }
        if (b.down) {
            b.timer -= dt;
            if (b.timer <= 0.0f) {
                ++b.count;
                b.timer += m_repeatRate;
                if (d.captor && send) d.captor->OnButtonRepeat({msg.device, msg.button, b.count});
            }
        }
    }
}

// 0x1783b8
void CInputMapManager::MapAnalog(CDevice& d, const short* in, float dt) {
    if (d.analog.empty()) return;
    const int n = int(d.analog.size());
    short v[8];
    for (int i = 0; i < n; ++i) {
        if (d.type == 5 || d.type == 11) {
            const int first = d.type == 5 ? 1 : 7;
            v[i] = 0;
            for (int k = first; k < first + 4; ++k) {
                const short s = m_devices[size_t(k)].analog[size_t(i)];
                if (std::abs(int(v[i])) < std::abs(int(s))) v[i] = s;
            }
        } else {
            v[i] = in[i + d.analogFirst];
        }
    }
    for (int i = 0; i < n; ++i) {
        const short prev = d.analog[size_t(i)];
        d.analog[size_t(i)] = v[i];
        if (d.captor) {
            MAxisMove m;
            m.device = d.type, m.axis = d.analogBase + i;
            m.value = float(int(v[i])) * 3.0517578e-05f;
            m.delta = float(int(v[i]) - int(prev)) * 3.0517578e-05f;
            m.dt = dt;
            d.captor->OnAxisMove(m);
        }
    }
}

}  // namespace fsw::game
