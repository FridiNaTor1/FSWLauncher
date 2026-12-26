#pragma once
// One install, upgraded with other releases (owner decision 2026-12-15, notes/ASSETS.md section 8). The player installs
// one release (the base) and then picks another release they own: the upgrade takes every level, texture, model and
// sound that is measurably better there and adds what the install lacks (the Xbox release has no epilogues, the PC
// and Xbox releases no Epilogue 3), into the same one install folder: no second copy of the game.
//
// The merge rule (why levels and not single files): the runtime reads a level through one importer (the PS2 importer
// for FSW.BLT levels, the PC importer for the PC / Xbox .PAK levels) and the PS2 parity patches (collision, motion,
// one campaign text) are keyed to those importers. Gameplay data (AI, scripts, collision, tuning) must come from ONE
// source per level so behaviour does not change; the textures, models and sounds of a level are inside the same pak /
// wave banks. So the unit of choice is the level: each level comes whole from the release whose copy measures best
// (texture texels over the level's named surfaces, then triangles, then sound rate; tools/assets/inventory.py), and
// the release that supplies the most levels is the install's primary (its shell, menus, movies and text tables).
// Levels the primary lacks come from a PS2 release through the PS2 level import (epilogue3.h: <install>/PS2/). A PC /
// Xbox level cannot be added to an install of another format, so a better PC / Xbox release becomes the primary; it
// never does when that would lose a level. Languages are merged per language (owner decision 2026-12-15, languages.h):
// a language the new primary lacks keeps its text and movies as a language package of its own, and a release that
// does not become the primary still gives the languages / per-language movies the install lacks.
//
// Ten Hammers has the same page and the same rules, but every release has all 20 levels and the textures most of them share
// lie in one file, so there one release gives all the levels: PC over Xbox over PS2, between PS2 releases the one with more
// languages (upgrade_th.cpp has its tables and its plan). What only another release has is kept beside it file by file
// (ExtraFile): the Xbox's two attract films, which the PC has not, the PS2's own attract film, and the undamaged copy of
// a wave bank that GOG ships damaged (notes/th/COPIES.md).
#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "assets.h"
#include "install.h"
#include "languages.h"

