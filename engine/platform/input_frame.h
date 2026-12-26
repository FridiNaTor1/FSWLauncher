#pragma once
// One VBlank's input as the platform delivers it to the game, and the recorded-input file (--record / --replay).
// Pure code (no SDL): the runtime's pad layer (pad.h) fills InputFrame; tests and route tools use the rest.
//
// PadState is a DualShock 2 as libpad reports it: `buttons` holds the two button bytes of scePadRead's buffer, active
// high (low byte = buffer byte 2: Select 0x01, L3 0x02, R3 0x04, Start 0x08, Up 0x10, Right 0x20, Down 0x40, Left
// 0x80; high byte = byte 3: L2, R2, L1, R1, Triangle, Circle, Cross, Square from 0x01 up), the sticks 0..255 (0x80
// centre, y down) and the 12 pressures. BuildPs2PadData makes the 32-byte buffer (pressure mode, id 0x79) that
// MMI::CONTROLLERDATA::Update reads.
//
// Record file: "FSWINPUT" + u32 version (1) + u32 frame size, then one record per frame whose input differs from the
// previous record: u32 frame (MMI::BOLTVBlankCount at the time), then the frame's bytes (little endian, the layout
// of SerializeFrame). A frame without a record repeats the last one before it. Version 1 files are 50 Hz (PAL
// VBlanks); version 2 adds a u32 VBlank rate (30 or 60) after the frame size. Version 3 adds the rifle word after KBM, version 4
// (a headset's) the place that the hand points at after that. Replay also reads text routes ("FSWROUTE",
// 50 Hz, or "FSWROUTE <rate>"; Replay::parseRoute). The runtime runs a replay at its rate.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fsw::input {

enum PadBit : uint16_t {
    kSelect = 0x0001, kL3 = 0x0002, kR3 = 0x0004, kStart = 0x0008, kUp = 0x0010, kRight = 0x0020, kDown = 0x0040,
    kLeft = 0x0080, kL2 = 0x0100, kR2 = 0x0200, kL1 = 0x0400, kR1 = 0x0800, kTriangle = 0x1000, kCircle = 0x2000,
    kCross = 0x4000, kSquare = 0x8000,
};
// Pressure byte order (buffer bytes 8..19).
enum PressureIndex { kPRight, kPLeft, kPUp, kPDown, kPTriangle, kPCircle, kPCross, kPSquare, kPL1, kPR1, kPL2, kPR2 };

struct PadState {
    bool connected = false;
    uint16_t buttons = 0;
    uint8_t lx = 0x80, ly = 0x80, rx = 0x80, ry = 0x80;
    uint8_t pressure[12] = {};
};

struct KbmState {
    uint8_t keys[64] = {};  // bit per SDL scancode (0..511)
    int32_t mouseX = 0, mouseY = 0;
    uint32_t mouseButtons = 0;
    int32_t wheel = 0;
    bool hasMousePosition = false;  // absolute position supplied by the window or route
    bool key(int scancode) const { return scancode >= 0 && scancode < 512 && (keys[scancode >> 3] >> (scancode & 7)) & 1; }
    // A key or a button of the mouse is down: not Shift or Control alone, and nothing with Alt or the system's key, which are for
    // the window
    bool any() const {
        constexpr int kLeftControl = 224, kLeftAlt = 226, kLeftSystem = 227, kRightAlt = 230, kRightSystem = 231;
        if (key(kLeftAlt) || key(kLeftSystem) || key(kRightAlt) || key(kRightSystem)) return false;
        for (int i = 0; i < kLeftControl / 8; ++i)
            if (keys[i]) return true;
        return mouseButtons != 0;
    }
    void setKey(int scancode, bool down) {
        if (scancode < 0 || scancode >= 512) return;
        if (down) keys[scancode >> 3] |= uint8_t(1u << (scancode & 7));
        else keys[scancode >> 3] &= uint8_t(~(1u << (scancode & 7)));
    }
};

inline constexpr int kPorts = 2;
struct InputFrame {
    PadState pad[kPorts];
    KbmState kbm;
    uint32_t rifle = 0;
    uint64_t point = 0;  // platform/point_input.h
};

