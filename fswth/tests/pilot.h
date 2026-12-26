#pragma once
// A pilot for missions that has only a pad: it reads the state of the game, turns the camera, pushes the cursors and
// presses buttons. What it pressed is written as a route, which plays the same mission again: `fswth --input ROUTE`.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <map>
#include <memory>
#include <string>
#include <typeinfo>
#include <utility>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/CursorUtil.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/input/InputPort.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Constants.h"
#include "fswth/main/GameWorld.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/missing.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CHumanCore.h"
#include "fswth/runtime/player_devices.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/touch_hands.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth::pilot {

using namespace driver;

inline uint32_t Now() {
    return static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
}

inline CAISoldier *Viewed() {
    CCore *pCore = CHUDCmd::Get().GetViewedCore();
    return pCore ? pCore->GetAISoldier() : nullptr;
}

// Where he stands; nobody is in view for some steps when the last of a team falls: then where the last one stood
inline ZeroVector3 Feet() {
    static ZeroVector3 s_At(0.0f, 0.0f, 0.0f);
    if (CAISoldier *pViewed = Viewed())
        s_At = pViewed->GetFeetPos();
    return s_At;
}

inline void Tell(const char *format, auto... values) {
    std::printf("%7.2f ", Now() / 1000.0);
    if constexpr (sizeof...(values) == 0)
        std::fputs(format, stdout);
    else
        std::printf(format, values...);
    std::printf("\n");
}

struct Objective {
    CObjectiveManager::CObjective *objective;
    ZeroVector3 pos;
};

// Those of the player: against each other every side has its own
inline std::vector<Objective> Objectives() {
    std::vector<Objective> result;
    CCore *pViewed = CHUDCmd::Get().GetViewedCore();
    const bool bOwn = CNetState::Get().IsMultiplayer() && CCampaignManager::Get().IsVSMultiplayer();
    for (auto *node = CObjectiveManager::Get().GetObjectiveList().GetFirst(); node; node = node->GetNext())
        if (node->info->IsObjectiveActive() && (!bOwn || (pViewed && node->info->CanSee(pViewed))))
            result.push_back({node->info, node->info->GetObjectivePos()});
    return result;
}

inline unsigned g_Reports = 0;  // sent from the page for reports

inline void Report() {
    CAISoldier *pViewed = Viewed();
    std::string line;
    char text[200];
    if (pViewed) {
        const ZeroVector3 pos = pViewed->GetFeetPos();
        std::snprintf(text, sizeof text, "at %.1f %.1f %.1f", pos.x, pos.y, pos.z);
        line += text;
    } else if (CCore *pCore = CHUDCmd::Get().GetViewedCore(); pCore && pCore->_pActor) {
        const ZeroVector3 pos = pCore->_pActor->GetWorldPos();
        std::snprintf(text, sizeof text, "vehicle at %.1f %.1f %.1f", pos.x, pos.y, pos.z);
        line += text;
    }
    if (g_HUD->GetTeam())
        std::snprintf(text, sizeof text, " team %08x", g_HUD->GetTeam()->_Label.crc), line += text;
    std::snprintf(text, sizeof text, " ");
    line += text;
    for (int i = 0; CScriptManager::Get()._bLockAbilityEnabled && i < CScriptManager::NUM_ACTIONS; i++)
        line += CScriptManager::Get()._bLockAbilityEnabled &&
                CScriptManager::Get().IsLocked(static_cast<CScriptManager::TUIActionID>(i)) ? '#' : '.';
    if (CActivatePopup::pCurrent && CActivatePopup::Show())
        std::snprintf(text, sizeof text, " hint %08x", CActivatePopup::pCurrent->_cText.crc), line += text;
    for (const Objective &o : Objectives()) {
        std::snprintf(text, sizeof text, " | %08x (%.1f %.1f %.1f)%s", o.objective->GetObjectiveDescription().crc, o.pos.x, o.pos.y, o.pos.z,
                o.objective->IsObjectiveSecondary() ? " second" : "");
        line += text;
    }
    static std::string s_Last;
    const std::string what = line.substr(std::min(line.size(), line.find(" team")));
    if (what != s_Last || Now() / 1000 % 10 == 0)
        Tell("%s", line.c_str());
    s_Last = what;
}


// ---- the pad ----

using fsw::input::PadState;

struct Route {
    std::FILE *file = nullptr;
    PadState held;
    uint32_t since = 0;

    static bool Same(const PadState &a, const PadState &b) {
        return a.buttons == b.buttons && a.lx == b.lx && a.ly == b.ly && a.rx == b.rx && a.ry == b.ry;
    }
    void Write(uint32_t until) {
        if (!file || Same(held, PadState()))
            return;
        static constexpr struct { uint16_t bit; const char *name; } NAMES[] = {
            {fsw::input::kUp, "Up"}, {fsw::input::kDown, "Down"}, {fsw::input::kLeft, "Left"}, {fsw::input::kRight, "Right"},
            {fsw::input::kStart, "Start"}, {fsw::input::kSelect, "Select"}, {fsw::input::kCross, "Cross"},
            {fsw::input::kCircle, "Circle"}, {fsw::input::kSquare, "Square"}, {fsw::input::kTriangle, "Triangle"},
            {fsw::input::kL1, "L1"}, {fsw::input::kR1, "R1"}, {fsw::input::kL2, "L2"}, {fsw::input::kR2, "R2"},
            {fsw::input::kL3, "L3"}, {fsw::input::kR3, "R3"}};
        std::string line;
        const auto add = [&](const std::string &text) { line += (line.empty() ? "" : "+") + text; };
        for (const auto &name : NAMES)
            if (held.buttons & name.bit)
                add(name.name);
        const struct { const char *name; uint8_t value; } STICKS[] = {{"LX:", held.lx}, {"LY:", held.ly}, {"RX:", held.rx}, {"RY:", held.ry}};
        for (const auto &stick : STICKS)
            if (stick.value != 0x80)
                add(stick.name + std::to_string(stick.value));
        std::fprintf(file, "%u %s %u\n", since, line.c_str(), until - since);
    }
    void Add(uint32_t frame, const PadState &pad) {
        if (Same(pad, held))
            return;
        Write(frame);
        held = pad;
        since = frame;
    }
};

