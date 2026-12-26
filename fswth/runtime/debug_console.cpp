#include "fswth/runtime/debug_console.h"

#include <iterator>
#include <optional>
#include <sstream>
#include <vector>

#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/runtime/debug_commands.h"
#include "fswth/runtime/debug_overlays.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/utility/CRealtimeTuner.h"

namespace fswth::debug_console {

// What the original's commands and the tuner change and no new mission sets again
struct Values {
    bool animations, debugText, killCamOff, opforKillCam;
    float noBackupAngle, decelTime, maxSpeedBrakeDist;
};
static std::optional<Values> g_Before;

static Values Now() {
    const CCinematicManager &films = CCinematicManager::Get();
    using Drive = CPhysicalVehicleMoveToPoint;
    return {films._bEnableAnimations, films._bCinematicDebug, films._KillCam->_bDisabled, films._KillCam->_bOpforKillcam,
            Drive::NO_BACKUP_ANGLE, Drive::DECEL_TIME, Drive::MAX_SPEED_BRAKE_DIST};
}

static void Change() {
    debug_commands::MarkUsed();
    if (!g_Before)
        g_Before = Now();
}

void Restore() {
    if (!g_Before)
        return;
    CCinematicManager &films = CCinematicManager::Get();
    using Drive = CPhysicalVehicleMoveToPoint;
    films._bEnableAnimations = g_Before->animations;
    films._bCinematicDebug = g_Before->debugText;
    films._KillCam->_bDisabled = g_Before->killCamOff;
    films._KillCam->_bOpforKillcam = g_Before->opforKillCam;
    Drive::NO_BACKUP_ANGLE = g_Before->noBackupAngle;
    Drive::DECEL_TIME = g_Before->decelTime;
    Drive::MAX_SPEED_BRAKE_DIST = g_Before->maxSpeedBrakeDist;
    g_Before.reset();
}

// ---- commands ----

static const char *const OURS[] = {"help", "list", "core", "trigger", "time", "draw", "teleport", "refill", "revive",
        "invincible", "pick-up", "drag", "treat", "explosion", "seed", "set-trigger", "switch", "restart", "kill", "immobilize", "heal", "spawn", "run-to-despawn", "despawn", "view",
        "kill-script-actions", "kill-ai-actions", "restart-order"};

static bool IsOurs(const char *pName) {
    for (const char *pOurs : OURS)
        if (!str::CompareNoCase(pOurs, pName))
            return true;
    return false;
}

// Ours ask themselves. Of the original's, those that only draw may always run; the others not online or in a replay.
static bool Allow(const char *pName, int args) {
    if (IsOurs(pName))
        return true;
    for (const debug_overlays::Overlay &overlay : debug_overlays::All())
        if (!str::CompareNoCase(overlay.name, pName))
            return true;
    const bool bVariable = str::Find(pName, "switch.") || !str::CompareNoCase(pName, "cinematic.animations") ||
                           !str::CompareNoCase(pName, "cinematic.debugtext");
    if (bVariable && args != 2)
        return true;  // only says what it is
    if (!debug_commands::MayChange()) {
        ZeroConsole::Get().Error("not online and not in a replay");
        return false;
    }
    if (str::CompareNoCase(pName, "decal.removeall"))
        Change();
    return true;
}

static void Print(const std::string &text) {
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
        ZeroConsole::Get().Printf("%s", line.empty() ? " " : line.c_str());
}

static void RunOurs(CRC) {
    std::string line;
    for (auto *pNode = ZeroConsole::Get()._CommandLine.GetFirst(); pNode; pNode = pNode->next)
        line += (line.empty() ? "" : " ") + std::string(pNode->info.GetString());
    Print(debug_commands::Run(line));
}

static void DecalCommand(CRC crc) {
    CDecalManager::Get().ConsoleProcess(crc);
}

void Setup() {
    static bool s_bDone;
    if (s_bDone)
        return;
    s_bDone = true;
    ZeroConsole &console = ZeroConsole::Get();
    console.Setup();
    console._pAllow = Allow;
    MissionHandler::ConsoleSetup();
    CPhysicalVehicle::ConsoleSetup();
    CCinematicManager::Get().ConsoleSetup();
    CDecalManager::Get().ConsoleSetup();
    CPhysicalVehicleMoveToPoint::ConsoleSetup();
    console.CreateCmd("decal.removeall", DecalCommand, "no decals any more");  // answered, but made nowhere
    for (const debug_overlays::Overlay &overlay : debug_overlays::All())
        console.CreateVar(overlay.name, overlay.value, overlay.what);
    for (const debug_commands::Switch &s : debug_commands::Switches())
        console.CreateVar((std::string("switch.") + s.name).c_str(), s.value, s.what);
    for (const char *pName : OURS)
        console.CreateCmd(pName, RunOurs, "");
}

bool Knows(const std::string &command) {
    Setup();
    return ZeroConsole::Get()._Commands.Find(ZeroStrT<256>(command.c_str()));
}

std::string Run(const std::string &line) {
    Setup();
    ZeroConsole &console = ZeroConsole::Get();
    console.Printf("%s", " ");  // the mark: the list's oldest lines go away
    auto *pMark = console._Scrollback.GetFirst();
    console.ExecuteCommand(line.c_str());
    std::vector<std::string> said;
    for (auto *pNode = console._Scrollback.GetFirst(); pNode && pNode != pMark; pNode = pNode->next)
        said.push_back(pNode->info.GetString());
    std::string text;
    for (auto it = said.rbegin(); it != said.rend(); ++it)
        if (it != said.rbegin())  // the command itself
            text += *it + "\n";
    return text;
}

// ---- tuner ----

void Tune(InputKeyEvent &event) {
    CRealtimeTuner &tuner = CRealtimeTuner::Get();
    const bool bValue = event._VirtualKey == 0x25 || event._VirtualKey == 0x27;
    if (bValue && tuner._CurSelection.ptr && !tuner._CurSelection.ptr->info->HasChildren()) {
        if (!debug_commands::MayChange())
            return;
        Change();
    }
    CRealtimeTuner::HandleKeyEvent(event);
    tuner.Update(0.0f);
}

}  // namespace fswth::debug_console
