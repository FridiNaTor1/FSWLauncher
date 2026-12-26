#include "platform/input_frame.h"
#include "platform/tick_rate.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>

namespace fsw::input {

void BuildPs2PadData(const PadState& pad, uint8_t out[32]) {
    std::memset(out, 0, 32);
    out[0] = 0;     // status: ok
    out[1] = 0x79;  // DualShock 2 (id 7), 9 half-words: buttons, sticks, pressures
    out[2] = uint8_t(~(pad.buttons & 0xff));
    out[3] = uint8_t(~(pad.buttons >> 8));
    out[4] = pad.rx;
    out[5] = pad.ry;
    out[6] = pad.lx;
    out[7] = pad.ly;
    std::memcpy(out + 8, pad.pressure, 12);
}

namespace {
void put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i)));
}
uint32_t get32(const uint8_t*& p) {
    const uint32_t x = uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
    p += 4;
    return x;
}
constexpr char kMagic[8] = {'F', 'S', 'W', 'I', 'N', 'P', 'U', 'T'};
// Version 1 stores SDL button numbers from bit 1 onward. Old recordings leave bit 0 clear.
constexpr uint32_t kMousePositionBit = 1;
}  // namespace

std::vector<uint8_t> SerializeFrame(const InputFrame& f) {
    std::vector<uint8_t> v;
    for (const PadState& p : f.pad) {
        v.push_back(p.connected ? 1 : 0);
        v.push_back(uint8_t(p.buttons));
        v.push_back(uint8_t(p.buttons >> 8));
        v.push_back(p.lx);
        v.push_back(p.ly);
        v.push_back(p.rx);
        v.push_back(p.ry);
        v.insert(v.end(), p.pressure, p.pressure + 12);
    }
    v.insert(v.end(), f.kbm.keys, f.kbm.keys + 64);
    put32(v, uint32_t(f.kbm.mouseX));
    put32(v, uint32_t(f.kbm.mouseY));
    put32(v, (f.kbm.mouseButtons & ~kMousePositionBit) | (f.kbm.hasMousePosition ? kMousePositionBit : 0));
    put32(v, uint32_t(f.kbm.wheel));
    return v;
}

size_t SerializedFrameSize() { return SerializeFrame(InputFrame{}).size(); }

bool DeserializeFrame(const uint8_t* data, size_t size, InputFrame* f) {
    if (size < SerializedFrameSize()) return false;
    const uint8_t* p = data;
    for (PadState& s : f->pad) {
        s.connected = *p++ != 0;
        s.buttons = uint16_t(p[0] | p[1] << 8);
        p += 2;
        s.lx = *p++;
        s.ly = *p++;
        s.rx = *p++;
        s.ry = *p++;
        std::memcpy(s.pressure, p, 12);
        p += 12;
    }
    std::memcpy(f->kbm.keys, p, 64);
    p += 64;
    f->kbm.mouseX = int32_t(get32(p));
    f->kbm.mouseY = int32_t(get32(p));
    const uint32_t mouse = get32(p);
    f->kbm.mouseButtons = mouse & ~kMousePositionBit;
    f->kbm.hasMousePosition = (mouse & kMousePositionBit) != 0;
    f->kbm.wheel = int32_t(get32(p));
    return true;
}

bool Recorder::open(const std::filesystem::path& file, int vblankRate, bool headset) {
    close();
    m_headset = headset;
    if (!validTickRate(vblankRate)) return false;
#ifdef _WIN32
    m_file = _wfopen(file.c_str(), L"wb");
#else
    m_file = std::fopen(file.c_str(), "wb");
#endif
    if (!m_file) return false;
    std::vector<uint8_t> head(kMagic, kMagic + 8);
    put32(head, headset ? 4 : vblankRate == 50 ? 1 : 2);
    put32(head, uint32_t(SerializedFrameSize()) + (headset ? 12 : 0));
    if (headset || vblankRate != 50) put32(head, uint32_t(vblankRate));
    std::fwrite(head.data(), 1, head.size(), m_file);
    m_any = false;
    return true;
}

void Recorder::add(uint32_t frame, const InputFrame& input) {
    if (!m_file) return;
    std::vector<uint8_t> bytes = SerializeFrame(input);
    if (m_headset) {
        put32(bytes, input.rifle);
        put32(bytes, uint32_t(input.point));
        put32(bytes, uint32_t(input.point >> 32));
    }
    if (m_any && bytes == m_last) return;
    std::vector<uint8_t> rec;
    put32(rec, frame);
    rec.insert(rec.end(), bytes.begin(), bytes.end());
    std::fwrite(rec.data(), 1, rec.size(), m_file);
    std::fflush(m_file);
    m_last = std::move(bytes);
    m_any = true;
}