inline Route g_Route;
inline PadState g_Hold;            // what the pilot holds
inline int g_Seconds = 60;
inline std::filesystem::path g_Pictures;
inline int g_PictureFrom = 0, g_PictureTo = 0;
inline std::string g_Trigger;  // this trigger's parts are told as they change
inline std::string DescribeTrigger(const char *name);
inline uint32_t g_LastReport = ~0u;

// The cursors take half of the way for nothing
inline uint8_t Stick(float value) {
    if (std::fabs(value) < 0.02f)
        return 0x80;
    value = std::clamp(value, -1.0f, 1.0f);
    value = value * 0.5f + (value > 0.0f ? 0.5f : -0.5f);
    return static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(value * 127.0f)) + 0x80, 1, 255));
}

// Two players at this machine: the pilot plays for both, for the one whose squad has something to do
inline int g_Player = 0;

inline void Act(int player) {
    g_Player = local_players::Count() > 1 ? player : 0;
    local_players::detail::g_current = g_Player;
    local_players::detail::g_shell = local_players::Count() > 1 ? g_Player + 1 : 0;
}

// Over a network: after every frame; true while it was one of waiting for the others, which doesn't count
inline bool (*g_Again)() = nullptr;

inline void Raw(uint16_t buttons = 0) {
    std::array<PadState, gamepad::PORTS> pads;
    PadState &pad = pads[static_cast<size_t>(g_Player)];
    pad = g_Hold;
    pad.buttons = static_cast<uint16_t>(pad.buttons | buttons);
    pad.connected = true;
    fsw::input::SetPressuresFromButtons(pad);
    g_Route.Add(frame::Count(), pad);
    fsw::input::InputFrame input;
    if (touch_hands::g_bOn)
        touch_hands::g_Hands.Play(pad);
    else
        input.pad[0] = pad;
    frame::SetInput(input);
    if (local_players::Count() == 1 && player_devices::Get().empty()) {
        do {
            frame::SetInput(input);
            frame::Begin();
            CApplicationManager::Get().Run();
        } while (g_Again && g_Again());
        return Act(0);
    }
    // From the page on where they join, before the windows are there
    const int ports = std::max(local_players::Count(), static_cast<int>(player_devices::Get().size()));
    for (int port = 0; port < ports; port++) {
        pads[static_cast<size_t>(port)].connected = true;
        if (driver::IsMachinePage())  // whoever has it
            pads[static_cast<size_t>(port)] = pad;
    }
    {
        const local_players::Scope machine(0, 0);
        frame::Begin();
        for (int port = 0; port < ports; port++)
            gamepad::Set(port, gamepad::FromPad(pads[static_cast<size_t>(port)]));
        CApplicationManager::Get().Run();
    }
    Act(g_Player);
}

[[noreturn]] inline void Finish(int failures, const char *why);

// The page with a hint stands beside the running game.
inline bool Playing() {
    return State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_MULTIPLAYERLOOP || State() == NETSTATE_HINT;
}

struct PlayedAgain {};  // thrown out of whatever the pilot was at: the mission was lost and runs again from its last save

// Who is down when a mission is lost
inline void TellLoss() {
    const CDefaultScript &script = CDefaultScript::Get();
    Tell("%d men need help, %d are dead, %08x wins", script._DownedList.GetCount(), script._DeadList.GetCount(),
            CScoreManager::Get()._cWinningFaction.crc);
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (const CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->_pSoldier && pMan->_pSoldier->_DmgState)
            Tell("  %08x is hurt: %d, by %08x", node->info->_cCoreName.crc, pMan->_pSoldier->_DmgState,
                    pMan->_pShooterQueue ? pMan->_pShooterQueue->_cCoreName.crc : 0);
}

inline void (*g_Won)() = nullptr;  // on the first page of the score
inline void (*g_EachSecond)() = nullptr;
inline void (*g_TimeOver)() = nullptr;
inline void (*g_EachStep)() = nullptr;
inline void (*g_Lost)() = nullptr;       // on the first page of the score of a lost mission: comes back when it runs again
inline bool (*g_CheckRound)() = nullptr;  // the score of a round against what was seen of it
inline void (*g_RoundOver)() = nullptr;  // over a network, instead of EndRound; doesn't come back

// Against each other: the page with the score, and from it back to the page SPLIT SCREEN with everybody
[[noreturn]] inline void EndRound() {
    const CScoreManager &scores = CScoreManager::Get();
    const int players = local_players::Count();
    TellLoss();
    const bool bCounted = !g_CheckRound || g_CheckRound();
    if (scores._bGameAborted)
        Finish(1, "the round is broken off");
    for (int i = 0; i < 90; i++) {
        if (i == 60 && !g_Pictures.empty())
            display::TakePicture(g_Pictures / "score.png");
        Raw();
    }
    for (int i = 0; i < 3000 && State() != NETSTATE_SPLITSCREEN; i++)
        Raw(i % 30 < 3 ? fsw::input::kCross : 0);
    if (State() != NETSTATE_SPLITSCREEN || static_cast<int>(split_screen_menu::GetPlayers().size()) != players)
        Finish(1, "not back on the page with everybody");
    Finish(!bCounted, bCounted ? "the round is played to its end" : "the round's score is not what was seen");
}

// Nobody of the players' side can be hurt. Before every step: then it is with the same men in the same step on every machine
// of a session and in its replay.
// Not by the debug menu's switches (NoUSDamage, UnlimitedAmmo): those are off in a replay and in a game over the network.
inline bool g_bEndless = false;  // their rounds and grenades are full again in every step and a tank of theirs takes no damage

inline void Refill(CInventory *pInventory) {
    if (pInventory)
        std::copy(std::begin(pInventory->_MaxCount), std::end(pInventory->_MaxCount), std::begin(pInventory->_Count));
}

