// The four actions no code of the original starts (stack, reform, shuffle, a man at a window): made by the name their factory
// is registered under, as an own map or script would, in a running level, and carried out to their end. Then an object
// of the level as an actor to shoot at, and the AI's debug drawing: the original has no use of those either. At last the orders
// a player gives that need more than a walk, fire round corners, a way through a door and over stairs, one to a vehicle, and a
// grenade that is over before a man has ducked. On the way a save is made when a kind of action begins for the first time and when it is under way; each is
// loaded in the end, and the same actions have to be under way.
//   th_action_tests [LEVEL.pak [FRAME]]
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <memory>
#include <vector>

#include "fswth/ai/AIDebug.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierCoverWindowAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierSmartFireAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierEnterExitVehicleAction.h"
#include "fswth/ai/actions/CAITeamGetLOSAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/CAITeamReformAction.h"
#include "fswth/ai/actions/CAITeamShuffleAction.h"
#include "fswth/ai/actions/CAITeamStackAction.h"
#include "fswth/ai/actions/CAITeamCoverWindowAction.h"
#include "fswth/ai/actions/CAITeamTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAIVehiclePathAction.h"
#include "fswth/ai/actors/CAIProp.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/hud/HUD.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/cursors/CursorUtil.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputCallbackManager.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/ai/CAIGesticulator.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/behaviors/scriptbehaviors/CEnterExitBehavior.h"
#include "fswth/script/feats/CKillStreakFeat.h"
#include "fswth/script/groupmembers/CMemberMP.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/runtime/debug_commands.h"

using namespace fswth;
using namespace fswth::driver;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

namespace {

struct Kept {
    std::string what;                   // the kind of action it is there for
    std::multiset<std::string> all, next;   // everything under way, then and a step later: a loaded mission has made a step
    std::filesystem::path folder;
    bool bGrenade = false;              // made while a man's grenade cover waits behind something else (GrenadeCover)
};
std::vector<Kept> g_Saves;
bool g_bOwnPlace = false;               // no saves now: a casualty place of this test (no script makes it again when one is loaded), ...
std::map<std::string, int> g_Kinds;     // the steps seen of each: a save at the first and one on the way
constexpr int ON_THE_WAY = 25;
std::filesystem::path g_User;

std::multiset<std::string> UnderWay() {
    std::multiset<std::string> all;
    for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
        if (kAction._pAction && !kAction._pAction->_bFinished)
            all.insert(kAction._pAction->GetDebugName());
    return all;
}

// A step of the game; a save when an action is under way that no save has yet
std::string g_Moment;                   // to be saved with the next step

void Frame() {
    driver::Frame();
    if (State() != NETSTATE_SINGLEPLAYERLOOP)
        return;
    const std::multiset<std::string> all = UnderWay();
    if (!g_Saves.empty() && g_Saves.back().next.empty())
        g_Saves.back().next = all;
    if (g_bOwnPlace)
        return;
    std::string what;
    std::swap(what, g_Moment);
    for (const std::string &name : std::set<std::string>(all.begin(), all.end()))
        if (const int step = ++g_Kinds[name]; step == 1 || step == ON_THE_WAY)
            what += (what.empty() ? "" : " ") + name;
    if (what.empty())
        return;
    CSettings::Get().Save(true, false);
    CHECK(CProfileManager::Get().HasSave());
    g_Saves.push_back({what, all, {}, g_User.string() + "_kept" + std::to_string(g_Saves.size())});
    files::Settle();
    std::filesystem::copy(g_User, g_Saves.back().folder, std::filesystem::copy_options::recursive);
}

// What AllocAction does for a class known to the compiler, for a name
template <typename T, typename S>
T *Make(const char *pName, S &kSetup, CAIActionHandle &kHandle) {
    CAIResourceManager &kManager = CAIResourceManager::Get();
    T *const pAction = dynamic_cast<T *>(kManager.NewActionByType(CRC(pName)));
    CHECK(pAction && !std::strcmp(pAction->GetDebugName(), pName));
    int i = kSetup._bVirtual ? 0 : 4;
    while (i < 128 && kManager._AllocatedActions[i]._pAction)
        i++;
    if (!pAction || i == 128)
        return nullptr;
    kSetup._ID = kSetup._bVirtual ? 1 : kManager._NextActionSerialID++;
    kManager._AllocatedActions[i]._pAction = pAction;
    kManager._AllocatedActions[i]._ID = kSetup._ID;
    kHandle._ResourceIndex = i;
    kHandle._ID = kSetup._ID;
    return pAction->Init(&kSetup) ? pAction : nullptr;
}

// As before every order; then he and his team stand
void Free(CAITeam *pTeam) {
    pTeam->KillActions(true, nullptr, false, false, AER_ABORTED);
    for (int i = 0; i < 300; i++) {
        bool bStand = true;
        for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
            if (CAISoldier *const pSoldier = n->info->GetAISoldier())
                bStand = bStand && pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE;
        if (bStand && i > 10)
            return;
        Frame();
    }
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
        if (CAISoldier *const pSoldier = n->info->GetAISoldier())
            std::printf("    %s: animation of kind %d%s\n", pSoldier->_pSoldier->_DisplayName.GetString(), static_cast<int>(pSoldier->_pSoldier->_pAnim->_Mode),
                    pSoldier->IsOut() ? ", down" : "");
    CHECK(!"the team stands");
}

bool Runs(CAIActionHandle &kHandle) {
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(kHandle);
    return pAction && !pAction->_bFinished;
}

template <typename F>
bool Until(int frames, F done) {
    for (int i = 0; i < frames; i++) {
        if (done())
            return true;
        Frame();
    }
    return done();
}

CAIFormation FormationAt(CAITeam *pTeam, const ZeroVector3 &vTarget, CAICellEdge *pEdge, CAIFormationManager::TFormationType eType) {
    CAIManager::ActionData kData;
    kData.Target = vTarget;
    kData.pEdge = pEdge;
    CAITeamMoveFormationActionSetup kSetup(*pTeam, &kData, eType, false, false, false, nullptr, true, false, false, true, nullptr,
            true, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false, false);
    CAIActionHandle kHandle = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &kSetup);
    CAIAction *const pAction = CAIResourceManager::Get().GetActionPtrFromHandle(kHandle);
    CHECK(pAction);
    return pAction ? *pAction->GetTargetFormation() : CAIFormation();
}

CAICellEdge *EdgeAt(const ZeroVector3 &vPoint) {
    CAICellEdge *pEdge = nullptr;
    CAICellmap::Get().GetEdgeDataNearPoint(vPoint, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge, nullptr, nullptr,
            nullptr);
    return pEdge;
}

void Stack(CAITeam *pTeam) {
    ZeroVector3 vTarget = pTeam->GetLeader()->GetFeetPos();
    const int iDepth = pTeam->_MoveActionDepth;
    CAITeamStackActionSetup kSetup(*pTeam, vTarget, nullptr, nullptr, true, false, nullptr, true);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAITeamStackAction>("CAITeamStackAction", kSetup, kHandle);
    CHECK(pAction);
    if (!pAction)
        return;
    CHECK(pAction->_pDestEdge && pAction->_TargetFormation._StandardType != CAIFormationManager::NONE);
    // The move it asks for the places is no mere question: that one counts too and is never carried out
    CHECK(pTeam->_MoveActionDepth == iDepth + 2);
    CHECK(!pAction->_Data._bHandSignal);  // so near nobody waves
    pTeam->QueueAction(kHandle, AQT_LASTMOVE, nullptr, false);
    CHECK(Until(300, [&] { return !Runs(kHandle) || pAction->_State == CAITeamStackAction::RUNNING; }) && Runs(kHandle));
    Until(30, [] { return false; });
    std::printf("stack: state %d, %.2f s, formation %d\n", int(pAction->_State), double(pAction->_TeamAvoider._ElapsedTime),
            int(pAction->_TargetFormation._StandardType));
    CHECK(pAction->_TeamAvoider._ElapsedTime > 0.5f);
    const CAIFormationManager::TFormationType eType = pAction->_TargetFormation._StandardType;
    CHECK(Runs(kHandle) && pAction->End(AER_COMPLETED));  // it has no end of its own
    CHECK(pTeam->_MoveActionDepth == iDepth + 1 && pTeam->_LastFormationType == eType);
    pTeam->DeltaMoveActionDepth(-1);
    CHECK(Distance(pTeam->_LastFormationTarget, vTarget) == 0.0f);
    CHECK(Until(60, [&] { return !CAIResourceManager::Get().GetActionPtrFromHandle(kHandle); }));
}

void Reform(CAITeam *pTeam) {
    ZeroVector3 vTarget = pTeam->GetLeader()->GetFeetPos();
    CAICellEdge *const pEdge = EdgeAt(vTarget);
    CHECK(pEdge);
    if (!pEdge)
        return;
    CAIFormation kFormation = FormationAt(pTeam, vTarget, pEdge, CAIFormationManager::FILE_LEADERMIDDLE);
    ZeroVector3 vFinal = vTarget + Normalize(pEdge->_v2 - pEdge->_v1) * 2.0f, vDir = Normalize(pEdge->_v2 - pEdge->_v1);
    CAITeamReformActionSetup kSetup(pTeam, kFormation, vTarget, vFinal, kFormation, pEdge, vDir, MOVE_RUN, false);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAITeamReformAction>("CAITeamReformAction", kSetup, kHandle);
    CHECK(pAction);
    if (!pAction)
        return;
    CHECK(std::fabs(pAction->_TravelDir.Dot(vDir) - 1.0f) < 0.001f);
    int men = 0;
    float last = 1e36f;
    for (CAISoldier *pSoldier : pAction->_Order)
        if (pSoldier) {
            const float d = kFormation._Offsets[pSoldier->_FormationPos].Dot(pAction->_TravelDir);
            CHECK(d < last);
            last = d;
            men++;
        }
    std::printf("reform: %d men in order\n", men);
    CHECK(men >= 1);
    pTeam->QueueAction(kHandle, AQT_LASTMOVE, nullptr, false);
    Until(30, [] { return false; });
    CHECK(Runs(kHandle) && pAction->End(AER_COMPLETED));  // without children it has no end of its own
    CHECK(Until(60, [&] { return !CAIResourceManager::Get().GetActionPtrFromHandle(kHandle); }));
}

