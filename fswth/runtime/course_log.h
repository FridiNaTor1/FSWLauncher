#pragma once
// The course of a mission, one JSON object per step: where the soldiers, the movement cursor and the camera are, the
// camera's shake and the random numbers' seeds. tools/th/coursecmp.py plays the same route on the original and says where the two part.
#include <cstdint>
#include <filesystem>

namespace fswth::course_log {

bool Open(const std::filesystem::path &file);
void Close();
// Other random numbers from that moment of the mission's clock on: the same route with other luck
void SeedAt(uint32_t ms, unsigned int seed);
// After a step of a mission; nothing without an open file
void Write();

}  // namespace fswth::course_log
