// The common game's scripts for the scenes that a release has in an older version (corrections.h, SimPart::Scenes). The
// clips, the sounds, the mouths and the texts stay the release's; a line it doesn't have is there without any of them.
#include <algorithm>
#include <cstring>
#include <map>
#include <ranges>
#include <set>

#include "import/cinematic.h"
#include "import/corrections.h"
#include "interface/crc.h"

namespace fswth::import {
using namespace fsw::import::xbox;
namespace {
using Data = std::vector<uint8_t>;
void Put(Data& out, uint32_t v) {
    for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> 8 * i));
}
void Put(Data& out, Bytes data) { out.insert(out.end(), data.begin(), data.end()); }
void Align(Data& out, size_t to = 4) { out.resize((out.size() + to - 1) / to * to); }
void Put(Data& out, const std::vector<uint32_t>& list) {
    Put(out, uint32_t(list.size()));
    for (const uint32_t v : list) Put(out, v);
}

struct Reader {
    Bytes data;
    size_t at = 0;
    bool good = true;
    uint32_t u32() {
        good &= Fits(data, at, 4);
        at += 4;
        return good ? U32(data, at - 4) : 0;
    }
    std::vector<uint32_t> list(uint32_t unit = 1) {
        const uint32_t n = u32();
        if (!Fits(data, at, uint64_t(n) * unit * 4)) return good = false, std::vector<uint32_t>{};
        std::vector<uint32_t> out(size_t(n) * unit);
        for (uint32_t& v : out) v = u32();
        return out;
    }
};
}  // namespace

bool ReadScenePlaces(std::span<const uint8_t> scenes, const std::vector<StaticProp>& props, std::vector<ScenePlace>& out, std::string* error) {
    CinematicFile file;
    if (!file.read(scenes, error)) return false;
    std::set<uint32_t> named;
    for (const auto& p : props) named.insert(p.record.name);
    std::set<ScenePlace> places(out.begin(), out.end());
    for (const auto& entry : file.entries) {
        Cinematic scene;
        if (!CinematicFile::open(entry, kTextLanguages[0], scene, error)) return false;
        for (const auto row : std::views::split(scene.script, '\n')) {
            std::vector<uint32_t> cells;  // name, action, actor, move, object, place, ...
            for (const auto cell : std::views::split(row, ',')) cells.push_back(CalcLowerCRC(std::string(cell.begin(), cell.end()).c_str()));
            if (cells.size() < 2 || cells[1] == CalcLowerCRC("SOUND_ATTACHED")) continue;
            const bool place = cells.size() > 5 && (cells[1] == CalcLowerCRC("MOVE_TO_LOCATOR") || cells[1] == CalcLowerCRC("ANIMATE_FROM_LOCATOR"));
            for (size_t c = 2; c < cells.size(); ++c)
                if (named.contains(cells[c])) places.insert({cells[c], place && c == 4 ? cells[5] : 0});
        }
    }
    out.assign(places.begin(), places.end());
    return true;
}

SimUnit SceneUnit(const Cinematic& scene, uint32_t file) {
    SimUnit unit{SimPart::Scenes, scene.nameCrc, file, {}};
    // Every line from a multiple of four on: the ones two releases have in common are found again behind a new one
    Data lines;
    for (size_t at = 0; at < scene.script.size();) {
        const size_t end = std::min(scene.script.find('\n', at), scene.script.size() - 1) + 1;
        lines.insert(lines.end(), scene.script.begin() + ptrdiff_t(at), scene.script.begin() + ptrdiff_t(end));
        Align(lines);
        at = end;
    }
    Put(unit.data, uint32_t(lines.size())), Put(unit.data, lines);
    Put(unit.data, scene.triggers), Put(unit.data, scene.conditions);
    Put(unit.data, uint32_t(scene.voice.lines.size()));
    for (const auto& line : scene.voice.lines) Put(unit.data, line.key);
    const std::map<uint32_t, int> ways(scene.voice.variations.begin(), scene.voice.variations.end());
    Put(unit.data, uint32_t(ways.size()));
    for (const auto& [key, count] : ways) Put(unit.data, key), Put(unit.data, uint32_t(count));
    return unit;
}

