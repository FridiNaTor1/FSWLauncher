#include "fswth/runtime/own_work.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "fswth/runtime/step_log.h"

namespace fswth::own_work {

int g_nScopes;
bool g_bCheck;
static std::map<std::pair<std::string, std::string>, int> g_Changes;
static std::vector<step_log::Step> g_Before;

Scope::Scope(const char *what) : _what(what) {
    if (g_bCheck)
        g_Before.push_back(step_log::Collect());
    g_nScopes++;
}

Scope::~Scope() {
    g_nScopes--;
    if (!g_bCheck || g_Before.empty())
        return;
    const step_log::Step before = std::move(g_Before.back()), after = step_log::Collect();
    g_Before.pop_back();
    const auto tell = [&](const std::string &part) {
        if (!g_Changes[{_what, part}]++)
            std::fprintf(stderr, "own work: %s changes %s at %.3f s\n", _what, part.c_str(), after.time / 1000.0);
    };
    if (before.parts.size() != after.parts.size()) {
        tell("the number of parts");
        return;
    }
    for (size_t i = 0; i < after.parts.size(); i++)
        if (before.parts[i].value != after.parts[i].value)
            tell(after.parts[i].what);
}

int CountChanges() {
    int count = 0;
    for (const auto &[change, times] : g_Changes) {
        std::fprintf(stderr, "own work: %s changed %s %d times\n", change.first.c_str(), change.second.c_str(), times);
        count += times;
    }
    return count;
}

}  // namespace fswth::own_work
