#pragma once
// The PlayStation 2's files under the names of the Xbox's. The disc has the paks and the campaigns in FSW.BLT (the first
// game's BOLT archive, engine/bolt), names cut to eight characters, and the campaigns without their "FSW2_":
//   chapters\OT_oldtownridealong.pak -> OT_OldTo.pak        campaigns\FSW2_MO_MPStart.cam -> MO_MPSta.cam
//   cinematics\OT_oldtownridealong.cin -> CINEMATI\OT_OLDTO.CIN    campaigns\campaigns.ini -> CAMPAIGN\CAMPAIGN.INI
// The films lie in BOLT\\MMIVID??.BLT, picture and sound after each other, and in VIDEO\\*.PSS.
// Its lists of sounds, which the others have not (ps2sound.h), are audio\FSW2ACH1.mma and so on.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "media/movie.h"

namespace fswth::import {
class Ps2Disc {
public:
    Ps2Disc();
    ~Ps2Disc();
    // False when `root` is no installed PS2 disc.
    bool open(const std::filesystem::path& root);
    explicit operator bool() const { return bool(m_lib); }
    // The names are relative to the disc, with \ or /; case does not matter.
    bool exists(std::string_view name) const;
    bool read(std::string_view name, std::vector<uint8_t>& data) const;
    // What tells this file from another version of it: its size and the first bytes as they are stored.
    bool start(std::string_view name, size_t bytes, std::vector<uint8_t>& data, uint64_t& size) const;
    // The file of the disc that has just this; empty for what lies in an archive or has to be changed.
    std::filesystem::path path(std::string_view name) const;
    // The movie the others have as video\NAME.bik. `clean`: without strong language, where the disc has it so too.
    // `language`: the letter the disc names its attract films with.
    std::unique_ptr<fsw::media::Movie> film(std::string_view name, bool clean, char language) const;

private:
    struct Lib;
    struct Found;
    Found find(std::string_view name) const;
    std::unique_ptr<Lib> m_lib;
};

// The discs' attract film: one, in several languages. nullptr: there is none in `root`, which can be any installed copy (one
// that was upgraded with a PS2 disc keeps its film).
std::unique_ptr<fsw::media::Movie> OpenPs2Attract(const std::filesystem::path& root, char language);

// The whole file of an installed copy, whatever it is a copy of (the tools; the game has fswth/runtime/files.h).
std::vector<uint8_t> ReadInstalled(const std::filesystem::path& root, std::string_view name);
bool StartInstalled(const std::filesystem::path& root, std::string_view name, size_t bytes, std::vector<uint8_t>& data, uint64_t& size);
bool ReadStart(const std::filesystem::path& file, size_t bytes, std::vector<uint8_t>& data, uint64_t& size);
}  // namespace fswth::import
