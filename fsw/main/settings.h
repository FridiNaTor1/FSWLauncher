#pragma once
// The game settings singleton and the reboot state (SLES_531.14, [inferred] after MissionHandler.cpp / CSettings,
// GameState after CAmbientSound.cpp), the parts the boot path uses:
//   CSettings::Get 0x1755d8, CSettings::CSettings 0x175410, CSettings::RestoreSettings 0x175a08 (its level part)
//   GameState::GameState 0x1689c8, GameState::Restore 0x168cf0 (null launch data: the defaults)
// RunLevel decides from them which level runs: the pak file's name -> CalcStrCRC -> CSettings +0x1004; "shell"
// (the front end) sets +0x1019. Not ported yet (logged by RunLevel's callers when they need them): the rest of the game
// options block (+0x102c..+0x1044), CUIInputManager / CCheatCodeManager / CProfileManager / CLoadSaveManager /
// CMemcardManager parts of RestoreSettings (saves, replays, the training state), GameState's save / invite parts.
#include <cstdint>
#include <string>

int DefaultSubtitles();  // ui/profile.h

// The defaults of the program build the install's FSW.BLT was made with (FSWBLTHeader, main/fswfile.h), set before the
// game's constructors run (PreConstructorInit). The PAL retail program (SLES_531.14 of 2005-04-21, FSW.BLT dated
// 04/21/05) starts with the subtitles on: its CSettings 0x175410 (+0x103c), CProfile 0x165b50 (+0x38),
// CGameStateInfo 0x48b670 (+0x1c), GameState 0x1689c8 (+0x834), the gOMSavedOptions* constructor (0x1c7ce8) and the
// option blocks in PerMissionInit / ConfirmedLaunchMainMenu store 1 where the review build (03/22/05) stores 0, and
// its DefaultAudioMenu 0x1c8918 turns HUDSubtitleManager on. The later programs of Korea (SLKA_252.64 of 2005-08-18) and
// Japan (SLPM_662.63 of 2006-05-16) do the same. Every other release keeps the review build's defaults.
// True when the retail defaults apply.
bool ApplyProgramDefaults();

class CSettings {
public:
    static CSettings* Get();  // 0x1755d8 (created on first use)
    CSettings();              // 0x175410
    // RestoreSettings 0x175a08, the level part, for a power-on (reboot reason 0): the level name is the pak path's
    // file name (its extension .training / .save / .replay gives the save type); at power-on any level but "shell"
    // becomes "shell"; levelCRC = CalcStrCRC(name); the shell flag (+0x1019) is levelCRC == CalcStrCRC("shell").
    // Other reboot reasons: a .training name is "<level>_<lesson>" (the lesson -> +0x1008); the save / replay /
    // invite parts are not ported yet.
    void RestoreLevel(const char* pakPath, int rebootReason);

    char pakPath[0x800] = {};     // (the port keeps the restored pak path here; the original reads it from CGameStateInfo +0x28)
    int missionIndex1000 = 0;      // +0x1000 ("MissionsData") GetMissionIndex() (zero-based chapter)
    uint32_t levelCRC = 0;        // +0x1004
    int missionIndex = -1;        // +0x1008 (training: the lesson)
    int saveType = 0;             // +0x1014 (0, 1 .save, 2 .replay, 3 .training)
    bool inShell = false;         // +0x1019
    int language = 0;             // +0x101c TLanguage chosen in the language menu (0: none yet)
    float soundLevel = 1.0f;      // +0x1020 options: effects + interface volume (CUIFunctionHelper::AdjustSoundLevel)
    float musicLevel = 1.0f;      // +0x1024 music (AdjustMusicLevel)
    float speechLevel = 1.0f;     // +0x1028 speech (AdjustSpeechLevel)
    int gamma = 250;              // +0x102c (AdjustGammaLevel: does nothing in this build)
    int rumble = 1;               // +0x1030 "RumbleData"
    int cameraV = 0;              // +0x1034 "CameraVData" (0 normal, 1 inverted)
    int cameraH = 0;              // +0x1038 "CameraHData"
    int subtitles = DefaultSubtitles();  // +0x103c "SubtitlesData" (DefaultSubtitles: ui/profile.h)
    int soundType = 1;            // +0x1040 "SoundType" (0 mono, 1 stereo, 2 Dolby)
    int saveReplays = 0;          // +0x1044 "SaveReplays" (CSettings' constructor leaves it as the zeroed memory)
    bool soloFlag = true;         // +0x1018 (1 from the constructor; LoadSoloDeployMenu 1, co-op 0)
    static uint32_t s_TrainingCRC;  // CalcStrCRC("training1")
    static void Destroy();          // tests
};

// The state carried across a "reboot" (level change). Only the defaults are ported: profile "default", level
// "shell.pak" (STR01320).
struct GameState {
    GameState();                    // 0x1689c8
    bool Restore(const char* data); // 0x168cf0: null (power-on): the defaults -> CSettings
    // a reboot inside the port's process (CUIFunctionHelper::Reboot: the shell's SaveSettings path, e.g.
    // "training1_0.training"), in place of the original's saved launch data block
    bool RestoreReboot(const char* path, int rebootReason);
    char profile[0x10] = {};        // +0x00
    char pakPath[0x800] = {};       // +0x10
};
