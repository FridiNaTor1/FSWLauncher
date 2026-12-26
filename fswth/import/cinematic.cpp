#include "import/cinematic.h"

#include <algorithm>
#include <cstring>

#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
bool Fail(std::string* error, std::string what) {
    if (error) *error = std::move(what);
    return false;
}
size_t Align4(size_t n) { return (n + 3) & ~size_t(3); }
template <class T> bool Records(Bytes file, size_t& at, std::vector<T>& out) {
    const int32_t count = I32(file, at);
    if (!Fits(file, at, 4) || count < 0 || !Fits(file, at + 4, uint64_t(count) * sizeof(T))) return false;
    out.resize(size_t(count));
    if (count) std::memcpy(out.data(), file.data() + at + 4, size_t(count) * sizeof(T));
    at += 4 + size_t(count) * sizeof(T);
    return true;
}
}  // namespace

bool CinematicFile::read(Bytes file, std::string* error) {
    *this = {};
    if (I32(file, 0) != 7 || I32(file, 4) < 8) return Fail(error, "not a cinematics file of version 7");
    size_t at = size_t(I32(file, 4));
    for (;;) {
        const int32_t length = I32(file, at);
        if (!Fits(file, at, 4) || length < 0 || !Fits(file, at + 4, size_t(length))) return Fail(error, "the list of names is damaged");
        at += 4;
        if (!length) break;
        const auto* name = reinterpret_cast<const char*>(file.data() + at);
        sources.emplace_back(name, strnlen(name, size_t(length)));
        at += size_t(length);
    }
    std::vector<CinDescriptor> contents;
    if (!Records(file, at, contents)) return Fail(error, "the contents are damaged");
    if (!Records(file, at, soldierIdles) || !Records(file, at, soldierTriggers) || !Records(file, at, civilianIdles) ||
        !Records(file, at, civilianTriggers))
        return Fail(error, "the rules are damaged");
    const int32_t size = I32(file, at);
    if (!Fits(file, at, 4) || size < 0 || !Fits(file, at + 4, uint64_t(size) + 8)) return Fail(error, "the ongoing dialogs are damaged");
    const Bytes dialogs = file.subspan(at + 4, size_t(size));
    at += 4 + size_t(size);
    for (size_t p = 0; p < dialogs.size();) {
        Ongoing o{int32_t(p), {}, {}, {}};
        if (!ReadRecord(Sub(dialogs, p, sizeof o.record), o.record) || o.record.required < 0 || o.record.unrequired < 0 ||
            !Fits(dialogs, p += sizeof o.record, 4 * size_t(o.record.required + o.record.unrequired)))
            return Fail(error, "an ongoing dialog is damaged");
        for (int i = 0; i < o.record.required; ++i, p += 4) o.required.push_back(U32(dialogs, p));
        for (int i = 0; i < o.record.unrequired; ++i, p += 4) o.unrequired.push_back(U32(dialogs, p));
        ongoing.push_back(std::move(o));
    }
    const uint32_t soundAt = U32(file, at), soundSize = U32(file, at + 4);
    at += 8;
    if (soundSize) {
        const size_t waves = (at + 0x7ff) & ~size_t(0x7ff);  // CSoundEngine's stream starts at a sector
        if (soundAt < waves || !Fits(file, soundAt, soundSize)) return Fail(error, "the sound bank does not fit");
        waveBank = file.subspan(waves, soundAt - waves);
        soundBank = file.subspan(soundAt, soundSize);
    }
    for (const CinDescriptor& d : contents) {
        Entry e{d, {}, {}};
        const std::string name = "scene " + std::to_string(entries.size());
        if (d.offset < 0 || d.size < int32_t(sizeof(CinHeader)) || !Fits(file, size_t(d.offset), size_t(d.size))) return Fail(error, name + " does not fit");
        e.block = file.subspan(size_t(d.offset), size_t(d.size));
        CinHeader h;
        ReadRecord(e.block.first(sizeof h), h);
        if (h.lngCount < 0 || h.lngCount > 20) return Fail(error, name + " has " + std::to_string(h.lngCount) + " languages");
        for (int i = 0; i < h.lngCount; ++i) {
            const auto& l = h.languages[i];
            if (l.offset < 0 || l.size < 0 || !Fits(file, size_t(l.offset), size_t(l.size))) return Fail(error, "a text of " + name + " does not fit");
            e.languages.push_back({l.name, file.subspan(size_t(l.offset), size_t(l.size))});
        }
        if (d.ongoing != -1 && !findOngoing(d.ongoing)) return Fail(error, name + " names an ongoing dialog that is not there");
        entries.push_back(std::move(e));
    }
    return true;
}

const CinematicFile::Entry* CinematicFile::find(uint32_t nameCrc) const {
    for (const Entry& e : entries)
        if (e.record.name == nameCrc) return &e;
    return nullptr;
}
const CinematicFile::Ongoing* CinematicFile::findOngoing(int32_t offset) const {
    const auto it = std::lower_bound(ongoing.begin(), ongoing.end(), offset, [](const Ongoing& o, int32_t v) { return o.offset < v; });
    return it != ongoing.end() && it->offset == offset ? &*it : nullptr;
}

