#include "game/point.h"
#include "game/rifle.h"
#include "game/dev_squad.h"
#include "game/ai.h"
#include "game/report.h"

#include <algorithm>
#include <cmath>

#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "interface/crc.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/cinematic.h"
#include "game/rules_manager.h"
#include "network/session.h"
#include "ui/shell.h"
#include "game/physics.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "game/movement_cursor.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "game/orator.h"
#include "game/pc_options.h"
#include "managers/random_manager.h"
#include "game/hud_cmd.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "script/script_manager.h"
#include "sound/sound_engine.h"

namespace fsw::game {

void CAITeam::AddSoldier(CAISoldier& s, bool asLeader) {
    soldiers.insert(soldiers.begin(), &s);
    if (asLeader) leader = &s;
    s.leader = asLeader;
    s.team = this;
    // ResetFormationPositions 0x24f9e0: each soldier's formation slot (+0xe0) = its role - 1
    for (CAISoldier* o : soldiers) o->slot = uint16_t(o->role - 1);
    side = s.side;
    // AssignThreats reads the registered members in this list order.
}

CAIManager* CAIManager::Get() {
    static CAIManager m;
    return &m;
}

static void TransferRadio(CAISoldier& from, CAISoldier& to);

namespace {
struct Binding {
    CAISoldier* actor = nullptr;
    CAITeam* team = nullptr;
    bool removed = false;
};
std::array<std::array<Binding, 4>, 3> roster;
}

const CAISoldier* RosterMember(int team, int rank) {
    if (team < 1 || team > 3 || rank < 1 || rank > 4) return nullptr;
    return roster[team - 1][rank - 1].actor;
}

bool RemovedFromRoster(const CAISoldier* member) {
    for (const auto& row : roster)
        for (const auto& entry : row)
            if (entry.removed && entry.actor == member) return true;
    return false;
}

bool RosterModified(int team) {
    if (team < 1 || team > 3) return false;
    for (const auto& entry : roster[team - 1])
        if (entry.removed) return true;
    return false;
}

// Prefer a free point in the leader's navigation cell.
static scene::Vec3 ReturnPoint(const CAISoldier& leader) {
    auto pos = leader.GetFeetPos();
    auto* map = CAICellmap::Get();
    auto* cell = map->GetCell(pos);
    for (scene::Vec3 offset : {scene::Vec3{1,0,0}, {-1,0,0}, {0,0,1}, {0,0,-1}}) {
        auto point = pos + offset;
        if (cell && map->GetCell(point) != cell) continue;
        bool free = true;
        for (auto* s : leader.team->soldiers)
            if (CAISoldier::CloseToPoint(point, s->GetFeetPos(), .6f)) free = false;
        if (free) return point;
    }
    return pos;
}

static void FocusAvailableTeam(int team) {
    auto* hud = CHUDCmd::Get();
    if (hud->GetCurrTeam() != team && hud->viewed) return;
    for (int i = 0; i < 3; ++i) {
        int index = (team - 1 + i) % 3 + 1;
        if (!coop::CanCommand(index)) continue;
        auto* t = CAIManager::Get()->GetTeamFromUI(index);
        if (!t || !t->leader || t->leader->IsDeadOrKnockedOut()) continue;
        if (hud->currTeam != index) hud->SwitchTeams(index, true);
        else {
            hud->SetViewedAISoldier(t->leader, false, true);
            hud->SetSelectedAISoldier(t->leader);
        }
        if (hud->state) hud->ChangeToInitialState();
        return;
    }
    hud->viewed = hud->selected = CHUDDesignatorManager::Get()->selected = nullptr;
    if (hud->state) hud->ChangeState(CHUDTeamState::GetInitialState());
}

static void ApplyRoster(CAIManager& ai, std::vector<CAISoldier*>& unteamed) {
    for (int team = 1; team <= 3; ++team) {
        auto& row = roster[team - 1];
        auto* t = ai.GetTeamFromUI(team);
        if (!t) continue;
        for (auto* s : t->soldiers) {
            if (!s->human || s->role < 1 || s->role > 4 || s->side) continue;
            if (std::any_of(row.begin(), row.end(), [s](const Binding& b) { return b.actor == s; })) continue;
            row[s->role - 1] = {s, t};
        }
        for (int rank = 4; rank >= 1; --rank) {
            auto& b = row[rank - 1];
            auto* s = b.actor;
            if (!s || b.team != t || s->team != t) continue;
            const bool include = squadSettings.Included(team, rank);
            if (b.removed && !include && (s->actorFlags & 2)) s->human->DeActivate();
            if (include == !b.removed) continue;
            auto& h = *s->human;
            if (h.dropping || (s->flags98 & 128) || !ai.KillTeamActions(t)) continue;
            if (!b.removed) {
                if (h.carried) {
                    h.carried->carrier = nullptr;
                    h.carried->Down();
                    h.carried = nullptr;
                }
                if (h.carrier) {
                    h.carrier->carried = nullptr;
                    h.carrier->SetIdlePosture(IDLE_STD);
                    h.carrier = nullptr;
                }
                ai.RemoveCasualty(*s);
                std::erase(t->soldiers, s);
                std::erase(unteamed, s);
                if (t->leader == s) t->leader = nullptr;
                s->leader = false;
                s->buddy = nullptr;
                s->squadDestination.reset();
                s->KillActions(false);
                if (s->IsDeadOrKnockedOut()) {
                    script::CScriptManager::Get()->SoldierRevived(s);
                    coop::ForEachView([&] { CHUDDPad::Get()->Healed(s); });
                    h.Revive();
                    h.GrabWeapon();
                }
                if (auto* voice = CAIOratorManager::Get()->Find(s)) {
                    voice->Flush(0);
                    if (voice->ctrl) voice->ctrl->Stop(true);
                    voice->ctrl.reset();
                    voice->timeLeft = 0;
                    voice->subtitleDelay = 0;
                }
                if (!h.queue.empty()) h.StopMoving();
                h.DeActivate();
                b.removed = true;
                if (!t->leader) FocusAvailableTeam(team);
            } else {
                int role = 4;
                for (int higher = rank; higher < 4; ++higher)
                    if (auto* other = row[higher].actor; other && !row[higher].removed && !other->IsDeadOrKnockedOut()) --role;
                s->role = role;
                if (t->leader) {
                    const auto point = ReturnPoint(*t->leader);
                    if (h.world) h.SetInitialPosition(*h.world, point);
                    else h.SetCurrPosition(point);
                }
                h.Activate();
                b.removed = false;
                if (!t->leader && h.radio < 0)
                    for (const auto& other : row)
                        if (other.actor && other.removed && other.actor->human->radio >= 0)
                            TransferRadio(*other.actor, *s);
                ai.Rejoin(*s);
                // Charlie can start with nonconsecutive ranks. Restore
                // the authored slots once every member is back.
                if (!RosterModified(team) && std::all_of(row.begin(), row.end(), [](const Binding& e) {
                        return !e.actor || !e.actor->IsDeadOrKnockedOut();
                    })) {
                    for (int i = 0; i < 4; ++i) {
                        if (!row[i].actor) continue;
                        row[i].actor->role = i + 1;
                        row[i].actor->slot = uint16_t(i);
                    }
                }
                if (!CHUDCmd::Get()->viewed) FocusAvailableTeam(team);
            }
        }
    }
}

void CAIManager::Reset() {
    rifle::reset();
    point::reset();
    roster = {};
    m_actions.clear();  // (first: an action tells its soldier when it goes)
    for (auto& cloud : m_smoke)
        if (cloud.sound) cloud.sound->Stop(true);
    *this = CAIManager();
    allResources = Options().fasterAiAwareness;
}

CAISoldier* CAIManager::NewSoldier(uint32_t name, CSoldier* human, int role, int side, CHuman* body) {
    m_soldiers.push_back(std::make_unique<CAISoldier>());
    CAISoldier* s = m_soldiers.back().get();
    s->name = name, s->human = human, s->body = body ? body : human, s->role = role;
    s->SetSide(side);
    // CAISoldier::Setup 0x245b28: (CAIActor::Setup: +0x64 bits 0, 1) +0x98 bits 16, 18, 34, 35; the bored timer
    // (+0x194) = BORED_TIME x (1 + an AI random float); the scanner's setup
    s->flags98 = (s->flags98 & 0xfffffffe07050800ull) | 0xc00050000ull;
    const float r = CRandomManager::Get()->GetAIRand()->GetRandFloat();
    const CAITuning* t = CAITuning::Get();
    s->boredTime = t->boredTime + r * t->boredTime;
    s->ScannerSetup();
    s->scanRegistration = ++m_scanRegistrations;
    return s;
}

bool CAITeam::IsAlpha() const {
    return crc == kTeam0 || crc == 0x95c5b3bf || crc == 0x9104ae08;
}

void CAIManager::AddUSSoldier(CAISoldier* s, uint32_t teamCrc) {
    // AddUSSoldier 0x2990e0 creates the squad once, then a pair of
    // buddy teams on the first assignment to each fire team.
    if (!m_squadRegistered) {
        ++m_scanRegistrations;
        m_squadRegistered = true;
    }
    AddSoldier(s, teamCrc);
    if (s->team) RegisterBuddyTeams(*s->team);
}

void CAIManager::RegisterBuddyTeams(CAITeam& team) {
    if (team.hasBuddyTeams) return;
    m_scanRegistrations += 2;
    team.hasBuddyTeams = true;
}

CAITeam* CAIManager::MakeTeam(int side, uint32_t crc, bool joinSquad) {
    m_teams.push_back(std::make_unique<CAITeam>());
    CAITeam* t = m_teams.back().get();
    ++m_scanRegistrations;
    t->crc = crc, t->side = side;
    t->flags200 = (t->flags200 & 0xffffff83u) | 0x381u;  // CAITeam::Setup 0x24f5d8
    if (side == 0 && joinSquad) m_squad.insert(m_squad.begin(), t);  // CAISquad::AddTeam
    else m_otherTeams.insert(m_otherTeams.begin(), t);
    return t;
}

void CAIManager::AddSoldier(CAISoldier* s, uint32_t teamCrc) {
    if (teamCrc == 0) {
        m_unteamed.insert(m_unteamed.begin(), s);
        return;
    }
    CAITeam* t = GetTeamByCRC(teamCrc);
    if (!t) t = MakeTeam(s->side, teamCrc);
    else
        for (const CAISoldier* o : t->soldiers)
            if (o == s) return;
    // (param 5 "assign the lowest free rank", param 7 "shift the ranks": not used by the level load; role 4 + a team
    // leader: CSoldier::GetRadio)
    t->AddSoldier(*s, s->role == 4);
    if (s->role == 5 && s->side == 0) m_squadLeader = s;
}

// CSoldier::GetRadio 0x11a6d8 moves the mesh with the command.
static void TransferRadio(CAISoldier& from, CAISoldier& to) {
    if (!from.human || !to.human || from.human->radio < 0 || to.human->radio >= 0) return;
    from.human->ReleaseRadio();
    auto& receiver = *to.human;
    receiver.radio = from.human->radio;
    from.human->radio = -1;
    if (auto* w = receiver.world) {
        w->Detach(receiver.radio);
        w->Attach(receiver.radio, w->Find(receiver.node, CalcStrCRC("sld1_ct_thorA")));
    }
}

// AddSoldier 0x29ba70 with rank shifting enabled by the medic.
void CAIManager::Rejoin(CAISoldier& s) {
    auto* t = s.team;
    if (!t || std::find(t->soldiers.begin(), t->soldiers.end(), &s) != t->soldiers.end()) return;
    std::erase(m_unteamed, &s);
    for (auto* member : t->soldiers)
        if (member->role <= s.role && member->role > 1) --member->role;
    if (s.role == 4 && t->leader) {
        t->leader->leader = false;
        TransferRadio(*t->leader, s);
    }
    t->AddSoldier(s, s.role == 4 || !t->leader);
}

// CAITeam::RemoveSoldier 0x252370, ChooseLeader 0x252150.
// The casualty keeps its team pointer for scripts and the HUD. Only
// the active list changes. The final member stays in the list.
void CAIManager::RemoveCasualty(CAISoldier& s) {
    auto* t = s.team;
    if (!t || s.side != 0 || !UIGetTeamID(t)) return;
    if (t->soldiers.size() > 1) {
        if (!std::erase(t->soldiers, &s)) return;
        AddSoldier(&s, 0);
    } else if (t->leader != &s) return;
    s.threatTracker.Clear(&t->threatPool);
    int vacant = s.role;
    for (int rank = vacant - 1; rank > 0; --rank) {
        for (auto* member : t->soldiers) {
            if (member->role != rank || member->IsDeadOrKnockedOut()) continue;
            member->role = vacant;
            if (vacant == 5) m_squadLeader = member;
            vacant = rank;
            break;
        }
    }
    if (t->leader == &s) {
        CAISoldier* next = nullptr;
        for (auto* member : t->soldiers)
            if (member->role != 5 && member->role > (next ? next->role : 0)) next = member;
        t->leader = next;
        s.leader = false;
        if (next) next->leader = true;
        if (next && next != &s) TransferRadio(s, *next);
    }
    for (auto* member : t->soldiers) member->slot = uint16_t(member->role - 1);
    coop::ForEachView([&] { CHUDCmd::Get()->CorrectForIncapacitation(&s); });
}

// Lesson5::Setup 0x1e0a80c calls MakeTeam with the squad flag clear.
// The parent and both buddy teams already take turns before they join.
CAITeam* CAIManager::PrepareThirdAsset() {
    if (auto* team = GetTeamByCRC(kTeam2)) return team;
    for (auto* team : m_otherTeams)
        if (team->side == 0 && team->crc == kTeam2) return team;
    auto* team = MakeTeam(0, kTeam2, false);
    RegisterBuddyTeams(*team);
    return team;
}

// Chapter2_1::AddThirdAsset 0x1e47360 promotes the lone engineer.
// Chapter6_1 0x1e3f1f0 keeps the pair's assigned roles.
CAITeam* CAIManager::AddThirdAssetMember(CAISoldier* first, CAISoldier* second) {
    if (!first || first->team || (second && (second == first || second->team)) || GetTeamByCRC(kTeam2))
        return nullptr;
    auto* team = PrepareThirdAsset();
    std::erase(m_otherTeams, team);
    for (auto* member : {first, second}) {
        if (!member) continue;
        std::erase(m_unteamed, member);
        member->SetSide(0);
        team->AddSoldier(*member, !second || member->role == 4);
    }
    m_squad.insert(m_squad.begin(), team);
    return team;
}

// Chapter2_1::RemoveThirdAsset 0x1e474a0. Keep the empty team and
// its existing buddy registrations available for the next transfer.
bool CAIManager::RemoveThirdAssetMember(CAISoldier* member) {
    auto* team = GetTeamByCRC(kTeam2);
    if (!team || !member || member->team != team) return false;
    if (!std::erase(team->soldiers, member) && !RemovedFromRoster(member)) return false;
    for (auto& entry : roster[2]) {
        if (entry.actor != member) continue;
        if (entry.removed) member->human->Activate();
        entry = {};
    }
    if (team->leader == member) team->leader = nullptr;
    member->leader = false;
    member->team = nullptr;
    AddSoldier(member, 0);
    if (!team->soldiers.empty() || RosterModified(3)) return true;
    std::erase(m_squad, team);
    m_otherTeams.insert(m_otherTeams.begin(), team);
    return true;
}

// 0x1e0a8f0. The wounded actor belongs to Charlie but is not in the active roster.
void CAIManager::MakeThirdAsset(CAISoldier* casualty, CAISoldier* member, CAISoldier* leader) {
    if (!leader || !member || !casualty || GetTeamByCRC(kTeam2)) return;
    auto* team = PrepareThirdAsset();
    std::erase(m_otherTeams, team);
    m_squad.insert(m_squad.begin(), team);
    for (auto* s : {casualty, member, leader}) {
        std::erase(m_unteamed, s);
        if (s->team) std::erase(s->team->soldiers, s);
        s->side = 0;
    }
    casualty->team = team;
    team->AddSoldier(*member, false);
    team->AddSoldier(*leader, true);
}

CAITeam* CAIManager::GetTeamByCRC(uint32_t crc) const {
    for (CAITeam* t : m_squad)
        if (t->crc == crc) return t;
    return nullptr;
}

CAITeam* CAIManager::GetTeamFromUI(int uiTeam) const {
    switch (uiTeam) {
    case 1: return GetTeamByCRC(kTeam0);
    case 2: return GetTeamByCRC(kTeam1);
    case 3: return GetTeamByCRC(kTeam2);
    default: return nullptr;
    }
}

int UIGetTeamID(const CAITeam* t) {
    if (!t) return 0;
    switch (t->crc) {
    case kTeam0: return 1;
    case kTeam1: return 2;
    case kTeam2: return 3;
    default: return 0;
    }
}

std::vector<CAISoldier*> CAIManager::GetHumanTargetList() const {
    std::vector<CAISoldier*> walk;
    GetHumanTargetList(walk);
    std::reverse(walk.begin(), walk.end());
    return walk;
}

void CAIManager::GetHumanTargetList(std::vector<CAISoldier*>& walk) const {
    walk.clear();
    for (CAISoldier* s : m_unteamed) walk.push_back(s);
    for (const CAITeam* t : m_otherTeams)
        for (CAISoldier* s : t->soldiers) walk.push_back(s);
    for (const CAITeam* t : m_squad)
        for (CAISoldier* s : t->soldiers) walk.push_back(s);
}

}  // namespace fsw::game