void Recorder::close() {
    if (m_file) std::fclose(m_file);
    m_file = nullptr;
}

bool Replay::open(const std::filesystem::path& file) {
    m_records.clear();
    m_frames.clear();
    m_anchors.clear();
    m_resolved = 0;
    m_rate = 50;
#ifdef _WIN32
    std::FILE* f = _wfopen(file.c_str(), L"rb");
#else
    std::FILE* f = std::fopen(file.c_str(), "rb");
#endif
    if (!f) return false;
    std::vector<uint8_t> data;
    uint8_t buf[65536];
    size_t n;
    while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) data.insert(data.end(), buf, buf + n);
    std::fclose(f);
    if (data.size() >= 8 && std::memcmp(data.data(), "FSWROUTE", 8) == 0) return parseRoute(data);
    if (data.size() < 16 || std::memcmp(data.data(), kMagic, 8) != 0) return false;
    const uint8_t* p = data.data() + 8;
    const uint32_t version = get32(p), frameSize = get32(p);
    const uint32_t extra = version == 3 ? 4 : version == 4 ? 12 : 0;
    if (version < 1 || version > 4 || frameSize != SerializedFrameSize() + extra) return false;
    size_t at = 16;
    if (version >= 2) {
        if (data.size() < 20) return false;
        const uint32_t rate = get32(p);
        if (!validTickRate(rate)) return false;
        m_rate = int(rate);
        at = 20;
    }
    while (at + 4 + frameSize <= data.size()) {
        const uint8_t* q = data.data() + at;
        const uint32_t frame = get32(q);
        InputFrame in;
        DeserializeFrame(q, frameSize, &in);
        if (extra) {
            q += frameSize - extra;
            in.rifle = get32(q);
        }
        if (version == 4) {
            in.point = get32(q);
            in.point |= uint64_t(get32(q)) << 32;
        }
        if (!m_records.empty() && frame < m_records.back().first) return false;
        m_records.emplace_back(frame, in);
        at += 4 + frameSize;
    }
    return at == data.size();
}

