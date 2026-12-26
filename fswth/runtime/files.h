#pragma once
// The original's file names. D:\ (the disc), Z:\ (the disc's copy on the hard disk) and names without a drive are in
// the installed game's folder; U:\ (saves), T:\ (settings) and Z:\TEMP* are in the user's folder.
// Case does not matter. An installed PS2 disc answers to the same names (fswth/import/ps2disc.h).
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <vector>

#include "engine/media/movie.h"

namespace fsw {
enum class FileRead;  // engine/platform/whole_file.h
}

namespace fswth::files {

// What helps against damaged data
#ifdef __vita__
inline constexpr char REMEDY[] = "Prepare Ten Hammers for the Vita again in the launcher on the PC, and copy the game and its data to the console.";
#else
inline constexpr char REMEDY[] = "Install the game again in the launcher.";
#endif

void SetDataFolder(const std::filesystem::path &folder);
void SetUserFolder(const std::filesystem::path &folder);
const std::filesystem::path &DataFolder();
const std::filesystem::path &UserFolder();

// Where a file is, or would be if it does not exist
std::filesystem::path Resolve(const char *name);
// Unknown: it may be there, but can't be told now: the disk doesn't answer, or who asks may not look
enum class Found { Yes, No, Unknown };
Found Look(const char *name);
bool Exists(const char *name);  // Look says Yes
// Whole: `data` is all of it. Failed: it is or may be there, but what it holds can't be told now. Only after Missing may
// another one be made in its place or its name be struck off a list.
fsw::FileRead Load(const char *name, std::vector<unsigned char> &data);
bool Read(const char *name, std::vector<unsigned char> &data);  // Load says Whole
// Its size and its first bytes, which tell it from another version of the file
bool ReadStart(const char *name, size_t bytes, std::vector<unsigned char> &data, uint64_t &size);
// `size` bytes from `offset` on; nullptr: the file has fewer
std::unique_ptr<char[]> ReadPart(const char *name, uint64_t offset, uint64_t size);
// To read a part at a time; nullptr: there is no such file
std::FILE *Open(const char *name);
// An installed PS2 disc's own form of a movie; nullptr: there is none, or the installed copy is no PS2 disc
std::unique_ptr<fsw::media::Movie> OpenDiscMovie(const char *name, bool clean, char language);
// A movie the launcher has prepared for the Vita's decoder (runtime/vita_film.cpp); nullptr: there is none
std::unique_ptr<fsw::media::Movie> OpenPreparedMovie(const char *name, bool clean, char language);
bool HasPreparedMovie(const char *name);
// Whether the installed copy is a PS2's, its set for the Vita too
bool IsPs2();
// Whether this is a PS2's attract film: a 4:3 picture with its own PRESS START in it
bool IsPs2Attract(const char *name);
// The attract films there are, by their numbers: Attract1.bik, Attract2.bik and 3, a PS2 disc's own (Attract3.bik for
// OpenDiscMovie). A copy can have those of others (the launcher's UPGRADE WITH...).
std::vector<int> GetAttractFilms();
// Whole or not at all: a write that fails leaves the old file. Only in the user's folder.
bool Write(const char *name, const std::vector<unsigned char> &data);
bool Remove(const char *name);

// As long as one lives, or always after WriteBehind(true), files are written and removed behind the game's back, in their
// order (engine/platform/file_writer.h). Read, Exists and Write see what still waits as if it were done already; who asks
// where a user's file is (Resolve, Open) or doesn't write behind itself waits until all is done.
void WriteBehind(bool bAlways);
class Behind {
public:
    Behind();
    ~Behind();
    Behind(const Behind &) = delete;
};
// Files that belong to each other: when one can't be written behind, those after it are left out.
class Together {
public:
    Together();
    ~Together();
    Together(const Together &) = delete;
};
// Whether who writes behind asks the disk only once for what is found, read or written: so it is on the Vita alone (files.cpp)
bool KeepsKnown();
void KeepKnown(bool bKeeps);  // for a test
// Until all is written: before the program ends or goes to the background
void Settle();
// The next file that was to be written behind and couldn't be; without its bytes if there are newer ones
bool TakeFailure(std::filesystem::path &file, std::vector<unsigned char> &data);

}  // namespace fswth::files
