// A soldier is down, and the player saves: he falls, lies there, somebody is on his way to him, bandages him, lifts him,
// carries him, hands him over at the casualty place, he is treated, he is back, another one is dragged. Every save is
// loaded from the menus, the state compared with that of the mission that was saved, and the mission played on without
// repeating an order until all is done: everything must come as in the run without a save, then a man still takes orders,
// and the mission is lost with the third man down.
//   th_casualty_tests [MISSION [SECOND [PICTURES [bravo]]]]   a mission of the page Restart with a casualty place near by;
//                                                     every save is played on to the end of the course; with "bravo" it is
//                                                     the second team's; PICTURES "-": none
//   th_casualty_tests --autosave                      the game's own save, asked for as the man falls: the original's steps
//   th_casualty_tests --killed                        one down, one of the other team and a third killed: lost with him
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <span>
#include <string>
#include <vector>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CAutoSave.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"

using namespace fswth;
using namespace fswth::driver;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("  %s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

namespace {

std::filesystem::path g_User, g_Pictures;
CRC g_Down, g_Second;                   // the men who are hurt
int g_Since = 0;                        // steps since the order

struct Man {
    int damage, wound, place, mode;
    bool out, secure, inTeam, leader, selectable, carries, weapon;
    uint32_t carried;
    float timer;
    ZeroVector3 pos;
};

struct Picture {                        // of the squad
    std::map<uint32_t, Man> men;
    int count, icons, viewed;
    bool split, carrying, busy;
    std::map<std::string, int> actions;
};

CAISoldier *Find(CRC name) {
    CCore *pCore = CSpawnManager::Get().GetCore(name);
    return pCore ? pCore->GetAISoldier() : nullptr;
}

CAITeam *Team() {
    return g_HUD->GetTeam() ? g_HUD->GetTeam()->GetRoot() : nullptr;
}

std::vector<uint32_t> g_Squad;           // the four of the beginning

// They and whoever has come for one of them
std::vector<uint32_t> Squad() {
    std::vector<uint32_t> names = g_Squad;
    ZeroList<CCore *> men;
    if (Team())
        Team()->GetSoldiersDeep(men, false);
    for (auto *n = men.first; n; n = n->next)
        if (std::find(names.begin(), names.end(), n->info->_cCoreName.crc) == names.end())
            names.push_back(n->info->_cCoreName.crc);
    return names;
}

int Count() {
    ZeroList<CCore *> men;
    if (Team())
        Team()->GetSoldiersDeep(men, false);
    return men.GetCount();
}

Picture Look() {
    Picture p{};
    CAITeam *const pTeam = Team();
    for (const uint32_t name : Squad()) {
        CAISoldier *const pMan = Find(CRC(static_cast<int>(name)));
        CSoldier *const pBody = pMan && pMan->_pSoldier ? pMan->_pSoldier->GetSoldier() : nullptr;
        if (!pBody)
            continue;
        p.men[name] = {pBody->_DmgState, pBody->_eWound, pMan->_FormationPos, pBody->_pAnim->_Mode, pMan->IsOut(), pMan->_bSecure != 0,
                pMan->GetTeam() != nullptr, pTeam && pTeam->GetLeader() == pMan, HUDFacade::CanUserControlSoldier(pMan),
                pBody->_pCarriedBody != nullptr, pBody->_pCurrentWeapon != nullptr,
                pBody->_pCarriedBody ? static_cast<uint32_t>(pBody->_pCarriedBody->_cCoreName.crc) : 0, pBody->_DeathTimer, pMan->GetFeetPos()};
    }
    if (pTeam) {
        ZeroList<CCore *> men;
        pTeam->GetSoldiersDeep(men, false);
        p.count = men.GetCount();
        p.split = pTeam->_bSplit;
        p.carrying = pTeam->IsCarryingDeep();
        for (int i = 0; i < 6; i++)
            p.icons |= pTeam->_pHUDTeamData->_bStartingRoles[i] << i;
    }
    p.viewed = CHUDCmd::Get().GetViewedCore() ? CHUDCmd::Get().GetViewedCore()->_cCoreName.crc : 0;
    for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
        if (kAction._pAction && !kAction._pAction->_bFinished)
            p.actions[kAction._pAction->GetDebugName()]++;
    return p;
}

// What a loaded mission shows against the one that was saved, then and a step later
void Compare(const Picture &now, const Picture &then, const Picture &next) {
    const auto same = [](const char *what, uint32_t name, auto is, auto a, auto b) {
        if (is != a && is != b) {
            failures++;
            std::printf("  %s of %08x: %g, was %g\n", what, name, static_cast<double>(is), static_cast<double>(a));
        }
    };
    CHECK(now.men.size() == then.men.size() || now.men.size() == next.men.size());
    for (const auto &[name, man] : now.men) {
        if (!then.men.count(name) || !next.men.count(name))
            continue;
        const Man &a = then.men.at(name), &b = next.men.at(name);
        same("damage", name, man.damage, a.damage, b.damage);
        same("wound", name, man.wound, a.wound, b.wound);
        same("place in the formation", name, man.place, a.place, b.place);
        same("kind of movement", name, man.mode, a.mode, b.mode);
        same("out", name, man.out, a.out, b.out);
        same("secured", name, man.secure, a.secure, b.secure);
        same("in a team", name, man.inTeam, a.inTeam, b.inTeam);
        same("leader", name, man.leader, a.leader, b.leader);
        same("can be taken", name, man.selectable, a.selectable, b.selectable);
        same("whom he carries", name, man.carried, a.carried, b.carried);
        same("weapon in the hands", name, man.weapon, a.weapon, b.weapon);
        const float away = Distance(man.pos, a.pos), step = Distance(a.pos, b.pos);
        if (away > step + (man.out ? 0.2f : 0.1f)) {  // a body that is dragged takes up its pose again
            failures++;
            std::printf("  place of %08x: %.2f m away\n", name, static_cast<double>(away));
        }
        if (man.out && std::fabs(man.timer - a.timer) > 0.1f) {
            failures++;
            std::printf("  time left of %08x: %.2f s, was %.2f\n", name, static_cast<double>(man.timer), static_cast<double>(a.timer));
        }
    }
    same("men in the team", 0, now.count, then.count, next.count);
    same("icons", 0, now.icons, then.icons, next.icons);
    same("the one in view", 0, now.viewed, then.viewed, next.viewed);
    same("split", 0, now.split, then.split, next.split);
    same("carrying", 0, now.carrying, then.carrying, next.carrying);
    for (const auto &[name, count] : then.actions)
        if (const auto is = now.actions.count(name) ? now.actions.at(name) : 0, later = next.actions.count(name) ? next.actions.at(name) : 0;
                name.rfind("CAITeam", 0) == 0 || name.rfind("CAIBuddy", 0) == 0 || name.rfind("CAIMedic", 0) == 0)
            if (is != count && is != later) {
                failures++;
                std::printf("  %s: %d, was %d\n", name.c_str(), is, count);
            }
}

void Protect(bool bHurt) {
    // Nobody else is hurt meanwhile: this is not about the fight
    for (const uint32_t name : Squad())
        if (CAISoldier *const pMan = Find(CRC(static_cast<int>(name))); pMan && pMan->_pSoldier)
            pMan->_pSoldier->_bIsInvincible = !bHurt;
}

template <typename F>
int Until(int frames, F done, bool bCount = false) {
    for (int i = 0; i < frames; i++) {
        if (done())
            return i;
        Frame();
        Protect(false);
        g_Since += bCount;
    }
    return done() ? frames : -1;
}

bool Doing(const char *pName) {
    for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
        if (kAction._pAction && !kAction._pAction->_bFinished && !std::strcmp(kAction._pAction->GetDebugName(), pName))
            return true;
    return false;
}

bool Order(const ZeroVector3 &vTarget, CCore *pBody = nullptr, bool bCASEVAC = false, CAIManager::tActionMode eMode = CAIManager::MODE_MOVEMENT) {
    CAIManager::ActionData kData;
    kData.Mode = eMode;
    kData.Target = vTarget;
    kData.kBuddyTeam = -1;
    kData.pSoldierCore = pBody;
    kData.bCASEVAC = bCASEVAC;
    kData.bAllowSnapping = !bCASEVAC;
    kData.pIndividual = Team()->_pLeaderAI;
    return CAIManager::Get().SetupAction(Team()->FindHandle(), &kData);
}

ZeroVector3 PlaceNear(float fAway) {
    const ZeroVector3 vFrom = Team()->GetLeader()->GetFeetPos();
    for (int i = 0; i < 16; i++) {
        ZeroVector3 vTo(vFrom.x + fAway * std::cos(float(i) * 0.3927f), vFrom.y, vFrom.z + fAway * std::sin(float(i) * 0.3927f));
        CAICellmap::TPosCode eCode = CAICellmap::POS_NOORDER;
        CAICellEdge *pEdge = nullptr;
        if (CAICellmap::Get().GetEdgeDataNearPoint(vTo, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge, &eCode, nullptr,
                    nullptr) &&
                eCode == CAICellmap::POS_OPEN && CAICellmap::Get().GetCell(vTo, nullptr, 2.0f) &&
                !CAICellmap::Get().LineCellCollides(CAICellmap::Get().GetCell(vFrom, nullptr, 2.0f), &vFrom, &vTo, nullptr, nullptr,
                        nullptr, false, nullptr, nullptr, nullptr, false))
            return vTo;
    }
    return vFrom;
}

CCASEVAC *CasualtyPlace() {
    CCASEVAC *pBest = nullptr;
    const ZeroVector3 at = Team()->GetLeader()->GetFeetPos();
    for (auto it = CCASEVACManager::Get().GetFirst(); it; ++it)
        if (CCASEVAC *const p = *it; p->IsEnabled() && p->TakesCasualties() &&
                (!pBest || Distance(p->GetPosition(), at) < Distance(pBest->GetPosition(), at)))
            pBest = p;
    return pBest;
}

CAISoldier *Hurt(CRC name) {
    CAISoldier *const pMan = Find(name);
    pMan->_pSoldier->_bIsInvincible = false;
    pMan->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_SCORE_TYPE(7));
    Frame();
    Frame();
    CHECK(pMan->IsOut());
    return pMan;
}

bool IsCarried(CRC name) {
    for (const uint32_t other : Squad())
        if (CAISoldier *const pMan = Find(CRC(static_cast<int>(other))); pMan && pMan->_pSoldier && pMan->_pSoldier->GetSoldier() &&
                pMan->_pSoldier->GetSoldier()->_pCarriedBody == CSpawnManager::Get().GetCore(name))
            return true;
    return false;
}

// The course: an order, and when it is done. A save is taken in a part some steps after its order or at a moment of its own.
struct Part {
    const char *name;
    std::function<bool()> order, done;
    int frames;                                             // it may take
    std::vector<std::pair<const char *, std::function<bool()>>> saves;
};

struct Kept {
    size_t part;
    std::string name;
    std::filesystem::path folder;
    Picture then, next;
    int since, left;                                        // steps from the part's order, and to its end without a save
};

std::vector<Kept> g_Saves;

std::function<bool()> After(int steps) {
    return [steps] { return g_Since >= steps; };
}

void Shot(const std::string &name) {
    if (!g_Pictures.empty())
        display::TakePicture(g_Pictures / (name + ".png"));
}

// So many steps after somebody has taken him, after nobody has him any more
std::function<bool()> Carried(int steps) {
    return [steps, s = 0]() mutable { return IsCarried(g_Down) && ++s == steps; };
}

std::function<bool()> PutDown(int steps) {
    return [steps, s = 0]() mutable { return !IsCarried(g_Down) && ++s == steps; };
}

bool IsBeingHelped() {
    for (const char *pName : {"CAITeamCASEVACAction", "CAISoldierCASEVACAction", "CAIMedicCASEVACAction", "CAIMedicTreatAction"})
        if (Doing(pName))
            return true;
    return false;
}

std::vector<Part> Course() {
    static ZeroVector3 s_Way;
    const auto isDone = [](const char *pName) { return [pName] { return g_Since > 10 && !Doing(pName) && !Team()->IsBusyDeep(); }; };
    return {
        {"down on the ground", [] { return Hurt(g_Down) != nullptr; },
                [] { return Find(g_Down)->_pSoldier->GetSoldier()->IsInPickUpPosition() && g_Since > 60; }, 900,
                {{"falling", After(8)}, {"lies there", After(58)}}},
        {"picked up", [] { return Order(Find(g_Down)->GetFeetPos(), Find(g_Down)->_pCore); },
                [] { return IsCarried(g_Down) && !Doing("CAITeamPickupAction") && !Team()->IsBusyAtomic(true); }, 1800,
                {{"on the way to him", After(12)}, {"reached", [] { return IsCarried(g_Down); }}, {"bandaged", Carried(60)},
                        {"being lifted", Carried(190)}}},
        {"carried", [] { s_Way = PlaceNear(7.0f); return Order(s_Way); },
                [] { return Distance(Team()->GetLeader()->GetFeetPos(), s_Way) < 2.0f && !Team()->IsMovingDeep(); }, 1500,
                {{"carried at a walk", After(35)}}},
        {"brought to the casualty place", [] { return Order(CasualtyPlace()->GetPosition(), nullptr, true); },
                [] { return Count() == 4 && !IsBeingHelped(); }, 6000,
                {{"on the way to the casualty place", After(35)},
                        {"arrives", [] { return IsCarried(g_Down) && Distance(Find(g_Down)->GetFeetPos(), CasualtyPlace()->GetPosition()) < 2.5f; }},
                        {"just put down", PutDown(2)}, {"treated", PutDown(45)}, {"looked after", PutDown(150)}}},
        {"back in the team", [] { return true; }, After(90), 200, {{"well again", After(60)}}},
        {"a second man is down", [] { return Hurt(g_Second) != nullptr; },
                [] { return Find(g_Second)->_pSoldier->GetSoldier()->IsInPickUpPosition() && g_Since > 60; }, 900, {}},
        {"dragged", [] { return Order(Find(g_Second)->GetFeetPos(), Find(g_Second)->_pCore, false, CAIManager::MODE_SPECIAL); },
                isDone("CAIBuddyTeamDragAction"), 2400,
                {{"on the way to drag him", After(10)},
                        {"dragged", [] { static int s; return Find(g_Second)->_pSoldier->GetSoldier()->_pDragger && ++s == 30; }}}},
    };
}

// The part's end, with saves on the way in the first run
int Run(const std::vector<Part> &course, size_t part, bool bSave) {
    const Part &kPart = course[part];
    std::vector<bool> kept(kPart.saves.size(), !bSave);
    for (int i = 0; i < kPart.frames; i++) {
        size_t next = 0;
        while (next < kept.size() && (kept[next] || !kPart.saves[next].second()))
            next++;
        if (next < kept.size()) {
            kept[next] = true;
            const bool bGame = CAutoSave().ReadyToSave();
            CSettings::Get().Save(true, false);
            CHECK(CProfileManager::Get().HasSave());
            const std::filesystem::path folder = g_User.string() + "_kept" + std::to_string(g_Saves.size());
            files::Settle();
            std::filesystem::copy(g_User, folder, std::filesystem::copy_options::recursive);
            g_Saves.push_back({part, kPart.saves[next].first, folder, Look(), {}, g_Since, -g_Since});
            std::printf("  save: %s%s\n", kPart.saves[next].first, bGame ? "" : " (the game itself would wait)");
            Shot(std::to_string(g_Saves.size() + 9) + "-saved");
            Frame();
            Protect(false);
            g_Since++;
            g_Saves.back().next = Look();
            continue;
        }
        if (kPart.done()) {
            for (size_t n = 0; n < kept.size(); n++)
                if (!kept[n])
                    std::printf("  no moment of: %s\n", kPart.saves[n].first);
            return i;
        }
        Frame();
        Protect(false);
        g_Since++;
    }
    return -1;
}

void Leave() {
    g_Pad = {};
    Press(START, 60);
    Press(RIGHT);
    Press(DOWN);
    Press(gamepad::A);
    for (int button : {DOWN, RIGHT})
        if (Selected() == 0)  // no
            Press(button);
    CHECK(Reach(NETSTATE_MAINMENU, gamepad::A));
    Frames(60);
}

bool Load(const std::filesystem::path &folder) {
    Leave();
    CHECK(Reach(NETSTATE_PLAYMENU, gamepad::A, 1));
    Frames(30);
    std::filesystem::copy(folder, g_User, std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
    Press(gamepad::A, 0);
    for (int i = 0; i < 2000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
        Frame(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? static_cast<int>(gamepad::A) : -1);
    CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
    return State() == NETSTATE_SINGLEPLAYERLOOP;
}

// Nobody who is down can be taken or ordered; the others all can
void CheckSelection() {
    CAITeam *const pTeam = Team();
    CHECK(pTeam && pTeam->GetLeader() && !pTeam->GetLeader()->IsOut());
    for (const uint32_t name : Squad())
        if (CAISoldier *const pMan = Find(CRC(static_cast<int>(name)))) {
            CHECK(HUDFacade::CanUserControlSoldier(pMan) == !pMan->IsOut());
            if (pMan->IsOut())
                CHECK(CHUDCmd::Get().GetViewedCore() != pMan->_pCore && !pMan->GetTeam());
        }
}

// The names beyond the sides of the picture stand in the order of the teams, however the markers came into their list
int g_Names;
void CheckNames() {
    CHUDDesignatorManager &manager = CHUDDesignatorManager::Get();
    std::reverse(manager._Designator, manager._Designator + manager._DesignatorCount);
    Frame();
    std::vector<CHUDDesignator *> names[2];
    for (CHUDDesignator &kName : std::span(manager._Designator, manager._DesignatorCount)) {
        const THUDDesignatorDirection side = kName._Anim._Vis._Direction;
        if (kName._Type == CHUDDesignator::TYPE_TEAM && kName.IsFlag(CHUDDesignator::ACTIVE) &&
                (side == HUD_DESIGNATOR_LEFT || side == HUD_DESIGNATOR_RIGHT))
            names[side == HUD_DESIGNATOR_LEFT].push_back(&kName);
    }
    for (std::vector<CHUDDesignator *> &side : names) {
        std::ranges::sort(side, {}, [](CHUDDesignator *p) { return p->_Anim._Vis._ScreenPos.y; });
        for (size_t i = 1; i < side.size(); i++, g_Names++)
            CHECK(side[i - 1]->GetAITeam()->GetTeamIndex() <= side[i]->GetAITeam()->GetTeamIndex());
    }
}

// A walk and a fire sector of the whole team
void CheckOrders() {
    CAITeam *const pTeam = Team();
    const ZeroVector3 vTo = PlaceNear(5.0f);
    CHECK(Until(300, [&] { return Order(vTo); }) >= 0);
    CHECK(Until(900, [&] { return Distance(pTeam->GetLeader()->GetFeetPos(), vTo) < 1.5f; }) >= 0);
    CHECK(Until(600, [&] { return !pTeam->IsMovingDeep() && !pTeam->IsBusyAtomic(true); }) >= 0);
    MFireOrder kFire;
    kFire._Type = MFireOrder::POINT_FIRE_MFTYP;
    kFire._SectorsUsage = MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO;
    kFire._TeamHandle = pTeam->FindHandle();
    kFire._BuddyTeam = BUDDY_TEAM_NONE;
    kFire._pCore = kFire._pIndividualCore = nullptr;
    kFire._bTeamSplit = false;
    for (MFireOrderSoldierInfo &kInfo : kFire._SoldierInfo)
        kInfo = {nullptr, ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(1.0f, 0.0f, 0.0f), 1.0f};
    CAISoldier *const pLeader = pTeam->GetLeader();
    const ZeroVector3 vWay = Normalize(PlaceNear(9.0f) - pLeader->GetFeetPos());
    kFire._SoldierInfo[0] = {pLeader->_pCore, pLeader->GetWorldPos() + ZeroVector3(0.0f, 0.6f, 0.0f), vWay, CRulesManager::Get().FIRING_SECTORDOT};
    CNetCommands::Get().SendFirePoint(kFire);
    CHECK(Until(90, [] { return Doing("CAITeamFireAction"); }) >= 0);
}

// One after the other goes down until the mission is lost: how many are down then
int Lose() {
    for (const uint32_t name : Squad()) {
        CAISoldier *const pMan = Find(CRC(static_cast<int>(name)));
        if (!pMan || pMan->IsOut() || CScriptManager::Get()._bGameOver)
            continue;
        pMan->_pSoldier->_bIsInvincible = false;
        pMan->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_SCORE_TYPE(7));
        // (men don't fall in quick succession: his turn can come later)
        for (int i = 0; i < 300 && !CScriptManager::Get()._bGameOver; i++)
            Frame();
    }
    int out = 0;
    for (const uint32_t name : Squad())
        if (CAISoldier *const pMan = Find(CRC(static_cast<int>(name))))
            out += pMan->IsOut();
    return CScriptManager::Get()._bGameOver ? out : -1;
}

// Pages on the way: a hint
void Settle(int second) {
    for (int i = 0; i < 40000; i++) {
        const bool bHere = State() == NETSTATE_SINGLEPLAYERLOOP;
        if (bHere && ZeroTime::GetSimTime().GetTimeMs() >= static_cast<uint32_t>(second * 1000) && Team() && Team()->GetLeader() && Team()->_Soldiers.GetCount() == 4 &&
                !CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE) && !Team()->IsMovingDeep() && !Team()->IsBusyAtomic(true))
            return;
        Frame(!bHere && i % 40 < 3 ? static_cast<int>(gamepad::A) : -1);
    }
}

}  // namespace

