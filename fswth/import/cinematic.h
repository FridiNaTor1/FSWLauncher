#pragma once
// "Cinematics/<level>.cin" and common.cin (CCinematicManager::CacheCinFiles, CCinematicData::StartLoading 0x5795b0 and
// FinishLoading 0x579870): the scripted scenes and conversations of a level.
//
//   i32 7, i32 offset of the contents; the scenes, each a block of whole sectors followed by one per language
//   contents: {i32 length, name}... with a 0 length at the end (sources the exporter lists; the game skips them);
//             i32 count, CinDescriptor[]; i32 count, RuleIdle[], i32 count, RuleTrigger[] for soldiers, the same two for
//             civilians; i32 size, ongoing descriptors; i32 offset and size of the sound bank
//   at the next sector the scenes' wave bank ("cinematic" / "common"), then the sound bank
//   a scene: CinHeader; the scene as a table of comma-separated text; at multiples of four the soldiers' and the
//            civilians' AnimationSet blocks, u32 count and names of the triggers its conditions use, u32 count and the
//            conditions' code, the CVOTable. A language's block: the texts of the voice lines
#include <string>
#include <string_view>
#include <vector>

#include "import/animation.h"
#include "import/records.h"
#include "import/text.h"

namespace fswth::import {
struct Cinematic {
    uint32_t nameCrc = 0;
    std::string_view script;  // the CSV text
    AnimationSetFile soldierAnims, civilianAnims;
    std::vector<uint32_t> triggers;    // CRC
    std::vector<uint32_t> conditions;  // CCinematicData::EvaluateCondition's code
    VOText voice;                      // in the language asked for
};
struct CinematicFile {
    struct Language { uint32_t name; Bytes text; };  // name: CRC of "English", ...
    struct Entry {
        CinDescriptor record;
        Bytes block;
        std::vector<Language> languages;
    };
    struct Ongoing {  // a conversation that goes on while the game does (COngoingDialog)
        int32_t offset;  // what CinDescriptor::ongoing names
        OngoingDescriptor record;
        std::vector<uint32_t> required, unrequired;  // CRC: the speakers
    };
    std::vector<std::string_view> sources;
    std::vector<Entry> entries;
    std::vector<RuleIdle> soldierIdles, civilianIdles;
    std::vector<RuleTrigger> soldierTriggers, civilianTriggers;
    std::vector<Ongoing> ongoing;
    Bytes waveBank, soundBank;
    // `file` must outlive the object.
    bool read(Bytes file, std::string* error = nullptr);
    const Entry* find(uint32_t nameCrc) const;
    const Ongoing* findOngoing(int32_t offset) const;
    // One scene; `language` as in kTextLanguages (English when the file lacks it).
    static bool open(const Entry& entry, std::string_view language, Cinematic& out, std::string* error = nullptr);
    static size_t voices(const Entry& entry);  // where its block has the voice lines; 0: it is damaged
    // A file as the PS2's discs have it -> as the others have it (CountVariations)
    static void fromPs2(std::vector<uint8_t>& file);
    // Unpacks the scenes' clips, so that the game reads them where they lie. The scenes with clips move to the end.
    static bool unpackClips(std::vector<uint8_t>& file, std::string* error = nullptr);

private:
    // `voices`: where the block has the voice lines
    static bool open(const Entry& entry, std::string_view language, Cinematic& out, size_t& voices, std::string* error);
};
}  // namespace fswth::import
