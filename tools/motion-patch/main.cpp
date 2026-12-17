// Feed the decoded simulation channels to generate.py, one mission per process.
#include "import/ps2/scene_pak.h"
#include "interface/crc.h"
#include "game/cinematic.h"
#include "main/fswfile.h"
#include "main/level.h"
#include "main/motion_patch.h"
#include "main/settings.h"
#include "mmi/system.h"

#include <bit>
#include <cmath>
#include <fstream>
#include <iostream>

int main(int argc, char** argv) {
    using namespace fsw;
    static_assert(std::endian::native == std::endian::little);
    if (argc != 4 && argc != 5) return 2;
    MMI::SetBOLTPath(argv[1]);
    ResetFSWFileSystem();
    GameState state;
    std::vector<scene::AnimationSet> sets;
    std::string error;
    if (!LoadLevel(GetPakFilePath(argv[2]).c_str(), state) ||
        !LoadAnimationSets(CurrentLevel()->pak, &sets, &error)) {
        std::cerr << CurrentLevel()->error << error << '\n';
        return 1;
    }
    for (auto& set : sets) {
        if (set.id != CalcStrCRC("soldier")) continue;
        game::CCinematicManager cinema;
        if (!cinema.CacheCinFiles(true) || !cinema.CacheCinFiles(false, argv[2])) return 1;
        const auto cinemaClips = cinema.SoldierClips();
        if (argc == 5) {
            if (std::string_view(argv[4]) != "--patched") return 2;
            // Check every visual track, including channels absent from FSM1.
            auto clips = cinemaClips;
            for (auto& clip : set.anims) clips.push_back(&clip);
            std::vector<scene::Animation> original;
            for (const auto* clip : clips) original.push_back(*clip);
            if (!ApplyMotion(MotionPatch(), set, cinemaClips)) return 1;
            for (size_t i = 0; i < clips.size(); ++i) {
                const auto& visual = set.Visual(clips[i])->tracks;
                const auto& local = original[i].tracks;
                if (visual.size() != local.size()) return 1;
                for (size_t j = 0; j < local.size(); ++j) {
                    if (visual[j].pos != local[j].pos || visual[j].rot != local[j].rot ||
                        std::abs(visual[j].scale) != std::abs(local[j].scale)) {
                        std::cerr << "Visual motion changed in " << argv[2] << " clip " << clips[i]->nameCrc << '\n';
                        return 1;
                    }
                }
            }
        }
        for (auto* clip : cinemaClips) set.anims.push_back(std::move(*clip));
        auto use = scene::SoldierAnimatedBones(set, true);
        std::ofstream out(argv[3], std::ios::binary);
        auto write = [&](auto value) { out.write(reinterpret_cast<const char*>(&value), sizeof(value)); };
        write(uint8_t(CurrentLevel()->pak.Pc() != nullptr));
        for (size_t i = 0; i < set.bones.size(); ++i) {
            auto id = set.bones[i].nameCrc;
            // The two grab locators are only for GPS presentation.
            if (!use[i] || id == CalcStrCRC("Right_Grab_Bone") || id == CalcStrCRC("Left_Grab_Bone")) continue;
            for (const auto& clip : set.anims) {
                const auto& t = clip.tracks.at(i);
                if (t.PosKeys() > 65535 || t.RotKeys() > 65535) return 1;
                write(clip.nameCrc);
                write(id);
                write(uint16_t(t.PosKeys()));
                write(uint16_t(t.RotKeys()));
                write(std::abs(t.scale));
                out.write(reinterpret_cast<const char*>(t.pos.data()), t.pos.size() * 2);
                out.write(reinterpret_cast<const char*>(t.rot.data()), t.rot.size() * 2);
            }
        }
        out.close();
        return out ? 0 : 1;
    }
    return 1;
}
