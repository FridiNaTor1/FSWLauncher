// See pc_art.h.
#include "game/pc_art.h"

#include <cstdint>
#include <unordered_map>

#include "scene/scene.h"

namespace fsw::game {
namespace {
struct Prop {
    const char* level;
    uint32_t name;
    int gameplay;
};
constexpr Prop kProps[] = {
#include "game/pc_art_props.inc"
};
bool SameLevel(const char* a, const char* b) {
    for (; *a && *b; ++a, ++b)
        if ((*a | 0x20) != (*b | 0x20)) return false;
    return *a == *b;
}
}  // namespace

void MarkPcOnlyProps(const char* level, scene::Scene& sc) {
    std::unordered_map<uint32_t, uint8_t> mark;
    for (const Prop& p : kProps)
        if (SameLevel(p.level, level)) mark[p.name] = uint8_t(p.gameplay ? 2 : 1);
    if (mark.empty()) return;
    for (auto& n : sc.nodes) {
        const auto it = mark.find(n.nameCrc);
        if (it != mark.end()) n.pcOnly = it->second;
    }
}

int PcOnlyPropCount(const char* level, int* gameplay) {
    int all = 0, g = 0;
    for (const Prop& p : kProps)
        if (SameLevel(p.level, level)) ++all, g += p.gameplay != 0;
    if (gameplay) *gameplay = g;
    return all;
}
}  // namespace fsw::game
