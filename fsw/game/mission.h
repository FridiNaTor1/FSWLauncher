#pragma once
// A mission level's game side (C:/FSW/FSW/Main: GameWorld.cpp, MissionHandler.cpp, LoadPAK.cpp; SLES_531.14), as far
// as it is ported:
//   PerMissionInit 0x16a660 (MissionHandler::Enter)  ... CSceneManager::Setup ... LoadWLD(CSettings+0 = the level
//                                     name) 0x16c510: CPropManager / CParticleManager::Setup, the world memory file
//                                     ("training1") -> LoadGame -> GameSimWorld::LoadAll, ZeroTime::Start ...
//   MissionHandler::Enter 0x172c48    ZeroSetPrecision, PerMissionInit, the frame counters, ZeroTime::Resume;
//                                     FUN_0016ccd0 then calls SetupLighting 0x16b780 and FreeTMP
//   InitLevel's FUN_0016b538          the AnimationSets (AnimDatabaseManager::AddAnimationSet)
// The managers PerMissionInit sets up that are not ported yet are logged as seams (MMI::BootLog).
#include <memory>
#include <string>
#include <vector>

#include "game/objects.h"
#include "game/scene_manager.h"
#include "game/camera.h"
#include "game/draw_poses.h"
#include "game/level_data.h"
#include "game/zero_world.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "scene/anim.h"
#include "scene/scene.h"

namespace fsw::game {

struct MissionLevel {
    MissionLevel() = default;
    ~MissionLevel();
    ZeroWorld world;
    GameSimWorld sim;
    std::vector<scene::AnimationSet> sets;
    LevelData data;  // the level's records, lighting and names (filled by the platform's level loader)
    std::vector<LevelOccluder> drawBoxes;  // prepared graphics only, never used by the simulation
    std::string levelName, error;
    ZeroCamera secondCamera;
    ZeroCamera camera;       // the video camera (ZeroVideo::s_pVideo + 0xd0)
    float farPlane = 160.0f;  // g_PS2farPlane (RunLevel: aFarPlane[level + 1]; the caller sets it)
    float renderStep = 0.0f;  // CSceneManager::RenderAll's step: ProcessGame's frame time (DrawMission uses it once)
    DrawPoses poses;
    // the object of each LitObject (null for objects without a game object of their own, e.g. the world's blocks)
    const CGameObject* ObjectOf(int node) const;
};

// PerMissionInit's game side over a loaded level (`world` holds the templates, `sets` and `data` are filled: the PS2
// loader is fsw::LoadMission, fsw/main/mission_load.h): the managers and the world's objects.
// Standalone level readers omit the live replay stream.
using StartMissionReplay = bool (*)(std::string& error);
bool SetupMission(MissionLevel* out, StartMissionReplay startReplay = nullptr);

// The end of a logic tick: every game object's local matrix and pose become its "previous tick" state (for a renderer
// that draws between ticks; the current state is the scene node's local matrix and the object's pose)
void SaveTickState(MissionLevel& m);

// One picture of the level (the engine scene API): the poses into the bones, the video camera's view (`camera`),
// the scene's objects
void DrawMission(MissionLevel& m, render::DisplayList& list, const render::FrameLayout& layout, scene::RenderStats* st, bool draw = true);
// The humans' own Render (CHuman::Render 0x10a410) on their scene objects: drawn only above alpha 0, below 1 with
// the alpha in the submission colour (DrawMission does this before it renders)
void SetHumanRender(MissionLevel& m);

// The LitObject list as text, one line per object in list order (head first):
//   <index> <kind> <name CRC> <flags> <x> <y> <z>
// (the world position of the object's ZeroObject). tools/pcsx2/litobjects.py writes the same from a savestate.
std::string DumpLitObjects(MissionLevel& m);

}  // namespace fsw::game