bool CinematicFile::open(const Entry& entry, std::string_view language, Cinematic& out, std::string* error) {
    size_t at = 0;
    return open(entry, language, out, at, error);
}

size_t CinematicFile::voices(const Entry& entry) {
    Cinematic scene;
    size_t at = 0;
    return open(entry, "English", scene, at, nullptr) ? at : 0;
}

void CinematicFile::fromPs2(std::vector<uint8_t>& file) {
    CinematicFile all;
    if (!all.read(file)) return;
    for (const Entry& e : all.entries) {
        Cinematic scene;
        size_t at = 0;
        if (open(e, "English", scene, at, nullptr)) CountVariations(std::span(file).subspan(size_t(e.record.offset) + at, e.block.size() - at));
    }
}

bool CinematicFile::unpackClips(std::vector<uint8_t>& file, std::string* error) {
    CinematicFile all;
    if (!all.read(file, error)) return false;
    size_t contents = size_t(I32(file, 4));
    while (const int32_t length = I32(file, contents)) contents += 4 + size_t(length);
    contents += 8;  // the 0 and the number of scenes
    std::vector<uint8_t> added;
    std::vector<std::pair<size_t, CinDescriptor>> moved;
    for (size_t i = 0; i < all.entries.size(); ++i) {
        const Bytes b = all.entries[i].block;
        Cinematic scene;
        if (!open(all.entries[i], "English", scene, error)) return false;
        if (scene.soldierAnims.clips.empty() && scene.civilianAnims.clips.empty()) continue;
        size_t at = Align4(sizeof(CinHeader) + size_t(I32(b, 0)));
        std::vector<uint8_t> out(b.begin(), b.begin() + ptrdiff_t(at));
        for (const AnimationSetFile* set : {&scene.soldierAnims, &scene.civilianAnims}) {
            const size_t head = 16 + set->bones.size() * sizeof(CAnimBone), records = out.size() + head;
            out.insert(out.end(), b.begin() + ptrdiff_t(at), b.begin() + ptrdiff_t(at + head + set->clips.size() * sizeof(CAnimation)));
            at += head + set->clips.size() * sizeof(CAnimation);
            for (size_t k = 0; k < set->clips.size(); ++k) {
                const auto& clip = set->clips[k];
                CAnimation record;
                std::memcpy(&record, &out[records + k * sizeof record], sizeof record);
                const size_t data = out.size();
                out.resize(data + Align4(clip.unpackedSize));
                if (!UnpackClipData(clip, std::span(out).subspan(data, clip.unpackedSize), error)) return false;
                record._PackedSize = record._UnpackedSize = int32_t(out.size() - data);
                record._Flags &= 0x40;
                std::memcpy(&out[records + k * sizeof record], &record, sizeof record);
                at += clip.packedSize;
            }
            at = Align4(at);
        }
        out.insert(out.end(), b.begin() + ptrdiff_t(std::min(at, b.size())), b.end());
        CinDescriptor d = all.entries[i].record;
        d.offset = int32_t(((file.size() + 0x7ff) & ~size_t(0x7ff)) + added.size()), d.size = int32_t(out.size());
        moved.push_back({contents + i * sizeof d, d});
        out.resize((out.size() + 0x7ff) & ~size_t(0x7ff));
        added.insert(added.end(), out.begin(), out.end());
    }
    if (moved.empty()) return true;
    for (const auto& [at, d] : moved) std::memcpy(&file[at], &d, sizeof d);
    file.resize((file.size() + 0x7ff) & ~size_t(0x7ff));
    file.insert(file.end(), added.begin(), added.end());
    return true;
}

bool CinematicFile::open(const Entry& entry, std::string_view language, Cinematic& out, size_t& at, std::string* error) {
    out = {};
    out.nameCrc = entry.record.name;
    const Bytes b = entry.block;
    const int32_t length = I32(b, 0);
    if (length < 0 || !Fits(b, sizeof(CinHeader), size_t(length))) return Fail(error, "the scene's table does not fit");
    const auto* script = reinterpret_cast<const char*>(b.data() + sizeof(CinHeader));
    out.script = {script, strnlen(script, size_t(length))};
    at = Align4(sizeof(CinHeader) + size_t(length));
    size_t used = 0;
    for (AnimationSetFile* set : {&out.soldierAnims, &out.civilianAnims}) {
        if (at > b.size() || !set->read(b.subspan(at), &used, error)) return at > b.size() ? Fail(error, "the scene ends early") : false;
        at = Align4(at + used);
    }
    for (auto* list : {&out.triggers, &out.conditions})
        if (!Records(b, at, *list)) return Fail(error, "the scene's conditions do not fit");
    if (at > b.size()) return Fail(error, "the scene ends early");
    const Language* text = nullptr;
    for (const uint32_t name : {CalcLowerCRC(static_cast<const void*>(language.data()), language.size()), CalcLowerCRC("English")})
        for (const Language& l : entry.languages)
            if (!text && l.name == name && !l.text.empty()) text = &l;
    return ReadVOTable(b.subspan(at), text ? text->text : Bytes{}, out.voice, error);
}
}  // namespace fswth::import