void Shuffle(CAITeam *pTeam) {
    CAISoldier *const pSoldier = pTeam->GetLeader();
    CAICellEdge *const pEdge = pSoldier->_pCellEdge ? pSoldier->_pCellEdge : EdgeAt(pSoldier->GetFeetPos());
    CHECK(pEdge);
    if (!pEdge)
        return;
    // On his wall to the end that is farther away
    const ZeroVector3 vStart = pSoldier->GetFeetPos();
    const bool bToV2 = Distance(vStart, pEdge->_v2) > Distance(vStart, pEdge->_v1);
    const ZeroVector3 vEnd = bToV2 ? pEdge->_v2 : pEdge->_v1;
    ZeroVector3 vDir = Normalize(pEdge->_v2 - pEdge->_v1);
    if (!bToV2)
        vDir = ZeroVector3(0.0f, 0.0f, 0.0f) - vDir;
    const float fWay = std::min(3.0f, Distance(vStart, vEnd) - 0.6f);
    ZeroVector3 vTarget = vStart + vDir * fWay;
    CAITeamShuffleActionSetup kSetup(pSoldier, vTarget, vDir, vDir, MOVE_RUN, IDLE_KNL, true, CAIActionHandle(), pEdge, pEdge,
            false);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAITeamShuffleAction>("CAITeamShuffleAction", kSetup, kHandle);
    CHECK(pAction && pAction->_bForwardMove && !pAction->_bSlow);
    if (!pAction)
        return;
    pSoldier->QueueAction(kHandle, AQT_ANYMISC, nullptr, false);
    CHECK(Until(60, [&] { return pAction->_ForwardMoveWallHugAction.GetPtr(); }));
    // The walk along the wall, its path and that path's walk are three moves, and a man has two queues for them: the third
    // waits behind the second, which waits for it. So he does not get away in the original either.
    Until(300, [] { return false; });
    CAIAction *const pLast = pSoldier->_ActionQueues[AQT_LASTMOVE].last ? pSoldier->_ActionQueues[AQT_LASTMOVE].last->info.GetPtr() : nullptr;
    std::printf("shuffle: %.2f m to go, %.2f m left, %d moves\n", double(fWay), double(Distance(pSoldier->GetFeetPos(), vTarget)),
            pSoldier->_ActionQueues[AQT_FIRSTMOVE].GetCount() + pSoldier->_ActionQueues[AQT_LASTMOVE].GetCount());
    CHECK(Runs(kHandle) && pLast && !pLast->_bStarted && !std::strcmp(pLast->GetDebugName(), "CAISoldierMoveAction"));
    Free(pTeam);
    CHECK(!Runs(kHandle));
    // Where he stands already it ends at once
    vTarget = pSoldier->GetFeetPos();
    CAITeamShuffleActionSetup kThere(pSoldier, vTarget, vDir, vDir, MOVE_RUN, IDLE_KNL, true, CAIActionHandle(), pEdge, pEdge,
            false);
    CAIActionHandle kThereHandle;
    CHECK(Make<CAITeamShuffleAction>("CAITeamShuffleAction", kThere, kThereHandle));
    pSoldier->QueueAction(kThereHandle, AQT_ANYMISC, nullptr, false);
    CHECK(Until(30, [&] { return !Runs(kThereHandle); }));
    CHECK(pSoldier->_pSoldier->_IdleReq == IDLE_KNL);
}

void Window(CAITeam *pTeam) {
    CAISoldier *const pSoldier = pTeam->GetLeader();
    CAICellEdge *pBest = nullptr;
    float best = 1e36f;
    for (auto *pRoom = CAIRoomManager::Get()._Rooms.first; pRoom; pRoom = pRoom->next)
        for (auto *n = pRoom->info._Windows.first; n; n = n->next) {
            const float d = Distance((n->info->_v1 + n->info->_v2) * 0.5f, pSoldier->GetFeetPos());
            if (d < best) {
                best = d;
                pBest = n->info;
            }
        }
    CHECK(pBest);
    if (!pBest)
        return;
    CAIManager::ActionData kData;
    kData.Target = (pBest->_v1 + pBest->_v2) * 0.5f + pBest->GetNormal() * 0.5f;
    kData.pEdge = pBest;
    kData.pIndividual = pSoldier->_pCore;
    CAISoldierCoverWindowActionSetup kSetup(pSoldier, &kData);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAISoldierCoverWindowAction>("CAISoldierCoverWindowAction", kSetup, kHandle);
    CHECK(pAction);
    if (!pAction)
        return;
    CHECK(pAction->GetTargetFormation() == &pAction->_TargetFormation && pAction->GetSoldierCoverWindowPtr() == pAction);
    const ZeroVector3 vPlace = pAction->_TargetFormation._Origin + pAction->_TargetFormation._Offsets[pSoldier->_FormationPos];
    pSoldier->QueueAction(kHandle, AQT_LASTMOVE, nullptr, false);
    CHECK(Until(60, [&] { return !Runs(kHandle) || pAction->_bStarted; }) && Runs(kHandle));
    CHECK(!pAction->InPosition() || Distance(pSoldier->GetFeetPos(), vPlace) < 0.5f);
    CHECK(Until(3000, [&] { return !Runs(kHandle) || (pAction->InPosition() && Distance(pSoldier->GetFeetPos(), vPlace) < 1.0f); }));
    std::printf("window: %.1f m away, %.2f m from the place, runs %d\n", double(best), double(Distance(pSoldier->GetFeetPos(), vPlace)),
            Runs(kHandle));
    CHECK(Distance(pSoldier->GetFeetPos(), vPlace) < 1.0f);
    if (Runs(kHandle)) {
        Until(60, [] { return false; });
        if (Runs(kHandle))
            CHECK(pAction->End(AER_ABORTED));
    }
    CHECK(Until(60, [&] { return !CAIResourceManager::Get().GetActionPtrFromHandle(kHandle); }));
    // Half the team at the window: the places of that half are the ones it takes
    pTeam->Split(false);
    for (const int iHalf : {0, 1}) {
        CAIManager::ActionData kOrder;
        kOrder.Target = kData.Target;
        kOrder.pEdge = pBest;
        kOrder.kBuddyTeam = iHalf;
        kOrder.bLiveForm = true;
        CAITeamCoverWindowActionSetup kTeam(pTeam, &kOrder, CFireSectorCone(), true, false);
        CAIActionHandle kLook;
        auto *const pLook = Make<CAITeamCoverWindowAction>("CAITeamCoverWindowAction", kTeam, kLook);
        CHECK(pLook);
        if (pLook)
            CHECK(std::count(std::begin(pLook->_TargetFormation._Included), std::end(pLook->_TargetFormation._Included), true) ==
                    pTeam->ComputeBuddyTeamSize(iHalf));
    }
    pTeam->Regroup();
}

// Every fixed object of the level with a body: seen from 5 m the place to shoot at is on its surface or its own
void Prop(CAITeam *pTeam) {
    int objects = 0, hits = 0;
    for (auto *pNode = CPropManager::Get().GetStaticPropTree().Minimum(); pNode; pNode = pNode->Next()) {
        CGameObject *const pObject = pNode->info;
        if (!pObject || objects == 200)
            continue;
        objects++;
        CAIProp kProp(CRC("TestProp"));
        CHECK(kProp.Setup(pObject, 2) && kProp._Side == 2 && kProp.GetPropPtr() == &kProp && kProp.GetProp() == pObject);
        CHECK(kProp._bPhysical == (pObject->_pRigidBody != nullptr) && !kProp.GetSoldierPtr());
        CHECK(kProp.IsDead() == (pObject->_lCurrentHealth == 0) && kProp.IsKOd() == kProp.IsDead());
        kProp.Update(1.0f / 30.0f);
        const ZeroObject *const pPlace = kProp._pTargetObject ? kProp._pTargetObject : pObject;
        const ZeroVector3 vPlace(pPlace->_WorldMtx.posit___.x, pPlace->_WorldMtx.posit___.y, pPlace->_WorldMtx.posit___.z);
        const ZeroVector3 vAbove = kProp.GetTargetPos(nullptr);
        CHECK(vAbove.x == vPlace.x && vAbove.y == vPlace.y + (kProp._bPhysical ? 2.0f : 0.0f));
        ZeroVector3 vFrom(vPlace.x + 3.0f, vPlace.y + 4.0f, vPlace.z);
        const ZeroVector3 vHit = kProp.GetTargetPos(&vFrom);
        if (vHit.x != vPlace.x || vHit.y != vPlace.y || vHit.z != vPlace.z) {
            hits++;
            CHECK(kProp._bPhysical);
            CHECK(Distance(vFrom, vHit) + Distance(vHit, vPlace) < 5.2f);  // on the way there
        }
    }
    std::printf("props: %d, %d hit on their surface\n", objects, hits);
    CHECK(objects > 0 && hits > 0);
}

