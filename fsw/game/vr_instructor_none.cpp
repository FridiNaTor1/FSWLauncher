#include "game/vr_instructor.h"

namespace fsw::game::instructor {
void dress(CSoldier&) {}
void update() {}
void draw(render::DisplayList&) {}
bool there() { return false; }
bool page(render::DisplayList&, int, float, float, float) { return false; }
void forget() {}
}
