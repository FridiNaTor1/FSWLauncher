#include "game/point.h"

#include "game/players.h"
#include "platform/point_input.h"
#include "script/script_manager.h"

namespace fsw::game::point {
namespace {
uint64_t polled = 0, current = 0;
}

void reset() { polled = current = 0; }
void sample(uint64_t word) { polled = word; }
uint64_t take() { return polled; }
void submit(uint64_t word) { current = input::point::valid(word) ? word : 0; }

std::optional<scene::Vec3> place() {
    // (the first player's, as the mouse)
    if (!current || (coop::Split() && coop::Index())) return {};
    if (script::CScriptManager::Get()->GetAnalogIsLocked(1, true)) return {};
    return input::point::place(current);
}
}  // namespace fsw::game::point
