// A mission of the campaign (0..11, in the order of the page Restart) played by the pilot: it goes from objective to
// objective and fights whom it meets on the way. With --save the mission is saved there, left, loaded from the main menu
// and played on.
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/gameplayobjects/CExplosiveTarget.h"
#include "fswth/script/gameplayobjects/CManualTriggerActivator.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/tests/careful.h"
#include "fswth/tests/lessons.h"
#include "fswth/tests/losses.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/ui/menusystem/UIGlobals.h"

#include <cstdarg>
#include <fstream>
#include <set>
#include <sstream>

using namespace fswth;
using namespace fswth::pilot;

namespace {

// (GCC 12, the compiler of the Linux release, has no std::format)
__attribute__((format(printf, 1, 2))) std::string Text(const char *format, ...) {
    char text[256];
    va_list args;
    va_start(args, format);
    std::vsnprintf(text, sizeof text, format, args);
    va_end(args);
    return text;
}

bool g_Invincible = false;
bool g_bOwnSaves = false;                // leaves and goes on from every save the game makes itself
auto g_LastSave = std::filesystem::file_time_type::min();
uint32_t g_LoadedAt = 0;                 // the clock of the last such save
int g_SaveAt = 0, g_Wanted = 1000;
std::map<uint32_t, int> g_Tries;         // how often an enemy was fired at
std::map<uint32_t, bool> g_Seen;         // objectives: still active?
int g_Done = 0;
std::filesystem::path g_Keep;            // where a profile with a save goes every so often
uint32_t g_KeepEvery = 300;              // seconds

// The original's own switches: one its films use for their actors, one of its debug menu
std::vector<uint32_t> g_ProtectedAt;     // for the replay, which must have the same at the same times
bool g_bCoop = false, g_bVersus = false;

// --record NAME: the mission as "th_net_tests --replay" plays it (tools/th/recordings.py), in NAME.replay; what comes after
// a save is loaded in NAME-2.replay and so on
std::string g_Record;

void KeepRecording() {
    static uint32_t s_Kept = 0, s_Last = 0;
    static int s_Part = 1;
    if (g_Invincible)
        ProtectOwnMen();
    if (Now() < s_Last)
        s_Part++, s_Kept = Now();
    s_Last = Now();
    if (Now() < s_Kept + 5000 || !CReplayManager::Get().GetRecordStream())
        return;
    s_Kept = Now();
    WriteRecording(g_Record + (s_Part > 1 ? "-" + std::to_string(s_Part) : "") + ".replay");
}

// Against each other only the side of the first player
void Protect() {
    if (g_Again || !g_Record.empty())
        return;  // each machine at another moment: the network's test does it for all in the same step, KeepRecording for a replay
    if (g_bVersus && g_Player != 0)
        return;
    if (g_TimeOver)
        g_ProtectedAt.push_back(Now());
    const bool bSwitches = g_Invincible && !g_TimeOver;  // off in a replay
    CGameWorld::_bUnlimitedGrenades = bSwitches;
    CGameWorld::SetUnlimitedAmmo(bSwitches);
    g_bNoUSDamage = bSwitches;
    CAISoldier *pViewed = Viewed();
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); g_Invincible && pViewed && node; node = node->GetNext()) {
        CAISoldier *pMan = node->info->GetAISoldier();
        if (!pMan || !node->info->GetHuman())
            continue;
        static std::set<uint32_t> s_Protected;  // some change sides
        const uint32_t name = node->info->_cCoreName.crc;
        if (!pViewed->IsHostileTo(*pMan))
            s_Protected.insert(name), node->info->GetHuman()->_bIsInvincible = true;
        else if (s_Protected.erase(name))
            node->info->GetHuman()->_bIsInvincible = false;
    }
}

// A save of a mission played with --invincible has it in it, and more ammunition than a man can carry
void MakeMortal() {
    static bool s_bDone = false;
    if (s_bDone || !Viewed())
        return;
    s_bDone = true;
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
        CAISoldier *pMan = node->info->GetAISoldier();
        CSoldier *pBody = node->info->GetSoldier();
        if (!pMan || !pBody || !pMan->_bPlayable)
            continue;
        pBody->_bIsInvincible = false;
        if (CInventory *pInventory = pBody->GetInventory())
            for (int i = 0; i < AMMO_COUNT; i++) {
                if (pInventory->_MaxCount[i] > 2000)
                    pInventory->_MaxCount[i] = 210;
                pInventory->_Count[i] = std::min(pInventory->_Count[i], pInventory->_MaxCount[i]);
            }
    }
}

// Whose animation changes its kind, and what he does then
void TellIdles() {
    static std::map<uint32_t, int> s_Modes;
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
        CAISoldier *pMan = node->info->GetAISoldier();
        CSoldier *pBody = node->info->GetSoldier();
        if (!pMan || !pBody || !pMan->_bPlayable || !pBody->_pAnim)
            continue;
        int &mode = s_Modes[node->info->_cCoreName.crc];
        const int now = static_cast<int>(pBody->_pAnim->_Mode) + (pBody->_CustomIdle ? 100 : 0) + (pBody->_pAnim->_Next ? 1000 : 0);
        if (now == mode)
            continue;
        mode = now;
        std::string text;
        for (const auto &queue : pMan->_ActionQueues)
            for (auto *item = queue.GetFirst(); item; item = item->GetNext())
                if (CAIAction *pAction = item->info.GetPtr())
                    text += std::string(" ") + (typeid(*pAction).name() + 12) + (pAction->_bStarted ? "" : " (waits)");
        Tell("%s: mode %d%s, idle %d wanted %d, height %d, grenade %d:%s", pBody->_DisplayName.GetString(), now % 100, now % 1000 / 100 ? " custom idle set" : "",
                static_cast<int>(pBody->_pAnim->_Idle), static_cast<int>(pBody->_IdleReq), pMan->GetPostureHeight(), static_cast<int>(pMan->_GrenadeDetected), text.c_str());
    }
}

void CountObjectives() {
    if (g_bVersus && g_Player != 0)
        return;  // every side has its own: the first player's are told
    std::map<uint32_t, bool> now;
    for (const Objective &o : Objectives())
        if (!o.objective->IsObjectiveSecondary())
            now[o.objective->GetObjectiveID().crc] = true;
    for (auto &[id, active] : g_Seen)
        if (active && !now.count(id)) {
            active = false;
            Tell("objective %08x done, %d in all", id, ++g_Done);
        }
    for (const auto &[id, active] : now)
        g_Seen[id] = active;
}

void Tap(uint16_t button, int wait = 40) {
    for (int i = 0; i < 3; i++)
        Raw(button);
    for (int i = 0; i < wait; i++)
        Raw();
}

bool TapUntil(enetstate wanted, int presses = 60) {
    for (int i = 0; i < presses && State() != wanted; i++)
        Tap(fsw::input::kCross);
    return State() == wanted;
}

// The kinds of actions somebody is carrying out
std::string UnderWay() {
    std::map<std::string, int> kinds;
    for (const auto &action : CAIResourceManager::Get()._AllocatedActions)
        if (action._pAction && !action._pAction->_bFinished)
            kinds[action._pAction->GetDebugName()]++;
    std::string what;
    for (const auto &[name, count] : kinds)
        what += " " + name + (count > 1 ? " x" + std::to_string(count) : "");
    return what;
}

int g_Mission = 0;
int g_Versus = 2;  // players

// With two players: the page SPLIT SCREEN is there again with both of them, and it has the save
void ContinueTogether() {
    for (int i = 0; i < 30; i++)
        Raw();
    if (!driver::SelectEntry(4))
        Finish(1, "the save is not offered to two players");
    if (split_screen_menu::GetPlayers().size() != 2)
        Finish(1, "the second player is not there any more");
}

// From the main menu into the mission that was saved
void Continue() {
    if (g_bCoop) {
        ContinueTogether();
    } else {
        if (!TapUntil(NETSTATE_PLAYMENU, 1))
            Finish(1, "no play menu");
        for (int i = 0; i < 30; i++)
            Raw();
        if (Selected() != 0)
            Finish(1, "Continue is not offered");
    }
    Tap(fsw::input::kCross, 0);
    for (int i = 0; i < 3000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
        Raw(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? fsw::input::kCross : 0);
    if (State() != NETSTATE_SINGLEPLAYERLOOP)
        Finish(1, "the save is not loaded");
}

// Out of the mission by the pause menu, and in again by the main menu's Continue
void LeaveAndContinue() {
    for (int i = 0; i < 10 && State() == NETSTATE_SINGLEPLAYERLOOP; i++)  // not heard while the view comes back from an aimed shot
        Tap(fsw::input::kStart, 60);
    Tap(fsw::input::kRight);
    Tap(fsw::input::kDown);
    Tap(fsw::input::kCross);
    for (const uint16_t button : {fsw::input::kDown, fsw::input::kRight})
        if (Selected() == 0)  // no
            Tap(button);
    if (!TapUntil(g_bCoop ? NETSTATE_SPLITSCREEN : NETSTATE_MAINMENU))
        Finish(1, "the mission is not left");
    for (int i = 0; i < 60; i++)
        Raw();
    Continue();
}

// Saves the replay of what was played, leaves, and plays it with a camera that sees something else than the pilot: the
// state follows from the orders alone. The replay has the hash of every second and ends at the first other one.
void PlayBack() {
    g_TimeOver = nullptr;
    g_Hold = {};
    CReplayManager &replays = CReplayManager::Get();
    if (!replays._pRecordData)
        Finish(1, "nothing is recorded");
    for (int i = 0; i < 10 && State() != NETSTATE_SINGLEPLAYERPAUSEMENU; i++)
        driver::Press(driver::START, 60);
    const uint32_t end = Now();
    driver::Press(driver::DOWN);
    driver::Press(gamepad::A);
    if (State() != NETSTATE_REPLAYNAMESELECTION)
        Finish(1, "no page for the replay's name");
    // The replay gets the same help, so it may be saved
    CGameWorld::_bUnlimitedGrenades = g_bNoUSDamage = false;
    CGameWorld::SetUnlimitedAmmo(false);
    CScoreManager::Get()._bDebugUsed = false;
    driver::Type("TEST 1");
    driver::Key(SDL_SCANCODE_RETURN);
    for (int i = 0; i < 600 && State() == NETSTATE_REPLAYSAVING; i++)
        driver::Frame();
    if (State() != NETSTATE_REPLAYSAVED)
        Finish(1, "the replay is not saved");
    driver::Press(gamepad::A);
    driver::Press(driver::RIGHT);
    driver::Press(driver::DOWN);
    driver::Press(gamepad::A);
    for (int button : {driver::DOWN, driver::RIGHT})
        if (Selected() == 0)  // no
            driver::Press(button);
    if (!driver::Reach(NETSTATE_MAINMENU, gamepad::A))
        Finish(1, "the mission is not left");
    driver::Frames(60);
    driver::Reach(NETSTATE_PLAYMENU, gamepad::A, 1);
    driver::Press(driver::UP);
    driver::Press(driver::RIGHT);
    driver::Press(gamepad::A);
    if (State() != NETSTATE_REPLAYSELECTION || !driver::Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A) || !replays._pPlaybackData)
        Finish(1, "the replay does not begin");
    g_bLookAway = !std::getenv("SAME_CAMERA");  // the other half of the search for a difference
    uint32_t last = 0;
    size_t shield = 0;
    while (replays._pPlaybackData) {
        last = Now();
        for (; shield < g_ProtectedAt.size() && g_ProtectedAt[shield] <= last; shield++)
            Protect();
        driver::Frame();
    }
    Tell("played back to %.2f of %.2f", last / 1000.0, end / 1000.0);
    Finish(last != end, last == end ? "the same state all the way" : "another state than the first time");
}

// Through the pages of the score into the next mission, which must run and take orders
void TellScore();

void NextMission() {
    TellScore();
    const CRC won = CSettings::Get()._currentLevel;
    Tell("the mission is won, on to the next one");
    for (int i = 0; i < 9000 && (State() != NETSTATE_SINGLEPLAYERLOOP || CSettings::Get()._currentLevel == won); i++) {
        static enetstate s_Last = NETSTATE_LAST;
        if (State() != s_Last)
            Tell("state %d", static_cast<int>(s_Last = State()));
        Raw(i % 40 < 3 ? fsw::input::kCross : 0);
    }
    if (State() != NETSTATE_SINGLEPLAYERLOOP || CSettings::Get()._currentLevel == won)
        Finish(1, "no next mission");
    const uint32_t begun = Now();
    for (int i = 0; i < 9000 && (!Playing() || Now() < begun + 20000 || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) || !Viewed()); i++)
        Raw(!Playing() && i % 40 < 3 ? fsw::input::kCross : 0);
    Tell("level %08x", CSettings::Get()._currentLevel.crc);
    Finish(!Viewed(), "the next mission runs");
}