// ---- the soldiers' order-side queries (C:/FSW/FSW/AI/Actors/AISoldier.cpp)


namespace fsw::game {

scene::Vec3 CAISoldier::GetFeetPos() const { return body ? body->curPos : scene::Vec3{}; }
scene::Vec3 CAISoldier::GetWorldPos() const { return body ? body->lodPos : scene::Vec3{}; }
bool CAISoldier::IsLeader() const { return !team || team->leader == this; }
bool CAISoldier::IsSquadLeader() const {
    const CAISoldier* l = CAIManager::Get()->SquadLeader();
    return l && l == this;
}

bool CAISoldier::HasExperience() {
    // g_AIExperienceChecks (0x70efbe) is 1; team / squad leaders (role 4 / 5) and non-US soldiers always have it
    if (unsigned(role - 4) <= 1u || side != 0) return true;
    if (experience == 0) return false;
    if (experience == 1) return CRandomManager::Get()->GetAIRand()->GetRandFloat() < 0.5f;
    return true;
}

bool CAISoldier::ShouldEngage() const {
    if (role == 5) return team && team->GetSoldierCount(true) <= 2;
    if (body && body->bodyState < 3) return !IsCarrying();  // (CHuman +0x20c: soldiers and civilians)
    return false;
}

int CAISoldier::ChooseStopPosture(int type, CAICellEdge* edge, int priority, bool, const scene::Vec3& pos) {
    int idle = IDLE_STD_SIGHT;  // 1
    bool any = true;
    if (CRandomManager::Get()->GetAIRand()->GetRandFloat() < 0.6f) idle = IDLE_KNL_SIGHT;  // 3
    // 0x249bd8 draws even when a contact or incoming fire forces a kneel.
    if (IsCarrying() || IsLeader() || threatTracker.ChooseThreat() || IsUnderFire()) idle = IDLE_KNL_SIGHT;
    CAICellmap::EdgeData ed;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(pos, nullptr, nullptr, &ed)) return IDLE_KNL_SIGHT;
    if (ed.code == CAICellmap::kPosWallBit5) {
        if (priority != 1) return IDLE_KNL;
        return IsSquadLeader() ? IDLE_KNL : IDLE_KNL_SIGHT;
    }
    if (priority == 1) {
        if (type == 6) {
            if (role == 3) idle = IDLE_STD_SIGHT, any = false;
        } else if (type == 3) {
            if (edge) idle = IDLE_STD;
        } else if (type == 7) {
            if (role == 3) idle = IDLE_STD_SIGHT, any = false;
            if (team && team->ChooseCarrier(false) == this) idle = IDLE_STD, any = false;
        }
    }
    if (!ShouldEngage()) idle = IDLE_KNL;
    if (body && body->bodyState != 0) idle = IDLE_KNL;
    if (any && !HasExperience()) {
        static const int kTable[4] = {0, 1, 2, 3};  // DAT_006cb230
        idle = kTable[CRandomManager::Get()->GetAIRand()->GetRand() & 3];
    }
    return idle;
}

