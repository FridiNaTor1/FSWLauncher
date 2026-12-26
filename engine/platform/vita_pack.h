#pragma once
// Shared desktop writer / handheld reader. Both targets use little-endian words.
#include "platform/sha256.h"
#include <array>
#include <fstream>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsw::vita {
inline constexpr char version[] = "FSW-VITA-17-" FSW_VITA_PATCH_ID;
inline constexpr char separateVersion[] = "FSW-VITA-16-" FSW_VITA_PATCH_ID;
inline constexpr char particleVersion[] = "FSW-VITA-15-" FSW_VITA_PATCH_ID;
inline constexpr char blockVersion[] = "FSW-VITA-14-" FSW_VITA_PATCH_ID;
inline constexpr char interiorVersion[] = "FSW-VITA-13-" FSW_VITA_PATCH_ID;
inline constexpr char bodyVersion[] = "FSW-VITA-12-" FSW_VITA_PATCH_ID;
inline constexpr char headVersion[] = "FSW-VITA-11-" FSW_VITA_PATCH_ID;
inline constexpr char coordinateVersion[] = "FSW-VITA-10-" FSW_VITA_PATCH_ID;
inline constexpr char textureVersion[] = "FSW-VITA-9-" FSW_VITA_PATCH_ID;
inline constexpr char shadowVersion[] = "FSW-VITA-8-" FSW_VITA_PATCH_ID;
inline constexpr char previousVersion[] = "FSW-VITA-7-" FSW_VITA_PATCH_ID;
inline constexpr char discVersion[] = "FSW-VITA-6-" FSW_VITA_PATCH_ID;
// Ten Hammers' data folder (data/FSWTH) has its own count.
inline constexpr char thVersion[] = "FSWTH-VITA-1";
inline constexpr char inventory[] = "vita.manifest";

// Records are SHA-256, space, relative path, newline in bytewise path order.
inline std::string manifest(std::string_view records, std::string_view header = version) {
    return std::string(header) + " " + sha256Hex(records.data(), records.size()) + "\n" + std::string(records);
}

// A hash callback takes the name, or the name and the expected digest: the Vita's boot check uses the second form
// to test presence only (hashing the whole ~2 GB pack on a 444 MHz core took minutes behind a black screen; the
// launcher verifies the full hashes after copying).
template<class Hash>
bool matches(Hash& hash, const std::string& name, const std::string& expected) {
    if constexpr (std::is_invocable_v<Hash&, const std::string&, const std::string&>) return hash(name, expected);
    else return hash(name) == expected;
}

// Prepare always rotates an older inventory. During playback, existing
// packs with the same gameplay patches can still use their original
// graphics stream until the owner prepares an updated copy.
enum class PackUse { Prepare, Playback };

// Revision 17 replaced the separate texture and mesh caches of a level
// with one checked stream (fsw/prepared/gxm.h).
inline bool levelStreams(std::string_view header) {
    constexpr std::string_view current = version;
    return header.starts_with(current) && header.size() > current.size() && header[current.size()] == ' ';
}

// Supply a streaming file hash function on either platform. Reject traversal,
// duplicate entries, truncated inventories and incompatible packs before use.
template<class Hash>
bool verifyRecords(std::istream& file, std::string_view expected, Hash hash) {
    std::string line, previous;
    Sha256 digest;
    while (std::getline(file, line)) {
        if (file.eof() || line.size() < 66 || line[64] != ' ') return false;
        auto name = line.substr(65);
        if (name <= previous || name.front() == '/' || name.find_first_of(":\\") != std::string::npos ||
            name.find('\0') != std::string::npos || name.find("..") != std::string::npos ||
            !matches(hash, name, line.substr(0, 64))) return false;
        previous = name;
        line += '\n';
        digest.update(line.data(), line.size());
    }
    return !previous.empty() && file.eof() && !file.bad() && expected == digest.hex();
}

template<class Hash>
bool verify(std::istream& file, Hash hash, PackUse use = PackUse::Prepare, bool* streams = nullptr) {
    std::string header;
    if (!std::getline(file, header)) return false;
    if (streams) *streams = levelStreams(header);
    const auto is = [&](std::string_view prefix) {
        return header.starts_with(prefix) && header.size() > prefix.size() && header[prefix.size()] == ' ';
    };
    const bool old = is(separateVersion) || is(particleVersion) || is(blockVersion) || is(interiorVersion) || is(bodyVersion) || is(headVersion) ||
                     is(coordinateVersion) || is(textureVersion) || is(shadowVersion) || is(previousVersion);
    const bool disc = is(discVersion) || (old && use == PackUse::Prepare);
    if (!disc && !old && !levelStreams(header)) return false;
    bool archive = false;
    const bool ok = verifyRecords(file, header.substr(header.find(' ') + 1),
        [&](const std::string& name, const std::string& expected) {
            if (disc && (name.starts_with("Chapters/") || name.starts_with("vita/pc/") ||
                         name.starts_with("vita/ps2look/"))) return false;
            if (name == "FSW.BLT") archive = true;
            return matches(hash, name, expected);
        });
    return ok && (!disc || archive);
}

// The same for a folder of Ten Hammers; `older`: also one of an earlier version.
template<class Hash>
bool verifyTh(std::istream& file, Hash hash, bool older = false) {
    std::string header;
    if (!std::getline(file, header)) return false;
    const auto end = header.rfind(' ');
    if (end == std::string::npos || (older ? !header.starts_with("FSWTH-VITA-") : header.substr(0, end) != thVersion)) return false;
    return verifyRecords(file, std::string_view(header).substr(end + 1), hash);
}
}
