#include "import/pc/files.h"
#include "assets/vfs.h"
#include "main/boot.h"
#include "game/input_map.h"
#include "game/players.h"

#include <cstdio>
#include <filesystem>
#include <cstring>
#include <new>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "interface/crc.h"
#include "main/dllreg.h"
#include "main/level.h"
#include "main/mission_handler.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/audio.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "network/session.h"
#include "platform/heap_use.h"
#ifdef __vita__
#include "platform/vita_platform.h"
#include "platform/vita_video.h"
#endif
#include "sound/sound_engine.h"
#include "ui/shell.h"
#include "ui/map_zoom.h"
#include "ui/ui_menu.h"
#include "zero/input.h"

const int aDisplayListSize[kLevelTableSize] = {512, 1024, 1024, 1024, 1024, 896, 1024, 1024,
                                               896, 1024, 1024, 1024, 1024, 1024, 1024, 1024};
const float aFarPlane[kLevelTableSize] = {160, 160, 180, 340, 240, 280, 200, 220, 140, 140, 160, 160, 220, 200, 160, 220};
const char* const kMmiVideoPath = "Bolt/mmividef.blt";

int gDisplayListSize = 0;
float g_PS2farPlane = 0;
int g_TrainingLevel = 0;  // 0x70fd98

namespace MMI {
BOLTLib* mmivideo_Ptr = nullptr;  // 0x70f674
}

namespace {
// Bolt3d options main sets (MMI:: globals; read by the ported parts as they arrive)
uint32_t gMaxLightIntensity = 0;
int gMinVSyncFrames = 0, gMaxOpaqueMeshes = 0, gMaxTranslucentMeshes = 0;
int g_BOLTmemPoolFlag = 0, g_isBOLTNetworkingInit = 0, launchFlag = 0;
}  // namespace

const char* GetDLLToLoad(int level, char* buffer) {
    switch (level) {
    case 0: std::strcpy(buffer, "chapdlls/training.rel"); break;
    case 1: case 2: std::strcpy(buffer, "chapdlls/chapter1.rel"); break;
    case 3: case 4: std::strcpy(buffer, "chapdlls/chapter2.rel"); break;
    case 5: case 6: std::strcpy(buffer, "chapdlls/chapter3.rel"); break;
    case 7: case 8: std::strcpy(buffer, "chapdlls/chapter4.rel"); break;
    case 9: std::strcpy(buffer, "chapdlls/chapter5.rel"); break;
    case 10: case 11: std::strcpy(buffer, "chapdlls/chapter6.rel"); break;
    case 12: case 13: case 14: return nullptr;
    case -1: std::strcpy(buffer, "chapdlls/shell.rel"); break;
    default: break;  // (the original returns the buffer unchanged)
    }
    return buffer;
}

// 0x16e358
void PreConstructorInit() {
    MMI::BootLog("PreConstructorInit: BOLTmemInit: pools 0 (0x18b000) and 1 (0x169b800) of the PS2's 32 MiB are the "
                 "platform heap in the port");
    if (ApplyProgramDefaults()) MMI::BootLog("PreConstructorInit: FSW.BLT of a retail program from 2005-04-21 on: its defaults (subtitles on)");
}

namespace {
// A mission that does not fit in memory (a handheld, a mod's large level) ends in the menu with a message there, not
// with the program: what was saved stays and every other level can still be played. What the load had made goes as
// after a mission.
BootResult RunLevelOrLeave(const char* launchData, const char* rebootPath = nullptr, int rebootReason = 0) {
    try {
        return RunLevel(launchData, rebootPath, rebootReason);
    } catch (const std::bad_alloc&) {
        if (CSettings::Get()->inShell) throw;
    }
    MMI::BootLog("RunLevel: %s: out of memory (%zu KiB of the heap in use), back to the menu", CSettings::Get()->pakPath,
                 fsw::HeapInUse() / 1024);
    fsw::coop::Finish();
    MissionHandler::Exit();
    LeaveMission("menu.port.NoMemory");
    BootResult r;
    char next[0x800];
    if (TakeRebootRequest(next, sizeof next, &r.rebootReason)) r.rebootPath = next;
    return r;
}
}  // namespace