bool CAISoldier::SetPath(const std::vector<scene::Vec3>& points, int move, int idle, const scene::Vec3& facing,
                         bool shortMove) {
    stopFacing = facing;
    // (SetPrePosture 0x24ad68: +0x? = the idle; read by the threat reactions)
    return body && body->SetPath(points, move, idle, facing, shortMove);
}

void CAISoldier::SetStopPosture(int posture, bool keep, bool carry) {
    if (carry && IsCarrying()) posture = 0x17;
    // 0x2476a0 dispatches through the shared body, including civilians (0x100bb0).
    CHuman* actorBody = human ? human : body;
    if (!actorBody) return;
    prePosture = keep ? actorBody->GetIdlePosture() : posture;
    if (human) human->SetIdlePosture(posture);
    else if (posture != IDLE_NONE) actorBody->idleReq = posture;
}

void CAISoldier::SetStopFacing(const scene::Vec3& dir) {
    if (human) human->SetOrientation(dir);
    else if (body) body->SetOrientation(dir);  // 0x247738, civilian slot 0x164 is CHuman::SetOrientation
    stopFacing = dir;
}

bool CAISoldier::IsCarrying() const { return human && human->carried; }
bool CAISoldier::IsCarried() const { return side != 2 && human && human->carrier; }
bool CAISoldier::IsPanicked() const { return CAITuning::Get()->stressPaniclevel <= stress; }

// CAITeam::Split 0x251528 transfers the leader first. Role 3 joins
// that group unless the remaining group would have no free member.
bool CAITeam::BoundsWithLeader(const CAISoldier& member) const {
    if (&member == leader) return true;
    if (member.role != 3 || soldiers.size() < 3) return false;
    return soldiers.size() >= 4 || !IsCarrying();
}

bool CAITeam::IsCarrying() const {
    return std::any_of(soldiers.begin(), soldiers.end(), [](const CAISoldier* s) { return s->IsCarrying(); });
}

// CAITeamPickupAction::ChooseCarrier 0x276778
CAISoldier* CAITeam::ChooseCarrier(bool carrying) const {
    for (int role = 1; role <= 4; ++role)
        for (auto* member : soldiers)
            if (member->role == role && member->human && !member->IsDeadOrKnockedOut() &&
                member->IsCarrying() == carrying) return member;
    return nullptr;
}

bool CAISoldier::IsProne() const { return human && human->GetIdlePosture() == 4; }

bool CAISoldier::IsDeadOrKnockedOut() const {
    return body && 4 <= body->bodyState && body->bodyState <= 6;
}

// The caches follow the soldier's world position (x and z within 0.0001 of the last: kept unless there is no cell);
// the lookup point is the feet plus the offset +0xc4 (coverOffset: set while a corner fire order watches). (A US
// soldier's cell: its slot 0xdc, the fog of war's visited mark: with the fog of war)
void CAISoldier::UpdateCaches() {
    const scene::Vec3 w = GetWorldPos();
    const bool same = std::fabs(cachePos.x - w.x) <= 0.0001f && std::fabs(cachePos.z - w.z) <= 0.0001f;
    if (same && cacheCell) return;
    cachePos = {w.x, 0.0f, w.z};
    const scene::Vec3 p = GetFeetPos() + coverOffset;
    CAICellmap* cm = CAICellmap::Get();
    cacheCell = cm->GetCell(p);
    CAICellmap::EdgeData ed;
    if (!cm->GetEdgeDataNearPoint(p, nullptr, cacheCell, &ed)) {
        cacheEdge = nullptr;
        return;
    }
    cacheVertexDist = ed.vertexDistance;
    cacheEdgeDist = ed.distance;
    cachePosCode = ed.code;
    cacheEdge = ed.edge;
}

// ---- the orders (C:/FSW/FSW/AI/AIManager.cpp)

void CAIManager::HandleCommandOrder(const MCommandOrder& m) {
    CAITeam* t = GetTeamFromUI(m.team);
    if (!t || !t->leader || t->leader->IsDeadOrKnockedOut()) return;
    ActionData d;
    d.special = m.special ? 1 : 0;
    d.one = 1;
    d.pos = m.pos;
    if (m.special && m.interaction) {
        auto* casualty = static_cast<CAISoldier*>(m.interaction);
        if (casualty->human && casualty->IsDeadOrKnockedOut() && !casualty->human->carrier &&
            t->ChooseCarrier(false)) {
            d.pos = casualty->GetWorldPos();
            d.casualty = casualty;
        }
    }
    d.interaction = d.casualty ? nullptr : m.interaction;
    d.facing = m.facing;
    d.target = m.target;
    d.two = 2;
    d.flags = (m.fast ? 1u : 0u) | (m.formOrientSet ? 0x10u : 0u) | (m.typeD ? 0x20u : 0u);
    m_queuedFire.reset();
    // 0x29e654. Interactions bypass the area checks. Charlie skips
    // cinematic destinations but still observes both no-go lists.
    auto* cursor = CMovementCursor::Get();
    if (!m.interaction) {
        if (const auto* zone = cursor->NoGoAt(m.pos, m.team == 3)) {
            CHUDCmdOrderFailed(m.team, zone->cinematic, zone->eventCinematic);
            return;
        }
    }
    if ((m.interaction || m.team == 3 || !cursor->StartCinemaAt(m.pos, m.team)) && SetupAction(t, &d)) {
        if (!(t->flags200 & 0x20)) t->flags200 &= ~0x10u;
        return;
    }
    // MActionSetupFailed (team, ...): CHUDCmd::HandleMsg 0x1f5058 clears the team's order bit
    CHUDCmdOrderFailed(m.team);
}

namespace {
bool PushAction(std::vector<std::unique_ptr<CAIAction>>* list, std::unique_ptr<CAIAction> a, bool ok) {
    if (!ok) return false;
    list->insert(list->begin(), std::move(a));
    return true;
}
}  // namespace