// When the game last saved by itself: its scripts do at certain places, once nobody is in danger
std::filesystem::file_time_type LastSave() {
    auto last = std::filesystem::file_time_type::min();
    std::error_code none;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(g_User, none))
        if (entry.path().filename() == (g_bCoop ? "FSW2SAVE_C" : "FSW2SAVE"))
            last = std::max(last, entry.last_write_time());
    return last;
}

// Vehicles on a recorded way: when they start and stop, whether the game saves meanwhile. --save drives saves and loads once in each
struct Drives {
    struct Drive {
        std::string way;
        uint32_t since;
    };
    std::map<uint32_t, Drive> now;
    std::set<std::string> saved;
    bool bAll = false, bSaving = false;

    void Update() {
        std::map<uint32_t, Drive> found;
        ZeroList<CCore *> cores;
        CAIManager::Get().GetVehicleTargetList(cores);
        for (auto *node = cores.GetFirst(); node; node = node->next) {
            CAIVehicle *pVehicle = node->info->_pActor ? node->info->_pActor->GetVehiclePtr() : nullptr;
            CVehicle *pBody = pVehicle ? pVehicle->GetVehicle() : nullptr;
            CPhysicalVehicleController *pController = pBody && pBody->_pPhysicalVehicle ? pBody->_pPhysicalVehicle->_pController : nullptr;
            if (!pController || pController->_LoadSaveType != LOADSAVE_STREAMPLAYER)
                continue;
            const uint32_t name = node->info->_cCoreName.crc;
            const std::string way = static_cast<CPhysicalVehicleStreamPlayer *>(pController)->GetStreamName();
            const auto it = now.find(name);
            const bool bNew = it == now.end() || it->second.way != way;
            found[name] = {way, bNew ? Now() : it->second.since};
            const ZeroVector4 &at = pBody->_WorldMtx.posit___;
            if (bNew)
                Tell("%s begins, %08x at %.1f %.1f %.1f", way.c_str(), name, at.x, at.y, at.z);
        }
        for (const auto &[name, drive] : now)
            if (!found.count(name))
                Tell("%s ends, %08x", drive.way.c_str(), name);
        now = found;
        const bool bSaves = CSettings::Get()._SavingDelay > 0;
        if (bSaves && !bSaving)
            for (const auto &[name, drive] : now)
                Tell("the game saves while %08x is on %s", name, drive.way.c_str());
        bSaving = bSaves;
    }

    // One that has not been saved yet
    bool Take() {
        for (const auto &[name, drive] : now)
            if (bAll && Now() >= drive.since + 1000 && saved.insert(drive.way).second) {
                Tell("saving while %08x is on %s", name, drive.way.c_str());
                return true;
            }
        return false;
    }
};

Drives g_Drives;

void SaveAndLoad() {
    g_Hold = {};
    while (State() != NETSTATE_SINGLEPLAYERLOOP)
        Step();
    CSettings::Get().Save(true, false);
    if (!CProfileManager::Get().HasSave())
        Finish(1, "no save in the profile");
    const uint32_t saved = Now(), mission = CRandomManager::Get()._missionRand._seed, ai = CRandomManager::Get()._aiRand._seed;
    Tell("saved");
    LeaveAndContinue();
    Tell("loaded, saved at %.2f", saved / 1000.0);
    // The mission has made one step of 33 ms since.
    if (Now() < saved || Now() > saved + 100)
        Finish(1, "another time than when it was saved");
    if (mission != CRandomManager::Get()._missionRand._seed)
        Tell("another mission seed than when it was saved");
    if (ai != CRandomManager::Get()._aiRand._seed)
        Tell("another AI seed than when it was saved");
}

std::map<uint32_t, int> g_Flanks;

// The pages of the score as they are at the end
void TellScore() {
    CScoreManager &scores = CScoreManager::Get();
    g_Losses.Sum();
    const CRC own = CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    const CScoreTarget *pTarget = nullptr;
    for (auto *node = scores._scoreTargetList.GetFirst(); node && !pTarget; node = node->GetNext())
        if (node->info->_cFaction == own)
            pTarget = node->info;
    if (pTarget)
        Tell("SCORE overall %d: kills %d, command %d, cover %d, precision %d, geneva %d, ammunition %d",
                scores.GetFilteredOverallPerformance(pTarget), scores.GetFilteredKillPerformance(pTarget), scores.GetFilteredCommandPerformance(pTarget),
                scores.GetFilteredCoverPerformance(pTarget), scores.GetFilteredPrecisionPerformance(pTarget), scores.GetFilteredGenevaPerformance(pTarget),
                scores.GetFilteredAmmoPerformance(pTarget));
    std::string values;
    for (int i = 0; i < 26; i++)
        if (const int value = scores.GetScore(i, own))
            values += Text(" %d:%d", i, value);
    Tell("SCORE values%s, casualties brought %d, aimed shots %d of %d hit", values.c_str(), scores.GetCASEVACs(own), scores.GetTotalPrecisionHits(own),
            scores.GetTotalPrecisionAttempts(own));
    for (auto *node = scores._scoreTargetList.GetFirst(); node; node = node->GetNext()) {
        std::string feats;
        for (int i = 0; i < 32; i++)
            if (node->info->_featList[i])
                feats += Text(" %08xx%d", static_cast<uint32_t>(scores._featTable._featDataList[i]._cDescKey.crc), static_cast<int>(node->info->_featList[i]));
        if (!feats.empty())
            Tell("SCORE medals of target %d (%08x):%s", node->info->_iID, node->info->_cFaction.crc, feats.c_str());
    }
    for (int i = 0; i < scores.GetRibbonCount(); i++)
        Tell("SCORE ribbon %08x", scores.GetRibbonDesc(i).crc);
}

int g_Lives = 0, g_Losts = 0;            // how often a lost mission is begun again from its last save

// Through the pages of the score to the question what to do now; the first time the battle drill's film is seen before
void PlayAgain() {
    TellScore();
    if (g_Losts++ >= g_Lives)
        Finish(1, "the mission is lost for good");
    const uint32_t lost = Now();
    bool bFilm = g_Losts == 1;
    g_Hold = {};  // a stick that is still pushed goes through the page's entries
    for (int i = 0; i < 40 && State() != NETSTATE_GAMEFAILEDMSG; i++)
        Tap(fsw::input::kCross);
    if (State() != NETSTATE_GAMEFAILEDMSG)
        Finish(1, "no question after a lost mission");
    if (!g_Pictures.empty())
        display::TakePicture(g_Pictures / Text("lost-%d.png", g_Losts));
    // Some losses have no drill in the level's data (Bates or the bus driver dead, the first mission's own one)
    if (bFilm && !str::CompareNoCase(globals._szMovieName.GetString(), "none")) {
        Tell("this loss has no battle drill");
        bFilm = false;
        for (int i = 0; i < 4; i++)
            Tap(fsw::input::kDown);
        if (Selected() == 2)
            Finish(1, "a battle drill is offered that the level doesn't have");
    }
    for (int i = 0; bFilm && i < 4 && Selected() != 2; i++)
        Tap(fsw::input::kDown);
    if (bFilm && Selected() != 2)
        Finish(1, "the battle drill is not offered");
    for (int i = 0; !bFilm && i < 4 && State() == NETSTATE_GAMEFAILEDMSG && Selected() != 0; i++)
        Tap(fsw::input::kUp);
    const int chosen = Selected();
    Tap(fsw::input::kCross);
    if (bFilm) {
        if (State() != NETSTATE_GAMEFAILEDMOVIE)
            Finish(1, "the battle drill's film does not begin");
        for (int i = 0; i < 120; i++)
            Raw();
        if (State() != NETSTATE_GAMEFAILEDMOVIE)
            Finish(1, "the battle drill's film is over at once");
        if (!g_Pictures.empty())
            display::TakePicture(g_Pictures / "drill.png"), Raw();
        Tap(fsw::input::kCross, 0);
    }
    for (int i = 0; i < 6000 && (State() != NETSTATE_SINGLEPLAYERLOOP || Now() == lost); i++)
        Raw(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? fsw::input::kCross : 0);
    if (State() != NETSTATE_SINGLEPLAYERLOOP)
        Finish(1, Text("the mission does not begin again: state %d, asked for %d", static_cast<int>(State()), chosen).c_str());
    Tell("LOST at %.2f for the %d. time, goes on at %.2f", lost / 1000.0, g_Losts, Now() / 1000.0);
    if (Now() > lost)
        Finish(1, "the save is of a later time");
    // Lost right behind the save: this time it stays where it stands at first, longer every time, and shoots at who comes up
    static uint32_t s_Before, s_Same;
    s_Same = Now() == s_Before && lost - Now() < 40000 ? s_Same + 1 : 0;
    s_Before = Now();
    for (const uint32_t until = Now() + std::min(s_Same, 8u) * 8000; careful::g_bOn && Now() < until && State() == NETSTATE_SINGLEPLAYERLOOP;)
        if (!careful::TakeCover() && !careful::Engage())
            for (int i = 0; i < 30; i++)
                Step();
}

// The grenadier's launcher, aimed like a rifle: against a man behind cover its grenade only has to burst beside him
bool Launch(const Enemy &enemy) {
    CCore *pCore = CHUDCmd::Get().GetCore(CAISoldier::ROLE_GRENADIER);
    CAISoldier *pMan = pCore ? pCore->GetAISoldier() : nullptr;
    const CWeapon *pWeapon = pMan && !pMan->IsOut() ? pMan->GetWeapon() : nullptr;
    if (!pWeapon || pWeapon->_pParams->projectileType != AMMO_M203 || !pMan->_pSoldier->GetInventory()->GetCount(AMMO_M203))
        return false;
    Push(fsw::input::kLeft, 2, 15);
    if (Viewed() != pMan)
        return false;
    // The aim goes from his eyes, the round from the muzzle below them: over the roof of a car right before him it bursts there
    const ZeroVector3 muzzle = pMan->GetFeetPos() + ZeroVector3(0.0f, 1.3f, 0.0f), way = enemy.Man()->GetEyePos(true, true) - muzzle;
    CHavokUtils::CCastResult hit(0xb);
    if (CHavokUtils::CastRay(muzzle, muzzle + way.GetNormalize() * std::min(way.GetLength() - 1.0f, 9.0f), hit, HK_LAYER_RAYCAST_BULLET, 0)) {
        Tell("no room before the grenadier's launcher");
        Push(fsw::input::kUp, 2, 15);
        return false;
    }
    Tell("the grenadier aims at %08x", enemy.core->_cCoreName.crc);
    Precision(enemy);
    for (int i = 0; i < 30 * 4 && Alive(enemy); i++)
        Step();
    Push(fsw::input::kUp, 2, 15);
    return true;
}

// While the team fires at him he keeps his head down, and behind full cover no precise shot counts then: it holds its fire
// until he is up again
void HoldFire(const Enemy &enemy) {
    Tell("holds its fire, for %08x to come up", enemy.core->_cCoreName.crc);
    Push(fsw::input::kCircle, 2, 15);
    for (int i = 0; i < 30 * 8 && Alive(enemy) && Viewed() && IsDucking(enemy.Man()); i++)
        Step();
}

// Behind something from there: a shot at him does him no harm
bool IsCovered(const Enemy &enemy, const ZeroVector3 &from) {
    return CRulesManager::Get().GetCoverageByPos(enemy.pos, from, enemy.Man(), nullptr, false, true) == COVERAGE_FULL;
}

bool IsCovered(const Enemy &enemy) {
    return CRulesManager::Get().GetCoverage(enemy.Man(), Viewed(), nullptr, true, true) == COVERAGE_FULL;
}

// The aim does not go up so far: he stands on a tower right above
bool IsSteep(const Enemy &enemy, const ZeroVector3 &from) {
    return enemy.pos.y - from.y > Flat(enemy.pos, from) * std::tan(HUDConfig.Float(HUD_CFG_FLT_TARGET_INCLIN_MAX));
}

bool Screen(const ZeroVector3 &goal);

// The next stretch of the way
bool Go(const ZeroVector3 &goal, float most) {
    if (careful::g_bOn && Screen(goal))
        return March(goal, 14.0f);
    return careful::g_bOn ? careful::Advance(goal, most) : March(goal, most);
}

std::map<uint32_t, bool> g_Blocked;  // the camera sees this enemy, who aims stands behind something

