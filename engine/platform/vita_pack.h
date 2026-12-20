#pragma once
// Shared desktop writer / handheld reader. Both targets use little-endian words.
#include "platform/sha256.h"
#include "platform/vita_formats.h"
#include <array>
#include <fstream>
#include <sstream>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fsw::vita {
inline constexpr char version[] = "FSW-VITA-7-" FSW_VITA_PATCH_ID;
inline constexpr char discVersion[] = "FSW-VITA-6-" FSW_VITA_PATCH_ID;
inline constexpr char inventory[] = "vita.manifest";

// Records are SHA-256, space, relative path, newline in bytewise path order.
inline std::string manifest(std::string_view records) {
    return std::string(version) + " " + sha256Hex(records.data(), records.size()) + "\n" + std::string(records);
}

// A hash callback takes the name, or the name and the expected digest: the Vita's boot check uses the second form
// to test presence only (hashing the whole ~2 GB pack on a 444 MHz core took minutes behind a black screen; the
// launcher verifies the full hashes after copying).
template<class Hash>
bool matches(Hash& hash, const std::string& name, const std::string& expected) {
    if constexpr (std::is_invocable_v<Hash&, const std::string&, const std::string&>) return hash(name, expected);
    else return hash(name) == expected;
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
bool verify(std::istream& file, Hash hash) {
    std::string header;
    if (!std::getline(file, header)) return false;
    // Version 7 adds a second graphics cache for PC and Xbox. The PS2-only
    // layout did not change. Require the same motion and collision patches.
    const bool disc = header.starts_with(std::string(discVersion) + " ");
    if (!disc && !header.starts_with(std::string(version) + " ")) return false;
    bool archive = false;
    const bool ok = verifyRecords(file, header.substr(header.find(' ') + 1),
        [&](const std::string& name, const std::string& expected) {
            if (disc && (name.starts_with("Chapters/") || name.starts_with("vita/pc/"))) return false;
            if (name == "FSW.BLT") archive = true;
            return matches(hash, name, expected);
        });
    return ok && (!disc || archive);
}
}
