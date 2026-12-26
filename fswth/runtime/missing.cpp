#include "fswth/runtime/missing.h"

#include <algorithm>
#include <cstdio>
#include <mutex>

namespace fswth::missing {

namespace {
struct Entry {
    Kind kind;
    uint32_t id;
    int count;
};
std::mutex s_Lock;
std::vector<Entry> s_Entries;
}  // namespace

void Note(Kind kind, uint32_t id) {
    std::lock_guard<std::mutex> guard(s_Lock);
    const auto it = std::find_if(s_Entries.begin(), s_Entries.end(),
            [&](const Entry &entry) { return entry.kind == kind && entry.id == id; });
    if (it != s_Entries.end())
        it->count++;
    else if (s_Entries.size() < 4096)
        s_Entries.push_back({kind, id, 1});
}

std::vector<std::string> List() {
    static const char *const s_Names[] = {"no text for", "an empty text for", "no sound for", "no bank of waves"};
    std::lock_guard<std::mutex> guard(s_Lock);
    std::vector<std::string> result;
    for (const Entry &entry : s_Entries) {
        char line[64];
        std::snprintf(line, sizeof line, "%s %08x (%d times)", s_Names[entry.kind], entry.id, entry.count);
        result.emplace_back(line);
    }
    return result;
}

}  // namespace fswth::missing