inline void ProtectOwnMen() {
    CAISoldier *pOwn = nullptr;
    for (auto *player = CPlayerManager::Get()._PlayerList.GetFirst(); player && !pOwn; player = player->GetNext())
        for (auto *node = player->info->_controlledCoreList.GetFirst(); node && !pOwn; node = node->GetNext())
            pOwn = node->info->GetAISoldier();
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); pOwn && node; node = node->GetNext()) {
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && node->info->GetHuman()) {
            node->info->GetHuman()->_bIsInvincible = !pOwn->IsHostileTo(*pMan);
            if (g_bEndless && pMan->IsPlayable() && pMan->GetTeam() && !pOwn->IsHostileTo(*pMan)) {
                Refill(pMan->GetTeam()->_pInventory);
                if (pMan->_pSoldier && pMan->_pSoldier->_pCurrentWeapon)
                    Refill(pMan->_pSoldier->_pCurrentWeapon->_pInventory);
            }
        }
        if (g_bEndless && node->info->_eType == CCore::CT_VEHICLE && node->info->_pActor && node->info->GetVehicle() && node->info->GetVehicle()->_bControllable &&
                node->info->GetAIVehicle() && !node->info->GetAIVehicle()->IsHostileTo(*pOwn))
            node->info->GetVehicle()->_bInvincible = true;
    }
}

// What has been recorded of the mission so far: the game's own replay with the seeds, every turn of all players and the
// state's hash of each second. "th_net_tests --replay" plays it.
inline void WriteRecording(const std::filesystem::path &path) {
    const std::unique_ptr<CBitStream> stream(CReplayManager::Get().Finish());
    std::ofstream(path, std::ios::binary).write(static_cast<const char *>(stream->GetBuffer()), stream->TellByte());
    // The save it goes on from
    if (std::vector<unsigned char> save; files::Read(g_szReplayFileName, save))
        std::ofstream(std::filesystem::path(path).replace_extension(".save"), std::ios::binary)
                .write(reinterpret_cast<const char *>(save.data()), static_cast<std::streamsize>(save.size()));
}

// One frame. Pages that come up in the mission are left with the bottom button.
inline void Step(uint16_t buttons = 0) {
    Raw(buttons);
    if (Playing()) {
        if (g_EachStep)
            g_EachStep();
        const uint32_t second = Now() / 1000;
        if (second != g_LastReport) {
            g_LastReport = second;
            Report();
            if (g_EachSecond)
                g_EachSecond();
            static std::string s_Trigger;
            if (!g_Trigger.empty())
                if (const std::string now = DescribeTrigger(g_Trigger.c_str()); now != s_Trigger)
                    Tell("%s", (s_Trigger = now).c_str());
            if (!g_Pictures.empty() && static_cast<int>(second) >= g_PictureFrom && static_cast<int>(second) <= g_PictureTo)
                display::TakePicture(g_Pictures / (std::to_string(second) + ".png"));
            if (second >= static_cast<uint32_t>(g_Seconds)) {
                if (g_TimeOver)
                    g_TimeOver();
                Finish(1, "the time is over");
            }
        }
        return;
    }
    const PadState hold = std::exchange(g_Hold, PadState());
    enetstate last = NETSTATE_SINGLEPLAYERLOOP;
    const int report = static_cast<int>(g_Reports % std::max(1u, CReportingManager::GetVisibleButtonCount()));
    for (int i = 0; !Playing(); i++) {
        if (State() != last)
            Tell("state %d", static_cast<int>(last = State()));
        if (i == 0 && g_EachSecond)
            g_EachSecond();
        if (last == NETSTATE_GAMEFAILEDMSG)
            Finish(1, "the mission is lost");
        if (last == NETSTATE_SCOREOVERVIEW) {  // after a lost mission too
            const CScoreManager &scores = CScoreManager::Get();
            const bool bWon = !scores._bGameAborted && scores._cWinningFaction == CUIPlayerManager::Get().GetLocalPlayer()._factionName;
            if (!bWon)
                TellLoss();
            if (!bWon && g_Lost) {
                g_Hold = {};
                g_Lost();
                throw PlayedAgain();
            }
            if (bWon && g_Won)
                g_Won();
            Finish(!bWon, bWon ? "the mission is won" : "the mission is lost");
        }
        if (last == NETSTATE_MPSCORESUMMARY && g_RoundOver)
            g_RoundOver();
        if (last == NETSTATE_MPSCORESUMMARY)
            EndRound();
        if (i > 3000) {
            Tell("player %d, controllers %x, port %u", local_players::Current(), InputPort::GetConnectedBits(), g_InputSysPort->GetPrimaryPort());
            Finish(1, "a page that does not go away");
        }
        const int second = static_cast<int>(Now() / 1000);
        if (i == 98 && !g_Pictures.empty() && second >= g_PictureFrom && second <= g_PictureTo)
            display::TakePicture(g_Pictures / (std::to_string(second) + "-page.png"));
        if (last == NETSTATE_REPORTING && i < 100 + report * 12)  // once the map is up; another one each time
            Raw(i >= 100 && i % 12 < 3 ? fsw::input::kRight : 0);
        else
            // The map of the places stays when the next man can't come in there: its own button puts it away
            Raw(i % 30 >= 20 && i % 30 < 23 ? (last == NETSTATE_REPORTING && i > 600 ? fsw::input::kCircle :
                    last == NETSTATE_SPAWNMAP && i > 150 ? fsw::input::kTriangle :
                    last == NETSTATE_XBCONTROLLERLOST ? fsw::input::kStart : fsw::input::kCross) : 0);
        if (last == NETSTATE_REPORTING && Playing())
            g_Reports++;
    }
    g_Hold = hold;
}

inline void Wait(int frames) {
    while (frames-- > 0)
        Step();
}

inline void Push(uint16_t button, int frames = 2, int after = 4) {
    while (frames-- > 0)
        Step(button);
    Wait(after);
}

// ---- where things are ----

inline CRC Hint();

// What the pilot decided, for the same mission in the original (tools/th/pilot.py): each step with the hint and the
// objectives of its moment. The way with the sticks each of the two finds for itself.
inline std::FILE *g_Plan;