// A point straight ahead is in the middle of the picture, one to the right is right of it, one behind isn't on it
void WorldToScreen(CAITeam *pTeam) {
    ZeroCamera *const pCamera = ZeroVideo::GetVideo()->GetCamera();
    CHECK(pCamera);
    if (!pCamera)
        return;
    const ZeroMatrix &kWorld = pCamera->_WorldMtx;
    const ZeroRect &kPane = pCamera->viewport.pane;
    const float width = float(kPane.x1 - kPane.x0 + 1), height = float(kPane.y1 - kPane.y0 + 1);
    const auto At = [&](float front, float up, float right) {
        const auto &p = kWorld.posit___, &f = kWorld.front___, &u = kWorld.up___, &r = kWorld.right___;
        return ZeroVector3(p.x + f.x * front + u.x * up + r.x * right, p.y + f.y * front + u.y * up + r.y * right,
                p.z + f.z * front + u.z * up + r.z * right);
    };
    ZeroVector3 vPoint = At(10.0f, 0.0f, 0.0f), vOut;
    CHECK(AIDebugDrawWorldToScreen(pCamera, vPoint, vOut));
    CHECK(std::fabs(vOut.x - width * 0.5f) < 0.1f && std::fabs(vOut.y - height * 0.5f) < 0.1f);
    vPoint = At(10.0f, 1.0f, 2.0f);
    CHECK(AIDebugDrawWorldToScreen(pCamera, vPoint, vOut));
    std::printf("screen: %.1f x %.1f, 1 m up and 2 m right at 10 m: %.1f %.1f\n", double(width), double(height), double(vOut.x),
            double(vOut.y));
    CHECK(vOut.x > width * 0.5f + 1.0f && vOut.y < height * 0.5f - 1.0f);
    vPoint = At(-10.0f, 0.0f, 0.0f);
    CHECK(!AIDebugDrawWorldToScreen(pCamera, vPoint, vOut));
}

// The orders a player gives with the cursor, as the manager gets them: a buddy team moves and the team is one again, a walk is
// halted, a turn, the other buddies take over, and a man of theirs is down: he is carried to a place that heals and
// dropped there, a second one is dragged
bool Order(CAITeam *pTeam, const ZeroVector3 &vTarget, int iBuddies = -1, CCore *pBody = nullptr, bool bCASEVAC = false,
        CAIManager::tActionMode eMode = CAIManager::MODE_MOVEMENT) {
    CAIManager::ActionData kData;
    kData.Mode = eMode;
    kData.Target = vTarget;
    kData.kBuddyTeam = iBuddies;
    kData.pSoldierCore = pBody;
    kData.bCASEVAC = bCASEVAC;
    kData.bAllowSnapping = !bCASEVAC;
    kData.pIndividual = iBuddies >= 0 ? pTeam->_pBuddyTeams[iBuddies]->_pLeaderAI : pTeam->_pLeaderAI;
    return CAIManager::Get().SetupAction(pTeam->FindHandle(), &kData);
}

// Not taken while one of them is on a piece of his way that he doesn't leave: again, as a player does
bool Tell(CAITeam *pTeam, const ZeroVector3 &vTarget) {
    return Until(300, [&] { return Order(pTeam, vTarget); });
}

ZeroVector3 PlaceNear(CAITeam *pTeam, float fAway) {
    // Free ground around him, away from walls and in sight
    CAISoldier *const pLeader = pTeam->GetLeader();
    const ZeroVector3 vFrom = pLeader->GetFeetPos();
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

CAISoldier *Down(CAITeam *pTeam) {
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next) {
        CAISoldier *const pMan = n->info->GetAISoldier();
        if (pMan && !pMan->IsOut() && pMan != pTeam->GetLeader()) {
            pMan->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_SCORE_TYPE(7));
            CHECK(Until(600, [&] { return pMan->_pSoldier->GetSoldier()->IsInPickUpPosition(); }) && pMan->IsOut());
            Until(30, [] { return false; });
            return pMan;
        }
    }
    return nullptr;
}

// Is an action of this class under way?
bool Doing(const char *pName) {
    for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
        if (kAction._pAction && !kAction._pAction->_bFinished && !std::strcmp(kAction._pAction->GetDebugName(), pName))
            return true;
    return false;
}

bool Carries(CAITeam *pTeam) {
    return pTeam->IsCarryingDeep();
}

void Orders(CAITeam *pTeam) {
    ZeroVector3 vNear = PlaceNear(pTeam, 4.0f);
    // Two men go
    CHECK(Order(pTeam, vNear, 1) && pTeam->_bSplit);
    CAITeam *const pTwo = pTeam->_pBuddyTeams[1];
    CHECK(Until(600, [&] { return pTwo->GetLeader() && Distance(pTwo->GetLeader()->GetFeetPos(), vNear) < 2.5f; }));
    std::printf("buddies: %d men, %.2f m from the place\n", pTwo->_Soldiers.GetCount(),
            double(Distance(pTwo->GetLeader()->GetFeetPos(), vNear)));
    // All together again
    CHECK(Order(pTeam, vNear) && !pTeam->_bSplit);
    Until(200, [] { return false; });
    // Halt on the way, then a turn
    ZeroVector3 vFar = PlaceNear(pTeam, 9.0f);
    const ZeroVector3 vStart = pTeam->GetLeader()->GetFeetPos();
    CHECK(Tell(pTeam, vFar));
    CHECK(Until(300, [&] { return Distance(pTeam->GetLeader()->GetFeetPos(), vStart) > 1.0f; }));
    // Not while one of them is on a piece of his way that he doesn't leave
    CHECK(Until(60, [&] {
        CAIManager::Get().HaltTeam(pTeam, nullptr);
        return pTeam->GetHaltActionPtr() != nullptr;
    }));
    Until(150, [] { return false; });
    std::printf("halt: %.2f m on the way, %.2f m to go\n", double(Distance(pTeam->GetLeader()->GetFeetPos(), vStart)),
            double(Distance(pTeam->GetLeader()->GetFeetPos(), vFar)));
    Free(pTeam);
    // A man of them is down
    CAISoldier *const pMan = Down(pTeam);
    CHECK(pMan);
    if (!pMan)
        return;
    ZeroVector3 vBody = pMan->GetFeetPos();
    CHECK(Order(pTeam, vBody, -1, pMan->_pCore));
    const bool bCarried = Until(2400, [&] { return Carries(pTeam); });
    std::printf("pickup: %.1f m away, carried %d\n", double(Distance(pTeam->GetLeader()->GetFeetPos(), vBody)), bCarried);
    CHECK(bCarried);
    CHECK(Until(900, [&] { return !pTeam->IsBusyAtomic(true) && !Doing("CAITeamPickupAction"); }));
    // A place that heals
    vNear = PlaceNear(pTeam, 6.0f);
    static CCASEVAC kPlace;
    g_bOwnPlace = true;
    kPlace.SetFaction(pTeam->GetLeader()->_pCore->_cFaction);
    kPlace.SetPosition(vNear);
    kPlace.SetRadius(3.0f);
    kPlace._bAutoHeal = true;
    CCASEVACManager::Get().Register(&kPlace);
    kPlace.Enable(true);
    CHECK(Order(pTeam, vNear, -1, nullptr, true));
    CHECK(Until(60, [&] { return Doing("CAITeamCASEVACAction"); }));
    const bool bDropped = Until(3000, [&] { return !Carries(pTeam) && !pMan->IsOut(); });
    std::printf("casualty place: %.1f m away, dropped %d, well %d\n", double(Distance(pMan->GetFeetPos(), vNear)), !Carries(pTeam),
            !pMan->IsOut());
    CHECK(bDropped);
    Until(120, [] { return false; });
    kPlace.Enable(false);
    CCASEVACManager::Get().Unregister(&kPlace);
    g_bOwnPlace = false;
    Free(pTeam);
    // Dragged away
    CAISoldier *const pSecond = Down(pTeam);
    CHECK(pSecond);
    if (!pSecond)
        return;
    vBody = pSecond->GetFeetPos();
    vFar = PlaceNear(pTeam, 6.0f);
    CHECK(Tell(pTeam, vFar));
    CHECK(Until(600, [&] { return Distance(pTeam->GetLeader()->GetFeetPos(), vFar) < 1.0f; }));
    Free(pTeam);
    CHECK(Order(pTeam, vBody, -1, pSecond->_pCore, false, CAIManager::MODE_SPECIAL) && Doing("CAIBuddyTeamDragAction"));
    CHECK(Until(1800, [&] { return !Doing("CAIBuddyTeamDragAction"); }));
    std::printf("drag: he lies %.1f m from where he fell\n", double(Distance(pSecond->GetFeetPos(), vBody)));
    CHECK(Distance(pSecond->GetFeetPos(), vBody) > 2.0f);
}

// The edges of a kind, the nearest first: the middle and a place on both sides
struct Way {
    ZeroVector3 vMid, vFront, vBack;
    float fAway;
};