bool CAIManager::AddAction(std::unique_ptr<CAIAction> a, bool ok) { return PushAction(&m_actions, std::move(a), ok); }

void CAIManager::HandleTurnInPlaceOrder(int uiTeam, const scene::Vec3& dir) {
    CAITeam* t = GetTeamFromUI(uiTeam);
    if (!t) return;
    // 0x29f628 refuses before cancelling actions or clearing a queued order.
    if (!(t->flags200 & 0x200) || IsUnderSuppressionDeep(*t)) {
        CAIVOManager::Get()->Send({0xd57a32a8u, t, nullptr, nullptr, {}});
        return;
    }
    if (!KillTeamActions(t)) return;
    m_queuedFire.reset();
    auto a = std::make_unique<CAITeamTurnAction>();
    const bool ok = a->Setup(*t, dir, 0);
    if (AddAction(std::move(a), ok)) CAIVOManager::Get()->Send({0x5d8e2787u, t, nullptr, nullptr, {}});
}

// 0x29f470, after CNetCommands::ProcessTakeCover 0x226870.
void CAIManager::HandleTakeCoverOrder(int uiTeam) {
    CAITeam* team = GetTeamFromUI(uiTeam);
    if (!team || !KillTeamActions(team, nullptr, true)) return;
    m_queuedFire.reset();
    auto action = std::make_unique<CAITeamTakeCoverAction>();
    if (!action->Setup(*team)) return;
    AddAction(std::move(action), true);
    auto* voices = CAIVOManager::Get();
    voices->Send({0x0f9700bdu, team, nullptr, nullptr, {}});
    voices->Send({0x5d8e2787u, team, nullptr, nullptr, {}});
}

// 0x29f810: the team's actions killed (as the Take Cover order's, without dropping a queued fire order), then
// CAITeamFallbackAction along the direction; the "falling back" macro event once it is set up.
void CAIManager::HandleFallbackOrder(int uiTeam, const scene::Vec3& direction) {
    CAITeam* team = GetTeamFromUI(uiTeam);
    if (!team || !KillTeamActions(team, nullptr, true)) return;
    auto action = std::make_unique<CAITeamFallbackAction>();
    if (!action->Setup(*team, direction)) return;
    AddAction(std::move(action), true);
    CAIVOManager::Get()->Send({0x27071c00u, team, nullptr, nullptr, {}});
}

void CAIManager::HandleCancelOrder(int uiTeam) {
    CAITeam* team = GetTeamFromUI(uiTeam);
    if (!team) return;
    if (!(team->flags200 & 0x200)) {
        CAIVOManager::Get()->Send({0x42941681u, team, nullptr, nullptr, {}});
        return;
    }
    // HaltTeam 0x299508 drops the pending order even if Setup
    // rejects the halt (atomic action or duplicate during suppression).
    auto action = std::make_unique<CAITeamHaltAction>();
    if (action->Setup({nullptr, team}, 0, 0)) AddAction(std::move(action), true);
    m_queuedFire.reset();
}

bool CAIManager::IsBounding(int uiTeam) const {
    const auto* team = GetTeamFromUI(uiTeam);
    for (const auto& action : m_actions) {
        const auto* move = dynamic_cast<const CAITeamMoveFormationAction*>(action.get());
        if (move && move->team == team && move->IsMovingBound()) return true;
    }
    return false;
}

bool CAIManager::IsTeamBusy(const CAITeam& team) const {
    // 0x252b48 checks the buddy teams too. IsBusy (0x28f9d0)
    // includes finished actions until they detach.
    const auto busy = [](const CAITeam& t) {
        return std::any_of(t.actions.begin(), t.actions.end(), [](const auto* action) {
            return !(action->flags & CAIAction::kBackground);
        });
    };
    if (busy(team)) return true;
    for (const CAISoldier* soldier : team.soldiers)
        if ((soldier->buddy && busy(*soldier->buddy)) || soldier->IsBusy()) return true;
    return false;
}

std::vector<CAIAction*> CAIManager::TeamActions(const CAITeam& team) const {
    return team.actions;
}

bool CAIManager::HasAtomicTeamAction(const CAITeam& team) const {
    for (const auto* action : team.actions)
        if (action->flags & CAIAction::kAtomic) return true;
    return false;
}

bool CAIManager::IsBusyAtomic(const CAITeam& team) const {
    if (HasAtomicTeamAction(team)) return true;
    for (const CAISoldier* s : team.soldiers)
        if (s->buddy && s->buddy != &team && HasAtomicTeamAction(*s->buddy)) return true;
    for (const CAISoldier* s : team.soldiers)
        for (const CAIAction* a : s->actions)
            if (a->flags & CAIAction::kAtomic) return true;
    return false;
}

bool CAIManager::KillTeamActions(CAITeam* t, const CAIAction* except, bool preserve, bool respectAtomic) {
    CAIVOReportManager::Get()->AbortReport();
    if (respectAtomic && IsBusyAtomic(*t)) return false;
    CAIAction::CancelActions(t->actions, except, preserve);
    script::CScriptManager::Get()->NotifyActionsKilled(t->crc);
    // 0x24fa20 checks again after synchronous completion and notification.
    if (respectAtomic && IsBusyAtomic(*t)) return false;
    for (CAISoldier* s : t->soldiers) {
        // 0x24fa20 dispatches slot 0x74 on each member too. Otherwise a
        // previous individual action can block the new corner peek forever.
        if (!s->KillActions(respectAtomic, except, preserve)) return false;
        s->flags98 &= ~uint64_t(0x10000);
    }
    return true;
}

// CAITeam::InFormation(1) 0x2527b0 and IsSingleFile 0x2525b8.
bool CAITeam::InWallFormation() const {
    if (!leader || !leader->cacheEdge) return false;
    const auto extent = scene::Normalize(leader->cacheEdge->v2 - leader->cacheEdge->v1) * 10000.0f;
    CAICellEdge line;
    line.v1 = leader->GetFeetPos() - extent;
    line.v2 = leader->GetFeetPos() + extent;
    if (scene::Dot(extent, extent) == 0) return false;
    for (const auto* member : soldiers) {
        const auto pos = member->GetFeetPos();
        // IsSingleFile compares after the square root. The first float
        // above 0.25 still rounds to 0.5 metres.
        if (line.Distance(pos) > 0.5f ||
            !CAICellmap::Get()->TraceWall(member->cacheEdge, pos, leader->cacheEdge, 10.0f))
            return false;
    }
    return true;
}

int CAIManager::SetupAction_ChooseTravelPosture(CAITeam* t, ActionData* d) {
    if (!(d->flags & 4)) {
        if (1 < d->one || d->one < 0) return 1;
        if (SetupAction_NeedBound(d, t)) return 12;  // MOVE_RSH
        if (t->IsCarrying()) return MOVE_RSH_LOW;  // nobody runs away from the carrier
        switch (d->posCode) {
        case 0: case 1: case 3: case 4:
            if (1 < d->special || d->special < 0) return 1;
            if (d->flags & 2) {
                if (d->distClass == 0) return 13;
                if (0 <= d->distClass && d->distClass < 3) return (d->flags & 1) ? 1 : 13;
            }
            return 1;
        case 2:
            if (1 < d->special || d->special < 0) return 1;
            if (d->distClass == 0) return (d->flags & 1) ? 1 : 13;
            return 1;
        default: return 1;
        }
    }
    if (1 < d->one || d->one < 0) return 1;
    switch (d->posCode) {
    case 0: case 1: case 3: case 4:
        if (!(d->flags & 2)) {
            if (1 < d->special || d->special < 0) return 1;
            if (2 < d->distClass) return 1;
            if (0 <= d->distClass) return 14;
            return 1;
        }
        [[fallthrough]];
    case 2:
        if (1 < d->special || d->special < 0) return 1;
        if (2 < d->distClass || d->distClass < 0) return 1;
        return 14;
    case 5: return 14;
    default: return 1;
    }
}

bool CAIManager::SetupAction_NeedBound(ActionData* d, CAITeam* t) {
    if (d->distClass == 0) return false;
    if (d->flags & 1) return false;
    if (d->one == 0) return false;
    if (d->flags & 0xc) return false;
    return 1 < t->GetSoldierCount(false);
}