inline void Plan(const char *format, auto... values) {
    if (!g_Plan)
        return;
    std::string objectives;
    char text[20];
    for (const Objective &o : Objectives())
        std::snprintf(text, sizeof text, ",%08x", o.objective->GetObjectiveID().crc), objectives += text;
    std::fprintf(g_Plan, "%.2f %08x %s ", Now() / 1000.0, Hint().crc, objectives.empty() ? "-" : objectives.c_str() + 1);
    std::fprintf(g_Plan, format, values...);
    std::fputc('\n', g_Plan);
    std::fflush(g_Plan);
}

inline const ZeroMatrix &Camera() {
    return ZeroVideo::GetVideo()->_pCamera->_WorldMtx;
}

inline float Flat(const ZeroVector3 &a, const ZeroVector3 &b) {
    return (a - b).GetLengthXZ();
}

// The angle the camera has to turn to the right until it looks at the point
inline float AngleTo(const ZeroVector3 &point) {
    const ZeroMatrix &camera = Camera();
    const ZeroVector3 way = point - ZeroVector3(camera.posit___);
    const float ahead = way.x * camera.front___.x + way.z * camera.front___.z;
    const float right = way.x * camera.right___.x + way.z * camera.right___.z;
    return std::atan2(right, ahead);
}

inline void TurnTo(const ZeroVector3 &point) {
    const float angle = AngleTo(point);
    g_Hold.rx = std::fabs(angle) < 0.03f ? 0x80 : Stick(angle * 1.5f);
}

inline std::vector<ZeroVector3> Path(ZeroVector3 from, ZeroVector3 to) {
    CAIPath path;
    ZeroList<ZeroVector3> points;
    std::vector<ZeroVector3> result;
    if (CAIPathfinder::Get().Pathfind(&from, &to, &path, Viewed() ? Viewed()->_pCore : nullptr, true, true, nullptr, nullptr, nullptr, 0.0f, GRAPH_PEOPLE,
                true, nullptr) == CAIAStar<unsigned short>::SEARCH_FAILURE)
        return result;
    path.GetPointPath(points);
    for (auto *node = points.GetFirst(); node; node = node->GetNext())
        result.push_back(node->info);
    return result;
}

inline bool IsUnlocked(CScriptManager::TUIActionID id) {
    const CScriptManager &manager = CScriptManager::Get();
    return !manager._bLockAbilityEnabled || !manager._bUILock[id];
}

// Pushes the cursor to the point; how far away it stays
inline float CursorTo(const ZeroVector3 &point, float close, int frames) {
    CMovementCursor &cursor = MovementCursor();
    float best = 1e9f;
    int still = 0;
    for (int i = 0; i < frames; i++) {
        g_Hold = {};
        if (cursor._State == CMovementCursor::INACTIVE_ACTST) {
            g_Hold.ly = 1;  // forward
            TurnTo(point);
            Step();
            continue;
        }
        const ZeroVector3 at = cursor._PresentLocationData._WorldPos;
        const float away = Flat(point, at);
        if (away < close)
            break;
        if (away < best - 0.05f)
            best = away, still = 0;
        else if (++still > 25)
            break;
        ZeroVector3 ahead = at - ZeroVector3(cursor._CamMat.posit___);
        const float distance = ahead.GetLength();
        ahead = ahead * (1.0f / std::max(ahead.GetLengthXZ(), 0.01f));
        const ZeroVector3 way = point - at;
        constexpr float TIME = 0.033f * 4.0f;  // to be there in four frames
        const float y = (way.x * ahead.x + way.z * ahead.z) / ((s_VertSpeedFactor * distance + s_MinVertSpeed) * TIME);
        const float x = (way.x * cursor._Right2D.x + way.z * cursor._Right2D.z) /
                ((s_HorizSpeedFactor * distance + s_MinHorizSpeed) * TIME);
        const float most = std::max({1.0f, std::fabs(x), std::fabs(y)});
        g_Hold.lx = Stick(x / most);
        g_Hold.ly = Stick(-y / most);
        const ZeroVector3 &view = away > 4.0f ? point : at;
        if (std::fabs(AngleTo(view)) > 0.35f)
            TurnTo(view);
        touch_hands::g_pGround = &point;
        Step();
        touch_hands::g_pGround = nullptr;
    }
    g_Hold = {};
    const float away = Flat(point, cursor._PresentLocationData._WorldPos);
    if (touch_hands::g_bOn && away > 1.5f) {
        const auto [x, y] = touch_hands::g_Hands.GetPointer();
        Tell("finger at %.2f %.2f, the cursor %.1f m from %.1f %.1f", x, y, away, point.x, point.z);
    }
    return away;
}

inline std::vector<ZeroVector3> g_Way;  // of the cursor since the last order

// Pushes the cursor along the viewed man's way to the point, at most so far. False: there is no cursor.
inline bool Point(const ZeroVector3 &goal, float most = 25.0f) {
    CAISoldier *pViewed = Viewed();
    if (!pViewed || !IsUnlocked(CScriptManager::ANALOG_MOVEMENT))
        return false;
    const ZeroVector3 start = pViewed->GetFeetPos();
    std::vector<ZeroVector3> path = Path(start, goal);
    if (path.empty()) {
        Tell("no path to %.1f %.1f %.1f", goal.x, goal.y, goal.z);
        // Pushed straight on, a cursor slides along the walls; a finger has to know where to go: near it
        for (int i = 0; touch_hands::g_bOn && path.empty() && i < 64; i++) {
            const float angle = static_cast<float>(i % 8) * 0.785f, away = 2.0f + static_cast<float>(i / 8) * 4.0f;
            path = Path(start, ZeroVector3(goal.x + std::cos(angle) * away, start.y, goal.z + std::sin(angle) * away));
        }
        if (path.empty())
            path.push_back(goal);
    }
    const ZeroVector3 first = path[std::min<size_t>(1, path.size() - 1)];
    for (int i = 0; i < 60 && std::fabs(AngleTo(first)) > 0.3f; i++) {
        TurnTo(first);
        Step();
    }
    g_Hold = {};
    float gone = 0.0f;
    ZeroVector3 last = start;
    g_Way.clear();
    for (const ZeroVector3 &point : path) {
        ZeroVector3 to = point;
        const float piece = Flat(last, point);
        if (gone + piece > most)
            to = last + (point - last) * ((most - gone) / piece);
        gone += piece;
        last = point;
        g_Way.push_back(to);
        if (touch_hands::g_bOn ? gone >= most : CursorTo(to, 0.6f, 150) > 1.5f || gone >= most)
            break;
    }
    // A finger needs no way there: it goes to the farthest place of the way that the picture shows
    if (touch_hands::g_bOn) {
        while (CursorTo(g_Way.back(), 0.6f, 150) > 1.5f) {
            const ZeroVector3 before = g_Way.size() > 1 ? g_Way[g_Way.size() - 2] : start, end = g_Way.back();
            const float piece = Flat(before, end);
            if (piece > 3.0f)
                g_Way.back() = end + (before - end) * (2.5f / piece);
            else if (g_Way.size() > 1)
                g_Way.pop_back();
            else
                break;
        }
    }
    if (MovementCursor()._State == CMovementCursor::INACTIVE_ACTST) {
        Tell("no cursor");
        return false;
    }
    return true;
}

