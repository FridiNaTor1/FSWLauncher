#include "game/ai_los.h"

#include "scene/det_math.h"

#include <cmath>

#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/ai_tuning.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"

namespace fsw::game {

using scene::Vec3;

namespace {
float Len(const Vec3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
// the original's flat normalise: (x, 0, z) / |(x, 0, z)| (zero stays zero)
Vec3 FlatDir(const Vec3& d) {
    const float l = std::sqrt(d.x * d.x + 0.0f + d.z * d.z);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    return {d.x * inv, inv * 0.0f, d.z * inv};
}
Vec3 Normalised(const Vec3& d) {
    const float l = Len(d);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    return {d.x * inv, d.y * inv, d.z * inv};
}
// ZeroPointRayDistance 0x423298: the point of the segment a..b nearest to p
Vec3 SegmentClosest(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 d = b - a;
    const float dd = scene::Dot(d, d);
    const float t = scene::Dot(d, p - a);
    if (t < 0.0f) return a;
    if (dd < t) return b;
    const float f = t / dd;
    return {a.x + d.x * f, a.y + d.y * f, a.z + d.z * f};
}
// the threshold of a teammate in the line of fire (gp-0x6de0, .sdata 4.5)
constexpr float kFratricideRange = 4.5f;
}  // namespace

// ---- CAISoldier's line-of-sight helpers

// 0x24ad70 (target, from (null: vtable 0x5c, not used by the ported callers), wide, the vtable argument, particles)
bool CAISoldier::HaveLOS(const Vec3& target, const Vec3& from, bool wide, bool particles) const {
    Vec3 hit;
    if (CPhysicsManager::TraceLine(from, target, &hit, nullptr, particles, false)) return false;
    if (!wide) return true;
    const float dx = target.x - from.x, dz = target.z - from.z;
    const float l = std::sqrt(dx * dx + dz * dz);
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    const float sx = -(dz * inv * 0.5f), sz = dx * inv * 0.5f;  // half a metre to the side
    if (CPhysicsManager::TraceLine({from.x + sx, from.y + 0.0f, from.z + sz}, target, &hit, nullptr, particles, false))
        return false;
    if (CPhysicsManager::TraceLine({from.x - sx, from.y - 0.0f, from.z - sz}, target, &hit, nullptr, particles, false))
        return false;
    return true;
}

// 0x246df8: the teammate's distance / 1.04 clamped to [0, 1], x 0.92
float CAISoldier::GetFratricideDot(const Vec3& a, const Vec3& b) {
    float f = Len(a - b) / 1.04f;
    if (f < 0.0f) f = 0.0f;
    else if (1.0f < f) f = 1.0f;
    return f * 0.92f;
}

// 0x24b130
bool CAISoldier::IsKneeling() const {
    const int p = human ? human->GetIdlePosture() : 0;
    if (unsigned(p - 2) <= 1u) return true;
    switch (p) {
    case 0x13: case 0x14: case 5: case 6: case 10: case 0xb: case 9: case 0xf: case 0x1b: case 0x1c: case 0x22:
    case 0x23: case 0x26: case 0x29: case 0x17: return true;
    default: return false;
    }
}

// 0x24b230
bool CAISoldier::IsOhCrap() const {
    const int p = human ? human->GetIdlePosture() : 0;
    switch (p) {
    case 10: case 0xd: case 0xb: case 0xe: case 9: case 0xc: case 0xf: case 0x10: case 0x11: case 0x12: case 0x1f:
    case 0x1c: return true;
    default: return false;
    }
}

// 0x24b1e0
bool CAISoldier::IsShifting() const {
    const int p = human ? human->GetIdlePosture() : 0;
    return unsigned(p - 5) <= 3u || p == 0xd || p == 0xe;
}

// 0x24b628: 0 prone, 1 kneeling, 2 standing (an "oh crap" stand counts as kneeling unless shifting)
int CAISoldier::GetPostureHeight() const {
    if (IsProne()) return 0;
    if (IsKneeling()) return 1;
    if (!IsStanding(*this)) return 2;
    if (!IsOhCrap()) return 2;
    return IsShifting() ? 2 : 1;
}

// 0x24e8f0: SYNC_TIME x {0, 3, 1, 2, 0, 0}[role] x 0.25
float CAISoldier::CalcDesyncTime() const {
    static const float kRole[6] = {0.0f, 3.0f, 1.0f, 2.0f, 0.0f, 0.0f};
    const int r = unsigned(role) < 6u ? role : 0;
    return CRulesManager::Get()->syncTime * kRole[r] * 0.25f;
}

// 0x246d08: within r in x / z
bool CAISoldier::CloseToPoint(const Vec3& a, const Vec3& b, float r) {
    const float dx = a.x - b.x, dz = a.z - b.z;
    return std::sqrt(dx * dx + 0.0f + dz * dz) <= r;
}

// ---- CAITeamGetLOSAction

bool CAITeamGetLOSAction::Setup(CAITeam& t, const Vec3* pts, const int* asg, uint16_t st, bool b1, const Vec3* p,
                                bool b3, bool b5, bool b6, int movePosture, float cos, bool b7, bool b8, bool b9,
                                bool b10, const CAIFormation* arrival) {
    if (!CAISequenceAction::Setup(AIActorRef{nullptr, &t}, st, 0)) return false;
    bits = (bits & 0xfffff800u) | (uint32_t(b1) << 1) | (uint32_t(b3) << 3) | (uint32_t(b5) << 5) |
           (uint32_t(b6) << 6) | (uint32_t(b7) << 7) | (uint32_t(b8) << 8) | (uint32_t(b9) << 9) |
           (uint32_t(b10) << 10);
    team = &t;
    cosine = cos;
    posture = movePosture;
    count = 0;
    first = nullptr;
    if (p) {
        bits |= 4;
        pos = *p;
        // (+0x14c = the team leader's GetWorldPos y)
        if (t.leader) pos.y = t.leader->GetWorldPos().y;
    }
    if (!(bits & 4)) bits &= ~0x40u;
    if (arrival) {
        formation = *arrival;
        bits |= 0x10;
    }
    for (int i = 0; i < 5; ++i) {
        if (i < 4) bySlot[i] = nullptr;
        points[i] = pts[i];
        assign[i] = asg[i];
        pred[i] = Prediction{};
    }
    flags |= kWaitLateSetup;
    cflags |= 2;
    if (bits & 0x200) t.flags13c |= 4;
    return true;
}

CAITeamGetLOSAction::Prediction* CAITeamGetLOSAction::FindPrediction(const CAISoldier* s) {
    for (Prediction& p : pred)
        if (p.soldier == s) return &p;
    return nullptr;
}

void CAITeamGetLOSAction::SetFuturePos(const CAISoldier* s, const Vec3& p) {
    Prediction* q = FindPrediction(s);
    q->pos = p;
    q->have = true;
}

void CAITeamGetLOSAction::SetFutureHeight(const CAISoldier* s, int h) {
    Prediction* q = FindPrediction(s);
    q->height = h;
    q->have = true;
}

void CAITeamGetLOSAction::SetFutureDir(const CAISoldier* s, const Vec3& d) {
    Prediction* q = FindPrediction(s);
    q->dir = d;
    q->have = true;
}

void CAITeamGetLOSAction::LateSetup() {
    CAIAction::LateSetup();
    if (bits & 0x40) avoider.Setup(team, pos, formation, nullptr);
    // the aim's ray: from the first target point away from the team, 1000 times the centroid's distance
    Vec3 c{};
    float n = 0.0f;
    for (CAISoldier* s : team->soldiers) {
        const Vec3 f = s->GetFeetPos();
        c.x += f.x, c.y += f.y, c.z += f.z;
        n += 1.0f;
    }
    const float inv = 1.0f / n;
    c = {c.x * inv, c.y * inv, c.z * inv};
    const Vec3& t1 = points[1];
    const Vec3 d = c - t1;
    const Vec3 far{c.x + d.x * 1000.0f, c.y + d.y * 1000.0f, c.z + d.z * 1000.0f};
    // CList<CAISoldier*>::InsertSortedPtr 0x49c4f8 on the soldiers' +0x18 key: ascending, a tie after the others
    struct Entry {
        CAISoldier* s;
        float key;
    };
    std::vector<Entry> order;
    int slot = 0;
    for (CAISoldier* s : team->soldiers) {
        // 0x274070 ranks a fixed formation by arrival slot, a free search by current feet.
        const Vec3 f = (bits & 0x90) == 0x10 && s->slot < 5
            ? formation.anchor + formation.offsets[s->slot] : s->GetFeetPos();
        float key = 1e36f;
        if (s->ShouldEngage()) {
            const Vec3 q = SegmentClosest(f, far, t1);
            const Vec3 e = t1 - q;
            key = e.x * e.x + e.y * e.y + e.z * e.z;
        }
        size_t at = order.size();
        for (size_t i = 0; i < order.size(); ++i)
            if (key < order[i].key) {
                at = i;
                break;
            }
        order.insert(order.begin() + long(at), Entry{s, key});
        if (slot < 5) pred[slot].soldier = s;
        ++slot;
    }
    uint16_t k = 0;
    for (const Entry& e : order) {
        CAISoldier* s = e.s;
        if (!s->ShouldEngage() || ((s->flags98 >> 31) & 1)) continue;
        bySlot[assign[k]] = s;
        auto a = std::make_unique<CAISoldierGetLOSAction>();
        CAISoldierGetLOSAction* p = a.get();
        if (!p->Setup(*s, points[1 + assign[k]], this, first, k, (bits >> 1) & 1, (bits & 4) ? &pos : nullptr,
                      (bits >> 3) & 1, (bits >> 5) & 1, posture, cosine, (bits >> 7) & 1, (bits >> 7) & 1,
                      (bits >> 8) & 1, true, false, (bits >> 10) & 1)) {
            Finish(false);
            return;
        }
        AddSubAction(std::move(a));
        if (k == 0) first = s;
        ++k;
    }
    count = k;
}

// GetPredictedPositionList 0x274818 includes all five marked slots.
static std::vector<Vec3> PredictedPositions(const CAITeamGetLOSAction* action) {
    std::vector<Vec3> result;
    if (action)
        for (const auto& prediction : action->pred)
            if (prediction.have) result.push_back(prediction.pos);
    return result;
}

// 0x273c20. Measure from point zero, even though the path faces point one.
Vec3 CAITeamGetLOSAction::FindRearPosition(CAISoldier* s) {
    const Vec3 feet = s->GetFeetPos();
    // The team test is an axis-aligned box, unlike BringUpRear's horizontal radius.
    if (!(bits & 4) && team->leader) {
        const auto delta = feet - team->leader->GetFeetPos();
        if (std::abs(delta.x) <= 5 && std::abs(delta.y) <= 5 && std::abs(delta.z) <= 5 &&
            CRulesManager::Get()->GetTotalCoverage(*s, nullptr, CAIManager::Get()->AllSoldiers()) != 1)
            return feet;
    }

    const Prediction* rear = nullptr;
    float farthest = -1;
    for (const auto* member : team->soldiers) {
        if (member == s) continue;
        const auto* prediction = FindPrediction(member);
        if (!prediction || !prediction->have) continue;
        const float distance = Len(prediction->pos - points[0]);
        if (distance > farthest) {
            farthest = distance;
            rear = prediction;
        }
    }
    if (!rear) return feet;
    Vec3 anchor = rear->pos + FlatDir(rear->pos - points[0]);
    if (!CAICellmap::Get()->GetCell(anchor)) anchor = rear->pos;
    return s->FindTarget(anchor, CAITuning::Get()->formationLineformationspacing, PredictedPositions(this));
}

void CAITeamGetLOSAction::MidSetup() {
    CAICompoundAction::MidSetup();
    for (CAISoldier* s : team->soldiers) {
        if (s->ShouldEngage() || ((s->flags98 >> 31) & 1)) continue;
        const Vec3 rear = FindRearPosition(s);
        const Vec3 facing = FlatDir(points[1] - rear);
        auto a = std::make_unique<CAISoldierPathAction>();
        CAIAction* p = a.get();
        if (!a->Setup(0.0f, *s, rear, {facing.x, 0.0f, facing.z}, 1, 2, 0, 0, false, nullptr, 0)) {
            Finish(true);
            return;
        }
        AddSubAction(std::move(a));
        p->flags |= kNoStep;
    }
}

bool CAITeamGetLOSAction::Update(float dt) {
    if (!CAISequenceAction::Update(dt)) return false;
    bits |= 1;
    if (!(flags & kLateSetupDone)) LateSetup();
    if (step == uint16_t(count + start) && !(cflags & 1)) MidSetup();
    avoider.Update(dt);
    return !Finished();
}

void CAITeamGetLOSAction::Finish(bool cancelled) {
    CAICompoundAction::Finish(cancelled);
    team->flags13c &= ~4u;
}

// ---- CAISoldierGetLOSAction

bool CAISoldierGetLOSAction::Setup(CAISoldier& s, const Vec3& t, CAITeamGetLOSAction* tl, CAISoldier* fs,
                                   uint16_t idx, bool b0, const Vec3* p, bool b1, bool b3, int movePosture, float cos,
                                   bool b8, bool b9, bool b10, bool b11, bool b12, bool b13) {
    if (!CAICompoundAction::Setup(AIActorRef{&s, nullptr}, idx, 0)) return false;
    soldier = &s;
    teamLos = tl;
    firstSoldier = fs;
    index = fs ? float(idx) : 0.0f;
    // Team orders use the pool. Individual orders use the soldier's own cone.
    bits = (bits & ~0xffu) | uint32_t(b0) | (uint32_t(b1) << 1) | (uint32_t(b3) << 3) | (tl ? 0x40u : 0u);
    this->movePosture = movePosture;
    stopPosture = 3;
    facing = {};
    desync = s.CalcDesyncTime();
    bits = (bits & ~0x3f00u) | (uint32_t(b8) << 8) | (uint32_t(b9) << 9) | (uint32_t(b10) << 10) |
           (uint32_t(b11) << 11) | (uint32_t(b12) << 12) | (uint32_t(b13) << 13);
    cosine = cos;
    target = t;
    if (p) {
        bits |= 4;
        pos = *p;
        firstPos = *p;
    }
    if (tl && (tl->bits & 0x10) && s.slot < 5) {
        pos5c = tl->formation.anchor + tl->formation.offsets[s.slot];
        dir68 = tl->formation.facings[s.slot];
        bits |= 0x30;
    }
    pathAction = nullptr;
    cflags |= 2;
    return true;
}

bool CAISoldierGetLOSAction::PosValid(const Vec3& p, bool mates, bool fallback, int* posture) {
    *posture = 3;
    if (firstSoldier && 6.0f < Len(p - firstPos)) return false;
    const bool particles = !((bits >> 12) & 1);
    // standing: from 1.5 m (the height itself, not above the point), wide
    const bool standLos = soldier->HaveLOS(target, {p.x, 1.5f, p.z}, true, particles);
    CCoverZone* zone = nullptr;
    if (3 <= CRulesManager::Get()->GetCoverage(p, target, soldier, &zone) && zone) {
        // CCoverZone::GetEdge 0x1a00e8: the zone's edge at the point; a wall of 1 .. 9.9 m (typeBits bit 6) makes the
        // standing posture the one to fire over it when the standing line is clear
        const CAICellEdge* edge = zone->GetEdge(p);
        const bool wall = edge && ((edge->typeBits >> 6) & 1) && edge->typeParm < 9.9f && 1.0f < edge->typeParm;
        if (standLos) *posture = wall ? 1 : 3;
    }
    if (*posture == 3) {
        // kneeling: from 1.1 m
        if (!soldier->HaveLOS(target, {p.x, 1.1f, p.z}, (bits >> 9) & 1, particles)) {
            if (!standLos) return fallback;
            *posture = 1;
        }
    }
    // (bit 10: CAISoldier::HaveRoomForProne 0x24b6a0 lets the soldier go prone: no ported caller sets it)
    if (soldier->IsProne()) *posture = 4;
    CAICellmap* cm = CAICellmap::Get();
    CAICell* cell = cm->GetCell(p);
    if (!cell) return false;
    CAICellmap::EdgeData ed;
    if (cm->GetEdgeDataNearPoint(p, nullptr, cell, &ed) &&
        ed.distance < CAITuning::Get()->formationEdgeselectionsnapdistance - 0.1f)
        return false;
    if (!soldier->cacheCell) return false;
    if (cell->IsIndoor() != soldier->cacheCell->IsIndoor()) return false;
    CAITeam* t = soldier->ActiveTeam();
    if (!t) return true;
    // CAITeam::GetSoldiersDeep 0x251ca0
    for (CAISoldier* m : t->soldiers) {
        if (m == soldier || !m->ShouldEngage()) continue;
        Vec3 mp;
        if (teamLos && teamLos->CanPredict(m)) {
            if (!teamLos->HavePrediction(m)) continue;
            mp = teamLos->GetFuturePos(m);
        } else {
            mp = m->GetWorldPos();
        }
        const int mh = (teamLos && teamLos->CanPredict(m)) ? teamLos->GetFutureHeight(m) : m->GetPostureHeight();
        const Vec3 toMate = FlatDir(mp - p);
        const Vec3 toTarget = FlatDir(target - p);
        if (Len(p - mp) < CAITuning::Get()->formationLineformationspacing - 0.1f) return fallback;
        const float dot = toTarget.x * toMate.x + toTarget.y * toMate.y + toTarget.z * toMate.z;
        const bool inLine =
            CAISoldier::GetFratricideDot(p, mp) - 0.1f < dot && Len(p - mp) < kFratricideRange;
        if (!inLine) continue;
        if (((bits >> 10) & 1) && *posture == 4) return true;
        const int mine = soldier->GetPostureHeight();
        if (mh < mine) {
            *posture = (1 < soldier->GetPostureHeight() || *posture == 1) ? 1 : 3;
        } else {
            if (1 < mh) return fallback;
            if (mh == 1 || *posture == 1) *posture = 1;
            else *posture = 3;
        }
    }
    if (mates) {
        // the teammates whose predicted place and facing put this point in their line of fire
        for (CAISoldier* m : t->soldiers) {
            if (m == soldier || !m->ShouldEngage() || !teamLos) continue;
            if (!teamLos->CanPredict(m) || !teamLos->HavePrediction(m)) continue;
            const Vec3 mp = teamLos->GetFuturePos(m);
            const int mh = teamLos->GetFutureHeight(m);
            const Vec3 md = teamLos->GetFutureDir(m);
            const Vec3 fromMate = FlatDir(p - mp);
            const float dot = md.x * fromMate.x + md.y * fromMate.y + md.z * fromMate.z;
            if (CAISoldier::GetFratricideDot(p, mp) - 0.1f < dot && (*posture != 3 || mh < 2) &&
                (*posture != 4 || mh < 1))
                return fallback;
        }
    }
    return true;
}

bool CAISoldierGetLOSAction::FindPos(Vec3* out, int* posture) {
    const float fromFirst = firstSoldier ? Len(pos - firstPos) : 0.0f;
    Vec3 c = pos;
    if ((bits & 0x104) == 4) {
        if (bits & 0x10) {
            PosValid(pos5c, false, true, posture);
            *out = pos5c;
            return true;
        }
        return false;
    }
    if (6.0f < fromFirst) {
        // from the first soldier's place, `index` metres further from the target
        const Vec3 d = FlatDir(firstPos - target);
        c = {d.x * index + firstPos.x, index * 0.0f + firstPos.y, d.z * index + firstPos.z};
    }
    const Vec3 r = c - target;
    const float dist = Len(r);
    if (dist < 1.0f) return false;
    // Zero_asin / MMI::Trig_Atan; the VU0 sine / cosine (vcallms 0xd88) as sinf / cosf
    const float step = scene::det::Asin(CAITuning::Get()->formationLineformationspacing * 0.25f / dist);
    const float limit = scene::det::Atan(7.0f / dist);
    float a = step;
    // (the debug point list of CAIManager +0x90 for its watched soldier +0x98: not kept)
    for (;;) {
        for (int i = 0; i < 2; ++i) {
            const float s = scene::det::Sin(a), co = scene::det::Cos(a);
            const Vec3 q{(c.x - target.x) * co + (c.z - target.z) * s + target.x, (c.y - target.y) + target.y,
                         -(c.x - target.x) * s + (c.z - target.z) * co + target.z};
            *posture = -1;
            if (PosValid(q, true, false, posture)) {
                *out = q;
                return true;
            }
            a = -a;
        }
        a += step;
        if (!(a <= limit)) break;
    }
    return false;
}

// 0x2601a0. A formation slot overrides both the distance check and ring search.
bool CAISoldierGetLOSAction::BringUpRear(Vec3* p, Vec3* f) {
    const Vec3 feet = soldier->GetFeetPos();
    CAISoldier* lead = firstSoldier ? firstSoldier : (soldier->ActiveTeam() ? soldier->ActiveTeam()->leader : nullptr);
    const float r = firstSoldier ? index : 6.0f;
    const Vec3 lp = (bits & 4) ? pos : (lead ? lead->GetFeetPos() : feet);
    if (!(bits & 0x10) && CAISoldier::CloseToPoint(feet, lp, r)) {
        *p = feet;
        *f = soldier->GetStopFacing();
        return true;
    }
    *p = (bits & 0x10) ? pos5c : soldier->FindTarget(lp, r, PredictedPositions(teamLos));
    const int idle = soldier->ChooseStopPosture(4, nullptr, 1, false, *p);
    *f = (bits & 0x20) ? dir68 : FlatDir(target - soldier->GetWorldPos());
    auto path = std::make_unique<CAISoldierPathAction>();
    const int move = soldier->ShouldEngage() ? movePosture : 1;
    if (!path->Setup(0, *soldier, *p, *f, move, idle, 0, 0, false, teamLos, 4)) return false;
    pathAction = path.get();
    AddSubAction(std::move(path));
    return true;
}

void CAISoldierGetLOSAction::MidSetup() {
    CAICompoundAction::MidSetup();
    if (!(bits & 4)) {
        pos = soldier->GetWorldPos();
        firstPos = firstSoldier ? firstSoldier->GetWorldPos() : Vec3{};
    }
    if (!soldier->ShouldEngage()) {
        soldier->SetStopFacing(soldier->GetStopFacing());
        return;
    }
    // 0x25f700. Use the same assignment for the position search and
    // point fire. A lone member falls back to the cone from +0x38.
    const auto& tracker = soldier->threatTracker;
    const bool pool = bits & 0x40;
    const bool solo = soldier->ActiveTeam() && soldier->ActiveTeam()->GetSoldierCount(false) < 2;
    const CAIThreat* contact = nullptr;
    if (pool) contact = solo ? tracker.ChooseLDRThreat(*soldier)
                             : tracker.ChooseThreatInArcFromPool(cosine, *soldier, false);
    if (!contact && (!pool || solo))
        contact = tracker.ChooseThreatInArc(cosine, Normalised(target - soldier->GetWorldPos()), pos);
    if (contact) target = contact->lastKnown;
    Vec3 at = pos;
    bool covered = false;
    if (bits & 2) {
        // MidSetup 0x25f700: in cover (3 and more) against the point, the soldier keeps his spot when his own cover is a low
        // wall (or another zone he occupies at a low wall covers him) and that zone covers him; else bit 1 goes
        auto& rules = *CRulesManager::Get();
        const Vec3 world = soldier->GetWorldPos();
        CCoverZone* zone = nullptr;
        if (rules.GetCoverage(world, target, soldier, &zone) < 3 || !zone) {
            bits &= ~2u;
        } else {
            std::vector<CCoverZone*> occupied;
            rules.GetOccupiedCover(*soldier, &occupied);
            bool lowWallCover = false;
            for (CCoverZone* other : occupied) {
                const CAICellEdge* edge = other->GetEdge(world);
                if (edge && edge->IsLowWall() && rules.HaveCoverFrom(world, target, *other, soldier)) {
                    lowWallCover = true;
                    break;
                }
            }
            const CAICellEdge* own = zone->GetEdge(world);
            if (((own && own->IsLowWall()) || lowWallCover) && rules.HaveCoverFrom(world, target, *zone, soldier)) {
                covered = true;
                at = soldier->GetFeetPos();
            } else {
                bits &= ~2u;
            }
        }
    }
    int posture = -1;
    if (!(bits & 4)) {
        const bool fb = (bits & 2) ? covered : false;
        if (PosValid(at, false, fb, &posture)) {
            stopPosture = posture;
            const uint32_t was = bits;
            bits |= 0x80;
            // (MidSetup) in cover under fire: the over-cover idles (an oh-crap soldier keeps his idle)
            if ((was & 2) && soldier->IsUnderFire()) {
                if (soldier->IsOhCrap()) stopPosture = soldier->human ? soldier->human->GetIdlePosture() : posture;
                else stopPosture = posture == IDLE_STD_SIGHT ? IDLE_STD_SIGHT_OC : posture == IDLE_PRN ? IDLE_PRN : IDLE_KNL_SIGHT_OC;
            }
            facing = Normalised(target - at);
            return;
        }
        if (!(bits & 0x100)) {
            Finish(true);
            return;
        }
    }
    posture = -1;
    Vec3 dest;
    if (!FindPos(&dest, &posture)) {
        Vec3 bp, bf;
        if (!BringUpRear(&bp, &bf)) {
            Finish(true);
            return;
        }
        if (teamLos) {
            teamLos->SetFutureHeight(soldier, soldier->GetPostureHeight());
            teamLos->SetFuturePos(soldier, bp);
            teamLos->SetFutureDir(soldier, bf);
        }
    } else {
        Vec3 dir = FlatDir(target - dest);
        dir = {dir.x, dir.y * 0.0f, dir.z};
        if ((bits & 0x2120) == 0x2020) dir = dir68;
        auto a = std::make_unique<CAISoldierPathAction>();
        CAISoldierPathAction* pa = a.get();
        if (!pa->Setup(soldier->CalcDesyncTime(), *soldier, dest, dir, movePosture, posture, 0, 0, false, teamLos,
                       0)) {
            Finish(true);
            return;
        }
        AddSubAction(std::move(a));
        if (teamLos) {
            teamLos->SetFutureHeight(soldier, posture == 1 ? 2 : int(posture == 3));
            teamLos->SetFuturePos(soldier, dest);
            teamLos->SetFutureDir(soldier, dir);
        }
    }
    if (bits & 0x800) flags |= kNoStep;
}

bool CAISoldierGetLOSAction::Update(float dt) {
    if (!(bits & 0x80)) {
        if (!CAICompoundAction::Update(dt)) return false;
    }
    if ((!pathAction || pathAction->Finished()) && !(cflags & 1)) MidSetup();
    if (bits & 0x80) {
        desync -= dt;
        if (desync <= 0.0f) {
            soldier->SetStopPosture(stopPosture, false, true);
            CAIScannerScan(*soldier, facing, false, true, true, false);
            if (teamLos) {
                teamLos->SetFutureHeight(soldier, soldier->GetPostureHeight());
                teamLos->SetFuturePos(soldier, soldier->GetFeetPos());
                teamLos->SetFutureDir(soldier, facing);
            }
            Finish(true);
        }
    }
    return !Finished();
}

}  // namespace fsw::game