void CAIManager::SnapSelectionPoint(scene::Vec3* p, CAICellEdge** edgep, const scene::Vec3& closest, int code,
                                    const scene::Vec3* vertex, const scene::Vec3* leaderPos, CAISoldier* s, CAITeam* t) {
    const scene::Vec3 orig = *p;
    if (s && s->side == 0) *p = s->GetWorldPos();
    CAICellEdge* e = *edgep;
    if (!e) return;
    const CAITuning* tu = CAITuning::Get();
    const float snap = tu->formationEdgeselectionsnapdistance;
    if (code == CAICellmap::kPosDoor) {
        // FindSillTarget (0x26dfe8) uses the midpoint without a team.
        if (t && leaderPos) {
            const scene::Vec3 fromV1 = *leaderPos - e->v1, fromV2 = *leaderPos - e->v2;
            const scene::Vec3& end = scene::Dot(fromV1, fromV1) < scene::Dot(fromV2, fromV2) ? e->v1 : e->v2;
            *p = end + e->InwardNormal() * snap;
        } else {
            *p = (e->v1 + e->v2) * 0.5f;
        }
        p->y = CAICellmap::Get()->GetPlane(e);
        return;
    }
    if (code == CAICellmap::kPosStairs) {
        e->FindStairLanding(false, p);
        return;
    }
    if (code == CAICellmap::kPosCorner && vertex) {
        const auto atVertex = [&](const scene::Vec3& v) { return scene::Dot(v - *vertex, v - *vertex) < 1e-6f; };
        if ((e->typeBits & (1u << 13)) != 0) {
            CAICellEdge* shared = CAICellmap::Get()->FindSharedClosedEdge(e->parent, e, atVertex(e->v2), nullptr);
            if (shared) e = shared;
        }
        const scene::Vec3 back = (atVertex(e->v1) ? e->v2 : e->v1) - *vertex;
        const float length = std::sqrt(scene::Dot(back, back));
        *p = *vertex + e->InwardNormal() * snap;
        if (length > 0.0f) *p = *p + back * (tu->formationLineformationspacing * 0.5f / length);
        p->y = CAICellmap::Get()->GetPlane(e);
        *edgep = e;
        return;
    }
    const scene::Vec3 off = e->InwardNormal() * snap;
    *p = {closest.x + off.x, closest.y + off.y, closest.z + off.z};
    if (const CCoverZone* z = e->coverZone; z && t) {
        const int cnt = t->GetSoldierCount(true);
        const scene::Vec3 zn0 = z->GetNormal();
        const scene::Vec3 zn{zn0.x * snap, zn0.y * snap, zn0.z * snap};
        const float lx = z->a.x - z->b.x, ly = z->a.y - z->b.y, lz = z->a.z - z->b.z;
        float w = tu->formationLineformationspacing * float(cnt);
        if (std::sqrt(lx * lx + ly * ly + lz * lz) <= w) {
            *p = {(z->a.x + z->b.x) * 0.5f + zn.x, (z->a.y + z->b.y) * 0.5f + zn.y, (z->a.z + z->b.z) * 0.5f + zn.z};
        } else {
            const float sp = tu->formationLineformationspacing;
            float f14 = w * 0.5f, f15;
            if (cnt == 4) {
                f15 = f14 + sp * 0.5f;
                f14 = f14 - sp * 0.5f;
            } else {
                if (cnt == 2) f14 = f14 + sp * 0.5f;
                f15 = f14;
            }
            const scene::Vec3 v = z->GetVector();
            auto dist = [](const scene::Vec3& a, const scene::Vec3& b) {
                const float x = a.x - b.x, y = a.y - b.y, zz = a.z - b.z;
                return std::sqrt(x * x + y * y + zz * zz);
            };
            if (dist(closest, z->a) < f15)
                *p = {z->a.x + v.x * f15 + zn.x, z->a.y + v.y * f15 + zn.y, z->a.z + v.z * f15 + zn.z};
            else if (dist(closest, z->b) < f14)
                *p = {z->b.x - v.x * f14 + zn.x, z->b.y - v.y * f14 + zn.y, z->b.z - v.z * f14 + zn.z};
            else
                *p = {closest.x + zn.x, closest.y + zn.y, closest.z + zn.z};
        }
    }
    CAICellmap::EdgeData ed;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(*p, nullptr, nullptr, &ed) || !ed.edge) {
        *p = orig;
    } else if (ed.edge != e && ed.edge->coverZone != e->coverZone) {
        const scene::Vec3 n2 = ed.edge->InwardNormal();
        p->x += n2.x * snap, p->y += n2.y * snap, p->z += n2.z * snap;
    }
    p->y = CAICellmap::Get()->GetPlane(e);
}

CAIManager::FormationPreview CAIManager::PreviewFormation(CAITeam* team, const scene::Vec3& pos,
                                                            const scene::Vec3* facing, bool snap,
                                                            CAISoldier* casualty) {
    FormationPreview result;
    if (!team || !team->leader) return result;

    ActionData data;
    data.pos = pos;
    if (casualty) {
        data.special = 1;
        data.casualty = casualty;
    }
    if (snap) {
        const scene::Vec3 leader = team->leader->GetWorldPos();
        CAICellmap::EdgeData edge;
        if (CAICellmap::Get()->GetEdgeDataNearPoint(pos, &leader, nullptr, &edge) &&
            edge.code != CAICellmap::kPosNoOrder && edge.code != CAICellmap::kPosOpen)
            SnapSelectionPoint(&data.pos, &edge.edge, edge.closest, edge.code, &edge.vertex, &leader, nullptr, nullptr);
    }
    if (facing) {
        data.flags |= 0x10u;
        data.facing = *facing;
    }
    CAIFormation formation;
    if (!SetupAction(team, &data, &formation)) return result;

    std::vector<uint16_t> slots;
    formation.AssignRole(team->soldiers, &slots);
    // GetLinearArray 0x2979d0 uses the horizontal anchor and the height
    // of the snapped order point raised by SetupAction (+0x4ec).
    auto origin = formation.anchor;
    origin.y = data.pos.y + 0.25f;
    for (size_t i = 0; i < result.positions.size(); ++i) {
        result.occupied[i] = formation.taken[i] && formation.valid[i];
        if (result.occupied[i]) result.positions[i] = origin + formation.offsets[i];
    }
    return result;
}