// The bottom button moves the team, the upper shoulder buttons one buddy team
inline ZeroVector3 Order(uint16_t button = fsw::input::kCross) {
    const CMovementCursor &cursor = MovementCursor();
    const ZeroVector3 target = cursor._PresentLocationData._LogicalPos;
    Tell("order to %.1f %.1f %.1f, cursor %d%s", target.x, target.y, target.z, static_cast<int>(cursor._CursorType),
            cursor._bAtValidPos ? "" : ", not valid");
    std::string way;
    for (const ZeroVector3 &point : g_Way)
        way += " " + std::to_string(point.x) + " " + std::to_string(point.z);
    g_Way.clear();
    Plan("order %04x %.3f %.3f%s", button, cursor._PresentLocationData._WorldPos.x, cursor._PresentLocationData._WorldPos.z, way.c_str());
    Push(button);
    return target;
}

inline void WaitUntilThere() {
    CAITeam *pTeam = nullptr;
    const auto moving = [&] {
        pTeam = g_HUD->GetTeam();
        return pTeam && pTeam->IsMovingDeep();
    };
    for (int i = 0; i < 45 && !moving(); i++)
        Step();
    for (int i = 0; i < 30 * 30 && moving(); i++)
        Step();
}

// Sends the team towards the point, as far along its way as the cursor goes, and waits until it is there.
inline bool Advance(const ZeroVector3 &goal, float most = 25.0f) {
    CAITeam *pTeam = g_HUD->GetTeam();
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    if (!pLeader || !IsUnlocked(CScriptManager::BUTTON_MOVEORDER))
        return false;
    const ZeroVector3 start = pLeader->GetFeetPos();
    if (!Point(goal, most))
        return false;
    Order();
    WaitUntilThere();
    pTeam = g_HUD->GetTeam();
    pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    return pLeader && Flat(pLeader->GetFeetPos(), start) > 0.5f;
}

inline CRC Hint() {
    return CActivatePopup::pCurrent && CActivatePopup::Show() ? CActivatePopup::pCurrent->_cText : CRC();
}

inline bool MoveToLocator(const char *name) {
    const CLocator *locator = CScriptManager::Get().GetLocator(CRC(name));
    if (!locator) {
        Tell("no locator %s", name);
        return false;
    }
    return Advance(locator->_position);
}

// ---- the enemy ----

struct Enemy {
    CCore *core = nullptr;
    ZeroVector3 pos;
    float away = 0.0f;
    bool known = false, exposed = false;

    CAISoldier *Man() const { return core->GetAISoldier(); }
};

inline bool Exposed(CAISoldier *pMan) {
    return CursorUtil::IsLineFree(ZeroVector3(Camera().posit___), pMan->GetEyePos(true, true));
}

inline std::vector<Enemy> Enemies(float reach = 80.0f) {
    std::vector<Enemy> result;
    CAISoldier *pViewed = Viewed();
    if (!pViewed)
        return result;
    const ZeroVector3 at = pViewed->GetFeetPos();
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
        CAISoldier *pMan = node->info->GetAISoldier();
        if (!pMan || pMan->IsOut() || pMan->IsSurrendered() || !pViewed->IsHostileTo(*pMan))
            continue;
        Enemy enemy{node->info, pMan->GetFeetPos()};
        enemy.away = Flat(enemy.pos, at);
        CAIThreat *pThreat = pViewed->_ThreatTracker.FindThreatByActor(pMan);
        enemy.known = pThreat && pThreat->IsKnown();
        enemy.exposed = Exposed(pMan);
        if (enemy.away < reach)
            result.push_back(enemy);
    }
    std::sort(result.begin(), result.end(), [](const Enemy &a, const Enemy &b) {
        return a.known != b.known ? a.known : a.away < b.away;
    });
    return result;
}

inline bool Alive(const Enemy &enemy) {
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (node->info == enemy.core)
            return enemy.core->GetAISoldier() && !enemy.Man()->IsOut();
    return false;
}

inline CRC HudState() {
    return g_HUDStateMachine->GetState() ? g_HUDStateMachine->GetState()->GetStateName() : CRC();
}

inline void Look(const ZeroVector3 &point, float close = 0.1f) {
    for (int i = 0; i < 90 && std::fabs(AngleTo(point)) > close; i++) {
        TurnTo(point);
        Step();
    }
    g_Hold = {};
}

inline float Angle(float value) {
    return std::remainder(value, 6.2831855f);
}

// The team fires into the sector of the point
inline void FireAt(const ZeroVector3 &point) {
    Tell("sector towards %.1f %.1f %.1f", point.x, point.y, point.z);
    Plan("sector %.3f %.3f %.3f", point.x, point.y, point.z);
    Look(point);
    CTargetCursor &cursor = CTargetCursor::Get();
    if (HudState() != CRC("HUDStateTeamTargetSector"))
        Push(fsw::input::kSquare, 2, 12);
    for (int i = 0; i < 60 && cursor._bActive; i++) {
        const ZeroVector3 way = point - cursor._Pos;
        const float error = Angle(std::atan2(way.z, way.x) - cursor._Azimuth);
        if (std::fabs(error) < 0.02f)
            break;
        g_Hold.lx = Stick(error * 4.0f);
        Step();
    }
    g_Hold = {};
    Push(fsw::input::kCross, 2, 12);
}

