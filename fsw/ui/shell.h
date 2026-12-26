#pragma once
// The front end's driver and its helpers (SLES_531.14):
//   ShellHandler (C:/FSW/FSW/Main/ShellHandler.cpp 0x316608..: Init / InitSettings / Enter / Process / Exit,
//     StartMusic / StopMusic), ProcessMenuAndWait 0x168180 / MMI_ProcessMenu 0x1682e0 / WaitForZoom 0x168420 and
//     their Waiting / Retry / Yes flags (DoReturn 0x1af0d8, DoRetry 0x1af0f0, DoYes 0x1af100)
//   CUIMenuManagerImplement::ShellInit 0x490580, DisplayCopyrightScreen 0x16d7b8
//   UIMessageBox 0x1e66d8 and the UIMB_* / UIMessageBoxClose family (C:/FSW/FSW/UI/UIMessageBox.cpp)
//   CUIFunctionHelper (MenuHelper.cpp: the CSV function names), CProfileHelper (the profile screens),
//   CUITrainingDataManager::AddTrainingData 0x1d4860
// Each frame of the shell (ShellHandler::Process) is one VBlank (gMinVSyncFrames 1): 20 ms of menu time PAL, 16 / 17 NTSC.
#include <cstdint>
#include <functional>
#include <string>

using UIMBCallback = std::function<void()>;

// UIMessageBox(header, text, flags, button 1, button 2, update, timeout, seconds): the original passes
// (function, int) pairs (UIMBNoParamCallback + a function address for the plain ones); the port binds them.
// Flags: 1 Continue (OK with 2), 2 Cancel, 4 Yes, 8 No, 0x20 the box stays open after a button, 0x40 focus on the
// second button, 0x80 the B button answers (button 2), 0x100 suppress reconnect prompts, 0x200 the memory-card wait.
void UIMessageBox(uint32_t header, uint32_t text, uint32_t flags, UIMBCallback cb1 = {}, UIMBCallback cb2 = {},
                  UIMBCallback update = {}, UIMBCallback timeout = {}, float timeoutSeconds = 0);
bool UIMessageBoxIsSuppressing();  // 0x1e7a10
void UIMessageBoxClose();
void UIMessageBoxReduceCountBy(int n);
void UIMessageBoxSysReset();
// The port's: what became of the options the player has just changed. A box says so when they couldn't be saved, once until
// they can be again; it waits for the next picture, since the page that saves may close right after it.
void UIOptionsSaved(bool saved);
void UIOptionsUpdate();
void UIMB_SysUpdate(float seconds);
void UIMB_Back();
void UIMB_Button1Pressed();
void UIMB_Button2Pressed();

extern int Waiting, Retry, Yes;
void DoReturn();
void DoRetry();
void DoYes();
void ProcessMenuAndWait(bool zoom);
void MMI_ProcessMenu(int frames);
void WaitForZoom();

// CBonusManager 0x1d6790. Returns true on the first unlock for this profile.
bool UnlockBonus(unsigned index);
uint32_t SelectedBonusVideo();

// SaveProfileWithPrompt 0x168448
void SaveProfileWithPrompt(uint32_t header);
enum class Checkpoint;
bool RequestCheckpointSave(Checkpoint point, const char* label = nullptr);
void RefreshHostTimeline(unsigned chapter);
int SelectedReportSlot();
bool ConsumeCheckpointDeployment();
bool CurrentChapterUnlocked();
bool ChapterCRCUnlocked(uint32_t levelCRC);  // IsChapterCRCUnlocked 0x166388 (crc, false)

// CUIFunctionHelper's option setters the profile code uses
void AdjustSoundType(int v);
void SetSubtitles(bool on);
void AdjustReplays(int v);
extern bool HUDSubtitleManager;  // the subtitles switch the HUD reads

namespace ShellHandler {
void Init(bool inShell, bool returning);  // 0x316608 (InitSettings: the data registers)
void Enter();                             // 0x3166c8: CUIMenuManagerImplement::ShellInit
bool Process();                           // 0x316748: one frame; false once a reboot is under way
void Exit();                              // 0x316700
void StartMusic();
void StopMusic();
}  // namespace ShellHandler

// CUIFunctionHelper::Reboot 0x1d2aa8 / GameState::RebootAndLoad: the reboot the shell asked for (the next level's
// launch path, as CSettings::SaveSettings writes it). False when none is pending.
bool TakeRebootRequest(char* pakPath, size_t n, int* reason);
void ReloadTrainingLesson(bool resume = false);
void LoadNextTrainingLesson();
void DeployOnlineMission(uint32_t mission);
// `seconds`: from the box to the partner's leaving; the last eleven are the original's.
void UpdatePartnerWait(bool waiting, uint32_t clockMs, uint32_t seconds = 11);
void OnlinePartnerLeft(bool movieTimeout = false);
void ExitOnlineMission();
void ReloadFailedMission();
// The mission is over, the menu opens with this text (a key of data/text) in a box.
void LeaveMission(const char* notice);
// CUIFunctionHelper::Reboot 0x1d2aa8 with a reason (1: reload the level).
void RequestReboot(int reason);
// CLoadSaveManager::QueueSaveRebootLoad 0x1ac9f0: after a save point's save the level reloads from that save (the
// report slot, or -1 for the chapter's Kilo / Oscar point `point`). Split screen redeploys both players from it.
// Online (CNetManager::RebootForSaves 0x22d330): with the host's save-replays flag both machines reboot into the
// save (the host redeploys with it, the guest waits for that); without it, false: the mission goes on in place.
bool ReloadFromSavePoint(int reportSlot, Checkpoint point);

class CLoadSaveManager;
// The selected profile and its replay list (CLoadSaveManager::Get()).
const char* SelectedReplayProfile();
CLoadSaveManager& UserReplayFiles();
// ListReplays 0x1cebe8 with its A button callback (TradeLaunchReplayList
// passes TradeTransfer). The argument is the selected list index.
void ListReplaysFor(std::function<void(int)> select);
void LoadNextCampaignMission(uint32_t nextLevel);
// launchFlag: a reboot is under way (the shell's and the mission's loops end)
bool RebootPending();

// QoL: the PS2 language menu (LocMenu) is not shown. The shell starts in PickLanguage(preset, system, the install's
// languages): fsw.ini [game] language (0: "system"), else the system's language, else English, else the first one.
void SetPresetLanguage(int language);
// dev only: the FSW_DEV_DEPLOY value for platforms without environment variables (the Vita's fsw.ini [trace] deploy)
void SetDevDeploy(const std::string& spec);
void SetSystemLanguage(int language);  // TLanguage of the system's locale (0: none of the game's)
// Developer (fsw.ini [developer] language_menu = 1): the PS2 language menu as on the disc, for the input routes
// recorded against it (tools/routes).
void SetLanguageMenu(bool show);
// The Audio menu's Language row: switches the text now and keeps the choice for fsw.ini.
void ChangeLanguage(int language);
// fsw.ini's [game] language after an in-game change ("" while the setting was not changed in game).
const char* ChosenLanguageCode();

// The shell's level loop for tests and tools: RunShell runs ShellHandler Init / Enter / Process until a reboot or
// until the platform stops (MMI::WaitVSync false).
void RunShell();