bool CAIManager::SetupAction(CAITeam* t, ActionData* d, CAIFormation* preview) {
    if (preview) d->flags |= 9u;  // ComputeLiveFormation uses a fast, scripted formation setup.
    // 0x29bfa8: an order (not a scripted one, flag 8) raises the OrderGiven micro event (0xf7f0ae5f) for the team
    if (!(d->flags & 8)) CAIVOManager::Get()->MicroEvent(0xf7f0ae5fu, t, nullptr);
    CAISoldier* leader = t->leader;
    if (!leader) return false;
    if (!((t->flags200 >> 2) & 1) && t->GetSoldierCount(false) == 0) return false;
    const scene::Vec3 leaderPos = leader->GetWorldPos();
    CAICellmap::EdgeData ed;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(d->pos, &leaderPos, nullptr, &ed)) return false;
    d->edge = ed.edge;
    d->posCode = ed.code;
    if (d->posCode == CAICellmap::kPosNoOrder) return false;
    if (d->posCode != CAICellmap::kPosOpen || d->interaction)
        SnapSelectionPoint(&d->pos, &d->edge, ed.closest, d->posCode, &ed.vertex, &leaderPos,
                           static_cast<CAISoldier*>(d->interaction), t);
    if (!preview) {
        m_lastOrderUp = d->pos;
        m_lastOrderUp.y += 0.25f;
        if (!preview && !(d->flags & 8)) m_lastOrder = d->pos;
    }
    const float dx = d->pos.x - leaderPos.x, dy = d->pos.y - leaderPos.y, dz = d->pos.z - leaderPos.z;
    const float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
    const CAITuning* tu = CAITuning::Get();
    d->distClass = dist < tu->movementShortdistance ? 0 : (dist < tu->movementMediumdistance ? 1 : 2);
    // 0x29c288. The root roster includes the buddy teams for IsUnderFireDeep.
    d->flags &= ~2u;
    if (leader->cachePosCode != CAICellmap::kPosOpen && leader->cacheEdge && d->edge &&
        !d->interaction && !(d->flags & 1) &&
        std::none_of(t->soldiers.begin(), t->soldiers.end(), [](const auto* s) { return s->IsUnderFire(); }) &&
        CAICellmap::Get()->TraceWall(leader->cacheEdge, leaderPos, d->edge, 2 * tu->stackMaxdistance))
        d->flags |= 2u;
    const bool indoor = d->edge && d->edge->IsIndoor();
    d->flags = (d->flags & ~4u) | (indoor ? 4u : 0u);
    const int posture = SetupAction_ChooseTravelPosture(t, d);
    // SetupAction 0x29bf60 ends the previous action after posture selection.
    // Regroup must precede the new order's NeedBound count.
    if (!(d->flags & 8) && !KillTeamActions(t, nullptr, true)) return false;
    // NeedPickup 0x29bef0 / SetupAction_Pickup 0x29d3e0. The live formation (flag 8) runs the pickup action's
    // Setup, which then only calls SetupFormation 0x2773f0: the carrier at the casualty, the others around him.
    if (preview && d->special && d->casualty) {
        CAISoldier* carrier = t->ChooseCarrier(false);
        if (!carrier || !d->casualty->human || d->casualty->human->carrier || !d->casualty->IsDeadOrKnockedOut())
            return false;
        CSoldier::Approach approach;
        return preview->SetupPickup(*t, *carrier, *d->casualty, approach);
    }
    if (!preview && d->special && d->casualty) {
        // 0x29d3e0: an order (no flag 8) first says the pickup line (the team, the casualty as the soldier); a
        // refused Setup says the "can't" line for the team
        if (!(d->flags & 8)) CAIVOManager::Get()->Send({0x56828839u, t, d->casualty, nullptr, {}});
        auto action = std::make_unique<CAITeamPickupAction>();
        const bool ok = action->Setup(*t, *d->casualty);
        if (!ok && !(d->flags & 8)) CAIVOManager::Get()->Send({0x42941681u, t, nullptr, nullptr, {}});
        return PushAction(&m_actions, std::move(action), ok);
    }
    // EntersCASEVAC 0x29bf28 / SetupAction_CASEVAC 0x29d5e0: an order into a CASEVAC station's box. The live
    // formation (flag 8) takes the action's line (GetTargetFormation 0x49bef0).
    if (const auto* station = CMovementCursor::FindCasevac(d->pos)) {
        auto action = std::make_unique<CAITeamCASEVACAction>();
        if (action->Setup(*t, d->pos, d->edge, posture, station->id, preview != nullptr)) {
            if (preview) {
                *preview = action->formation;
                return true;
            }
            return PushAction(&m_actions, std::move(action), true);
        }
        if (!preview) MMI::BootLog("SetupAction_CASEVAC: station %d: no line-up for team %08x", station->id, t->crc);
    }
    if (!preview && !(d->flags & 8)) {
        t->flags200 &= ~0x40u;
        const int ui = UIGetTeamID(t);
        const uint32_t event = ui == 1 ? 0x16781f84u : ui == 2 ? 0x673ee262u : 0x2ca18371u;
        CAIVOManager::Get()->Send({event, t, nullptr, nullptr, d->pos});
    }
    switch (d->posCode) {
    case CAICellmap::kPosWall:
    case CAICellmap::kPosWallBit5:
    case CAICellmap::kPosCorner: return SetupAction_MoveToEdge(t, d, posture, preview);
    case CAICellmap::kPosOpen: return SetupAction_MoveToOpen(t, d, posture, preview);
    case CAICellmap::kPosDoor: return false;  // SetupAction_MoveToDoor (0x29d3d0) returns zero in this build.
    case CAICellmap::kPosStairs: {
        if (!d->edge) return false;
        if (!preview && !(d->flags & 8)) {
            auto stairs = std::make_unique<CAITeamClimbStairsAction>();
            const bool ok = stairs->Setup(*t, *d->edge, posture, d->one, d->special == 1);
            return PushAction(&m_actions, std::move(stairs), ok);
        }
        if (!preview) return true;
        const scene::Vec3 towardStairs = d->edge->InwardNormal() * -1.0f;
        preview->Setup(t, 5, towardStairs, towardStairs, false, false);
        preview->FitToLanding(*d->edge, d->pos);
        return true;
    }
    default: return false;
    }
}

// CAITeamStackAction::Setup 0x27b4d0 copies the temporary move's formation
// before it starts any of the live stack sequence.
static bool SetupStack(CAITeam& team, const CAIManager::ActionData& order, int posture, CAIFormation* preview) {
    CAICellmap::EdgeData near;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(order.pos, nullptr, nullptr, &near)) return false;
    // MoveToOpen passes a corner override at 0x29d038. MoveToEdge
    // uses the position code at the snapped point.
    const int code = order.posCode == CAICellmap::kPosOpen ? CAICellmap::kPosCorner : near.code;
    CAITeamMoveFormationAction::Params p;
    p.movePosture = posture;
    p.type = code == CAICellmap::kPosCorner ? 2 : code == CAICellmap::kPosDoor ? 3 : 1;
    p.sub = true;
    p.flag25 = (order.flags & 8) != 0;
    p.facing = (order.flags & 0x10) ? &order.facing : nullptr;
    CAITeamMoveFormationAction move;
    if (!move.Setup(team, order.pos, order.edge ? order.edge : near.edge, p)) {
        // 0x27b784. A failed live fit finishes the stack before returning
        // false. Its formation still has the constructor's type zero.
        if (!preview) {
            CAITeamStackAction stack;
            if (stack.CAISequenceAction::Setup({nullptr, &team}, 0, 0)) {
                stack.pos = order.pos;
                if (p.facing) stack.facing = *p.facing;
                team.DeltaMoveActionDepth(1);
                stack.Finish(true);
            }
        }
        return false;
    }
    if (preview) {
        *preview = move.formation;
        return true;
    }
    auto stack = std::make_unique<CAITeamStackAction>();
    const bool ok = stack->Setup(move, code, order.one, !(order.flags & 1));
    return CAIManager::Get()->AddAction(std::move(stack), ok);
}

bool CAIManager::SetupAction_MoveToEdge(CAITeam* t, ActionData* d, int posture, CAIFormation* preview) {
    const bool corner = d->posCode == CAICellmap::kPosCorner;
    const bool bound = SetupAction_NeedBound(d, t);
    if (!preview && !(d->flags & 8)) {
        const uint32_t cue = corner ? (bound ? 0xf8b1f561u : 0x0171a316u) : 0xcc54e14cu;
        CAIVOManager::Get()->Send({cue, t, nullptr, nullptr, d->pos});
    }
    // CAITeam::InFormation(1) or indoor, then a wall the leader traced along or an indoor edge: the stack action
    if (((d->flags & 2) && t->InWallFormation()) || (d->edge && d->edge->IsIndoor()))
        return SetupStack(*t, *d, posture, preview);
    CAITeamMoveFormationAction::Params p;
    p.movePosture = posture;
    p.bound = bound;
    if (bound) p.target = d->target;
    p.type1 = 4, p.type = corner ? 2 : 1;
    p.priority = d->one;
    p.sub = (d->flags >> 3) & 1;
    p.flag25 = (d->flags >> 3) & 1;
    p.facing = (d->flags & 0x10) ? &d->facing : nullptr;
    if (preview) {
        CAITeamMoveFormationAction action;
        if (!action.Setup(*t, d->pos, d->edge, p)) return false;
        *preview = action.formation;
        return true;
    }
    auto a = std::make_unique<CAITeamMoveFormationAction>();
    const bool ok = a->Setup(*t, d->pos, d->edge, p);
    return PushAction(&m_actions, std::move(a), ok);
}

bool CAIManager::SetupAction_MoveToOpen(CAITeam* t, ActionData* d, int posture, CAIFormation* preview) {
    const bool bound = SetupAction_NeedBound(d, t);
    if (!(d->flags & 8))
        CAIVOManager::Get()->Send({bound ? 0x541739dcu : 0xcc54e14cu, t, nullptr, nullptr, d->pos});
    if ((d->flags & 4) || ((d->flags & 2) && t->InWallFormation()))
        return SetupStack(*t, *d, posture, preview);
    CAITeamMoveFormationAction::Params p;
    p.movePosture = posture;
    p.bound = bound;
    if (bound) p.target = d->target;
    p.type1 = 4, p.type = 4;
    p.priority = d->one;
    p.indoorFlag = (d->flags >> 2) & 1;
    p.sub = (d->flags >> 3) & 1;
    p.flag25 = (d->flags >> 3) & 1;
    p.facing = (d->flags & 0x10) ? &d->facing : nullptr;
    if (preview) {
        CAITeamMoveFormationAction action;
        if (!action.Setup(*t, d->pos, nullptr, p)) return false;
        *preview = action.formation;
        return true;
    }
    auto a = std::make_unique<CAITeamMoveFormationAction>();
    const bool ok = a->Setup(*t, d->pos, nullptr, p);
    return PushAction(&m_actions, std::move(a), ok);
}

// A single AI draw chooses where to start. Walk forward with wraparound past excluded members.
CAISoldier* CAITeam::RandomMember(const std::vector<CAISoldier*>& excluded) const {
    if (soldiers.empty()) return nullptr;
    const size_t start = CRandomManager::Get()->GetAIRand()->GetRand(uint32_t(soldiers.size()));
    for (size_t i = 0; i < soldiers.size(); ++i) {
        CAISoldier* soldier = soldiers[(start + i) % soldiers.size()];
        if (std::find(excluded.begin(), excluded.end(), soldier) == excluded.end()) return soldier;
    }
    return nullptr;
}