// To the nearest place from which the man can be seen, best one from which he has no cover. True: the team is there.
bool Flank(const Enemy &enemy) {
    CAISoldier *pViewed = Viewed();
    const ZeroVector3 at = pViewed->GetFeetPos(), aim = enemy.Man()->GetEyePos(true, true);
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    std::vector<std::pair<float, ZeroVector3>> places;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext()) {
        const ZeroVector3 pos = node->info->GetPos();
        const float away = Flat(pos, enemy.pos);
        if (away > 6.0f && away < 70.0f && Flat(pos, at) > 3.0f && !node->info->IsStairs() && !IsNoGo(pos) && !IsSteep(enemy, pos) &&
                CursorUtil::IsLineFree(pos + ZeroVector3(0.0f, 1.6f, 0.0f), aim))
            places.emplace_back(Flat(pos, at) + (IsCovered(enemy, pos + ZeroVector3(0.0f, 1.6f, 0.0f)) ? 1000.0f : 0.0f), pos);
    }
    std::sort(places.begin(), places.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    size_t place = static_cast<size_t>(g_Flanks[enemy.core->_cCoreName.crc]++) * 2;
    for (; place < places.size() && Path(at, places[place].second).empty(); place++) {}
    if (place >= places.size()) {
        Tell("no place to see %08x at %.1f %.1f %.1f from, of %zu", enemy.core->_cCoreName.crc, enemy.pos.x, enemy.pos.y, enemy.pos.z, places.size());
        return false;
    }
    const ZeroVector3 goal = places[place].second;
    Tell("to %.1f %.1f %.1f, to see %08x at %.1f %.1f %.1f", goal.x, goal.y, goal.z, enemy.core->_cCoreName.crc, enemy.pos.x, enemy.pos.y, enemy.pos.z);
    for (int i = 0; i < 12 && Viewed() && Alive(enemy) && Flat(Feet(), goal) > 1.5f &&
            (g_Blocked[enemy.core->_cCoreName.crc] || !Exposed(enemy.Man()) || IsCovered(enemy) || IsSteep(enemy, Feet())); i++)
        if (!Go(goal, 20.0f) && i > 3)
            break;
    g_Blocked[enemy.core->_cCoreName.crc] = false;
    if (Viewed() && Alive(enemy))
        Look(enemy.pos);
    return Viewed() && Alive(enemy) && Exposed(enemy.Man());
}

// The script wants him out: an objective is at his place, or that of the goal
bool IsMarked(const Enemy &enemy, const ZeroVector3 *pMark) {
    const auto isAt = [&](const ZeroVector3 &pos) { return Flat(enemy.pos, pos) < 6.0f && std::fabs(enemy.pos.y - pos.y) < 4.0f; };
    for (const Objective &o : Objectives())
        if (isAt(o.pos))
            return true;
    return pMark && isAt(*pMark);
}

// Smoke between the team and those who can hit the next stretch, where a way can't be found that is out of their sight
bool Screen(const ZeroVector3 &goal) {
    static uint32_t s_At = 0, s_Mission = 0;
    CAISoldier *pViewed = Viewed();
    if (!pViewed || careful::IsCarrying() || !IsUnlocked(CScriptManager::BUTTON_GRENADECURSOR))
        return false;
    if (s_Mission == careful::g_LearntOf && s_At && Now() < s_At + 40000 && Now() >= s_At)
        return false;
    const std::vector<careful::Danger> dangers = careful::Dangers();
    const ZeroVector3 at = pViewed->GetFeetPos();
    std::vector<ZeroVector3> path = OpenPath(at, goal);
    if (path.empty())
        path = PathNear(at, goal);
    ZeroVector3 next = at, last = at;
    float gone = 0.0f, worst = 0.0f;
    for (const ZeroVector3 &point : path) {
        const float piece = Flat(last, point);
        for (float part = 2.0f; part < piece + 2.0f && gone + part < 22.0f; part += 2.0f) {
            const ZeroVector3 pos = last + (point - last) * std::min(1.0f, part / std::max(piece, 0.1f));
            if (const float exposure = careful::ExposureAt(pos, dangers); exposure > worst)
                worst = exposure, next = pos;
        }
        gone += piece;
        last = point;
    }
    if (careful::ExposureAt(next, dangers) < 1.5f)
        return false;
    ZeroVector3 middle;
    float weight = 0.0f;
    for (const careful::Danger &danger : dangers)
        if (CursorUtil::IsLineFree(next + ZeroVector3(0.0f, 1.4f, 0.0f), danger.eye))
            middle += danger.eye * danger.weight, weight += danger.weight;
    if (weight <= 0.0f)
        return false;
    s_At = Now(), s_Mission = careful::g_LearntOf;
    const ZeroVector3 way = middle * (1.0f / weight) - next;
    const float length = std::max(1.0f, way.GetLengthXZ());
    ZeroVector3 point = next + way * (std::min(9.0f, length * 0.5f) / length);
    point.y = next.y;
    Tell("smoke to %.1f %.1f, for the way over %.1f %.1f, in sight of %.1f", point.x, point.z, next.x, next.z, weight);
    if (!ThrowSmoke(point))
        return false;
    Wait(30 * 4);
    return true;
}

// True: something was done against an enemy
bool Fight(const ZeroVector3 *pMark = nullptr) {
    if (careful::g_bOn && (careful::TakeCover() || careful::Engage() || careful::Rescue()))
        return true;
    const bool bStays = careful::g_bOn && careful::Stays();
    for (const Enemy &enemy : Enemies(90.0f)) {
        if (!Alive(enemy))  // a try against the one before him takes seconds
            continue;
        if (careful::g_bOn && enemy.known)
            careful::Recover();
        if (!Alive(enemy) || !Viewed())
            return true;
        int &tries = g_Tries[enemy.core->_cCoreName.crc];
        if (bStays && enemy.exposed && enemy.known && tries >= 6)
            tries = 0;
        // the objective is this man, or men in this place
        const bool bMarked = IsMarked(enemy, pMark);
        const bool bCovered = IsCovered(enemy);
        bool &bBlocked = g_Blocked[enemy.core->_cCoreName.crc];
        if ((bMarked && (bBlocked || !enemy.exposed || IsSteep(enemy, Feet())) &&
                        g_Flanks[enemy.core->_cCoreName.crc] < 40) ||
                (enemy.known && bCovered && tries >= 3 && !bStays && g_Flanks[enemy.core->_cCoreName.crc] < 4)) {
            if (careful::g_bOn)
                careful::Suppress(enemy);
            if (Viewed() && Alive(enemy) && Flank(enemy)) {
                if (g_bDucked)
                    HoldFire(enemy);
                bBlocked = !Precision(enemy) && !g_Shots;
                return true;
            }
            if (!Viewed())
                return true;
        }
        if (!(enemy.known || (bMarked && enemy.exposed)) || tries >= (bMarked ? 20 : 6))
            continue;
        const int attempt = (tries + (careful::g_bOn ? 2 : 0)) % 3;  // who can be hurt begins with what reaches behind cover
        if (attempt == 2 && bCovered && enemy.exposed && enemy.away > 10.0f && Launch(enemy)) {
            tries++;
            return true;
        }
        if ((attempt == 0 || bMarked) && enemy.exposed) {
            // the leader calls the gunship; whom it did not get, a rifleman shoots
            CCore *pRifleman = tries++ ? CHUDCmd::Get().GetCore(CAISoldier::ROLE_RIFLEMAN) : nullptr;
            const bool bRifleman = pRifleman && pRifleman->_pActor && !pRifleman->_pActor->IsOut();
            if (bRifleman)
                Push(fsw::input::kDown, 2, 15);
            if (g_bDucked)
                HoldFire(enemy);
            bBlocked = !Precision(enemy) && !g_Shots;
            if (bRifleman)
                Push(fsw::input::kUp, 2, 15);
            return true;
        }
        if (attempt == 1 && !bMarked && enemy.exposed && IsUnlocked(CScriptManager::BUTTON_FIRESECTOR)) {  // the whole team
            tries++;
            FireAt(enemy.pos);
            for (int i = 0; i < 30 * 8 && Alive(enemy); i++)
                Step();
            return true;
        }
        if (enemy.away > 12.0f && enemy.away < 35.0f && IsUnlocked(CScriptManager::BUTTON_GRENADECURSOR)) {
            tries++;
            if (ThrowGrenade(enemy.pos))
                return true;
        }
    }
    return false;
}

// Against those who are near and have not shown themselves
bool Hunt(float reach = 90.0f) {
    static std::map<uint32_t, int> s_Far;
    for (const Enemy &enemy : Enemies(reach)) {
        int &flanks = g_Flanks[enemy.core->_cCoreName.crc];
        if (enemy.away > 90.0f && s_Far[enemy.core->_cCoreName.crc]++ >= 3)
            continue;
        if (flanks >= 3)
            continue;
        if (enemy.exposed)
            flanks++;
        else
            Flank(enemy);
        if (Viewed() && Alive(enemy) && Exposed(enemy.Man()))
            Precision(enemy);
        return true;
    }
    return false;
}

// ---- where to go ----

struct Goal {
    enum Kind { NONE, OBJECTIVE, TRIGGER } kind = NONE;
    uint32_t id = 0;
    ZeroVector3 pos;
    int place = -1;  // the team that has to go there
};

std::map<uint32_t, int> g_Visits;
std::map<uint32_t, int> g_Stood;  // was there and nothing came of it: others first

bool Active(const Goal &goal) {
    if (goal.kind == Goal::OBJECTIVE) {
        for (const Objective &o : Objectives())
            if (o.objective->GetObjectiveID().crc == goal.id)
                return true;
        return false;
    }
    const CTriggerParser *pParser = CScriptManager::Get().GetScriptTrigger(CRC(goal.id));
    return pParser && pParser->_pTrigger && pParser->_pTrigger->GetActiveRef() > 0 && !pParser->_pTrigger->IsFlaged();
}

// The areas the script waits for one of ours in
std::vector<Goal> Areas() {
    std::vector<Goal> result;
    for (auto *node = CScriptManager::Get()._ScriptTriggerList.GetFirst(); node; node = node->GetNext()) {
        const auto *pBox = dynamic_cast<const CBoxTriggerParser *>(node->info);
        if (!pBox || pBox->_cTargetType.crc == 0xacdd05bb)  // for a vehicle
            continue;
        if (pBox->_cTargetType.crc == 0x4643a299 && Viewed() && pBox->_cTargetName != Viewed()->_pCore->_cFaction)
            continue;
        Goal goal{Goal::TRIGGER, pBox->_cName.crc, ZeroVector3(pBox->_Matrix.posit___)};
        CFactionManager &factions = CFactionManager::Get();
        const CRC groups[] = {factions.GetLocalAlpha(), factions.GetLocalBravo(), factions.GetLocalCharlie(), factions.GetLocalDelta()};
        for (int i = 0; i < 4; i++)
            if (groups[i] != CRC(0) && pBox->_cTargetName == groups[i])
                goal.place = i;
        if (goal.place >= 0 && !GetUnit(goal.place))
            continue;
        if (Active(goal))
            result.push_back(goal);
    }
    return result;
}

// Somebody who fell may be the one the script waited for: an objective given up is worth another try
void CountFallen() {
    static std::set<uint32_t> s_Living;
    static std::map<uint32_t, int> s_Again;
    std::set<uint32_t> living;
    for (const Enemy &enemy : Enemies(1000.0f))
        living.insert(enemy.core->_cCoreName.crc);
    if (!std::includes(living.begin(), living.end(), s_Living.begin(), s_Living.end()))
        for (const Objective &o : Objectives())
            if (const uint32_t id = o.objective->GetObjectiveID().crc; g_Visits[id] >= 3 && s_Again[id]++ < 10)
                g_Visits[id] = 2;
    s_Living = std::move(living);
}

Goal Next(const ZeroVector3 &at) {
    CountFallen();
    Goal best;
    float nearest = 1e9f;
    const auto offer = [&](const Goal &goal, int visits, float handicap) {
        const float way = Flat(goal.pos, at) + handicap + static_cast<float>(g_Visits[goal.id]) * 30.0f +
                static_cast<float>(g_Stood[goal.id]) * 150.0f;
        if (g_Visits[goal.id] < visits && way < nearest)
            nearest = way, best = goal;
    };
    for (const Objective &o : Objectives())
        offer({Goal::OBJECTIVE, o.objective->GetObjectiveID().crc, o.pos}, 3, o.objective->IsObjectiveSecondary() ? 200.0f : 0.0f);
    if (best.kind == Goal::NONE)
        for (const Goal &goal : Areas()) {
            float toObjective = 1000.0f;  // what opens the way to an objective lies before it
            for (const Objective &o : Objectives())
                toObjective = std::min(toObjective, Flat(o.pos, goal.pos));
            const std::vector<ZeroVector3> path = Path(at, goal.pos);
            float way = path.empty() ? 1000.0f : 0.0f;
            for (size_t i = 0; i < path.size(); i++)
                way += Flat(path[i], i ? path[i - 1] : at);
            offer(goal, 1, way + 2.0f * toObjective);
        }
    return best;
}

// Whom the team in view has for threats
// At most so many men live at once: when all places are taken, those of an encounter wait until somebody falls
void TellSpawns() {
    CSpawnManager &spawns = CSpawnManager::Get();
    Tell("%.0f of %.0f men, %.0f are waiting", spawns.GetActiveEntityCost(), spawns.GetMaxEntityCost(), spawns.GetActivationQueueCost());
    for (auto *node = spawns._aiActorList.first; node; node = node->next)
        Tell("  %08x side %d at %.1f %.1f %.1f, encounter %08x", node->info->_Label.crc, node->info->_Side, node->info->GetFeetPos().x,
                node->info->GetFeetPos().y, node->info->GetFeetPos().z, node->info->_pCore->_cEncounterName.crc);
    for (auto *node = spawns._coreActivationQueue.first; node; node = node->next)
        Tell("  %08x of encounter %08x waits", node->info->_cCoreName.crc, node->info->_cEncounterName.crc);
}