// A text route: "FSWROUTE" on the first line, then one press per line: `<VBlank> <Button>[+<Button>...] [<frames>]`
// (pad 1 holds the buttons from that VBlank for <frames> VBlanks, default 4, then lets go); '#' starts a comment.
// Buttons: Up Down Left Right Start Select Cross Circle Square Triangle L1 R1 L2 R2 L3 R3; the keyboard and mouse
// (KbmState): Key:<SDL scancode> (held like a button), LMB / RMB / MMB (held), Mouse:<x>,<y> (the pointer moves there,
// window pixels, and stays), Wheel:<n> (the wheel turns by n notches, kept); the sticks LX / LY / RX / RY:<0..255>
// (pad 1's axes, 0x80 the centre, held like a button). Anchors: `<VBlank> Mission` (a mission's first logic tick) and
// `<VBlank> Wait <Class::Callback>` (a script callback the game runs): the lines after an anchor wait for it and move
// by the difference (Replay::Reached).
bool Replay::parseRoute(const std::vector<uint8_t>& data) {
    static const struct { const char* name; uint16_t bit; } kNames[] = {
        {"Up", kUp}, {"Down", kDown}, {"Left", kLeft}, {"Right", kRight}, {"Start", kStart}, {"Select", kSelect},
        {"Cross", kCross}, {"Circle", kCircle}, {"Square", kSquare}, {"Triangle", kTriangle}, {"L1", kL1},
        {"R1", kR1}, {"L2", kL2}, {"R2", kR2}, {"L3", kL3}, {"R3", kR3}};
    std::string text(data.begin(), data.end());
    size_t pos = text.find('\n');
    {
        // the header line: "FSWROUTE" or "FSWROUTE <rate>" (the VBlank rate the route's frame numbers count)
        const size_t end = text.find_first_of("#\n", 8);
        const std::string head = text.substr(8, end == std::string::npos ? std::string::npos : end - 8);
        unsigned rate = 0;
        char extra = 0;
        const int n = std::sscanf(head.c_str(), "%u %c", &rate, &extra);
        if (n != EOF && (n != 1 || !validTickRate(rate))) return false;
        if (n == 1) m_rate = int(rate);
    }
    uint32_t lastEnd = 0;
    int32_t mouseX = 0, mouseY = 0, wheel = 0;  // the pointer and wheel persist between lines
    bool hasMousePosition = false;
    while (pos != std::string::npos && pos < text.size()) {
        const size_t end = text.find('\n', pos + 1);
        std::string line = text.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1);
        pos = end;
        if (const size_t hash = line.find('#'); hash != std::string::npos) line.resize(hash);
        char buttons[128] = {};
        unsigned frame = 0, hold = 4;
        const int n = std::sscanf(line.c_str(), "%u %127s %u", &frame, buttons, &hold);
        if (n <= 0) continue;
        if (n >= 2 && !std::strcmp(buttons, "Mission")) {
            if (frame < lastEnd) return false;
            m_anchors.push_back({m_records.size(), frame, "Mission"});
            continue;
        }
        if (n >= 2 && !std::strcmp(buttons, "Wait")) {
            char name[128] = {};
            if (std::sscanf(line.c_str(), "%*u %*s %127s", name) != 1 || frame < lastEnd) return false;
            m_anchors.push_back({m_records.size(), frame, name});
            continue;
        }
        if (n < 2 || hold == 0 || frame < lastEnd) return false;
        InputFrame in;
        in.pad[0].connected = true;
        for (char* tok = std::strtok(buttons, "+"); tok; tok = std::strtok(nullptr, "+")) {
            bool found = false;
            for (const auto& b : kNames)
                if (!std::strcmp(tok, b.name)) in.pad[0].buttons |= b.bit, found = true;
            int a = 0, b = 0;
            if (std::sscanf(tok, "Key:%d", &a) == 1 && a >= 0 && a < 512) in.kbm.setKey(a, true), found = true;
            else if (std::sscanf(tok, "Mouse:%d,%d", &a, &b) == 2) {
                mouseX = a;
                mouseY = b;
                hasMousePosition = found = true;
            }
            else if (std::sscanf(tok, "Wheel:%d", &a) == 1) wheel += a, found = true;
            else if (std::sscanf(tok, "LX:%d", &a) == 1 && a >= 0 && a < 256) in.pad[0].lx = uint8_t(a), found = true;
            else if (std::sscanf(tok, "LY:%d", &a) == 1 && a >= 0 && a < 256) in.pad[0].ly = uint8_t(a), found = true;
            else if (std::sscanf(tok, "RX:%d", &a) == 1 && a >= 0 && a < 256) in.pad[0].rx = uint8_t(a), found = true;
            else if (std::sscanf(tok, "RY:%d", &a) == 1 && a >= 0 && a < 256) in.pad[0].ry = uint8_t(a), found = true;
            else if (!std::strcmp(tok, "LMB")) in.kbm.mouseButtons |= 1u << 1, found = true;
            else if (!std::strcmp(tok, "MMB")) in.kbm.mouseButtons |= 1u << 2, found = true;
            else if (!std::strcmp(tok, "RMB")) in.kbm.mouseButtons |= 1u << 3, found = true;
            if (!found) return false;
        }
        in.kbm.mouseX = mouseX, in.kbm.mouseY = mouseY, in.kbm.wheel = wheel;
        in.kbm.hasMousePosition = hasMousePosition;
        SetPressuresFromButtons(in.pad[0]);
        m_records.emplace_back(frame, in);
        InputFrame up;
        up.pad[0].connected = true;
        up.kbm.mouseX = mouseX, up.kbm.mouseY = mouseY, up.kbm.wheel = wheel;
        up.kbm.hasMousePosition = hasMousePosition;
        lastEnd = frame + hold;
        m_records.emplace_back(lastEnd, up);
    }
    for (const auto& r : m_records) m_frames.push_back(r.first);
    return !m_records.empty();
}

bool Replay::waitingFor(const char* name) const {
    return m_resolved < m_anchors.size() && m_anchors[m_resolved].name == name;
}

int32_t Replay::Reached(const char* name, uint32_t vblank) {
    if (!waitingFor(name)) return 0;
    const Anchor& a = m_anchors[m_resolved++];
    const int32_t shift = int32_t(vblank) - int32_t(a.frame);
    for (size_t i = a.first; i < m_records.size(); ++i)
        m_records[i].first = uint32_t(std::max<int64_t>(int64_t(m_frames[i]) + shift, vblank));
    return shift;
}

InputFrame Replay::at(uint32_t frame) const {
    // the records after an anchor not met yet wait for their mission
    const auto end = m_resolved < m_anchors.size() ? m_records.begin() + ptrdiff_t(m_anchors[m_resolved].first)
                                                   : m_records.end();
    auto it = std::upper_bound(m_records.begin(), end, frame,
                               [](uint32_t f, const std::pair<uint32_t, InputFrame>& r) { return f < r.first; });
    if (it == m_records.begin()) return InputFrame{};
    return std::prev(it)->second;
}

}  // namespace fsw::input