std::vector<Way> FindWays(CAITeam *pTeam, bool bStairs) {
    const ZeroVector3 vFrom = pTeam->GetLeader()->GetFeetPos();
    std::vector<Way> ways;
    for (auto *pNode = CAICellmap::Get().GetCellList()->first; pNode; pNode = pNode->next) {
        for (int i = 0; i < pNode->info->GetEdgeCount(); i++) {
            CAICellEdge *const pEdge = pNode->info->GetEdge(static_cast<unsigned char>(i));
            if (!pEdge || pEdge->IsHumanBlocked() || !(bStairs ? pEdge->IsStairs() : pEdge->IsDoor()))
                continue;
            const ZeroVector3 vMid = (pEdge->GetV1() + pEdge->GetV2()) * 0.5f;
            ways.push_back({vMid, vMid + pEdge->GetNormal() * 4.0f, vMid - pEdge->GetNormal() * 4.0f, Distance(vMid, vFrom)});
        }
    }
    std::stable_sort(ways.begin(), ways.end(), [](const Way &a, const Way &b) { return a.fAway < b.fAway; });
    return ways;
}

// One of the team is at that place
bool AnyAt(CAITeam *pTeam, const ZeroVector3 &vPlace, float fNear) {
    ZeroList<CCore *> men;
    pTeam->GetSoldiersDeep(men, false);
    for (auto *pNode = men.first; pNode; pNode = pNode->next)
        if (CAISoldier *const pMan = pNode->info->GetAISoldier(); pMan && Distance(pMan->GetFeetPos(), vPlace) < fNear)
            return true;
    return false;
}

// There, through and back, with a save when a man is in the middle of it each time, then home again
void Cross(CAITeam *pTeam, bool bStairs) {
    const char *const pName = bStairs ? "stairs" : "a door";
    const ZeroVector3 vHome = pTeam->GetLeader()->GetFeetPos();
    const auto Go = [&](const ZeroVector3 &vTo) {
        return Tell(pTeam, vTo) && Until(3000, [&] { return Distance(pTeam->GetLeader()->GetFeetPos(), vTo) < 2.5f; });
    };
    for (const Way &kWay : FindWays(pTeam, bStairs)) {
        if (!Go(kWay.vFront) || !Go(kWay.vBack))
            continue;
        Until(150, [] { return false; });
        for (const ZeroVector3 &vTo : {kWay.vFront, kWay.vBack}) {
            CHECK(Tell(pTeam, vTo));
            const bool bIn = Until(900, [&] { return AnyAt(pTeam, kWay.vMid, 1.0f); });
            CHECK(bIn);
            if (bIn)
                g_Moment = std::string("a man in the middle of ") + pName;
            CHECK(Until(900, [&] { return Distance(pTeam->GetLeader()->GetFeetPos(), vTo) < 2.5f; }));
            Until(150, [] { return false; });
        }
        std::printf("%s, %.0f m away: there and back, %.1f m from the end\n", pName, double(kWay.fAway),
                double(Distance(pTeam->GetLeader()->GetFeetPos(), kWay.vBack)));
        CHECK(Go(vHome));
        Until(200, [] { return false; });
        return;
    }
    CHECK(!"a way was found");
}

void Doors(CAITeam *pTeam) {
    Cross(pTeam, false);
}

void Stairs(CAITeam *pTeam) {
    Cross(pTeam, true);
}

// The action the order to a vehicle makes: to the first side where there is room
void Vehicles(CAITeam *) {
    for (auto *pNode = CSpawnManager::Get()._CoreList.first; pNode; pNode = pNode->next) {
        CAIVehicle *const pVehicle = pNode->info->GetAIVehicle();
        if (!pVehicle || pVehicle->IsOut())
            continue;
        const ZeroVector3 vFrom = pVehicle->GetWorldPos();
        for (int k = 0; k < 8; k++) {
            const float fAngle = 0.7853982f * float(k);
            CAIVehiclePathActionSetup kSetup(pVehicle, vFrom + ZeroVector3(18.0f * std::cos(fAngle), 0.0f, 18.0f * std::sin(fAngle)));
            CAIActionHandle kHandle = CAIResourceManager::Get().AllocAction(static_cast<CAIVehiclePathAction *>(nullptr), &kSetup);
            pVehicle->QueueAction(kHandle, AQT_DEFAULT, nullptr, false);
            bool bSaved = false;
            Until(400, [&] {
                const float fGone = Distance(pVehicle->GetWorldPos(), vFrom);
                if (!bSaved && fGone > 6.0f) {
                    g_Moment = "a vehicle on its way";
                    bSaved = true;
                }
                return fGone > 14.0f;
            });
            const float fGone = Distance(pVehicle->GetWorldPos(), vFrom);
            pVehicle->KillActions(true, nullptr, true, false, AER_ABORTED_CANCEL);
            if (fGone > 6.0f) {
                std::printf("vehicle: drove %.1f m\n", double(fGone));
                return;
            }
        }
    }
    CHECK(!"a vehicle drove");
}

// The corners of walls around him, the nearest first: the place beside each where a man stands who is to look round it
struct Corner {
    CAICellEdge *pEdge;
    ZeroVector3 vCorner, vPlace;
    bool bRight;                        // of a man who faces the wall
    float fAway;
};

std::vector<Corner> FindCorners(CAITeam *pTeam) {
    const ZeroVector3 vFrom = pTeam->GetLeader()->GetFeetPos();
    std::vector<Corner> corners;
    for (auto *pNode = CAICellmap::Get().GetCellList()->first; pNode; pNode = pNode->next) {
        for (int i = 0; i < pNode->info->GetEdgeCount(); i++) {
            CAICellEdge *const pEdge = pNode->info->GetEdge(static_cast<unsigned char>(i));
            if (!pEdge || !pEdge->IsClosed() || !pEdge->IsHighCover())
                continue;
            for (const bool bSecond : {false, true}) {
                const ZeroVector3 vCorner = bSecond ? pEdge->GetV2() : pEdge->GetV1();
                const ZeroVector3 vAlong = Normalize((bSecond ? pEdge->GetV1() : pEdge->GetV2()) - vCorner);
                const ZeroVector3 vNormal = pEdge->GetNormal(), vPlace = vCorner + vNormal * 0.5f + vAlong * 0.5f;
                CAICellmap::TPosCode eCode = CAICellmap::POS_NOORDER;
                CAICellEdge *pNear = nullptr;
                bool bHigh = false;
                if (CAICellmap::Get().GetEdgeDataNearPoint(vPlace, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pNear, &eCode,
                            &bHigh, nullptr) && eCode == CAICellmap::POS_CORNER && pNear == pEdge && bHigh == bSecond)
                    // which way he goes along the wall to its end, he facing it
                    corners.push_back({pEdge, vCorner, vPlace, (vAlong.x * vNormal.z - vAlong.z * vNormal.x) > 0.0f,
                            Distance(vPlace, vFrom)});
            }
        }
    }
    std::stable_sort(corners.begin(), corners.end(), [](const Corner &a, const Corner &b) { return a.fAway < b.fAway; });
    return corners;
}

// Fire round a left and a right corner, and back: the standing man steps out in one animation, the kneeling one goes back behind
// the wall in one, both those of their side. The machine gunner is the one who stands there, 1.3 m from the corner.
void Corners(CAITeam *pTeam) {
    CNetCommands &kSend = CNetCommands::Get();
    CAISoldier *const pLeader = pTeam->GetLeader();
    const ZeroVector3 vHome = pLeader->GetFeetPos();
    const std::vector<Corner> corners = FindCorners(pTeam);
    for (const bool bRight : {false, true}) {
        const auto k = std::find_if(corners.begin(), corners.end(), [&](const Corner &c) { return c.bRight == bRight; });
        CHECK(k != corners.end());
        if (k == corners.end())
            continue;
        const ZeroVector3 vNormal = k->pEdge->GetNormal();
        CHECK(Tell(pTeam, k->vPlace));
        CHECK(Until(900, [&] { return Distance(pLeader->GetFeetPos(), k->vPlace) < 0.3f; }));
        Until(120, [] { return false; });
        CAISoldier *const pStands = pTeam->FindSoldierByFormationPos(2), *const pKneels = pTeam->FindSoldierByFormationPos(3);
        CHECK(pStands && pKneels);
        if (!pStands || !pKneels)
            continue;
        const auto Plays = [](CAISoldier *pMan, CAnimation *pAnim) {
            const auto *const pNow = pMan->_pSoldier->_pAnim;
            return pNow->_Mode == CHuman::MODE_CUSTOM && pNow->_pAnim == pAnim;
        };
        const auto Behind = [&](CAISoldier *pMan) {
            return (pMan->GetFeetPos() - k->vCorner).Dot(Normalize(k->vPlace - vNormal * 0.5f - k->vCorner));
        };
        MFireOrder kFire{};
        kFire._Type = MFireOrder::POINT_FIRE_MFTYP;
        kFire._SectorsUsage = MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO;
        kFire._TeamHandle = pTeam->FindHandle();
        kFire._BuddyTeam = BUDDY_TEAM_NONE;
        for (MFireOrderSoldierInfo &kInfo : kFire._SoldierInfo)
            kInfo = {nullptr, ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(1.0f, 0.0f, 0.0f), 1.0f};
        kFire._SoldierInfo[0] = {pLeader->_pCore, pLeader->GetFeetPos() + ZeroVector3(0.0f, 1.2f, 0.0f), -vNormal,
                CRulesManager::Get().FIRING_SECTORDOT};
        kSend.SendFirePoint(kFire);
        CHECK(Until(120, [&] { return Plays(pStands, CSoldier::s_CornerFire[bRight ? 3 : 2]); }));
        Until(90, [] { return false; });
        const float fOut = Behind(pKneels), fStands = Behind(pStands);
        CHECK(fOut < 0.1f && fStands < 0.2f && pStands->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE);
        int lines = 0;
        for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
            if (CAISoldierFireAction *const pFire = kAction._pAction ? kAction._pAction->GetSoldierFirePtr() : nullptr;
                    pFire && !pFire->_bFinished && pFire->IsCorner()) {
                // The line on which he looks for a place goes through the place he has
                CHECK(Distance((pFire->_CoverLineA + pFire->_CoverLineB) * 0.5f, pFire->_Data._InitialPos) < 0.01f);
                lines++;
            }
        CHECK(lines == 2);
        kSend.SendCancel(pTeam->_Label, BUDDY_TEAM_NONE, nullptr);
        CHECK(Until(120, [&] { return Plays(pKneels, CSoldier::s_CornerRecover[bRight][0]); }));
        Until(90, [] { return false; });
        std::printf("a corner to the %s: the kneeling man %.2f m past it, then %.2f m behind it\n", bRight ? "right" : "left",
                double(-fOut), double(Behind(pKneels)));
        CHECK(Behind(pKneels) > fOut + 0.2f);
        Free(pTeam);
    }
    CHECK(Tell(pTeam, vHome) && Until(900, [&] { return Distance(pLeader->GetFeetPos(), vHome) < 2.5f; }));
    Until(150, [] { return false; });
}