void TellThreats() {
    TellSpawns();
    CAITeam *pTeam = g_HUD->GetTeam();
    ZeroList<CCore *> men;
    if (pTeam)
        pTeam->GetSoldiersDeep(men, false);
    int i = 0;
    for (auto *core = men.GetFirst(); core; core = core->GetNext(), i++) {
        CAISoldier *pMan = core->info->GetAISoldier();
        for (auto *node = pMan ? pMan->_ThreatTracker._Threats.GetFirst() : nullptr; node; node = node->GetNext()) {
            CAIThreat &threat = node->info;
            if (threat.GetActor())
                Tell("  man %d (side %d, mask %x): threat %s %08x (side %d%s), %.1f m, known %d, gone %d", i, pMan->_Side,
                        pMan->_ThreatTracker._ThreatMask, threat.GetCore()->GetAISoldier() ? "man" : "vehicle", threat.GetCore()->_cCoreName.crc, threat.GetActor()->_Side, threat.IsCuriosity() ? ", only curious" : "",
                        Flat(threat.GetActor()->GetWorldPos(), pMan->GetFeetPos()), threat.IsKnown(), threat.IsGone());
        }
    }
}

// Why there is no way: how far one gets from the place, and what is at the ends
void TellReach(const char *what, const ZeroVector3 &from) {
    CAICellmap &map = CAICellmap::Get();
    CAICell *pStart = map.GetCell(from, nullptr, 1.5f);
    if (!pStart) {
        Tell("%s %.1f %.1f %.1f: no cell", what, from.x, from.y, from.z);
        ZeroList<CAICell *> all;
        map.GetFullCellList(all);
        for (auto *node = all.GetFirst(); node; node = node->GetNext())
            if (const ZeroVector3 pos = node->info->GetPos(); Flat(pos, from) < 12.0f) {
                std::string edges;
                for (int k = 0; k < node->info->GetEdgeCount(); k++) {
                    CAICellEdge *pEdge = node->info->GetEdge(static_cast<unsigned char>(k));
                    const ZeroVector3 mid = pEdge->MidPoint();
                    edges += Text(" (%.1f %.1f %.1f bits %x to %08x)", mid.x, mid.y, mid.z, static_cast<uint32_t>(pEdge->_typeBits),
                            pEdge->_pOtherCell ? pEdge->_pOtherCell->GetName().crc : 0);
                }
                Tell("  cell %08x at %.1f %.1f %.1f, group %d%s%s%s:%s", node->info->GetName().crc, pos.x, pos.y, pos.z, node->info->GetGroup(),
                        node->info->IsBlocked() ? ", blocked" : "", node->info->IsCursorOK() ? "" : ", no cursor",
                        node->info->IsStairs() ? ", stairs" : "", edges.c_str());
            }
        return;
    }
    std::vector<CAICell *> cells{pStart};
    std::set<CAICell *> seen{pStart};
    std::vector<CAICellEdge *> ends;
    for (size_t i = 0; i < cells.size(); i++)
        for (int k = 0; k < cells[i]->GetEdgeCount(); k++) {
            CAICellEdge *pEdge = cells[i]->GetEdge(static_cast<unsigned char>(k));
            CAICell *pOther = pEdge->_pOtherCell;
            if ((pEdge->IsClosed() && !pEdge->IsStairs()) || pEdge->IsHumanBlocked() || !pOther || pOther->IsBlocked()) {
                if ((pOther || pEdge->IsDoor() || pEdge->IsWindow() || pEdge->IsBreachable()) && (pEdge->_typeBits & ~(AICellEdge::COVER | AICellEdge::CORNER_HI | AICellEdge::CORNER_LO | AICellEdge::CORNER_NOT_HI | AICellEdge::CORNER_NOT_LO)))
                    ends.push_back(pEdge);
            } else if (seen.insert(pOther).second) {
                cells.push_back(pOther);
            }
        }
    Tell("%s %.1f %.1f %.1f: %zu cells, leader's %s", what, from.x, from.y, from.z, cells.size(),
            Viewed() && seen.count(map.GetCell(Feet(), nullptr, 2.0f)) ? "too" : "not");
    if (cells.size() < 40)
        for (CAICell *pCell : cells) {
            const ZeroVector3 pos = pCell->GetPos();
            Tell("  cell %08x at %.1f %.1f %.1f, %d edges%s", pCell->GetName().crc, pos.x, pos.y, pos.z, pCell->GetEdgeCount(), pCell->IsStairs() ? ", stairs" : "");
        }
    std::sort(ends.begin(), ends.end(), [&](CAICellEdge *a, CAICellEdge *b) { return Flat(a->MidPoint(), from) < Flat(b->MidPoint(), from); });
    for (size_t i = 0; i < std::min<size_t>(ends.size(), 25); i++) {
        CAICellEdge *p = ends[i];
        const ZeroVector3 mid = p->MidPoint();
        Tell("  end %08x at %.1f %.1f %.1f, bits %x, group %08x%s", p->GetName().crc, mid.x, mid.y, mid.z, p->_typeBits, p->_BlockedGroup.crc,
                p->_pOtherCell ? p->_pOtherCell->IsBlocked() ? ", other cell blocked" : ", other cell" : "");
    }
}

void TellVehicles() {
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAIVehicle *pVehicle = node->info->_pActor ? node->info->_pActor->GetVehiclePtr() : nullptr) {
            const CVehicle *p = pVehicle->GetVehicle();
            Tell("  vehicle %08x (side %d) at %.1f %.1f %.1f, health %d of %d, takes damage %x%s", node->info->_cCoreName.crc, pVehicle->_Side,
                    p->_WorldMtx.posit___.x, p->_WorldMtx.posit___.y, p->_WorldMtx.posit___.z, p->_lCurrentHealth, p->_lMaxHealth, p->_eDamage, p->_bInvincible ? ", invincible" : "");
        }
}

// The next of the squad's teams and vehicles
void SwitchTeam() {
    int now = 0;
    while (now < 3 && !GetUnit(now).IsViewed())
        now++;
    for (int i = 1; i < 4; i++)
        if (Take((now + i) % 4))
            return;
}

// --lines FILE: how long the spoken lines take, of the first copy that plays the mission, for the others too: then all
// copies' --hashes have to be the same
std::filesystem::path g_Lines;

void ShareLines() {
    if (!std::filesystem::exists(g_Lines)) {
        const std::string own = speech_lengths::Own(), part = g_Lines.string() + ".part";
        std::ofstream(part, std::ios::binary) << own;
        std::filesystem::rename(part, g_Lines);
    }
    std::stringstream table;
    table << std::ifstream(g_Lines, std::ios::binary).rdbuf();
    if (!speech_lengths::Use(table.str()))
        Finish(1, "can't use the lines' lengths");
}

// Triggers and scripts whose changes are told, men and scenes: --watch NAME,#CRC,@MAN,~SCENE
std::vector<std::pair<std::string, int>> g_Watched;

// What lies around the place, from above: the height above it in tenths of a metre, two lines a metre
void TellGround(const ZeroVector3 &at, float half) {
    for (float x = half; x >= -half; x -= 0.5f) {
        std::string line;
        for (float z = -half; z <= half; z += 0.5f) {
            const ZeroVector3 from = at + ZeroVector3(x, 4.0f, z);
            CHavokUtils::CCastResult hit(3);
            const bool bHit = CHavokUtils::CastRay(from, from - ZeroVector3(0.0f, 8.0f, 0.0f), hit, HK_LAYER_RAYCAST_DEFAULT, 0);
            char text[8];
            std::snprintf(text, sizeof text, bHit ? "%3d" : "  .", static_cast<int>(std::lround((hit._kPoint.y - at.y) * 10.0f)));
            line += text;
        }
        Tell("%6.1f %s", at.x + x, line.c_str());
    }
}

// Where nobody may be sent, for the team in view: t for now, P for good, @ the team
void TellNoGo(const ZeroVector3 &at, float half) {
    CMovementCursor &cursor = MovementCursor();
    const float step = half / 20.0f;
    for (float z = at.z + half; z >= at.z - half; z -= step) {
        std::string row;
        for (float x = at.x - half; x <= at.x + half; x += step) {
            const ZeroVector3 pos(x, at.y, z);
            row += Viewed() && Flat(pos, Feet()) < step ? '@' : cursor.IsPermNoGo(pos, Viewed()) ? 'P' :
                    cursor.IsTempNoGo(pos, Viewed()) ? 't' : CAICellmap::Get().GetCell(pos, nullptr, 3.0f) ? '.' : ' ';
        }
        Tell("%6.1f %s", z, row.c_str());
    }
}

void Watch() {
    if (CAIVehicle *pVehicle = Vehicle()) {
        static int s_Health = -1;
        const ZeroVector3 at = pVehicle->GetWorldPos();
        if (const int now = pVehicle->GetVehicle()->_lCurrentHealth; now != s_Health)
            Tell("the vehicle's health %d, at %.1f %.1f", s_Health = now, at.x, at.z);
    }
    for (auto &[name, last] : g_Watched) {
        if (name[0] == '@') {  // a man: where he is and what he does, every five seconds
            CCore *pCore = CSpawnManager::Get().GetCore(CRC(name.c_str() + 1));
            CAISoldier *pMan = pCore ? pCore->GetAISoldier() : nullptr;
            if (!pMan || static_cast<int>(Now() / 5000) == last)
                continue;
            last = static_cast<int>(Now() / 5000);
            std::string text;
            for (const auto &queue : pMan->_ActionQueues)
                for (auto *item = queue.GetFirst(); item; item = item->GetNext())
                    if (CAIAction *pAction = item->info.GetPtr())
                        text += std::string(" ") + (typeid(*pAction).name() + 12) + (pAction->_bStarted ? "" : " (waits)");
            const ZeroVector3 at = pMan->GetFeetPos();
            Tell("%s at %.2f %.2f %.2f, damage %d, mode %d, idle %d, moving %d:%s", name.c_str(), at.x, at.y, at.z,
                    static_cast<int>(pCore->GetHuman()->_DmgState), static_cast<int>(pCore->GetHuman()->_pAnim->_Mode),
                    static_cast<int>(pCore->GetHuman()->_pAnim->_Idle), pMan->_bMoving, text.c_str());
            continue;
        }
        if (name[0] == '~') {  // a scene: whether it plays, and meanwhile what everybody says
            bool bPlays = false;
            for (auto *node = CCinematicManager::Get()._NowPlayingCinematics.GetFirst(); node; node = node->next)
                bPlays |= node->info->_Name == CRC(name.c_str() + 1);
            if (bPlays != (last == 1))
                Tell("%s: %s", name.c_str(), bPlays ? "begins" : "is over");
            last = bPlays;
            for (auto it = CSpawnManager::Get()._aiActorList.GetHead(); bPlays && it; ++it) {
                CAISoldier *pMan = (*it)->GetSoldierPtr();
                const VOLine *pLine = pMan && pMan->_Orator._TimeLeft > 0.0f ? FindSubtitleLine(pMan->_Orator._LastCue) : nullptr;
                if (pLine && pLine->text)
                    Tell("  %s, %.1f s to go: %s", pMan->_pCore->GetDisplayName(), pMan->_Orator._TimeLeft, Narrow(pLine->text).c_str());
            }
            continue;
        }
        const CTriggerParser *pParser = CScriptManager::Get().GetScriptTrigger(name[0] == '#' ? CRC(static_cast<int>(std::strtoul(name.c_str() + 1, nullptr, 16))) : CRC(name.c_str()));
        CExpression *pExp = pParser ? pParser->_pTrigger : nullptr;
        CScript *pScript = pExp ? nullptr : CScriptManager::Get().GetScript(CRC(name.c_str()));
        const int now = pExp ? pExp->IsFlaged() : pScript ? pScript->IsActive() : -1;
        if (now != last)
            Tell("%s: %d", name.c_str(), last = now);
    }
}

void WaitUntilIdle(int seconds) {
    for (int i = 0; i < seconds * 30 && !(g_HUD->IsTeamValid() && g_HUD->IsTeamIdle()); i++)
        Step();
}

uint32_t g_LastReport = 0;

bool IsAnyoneMarked() {
    for (const Enemy &enemy : Enemies(300.0f))
        if (IsMarked(enemy, nullptr))
            return true;
    return false;
}

bool g_bBesideCharge = false;
bool g_bReportAnyway = false;  // a charge is to go off