// What a man does with his weapon
inline void TellFire(CAISoldier *pMan) {
    const CHuman *pSoldier = pMan->_pSoldier;
    const CAISoldierFireAction *pFire = pMan->GetFirePtr(false);
    const ZeroVector3 at = pMan->GetFeetPos();
    Tell("  %08x at %.2f %.2f, mode %d idle %d wanted %d moves %d, precision state %d", pMan->_pCore->_cCoreName.crc, at.x, at.z,
            pSoldier->_pAnim->_Mode, pSoldier->_pAnim->_Idle, pSoldier->_IdleReq, pMan->_bMoving, g_HUDCursorPrecisionFire->_State);
    std::string actions;
    for (const auto &queue : pMan->_ActionQueues)
        for (auto *node = queue.GetFirst(); node; node = node->GetNext())
            if (CAIAction *pAction = node->info.GetPtr())
                actions += std::string(" ") + typeid(*pAction).name() + (pAction->_bStarted ? "" : " (waits)");
    Tell("    does%s", actions.c_str());
    if (pFire)
        Tell("    fires: state %d mode %d at %.1f %.1f %.1f from %.2f %.2f, flags %08x, in position %d", pFire->_State,
                pFire->_Data._Mode, pFire->_Data._Target.x, pFire->_Data._Target.y, pFire->_Data._Target.z, pFire->_Data._InitialPos.x,
                pFire->_Data._InitialPos.z, pFire->_Data._Flags, pFire->_bInPosition);
}

// A precise shot also hits a man behind cover, unless he keeps his head down just then
inline bool IsDucking(CAISoldier *pMan) {
    return pMan->IsOhCrap() || pMan->IsReloading();
}

inline int g_Shots = 0;     // of the last aim: none when something stood in the way
inline bool g_bDucked = false;  // the last shot found him with his head down

inline bool g_bLesson = false;  // the script waits for the button to be held and for a shot, a good one or not

// The viewed man aims at the point and fires as long as it is `clear` (told whether the time is nearly over), until it is
// `done`. How many shots
template <typename Aim, typename Clear, typename Done>
int AimAndFire(Aim aim, Clear clear, Done done) {
    HUDCursorPrecisionFire &cursor = *g_HUDCursorPrecisionFire;
    int shots = 0, shooting = 0;
    float rest = 0.0f, restUp = 0.0f, time = 0.0f;
    for (int i = 0; i < 90 && !g_bLesson && !done() && CHUDCmd::Get().IsBusyIndicatorShowing(); i++)  // no aiming in between
        Step();
    for (int i = 0; i < 300 && !done(); i++) {
        g_Hold = {};
        if (!g_bLesson && i % 15 == 14 && i < 60 && HudState() != CRC("HUDStatePrecision")) {  // only pressing it begins to aim
            Step();
            continue;
        }
        g_Hold.buttons = fsw::input::kR2;
        uint16_t buttons = 0;
        if (HudState() == CRC("HUDStatePrecision") && cursor._bVisible && cursor._State == HUD_PRECISION_STATE_WAIT_FOR_SOLDIER) {
            // the original loses the order when the view moves before he has it
        } else if (HudState() == CRC("HUDStatePrecision") && cursor._bVisible) {
            const ZeroVector3 way = aim() - ZeroVector3(cursor._Mat.posit___);
            const float turn = Angle(std::atan2(way.z, way.x) - cursor._Azimuth);
            const float tilt = std::atan2(way.y, way.GetLengthXZ()) - cursor._Inclination;
            const float cone = std::max(cursor.GetTargetConeTan() * 0.3f, 0.004f);
            rest = turn, restUp = tilt, time = cursor._LimitTimer;
            if (std::fabs(turn) > cone)
                g_Hold.rx = Stick(turn * 6.0f);
            if (std::fabs(tilt) > cone)
                g_Hold.ry = Stick(-tilt * 6.0f);
            if (cursor._State == HUD_PRECISION_STATE_LOCKED && std::fabs(turn) < cone * 3 && std::fabs(tilt) < cone * 3 && clear(i > 270 || time > s_PrecisionTimeout - 1.0f)) {
                buttons = fsw::input::kCross;
                shots++;
            }
        } else if (i > 60) {
            break;
        }
        if (i % 60 == 59 && cursor._State != HUD_PRECISION_STATE_LOCKED && Viewed())
            TellFire(Viewed());
        if (cursor.IsShooting() && ++shooting > 30)  // the view stays ten seconds as long as the trigger is held
            break;
        Step(buttons);
    }
    g_Hold = {};
    g_Shots = shots;
    if (!shots)
        Tell("no shot: aim at %.1f %.1f degrees, off by %.1f %.1f, after %.1f of %.1f s", cursor._Azimuth * 57.3f, cursor._Inclination * 57.3f, rest * 57.3f, restUp * 57.3f, time, s_PrecisionTimeout);
    return shots;
}

// At the enemy, once he shows himself: true when he is out
inline bool Precision(const Enemy &enemy) {
    if (!Alive(enemy))
        return true;
    // The gunship comes to where the ray ends, not to the man
    const CWeapon *pWeapon = Viewed() ? Viewed()->GetWeapon() : nullptr;
    const bool bStrike = pWeapon && pWeapon->_pParams->bAirStrike &&
            CAirstrikeChopper::Get().GetNumAirstrikes(Viewed()->_pCore->_cFaction) > 0;
    const ZeroVector3 aimed = enemy.Man()->GetEyePos(true, true) - enemy.pos;
    Plan("precision %08x %.2f %.2f %.2f", enemy.core->_cCoreName.crc, aimed.x, aimed.y - 0.15f, aimed.z);
    Look(enemy.pos);
    const char *found = "";  // how the last shot found him
    const int shots = AimAndFire(
            [&] { return bStrike ? enemy.Man()->GetFeetPos() : enemy.Man()->GetEyePos(true, true) - ZeroVector3(0.0f, 0.15f, 0.0f); },
            [&](bool bLast) {
                found = IsDucking(enemy.Man()) ? ", he ducked" : CRulesManager::Get().GetCoverage(enemy.Man(), Viewed(), nullptr, true, true) ==
                        COVERAGE_FULL ? ", behind cover" : ", in the open";
                return Exposed(enemy.Man()) && (bStrike || bLast || g_bLesson || (g_HUDCursorPrecisionFire->_Accuracy == 1.0f && !IsDucking(enemy.Man())));
            },
            [&] { return !Alive(enemy); });
    for (int i = 0; i < (bStrike && shots ? 30 * 20 : 15) && Alive(enemy); i++)
        Step();
    const bool dead = !Alive(enemy);
    g_bDucked = !dead && shots && !std::strcmp(found, ", he ducked");
    Tell("%s: %d shots, the enemy is %s%s", bStrike ? "air strike" : "precision", shots, dead ? "out" : "still there", shots ? found : "");
    return dead;
}