// What a player does in a fight, by the messages of the buttons
void Fights(CAITeam *pTeam) {
    CNetCommands &kSend = CNetCommands::Get();
    CAISoldier *const pLeader = pTeam->GetLeader();
    const ZeroVector3 vEye = pLeader->GetWorldPos() + ZeroVector3(0.0f, 0.6f, 0.0f);
    const ZeroVector3 vWay = Normalize(PlaceNear(pTeam, 9.0f) - pLeader->GetFeetPos());
    const auto Seen = [](const char *pName, int frames) {
        const bool bSeen = Until(frames, [&] { return Doing(pName); });
        std::printf("%s: %s\n", pName, bSeen ? "under way" : "not seen");
        CHECK(bSeen);
        Until(90, [] { return false; });
    };
    kSend.SendTeamReorient(pTeam->_Label, vWay);
    Seen("CAITeamTurnAction", 60);
    MFireOrder kFire;
    kFire._Type = MFireOrder::POINT_FIRE_MFTYP;
    kFire._SectorsUsage = MFireOrder::SECTORS_USAGE_DOWNRANGE_TWO;
    kFire._TeamHandle = pTeam->FindHandle();
    kFire._BuddyTeam = BUDDY_TEAM_NONE;
    kFire._pCore = kFire._pIndividualCore = nullptr;
    kFire._bTeamSplit = false;
    for (MFireOrderSoldierInfo &kInfo : kFire._SoldierInfo)
        kInfo = {nullptr, ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(1.0f, 0.0f, 0.0f), 1.0f};
    kFire._SoldierInfo[0] = {pLeader->_pCore, vEye, vWay, CRulesManager::Get().FIRING_SECTORDOT};
    kSend.SendFirePoint(kFire);
    Seen("CAITeamFireAction", 60);
    kFire._Type = MFireOrder::SUPPRESS_FIRE_MFTYP;
    kSend.SendFirePoint(kFire);
    Seen("CAITeamFireAction", 60);
    Free(pTeam);
    CNudgeInfo kNudge;
    kNudge._Team = pTeam->_Label;
    kNudge._Role = pLeader->_Role;
    kSend.SendGrenade(kNudge, vEye, false, vWay, vEye + 15.0f * vWay, {}, GRENADE_SMOKE);
    Seen("CAISoldierGrenadeAction", 60);
    Free(pTeam);
    kSend.SendSoldierPrecisionFire(MSoldierPrecisionFire::ENTER, pLeader, vEye, vWay, 0.999f, 1.0f);
    Until(60, [] { return false; });
    kSend.SendSoldierPrecisionFire(MSoldierPrecisionFire::FIRE, pLeader, vEye, vWay, 0.999f, 1.0f);
    Until(60, [] { return false; });
    kSend.SendSoldierPrecisionFire(MSoldierPrecisionFire::CANCEL, pLeader, vEye, vWay, 0.999f, 1.0f);
    Free(pTeam);
    kSend.SendTeamReload(pTeam->_Label);
    Seen("CAITeamReloadAction", 60);
    kSend.SendTakeCover(pTeam->_Label, BUDDY_TEAM_NONE);
    Seen("CAITeamTakeCoverAction", 60);
    Free(pTeam);
}

bool WaitsForCover(CAISoldier *pMan) {
    const CAnimation *const pIdle = pMan->_pSoldier->_CustomIdle;
    return pIdle && (pIdle->_NameCRC == CRC("sld1_knlCov_idle") || pIdle->_NameCRC == CRC("sld1_stdCov_idle")) &&
            !pMan->_pSoldier->IsCustomIdle();
}

void Revive(CAISoldier *pMan) {
    char line[24];
    std::snprintf(line, sizeof line, "revive #%08x", static_cast<unsigned>(pMan->_pCore->_cCoreName.crc));
    std::printf("    %s\n", debug_commands::Run(line).c_str());
}

// The team is sent some metres away: does this man go too?
bool Follows(CAITeam *pTeam, CAISoldier *pMan) {
    const ZeroVector3 vFrom = pMan->GetFeetPos();
    const bool bTaken = Tell(pTeam, PlaceNear(pTeam, 9.0f));
    const bool bGone = Until(900, [&] { return Distance(pMan->GetFeetPos(), vFrom) > 3.0f; });
    std::printf("    order taken %d, he went %.1f m\n", bTaken, double(Distance(pMan->GetFeetPos(), vFrom)));
    return bTaken && bGone;
}

// A grenade is over before a man who still reloads gets into the pose he takes for it: he gets up again and follows orders,
// also when he is hit or falls in between, or a save is made then (LoadSaves goes on with it).
void GrenadeCover(CAITeam *pTeam) {
    enum { PLAIN, HIT, SAVED, FALLS, NOT_BUSY };
    const bool bNoDamage = std::exchange(g_bNoUSDamage, true);
    // One of them lies there since Orders
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next)
        if (CAISoldier *const pMan = pNode->info->GetAISoldier(); pMan && pMan->_bPlayable && pMan->IsOut())
            Revive(pMan);
    Until(150, [] { return false; });
    const auto Gather = [&] {  // some come from far
        Until(900, [&] {
            bool bStand = true;
            for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
                if (CAISoldier *const pSoldier = n->info->GetAISoldier())
                    bStand = bStand && pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE && !pSoldier->_bMoving;
            return bStand;
        });
    };
    for (const int kind : {PLAIN, HIT, SAVED, FALLS, NOT_BUSY}) {
        static const char *const kNames[] = {"", ", hit", ", saved", ", he falls", ", not busy"};
        std::printf("grenade cover%s\n", kNames[kind]);
        Free(pTeam);
        CAISoldier *const pMan = pTeam->GetLeader();
        CSoldier *const pBody = pMan->_pSoldier->GetSoldier();
        float duration = 0.0f;
        for (int i = 0; kind != NOT_BUSY && i < 3; i++)
            CHECK(pBody->TriggerAnimation(TRIGGER_RELOAD, duration));
        Frame();
        CProjectileManager &kProjectiles = CProjectileManager::Get();
        CProjectile *const pGrenade = kProjectiles.GrabProjectile(nullptr, pMan->GetFeetPos() + Normalize(PlaceNear(pTeam, 6.0f) - pMan->GetFeetPos()) * 6.0f,
                CProjectile::PR_HANDGRENADE, CRC(), 0);
        pGrenade->_fDetonation = 1.0f;
        pGrenade->Release();
        CHECK(Until(60, [&] { return kind == NOT_BUSY ? pBody->IsCustomIdle() : WaitsForCover(pMan); }));
        if (kind == HIT) {
            g_bNoUSDamage = false;
            pBody->PlayDamage();
            g_bNoUSDamage = true;
        } else if (kind == SAVED) {
            g_Moment = "a grenade cover that waits";
            Frame();
            CHECK(!g_Saves.empty() && WaitsForCover(pMan));
            g_Saves.back().bGrenade = true;
        } else if (kind == FALLS) {
            g_bNoUSDamage = false;
            pMan->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_SCORE_TYPE(7));
            // Not for long, and without a save: the mission is lost without him
            g_bOwnPlace = true;
            CHECK(Until(60, [&] { return pMan->IsOut(); }));
            g_bNoUSDamage = true;
            Until(150, [] { return false; });
            CHECK(!WaitsForCover(pMan));
            Revive(pMan);
            g_bOwnPlace = false;
        }
        Until(400, [] { return false; });
        const bool bUp = !WaitsForCover(pMan) && !pBody->IsCustomIdle() && Follows(pTeam, pMan);
        CHECK(bUp);
        if (!bUp)
            break;  // no use for anything else
        Gather();
    }
    g_bNoUSDamage = bNoDamage;
}