// The mission's autosave is asked for as Smith goes down, or while nobody is: the step it comes at, and that it is written.
// In the original's first mission, from its first moment of control: 22 and 24, with him down 128 and 130. A man who is
// down doesn't keep it from saving, whether he is carried or not.
int Autosave(bool bDown) {
    CHECK(Start(g_User));
    CHECK(ChooseMission(0));
    CHECK(Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    for (int i = 0; i < 9000 && (CCinematicManager::Get()._Border != 0.0f || ZeroTime::GetSimTime().GetTimeMs() < 3000); i++)
        Frame();
    CAISoldier *pSmith = nullptr;
    for (auto *pNode = CSpawnManager::Get()._CoreList.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pMan = pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
                pMan && std::strstr(pMan->_pSoldier->_DisplayName.GetString(), "Smith"))
            pSmith = pMan;
    CHECK(pSmith);
    if (!pSmith)
        return failures;
    CManualTrigger::SetManualTrigger(CRC("MT_CHEATS_ARE_ON"), true, CRC());  // or the lesson is lost with him
    if (bDown)
        pSmith->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_SCORE_TYPE(7));
    CManualTrigger::SetManualTrigger(CRC("MT_CIN_PR-RESCUE_WOUNDED_DONE"), true, CRC());
    int asked = 0, written = 0;
    for (int i = 1; i <= 300 && !written; i++) {
        Frame();
        if (!asked && CSettings::_pSettings->_bSavingQueued)
            asked = i;
        else if (asked && !CSettings::_pSettings->_bSavingQueued)
            written = i;
    }
    std::printf("autosave with %s down: asked for at step %d, written at %d\n", bDown ? "a man" : "nobody", asked, written);
    CHECK(pSmith->IsOut() == bDown);
    CHECK(asked == (bDown ? 128 : 22) && written == asked + 2);
    CHECK(CProfileManager::Get().HasSave());
    return failures;
}