void EverySecond() {
    Protect();
    CountObjectives();
    if (static uint32_t s_Fresh = 0; Now() / 180000 != s_Fresh)  // what failed from elsewhere is tried again
        s_Fresh = Now() / 180000, g_Tries.clear(), g_Flanks.clear();
    if (g_Done >= g_Wanted)
        Finish(0, "as far as it should go");
    // What is offered on the page for reports: the bottom button takes the first. A helicopter is only called when nobody
    // the script marks is left to shoot it down.
    if (CReportingManager::Get().AreThereAnyReportButtons() && Now() > g_LastReport + 10000 && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) &&
            !g_bBesideCharge && (g_bReportAnyway || !IsAnyoneMarked())) {
        g_LastReport = Now();
        Tell("reporting");
        const unsigned sent = g_Reports;
        for (int i = 0; i < 8 && g_Reports == sent; i++)  // not heard while the view comes back from an aimed shot
            Push(fsw::input::kSelect, 2, 30);
    }
    static uint32_t s_LastPools = 0;
    if (Now() / 60000 != s_LastPools) {
        s_LastPools = Now() / 60000;
        CAIResourceManager &pools = CAIResourceManager::Get();
        Tell("ways: %d of %d points, %d of %d nodes, %d of %d links", pools._LocalNodePool._NumAllocations, pools._LocalNodePool._NumBlocks,
                pools._GraphNodePool._NumAllocations, pools._GraphNodePool._NumBlocks, pools._GraphLinkPool._NumAllocations, pools._GraphLinkPool._NumBlocks);
    }
    static uint32_t s_LastKept = 0;
    if (!g_Keep.empty() && Now() / (g_KeepEvery * 1000) != s_LastKept && State() == NETSTATE_SINGLEPLAYERLOOP) {
        s_LastKept = Now() / (g_KeepEvery * 1000);
        CSettings::Get().Save(true, false);
        Tell("kept %u with%s", Now() / 1000, UnderWay().c_str());
        const std::filesystem::path to = g_Keep / std::to_string(Now() / 1000);
        std::filesystem::create_directories(to);
        files::Settle();
        std::filesystem::copy(g_User, to, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        g_LastSave = LastSave();
    }
    if ((g_SaveAt && Now() >= static_cast<uint32_t>(g_SaveAt) * 1000) || (!CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) && g_Drives.Take())) {
        g_SaveAt = 0;
        SaveAndLoad();
        Protect();
    }
}

bool IsThreatened() {
    ZeroList<CCore *> men;
    if (CAITeam *pTeam = g_HUD->GetTeam())
        pTeam->GetSoldiersDeep(men, false);
    for (auto *core = men.GetFirst(); core; core = core->GetNext())
        if (CAISoldier *pMan = core->info->GetAISoldier(); pMan && pMan->_ThreatTracker.ForceChooseThreat())
            return true;
    return false;
}

// Some things only happen where no enemy is about: the team stays until it knows of none
void Secure() {
    const uint32_t start = Now();
    while (Viewed() && IsThreatened() && Now() < start + 60000)
        if (!Fight())
            Wait(15);
    Wait(30);
}

float FromSegment(const ZeroVector3 &point, const ZeroVector3 &a, const ZeroVector3 &b) {
    const ZeroVector3 way(b.x - a.x, 0.0f, b.z - a.z), to(point.x - a.x, 0.0f, point.z - a.z);
    const float t = std::clamp(way.Dot(to) / std::max(way.Dot(way), 0.001f), 0.0f, 1.0f);
    return Flat(point, a + ZeroVector3(way.x * t, 0.0f, way.z * t));
}

std::vector<CExplosiveTarget *> Mines() {
    std::vector<CExplosiveTarget *> mines;
    for (auto *node = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); node; node = node->GetNext())
        if (auto *pTarget = dynamic_cast<CExplosiveTarget *>(node->info); pTarget && pTarget->_bActive && !pTarget->IsDestroyed())
            mines.push_back(pTarget);
    return mines;
}

// What men have to blow up there: nothing for a vehicle
CExplosiveTarget *FindExplosiveTarget(const ZeroVector3 &point) {
    CExplosiveTarget *pBest = nullptr;
    float best = 6.0f;
    for (CExplosiveTarget *pTarget : Mines())
        if (const float away = Flat(pTarget->GetPosition(), point); away < best)
            best = away, pBest = pTarget;
    return pBest;
}

// The charge is laid, everybody goes 25 m away and it is set off with a report
void BlowUp(CExplosiveTarget *pTarget) {
    for (int i = 0; i < 30 * 30 && pTarget->_iCinematicID != -1; i++)
        Step();
    if (pTarget->DistanceToNearestBomb() > 8.0f)
        return;
    const ZeroVector3 pos = pTarget->GetPosition();
    Tell("the charge is laid");
    g_bBesideCharge = true;  // the report is what sets it off
    int own = 0;
    while (own < 3 && !GetUnit(own).IsViewed())
        own++;
    for (int place = 0; place < 4; place++) {
        if (!GetUnit(place) || Flat(GetUnit(place).GetPos(), pos) > 20.0f || !Take(place))
            continue;
        const ZeroVector3 at = GetUnit(place).GetPos();
        ZeroVector3 away;
        float best = 1e9f;
        for (int i = 0; i < 16; i++) {
            const float angle = 0.3926991f * static_cast<float>(i);
            const ZeroVector3 to = pos + ZeroVector3(std::cos(angle), 0.0f, std::sin(angle)) * 27.0f;
            const std::vector<ZeroVector3> path = Vehicle() ? VehiclePath(at, to) : Path(at, to);
            float length = 0.0f;
            for (size_t k = 1; k < path.size(); k++)
                length += Flat(path[k - 1], path[k]);
            if (!path.empty() && !IsNoGo(to) && length < best)
                best = length, away = to;
        }
        for (int i = 0; best < 1e9f && i < 4 && GetUnit(place) && Flat(GetUnit(place).GetPos(), pos) < 23.0f; i++)
            Vehicle() ? Drive(away) > 0.0f : March(away, 25.0f);
    }
    Take(own);
    g_bBesideCharge = false;
    for (const uint32_t start = Now(); Now() < start + 60000 && !pTarget->IsDestroyed();) {
        g_LastReport = 0;
        g_bReportAnyway = true;
        EverySecond();
        g_bReportAnyway = false;
        Wait(60);
    }
    if (!pTarget->IsDestroyed()) {
        CReportingManager &reports = CReportingManager::Get();
        Tell("reports: %d of %d can be sent", reports._View->_visibleReports, reports._ButtonData.GetCount());
        for (auto it = reports._ButtonData.GetHead(); it.GetNode(); ++it)
            Tell("  %08x trigger %08x visible %d box %08x stepped %d faction %08x groups %d", (*it)->_cText.crc, (*it)->_cTrigger.crc, (*it)->_bVisible,
                    (*it)->_cBoxTrigger.crc, (*it)->_bHasSteppedInBox, (*it)->_cFaction.crc, (*it)->_pGroupList ? (*it)->_pGroupList->GetCount() : 0);
        for (const Enemy &enemy : Enemies(300.0f))
            if (IsMarked(enemy, nullptr))
                Tell("  an enemy at an objective: %08x at %.1f %.1f %.1f, known %d exposed %d", enemy.core->_cCoreName.crc, enemy.pos.x, enemy.pos.y,
                        enemy.pos.z, enemy.known, enemy.exposed);
    }
    Tell("it is %s", pTarget->IsDestroyed() ? "blown up" : "still there");
}

// A step towards the medic or the ammunition; there the bottom button without a cursor does what is offered, as long as it takes
template <typename T> void UseAid(CCASEVAC *pPlace, const T &isOpen) {
    CAITeam *pTeam = g_HUD->GetTeam();
    if (Flat(pPlace->GetPosition(), Feet()) > 2.5f) {
        March(pPlace->GetPosition(), 20.0f);
        WaitUntilIdle(20);
        return;
    }
    Wait(30);
    Push(fsw::input::kCross, 2, 30);
    for (int i = 0; i < 90 * 30 && Viewed() && g_HUD->GetTeam() == pTeam && isOpen(); i++)  // a new order would end it
        Step();
}

bool HasExplosives(CAITeam *pTeam) {
    ZeroList<CCore *> men;
    pTeam->GetSoldiersDeep(men, false);
    for (auto *core = men.GetFirst(); core; core = core->GetNext())
        if (core->info->_pStorage && core->info->_pStorage->GetObjectCount(CBaseObject::EXPLOSIVE) > 0)
            return true;
    return false;
}

// To the nearest place with ammunition, which has explosives too. True: something was taken there.
bool Resupply() {
    CAITeam *pTeam = g_HUD->GetTeam();
    CCASEVAC *pBest = nullptr;
    for (auto it = CCASEVACManager::Get().GetFirst(); it; ++it)
        if (CCASEVAC *pPlace = *it; pPlace->IsEnabled() && pPlace->HasAmmoSource() && pPlace->CanRefillTeam(pTeam) && Viewed() &&
                (!pBest || Flat(pPlace->GetPosition(), Feet()) < Flat(pBest->GetPosition(), Feet())))
            pBest = pPlace;
    if (!pBest) {
        Tell("no place for ammunition and explosives");
        return false;
    }
    Tell("to the ammunition at %.1f %.1f", pBest->GetPosition().x, pBest->GetPosition().z);
    for (int i = 0; i < 25 && Viewed() && pBest->CanRefillTeam(pTeam); i++)
        UseAid(pBest, [&] { return pBest->CanRefillTeam(pTeam); });
    Tell("the team is %s", pBest->CanRefillTeam(pTeam) ? "still short of something" : "supplied");
    return !pBest->CanRefillTeam(pTeam);
}

// A team lays a charge there and sets it off. In a round against others it shoots back on the way.
bool Breach(CExplosiveTarget *pTarget) {
    const ZeroVector3 pos = pTarget->GetPosition();
    for (int place = 0; place < (g_bVersus ? 4 : 2) && !pTarget->IsDestroyed(); place++) {
        if (!GetUnit(place).pTeam || !Take(place))
            continue;
        if (!HasExplosives(g_HUD->GetTeam()) && !Resupply())
            continue;
        int fights = 0;
        for (int i = 0; i < 25 && Viewed() && Flat(Feet(), pos) > 1.0f; i++)
            if (!g_bVersus || fights++ % 3 == 2 || !Fight())
                Go(pos, 20.0f);
        if (!Viewed() || Flat(Feet(), pos) > 2.0f)
            continue;
        WaitUntilIdle(3);
        Push(fsw::input::kCross, 2, 30);
        BlowUp(pTarget);
    }
    return pTarget->IsDestroyed();
}

// Drives there, through a gap where mines lie across the way; how far it went. A mine goes off under a vehicle that comes
// within four metres: the box triggers' measure for the vehicles of a group.
float DriveAroundMines(const ZeroVector3 &goal) {
    constexpr float CLEAR = 4.9f;
    CAIVehicle *pVehicle = Vehicle();
    const ZeroVector3 start = pVehicle->GetWorldPos();
    const std::vector<ZeroVector3> path = VehiclePath(start, goal);
    CExplosiveTarget *pMine = nullptr;
    ZeroVector3 way;
    const std::vector<CExplosiveTarget *> mines = Mines();
    g_IsSafe = [mines = Mines()](const std::vector<ZeroVector3> &way) {
        for (size_t i = 1; i < way.size(); i++)
            for (CExplosiveTarget *pTarget : mines)
                if (FromSegment(pTarget->GetPosition(), way[i - 1], way[i]) < CLEAR)
                    return false;
        return true;
    };
    for (size_t i = 1; i < path.size() && !pMine; i++)
        for (CExplosiveTarget *pTarget : mines)
            if (FromSegment(pTarget->GetPosition(), path[i - 1], path[i]) < CLEAR)
                pMine = pTarget, way = (path[i] - path[i - 1]).GetNormalizeXZ();
    if (!pMine)
        return Drive(goal);
    const ZeroVector3 middle = pMine->GetPosition(), side(-way.z, 0.0f, way.x);
    for (float off = 0.0f; off < 20.0f; off += 0.5f)
        for (const float sign : {1.0f, -1.0f}) {
            const ZeroVector3 gap = middle + side * (off * sign), before = gap - way * 8.0f, behind = gap + way * 6.0f;
            bool bClear = true;
            for (CExplosiveTarget *pTarget : mines)
                bClear = bClear && FromSegment(pTarget->GetPosition(), before, behind) >= CLEAR;
            const std::vector<ZeroVector3> through = bClear ? VehiclePath(before, behind) : std::vector<ZeroVector3>();
            for (size_t i = 1; i < through.size(); i++)
                bClear = bClear && FromSegment(through[i], before, behind) < 0.5f;
            if (!bClear || through.empty())
                continue;
            Tell("the vehicle goes through the gap at %.1f %.1f", gap.x, gap.z);
            for (int i = 0; i < 4 && Vehicle() && Flat(Vehicle()->GetWorldPos(), before) > 1.0f; i++)
                SendVehicle(before);
            if (!Vehicle() || Flat(Vehicle()->GetWorldPos(), before) > 3.0f)
                return 0.0f;
            SendVehicle(behind, true);
            return Vehicle() ? Flat(Vehicle()->GetWorldPos(), start) : 0.0f;
        }
    Tell("mines in the way of the vehicle at %.1f %.1f, at %.1f %.1f", start.x, start.z, middle.x, middle.z);
    int place = 0;
    while (place < 3 && !GetUnit(place).IsViewed())
        place++;
    const bool bBreached = Breach(pMine);
    Take(place);
    return bBreached ? 2.0f : 0.0f;
}