// Out by the pause menu, in by the main menu's Continue
void LoadSaves() {
    g_bNoUSDamage = true;  // some were made beside a live grenade
    for (const Kept &kSave : g_Saves) {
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
        CHECK(Reach(NETSTATE_PLAYMENU, gamepad::A, 1));
        Frames(30);
        std::filesystem::copy(kSave.folder, g_User,
                std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing);
        std::filesystem::remove_all(kSave.folder);
        Press(gamepad::A, 0);
        for (int i = 0; i < 2000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++) {
            driver::Frame(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? static_cast<int>(gamepad::A) : -1);
        }
        CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
        const std::multiset<std::string> all = UnderWay();
        std::string wrong;
        std::set<std::string> names(all.begin(), all.end());
        names.insert(kSave.all.begin(), kSave.all.end());
        for (const std::string &name : names) {
            const size_t few = std::min(kSave.all.count(name), kSave.next.count(name));
            const size_t many = std::max(kSave.all.count(name), kSave.next.count(name));
            if (all.count(name) < few || all.count(name) > many)
                wrong += " " + name + ": " + std::to_string(all.count(name)) + ", not " + std::to_string(few) + " to " + std::to_string(many) + ";";
        }
        if (!wrong.empty()) {
            failures++;
            std::printf("save with %s: other actions are under way after loading:%s\n", kSave.what.c_str(), wrong.c_str());
        }
        CHECK(!kSave.bGrenade || (g_HUD->GetTeam() && WaitsForCover(g_HUD->GetTeam()->GetLeader())));
        for (int i = 0; i < 250; i++)
            driver::Frame();
        if (CAITeam *const pTeam = kSave.bGrenade ? g_HUD->GetTeam() : nullptr) {
            std::printf("grenade cover, loaded\n");
            g_bOwnPlace = true;  // no more saves
            CHECK(Follows(pTeam, pTeam->GetLeader()));
            g_bOwnPlace = false;
        }
    }
    std::printf("%zu saves with %zu kinds of actions loaded\n", g_Saves.size(), g_Kinds.size());
}

// The calls for a line of voice that reach the voice manager
class VoiceListener {
public:
    VoiceListener() : _zID(ZeroID::Create()) {
        _MVOMacroEvent.Init(*this);
        CAIVOManager::Get().GetMsgGroup().Attach(_zID, false);
    }
    ~VoiceListener() { CAIVOManager::Get().GetMsgGroup().Detach(_zID); }
    ZeroMsgHandlerResult HandleMsg(MVOMacroEvent &Msg) {
        heard.push_back(Msg._Type);
        return PROCESSED_MSGRES;
    }
    ZeroID GetID() { return _zID; }

    ZeroID _zID;
    ZeroMsgHandler<VoiceListener, MVOMacroEvent> _MVOMacroEvent;
    std::vector<TVOMacroEventType> heard;
};

// A move called off is said at once, not a step later: the action's killer silences the speaker right after it
void MoveCalledOff(CAITeam *pTeam) {
    CAIManager::ActionData kData;
    kData.Target = pTeam->GetLeader()->GetFeetPos();
    kData.pEdge = EdgeAt(kData.Target);
    CAITeamMoveFormationActionSetup kSetup(*pTeam, &kData, CAIFormationManager::FILE_LEADERMIDDLE, false, false, false, nullptr,
            true, false, false, false, nullptr, false, nullptr, false, true, false, 0.0f, true, false, IDLE_NONE, false, false);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAITeamMoveFormationAction>("CAITeamMoveFormationAction", kSetup, kHandle);
    CHECK(pAction);
    if (!pAction)
        return;
    VoiceListener kListener;
    CHECK(pAction->End(AER_ABORTED));
    CHECK(std::count(kListener.heard.begin(), kListener.heard.end(), VOMACROEVENT_CANCELMOVE) == 1);
}

// Taking care of himself, a man counts as doing that only once he is in cover (or if he only answers those he has in the open).
// Else his own way there would be the end of it: a man's walk begins with breaking that off.
void OwnCover(CAITeam *pTeam) {
    using Action = CAISoldierSelfPreservationAction;
    CAISoldier *const pMan = pTeam->GetLeader();
    for (const bool bOpenOnly : {false, true}) {
        for (const Action::TState eState : {Action::STATE_INIT, Action::STATE_TAKECOVER, Action::STATE_TAKINGCOVER, Action::STATE_GETLOS,
                     Action::STATE_BEGINFIRE, Action::STATE_FIRING, Action::STATE_RUNNINGAWAY}) {
            const bool bCounts = bOpenOnly || eState > Action::STATE_TAKINGCOVER;
            CAISoldierSelfPreservationActionSetup kSetup(pMan, bOpenOnly, false, true, nullptr, false);
            CAIActionHandle kHandle;
            Action *const pOwn = Make<Action>("CAISoldierSelfPreservationAction", kSetup, kHandle);
            CHECK(pOwn);
            if (!pOwn)
                return;
            pMan->QueueAction(kHandle, AQT_DEFAULT, nullptr, false);
            pOwn->_State = eState;
            CHECK(pMan->IsSelfPreserving() == bCounts);
            pOwn->_State = Action::STATE_INIT;
            pOwn->End(AER_ABORTED);
            Free(pTeam);
        }
    }
}

// A team on its way into cover doesn't let itself be called away
void TeamCover(CAITeam *pTeam) {
    CAITeamTakeCoverActionSetup kSetup(pTeam, false, nullptr, false);
    CAIActionHandle kHandle;
    auto *const pAction = Make<CAITeamTakeCoverAction>("CAITeamTakeCoverAction", kSetup, kHandle);
    CHECK(pAction && pAction->_bAtomic);
    if (pAction && !pAction->_bFinished)
        pAction->End(AER_ABORTED);
}

// Aiming steeply down he bends over, and his weapon and head go up again by 35 degrees, straight ahead of him
void AimDown(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    CAIScanner &kScanner = pMan->_Scanner;
    const ZeroVector3 vFront = pMan->GetStopFacing();
    const TIdlePosture eIdle = pMan->_pSoldier->_IdleReq;
    for (const float fDown : {0.7f, 1.0f, 1.3f}) {
        ZeroVector3 v(vFront.x * std::cos(fDown), -std::sin(fDown), vFront.z * std::cos(fDown));
        kScanner.Scan(&v, false, false, false, false, true);
        CHECK(pMan->_pSoldier->_IdleReq == IDLE_WND);
        const float fUp = 0.60539818f - fDown;
        const ZeroVector3 vExpected(vFront.x * std::cos(fUp), std::sin(fUp), vFront.z * std::cos(fUp));
        CHECK((kScanner._CurVisualScanVector - vExpected).GetLength() < 0.001f);
    }
    ZeroVector3 v = vFront;
    kScanner.Scan(&v, false, false, false, false, true);
    CHECK(pMan->_pSoldier->_IdleReq == IDLE_STD_SIGHT);
    pMan->_pSoldier->SetIdlePosture(eIdle);
}

// What the movement cursor's place is seen from is a man's head as it is drawn, not where he leans to shoot or to look
void CursorSight(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    const ZeroVector3 vShift = pMan->_TargetShift, vFront = pMan->GetStopFacing(), vFeet = pMan->GetFeetPos();
    const ZeroVector3 vPlace(vFeet.x + vFront.x * 0.5f, vFeet.y + 1.5f, vFeet.z + vFront.z * 0.5f);
    CHECK(MovementCursor().IsVisbleFrom(pMan, vPlace));
    pMan->_TargetShift = ZeroVector3(0.0f, -10.0f, 0.0f);
    CHECK(!CursorUtil::IsLineFree(pMan->GetEyePos(true, false), vPlace));
    CHECK(MovementCursor().IsVisbleFrom(pMan, vPlace));
    pMan->_TargetShift = vShift;
}

// Every kind of action reads as many bits as it writes, in both passes, and writes the same again
void SaveFields(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    int kinds = 0;
    for (auto *n = CAIResourceManager::Get()._ActionFactories.Minimum(); n; n = n->Next(), kinds++) {
        CAIAction *const pSaved = n->info(), *const pLoaded = n->info();
        pSaved->_pCore = pMan->_pCore;
        pSaved->_TeamHandle = pTeam->FindHandle();
        if (auto *pFire = dynamic_cast<CAISoldierSmartFireAction *>(pSaved)) {
            pFire->_Data._pCore = pMan->_pCore;
            pFire->_Data._TeamHandle = pTeam->FindHandle();
        }
        CBitStream kFirst(20000), kSecond(20000);
        std::memset(kFirst.GetBuffer(), 0, 20000);
        std::memset(kSecond.GetBuffer(), 0, 20000);
        pSaved->LoadSave(&kFirst, LSP_LINK_SAVE);
        const uint32_t links = kFirst.TellBit();
        pSaved->LoadSave(&kFirst, LSP_SAVE);
        const uint32_t all = kFirst.TellBit();
        kFirst.SeekBit(0);
        pLoaded->LoadSave(&kFirst, LSP_LINK_LOAD);
        const uint32_t linksRead = kFirst.TellBit();
        pLoaded->LoadSave(&kFirst, LSP_LOAD);
        const uint32_t allRead = kFirst.TellBit();
        pLoaded->LoadSave(&kSecond, LSP_LINK_SAVE);
        pLoaded->LoadSave(&kSecond, LSP_SAVE);
        const bool bSame = kSecond.TellBit() == all && !std::memcmp(kFirst.GetBuffer(), kSecond.GetBuffer(), 20000);
        // Without its object, which the start of the action refuses, this one writes nothing but reads a number, as in the original
        const bool bNoObject = !std::strcmp(pSaved->GetDebugName(), "CAISoldierActivateObject");
        CHECK(bNoObject ? all + 32 == allRead : links == linksRead && all == allRead && bSame);
        if (links != linksRead || all != allRead || !bSame)
            std::printf("%s: %u and %u bits written, %u and %u read, %s\n", pSaved->GetDebugName(), links, all - links, linksRead,
                    allRead - linksRead, bSame ? "the same again" : "not the same again");
        delete pSaved;
        delete pLoaded;
    }
    std::printf("%d kinds of actions written and read\n", kinds);
    CHECK(kinds > 50);
}