namespace fsw::install {

enum class Family { Ps2, Xbox, Pc };  // the PC and Xbox releases share the PC importer's formats
struct Release {
    const char* id;    // "ps2-eu" (review build), "ps2-eu-retail", "ps2-usa", "ps2-japan", "ps2-korea", "pc", "xbox-eu10", "xbox-eu11",
                       // "xbox-usa", "xbox-asia" (fsw_upgrade.ini)
    const char* name;  // "PS2 Europe", ... (for the launcher)
    Family family;
    const Manifest& (*manifest)();
    bool th() const { return isTh(manifest()); }
};
std::span<const Release> releases();  // of both games
const Release* releaseOf(const Manifest& manifest);
const Release* releaseById(std::string_view id);

// The levels in the order of the mission list (fsw/main/level.cpp SetupData).
inline constexpr int kLevelCount = 15;
struct LevelInfo {
    const char* name;   // the runtime's name ("Epilogue3")
    const char* title;  // "Epilogue 3", "Chapter 1" (for the launcher)
    const char* pcPak;  // the PC / Xbox file ("Chapters/DL3.PAK")
    const char* ps2Cin; // the PS2 cinematics file that marks the level on a disc ("CINEMATI/DL3.CIN")
};
extern const LevelInfo kLevels[kLevelCount];
using LevelSet = uint32_t;  // bit i = kLevels[i]
LevelSet levelsOf(const Release& release);
// The text languages a release has ("English", "French", ...): its .lng tables, without the placeholders (under 1 KB)
// and without copies of another table (the Xbox USA disc has the English table under four names).
std::vector<std::string> languagesOf(const Release& release);
// The movie files of a release (Movies/, Attract/, VIDEO/, BOLT/MMIVID*).
size_t moviesOf(const Release& release);

// Measured quality of a family's copy of a level (notes/ASSETS.md section 8 table; tools/assets/inventory.py).
struct LevelQuality {
    uint32_t surfaces = 0;   // named surfaces with a texture
    uint32_t ktexels = 0;    // their texels / 1024
    uint32_t triangles = 0;  // static + skinned, as the importer builds them
};
LevelQuality levelQuality(Family family, int level);
// Surfaces of `level` that both families have and that are bigger in `to` than in `from`.
uint32_t biggerTextures(Family from, Family to, int level);
struct AudioQuality {
    uint32_t rate;     // the rate most sounds have (Hz)
    uint32_t pcm;      // sounds stored as uncompressed PCM
};
AudioQuality audioQuality(Family family);

// What an install is now: its primary release, the PS2 level import, and the upgrade record (fsw_upgrade.ini).
inline constexpr const char* kUpgradeRecord = "fsw_upgrade.ini";
// A file of the install that another release than the primary gave, under that release's name for it. It can stand in the
// place of one of the primary's.
struct ExtraFile {
    std::string path;
    const Release* from = nullptr;
};
std::vector<ExtraFile> extraFiles(const fs::path& dest);  // the record's
struct InstallState {
    const Release* primary = nullptr;   // from the marker (nullptr: no good install)
    const Release* imported = nullptr;  // the PS2 release of <install>/PS2 (nullptr: none)
    LevelSet importedLevels = 0;
    const Release* base = nullptr;      // the release first installed (the record; else the primary)
    std::vector<const Release*> upgradedWith;
    std::array<const Release*, kLevelCount> levelSource{};  // which release each level comes from now
    std::vector<assets::LanguagePack> languages;            // the install's languages (languages.h currentLanguages)
    std::vector<ExtraFile> extras;
};
InstallState installState(const fs::path& dest);

struct Gain {
    enum class Kind { Levels, Textures, Models, Audio, Languages, Movies, Speech, KeptText, LanguageMovies, KeptMovies, KeptFiles, IntactSounds };
    Kind kind = Kind::Levels;
    uint32_t count = 0;               // Levels / Languages: names.size(); Textures: surfaces; Models: levels; Movies, KeptFiles: files; IntactSounds: sounds
    std::vector<std::string> names;   // level titles, language names (Speech, Kept*, LanguageMovies: languages)
    uint32_t from = 0, to = 0;        // Audio: rates (Hz); Models: triangles before / after (all changed levels)
    const Release* source = nullptr;  // where it comes from
};
struct UpgradePlan {
    const Release* source = nullptr;
    bool switchPrimary = false;        // the source becomes the primary (its files replace the old primary's)
    LevelSet importFromSource = 0;     // PS2 levels imported from the source (the primary stays)
    LevelSet keepImported = 0;         // with switchPrimary: PS2 levels kept from `keepFrom`
    const Release* keepFrom = nullptr; // the old primary (a PS2 release) or the old import's release
    bool keepFromPrimary = false;      // keepFrom is the old primary (its files are the PS2 data)
    std::array<const Release*, kLevelCount> levelSource{};  // after the upgrade
    std::vector<LanguagePart> keepLanguages;  // with switchPrimary: parts of the install's languages the source lacks
    std::vector<LanguagePart> addLanguages;   // without: parts of the source's languages the install lacks
    std::vector<ExtraFile> extras;            // after the upgrade; those of the source come from it now
    std::vector<Gain> gains;
    std::string blocked;               // why there is nothing to gain (English; the launcher translates the gains)
    bool worthwhile() const { return !gains.empty(); }
};
// The preview (fast: release tables and the install's markers, nothing decoded).
UpgradePlan planUpgrade(const InstallState& state, const Release& source);
UpgradePlan planUpgradeTh(const InstallState& state, const Release& source);  // Ten Hammers' (planUpgrade calls it)
// The gains as the launcher shows them, in `language` (a kGameLanguages code: ENG, FRE, GER, ITA, SPA; else English).
std::vector<std::string> describeGains(const UpgradePlan& plan, std::string_view language);
std::string nothingToGainText(std::string_view language);
// The upgrade page's headings in `language`: "WHAT YOU'LL GAIN", "UPGRADE COMPLETE: WHAT WAS ADDED".
std::string gainHeading(std::string_view language);
std::string resultHeading(std::string_view language);

// An upgrade source: a disc image, PC folder or GOG installer (checkDisc), or another install folder (an older
// launcher's separate install of another release, plain or packed).
struct UpgradeSource {
    const Release* release = nullptr;
    bool installFolder = false;
    DiscCheck check;
    std::string error;  // when release is nullptr
};
UpgradeSource identifyUpgradeSource(const fs::path& source, bool th = false);  // th: a release of Ten Hammers

// Upgrades the install in `dest` with `source` as planUpgrade says, then packs it (finishPacked). `plan` gets the plan
// that ran (the result summary). Interrupted or failed runs leave the install as it was until the swap; the swap
// moves files within one folder and writes the marker last.
Result upgrade(const fs::path& source, const fs::path& dest, const InstallOptions& options = {},
               const ProgressFn& progress = {}, UpgradePlan* plan = nullptr, std::string* packNote = nullptr);

// ---------------------------------------------------------------- repair (every source the install was made from)
// The record's [sources] keep where each release came from (`<release id> = <path>`: the disc image, PC folder or GOG
// installer the player chose; upgrade() writes them, the first release's comes from the install marker's
// `source_path`). A repair takes every release's files from its own source again.
struct RepairSource {
    const Release* release = nullptr;
    fs::path path;           // recorded (empty: not known; the player chooses it)
    LevelSet levels = 0;     // 0: the primary; else the PS2 levels it gives (<install>/PS2)
};
std::vector<RepairSource> repairSources(const fs::path& dest);
// Check the PS2 import against the upgrade record and its own marker.
// NotInstalled means there is no import and none was expected.
VerifyReport checkImportedLevels(const fs::path& dest, bool hash, const ProgressFn& progress = {});
// quickCheck of the primary plus the PS2 levels: the import's files (sizes) and, for an upgraded install, that the
// import the record lists is there. Damaged lists the import's bad files as "PS2/...". With the files of other releases.
VerifyReport quickCheckAll(const fs::path& dest);
// verify() of the primary and of the files of other releases, each against its own release's list.
VerifyReport verifyAll(const fs::path& dest, const ProgressFn& progress = {});
bool hasUpgradeRecord(const fs::path& dest);
// Repairs `dest` from every source it was made from: the PS2 levels (when the import is missing, incomplete or any of
// its files fails its SHA-256) from the release that gave them, then the primary (when any file fails) from its own
// source, then the pack step. `chosen` are sources the player picked now (each identified, used for its release and
// recorded); the others come from the record. A source that is not known or not there: DiscRejected, the message
// names the release. Nothing damaged: Ok, "Nothing to repair", or the
// levels prepared again when that is all that is missing or old.
Result repair(const fs::path& dest, const std::vector<fs::path>& chosen = {}, const InstallOptions& options = {},
              const ProgressFn& progress = {}, std::string* packNote = nullptr);

// Bytes the files below `dir` take.
uint64_t folderBytes(const fs::path& dir);
// Bytes the install in `dir` takes on disk: folderBytes without the older launchers' per-release install folders
// inside it (legacyInstalls; listed apart on the game page) and an upgrade's stage.
uint64_t installBytes(const fs::path& dir);

// Older launchers kept one folder per release under the install folder (pc/, ps2-usa/, xbox-eu10/, ...). These are
// such folders that hold an install.
std::vector<fs::path> legacyInstalls(const fs::path& installDir);
// When `installDir` holds no install and exactly one legacy folder does (or `preferred` names one), its files move up
// into `installDir` (renames within one folder). True when something moved.
bool migrateLegacyInstall(const fs::path& installDir, const std::string& preferred = {});

}  // namespace fsw::install
