#include "import/content_number.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <type_traits>

#include "import/leveldata.h"
#include "import/simulation.h"
#include "import/text.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
class Digest {
public:
    void bytes(const void* data, size_t size) {
        const auto* p = static_cast<const uint8_t*>(data);
        for (; size >= 4; p += 4, size -= 4) word(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24);
        for (; size; ++p, --size) word(*p);
    }
    void bytes(Bytes data) { word(uint32_t(data.size())), bytes(data.data(), data.size()); }
    void text(std::string_view s) { word(uint32_t(s.size())), bytes(s.data(), s.size()); }
    template <class T> void add(T v) {
        static_assert(std::is_arithmetic_v<T>);
        if constexpr (std::is_same_v<T, float>) word(v == 0 ? 0 : std::bit_cast<uint32_t>(v));
        else word(uint32_t(v));
    }
    void add(const Vec2& v) { add(v.x), add(v.y); }
    void add(const Vec3& v) { add(v.x), add(v.y), add(v.z); }
    void add(const Vec4& v) { add(v.x), add(v.y), add(v.z), add(v.w); }
    void add(const Matrix& m) {
        for (const auto& row : m.m)
            for (const float v : row) add(v);
    }
    template <class T> void list(const std::vector<T>& v) {
        word(uint32_t(v.size()));
        for (const T& e : v) add(e);
    }
    uint32_t number() const { return uint32_t(m_state ^ m_state >> 32); }

private:
    void word(uint32_t v) { m_state = (m_state ^ v) * 0x100000001b3, m_state ^= m_state >> 29; }
    uint64_t m_state = 0xcbf29ce484222325;
};

// Tables in text form: without spaces and the difference between capitals and small letters, an .ini without comments
void Table(Digest& d, std::string_view text, bool comments) {
    for (size_t at = 0; at < text.size();) {
        const size_t end = std::min(text.find('\n', at), text.size());
        std::string line;
        for (const char c : text.substr(at, end - at)) {
            if ((comments && c == ';') || !c) break;
            if (!std::isspace(uint8_t(c))) line += c >= 'A' && c <= 'Z' ? char(c + 32) : c;
        }
        if (!line.empty()) d.text(line);
        at = end + 1;
    }
}

bool Clips(Digest& d, const AnimationSetFile& file, std::string* error) {
    fsw::scene::AnimationSet set;
    if (!UnpackSet(file, set, error)) return false;
    d.add(file.nameCrc);
    d.add(file.bones.size());
    for (const auto& b : file.bones) {
        d.add(b.nameCrc);
        d.add(b.rot.x), d.add(b.rot.y), d.add(b.rot.z), d.add(b.rot.w);
        d.add(b.pos.x), d.add(b.pos.y), d.add(b.pos.z);
    }
    d.add(file.clips.size());
    for (size_t i = 0; i < file.clips.size() && i < set.anims.size(); ++i) {
        const auto& clip = file.clips[i];
        const auto& a = set.anims[i];
        d.add(clip.nameCrc), d.add(clip.duration), d.add(clip.rootTravel), d.add(clip.rootTravelLength), d.add(clip.primary);
        d.add(a.tracks.size());
        for (const auto& t : a.tracks) {
            d.add(t.scale);
            d.add(t.rot.size()), d.bytes(t.rot.data(), t.rot.size() * 2);
            d.add(t.pos.size()), d.bytes(t.pos.data(), t.pos.size() * 2);
        }
        d.add(a.events.size());
        for (const auto& e : a.events) d.add(e.time), d.add(e.id), d.add(e.arg);
    }
    return true;
}

// Which lines there are and how many versions of one: the soldiers draw one of them.
void Voices(Digest& d, const VOText& voice) {
    d.add(voice.lines.size());
    for (const auto& line : voice.lines) {
        d.add(line.key);
        const auto it = voice.variations.find(line.key);
        d.add(it == voice.variations.end() ? 0 : it->second);
    }
    uint32_t sum = 0;  // the ones without a line of their own, in no order
    for (const auto& [key, count] : voice.variations) sum += (key ^ uint32_t(count)) * 0x9e3779b1;
    d.add(sum);
}