// At a point of the world, as with the grenadier's grenades.
inline bool Precision(const ZeroVector3 &point, bool (*done)()) {
    Plan("aim %.3f %.3f %.3f", point.x, point.y, point.z);
    Look(point);
    const int shots = AimAndFire([&] { return point; }, [](bool) { return true; }, done);
    Wait(15);
    Tell("precision: %d shots, %s", shots, done() ? "done" : "not done");
    return done();
}

inline bool ThrowGrenade(const ZeroVector3 &point, float within = 1.0f, uint32_t choice = fsw::input::kRight) {
    Plan("grenade %.3f %.3f %.3f", point.x, point.y, point.z);
    Look(point);
    CGrenadeCursor &cursor = CGrenadeCursor::Get();
    if (HudState() != CRC("HUDStateGrenade")) {
        g_Hold.buttons = fsw::input::kSquare;
        Wait(12);
        g_Hold.buttons |= choice;
        Wait(8);
        g_Hold.buttons = fsw::input::kSquare;
        Wait(3);
        g_Hold = {};
        Wait(10);
    }
    if (!cursor._bActive) {
        Tell("no grenade");
        return false;
    }
    float off = 0.0f;
    for (int i = 0; i < 240 && cursor._bActive; i++) {
        const ZeroVector3 from = cursor._kLastOrigin, way = point - from;
        const float turn = Angle(std::atan2(way.z, way.x) - cursor._Azimuth);
        const float more = way.GetLengthXZ() - Flat(cursor._kLastTarget, from);
        off = Flat(cursor._kLastTarget, point);
        if (off < within)
            break;
        g_Hold = {};
        if (std::fabs(turn) > 0.02f * within)
            g_Hold.lx = Stick(turn * 3.0f);
        if (std::fabs(more) > 0.5f * within)
            g_Hold.ly = Stick(-more * 0.3f);
        Step();
    }
    g_Hold = {};
    Tell("grenade, %.1f m from the enemy, who is %.1f m away; speed %.1f of %.1f..%.1f, angle %.0f", off, Flat(point, cursor._kLastOrigin),
            cursor._fSpeed, cursor._fMinSpeed, cursor._fMaxSpeed, cursor._fAngle);
    if (off > 4.0f) {
        CAISoldier *pMan = Viewed();
        if (!pMan)  // he fell while he aimed
            return false;
        CAISoldierFireAction *pFire = pMan->GetFirePtr(false);
        Tell("  from %.1f %.1f %.1f to %.1f %.1f %.1f, %d steps, offset %d, man at %.1f %.1f, fire mode %d%s", cursor._kLastOrigin.x,
                cursor._kLastOrigin.y, cursor._kLastOrigin.z, cursor._kLastTarget.x, cursor._kLastTarget.y, cursor._kLastTarget.z,
                cursor._nStepEntries, cursor._eSideOffset, pMan->GetFeetPos().x, pMan->GetFeetPos().z,
                pFire ? static_cast<int>(pFire->_Data._Mode) : -1, pFire && pFire->InPosition() ? ", in position" : "");
        Push(fsw::input::kCircle);
        return false;
    }
    Push(fsw::input::kCross, 2, 90);
    return true;
}

// The wheel of the fire orders has the smoke grenade too
inline bool ThrowSmoke(const ZeroVector3 &point, float within = 2.0f) {
    for (const uint32_t choice : {fsw::input::kLeft, fsw::input::kDown, fsw::input::kUp, fsw::input::kRight}) {
        g_Hold.buttons = fsw::input::kSquare;
        Wait(12);
        g_Hold.buttons |= choice;
        Wait(8);
        g_Hold.buttons = fsw::input::kSquare;
        Wait(3);
        g_Hold = {};
        Wait(10);
        CGrenadeCursor &cursor = CGrenadeCursor::Get();
        if (HudState() == CRC("HUDStateGrenade") && cursor._bActive && cursor._GrenadeType == GRENADE_SMOKE)
            return ThrowGrenade(point, within);
        Push(fsw::input::kCircle, 2, 15);
    }
    return false;
}

inline void TellEnemies() {
    for (const Enemy &e : Enemies())
        Tell("  enemy %08x at %.1f %.1f %.1f, %.1f m%s%s", e.core->_cCoreName.crc, e.pos.x, e.pos.y, e.pos.z, e.away, e.known ? ", known" : "",
                e.exposed ? ", in sight" : "");
}

inline std::filesystem::path g_User;

[[noreturn]] inline void Finish(int failures, const char *why) {
    g_Route.Add(frame::Count(), PadState());
    if (g_Route.file)
        std::fclose(g_Route.file);
    for (const std::string &line : missing::List())
        Tell("%s", line.c_str());
    Tell("%s", why);
    if (touch_hands::g_bOn)
        touch_hands::g_Hands.Tell();
    End(failures, g_User);
}

// ---- the script ----

// Is a trigger of the mission set? Only for triggers that something listens to.
inline bool IsSet(const char *trigger) {
    const CTriggerParser *pParser = CScriptManager::Get().GetScriptTrigger(CRC(trigger));
    return pParser && pParser->_pTrigger && pParser->_pTrigger->IsFlaged();
}

