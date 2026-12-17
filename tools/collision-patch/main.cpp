#include "main/collision_patch.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/settings.h"
#include "mmi/system.h"
#include <fstream>
#include <iostream>

namespace fsw {
std::string_view MotionPatch() { return {}; }
std::span<const char> CollisionPatch(std::string_view) { return {}; }
}

int main(int argc, char** argv) {
    using namespace fsw;
    if (argc != 4) return 2;
    MMI::SetBOLTPath(argv[1]);
    ResetFSWFileSystem();
    GameState state;
    if (!LoadLevel(GetPakFilePath(argv[2]).c_str(), state) || CurrentLevel()->pak.Pc()) return 1;
    InitLevel();
    static game::MissionLevel mission;
    if (!LoadMission(CurrentLevel()->pak, argv[2], false, &mission)) {
        std::cerr << argv[2] << " " << mission.error << '\n';
        return 1;
    }
    // The static prop table refers to nodes in the source scene. Only the
    // footprints and their final world transforms belong in the reference.
    std::erase_if(mission.data.staticProps, [](const auto& p) { return p.node < 0 || p.prototype < 0; });
    for (auto& p : mission.data.staticProps) p.placement = mission.world.World(p.node);
    const auto bytes = PackCollision(mission.data);
    if (bytes.empty()) return 1;
    std::ofstream out(argv[3], std::ios::binary);
    out.write(bytes.data(), bytes.size());
    out.close();
    return out ? 0 : 1;
}