// The vehicle the objective is about, which has to be destroyed
CAIVehicle *FindHostileVehicle(const Goal &goal) {
    for (const Objective &o : Objectives())
        if (o.objective->GetObjectiveID().crc == goal.id)
            for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
                if (CAIVehicle *pVehicle = node->info->GetAIVehicle(); pVehicle && pVehicle != Vehicle() && !pVehicle->IsOut() &&
                        pVehicle->IsHostileTo(*Vehicle()) && Flat(pVehicle->GetWorldPos(), o.pos) < 4.0f) {
                    return pVehicle;
                }
    return nullptr;
}

float DriveAroundMines(const ZeroVector3 &goal);

// The vehicle in view fires at another one or at a man, from another place when that does no harm
bool Duel(CCore *pCore) {
    static std::map<uint32_t, std::vector<ZeroVector3>> s_AllUseless;
    std::vector<ZeroVector3> &s_Useless = s_AllUseless[pCore->_cCoreName.crc];
    CAIVehicle *pEnemy = pCore->GetAIVehicle();
    const ZeroVector3 at = Vehicle()->GetWorldPos(), pos = pCore->_pActor->GetWorldPos(), up(0.0f, 2.0f, 0.0f);
    const auto isNew = [&](const ZeroVector3 &place) {
        return std::none_of(s_Useless.begin(), s_Useless.end(), [&](const ZeroVector3 &other) { return Flat(place, other) < 8.0f; });
    };
    const auto healthOf = [&] { return !pCore->_pActor || pCore->_pActor->IsOut() ? 0 : pEnemy ? static_cast<int>(pEnemy->GetVehicle()->_lCurrentHealth) : 1; };
    const int health = healthOf();
    if (isNew(at) && Cannon(pos + ZeroVector3(0.0f, 1.2f, 0.0f))) {
        const int now = healthOf();
        Tell("%08x at %.1f %.1f has %d left", pCore->_cCoreName.crc, pos.x, pos.z, now);
        if (now >= health)
            s_Useless.push_back(at);
        return true;
    }
    if (isNew(at))
        s_Useless.push_back(at);
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    std::vector<std::pair<float, ZeroVector3>> places;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext())
        if (const ZeroVector3 cell = node->info->GetPos(); Flat(cell, pos) > 12.0f && Flat(cell, pos) < 80.0f && Flat(cell, at) > 6.0f &&
                isNew(cell) && CursorUtil::IsLineFree(cell + up, pos + up))
            places.emplace_back(Flat(cell, at), cell);
    std::sort(places.begin(), places.end(), [](const auto &a, const auto &b) { return a.first < b.first; });
    int tried = 0;
    for (const auto &[away, place] : places) {
        if (VehiclePath(at, place).empty())
            continue;
        Tell("to another place for the gun, %.1f %.1f", place.x, place.z);
        s_Useless.push_back(place);
        for (int i = 0; i < 4 && Vehicle() && Flat(Vehicle()->GetWorldPos(), place) > 2.0f; i++) {
            const float before = Flat(Vehicle()->GetWorldPos(), place);
            if (DriveAroundMines(place) < 1.0f || !Vehicle() || Flat(Vehicle()->GetWorldPos(), place) > before - 1.0f)
                break;
        }
        if (!Vehicle())
            return true;
        s_Useless.pop_back();
        if (Flat(Vehicle()->GetWorldPos(), place) < 4.0f)
            return true;
        s_Useless.push_back(place);
        if (++tried == 3)
            break;
    }
    return tried > 0;
}

// Men left behind can hold up the next ones, only so many live at once: the vehicle clears its surroundings
bool DuelMen() {
    static std::map<uint32_t, int> s_Tries;
    CAIVehicle *pVehicle = Vehicle();
    std::vector<std::pair<float, CCore *>> men;
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && !pMan->IsOut() && !pMan->IsSurrendered() && pMan->IsHostileTo(*pVehicle) &&
                s_Tries[node->info->_cCoreName.crc] < 6)
            if (const float away = Flat(pMan->GetFeetPos(), pVehicle->GetWorldPos()); away < 100.0f)
                men.emplace_back(away, node->info);
    std::sort(men.begin(), men.end());
    for (const auto &[away, core] : men) {
        s_Tries[core->_cCoreName.crc]++;
        if (Duel(core))
            return true;
    }
    return false;
}

// The team in view goes there and does what the bottom button offers there. True: the goal is no longer one.
bool Visit(const Goal &goal) {
    int still = 0, round = 0, duels = 0;
    float nearest = 1e9f;
    const uint32_t begun = Now();
    const auto isLate = [&] {  // a vehicle that stands about could help (UseVehicle)
        return Now() > begun + 240000 && (careful::g_bOn || (!Vehicle() && (GetUnit(0).pVehicle || GetUnit(1).pVehicle || GetUnit(2).pVehicle || GetUnit(3).pVehicle)));
    };
    for (int i = 0; i < 80 && still < 4 && Active(goal) && !isLate(); i++) {
        EverySecond();
        if (Vehicle() && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {
            if (FindExplosiveTarget(goal.pos))
                return false;
            CAIVehicle *pEnemy = goal.kind == Goal::OBJECTIVE ? FindHostileVehicle(goal) : nullptr;
            if (pEnemy && Duel(pEnemy->_pCore))
                continue;
            if (still && duels++ < 3 && DuelMen())
                continue;
            const float gone = Flat(goal.pos, Vehicle()->GetWorldPos()) < 3.0f ? 0.0f : DriveAroundMines(goal.pos);
            const float now = Vehicle() ? Flat(goal.pos, Vehicle()->GetWorldPos()) : nearest;
            still = gone < 1.0f || now > nearest - 1.0f ? still + 1 : 0;
            nearest = std::min(nearest, now);
            continue;
        }
        CAISoldier *pViewed = Viewed();
        if (!pViewed || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {
            Wait(15);
            continue;
        }
        ZeroVector3 pos = goal.pos;
        for (const Objective &o : Objectives())  // some move
            if (goal.kind == Goal::OBJECTIVE && o.objective->GetObjectiveID().crc == goal.id)
                pos = o.pos;
        if (Fight(goal.kind == Goal::OBJECTIVE ? &pos : nullptr))
            continue;
        const float away = Flat(pos, pViewed->GetFeetPos());
        bool bMoved = false;  // a way round something leads away from the goal at first
        CCASEVAC *pMedic = g_HUD->GetTeam() && g_HUD->GetTeam()->GetRoot()->IsCarryingDeep() ? CCASEVACManager::Get().FindNearest(g_HUD->GetTeam(), pViewed->GetFeetPos()) : nullptr;
        if (pMedic && Flat(pMedic->GetPosition(), pViewed->GetFeetPos()) < 25.0f) {
            Tell("to the medic");
            CAITeam *pTeam = g_HUD->GetTeam();
            UseAid(pMedic, [&] { return pTeam->GetRoot()->IsCarryingDeep(); });
        } else if (away >= 1.5f)
            bMoved = Go(pos, 20.0f);
        const float now = Viewed() ? Flat(pos, Feet()) : away;
        if (still && goal.kind == Goal::OBJECTIVE && now < 12.0f && Active(goal) && Hunt())
            continue;
        still = now <= nearest - 1.0f ? 0 : bMoved && ++round % 3 ? still : still + 1;
        nearest = std::min(nearest, now);
        if (now < 4.0f && Active(goal)) {
            WaitUntilIdle(3);
            CExplosiveTarget *pTarget = FindExplosiveTarget(pos);
            if (pTarget && !HasExplosives(g_HUD->GetTeam())) {
                Tell("no explosives left");
                if (!Resupply())
                    return false;
                nearest = 1e9f;
                continue;
            }
            Push(fsw::input::kCross, 2, 30);
            if (pTarget)
                BlowUp(pTarget);
            WaitUntilIdle(12);
            if (careful::g_bOn && goal.kind == Goal::OBJECTIVE && Active(goal) && !pTarget && ++g_Stood[goal.id] % 2 == 0)
                return false;
            if (goal.kind == Goal::TRIGGER && Active(goal)) {
                Tell("there, and the area is still waited for");
                TellThreats();
            }
        }
    }
    if (goal.kind == Goal::TRIGGER && !Active(goal))
        Secure();
    return !Active(goal);
}

// Something near by that the script lets a team pick up or switch on: it goes there and does it
bool UseNear() {
    static std::map<int, int> s_Tries;
    for (auto *node = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); node; node = node->GetNext()) {
        const auto *pObject = dynamic_cast<const CManualTriggerActivator *>(node->info);
        if (!pObject || !pObject->_bActive || !pObject->_pTriggerArea || !pObject->_pTriggerArea->GetParserData() || s_Tries[pObject->_iID] >= 3)
            continue;
        const ZeroVector3 pos(pObject->_pTriggerArea->GetParserData()->_Matrix.posit___);
        if (Flat(pos, Feet()) > 80.0f)
            continue;
        static std::map<int, uint32_t> s_Later;
        if (Now() < s_Later[pObject->_iID])
            continue;
        s_Later[pObject->_iID] = Now() + 60000;
        Tell("to what can be used at %.1f %.1f %.1f", pos.x, pos.y, pos.z);
        // Who of them stands inside can use it
        const auto findUser = [&] {
            for (int role = CAISoldier::ROLE_TEAMLEADER; role >= CAISoldier::ROLE_RIFLEMAN; role--) {
                CCore *pCore = CHUDCmd::Get().GetCore(role);
                CAISoldier *pMan = pCore ? pCore->GetAISoldier() : nullptr;
                if (pMan && !pMan->IsOut() && pObject->_pTriggerArea->PointInside(pMan->GetFeetPos(), nullptr))
                    return role;
            }
            return 0;
        };
        for (int i = 0; i < 6 && Viewed() && !findUser(); i++) {
            const ZeroVector3 feet = Feet();  // a little beyond, when they stop short of it
            March(Flat(feet, pos) < 2.0f ? pos + (pos - feet).GetNormalizeXZ() * (0.5f * static_cast<float>(i)) : pos, 20.0f);
            WaitUntilIdle(5);
        }
        if (findUser())
            s_Tries[pObject->_iID]++;
        const uint16_t select[] = {0, fsw::input::kDown, fsw::input::kLeft, fsw::input::kRight, fsw::input::kUp};
        for (int i = 0; i < 4 && Viewed() && pObject->_bActive; i++) {
            if (MovementCursor()._State != 0)  // else it is an order to go
                Push(fsw::input::kCircle, 2, 15);
            if (const int role = findUser(); role && Viewed()->GetStartingRole() != role)
                Push(select[role], 2, 15);
            Push(fsw::input::kCross, 2, 60);
        }
        Push(fsw::input::kUp, 2, 10);
        const bool bUsed = !pObject->_bActive;
        Tell("it %s", bUsed ? "is used" : "can't be used from here");
        for (int i = 0; i < 30 * 30 && !(Viewed() && g_HUD->GetTeam()->GetRoot()->_bAllowOrders); i++)  // the scene
            Step();
        return true;
    }
    return false;
}

// The game has saved by itself: back to that moment, the way a player would go on another day
void ReloadOwnSave() {
    if (!g_bOwnSaves || State() != NETSTATE_SINGLEPLAYERLOOP || LastSave() <= g_LastSave)
        return;
    g_Hold = {};
    const uint32_t left = Now();
    LeaveAndContinue();
    Tell("left at %.2f, loaded the game's own save", left / 1000.0);
    if (Now() > left)
        Finish(1, "the save is of a later time");
    if (Now() < g_LoadedAt + 1000)
        Finish(1, "the game saved again as soon as it was loaded");
    g_LoadedAt = Now();
    g_LastSave = LastSave();
    g_LastReport = 0;
    g_Tries.clear();
    g_Flanks.clear();
    g_Visits.clear();
    g_Stood.clear();
    Protect();
}

void Forget() {
    careful::Forget();
    g_Hold = {};
    g_LastSave = LastSave();
    g_LastReport = 0;
    g_Tries.clear();
    g_Flanks.clear();
    g_Visits.clear();
    g_Stood.clear();
}

// The first mission teaches. False: go on as in the others
bool Lessons() {
    static lessons::Followed s_Followed;
    if (g_Mission)
        return false;
    if (!lessons::IsOver()) {
        // the rest of the enemies are sought as in the other missions
        if (lessons::Next() || !lessons::g_bLessonsOver)
            return true;
        g_bLesson = false;
        return false;
    }
    g_bLesson = false;
    if (s_Followed.Is(Hint()))
        Tell("%s", HintText().c_str());
    // the end is Delta's: the gunner on the Humvee
    static int s_Taken = 0;
    if (const Unit delta = GetUnit(3); delta && !delta.IsViewed() && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) && s_Taken < 20) {
        s_Taken++;
        return Take(3);
    }
    return s_Followed.Again();
}