// 0x16e380
BootResult FswMain(const char* launchData) {
    MMI::BOLTOptions |= 0x280;
    MMI::BOLTMaxFiles = 6;
    MMI::BOLTMaxStreams = 0xc;
    MMI::NumAudioReserveStreams = 2;
    MMI::BOLTMaxSfx = 0x140;
    MMI::BOLTStreamBufferSize = 0x8000;
    gDisplayListSize = 0x20000;
    gMaxLightIntensity = 0x40000000;
    g_BOLTmemPoolFlag = 0;
    MMI::AudioSamplePriority = 0;
    gMinVSyncFrames = 1;
    gMaxOpaqueMeshes = 0;
    gMaxTranslucentMeshes = 1;
    MMI::BootLog("main: BOLTOptions 0x%x, BOLTMaxFiles %d, BOLTMaxStreams %d, BOLTMaxSfx %d, display list 0x%x",
                 MMI::BOLTOptions, MMI::BOLTMaxFiles, MMI::BOLTMaxStreams, MMI::BOLTMaxSfx, gDisplayListSize);
    MMI::Bolt3DInit(0x280, 0x200, 0x10, 0x280, 0x1e0, 0x280, 0x1c0, 0x8000);
    // MMI::InitNetworking and the lgaud.irx (USB headset) load: cut (IOP; the platform's network)
    // 0x16e4cc stops before the level loop on bank failure. Report
    // the failed boot step through the native shell like LoadLevel.
    if (!CSoundEngine::Get()->LoadMMASoundBanks()) {
        BootResult failed;
        failed.reachedSeam = true;
        failed.seam = "CSoundEngine::LoadMMASoundBanks";
        return failed;
    }
    MMI::BootLog("seam: MMI::FSBLOOM / FSFOW / STENCIL / FSBLUR::Create: renderer task");
    g_isBOLTNetworkingInit = 0;
    launchFlag = 0;
    MMI::BootLog("seam: CSaveManager::Get: save task");
    g_BOLTmemPoolFlag = 1;
    // the level loop: OpenBOLTLib, RunLevel, FreeLevel, forever
    if (!MMI::mmivideo_Ptr && !fsw::pc::installed()) {
        // mmivideo_Procs 0x4fed80 includes the three MapZoom AudioSample members.
        // Each release has the archive under its region's name.
        auto path = MMI::MakePlatformFilePath(kMmiVideoPath);
        for (const char* name : {"Bolt/mmividus.blt", "Bolt/mmividjp.blt", "Bolt/mmividkr.blt"})
            if (const auto other = MMI::MakePlatformFilePath(name); fsw::assets::IsFile(other)) path = other;
        if (MMI::OpenBOLTLib(&MMI::mmivideo_Ptr, MMI::AudioBOLTProcs(), path.string()))
            MMI::BootLog("MMI::OpenBOLTLib(%s): %u groups", path.string().c_str(), unsigned(MMI::mmivideo_Ptr->groups.size()));
        else
            MMI::BootLog("MMI::OpenBOLTLib(%s): failed", path.string().c_str());
    }
    BootResult r = RunLevelOrLeave(launchData);
    while (!r.reachedSeam && !r.quit && !r.rebootPath.empty()) {
        CSoundEngine::Get()->ResetForLevel();
        FreeLevel();
        ResetUIForLevel();  // (FreeLevel's .data / .bss reload: the UI singletons start over)
        if (const size_t bytes = fsw::HeapInUse()) MMI::BootLog("between levels: %zu KiB of the heap in use", bytes / 1024);
        const std::string path = r.rebootPath;
        r = RunLevelOrLeave(nullptr, path.c_str(), r.rebootReason);
    }
    return r;
}