// MSoldierFireOrder, 0x29ebf0
bool CAIManager::HandleSoldierFireOrder(CAISoldier& soldier, const scene::Vec3& destination, float cosine) {
    if (!soldier.human || !soldier.KillActions(true, nullptr, false)) return false;
    CAIVOManager::Get()->Send({0x720f3cbcu, soldier.team, &soldier, nullptr, {}});
    auto a = std::make_unique<CAISoldierFireAction>();
    if (!a->Setup(soldier, destination, cosine, true)) return false;
    return AddAction(std::move(a), true);
}

// CAITeam::IsUnderSuppressionDeep 0x253170. The parent roster also
// contains the buddy teams. UnderSuppression 0x19d6c0 checks bit 21
// only after finding a live source, independently of the defend score.
bool IsUnderSuppressionDeep(const CAITeam& team) {
    return std::any_of(team.soldiers.begin(), team.soldiers.end(),
                       [](const CAISoldier* member) { return member->UnderSuppression(); });
}

// 0x24a128: the RPG's own sight posture (28 / 31), pinned down under suppression (15 / 16), else the over-the-cover
// sight (9 / 12)
int CAISoldier::ChooseDuckingPosture(bool standing) const {
    const CWeapon* w = human ? human->weapons[0] : nullptr;
    if (w && w->typeCrc == 0xb9e462c8u) return standing ? IDLE_STD_SIGHT_OC_RPG : IDLE_KNL_SIGHT_OC_RPG;
    if (UnderSuppression()) return standing ? IDLE_STD_SIGHT_PIN : IDLE_KNL_SIGHT_PIN;
    return standing ? IDLE_STD_SIGHT_OC : IDLE_KNL_SIGHT_OC;
}

bool CAISoldier::UnderSuppression() const {
    if (human && human->HasStationaryWeapon()) return false;
    for (const auto& contact : threatTracker.Attackers()) {
        if (const auto* source = contact.source) {
            if (source->IsDeadOrKnockedOut() || !source->human) continue;
            const auto* equipped = source->human->weapons[0];
            if (!equipped || equipped->OutOfAmmo()) continue;
        } else if (!contact.vehicle || contact.vehicle->out) {
            continue;
        }
        if (contact.type == 2 || (flags98 & (1ull << 21))) return true;
    }
    return false;
}

// MGrenadeOrder 0x29f110. A team that cannot act or is pinned down refuses (VO 0xd57a32a8); a suppressing team
// stops its suppression first (0xedebe2aa); then the throw is acknowledged ("frag out" 0x2a8538de, smoke 0x052b1f90,
// and 0x5d8e2787) unless the thrower is the team's role 4.
bool CAIManager::HandleGrenadeOrder(CAISoldier& soldier, const scene::Vec3& destination, int item,
                                         int slot, scene::Vec3 velocity) {
    if (!soldier.human) return false;
    auto* voices = CAIVOManager::Get();
    if (CAITeam* team = soldier.team) {
        if (!(team->flags200 & 0x200) || IsUnderSuppressionDeep(*team)) {
            voices->Send({0xd57a32a8u, team, nullptr, nullptr, {}});
            return false;
        }
        const auto* fire = GetFireActionPtr(team);
        if (fire && fire->IsSuppress()) {
            voices->Send({0xedebe2aau, team, nullptr, nullptr, {}});
            KillTeamActions(team);
        }
    }
    // 0x29f110 queues over existing individual orders without cancelling them.
    auto a = std::make_unique<CAISoldierGrenadeAction>();
    a->destination = destination;
    a->velocity = velocity;
    a->item = item;
    a->slot = slot;
    // CAISoldierGrenadeAction::LateSetup 0x260898 scans along the order's velocity, normalised (no angle: the same
    // bits on every machine of a co-op game, which only receives the velocity)
    const float length = std::sqrt(velocity.x * velocity.x + velocity.y * velocity.y + velocity.z * velocity.z);
    const float inverse = length == 0.0f ? 0.0f : 1.0f / length;
    a->direction = {velocity.x * inverse, velocity.y * inverse, velocity.z * inverse};
    if (!a->Setup({&soldier, nullptr}, 0, 0)) return false;
    auto* order = a.get();
    if (!AddAction(std::move(a), true)) return false;
    order->Queue();  // 0x29f320, before the role check
    if (soldier.role != 4) {
        voices->Send({unsigned(item - 2) < 2u ? 0x052b1f90u : 0x2a8538deu, soldier.team, &soldier, nullptr, {}});
        voices->Send({0x5d8e2787u, soldier.team, nullptr, nullptr, {}});
    }
    return true;
}

// 0x191bf8. The scripted flight uses the locator difference directly.
void CAIManager::FireRPG(scene::Vec3 start, scene::Vec3 end, const CAISoldier* owner, ZeroWorld* world, int model) {
    auto& round = m_released.emplace_back(7, start, end - start, world, model);
    round.id = ++lastProjectileId;
    round.owner = owner;
    round.smokeTrail = true;  // +0x70 |= 0x18 (CreateSmokeTrail runs only for a round with an object)
    round.soundCue = CalcLowerCRC("weapons::wpn_missile_flies_loop");
    // GetTemp3DSource at the round + CSoundSource::Play(DetermineFiringSound(7))
    auto* sound = CSoundEngine::Get();
    if (sound->IsSetUp() && sound->CheckCueExistance(0x39c2675bu)) sound->PlayControlledAt(0x39c2675bu, -1, start);
}

// 0x191db8. The round flies straight (ReleaseRPG clears the gravity flag), its cue DetermineFiringSound(7).
void CAIManager::ReleaseRPG(scene::Vec3 origin, scene::Vec3 velocity, ZeroWorld* world, int model,
                            const CAISoldier* owner) {
    auto& round = m_released.emplace_back(7, origin, velocity, world, model);
    round.id = ++lastProjectileId;
    round.owner = owner;
    round.smokeTrail = true;  // +0x70 |= 0x18: CreateSmokeTrail on its first update
    round.soundCue = CalcLowerCRC("weapons::wpn_missile_flies_loop");
    MMI::BootLog("CProjectileManager::ReleaseRPG %08x v=%u at %.1f %.1f %.1f vel %.1f %.1f %.1f", owner ? owner->name : 0u,
                 unsigned(MMI::BOLTVBlankCount), origin.x, origin.y, origin.z, velocity.x, velocity.y, velocity.z);
    auto* sound = CSoundEngine::Get();
    if (sound->IsSetUp() && sound->CheckCueExistance(0x39c2675bu)) sound->PlayControlledAt(0x39c2675bu, -1, origin);
}

// FireProjectile 0x191f18 and DetermineType / DetermineFiringSound
// 0x192130 / 0x192228. A scripted type 1 also uses straight flight.
void CAIManager::FireScriptedEffect(uint32_t type, scene::Vec3 origin, scene::Vec3 velocity) {
    int item;
    switch (type) {
    case 0x13346d8f: item = 1; break;
    case 0xedc58ae7: item = 6; break;
    case 0xb9e462c8: item = 7; break;
    case 0x0879ebba: item = 8; break;
    default: return;
    }
    auto& effect = m_released.emplace_back(item, origin, velocity, nullptr, -1, scene::Vec3{}, true);
    effect.id = ++lastProjectileId;
    effect.soundCue = CalcLowerCRC("weapons::wpn_missile_flies_loop");
    const uint32_t cue = item == 6 ? 0xeb7d145a : item == 7 ? 0x39c2675b : 0;
    auto* sound = CSoundEngine::Get();
    if (cue && sound->IsSetUp() && sound->CheckCueExistance(cue))
        sound->PlayControlledAt(cue, -1, origin);
}

// CProjectileManager::ReleaseGrenade 0x191a68.
void CAIManager::ReleaseGrenade(scene::Vec3 origin, int item, scene::Vec3 velocity, ZeroWorld* world,
                                  int model, scene::Vec3 wanted, const CAISoldier* owner) {
    if (unsigned(item) < releases.size()) ++releases[size_t(item)];
    if (item == 4) {
        if (!world || model < 0) return;
    } else {
        if (item < 1 || item > 3) return;
        const auto* master = CPropManager::Get()->grenadeMaster[item - 1];
        model = master ? master->node : -1;
    }
    auto& projectile = m_released.emplace_back(item, origin, velocity, world, model, wanted);
    projectile.id = ++lastProjectileId;
    projectile.owner = owner;
}

// CProjectile::CreateSmoke 0x1954f8
void CAIManager::CreateSmoke(const scene::Vec3& destination) {
    auto* pm = effects::ParticleManager::Get();
    const auto crc = CalcStrCRC("smoke_grenade");
    if (pm->FindDescriptor(crc) >= 0) {
        auto effect = pm->CreatePhysicalEffect(crc, destination);
        effect->EnableEnvironmentCollisions(2);
        effect->EnableParticleCollisions(0.0f);
        effect->EnableWinds(0.75f);
        // Get3DSource (+0x90) at the cloud, PlayControlled(Weapons::wpn_smoke_grenade) on it (+0x94); both released
        // with the cloud (StopSound 0x193308)
        auto* engine = CSoundEngine::Get();
        auto source = engine->Get3DSource();
        source->position = destination;
        const uint32_t cue = CalcStrCRC("Weapons::wpn_smoke_grenade");
        m_smoke.push_back({effect, engine->PlayControlledOn(source, cue, -1.0f, true), source});
    }
}

