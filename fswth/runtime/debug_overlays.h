#pragma once
// What the debug menu can draw over the game: the original's own DebugRender functions, which nothing in its build calls
// any more, and what is not from it (names, threats, ways, cells). Drawing leaves the game as it is: no hash changes.
#include <string>
#include <vector>

#include "fswth/fwd.h"

namespace fswth::debug_overlays {

struct Overlay {
    const char *name;
    bool *value;
    const char *what;
    void (*draw)(ZeroCamera *pCamera);
    bool original;
};
std::vector<Overlay> &All();

// Before the menus are drawn
void Render(ZeroCamera *pCamera);

}  // namespace fswth::debug_overlays