namespace {
// The scene's block with that script, and its languages' texts
bool Rebuild(const CinematicFile::Entry& entry, const Cinematic& scene, Bytes common, Data& block, std::vector<Data>& texts) {
    Reader r{common};
    const uint32_t size = r.u32();
    if (!Fits(common, 4, size)) return false;
    Data script;
    for (size_t i = 0; i < size; ++i)
        if (common[4 + i]) script.push_back(common[4 + i]);
    r.at += size;
    const auto triggers = r.list(), conditions = r.list(), lines = r.list(), ways = r.list(2);
    if (!r.good || r.at != common.size() || !std::ranges::is_sorted(lines)) return false;

    const Bytes b = entry.block;
    CinHeader head;
    if (!ReadRecord(Sub(b, 0, sizeof head), head)) return false;
    const size_t clips = (sizeof head + size_t(head.csvLen) + 3) & ~size_t(3);
    if (size_t(head.csvLen) > scene.script.size()) script.push_back(0);
    const size_t voices = CinematicFile::voices(entry), lists = 8 + 4 * (scene.triggers.size() + scene.conditions.size());
    if (!voices || voices < clips + lists) return false;
    head.csvLen = int32_t(script.size());
    block.resize(sizeof head);
    std::memcpy(block.data(), &head, sizeof head);
    Put(block, script), Align(block);
    Put(block, b.subspan(clips, voices - lists - clips));
    Put(block, triggers), Put(block, conditions);

    const Bytes table = b.subspan(voices);
    const uint32_t had = U32(table, 4), several = U32(table, 8);
    std::map<uint32_t, uint32_t> own;
    for (uint32_t i = 0; i < had; ++i) own.emplace(U32(table, 16 + size_t(i) * 12), i);
    Put(block, table.first(4)), Put(block, uint32_t(lines.size())), Put(block, uint32_t(ways.size() / 2)), Put(block, 0u);
    for (const uint32_t key : lines) {
        const auto it = own.find(key);
        Put(block, key), Put(block, it == own.end() ? ~0u : U32(table, 16 + size_t(it->second) * 12 + 4)), Put(block, 0u);
    }
    for (const uint32_t v : ways) Put(block, v);
    Put(block, table.subspan(16 + size_t(had) * 12 + size_t(several) * 8));
    for (const auto& language : entry.languages) {
        Data& out = texts.emplace_back();
        if (language.text.empty()) continue;
        std::vector<std::u16string> text;
        size_t used = 0;
        if (!SplitTexts(language.text, had, text, nullptr, &used)) return false;
        for (const uint32_t key : lines) {
            if (const auto it = own.find(key); it != own.end())
                for (const char16_t c : text[it->second]) out.push_back(uint8_t(c)), out.push_back(uint8_t(c >> 8));
            out.push_back(0), out.push_back(0);
        }
        Put(out, language.text.subspan(used));
    }
    return true;
}
}  // namespace

bool CorrectScenes(std::vector<uint8_t>& file, uint32_t name, const Corrections& with, std::string* error) {
    if (!with.hasScenes()) return true;
    CinematicFile all;
    if (!all.read(file, error)) return false;
    size_t contents = size_t(I32(file, 4));
    while (const int32_t length = I32(file, contents)) contents += 4 + size_t(length);
    contents += 8;  // the 0 and the number of scenes
    // What is new goes behind the file, at multiples of a sector
    const size_t end = (file.size() + 0x7ff) & ~size_t(0x7ff);
    Data added;
    std::vector<std::pair<size_t, CinDescriptor>> moved;
    for (size_t i = 0; i < all.entries.size(); ++i) {
        const auto& entry = all.entries[i];
        Cinematic scene;
        if (!CinematicFile::open(entry, "English", scene, error)) return false;
        Data common, block;
        std::vector<Data> texts;
        if (!with.change(name, SceneUnit(scene, name), common)) continue;
        if (!Rebuild(entry, scene, common, block, texts)) {
            if (error) *error = "a scene cannot be brought into the common form";
            return false;
        }
        CinHeader head;
        std::memcpy(&head, block.data(), sizeof head);
        for (size_t k = 0; k < texts.size(); ++k) {
            if (texts[k].empty()) continue;
            head.languages[k].offset = int32_t(end + added.size()), head.languages[k].size = int32_t(texts[k].size());
            Put(added, texts[k]), Align(added, 0x800);
        }
        std::memcpy(block.data(), &head, sizeof head);
        CinDescriptor d = entry.record;
        d.offset = int32_t(end + added.size()), d.size = int32_t(block.size());
        Put(added, block), Align(added, 0x800);
        moved.push_back({contents + i * sizeof d, d});
    }
    if (moved.empty()) return true;
    for (const auto& [at, d] : moved) std::memcpy(&file[at], &d, sizeof d);
    file.resize(end);
    file.insert(file.end(), added.begin(), added.end());
    return true;
}
}  // namespace fswth::import
