#pragma once
// A whole profile as one file, for WarriorSpy's cloud save (network/cloud_save.h): the profile, its priorities and scores,
// the saved games of every campaign, those of co-op too, and its replays, each file as it is in the profile's folder. All
// platforms and all copies of the game write the same ones.
//
// "FTHPROF" 0, the bundle's version, the profiles' version, their size, the number of files (all 32 bits, the lowest byte
// first), for each its name's length (8 bits) and name, size (32) and bytes, and at the end the SHA-256 of all before.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

#include "fswth/loadsave/CProfile.h"

namespace fswth::profile_bundle {

inline constexpr uint32_t VERSION = 1;

enum class Result { Done, Failed, Damaged, Newer, Older, NoRoom, Unreadable };

// The profile and where its files are; false: there is none that can be read
struct Source {
    CProfile profile;
    std::filesystem::path folder;
    int64_t saved = 0;  // its newest file, Unix time
};
bool Find(const wchar *name, Source &source);
int64_t GetSaved(const wchar *name);

// These two can work on a thread of their own: they use no part of the game. `bStop` is asked between the files.
using Stop = std::function<bool()>;
// Unreadable: one of the profile's files is there and can't be read now. A bundle without it would replace a whole one.
Result Pack(const Source &source, const std::filesystem::path &bundle, const Stop &bStop = {});
// Everything is checked before the folder counts: Done only for a profile that will load. `folder` is made anew, and is
// gone again after any other answer.
Result Unpack(const std::filesystem::path &bundle, const std::filesystem::path &folder, CProfile &profile, const Stop &bStop = {});

// An unpacked folder becomes the profile of its name. One that is there keeps its files under another folder name, and
// comes back if this fails. What belongs to the device (picture, speakers) stays as it is here.
Result Install(const std::filesystem::path &folder, CProfile profile);

}  // namespace fswth::profile_bundle
