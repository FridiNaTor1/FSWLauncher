// Developer asset trace; see trace.h.
#include "assets/trace.h"

#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <tuple>
#include <set>
#include <vector>
#include "dev_switch.h"

namespace fsw::assettrace {
namespace {
struct State {
    std::mutex lock;
    std::FILE* file = nullptr;
    std::string level = "-";
    std::set<std::tuple<std::string, uint32_t, uint32_t, std::string>> seen;
    std::vector<bool> meshes;
};
State& S() {
    static State s;
    return s;
}
bool Open() {
    static const bool on = [] {
        const char* path = fsw::DevSwitch("FSW_DEV_ASSETTRACE");
        if (!path || !*path) return false;
        S().file = std::fopen(path, "a");
        return S().file != nullptr;
    }();
    return on;
}
void Write(State& s, const char* kind, uint32_t id, uint32_t id2, const char* name) {
    std::fprintf(s.file, "%s\t%s\t%08x\t%08x\t%s\n", kind, s.level.c_str(), id, id2, name ? name : "");
    std::fflush(s.file);
}
}  // namespace

bool Enabled() { return Open(); }

void SetLevel(const char* name) {
    if (!Open()) return;
    State& s = S();
    std::lock_guard<std::mutex> g(s.lock);
    s.level = name && *name ? name : "-";
    s.seen.clear();
    s.meshes.clear();
    Write(s, "level", 0, 0, s.level.c_str());
}

void Note(const char* kind, uint32_t id, uint32_t id2, const char* name) {
    if (!Open()) return;
    State& s = S();
    std::lock_guard<std::mutex> g(s.lock);
    if (!s.seen.emplace(kind, id, id2, name ? name : "").second) return;
    Write(s, kind, id, id2, name);
}

void Line(const char* kind, uint32_t id, uint32_t id2, const char* name) {
    if (!Open()) return;
    State& s = S();
    std::lock_guard<std::mutex> g(s.lock);
    Write(s, kind, id, id2, name);
}

bool FirstMeshUse(int mesh) {
    if (!Open() || mesh < 0) return false;
    State& s = S();
    std::lock_guard<std::mutex> g(s.lock);
    if (size_t(mesh) >= s.meshes.size()) s.meshes.resize(size_t(mesh) + 1);
    if (s.meshes[size_t(mesh)]) return false;
    s.meshes[size_t(mesh)] = true;
    return true;
}
}  // namespace fsw::assettrace
