#pragma once
// The world file of a level (packed in its pak under the level's name): everything that is placed in the level.
//
//   u32 version (22), u32 count, count zero-terminated names, u32 size of the chunks,
//   then {u32 tag, u32 size, data} until the end (CGameWorld::LoadWLD 0x69f200 makes one object per chunk).
#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "import/records.h"

namespace fswth::import {
constexpr uint32_t WorldTag(const char (&t)[5]) {
    return uint32_t(uint8_t(t[0])) << 24 | uint32_t(uint8_t(t[1])) << 16 | uint32_t(uint8_t(t[2])) << 8 | uint8_t(t[3]);
}

struct WorldChunk {
    uint32_t tag;
    fsw::import::xbox::Bytes data;
};
struct WorldChunkInfo {
    uint32_t tag;
    uint32_t size;      // the least a chunk of this kind has
    const char* what;   // the record or the code that takes it
    bool loaded;        // false: the exporter's own, LoadWLD skips it
};
const WorldChunkInfo* FindWorldChunk(uint32_t tag);
// The chunk's data with zeros where its record has no member: the exporters left their memory there.
std::vector<uint8_t> CleanChunk(const WorldChunk& chunk);

struct World {
    static constexpr uint32_t kVersion = 22;
    std::vector<std::string_view> names;  // views into the file
    std::vector<WorldChunk> chunks;
    // False with a reason for a damaged file, an unknown chunk or one that is too short.
    bool read(fsw::import::xbox::Bytes file, std::string* error = nullptr);
};
// A world file of these
struct WorldPart { uint32_t tag; std::vector<uint8_t> data; };
std::vector<uint8_t> WriteWorld(const std::vector<std::string_view>& names, const std::vector<WorldPart>& chunks);
}  // namespace fswth::import