struct Tries {
    int count = 0;
    uint32_t last = 0;
};
std::map<std::pair<int, int>, Tries> g_Charges;  // of a player at a place; a new squad tries again, and the same one later

// What the side of the viewed squad can blow up: the squad lays a charge or takes one along first
bool Attack(int turn) {
    const CRC side = CUIPlayerManager::Get().GetLocalPlayer()._factionName;
    for (CExplosiveTarget *pTarget : Mines()) {
        if (pTarget->_cOwnerFaction != side && pTarget->_cOwnerFaction != CRC("ANY_FACTION"))
            continue;
        Tries &tries = g_Charges[{turn, pTarget->_iID}];
        if (tries.count >= 4 && Now() < tries.last + 120000)
            continue;
        tries = {tries.count >= 4 ? 1 : tries.count + 1, Now()};
        const ZeroVector3 pos = pTarget->GetPosition();
        Tell("player %d lays a charge at %.1f %.1f %.1f", turn + 1, pos.x, pos.y, pos.z);
        Breach(pTarget);
        return true;
    }
    return false;
}

// Why the side of a player without men gets none, now and then
void TellReserves(int turn, unsigned int points) {
    static std::map<int, int> s_Told;
    if (s_Told[turn]++ % 50 == 0) {
        CPlayer *pPlayer = CPlayerManager::Get().GetLocalPlayer();
        Tell("player %d can't call men in: %u places, %d left", turn + 1, points, pPlayer->GetTicketCount());
        for (auto *slot = pPlayer->_slotList.GetFirst(); slot; slot = slot->GetNext())
            Tell("  slot %08x: %d tickets", slot->info->_crcSlotName.crc, slot->info->_iSpawnTickets);
        for (auto *node = CSpawnManager::Get()._encounterList.GetFirst(); node; node = node->GetNext()) {
            const CSpawnEncounter &encounter = *node->info;
            std::string men;
            for (auto *man = encounter._characterList.GetFirst(); man; man = man->GetNext())
                men += Text(" %08x: state %d, %d deaths, value %d, priority %d", man->info->_cCoreName.crc,
                        static_cast<int>(man->info->_coreState), man->info->_iNumberOfDeaths, man->info->_iSpawnValue, man->info->_iSpawnPriority);
            Tell("  %08x of %08x active %d on %d wait %.1f pool %d of at most %d:%s", encounter._encounterName.crc,
                    encounter._pParentSlot ? encounter._pParentSlot->_crcSlotName.crc : 0, encounter._bActive, encounter._bOnSwitchValue,
                    encounter._fSpawnCounter, encounter._iPoolSize, encounter._iMaxValue, men.c_str());
        }
        for (auto *man = CSpawnManager::Get()._CoreList.GetFirst(); man; man = man->GetNext())
            if (CAIActor *pActor = man->info->_pActor)
                Tell("  man %08x of %08x, damage %d, out %d, at %.1f %.1f", man->info->_cCoreName.crc,
                        CFactionManager::Get().GetSlot(man->info) ? CFactionManager::Get().GetSlot(man->info)->_crcSlotName.crc : 0,
                        pActor->GetSoldierPtr() ? static_cast<int>(pActor->GetSoldierPtr()->_pSoldier->_DmgState) : -1, pActor->IsOut(),
                        pActor->GetWorldPos().x, pActor->GetWorldPos().z);
        Tell("  mode of the map %d, shown %d, message mode %d", static_cast<int>(g_HUDRadar->_Mode), g_HUDRadar->_bVisible, static_cast<int>(g_HUD->_SpectatorMode));
    }
}

// Brings the next men in from the map, where the side has any left
bool CallIn(int turn) {
    HUDRadar &map = *g_HUDRadar;
    const auto push = [](uint16_t button, int after) {  // the map is a page
        g_Hold = {};
        for (int k = 0; k < after; k++)
            Raw(k < 2 ? button : 0);
    };
    push(fsw::input::kTriangle, 30);
    if (!map._bVisible) {
        // Men without a leader still stand somewhere, recruits for example: the button opens the map of the teams, only as
        // long as it is held, and the left stick's button turns that into the map of the places
        for (int k = 0; k < 60; k++) {
            g_Hold = {};
            Raw(static_cast<uint16_t>(fsw::input::kTriangle | (k == 40 || k == 41 ? fsw::input::kL3 : 0)));
        }
        push(0, 10);
    }
    if (map._Mode != HUD_RADAR_MODE_SPAWN_POINTS || !map._bVisible) {
        TellReserves(turn, 0);
        return false;
    }
    const auto points = map._SpawnPointArray.GetSize();
    for (unsigned int i = 0; i < 8 && map._bVisible; i++) {
        if (map._spawnCharacterList.GetCount() > 0 && !map._bBlockSpawn) {
            Tell("player %d calls men in, %d to choose from, %d left", turn + 1, map._spawnCharacterList.GetCount(),
                    CPlayerManager::Get().GetLocalPlayer()->GetTicketCount());
            push(fsw::input::kCross, 90);
            if (Viewed())
                return true;
        }
        if (!map._bVisible)
            return false;
        const uint8_t ways[][2] = {{0xff, 0x80}, {0x80, 0x00}, {0x00, 0x80}, {0x80, 0xff}};
        g_Hold.lx = ways[i % 4][0];
        g_Hold.ly = ways[i % 4][1];
        for (int k = 0; k < 6; k++)
            Raw();
        push(0, 20);
    }
    TellReserves(turn, points);
    if (map._bVisible)
        push(fsw::input::kTriangle, 15);
    return false;
}

void TellUnits() {
    for (int place = 0; place < 4; place++)
        if (const Unit unit = GetUnit(place))
            Tell("  place %d: %s %08x of player %d", place, unit.pTeam ? "team" : "vehicle",
                    unit.pTeam ? unit.pTeam->_Label.crc : unit.pVehicle->_cCoreName.crc, GetLeadingPlayer(unit) + 1);
}

bool g_bHunts = false;  // against each other: at the nearest enemy, wherever he is, instead of to the objectives

// To the nearest enemy, then at him
void Charge() {
    static int s_Turn = 0;
    if (s_Turn++ % 8 == 0)
        g_Tries.clear(), g_Flanks.clear();
    std::vector<Enemy> enemies = Enemies(1000.0f);
    if (enemies.empty()) {
        Wait(30);
        return;
    }
    const Enemy &enemy = *std::min_element(enemies.begin(), enemies.end(), [](const Enemy &a, const Enemy &b) { return a.away < b.away; });
    if (enemy.away > 30.0f || !enemy.exposed)
        Go(enemy.pos, 25.0f);
    if (!Viewed() || !Alive(enemy))
        return;
    const float away = Flat(enemy.Man()->GetFeetPos(), Feet());
    if (s_Turn % 3 == 0 && away > 12.0f && away < 35.0f && IsUnlocked(CScriptManager::BUTTON_GRENADECURSOR))
        ThrowGrenade(enemy.Man()->GetFeetPos(), 4.0f);
    if (Viewed() && Alive(enemy) && s_Turn % 3 == 1 && Exposed(enemy.Man()) && IsUnlocked(CScriptManager::BUTTON_FIRESECTOR)) {
        FireAt(enemy.Man()->GetFeetPos());
        for (int i = 0; i < 30 * 8 && Alive(enemy) && Viewed(); i++)
            Step();
    }
    if (Viewed() && !Fight() && Viewed())
        Hunt(60.0f);
}

// Against each other: one after the other does something for his side, shoots at whom he sees, goes where his
// objective is and uses what can be used there. The squads of the others defend themselves in the meantime.
[[noreturn]] void PlayRound() {
    std::map<std::pair<int, uint32_t>, int> visits;
    std::map<int, bool> waits;
    std::map<int, int> turns;
    int rides = 0;
    std::map<int, std::pair<uint32_t, int>> chosen;  // for each player, and how many orders ago
    for (int turn = 0;; turn = (turn + 1) % local_players::Count()) {
        g_Hold = {};
        Act(turn);
        Wait(10);
        EverySecond();
        if (Vehicle() && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {  // back to those on foot, or on with it alone
            int place = 0;
            while (place < 4 && !GetUnit(place).pTeam)
                place++;
            if (place == 4 || !Take(place)) {
                if (const std::vector<Objective> objectives = Objectives(); !objectives.empty() && Vehicle())
                    Drive(objectives[static_cast<size_t>(rides++ / 8) % objectives.size()].pos);
                continue;
            }
        }
        const bool bGone = !Viewed() || !g_HUD->GetTeam();
        if (bGone != waits[turn] && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE))
            Tell("player %d %s", turn + 1, (waits[turn] = bGone) ? "has no squad" : "has a squad"), TellUnits(), g_Charges.clear();
        if (bGone) {
            if (!CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE))
                CallIn(turn);
            continue;
        }
        if (CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE))
            continue;
        if (g_bHunts) {
            Charge();
            continue;
        }
        // Every other time on, whoever is in the way: the way to a better place to shoot from often leads back
        if ((turns[turn]++ % 2 == 0 && Fight()) || !Viewed() || Attack(turn) || !Viewed() || UseNear() || !Viewed())
            continue;
        const Objective *pNext = nullptr;
        const std::vector<Objective> objectives = Objectives();
        const auto count = [&](const Objective &o) { return visits[{turn, o.objective->GetObjectiveID().crc}]; };
        auto &[chosenId, orders] = chosen[turn];
        for (const Objective &o : objectives)
            if (o.objective->GetObjectiveID().crc == chosenId && orders < 12)
                pNext = &o;
        if (!pNext) {
            orders = 0;
            for (const Objective &o : objectives)
                if (!pNext || count(o) < count(*pNext))
                    pNext = &o;
        }
        if (!pNext) {
            Hunt(250.0f);
            continue;
        }
        const uint32_t id = pNext->objective->GetObjectiveID().crc;
        chosenId = id;
        orders++;
        const ZeroVector3 pos = pNext->pos;
        if (visits[{turn, id}] % 5 == 0)
            Tell("player %d to objective %08x at %.1f %.1f %.1f", turn + 1, id, pos.x, pos.y, pos.z);
        const ZeroVector3 from = Feet();
        bool bMoved = Go(pos, 25.0f);
        for (int i = 0; i < 90 && Viewed() && !bMoved; i++) {  // out of cover they start late
            Step();
            bMoved = Viewed() && Flat(Feet(), from) > 0.5f;
        }
        if (!Viewed())
            continue;
        const bool bThere = Flat(Feet(), pos) < 5.0f;
        if (bThere)
            Push(fsw::input::kCross, 2, 30);
        if (bThere || !bMoved || orders >= 12) {
            visits[{turn, id}]++;
            orders = 12;
        }
        if (bThere && Viewed())
            Hunt(60.0f);
    }
}

// Men behind cover hold a team up for ever. When no objective has been done for five minutes and there is a vehicle of ours
// with a gun, it takes over: first against the enemy's vehicles, then against the men, then on to the objectives.
bool UseVehicle() {
    static int s_Done = -1;
    static uint32_t s_Since = 0;
    if (g_Done != s_Done || Now() < s_Since)
        s_Done = g_Done, s_Since = Now();
    if (Now() < s_Since + 300000)
        return false;
    s_Since = Now();
    for (int place = 0; place < 4 && !Vehicle(); place++)
        if (GetUnit(place).pVehicle)
            Take(place);
    if (!Vehicle()) {
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
            if (CAIVehicle *pVehicle = node->info->GetAIVehicle())
                Tell("no vehicle to take: %08x at %.1f %.1f, out %d, hostile %d, controllable %d, %d left", node->info->_cCoreName.crc, pVehicle->GetWorldPos().x,
                        pVehicle->GetWorldPos().z, pVehicle->IsOut(), Viewed() && pVehicle->IsHostileTo(*CHUDCmd::Get().GetViewedCore()->_pActor),
                        HUDUtil::IsVehicleControllable(node->info), static_cast<int>(pVehicle->GetVehicle()->_lCurrentHealth));
        return false;
    }
    Tell("the vehicle takes over");
    std::vector<CCore *> enemies;
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAIVehicle *pVehicle = node->info->GetAIVehicle(); pVehicle && pVehicle != Vehicle() && !pVehicle->IsOut() && pVehicle->IsHostileTo(*Vehicle()))
            enemies.push_back(node->info);
    for (CCore *pEnemy : enemies)
        for (int i = 0; i < 12 && Vehicle() && pEnemy->GetAIVehicle() && !pEnemy->GetAIVehicle()->IsOut() && Duel(pEnemy); i++) {}
    for (int i = 0; i < 8 && Vehicle() && DuelMen(); i++) {}
    if (const Goal goal = Vehicle() ? Next(Vehicle()->GetWorldPos()) : Goal(); goal.kind == Goal::OBJECTIVE)
        Visit(goal);
    s_Since = Now();
    if (Vehicle())
        SwitchTeam();
    return true;
}