// Dead men and wounded ones count together, and who is down doesn't die any more: as in the original at the same place
// of the campaign (one down, two killed at 60 steps from each other: over within 15 steps of the third)
int Killed() {
    CHECK(Start(g_User, {}));
    CHECK(ChooseMission(10));
    CHECK(Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    Settle(60);
    std::vector<CAISoldier *> men;
    for (const CRC &name : {CFactionManager::Get().GetLocalAlpha(), CFactionManager::Get().GetLocalBravo()})
        if (CAITeam *const pTeam = CAIManager::Get().GetTeamByCRC(name, false))
            for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
                if (CAISoldier *const pMan = n->info->GetAISoldier(); pMan && pMan != pTeam->GetLeader())
                    men.push_back(pMan);
    CHECK(men.size() == 4);
    if (men.size() != 4)
        return failures;
    const auto Put = [](CAISoldier *pMan, TDamageState eState) {
        pMan->_pSoldier->_bIsInvincible = false;
        pMan->SetDamageState(eState, nullptr, true, DAMAGE_ST_UNKNOWN);
        int steps = 0;
        for (; steps < 60 && !CScriptManager::Get()._bGameOver; steps++)
            Frame();
        std::printf("damage %d: lost %d after %d steps\n", pMan->_pSoldier->_DmgState, CScriptManager::Get()._bGameOver, steps);
        return steps;
    };
    CHECK(Put(men[0], DMG_IMMOBILE) == 60);
    CHECK(Put(men[0], DMG_DEAD) == 60 && men[0]->_pSoldier->_DmgState == DMG_IMMOBILE);
    CHECK(Put(men[3], DMG_DEAD) == 60 && men[3]->_pSoldier->_DmgState == DMG_DEAD);
    CHECK(Put(men[1], DMG_DEAD) < 15);
    return failures;
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--killed")) {
        Install();
        g_User = NewUserFolder();
        End(Killed(), g_User);
    }
    if (argc > 1 && !std::strcmp(argv[1], "--autosave")) {
        Install();
        g_User = NewUserFolder();
        End(Autosave(argc < 3), g_User);
    }
    const int mission = argc > 1 ? std::atoi(argv[1]) : 6, second = argc > 2 ? std::atoi(argv[2]) : 60;
    Install();
    g_User = NewUserFolder();
    if (argc > 3 && std::strcmp(argv[3], "-"))
        g_Pictures = argv[3];
    CHECK(Start(g_User, g_Pictures.empty() ? g_Pictures : g_Pictures / "x"));
    CHECK(ChooseMission(mission));
    CHECK(Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
    if (argc > 4) {
        g_HUD->SetTeam(CAIManager::Get().GetTeamByCRC(CFactionManager::Get().GetLocalBravo(), false), true, false);
        Frames(30);
    }
    Settle(second);
    CHECK(Team() && Team()->IsBravo() == (argc > 4));
    CHECK(Team() && Team()->_Soldiers.GetCount() == 4);
    if (failures)
        End(failures, g_User);
    CAITeam *const pTeam = Team();
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        g_Squad.push_back(n->info->GetAISoldier()->_pCore->_cCoreName.crc);
        if (n->info->GetAISoldier() != pTeam->GetLeader())
            (g_Down == CRC() ? g_Down : g_Second) = n->info->GetAISoldier()->_pCore->_cCoreName;
    }
    CCASEVAC *const pPlace = CasualtyPlace();
    CHECK(pPlace);
    if (!pPlace)
        End(failures, g_User);
    std::printf("casualty place %.1f m away, medic %d\n", double(Distance(pPlace->GetPosition(), pTeam->GetLeader()->GetFeetPos())), pPlace->_pMedic != nullptr);

    // The run that is saved from
    const std::vector<Part> course = Course();
    std::vector<int> took;
    for (size_t part = 0; part < course.size(); part++) {
        const size_t before = g_Saves.size();
        g_Since = 0;
        CHECK(course[part].order());
        took.push_back(Run(course, part, true));
        std::printf("%s: %d steps\n", course[part].name, took[part]);
        CHECK(took[part] >= 0);
        CHECK(g_Saves.size() - before == course[part].saves.size());
        for (size_t i = before; i < g_Saves.size(); i++)
            g_Saves[i].left += g_Since;
        CheckSelection();
        if (took[part] < 0)
            break;
    }
    CheckOrders();
    int index = 10;
    for (const Kept &kSave : g_Saves) {
        const int before = failures;
        std::printf("loaded: %s\n", kSave.name.c_str());
        if (!Load(kSave.folder))
            break;
        Protect(false);
        Shot(std::to_string(index++) + "-loaded");
        Compare(Look(), kSave.then, kSave.next);
        CheckSelection();
        CheckNames();
        // On without a new order for what is under way
        g_Since = kSave.since;
        const auto isDone = [&] { return course[kSave.part].done(); };
        int left = Until(course[kSave.part].frames, isDone, true);
        std::printf("  %s after %d more steps, %d without a save\n", course[kSave.part].name, left, kSave.left);
        // (a man who falls lies at once: the save has his state, not his movement, as in the original)
        CHECK(left >= 0 && left <= kSave.left + 45 && (!kSave.part || left >= kSave.left - 45));
        for (size_t part = kSave.part + 1; left >= 0 && part < course.size() && (argc > 1 || index % 5 == 0); part++) {
            g_Since = 0;
            CHECK(course[part].order());
            left = Run(course, part, false);
            CheckSelection();
            if (left < 0)
                std::printf("  not done: %s\n", course[part].name);
            CHECK(left >= 0);
        }
        CHECK(left < 0 || Count() == 3 || (argc < 2 && kSave.part < 5));  // the second one is still down
        CheckOrders();
        if (&kSave == &g_Saves.back()) {
            const int out = Lose();
            std::printf("  the mission is lost with %d men down\n", out);
            CHECK(out == 3 || (argc < 2 && kSave.part < 5));
        }
        std::printf("  %s\n", failures == before ? "as without a save" : "DIFFERENT");
    }

    for (const Kept &kSave : g_Saves)
        std::filesystem::remove_all(kSave.folder);
    std::printf("%zu saves, %d pairs of names in their order\n", g_Saves.size(), g_Names);
    End(failures, g_User);
}