// The parts of a trigger with their state: + set, - not set
inline std::string Describe(CExpression *pTrigger) {
    if (!pTrigger)
        return "?";
    const char *state = pTrigger->IsFlaged() ? "+" : "-";
    if (auto *pAnd = dynamic_cast<CExpAnd *>(pTrigger))
        return state + ("(" + Describe(pAnd->_pLeft) + " and " + Describe(pAnd->_pRight) + ")");
    if (auto *pOr = dynamic_cast<CExpOr *>(pTrigger))
        return state + ("(" + Describe(pOr->_pLeft) + " or " + Describe(pOr->_pRight) + ")");
    if (auto *pNot = dynamic_cast<CExpNot *>(pTrigger))
        return state + ("not " + Describe(pNot->_pArg));
    char text[100];
    std::snprintf(text, sizeof text, "%s%s", state, pTrigger->GetDebugName());
    if (auto *pManual = dynamic_cast<CManualTrigger *>(pTrigger))
        std::snprintf(text, sizeof text, "%s%08x", state, pManual->_crcName.crc);
    else if (auto *pBox = dynamic_cast<CBoxTrigger *>(pTrigger))
        std::snprintf(text, sizeof text, "%sbox %08x", state, pBox->_cParserName.crc);
    return text;
}

inline std::string DescribeTrigger(const char *name) {
    const CTriggerParser *pParser = CScriptManager::Get().GetScriptTrigger(CRC(name));
    return pParser ? Describe(pParser->_pTrigger) : "no such trigger";
}

inline std::string HintText() {
    std::string result;
    if (Hint() != CRC())
        for (const wchar *p = CActivatePopup::GetText(); p && *p; p++)
            result += *p >= ' ' && *p < 127 ? static_cast<char>(*p) : ' ';
    return result;
}

inline CAISoldier *FindMan(const char *name) {
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (node->info->_cCoreName == CRC(name))
            return node->info->GetAISoldier();
    return nullptr;
}

// The areas the mission waits for one of ours in around a point, the smallest first
inline std::vector<const CBoxTriggerParser *> AreasAt(const ZeroVector3 &point) {
    std::vector<const CBoxTriggerParser *> result;
    for (auto *node = CScriptManager::Get()._ScriptTriggerList.GetFirst(); node; node = node->GetNext())
        if (auto *pBox = dynamic_cast<CBoxTriggerParser *>(node->info); pBox && pBox->PointInside(point) && pBox->_pTrigger &&
                pBox->_pTrigger->GetActiveRef() > 0)
            result.push_back(pBox);
    const auto size = [](const CBoxTriggerParser *pBox) {
        return pBox->GetExtents().x * pBox->GetExtents().z;
    };
    std::sort(result.begin(), result.end(), [&](const auto *a, const auto *b) { return size(a) < size(b); });
    return result;
}

// The mission's areas around the viewed man and whether it counts him, or anybody it waits for, in them
inline void TellAreas(float close = 8.0f) {
    if (!Viewed())
        return;
    const ZeroVector3 at = Feet();
    for (auto *node = CScriptManager::Get()._ScriptTriggerList.GetFirst(); node; node = node->GetNext())
        if (auto *pBox = dynamic_cast<CBoxTriggerParser *>(node->info); pBox && pBox->_pTrigger) {
            const ZeroVector3 middle(pBox->GetMatrix().posit___);
            const ZeroVector3 size = pBox->GetExtents();
            if (pBox->_pTrigger->GetActiveRef() > 0 && Flat(middle, at) < close + size.GetLengthXZ())
                Tell("  area %08x (%.1f %.1f %.1f), %.1f x %.1f x %.1f, man %d set %d", pBox->_cName.crc, middle.x, middle.y,
                        middle.z, size.x, size.y, size.z, pBox->PointInside(at), pBox->_pTrigger->IsFlaged());
        }
}

// Holds the button until its menu is there, picks the entry with this (English) text and lets go
// The menu opens with a click and takes the choice with `confirm`, or it stays as long as the button is held.
inline bool Pick(uint16_t button, const char *text, uint16_t confirm = 0) {
    Plan("pick %04x %s %04x", button, text, confirm);
    static constexpr struct { HUDRadialMenu::Direction dir; uint8_t x, y; } DIRECTIONS[] = {
        {HUDRadialMenu::DIR_UP, 0x80, 1}, {HUDRadialMenu::DIR_DOWN, 0x80, 255}, {HUDRadialMenu::DIR_LEFT, 1, 0x80}, {HUDRadialMenu::DIR_RIGHT, 255, 0x80}};
    g_Hold = {};
    g_Hold.buttons = button;
    if (confirm)
        Wait(3), g_Hold.buttons = 0;
    for (int i = 0; i < 45 && !g_HUDRadialMenu->GetVisible(); i++)
        Step();
    Wait(6);
    bool bFound = false;
    std::string offered;
    for (const auto &d : DIRECTIONS) {
        const HUDRadialMenu::DirInfo &info = g_HUDRadialMenu->_aDirInfo[d.dir];
        const std::string here = static_cast<const char *>(info._text);
        offered += " '" + here + (info._bEnabled ? "'" : "' (off)");
        if (!bFound && info._bEnabled && here.find(text) != std::string::npos) {
            bFound = true;
            g_Hold.lx = d.x;
            g_Hold.ly = d.y;
            Wait(8);
            if (confirm)
                Push(confirm);
        }
    }
    if (!bFound)
        g_Hold.buttons |= fsw::input::kCircle;
    g_Hold.buttons = bFound ? 0 : g_Hold.buttons;
    Step();
    g_Hold = {};
    Tell("%s %s, offered:%s", bFound ? "picked" : "no", text, offered.c_str());
    Wait(10);
    return bFound;
}

// A button on its own, not as a part of something else
inline void Choose(uint16_t button, int after = 4) {
    Plan("push %04x", button);
    Push(button, 2, after);
}

// Some objectives' points stand below or above the ground.
inline ZeroVector3 OnGround(const ZeroVector3 &point) {
    ZeroVector3 at, normal;
    return CursorUtil::FindGround(point, 4.0f, 4.0f, at, normal) ? at : point;
}

}  // namespace fswth::pilot