// QoL (controller rebinding): which physical button (a PadBit, by position) each pad button comes from. The D-pad
// stays fixed (the menus and the soldier select need it). A map is a permutation, so every button stays reachable.
struct ButtonMap {
    static constexpr int kCount = 12;
    static constexpr uint16_t kBits[kCount] = {kCross, kCircle, kSquare, kTriangle, kL1, kR1, kL2, kR2, kL3, kR3,
                                               kStart, kSelect};
    uint16_t source[kCount] = {kCross, kCircle, kSquare, kTriangle, kL1, kR1, kL2, kR2, kL3, kR3, kStart, kSelect};
    bool identity() const {
        for (int i = 0; i < kCount; ++i)
            if (source[i] != kBits[i]) return false;
        return true;
    }
    bool operator==(const ButtonMap& o) const {
        for (int i = 0; i < kCount; ++i)
            if (source[i] != o.source[i]) return false;
        return true;
    }
    // The pad buttons for the physical ones.
    uint16_t apply(uint16_t physical) const {
        uint16_t out = physical & (kUp | kDown | kLeft | kRight);
        for (int i = 0; i < kCount; ++i)
            if (physical & source[i]) out |= kBits[i];
        return out;
    }
    // Gives row `row` the physical button; the row that had it takes this row's old one (a swap). Returns that row,
    // -1 when nothing moved.
    int bind(int row, uint16_t physical) {
        if (row < 0 || row >= kCount) return -1;
        for (int i = 0; i < kCount; ++i) {
            if (i != row && source[i] == physical) {
                source[i] = source[row];
                source[row] = physical;
                return i;
            }
        }
        source[row] = physical;
        return -1;
    }
};

void BuildPs2PadData(const PadState& pad, uint8_t out[32]);
// The pressure a digital button gets when the device has no analog value for it.
inline void SetPressuresFromButtons(PadState& pad) {
    static const uint16_t kBits[12] = {kRight, kLeft, kUp, kDown, kTriangle, kCircle, kCross, kSquare, kL1, kR1, kL2, kR2};
    for (int i = 0; i < 12; ++i)
        if ((pad.buttons & kBits[i]) && pad.pressure[i] == 0) pad.pressure[i] = 0xff;
}

std::vector<uint8_t> SerializeFrame(const InputFrame& frame);
bool DeserializeFrame(const uint8_t* data, size_t size, InputFrame* frame);
size_t SerializedFrameSize();

class Recorder {
public:
    bool open(const std::filesystem::path& file, int vblankRate = 50, bool headset = false);
    void add(uint32_t frame, const InputFrame& input);  // writes when it differs from the last record
    void close();
    bool isOpen() const { return m_file != nullptr; }
    ~Recorder() { close(); }

private:
    std::FILE* m_file = nullptr;
    std::vector<uint8_t> m_last;
    bool m_any = false, m_headset = false;
};

class Replay {
public:
    bool open(const std::filesystem::path& file);  // reads the whole file
    // The input for `frame`: the last record at or before it (an empty frame before the first).
    InputFrame at(uint32_t frame) const;
    uint32_t lastFrame() const { return m_records.empty() ? 0 : m_records.back().first; }
    size_t records() const { return m_records.size(); }
    // A text route's `<VBlank> Mission` line: the route was made with a mission's first logic tick at that VBlank.
    // The lines after it wait until the caller reports the actual VBlank (MissionStarted, once per mission in
    // order) and then move by the difference, so load times (the map zoom's wall-clock refreshes during I/O)
    // do not shift the presses inside the mission. Returns the shift, or 0 when no anchor is left.
    int32_t MissionStarted(uint32_t vblank) { return Reached("Mission", vblank); }
    // A `<VBlank> Wait <Class::Callback>` line: the same with a script callback as the anchor (a player waits for
    // the lesson's prompt before acting). The game reports each script callback it runs (Reached with its name); the
    // next anchor resolves when the name matches it. Returns the shift (0 when the name is not the next anchor's).
    int32_t Reached(const char* name, uint32_t vblank);
    bool waitingFor(const char* name) const;  // the next unresolved anchor has this name
    size_t anchors() const { return m_anchors.size(); }
    int vblankRate() const { return m_rate; }  // 30, 50 or 60: the rate the input was recorded at

private:
    int m_rate = 50;
    bool parseRoute(const std::vector<uint8_t>& data);  // the text form (tools/routes/*.route)
    std::vector<std::pair<uint32_t, InputFrame>> m_records;
    struct Anchor {
        size_t first;     // the first record after the anchor line
        uint32_t frame;   // the VBlank the route expects
        std::string name; // "Mission" or the script callback's name
    };
    std::vector<Anchor> m_anchors;
    std::vector<uint32_t> m_frames;  // the records' VBlanks as written (MissionStarted moves m_records from these)
    size_t m_resolved = 0;           // anchors already met
};

}  // namespace fsw::input
