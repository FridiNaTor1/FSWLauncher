#pragma once
// The state hash of every second with its parts, one JSON object per line, as tools/th/xdbg.py's "hashes" writes the
// original's: "compare_traces" names the first line that differs.
#include <cstdint>
#include <filesystem>

namespace fswth::hash_log {

bool Open(const std::filesystem::path &file);
void Close();
bool IsOpen();
// Nothing without an open file
void Write(uint32_t ragdoll, uint32_t script, uint32_t projectile, uint32_t ai, uint32_t hash);

}  // namespace fswth::hash_log
