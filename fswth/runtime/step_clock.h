#pragma once
// Where a step's time goes on the PS Vita (the log's line "parts"): what has passed since the mark before belongs to the
// part that a mark names.

namespace fswth::step_clock {

enum Part { INPUT, SCRIPT, CAMERA, OCCLUDERS, OBJECTS, AI, SPAWN, GROUPS, HAVOK, PHYSICS, EFFECTS, HUD, SOUND, SCENE, DRAW, OVER, MENUS, PRESENT, COUNT };

#ifdef __vita__
void Mark(Part part);
#else
inline void Mark(Part) {}
#endif

}  // namespace fswth::step_clock
