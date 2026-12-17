#pragma once
// The mission's main loop (C:/FSW/FSW/Main/MissionHandler.cpp; SLES_531.14), as far as it is ported.
//   RunLevel 0x16d170 (a level, not the shell)  LoadLevel, InitLevel, MissionHandler::Init 0x172c40 (empty), then
//                                FUN_0016ccd0: MissionHandler::Enter, SetupLighting, FreeTMP, while (Process()), Exit
//   MissionHandler::Enter 0x172c48  ZeroSetPrecision, PerMissionInit 0x16a660 (the managers, LoadWLD -> the world's
//                                objects, CCameraManager::Setup, CHUDCmd::SetupFinalize, ...), ZeroTime::Resume
//   MissionHandler::Process 0x172d80  the pause handling, ProcessCommon 0x1732c8 (Input::Update, IFace, CInput::Update,
//                                CSoundEngine / CInteractiveMusic::Update), ProcessGame 0x173980 (CScriptManager::Update,
//                                the camera manager, AI, rules, HUD, subtitles, cinematics, physics, the managers; then
//                                the drawing: projectiles, particles, CSceneManager::RenderAll, GPS, the interfaces,
//                                fades and text, IFace::Render)
//   MissionHandler::Pause 0x1731e8  the sound categories music / effects / speech, ZeroTime::Pause / Resume
// The game's dt: ZeroTime (engine/zero/zero_time.h) measures the frame; the camera's SimUpdate takes this frame's
// step, the HUD and the simulation the step of the previous ProcessGame (CReplayManager +0x130, 33 ms before the first).
// The port's ZeroTime clock is the VBlank counter: 20 ms per frame, as the PS2 at full frame rate.
// Pause: Start with no menu up (CUIInputManagerImp::SendMessage, run by GameFeature::SimulateAll inside ProcessGame)
// opens the pause menu (CUIFunctionHelper::SetupPauseMenu, ui/shell.cpp); a blocking menu pauses ZeroTime and the
// sounds at the next Process and ProcessGame stops; ProcessMenu runs the menus while one is up.
// The port splits each Process into Tick (the 50 Hz logic: ProcessCommon, the simulation half of ProcessGame,
// ProcessMenu) and Render (the camera's VisUpdate, the scene and the menus), so a later renderer can draw at the
// display's rate by interpolating between the previous and the current tick (CCameraManager::PreviousMatrix /
// CurrentMatrix, CGameObject::prevLocal, CAnimObject::prevPose). Today one Tick and one Render run per frame.
#include <string>

struct GameState;
struct CLoadSaveFile;

namespace fsw { class MapZoom; }
namespace MissionHandler {

void Init();
// Enter: false (and the reason in Error()) when the level's world cannot be built
bool Enter(const char* levelName, const char* lightmapPath);
void Tick(fsw::MapZoom* loading = nullptr);
void Pause(bool on);
bool IsPaused();
bool PlayingReplay();
void JumpIntoReplay();
bool QueueReplay(CLoadSaveFile file);
bool CaptureReplay(CLoadSaveFile& file, bool checkpoint = false);
void MarkCheckpointStart(const std::string& snapshot);
const std::string& ReplayStart();
void Shutdown();  // 0x1731d8: Process returns false
void Render(const fsw::MapZoom* loading = nullptr);
bool Process(fsw::MapZoom* loading = nullptr);  // Tick + Render + the frame; false once the platform stops (window closed, --frames)
void Exit();
const std::string& Error();

}  // namespace MissionHandler

// FUN_0016ccd0: Enter, the loop, Exit (false when Enter failed)
bool RunMission(const char* levelName, const char* lightmapPath, fsw::MapZoom& loading);