// The viewed team takes new orders as soon as its man has arrived, whatever else he has to do
void ArrivedEarly(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    CHECK(Tell(pTeam, PlaceNear(pTeam, 6.0f)));
    CAITeamMoveFormationAction *pMove = nullptr;
    CHECK(Until(120, [&] {
        for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
            if (auto *const p = dynamic_cast<CAITeamMoveFormationAction *>(kAction._pAction);
                    p && !p->_bFinished && p->_State == CAITeamMoveFormationAction::RUNNING && p->_Dependencies.GetCount() > 1)
                pMove = p;
        return pMove != nullptr;
    }));
    if (!pMove)
        return;
    pMove->Process(0.0f);
    CHECK(!pMove->_bEarlyFinish);  // he is still on his way
    for (int i = AQT_FIRSTMOVE; i <= AQT_LASTMOVE; i++)
        for (auto *n = pMan->_ActionQueues[i].GetFirst(); n; n = n->next)
            if (CAIAction *const pAction = n->info.GetPtr(); pAction && !pAction->_bFinished)
                pAction->End(AER_COMPLETED);
    CAISoldierSelfPreservationActionSetup kSetup(pMan, true, false, true, nullptr, false);
    CAIActionHandle kHandle;
    CHECK(Make<CAISoldierSelfPreservationAction>("CAISoldierSelfPreservationAction", kSetup, kHandle));
    pMan->_ActionQueues[AQT_FIRSTFIRE].Append(kHandle);
    CHECK(!pMan->IsFinished(nullptr, AQT_DEFAULT) && pMove->_Dependencies.GetCount() > 0);
    pMove->Process(0.0f);
    CHECK(pMove->_bEarlyFinish);
}

// In which order the men of a team go to where they see their targets: each behind the last one in his line of fire, whoever has
// nobody there behind the first
void LineOrder(CAITeam *pTeam) {
    std::vector<CAISoldier *> kMen;
    for (auto *n = pTeam->_Soldiers.first; n; n = n->next)
        if (CAISoldier *const pSoldier = n->info->GetAISoldier())
            kMen.push_back(pSoldier);
    struct Man {
        float x, z;              // where he stands
        float tx, ty, tz;        // where he aims
    };
    const auto Order = [&](const std::vector<Man> &kPlaces) {
        ZeroVector3 kTargets[5];
        CFireSectorCone kSectors[5];
        ZeroList<CCore *> kSkip;
        for (size_t i = 0; i < kMen.size(); i++) {
            const Man &kMan = kPlaces[i];
            const int iPos = kMen[i]->_FormationPos;
            kMen[i]->_pCore->GetHumanScript()->SetPosition(ZeroVector3(kMan.x, kMen[i]->GetFeetPos().y, kMan.z), 0.0f, IDLE_STD);
            kMen[i]->UpdateCaches(true);
            kTargets[iPos] = ZeroVector3(kMan.tx, kMan.ty, kMan.tz);
            kSectors[iPos]._bActive = true;
            kSectors[iPos]._CenterV = Normalize(kTargets[iPos] - kMen[i]->GetWorldPos());
        }
        CAIManager::ActionData kData;
        CAITeamGetLOSActionSetup kSetup(*pTeam, &kData, kTargets, kSectors, kSkip, false, nullptr, false, nullptr, false, false,
                false, false, false, false, false);
        CAIActionHandle kHandle;
        std::string kOrder;
        if (auto *const pAction = Make<CAITeamGetLOSAction>("CAITeamGetLOSAction", kSetup, kHandle)) {
            pAction->Begin();
            for (auto *n = pAction->_GetLOSActions.GetFirst(); n; n = n->next)
                if (CAIAction *const pOne = n->info.GetPtr())
                    kOrder += char('0' + (std::find(kMen.begin(), kMen.end(), pOne->GetActor()) - kMen.begin()));
            pAction->End(AER_ABORTED);
        }
        pTeam->KillActions(true, nullptr, false, false, AER_ABORTED);
        std::printf("line order: %s\n", kOrder.c_str());
        return kOrder;
    };
    CHECK(kMen.size() == 4);
    if (kMen.size() != 4)
        return;
    std::vector<ZeroVector3> kFeet;
    for (CAISoldier *pMan : kMen)
        kFeet.push_back(pMan->GetFeetPos());
    // As they stood in the original in step 1304 of this mission (seed 1), and what it made of it
    CHECK(Order({{-145.676712f, 209.804214f, -146.679581f, 0.703963459f, 199.857544f},
                  {-142.871796f, 210.168533f, -143.537079f, 0.56822753f, 205.905869f},
                  {-144.274277f, 209.986359f, -145.531357f, 0.702446759f, 200.068573f},
                  {-145.858856f, 211.20665f, -146.803497f, 1.96530807f, 201.252563f}}) == "0321");
    // Side by side, the third right behind the second
    const float x = -145.0f, z = 210.0f;
    CHECK(Order({{x, z, x, 1.0f, z - 20.0f}, {x + 3.0f, z, x + 3.0f, 1.0f, z - 20.0f}, {x + 3.0f, z + 2.0f, x + 3.0f, 1.0f, z - 20.0f},
                  {x + 6.0f, z, x + 6.0f, 1.0f, z - 20.0f}}) == "0312");
    for (size_t i = 0; i < kMen.size(); i++)
        kMen[i]->_pCore->GetHumanScript()->SetPosition(kFeet[i], 0.0f, IDLE_STD);
}

// During a cinematic a fallen man gets a kill camera only if that cinematic is one
void KillCam(CAITeam *) {
    CCinematicManager &kCinematics = CCinematicManager::Get();
    CKillCam &kCam = *kCinematics._KillCam;
    const bool bMode = kCinematics._bCineractiveMode, bOpfor = kCam._bOpforKillcam;
    std::vector<CAISoldier *> men;
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next)
        if (CAISoldier *const pMan = pNode->info->GetAISoldier(); pMan && !pMan->_bPlayable && !pMan->IsOut() &&
                !pMan->_pSoldier->_bIsInvincible && !pMan->_pVehicle && !pMan->_pSoldier->IsEnteringVehicle() &&
                !pMan->_pSoldier->IsExitingVehicle())
            men.push_back(pMan);
    std::printf("%d men for the kill camera\n", static_cast<int>(men.size()));
    CHECK(men.size() >= 3 && !kCinematics.IsKillCamPlayingOrAboutToPlay());
    if (men.size() < 3)
        return;
    kCam._bOpforKillcam = true;
    const auto Pairs = [&](CAISoldier *pMan, bool bCinematic) {
        kCinematics._bCineractiveMode = bCinematic;
        pMan->SetDamageState(DMG_DEAD, nullptr, false, DAMAGE_ST_UNKNOWN);
        CHECK(pMan->_pSoldier->_DmgState == DMG_DEAD);
        return kCam._pPairsToAdd.GetCount();
    };
    CHECK(Pairs(men[0], true) == 0);
    CHECK(Pairs(men[1], false) == 1);
    CHECK(Pairs(men[2], true) == 2);
    for (auto *n = kCam._pPairsToAdd.GetFirst(); n; n = n->next)
        delete n->info;
    kCam._pPairsToAdd.RemoveAll();
    kCam._bOpforKillcam = bOpfor;
    kCinematics._bCineractiveMode = bMode;
}

// Two men of one group look for cover from the same enemy: not where the other is going already
void SameCover(CAITeam *pTeam) {
    const ZeroVector3 vEnemy = pTeam->GetLeader()->GetEyePos(false, false);
    int found = 0, other = 0;
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode && found < 6; pNode = pNode->next) {
        CAISoldier *const pMan = pNode->info->GetAISoldier();
        CGroupMemberScript *const pScript = pMan && !pMan->IsOut() ? pNode->info->GetGroupMemberScript() : nullptr;
        auto *const pMember = dynamic_cast<CMemberSoldier *>(pScript);
        CGroup *const pGroup = pMember ? pMember->GetGroup() : nullptr;
        if (!pGroup)
            continue;
        CCore *pMate = nullptr;
        for (auto *n = pGroup->GetMemberList().GetFirst(); n; n = n->next)
            if (n->info != pNode->info && n->info->_pActor && !n->info->_pActor->IsOut())
                pMate = n->info;
        if (!pMate)
            continue;
        const auto Goal = [&](ZeroVector3 &vGoal) {
            const bool bFound = pMember->SeekCoverFromPosition(vEnemy, SEARCH_NEUTRAL, false, false, false, false);
            for (auto *n = pGroup->_Blackboard._messageList.GetFirst(); n; n = n->next)
                if (n->info._messageType == CGroupMessage::GM_MOVING && n->info._pSender == pNode->info)
                    vGoal = n->info._vTargetPosition;
            return bFound;
        };
        ZeroVector3 vFirst, vSecond;
        if (!Goal(vFirst))
            continue;
        found++;
        pGroup->_Blackboard.ReportMovement(pMate, vFirst);
        if (Goal(vSecond)) {
            other++;
            CHECK(vSecond.DistanceXZ(vFirst) > 0.85f);
        }
        pGroup->_Blackboard.RemoveMessages(CGroupMessage::GM_MOVING, pMate);
        pMan->KillActions(true, nullptr, false, false, AER_ABORTED);
    }
    std::printf("%d men found cover, %d of them again when a mate went there\n", found, other);
    CHECK(other > 0);
}

