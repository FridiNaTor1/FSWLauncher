#pragma once
// The corrections of fswth/data/simulation (README.md there): for a unit of the simulation (simulation.h) as a release
// has it, by the number of its data, the same unit as the common game has it.
#include <bit>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "import/simulation.h"

namespace fswth::import {
struct Cinematic;
// The units of a level by part, set and name
using SimKey = std::tuple<SimPart, uint32_t, uint32_t>;
inline SimKey KeyOf(const SimUnit& u) { return {u.part, u.set, u.name}; }

class Corrections {
public:
    // Takes the whole file apart; false when it is damaged.
    bool load(std::span<const uint8_t> file);
    bool empty() const { return m_changed.empty() && m_added.empty(); }
    // The unit instead of a level's `own`; false: it stays as it is.
    bool change(uint32_t level, const SimUnit& own, std::vector<uint8_t>& out) const;
    // Which units the level has, where a copy lacks some or has others
    bool names(uint32_t level, const std::vector<SimUnit>& own, std::vector<SimKey>& out) const;
    const std::vector<uint8_t>* added(uint32_t level, const SimKey& key) const;

    bool hasScenes() const;
    // Of the scenes of a level (simulation.h), by prop
    std::vector<ScenePlace> places(uint32_t level) const;
    void addPlaces(uint32_t level, const std::vector<ScenePlace>& places);

    // For the tool that makes the file: from `own` to `common`, for a level; also from the common game's to themselves.
    bool add(uint32_t level, const std::vector<SimUnit>& own, const std::vector<SimUnit>& common);
    void finish();
    std::vector<uint8_t> save() const;
    struct Sizes { size_t entries = 0, control = 0, differences = 0, plain = 0; };
    std::map<SimPart, Sizes> sizes() const;

private:
    // The base of a correction is what the copy has, a clip's with as many keys as the common one (Stretch).
    struct Entry {
        SimPart part{};
        uint32_t size = 0;
        bool more = false;                   // it makes what another copy has: that one's correction comes next
        std::vector<uint32_t> steps;         // {plain words, words from the base, place in the base (signed, from where the last one ended)}...
        std::vector<uint16_t> differences;   // to the base's words, in steps of 16 bits
        std::vector<uint16_t> plain;
        std::vector<uint16_t> keys;          // Clips: rotations and positions of each track
    };
    static Entry make(SimPart part, std::vector<uint8_t> own, const std::vector<uint8_t>& common);
    static size_t weight(const Entry& e);
    static std::vector<uint8_t> apply(const Entry& e, std::vector<uint8_t> own);
    // The same unit in several levels is there once, unless they make different ones of it: then for each level.
    static uint64_t inLevel(uint32_t level, uint64_t number) { return std::rotl((number ^ level) * 0x9e3779b97f4a7c15, 31); }
    static SimKey inLevel(uint32_t level, const SimKey& key) { return {std::get<0>(key), std::get<1>(key), std::get<2>(key) ^ level * 0x9e3779b1}; }
    struct Wanted { uint32_t level; SimKey key; size_t order; std::vector<uint8_t> own, common; };
    std::map<uint64_t, std::vector<Wanted>> m_wanted;
    size_t m_order = 0;
    std::map<SimKey, std::map<uint32_t, std::vector<uint8_t>>> m_missing;  // by level
    std::map<uint64_t, Entry> m_changed;
    std::map<SimKey, std::vector<uint8_t>> m_added;
};
// The scripts of the scenes: a scene as a unit, `file` being the CRC of its file's name without the ending, and a file
// ("Cinematics/<file>.cin") with the common ones.
SimUnit SceneUnit(const Cinematic& scene, uint32_t file);
bool CorrectScenes(std::vector<uint8_t>& data, uint32_t file, const Corrections& with, std::string* error = nullptr);
// Adds what the scenes of a file say of the props of a level.
bool ReadScenePlaces(std::span<const uint8_t> scenes, const std::vector<StaticProp>& props, std::vector<ScenePlace>& out, std::string* error = nullptr);
// Makes a level the common one. False when it cannot be; the level is then as it was or unusable.
bool CorrectLevel(WldPak& pak, std::string_view level, const Corrections& with, std::string* error = nullptr);
// The file that is built in, and what it says
std::string_view CorrectionsFile();
const Corrections& BuiltInCorrections();
}  // namespace fswth::import
