#pragma once
// Every step's state in small parts, one line a step: which man, which script and which value were the first to go another way on
// one of two machines, or in one of two playbacks. tools/th/stepcmp.py names them.
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace fswth::step_log {

bool Open(const std::filesystem::path &file, size_t nKept = 0);  // nKept: only that many steps, the last before a Flush()
void Write();                                                    // at the end of a step; nothing without an open file
void Flush();

// Written as text only when it is wanted: most steps of a long session never are.
struct Part {
    const char *what;
    const std::string *pMan;
    int index;
    uint32_t id, value;
};
struct Step {
    uint32_t time;
    std::vector<Part> parts;
};
Step Collect();

}  // namespace fswth::step_log