[[noreturn]] void Play() {
    for (int idle = 0;;) try {
        ReloadOwnSave();
        EverySecond();
        if (Lessons())
            continue;
        CCore *pViewed = CHUDCmd::Get().GetViewedCore();
        if (!pViewed || !pViewed->_pActor || CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {
            // A whole team is down: the game asks to pick another one
            if (!pViewed && g_HUD->_TeamDeathType == HUD_TEAM_DEATH_SELECT && !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE)) {
                Wait(30);
                for (int place = 0; place < 4 && !Viewed(); place++)
                    if (GetUnit(place).pTeam && Take(place))
                        Tell("the team is out, on with the one at place %d", place);
            }
            Step();
            continue;
        }
        if (UseVehicle() || Fight() || (Viewed() && UseNear()))
            continue;
        if (careful::g_bOn && Viewed() && Now() > careful::g_SuppliedAt + 120000 && careful::IsShort()) {
            careful::g_SuppliedAt = Now();
            Resupply();
            continue;
        }
        const Goal goal = Next(pViewed->_pActor->GetWorldPos());
        if (goal.kind != Goal::OBJECTIVE && Viewed() && Hunt(250.0f))
            continue;
        if (goal.kind == Goal::NONE) {
            if (++idle % 10 == 0) {
                TellEnemies();
                g_Visits.clear();
    g_Stood.clear();
                g_Tries.clear();
                g_Flanks.clear();
            }
            Wait(15);
            continue;
        }
        idle = 0;
        Tell("going to %s %08x at %.1f %.1f %.1f", goal.kind == Goal::OBJECTIVE ? "objective" : "area", goal.id, goal.pos.x, goal.pos.y, goal.pos.z);
        g_Visits[goal.id]++;
        if (goal.place >= 0 && !GetUnit(goal.place).IsViewed())
            Take(goal.place);
        for (int i = 0; i < 3 && !Visit(goal); i++)
            SwitchTeam();  // what one team can't do, perhaps another or all can
    } catch (PlayedAgain) {
        Forget();
    }
}

}  // namespace

//   th_campaign_tests MISSION [--seconds N] [--objectives N] [--save SECOND | own | drives] [--invincible]
//                     [--next] [--keep DIR [--every SECONDS]] [--continue DIR] [--route FILE]
//                     [--careful] [--lives N] [--difficulty easy | hard | iron] [--seed N]
//                     [--pictures DIR --from SECOND --to SECOND] [--coop | --players N] [--hashes FILE] [--playback] [--touch]
// --save SECOND saves there, --save own waits for the saves of the game itself; --save drives saves once on every
// recorded way of a vehicle; it leaves the mission and goes on from the main menu.
// --keep saves every five minutes (or as said) and copies the profile to DIR/SECOND, --continue goes on from such a one.
// --invincible: nobody on our side can be hurt and the ammunition does not run out.
// --careful: from cover to cover, one team holds the enemy down, the wounded to the medic, magazines (tests/careful.h).
// --lives N: a lost mission goes on from its last save, so often; the first time after the battle drill's film.
// --seed N: the random numbers the mission begins with.
// --next: after the victory it goes through the pages of the score into the next mission.
// --coop: as a mission for two players with split screen, the pilot plays for both.
// v0, v1.. for MISSION: a versus map with split screen and --players N; it passes when the round is played to its end.
// --players: so many windows (split screen), the pilot plays in the first one; --layout beside, above, row or wide.
// --hashes: the hash of the state of every second (tools/th/hashparts.py).
// --record: the whole mission as a replay, for tools/th/recordings.py.
// --playback: when the time is over it plays the replay of it, with a camera that sees something else than the pilot.
// --touch: from the mission's loading on the pilot has only the touch screen (tests/touch_hands.h).
// It passes when the mission is won or as many objectives as asked for are done in the time.
static void BeCareful() {
    careful::g_bOn = true, g_OnDown = careful::Learn, g_IsHot = [] { return !careful::IsCarrying() && !careful::Dangers().empty(); };
}

#if defined(TH_NET_TESTS)  // part of th_net_tests: every machine has this pilot
namespace fswth::pilot {
void PlayOverNetwork(bool bVersus, int mission, bool bCareful, bool bHunts) {
    if (bVersus) {
        g_EachStep = [] { g_Losses.Update(), g_Sides.Update(); };
        g_CheckRound = [] { g_Losses.Sum(); return g_Sides.Sum(); };
    }
    g_bHunts = bHunts;
    if (bCareful)
        BeCareful();
    g_Mission = mission;  // the first one has a pilot of its own
    g_bVersus = bVersus;
    g_bCoop = !bVersus;
    g_EachSecond = Watch;
    if (bVersus)
        PlayRound();
    Play();
}
}  // namespace fswth::pilot
[[maybe_unused]] static int Main(int argc, char **argv) {
#else
int main(int argc, char **argv) {
#endif
    g_bVersus = argc > 1 && argv[1][0] == 'v';
    const int mission = g_Mission = argc > 1 ? std::atoi(argv[1] + g_bVersus) : 0;
    const char *route = nullptr, *from = nullptr;
    bool bTouch = false;
    TProfileDifficulty difficulty = eEasy;
    for (int i = 2; i < argc; i++) {
        if (!std::strcmp(argv[i], "--invincible")) {
            g_Invincible = true;
            continue;
        }
        if (!std::strcmp(argv[i], "--endless")) {
            g_bEndless = true;
            continue;
        }
        if (!std::strcmp(argv[i], "--careful")) {
            BeCareful();
            continue;
        }
        if (!std::strcmp(argv[i], "--coop")) {
            g_bCoop = true;
            continue;
        }
        if (g_bVersus && !std::strcmp(argv[i], "--players") && i + 1 < argc) {
            g_Versus = std::atoi(argv[++i]);
            continue;
        }
        if (!std::strcmp(argv[i], "--next")) {
            g_Won = NextMission;
            continue;
        }
        if (!std::strcmp(argv[i], "--touch")) {
            bTouch = std::getenv("FSW_DEV_TOUCH");  // asked for before main()
            if (!bTouch) {
                std::puts("--touch needs FSW_DEV_TOUCH=1");
                return 2;
            }
            continue;
        }
        if (!std::strcmp(argv[i], "--playback")) {
            g_TimeOver = PlayBack;
            continue;
        }
        if (i + 1 >= argc)
            break;
        const char *name = argv[i], *value = argv[++i];
        if (!std::strcmp(name, "--seconds"))
            g_Seconds = std::atoi(value);
        else if (!std::strcmp(name, "--lives"))
            g_Lives = std::atoi(value), g_Lost = PlayAgain;
        else if (!std::strcmp(name, "--difficulty"))
            difficulty = !std::strcmp(value, "hard") ? eHard : !std::strcmp(value, "iron") ? eIron : eEasy;
        else if (!std::strcmp(name, "--seed"))
            CRandomManager::Get().ResetSeeds(static_cast<unsigned int>(std::strtoul(value, nullptr, 0)));
        else if (!std::strcmp(name, "--objectives"))
            g_Wanted = std::atoi(value);
        else if (!std::strcmp(name, "--save") && !std::strcmp(value, "own"))
            g_bOwnSaves = true;
        else if (!std::strcmp(name, "--save") && !std::strcmp(value, "drives"))
            g_Drives.bAll = true;
        else if (!std::strcmp(name, "--save"))
            g_SaveAt = std::atoi(value);
        else if (!std::strcmp(name, "--watch"))
            for (std::string text = value; !text.empty(); text.erase(0, text.find(',') == std::string::npos ? text.size() : text.find(',') + 1))
                g_Watched.emplace_back(text.substr(0, text.find(',')), -2);
        else if (!std::strcmp(name, "--keep"))
            g_Keep = value;
        else if (!std::strcmp(name, "--every"))
            g_KeepEvery = std::max(1, std::atoi(value));
        else if (!std::strcmp(name, "--continue"))
            from = value;
        else if (!std::strcmp(name, "--route"))
            route = value;
        else if (!std::strcmp(name, "--pictures"))
            g_Pictures = value;
        else if (!std::strcmp(name, "--players"))
            split_screen::SetPlayers(std::atoi(value) == 2 ? std::vector<int>{0, 1} : std::atoi(value) == 3 ?
                    std::vector<int>{0, 1, 2} : std::vector<int>{0, 1, 2, 3});
        else if (!std::strcmp(name, "--layout"))  // beside, above, row, wide
            split_screen::SetOptions({!std::strcmp(value, "beside") ? split_screen::Pair::SIDE_BY_SIDE :
                    !std::strcmp(value, "above") ? split_screen::Pair::ABOVE : split_screen::Pair::AUTOMATIC,
                    !std::strcmp(value, "row"), !std::strcmp(value, "wide")});
        else if (!std::strcmp(name, "--hashes"))
            hash_log::Open(value);
        else if (!std::strcmp(name, "--record"))
            g_Record = value, g_ReplaySize = 0x1000000;
        else if (!std::strcmp(name, "--lines")) {
            g_Lines = value;
            speech_lengths::g_AfterLoading = ShareLines;
        } else if (!std::strcmp(name, "--from"))
            g_PictureFrom = std::atoi(value);
        else if (!std::strcmp(name, "--to"))
            g_PictureTo = std::atoi(value);
    }
    if (!g_Won)
        g_Won = TellScore;
    g_EachSecond = Watch;
    g_EachStep = [] { g_Losses.Update(), g_Drives.Update(); };
    if (g_bVersus) {
        g_EachStep = [] { g_Losses.Update(), g_Sides.Update(); };
        g_CheckRound = [] { return g_Sides.Sum(); };
    }
    if (std::getenv("IDLES"))
        g_EachStep = TellIdles;
    Install();
    SetUnportedQuiet(false);
    g_User = NewUserFolder();
    if (from)
        std::filesystem::copy(from, g_User, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
    const auto level = [&] {
        CCampaignManager &campaigns = CCampaignManager::Get();
        return g_bVersus ? campaigns.GetVersusCampaign(mission).GetLevel(0).displayName : campaigns.GetCoopCampaign(0).GetLevel(mission).displayName;
    };
    const bool bStarted = Start(g_User, g_Pictures.empty() ? g_Pictures : g_Pictures / "x");
    if (bStarted && !from)
        CProfileManager::Get().SetCurrentDifficulty(difficulty), CProfileManager::Get()._bChangedDifficultyFlag = false;
    if (!bStarted || (!from && !(g_bCoop || g_bVersus ? ChooseTogether(level(), g_bCoop ? 2 : g_Versus) : ChooseMission(mission))))
        Finish(1, "no start");
    if (g_bOwnSaves)
        CProfileManager::Get()._saveDefault = true;  // the answer to whether the profile without a name is to be saved
    g_LastSave = LastSave();
    if (from && !g_Invincible)
        g_EachStep = [] { MakeMortal(); g_Losses.Update(), g_Drives.Update(); };
    if (!g_Record.empty())
        g_EachStep = [] { KeepRecording(); g_Losses.Update(), g_Drives.Update(); };
    if (from)
        Continue(), Tell("goes on with%s", UnderWay().c_str());
    if (route && (g_Route.file = std::fopen(route, "w")))
        std::fputs("FSWROUTE 60\n", g_Route.file);
    touch_hands::g_bOn = bTouch;
    for (int i = 0; i < 6000 && !Playing(); i++)
        Raw(i % 40 < 3 ? fsw::input::kCross : 0);
    if (!Playing())
        Finish(1, "no mission");
    if (const char *where = std::getenv("REACH")) {
        ZeroVector3 at;
        int used = 0;
        for (; std::sscanf(where, "%f %f %f%n", &at.x, &at.y, &at.z, &used) == 3; where += used)
            TellReach("reach", at);
    }
    if (const char *where = std::getenv("WAY")) {  // from the leader
        ZeroVector3 at;
        if (std::sscanf(where, "%f %f %f", &at.x, &at.y, &at.z) == 3 && Viewed()) {
            std::string way;
            for (const ZeroVector3 &point : Path(Feet(), at))
                way += Text(" (%.1f %.1f %.1f%s)", point.x, point.y, point.z, IsNoGo(point) ? " off limits" : "");
            Tell("way to %.1f %.1f %.1f:%s", at.x, at.y, at.z, way.c_str());
        }
    }
    if (const char *where = std::getenv("GROUND")) {
        ZeroVector3 at;
        float half = 10.0f;
        if (std::sscanf(where, "%f %f %f %f", &at.x, &at.y, &at.z, &half) >= 3)
            TellGround(at, half);
    }
    if (const char *where = std::getenv("NOGO")) {
        ZeroVector3 at;
        float half = 60.0f;
        if (std::sscanf(where, "%f %f %f %f", &at.x, &at.y, &at.z, &half) >= 3)
            TellNoGo(at, half);
    }
    if (std::getenv("THREATS"))
        TellThreats(), TellVehicles();
    if (g_bVersus) {
        Tell("map %d, level %08x, begins at frame %u", mission, CSettings::Get()._currentLevel.crc, frame::Count());
        PlayRound();
    }
    Tell("mission %d, level %08x, difficulty %d, begins at frame %u", mission, CSettings::Get()._currentLevel.crc,
            static_cast<int>(CRulesManager::Get()._Difficulty), frame::Count());
    Play();
}