// CAIRSPManager::IsAnyEnemyWithinRadius 0x2a0ea0. Test the full
// world displacement, including height, before requesting discovery.
bool CAIManager::IsAnyEnemyWithinRadius(const CAISoldier& observer, float distanceSq) const {
    const auto origin = observer.GetWorldPos();
    const auto within = [&](scene::Vec3 point) {
        const auto offset = origin - point;
        return scene::Dot(offset, offset) <= distanceSq;
    };
    for (const auto& actor : m_soldiers) {
        if (actor.get() == &observer || !actor->body || !(actor->actorFlags & 2) ||
            actor->IsDeadOrKnockedOut() || !observer.IsHostileTo(*actor)) continue;
        if (within(actor->GetWorldPos())) return true;
    }
    // CAIActor::IsHostileTo 0x28f8c0 handles non-soldiers.
    for (const auto* vehicle : m_vehicles) {
        if (vehicle->out || !(vehicle->actorFlags & 2) || !vehicle->world || vehicle->node < 0 ||
            observer.side == 2 || vehicle->side == 2 || observer.side == vehicle->side) continue;
        if (within(vehicle->world->World(vehicle->node).Translation())) return true;
    }
    return false;
}

void CAIManager::AddVehicle(CVehicle* vehicle) {
    m_vehicles.push_back(vehicle);
    vehicle->scanRegistration = ++m_scanRegistrations;
}

// RegisterForResource 0x2a0b48 prepends. Update 0x2a0ac8 advances
// tail -> null -> head, so a new registration waits for the next lap.
void CAIManager::UpdateThreatScans() {
    m_scanTurn = m_scanTurn ? m_scanTurn - 1 : m_scanRegistrations;
    // RequestResource 0x2a0bc0: with the switch 0x70efe9 clear (allResources) every request is granted, so every
    // observer looks on every tick
    for (const auto& soldier : m_soldiers) {
        auto& observer = *soldier;
        if ((allResources || observer.scanRegistration == m_scanTurn) && observer.body && (observer.actorFlags & 2))
            observer.threatTracker.Search(observer, GetHumanTargetList());
    }
    for (auto* v : m_vehicles) {
        if (!v->world || v->node < 0) continue;
        const auto eye = v->world->World(v->node).Translation() + scene::Vec3{0, 2, 0};
        v->threatTracker.Update(*v, eye, allResources || v->scanRegistration == m_scanTurn);
    }
}

void CAIManager::Update(float dt) {
    // CProjectile::Update and StopSound 0x193308. The particle manager
    // owns the physical effects. Release the corresponding loop when
    // it drops the last emitter and share the birth budget across clouds.
    std::erase_if(m_smoke, [](Smoke& cloud) {
        if (!cloud.effect.expired()) return false;
        if (cloud.sound) cloud.sound->Stop(true);
        cloud.source.reset();
        return true;
    });
    if (!m_smoke.empty()) {
        const float factor = std::clamp(3.0f / float(m_smoke.size()), 0.25f, 1.0f);
        for (auto& cloud : m_smoke)
            if (auto effect = cloud.effect.lock()) effect->birthFactor = factor;
    }

    // Detonate 0x192dc8 at the moving object's last simulation pose.
    std::erase_if(m_released, [this, dt](CProjectile& p) {
        if (p.Update(dt, *CHavokManager::Get())) return false;
        p.StopSound();  // (Update 0x193420 before Detonate)
        p.Hide();
        // 0x192dc8: an owner whose CHuman +0x208 is off clears the explosion's damage flag (0x20)
        const uint32_t mask = p.owner && p.owner->body && !p.owner->body->inflictsDamage ? ~0x20u : ~0u;
        if (p.item == 7)
            effects::EffectsManager::Get()->CreateExplosion(p.position, p.normal.y > .8f ? 7 : 6, mask, p.normal * -1);
        else if (p.item == 6 || p.item == 8)
            effects::EffectsManager::Get()->CreateExplosion(p.position, p.item == 6 ? 4 : 5, mask,
                                                            p.item == 6 ? p.velocity : scene::Vec3{});
        else if (p.item == 1 || p.item == 4)
            effects::EffectsManager::Get()->CreateExplosion(p.position, p.item == 4 ? 2 : 0,
                                                            (p.scriptedFlight ? ~0u : 0x1ffu) & mask,
                                                            p.item == 4 ? p.velocity : scene::Vec3{0, 1, 0});
        else
            CreateSmoke(p.position);
        return true;
    });
    ++updates;
    ApplyRoster(*this, m_unteamed);
    // 0x299ed0: a slowed casualty scene (CCinematicManager +0x3d) skips the AI, otherwise it runs on the
    // physics time scale (fTimeScale 0x70e0dc = SetTimeScale's gp-0x7a14). (CAIResourceManager, visibility:
    // their tasks)
    if (CCinematicManager::Get()->slowMotion) return;
    const float fTimeScale = CPhysicsManager::TimeScale();
    UpdateTreatment();
    UpdateThreatScans();
    m_voiceTurn = m_voiceTurn ? m_voiceTurn - 1 : m_soldiers.size();
    // the squad's Idle (CAISquad::Idle 0x24ee80: its teams, head first), then the actor list's (head first)
    for (CAITeam* t : std::vector<CAITeam*>(m_squad)) t->Idle(dt * fTimeScale);
    for (CAISoldier* s : std::vector<CAISoldier*>(m_unteamed)) s->Idle(dt * fTimeScale);
    // (the other sides' teams are in the actor list too, before the soldiers added before them: the port keeps them
    // apart, after the soldiers; the training's level has none)
    for (CAITeam* t : std::vector<CAITeam*>(m_otherTeams)) t->Idle(dt * fTimeScale);
    for (size_t i = 0; i < m_actions.size();) {
        CAIAction* a = m_actions[i].get();
        if (!a->Finished()) {
            a->Update(dt * fTimeScale);
            ++i;
        } else {
            m_actions.erase(m_actions.begin() + long(i));
        }
    }
    CAIVOManager::Get()->Update(dt * fTimeScale);
    // (the pathfinder, the live formation, the VO report manager, the target lists: their tasks)
    UpdateMovingDynamicCellStatus();
}

void CAIManager::AddMovingDynamicCell(CAIDynamicCell* cell, CProp* prop) {
    for (const auto& m : m_movingCells)
        if (m.cell == cell) return;
    m_movingCells.push_back({cell, prop});
}

void CAIManager::UpdateMovingDynamicCellStatus() {
    std::erase_if(m_movingCells, [](const MovingCell& m) {
        if (m.cell->IsActive()) return true;  // vtable 0xa4 (IsActive): settled, out of the list
        if (m.prop && m.prop->world && m.prop->node >= 0) m.cell->SetMatrixFast(m.prop->world->World(m.prop->node));
        return false;
    });
}

// 0x29fa50. A static flag (gp-0x6b42) allows one resync per run; nothing
// in PAL clears it. While a cineractive scene plays (CCinematicManager +0x50)
// the check repeats on later frames, since the unequal entry stays in the
// history. Two US soldiers that are not out and have a team take
// CWeapon::BulletHit(soldier, null, null, 7, null) 0x1395f8: flags 1 make it
// damage state 4 (US) without the wound roll. Fewer than two such soldiers:
// CUIFunctionHelper::Reboot(1).
void CAIManager::Resync() {
    static bool resynced = false;
    if (resynced || CCinematicManager::Get()->cineractive) return;
    resynced = true;
    int hits = 0;
    for (CAISoldier* s : USSoldiers()) {
        if (!s || s->IsDeadOrKnockedOut() || !s->ActiveTeam()) continue;
        ++hits;
        if (s->actorFlags & 2) {
            const int damage = s->side == 0 ? 4 : 6;
            const int part = CRulesManager::ChooseBodyPart(damage, *CRandomManager::Get()->GetAIRand());
            s->QueueDamageState(damage, nullptr, 1);
            CWeapon::Bleed(*s, part, damage, nullptr, true);  // (flag 2)
        }
        MMI::BootLog("CAIManager::Resync: %s down", InvertCRC(s->name) ? InvertCRC(s->name) : "?");
        if (hits == 2) break;
    }
    if (hits < 2) {
        MMI::BootLog("CAIManager::Resync: %d soldier(s) left, reboot", hits);
        // Online, the host's redeploy from the latest save is the port's
        // reboot with the network game kept (SaveNetworkStateForReboot).
        if (coop::Active()) ReloadFailedMission();
        else RequestReboot(1);
    }
}

}  // namespace fsw::game
