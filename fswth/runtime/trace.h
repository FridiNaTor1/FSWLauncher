#pragma once
// What the game did, one JSON object per line, in the words of tools/th/xdbg.py's "trace": the two can be compared.
#include <cstdint>
#include <filesystem>

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {
class CAISoldier;
}

namespace fswth::trace {

bool Open(const std::filesystem::path &file);
void Close();
// A call with one number; nothing without an open file
void Call(const char *function, const char *parameter, std::int64_t value);
void Call(const char *function, const char *parameter, CRC value);
// A man before his step and the random numbers' seeds: tools/th/traces/men.json asks the original for the same
void Man(const char *function, const CAISoldier &man);
void Seeds(const char *function);

}  // namespace fswth::trace