// 0x16d170
BootResult RunLevel(const char* launchData, const char* rebootPath, int rebootReason) {
    BootResult r;
    MMI::BootLog("seam: VarSys::Init (IFace variable scope): debug interface task");
    const bool fromShell = CSettings::Get()->inShell;
    GameState state;
    if (rebootPath) state.RestoreReboot(rebootPath, rebootReason);
    else state.Restore(launchData);
    CSettings* settings = CSettings::Get();
#ifdef __vita__
    // Change cadence only at level boundaries. Pause menus and
    // cinematics stay on the mission clock.
    const int hz = fsw::vita::levelRate(settings->inShell, fsw::coop::Active(), fsw::vita::traceRate);
    MMI::SetVBlankRate(hz);
    MMI::BootLog("RunLevel: simulation %d Hz", hz);
#endif
    int level;
    if (!settings->inShell) {
        if (settings->levelCRC == CSettings::s_TrainingCRC) {
            level = 0;
            g_TrainingLevel = 1;
        } else {
            // RunLevel indexes the module and display tables one past training.
            const auto* missions = CUIMissionDataManager::Get();
            const unsigned chapter = missions->GetMissionIndex(settings->levelCRC);
            if (chapter >= missions->Count() || chapter + 2 >= kLevelTableSize) {
                r.reachedSeam = true;
                r.seam = "CSettings::GetMissionIndex";
                MMI::BootLog("RunLevel: unknown mission %s", state.pakPath);
                return r;
            }
            settings->missionIndex1000 = int(chapter);
            level = int(chapter) + 1;
            g_TrainingLevel = 0;
        }
    } else {
        if (fsw::coop::Split()) fsw::coop::Configure(fsw::coop::Mode::Solo);
        level = -1;  // (BOLTPoolSetLooseSets(1..3, false): heap pools, see PreConstructorInit)
    }
    MMI::BootLog("RunLevel: level %s (CRC 0x%08x), index %d, in shell %d", state.pakPath, settings->levelCRC, level,
                 settings->inShell ? 1 : 0);
    gDisplayListSize = aDisplayListSize[level + 1] << 10;
    g_PS2farPlane = aFarPlane[level + 1];
    MMI::BootLog("RunLevel: display list %d bytes (seam: MMI::PS2RENDER::AllocateDisplayList, renderer task), far plane %g",
                 gDisplayListSize, double(g_PS2farPlane));
    char dll[256];
    if (GetDLLToLoad(level, dll)) LoadChapterDLL(dll);
    MMI::BootLog("seam: XBVideo::XBVideo + its viewport / camera (g_pTheOneAndOnlyCamera): renderer task");
    MMI::BootLog("seam: ZeroFile::AddPath(\"D:\\\\Audio\"): file system search paths (used by the sound task)");
    Input::Init();
    MMI::BootLog("Input::Init: %d controllers attached (mask 0x%x)", MMI::gNumAttachedControllers, MMI::BOLTActiveControllers);
    MMI::BootLog("seam: Input::SetGamepadChangeHandler(ControllerReconnectManager::ControllerVerify): front-end task");
    g_IsInShell = 0;  // (set to 1 right before the shell loop; Input::Update reads it)
    MMI::BootLog("seam: FontSys::Init: renderer task");
    // Only CUIInputManager::SetDevice(5) is shell-specific. Both
    // branches reach CSoundEngine::Setup at 0x16d55c before loading the pak.
    CSoundEngine::Get()->Setup();
    const std::string pak = GetPakFilePath(InvertCRC(settings->levelCRC) ? InvertCRC(settings->levelCRC) : "shell");
    if (!settings->inShell) {
        // a mission: LoadLevel, InitLevel, MissionHandler::Init, FUN_0016ccd0 (Enter, the loop, Exit)
        const std::string lightmap = LightmapNameForPak(pak.c_str());
        if (!LoadLevel(pak.c_str(), state)) {
            r.reachedSeam = true;
            r.seam = "LoadLevel(" + pak + ")";
            MMI::BootLog("LoadLevel(%s) failed: %s", pak.c_str(), CurrentLevel() ? CurrentLevel()->error.c_str() : "?");
            return r;
        }
        const bool shortened = settings->saveType == 1 || settings->saveType == 2 ||
                               (level == 0 && settings->missionIndex > 0);
        // MapZoom::DisplayLoadingScreen 0x171dc8 stops the motors (KillRumble)
        fsw::game::CInputMapManager::Get()->KillRumble();
        fsw::MapZoom loading(shortened, fsw::MapZoom::QuickLoad(rebootReason, fromShell, false,
                                                               fsw::coop::Cooperative()));
        if (!loading.Init(CurrentLevel()->pak))
            MMI::BootLog("MapZoom: missing or invalid block in %s", pak.c_str());
        if (!loading.ProgressUpdate()) { r.quit = true; return r; }
        if (!InitLevel(&loading)) { r.quit = true; return r; }
        if (!loading.ProgressUpdate()) { r.quit = true; return r; }
        // CRandomManager::ResetSeeds(0x58454c41) before GameFeature::InitAll; after MissionHandler::Init,
        // ShellHandler::Init, CInput::Setup and GameState::FinishRestore every generator again with 0x12345678
        CRandomManager::Get()->ResetSeeds(0x58454c41u);
        MissionHandler::Init();
        CRandomManager::Get()->ResetSeeds(0x12345678u);
        const char* levelName = InvertCRC(settings->levelCRC);
        MMI::BootLog("RunLevel: mission %s (lesson %d), %s", levelName ? levelName : "?", settings->missionIndex,
                     lightmap.c_str());
        if (!RunMission(levelName ? levelName : "", lightmap.c_str(), loading)) {
            r.reachedSeam = true;
            r.seam = "MissionHandler::Enter";
            MMI::BootLog("MissionHandler::Enter failed: %s", MissionHandler::Error().c_str());
            return r;
        }
        // the mission's end: a reboot (the pause menu's Quit: the shell) or the platform stopped
        char next[0x800];
        int reason = 0;
        if (TakeRebootRequest(next, sizeof next, &reason)) {
            r.rebootPath = next;
            r.rebootReason = reason;
        } else {
            r.quit = true;
        }
        return r;
    }
    if (!LoadLevel(pak.c_str(), state)) {
        r.reachedSeam = true;
        r.seam = "LoadLevel(" + pak + ")";
        MMI::BootLog("LoadLevel(%s) failed: %s", pak.c_str(), CurrentLevel() ? CurrentLevel()->error.c_str() : "?");
        return r;
    }
    fsw::MapZoom returning(false, fsw::MapZoom::QuickLoad(rebootReason, fromShell, true, false));
    if (!returning.ProgressUpdate() || !InitLevel(rebootReason ? &returning : nullptr) || !returning.Finish()) {
        r.quit = true;
        return r;
    }
    CRandomManager::Get()->ResetSeeds(0x58454c41u);  // (RunLevel's two reseeds, as for a mission)
    MMI::BootLog("seam: IFace::Init / MissionHandler::Init: mission task (not used by the shell)");
    ShellHandler::Init(true, rebootReason != 0);
    CRandomManager::Get()->ResetSeeds(0x12345678u);
    g_IsInShell = 1;
    RunShell();  // FUN_0016cb80: ShellHandler::Enter, while (Process()), Exit
    g_IsInShell = 0;
    char next[0x800];
    int reason = 0;
    if (TakeRebootRequest(next, sizeof next, &reason)) {
        r.rebootPath = next;
        r.rebootReason = reason;
    } else {
        r.quit = true;
    }
    return r;
}