constexpr const char* kTables[] = {
    "ai.ini", "rules.ini", "score.ini", "tanks.ini", "health.ini", "voai.csv", "sides.csv", "feats.csv",
};
}  // namespace

uint32_t ContentNumber::total() const {
    Digest d;
    for (const Part& p : parts) d.add(p.number);
    return d.number();
}

bool AddLevelContent(const WldPak& pak, std::string_view level, ContentNumber& out, std::string* error) {
    std::vector<SimUnit> units;
    if (!ReadSimulation(pak, level, units, error)) return false;
    static constexpr const char* kParts[] = {"world", "cells", "collision", "bodies", "models", "props", "animations", "voices"};
    static_assert(std::size(kParts) == size_t(SimPart::Scenes));  // whose file has a number of its own
    std::array<Digest, std::size(kParts)> parts;
    for (const SimUnit& u : units) {
        Digest& d = parts[size_t(u.part)];
        d.add(u.set), d.add(u.name), d.bytes(Bytes(u.data));
    }
    for (size_t i = 0; i < parts.size(); ++i) out.parts.push_back({kParts[i], parts[i].number()});
    {
        Digest d;
        for (const char* name : kTables) {
            d.text(name);
            if (const auto* file = pak.findFile(name)) Table(d, {reinterpret_cast<const char*>(file->data.data()), file->data.size()}, std::string_view(name).ends_with(".ini"));
        }
        out.parts.push_back({"tables", d.number()});
    }
    {
        ParticleEffects effects;
        if (!effects.read(pak, error)) return false;
        Digest d;
        for (const uint32_t emitter : effects.smoke()) {
            CParticleDesc r = effects.descs[emitter].record;
            r._crcGeometry = r._pRenderer = r._pChainedDesc.offset = r._pNestedDesc.offset = r._pFirstState.offset = 0;
            d.bytes(Bytes(reinterpret_cast<const uint8_t*>(&r), sizeof r));
            size_t steps = 0;
            for (int s = effects.descs[emitter].firstState; s >= 0; s = effects.states[size_t(s)].next, ++steps) {
                CParticleState state = effects.states[size_t(s)].record;
                state._pNextState.offset = 0;
                d.bytes(Bytes(reinterpret_cast<const uint8_t*>(&state), sizeof state));
            }
            d.add(steps);
        }
        out.parts.push_back({"smoke", d.number()});
    }
    {
        // The recorded drives, by their CRCs: the pak's order of files is not the game's business.
        uint32_t sum = 0;
        for (const std::string_view name : pak.names()) {
            if (!name.ends_with(".stream")) continue;
            const auto* file = pak.findFile(name);
            if (!file) continue;
            Digest d;
            d.add(file->crc), d.bytes(file->data);
            sum += d.number();
        }
        out.parts.push_back({"drives", sum});
    }
    return true;
}

bool AddCinematicContent(const CinematicFile& file, ContentNumber& out, std::string* error) {
    Digest d;
    for (const auto* idles : {&file.soldierIdles, &file.civilianIdles}) {
        d.add(idles->size());
        for (const auto& i : *idles) d.add(i.name), d.add(i.parent), d.add(i.inTransition), d.add(i.outTransition), d.add(i.headTweak);
    }
    for (const auto* triggers : {&file.soldierTriggers, &file.civilianTriggers}) {
        d.add(triggers->size());
        for (const auto& t : *triggers) d.add(t.name), d.add(t.inIdle), d.add(t.outIdle);
    }
    for (const auto& entry : file.entries) {
        Cinematic scene;
        if (!CinematicFile::open(entry, "English", scene, error)) return false;
        d.add(scene.nameCrc);
        Table(d, scene.script, false);
        if (!Clips(d, scene.soldierAnims, error) || !Clips(d, scene.civilianAnims, error)) return false;
        d.list(scene.triggers), d.list(scene.conditions);
        Voices(d, scene.voice);
        const auto* ongoing = file.findOngoing(entry.record.ongoing);
        d.add(ongoing != nullptr);
        if (!ongoing) continue;
        d.add(ongoing->record.state), d.add(ongoing->record.time), d.add(ongoing->record.delay);
        d.list(ongoing->required), d.list(ongoing->unrequired);
    }
    out.parts.push_back({"scenes", d.number()});
    return true;
}
}  // namespace fswth::import
