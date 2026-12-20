#pragma once
// The PC release's extra props (owner 2026-12-15, notes/ASSETS.md section 10). A PC level (a PC install, or a PS2
// install upgraded with the PC release) has a few props the PS2 copy of the level lacks: scenery (Training's denser
// billboard trees and bushes, two hangar decals in Chapter 2) and, in Chapter 5, a parking gate's barriers and sign
// posts that are Havok bodies on the PC. The port runs every level with the PS2 gameplay tables (collision, cover,
// navigation, bodies: fsw/data/collision), so the gate would stand there unbreakable: it is kept out. The scenery is
// drawn with the "PC art" option (fsw/game/pc_options.h). The list (name CRCs) is tools/assets/pc_art_props.py's.

namespace fsw::scene {
class Scene;
}

namespace fsw::game {
// Marks the PC-only props of `level` (Node::pcOnly) in a PC level's freshly built scene
void MarkPcOnlyProps(const char* level, scene::Scene& sc);
// The number of listed props of `level` (all, and the gameplay ones)
int PcOnlyPropCount(const char* level, int* gameplay = nullptr);
}  // namespace fsw::game
