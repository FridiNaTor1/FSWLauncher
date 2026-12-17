#pragma once
// The original's boot chain (C:/FSW/FSW/Main/Main.cpp, SLES_531.14), ported in order:
//   PreConstructorInit 0x16e358 -> BOLTmemInit 0x316dc8 (the PS2 heap pools; the port allocates from the platform)
//   main 0x16e380                 Bolt3d options, MMI::Bolt3DInit (-> InitPS2System -> ModuleQuickLoad: the
//                                 loading picture), sound banks, full-screen effects, then per level:
//                                 OpenBOLTLib("Bolt/mmividef.blt"), RunLevel(launchData), FreeLevel
//   RunLevel 0x16d170             GameState / CSettings -> level index (-1: the front end), display list size and
//                                 far plane per level (aDisplayListSize 0x4fd0a8, aFarPlane 0x4fd0e8),
//                                 GetDLLToLoad 0x16cff8 + the chapter DLL (fsw/main/dllreg.h), XBVideo, camera,
//                                 Input::Init, fonts, sound setup, the pak path, LoadLevel, InitLevel, ... shell loop
// What is not ported yet is a named seam: it is logged ("seam: ...") and the chain goes on when later steps do not
// need it; the chain stops at the first step later code depends on (BootResult::seam). Cut (no code): IOP / IRX,
// DNAS (IOPIMAGEFILENAME, shell.rel), MMI::InitNetworking (the platform's network; GameSpy joins with the online task).
#include <cstdint>
#include <string>

struct BootResult {
    bool reachedSeam = false;
    std::string seam;  // the step the chain stopped at
    bool quit = false;            // the platform stopped (window closed, --frames) inside the level
    std::string rebootPath;       // the level ended with a reboot (CUIFunctionHelper::Reboot): the next level's path
    int rebootReason = 0;
};

// Tables of RunLevel, indexed by level index + 1 (index -1 = front end, 0 = training, 1..14 the missions).
inline constexpr int kLevelTableSize = 16;
extern const int aDisplayListSize[kLevelTableSize];  // 0x4fd0a8, KiB
extern const float aFarPlane[kLevelTableSize];       // 0x4fd0e8

// GetDLLToLoad 0x16cff8: the chapter DLL of a level index ("chapdlls/shell.rel" for -1), null when none (12..14).
const char* GetDLLToLoad(int level, char* buffer);

extern int gDisplayListSize;  // MMI::gDisplayListSize, bytes
extern float g_PS2farPlane;
extern int g_TrainingLevel;  // RunLevel: the training level (RenderViewport's denser fog)
extern const char* const kMmiVideoPath;  // FUN_006c5ff8: "Bolt/mmividef.blt"

void PreConstructorInit();
// main 0x16e380 up to the first seam RunLevel cannot pass. `launchData` = the original's launchData (null at power-on).
BootResult FswMain(const char* launchData = nullptr);
BootResult RunLevel(const char* launchData, const char* rebootPath = nullptr, int rebootReason = 0);