// A man with a rocket launcher in a group of the kind "MP": he has no order to engage and none to search
void RocketGunner(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    CMemberMP *const pMember = new CMemberMP;
    pMember->_pActor = pMan;
    CGroupOrder &kOrder = pMan->_pCore->_currentOrder;
    const CGroupOrder kBefore = kOrder;
    kOrder._cAdvance = kOrder._cEngage = kOrder._cSearch = kOrder._cIdle = CRC("Normal");
    CWeapon *const pWeapon = pMan->_pSoldier->_pCurrentWeapon;
    auto *const pParams = pWeapon->_pParams;
    auto kRocket = *pParams;
    kRocket.bulletType = AMMO_NONE;
    const CGroupOrder kRifle = pMember->GetCurrentOrder();
    pWeapon->_pParams = &kRocket;
    const CGroupOrder kLauncher = pMember->GetCurrentOrder();
    pWeapon->_pParams = pParams;
    kOrder = kBefore;
    pMember->_pActor = nullptr;
    CHECK(kRifle._cAdvance == CRC() && kRifle._cIdle == CRC());
    CHECK(kRifle._cEngage == CRC("Normal") && kRifle._cSearch == CRC("Normal"));
    CHECK(kLauncher._cEngage == CRC() && kLauncher._cSearch == CRC());
}

// The keys that choose who goes to the movement cursor: a man's own key means his whole team again
void MoveTeamKeys(CAITeam *pTeam) {
    HUDStateTeamMovementCursor &kCursor = g_HUDStateMachine->_HUDStateTeamMovementCursor;
    const auto Press = [](const char *szWho) { InputActionSelectTeamForMove(0, 0, 0, CRC(szWho), false, 1.0f); };
    CCore *&pOnPad = CHUDDPad::Get()._Individuals[1]._pCore;
    CCore *const pBefore = pOnPad;
    pOnPad = pTeam->GetLeader()->_pCore;
    Press("BuddyTeam2");
    CHECK(kCursor._BuddyTeamSel == BUDDY_TEAM_1);
    kCursor._TeamSel = CAITeamHandle();
    Press("OF_B");
    CHECK(kCursor._BuddyTeamSel == BUDDY_TEAM_NONE && kCursor._TeamSel.GetAITeam() == pTeam->GetRoot());
    pOnPad = pBefore;
    Press("BuddyTeam1");
    CHECK(kCursor._BuddyTeamSel == BUDDY_TEAM_0);
    Press("CURRENT");
    CHECK(kCursor._BuddyTeamSel == BUDDY_TEAM_NONE && kCursor._TeamSel.GetAITeam() == pTeam->GetRoot());
}

// A hand grenade that goes off lying on the ground counts as one near a group's man; a rocket's explosion in the ground
// doesn't (the line to his head starts half a metre higher only for grenades and air strikes).
void GroundGrenade(CAITeam *pTeam) {
    CAISoldier *const pMan = pTeam->GetLeader();
    CGroupDefinition kGroup;
    kGroup._coreList.Append(pMan->_pCore);
    const ZeroVector3 vFeet = pMan->GetFeetPos();
    for (const CExplosion::TYPE eType : {CExplosion::TYPE_M67GRENADE, CExplosion::TYPE_AIRSTRIKE, CExplosion::TYPE_RPGGRENADE}) {
        auto *pItem = new CExplosionTrigger::ListenerItem;
        pItem->_vPos = {vFeet.x + 1.0f, vFeet.y - 0.2f, vFeet.z};
        pItem->_fRadiusSq = 25.0f;
        pItem->_fTime = 1.0f;
        pItem->_nType = eType;
        pItem->_pOwner = nullptr;
        CExplosionTrigger::Cleanup();
        CExplosionTrigger::AddExplosion(pItem);
        CExplosionTrigger kNearGroup(&kGroup, 5.0f, eType, static_cast<CCore *>(nullptr));
        CExplosionTrigger kNearMan(pMan->_pCore, 5.0f, eType, static_cast<CCore *>(nullptr));
        const bool bGroup = kNearGroup.Update(0.0f), bMan = kNearMan.Update(0.0f);
        std::printf("explosion of kind %d in the ground: near the group %d, near the man %d\n", int(eType), bGroup, bMan);
        CHECK(bGroup == bMan);
        CHECK(bGroup == (eType != CExplosion::TYPE_RPGGRENADE));
    }
    CExplosionTrigger::Cleanup();
}

// A row of kills that broke off lasts up to the kill after the break, the last one up to its own last kill
void KillStreak(CAITeam *) {
    ZeroList<CScoreAction *> &kActions = CScoreManager::Get()._scoreActionList;
    const auto Counts = [&](std::initializer_list<float> times) {
        CScoreTarget kShooter(CRC("KillStreakTest")), kOther(CRC("KillStreakTestOther"));
        kShooter.ClearFeatData();
        std::vector<std::unique_ptr<CScoreAction>> kills;
        for (float fTime : times) {
            kills.push_back(std::make_unique<CScoreAction>(CScoreAction::KILL, &kShooter, &kOther));
            kills.back()->_fTime = fTime;
            kActions.Append(kills.back().get());
        }
        CKillStreakFeat kFeat;
        kFeat.SetFeatIndex(CFeat::FEAT_KILLSTREAK_2);
        kFeat.SetMinStreakTime(120.0f);
        kFeat.SetMaxStreakTime(240.0f);
        kFeat.SetMaxDownTime(30.0f);
        kFeat.SearchForFeat(&kShooter);
        for (const auto &kill : kills)
            kActions.Remove(kill.get());
        return kShooter.GetFeatCount(static_cast<unsigned char>(CFeat::FEAT_KILLSTREAK_2));
    };
    CHECK(Counts({0.0f, 25.0f, 50.0f, 75.0f, 100.0f, 125.0f}) == 1);
    CHECK(Counts({0.0f, 25.0f, 50.0f, 75.0f, 100.0f}) == 0);
    CHECK(Counts({0.0f, 25.0f, 50.0f, 75.0f, 100.0f, 135.0f}) == 1);
    CHECK(Counts({0.0f, 25.0f, 50.0f, 75.0f, 100.0f, 125.0f, 300.0f}) == 0);
}

// A script that sends "the whole team" of a man to a vehicle means both halves of a split team
void WholeTeam(CAITeam *pTeam) {
    CRC cVehicle;
    for (auto *pNode = CSpawnManager::Get()._CoreList.first; pNode && cVehicle == CRC(); pNode = pNode->next) {
        CAIVehicle *const pVehicle = pNode->info->GetAIVehicle();
        if (pVehicle && !pVehicle->IsOut() && CVehicleScript::FindVehicleScriptByCRC(pNode->info->_cCoreName))
            cVehicle = pNode->info->_cCoreName;
    }
    CHECK(cVehicle != CRC());
    ZeroList<CCore *> kMen;
    pTeam->GetSoldiersDeep(kMen, false);
    const auto Sent = [&](CCore *pNamed) {
        CEnterExitBehavior kScript;
        kScript._cUnitName = pNamed->_cCoreName;
        kScript._cRide = cVehicle;
        std::strcpy(kScript._sLocator, "WHOLE_TEAM_ENTER");
        const uint32_t nBefore = CAIResourceManager::Get()._NextActionSerialID;
        kScript.MoveAndPlayCinematic();
        int n = 0;
        for (const auto &kAction : CAIResourceManager::Get()._AllocatedActions)
            n += kAction._ID >= nBefore && dynamic_cast<CAISoldierEnterExitVehicleAction *>(kAction._pAction);
        std::printf("whole team, %s: %d of %d men sent\n", pTeam->_bSplit ? "split" : "together", n, int(kMen.GetCount()));
        for (auto *pNode = kMen.first; pNode; pNode = pNode->next)
            pNode->info->GetAISoldier()->KillActions(true, nullptr, false, false, AER_ABORTED);
        return n;
    };
    if (cVehicle != CRC() && kMen.GetCount() > 2) {
        CHECK(Sent(kMen.first->info) == int(kMen.GetCount()));
        CHECK(pTeam->Split(false));
        for (auto *pNode = kMen.first; pNode; pNode = pNode->next)
            CHECK(Sent(pNode->info) == int(kMen.GetCount()));
        pTeam->Regroup();
    }
}

}  // namespace

int main(int argc, char **argv) {
    Install();
    const std::filesystem::path user = g_User = NewUserFolder();
    CHECK(Start(user, {}, false, argc > 1 ? argv[1] : "AC_artscenter.pak"));
    const uint32_t from = argc > 2 ? uint32_t(std::atoi(argv[2])) : 1700;
    Until(6000, [&] { return State() == NETSTATE_SINGLEPLAYERLOOP && frame::Count() >= from && g_HUD->GetTeam(); });
    CAITeam *const pTeam = g_HUD->GetTeam();
    CHECK(pTeam && pTeam->GetLeader());
    if (pTeam && pTeam->GetLeader()) {
        int n = 0;
        for (void (*const pTest)(CAITeam *) : {Corners, Doors, Stairs, Vehicles, Stack, Reform, Shuffle, Window, Prop,
                     WorldToScreen, Fights, Orders, MoveCalledOff, OwnCover, TeamCover, AimDown, CursorSight, SaveFields,
                     ArrivedEarly, KillCam, GrenadeCover, SameCover, RocketGunner, GroundGrenade, MoveTeamKeys, KillStreak, WholeTeam, LineOrder}) {
            if (argc > 3 && n++ != std::atoi(argv[3]))
                continue;  // one of them alone
            if (argc <= 3 && pTest == LineOrder)
                continue;  // needs all four men: th_action_tests_line_order
            Free(pTeam);
            pTest(pTeam);
        }
        LoadSaves();
    }
    End(failures, user);
}
