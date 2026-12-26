#include "dev_switch.h"
#include "managers/cheat_code_manager.h"
#include "game/dev_protection.h"
#include "game/rules_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "network/session.h"
#include "ui/profile.h"
#include "utility/zero_file.h"
#include "zero/random.h"

namespace fsw::game {

CRulesManager* CRulesManager::Get() {
    static CRulesManager m;
    return &m;
}

namespace {
using scene::Vec3;

Vec3 Horizontal(Vec3 v) {
    v.y = 0;
    return v;
}

float SegmentDistanceSquared(const Vec3& point, const Vec3& start, const Vec3& end) {
    const Vec3 segment = end - start;
    const float length = scene::Dot(segment, segment);
    const float along = length > 0 ? std::clamp(scene::Dot(point - start, segment) / length, 0.0f, 1.0f) : 0.0f;
    const Vec3 offset = point - (start + segment * along);
    return scene::Dot(offset, offset);
}

float CoverDistanceSquared(const Vec3& from, const Vec3& target, const CCoverZone& zone) {
    const Vec3 a = Horizontal(from), b = Horizontal(target);
    const Vec3 left = Horizontal(zone.a), right = Horizontal(zone.b);
    const float leftSide = scene::Cross(b - a, left - a).y;
    const float rightSide = scene::Cross(b - a, right - a).y;
    const float nearSide = scene::Cross(right - left, a - left).y;
    const float farSide = scene::Cross(right - left, b - left).y;
    if (leftSide * rightSide < 0 && nearSide * farSide < 0) return 0;
    return std::min({SegmentDistanceSquared(a, left, right), SegmentDistanceSquared(b, left, right),
                     SegmentDistanceSquared(left, a, b), SegmentDistanceSquared(right, a, b)});
}

struct Token {
    const char* name;
    bool isFloat;
    void* field;
    float def;
};

const CAISoldier* ShotTarget(const CAISoldier& shooter, const CAISoldier* requested) {
    if (requested) return requested;
    const CAIThreat* threat = shooter.threatTracker.ChooseThreat();
    return threat ? threat->target : nullptr;
}

float ConfiguredChance(float chance) {
    return chance == -1.0f ? 100.0f : chance;
}
}  // namespace

// (the constructor 0x1985b0 leaves the fields to Load; the port starts from Load's defaults)
CRulesManager::CRulesManager() {
    Read(nullptr);
    m_roundTimeLeft = roundTime;
    m_syncTimeLeft = syncTime;
}

bool CRulesManager::Load() {
    ZeroFile f("rules.ini", "rb");
    const bool loaded = f.IsOpen();
    if (loaded) Read(&f);
    m_round = 0;
    m_syncCount = 0;
    m_roundTimeLeft = roundTime;
    m_syncTimeLeft = syncTime;
    return loaded;
}

void CRulesManager::AdvanceRoundClock(float dt) {
    m_roundTimeLeft -= dt;
    if (m_roundTimeLeft <= 0) {
        ++m_round;
        m_roundTimeLeft += roundTime;
    }
    // 0x19c8c8 advances the two clocks independently, once per update.
    m_syncTimeLeft -= dt;
    if (m_syncTimeLeft <= 0) {
        ++m_syncCount;
        m_syncTimeLeft += syncTime;
    }
}

bool CRulesManager::Synced(uint32_t& previous) const {
    if (previous >= m_syncCount) return false;
    previous = m_syncCount;
    return true;
}

// 0x19c750: a new round releases non-US shooters immediately. US shooters can stagger
// their round within the first half of its period, drawing once when they observe it.
bool CRulesManager::NextRound(uint32_t& previousRound, float dt, CAISoldier& shooter, bool stagger,
                              ZeroRandom& random) const {
    stagger = stagger && shooter.side == 0;
    if (previousRound < m_round) {
        previousRound = m_round;
        if (!stagger) return true;
        shooter.firingRoundDelay = random.GetRandFloat() * roundTime * 0.5f;
        return false;
    }
    if (stagger && shooter.firingRoundDelay > 0) {
        shooter.firingRoundDelay -= dt;
        if (shooter.firingRoundDelay <= 0) {
            shooter.firingRoundDelay = 0;
            return true;
        }
    }
    return false;
}

void CRulesManager::Read(ZeroFile* f) {
    const Token kTokens[] = {
        {"ROUND_TIME", true, &roundTime, 0.5f},
        {"SYNC_TIME", true, &syncTime, 1.0f},
        {"FIRING_SUPPRESSION_BURSTSIZE", false, &firingSuppressionBurstsize, 5},
        {"FIRING_POINT_BURSTSIZE", false, &firingPointBurstsize, 1},
        {"VFR_DETECTIONRADIUS", true, &vfrDetectionradius, 1.0f},
        {"VFR_TIMEWINDOW", true, &vfrTimewindow, 1.0f},
        {"VFR_DUCKTHRESHOLD", true, &vfrDuckthreshold, 1.0f},
        {"COVER_PROXIMITYTHRESHOLD", true, &coverProximitythreshold, 1.0f},
        {"COVER_ANGLETHRESHOLD_DOT_US", true, &coverAnglethresholdDotUs, 0.1f},
        {"COVER_ANGLETHRESHOLD_DOT_OPFOR", true, &coverAnglethresholdDotOpfor, 0.1f},
        {"COVER_PROTECTION_PRONE", true, &coverProtectionProne, 60.0f},
        {"COVER_PROTECTION_PARTIAL", true, &coverProtectionPartial, 80.0f},
        {"COVER_PROTECTION_FULL", true, &coverProtectionFull, 100.0f},
        {"COVER_PROTECTION_DEPTH", true, &coverProtectionDepth, 0.5f},
        {"HITPROB_SOLDIERS_EASY", true, &hitprobSoldiersEasy, 0.4f},
        {"HITPROB_OPFOR_EASY", true, &hitprobOpforEasy, 0.2f},
        {"HITPROB_CIVILIAN_EASY", true, &hitprobCivilianEasy, 0.1f},
        {"HITPROB_SOLDIERS_HARD", true, &hitprobSoldiersHard, 0.4f},
        {"HITPROB_OPFOR_HARD", true, &hitprobOpforHard, 0.2f},
        {"HITPROB_CIVILIAN_HARD", true, &hitprobCivilianHard, 0.1f},
        {"HITPROB_SOLDIERS_IRON", true, &hitprobSoldiersIron, 0.4f},
        {"HITPROB_OPFOR_IRON", true, &hitprobOpforIron, 0.2f},
        {"HITPROB_CIVILIAN_IRON", true, &hitprobCivilianIron, 0.1f},
        {"HITPROB_SMOKE", true, &hitprobSmoke, 0.4f},
        {"HITPROB_INJURED", true, &hitprobInjured, 0.5f},
        {"HITPROB_MEDRANGE", true, &hitprobMedrange, 0.2f},
        {"HITPROB_LONGRANGE", true, &hitprobLongrange, 0.05f},
        {"HITPROB_SLOPPY", true, &hitprobSloppy, 0.5f},
        {"INJURY_CHANCE_DEAD_EASY", true, &injuryChanceDeadEasy, 20.0f},
        {"INJURY_CHANCE_INCAP_EASY", true, &injuryChanceIncapEasy, 40.0f},
        {"INJURY_CHANCE_WOUNDED_EASY", true, &injuryChanceWoundedEasy, 50.0f},
        {"INJURY_CHANCE_INJURED_EASY", true, &injuryChanceInjuredEasy, 75.0f},
        {"INJURY_CHANCE_DEAD_HARD", true, &injuryChanceDeadHard, 20.0f},
        {"INJURY_CHANCE_INCAP_HARD", true, &injuryChanceIncapHard, 40.0f},
        {"INJURY_CHANCE_WOUNDED_HARD", true, &injuryChanceWoundedHard, 50.0f},
        {"INJURY_CHANCE_INJURED_HARD", true, &injuryChanceInjuredHard, 75.0f},
        {"INJURY_CHANCE_DEAD_IRON", true, &injuryChanceDeadIron, 20.0f},
        {"INJURY_CHANCE_INCAP_IRON", true, &injuryChanceIncapIron, 40.0f},
        {"INJURY_CHANCE_WOUNDED_IRON", true, &injuryChanceWoundedIron, 50.0f},
        {"INJURY_CHANCE_INJURED_IRON", true, &injuryChanceInjuredIron, 75.0f},
        {"INJURY_MODIFIER_OPFOR", true, &injuryModifierOpfor, 1.0f},
        {"RANGE_SHORT", true, &rangeShort, 15.0f},
        {"RANGE_MEDIUM", true, &rangeMedium, 30.0f},
        {"DUCKTIME_UNDERFIRE", true, &ducktimeUnderfire, 3.0f},
        {"DUCKTIME_ENGAGED", true, &ducktimeEngaged, 6.0f},
        {"DUCKCHANCE_UNDERFIRE", true, &duckchanceUnderfire, 50.0f},
        {"DUCKCHANCE_ENGAGED", true, &duckchanceEngaged, 70.0f},
        {"ATTACKWINDOW_UNDERFIRE", true, &attackwindowUnderfire, 2.0f},
        {"ATTACKWINDOW_ENGAGED", true, &attackwindowEngaged, 2.0f},
        {"SECURETIMERLOW_EASY", true, &securetimerlowEasy, 60.0f},
        {"SECURETIMERHIGH_EASY", true, &securetimerhighEasy, 360.0f},
        {"SECURETIMERLOW_HARD", true, &securetimerlowHard, 30.0f},
        {"SECURETIMERHIGH_HARD", true, &securetimerhighHard, 120.0f},
        {"COVERDAMAGE_POINT", true, &coverdamagePoint, 2.0f},
        {"COVERDAMAGE_SUPPRESS", true, &coverdamageSuppress, 4.0f},
        {"AMMO_M4_EASY", false, &ammoM4Easy, 0},
        {"AMMO_M4_HARD", false, &ammoM4Hard, 0},
        {"AMMO_SAW_EASY", false, &ammoSawEasy, 0},
        {"AMMO_SAW_HARD", false, &ammoSawHard, 0},
        {"AMMO_M203_EASY", false, &ammoM203Easy, 0},
        {"AMMO_M203_HARD", false, &ammoM203Hard, 0},
        {"AMMO_HANDGRENADE_EASY", false, &ammoHandgrenadeEasy, 0},
        {"AMMO_HANDGRENADE_HARD", false, &ammoHandgrenadeHard, 0},
        {"AMMO_SMOKEGRENADE_EASY", false, &ammoSmokegrenadeEasy, 0},
        {"AMMO_SMOKEGRENADE_HARD", false, &ammoSmokegrenadeHard, 0},    };
    for (const Token& t : kTokens) {
        bool read = false;
        if (f) {
            read = t.isFloat ? f->ReadSectionToken("[Rules]", t.name, " = %f", static_cast<float*>(t.field)) != 0
                             : f->ReadSectionToken("[Rules]", t.name, " = %d", static_cast<int*>(t.field)) != 0;
        }
        if (!read) {
            if (t.isFloat) *static_cast<float*>(t.field) = t.def;
            else *static_cast<int*>(t.field) = int(t.def);
        }
    }
}

CRulesCache CRulesCache::s_caches[2];

CRulesCache* CRulesCache::Get() {
    return &s_caches[s_pictures > 0];
}

bool CRulesCache::CoverCacheQuery(const Vec3& from, const Vec3& target, const CAISoldier* s, CCoverZone** zone,
                                  int* rating) {
    bool hit = false;
    for (Entry& e : m_cover) {
        if (!e.valid || !(e.from.x == from.x && e.from.y == from.y && e.from.z == from.z) ||
            !(e.target.x == target.x && e.target.y == target.y && e.target.z == target.z) || e.soldier != s)
            continue;
        *rating = e.rating;
        *zone = e.zone;
        e.touched = ++m_clock;
        hit = true;
    }
    return hit;
}

void CRulesCache::CacheCoverCalculation(const Vec3& from, const Vec3& target, const CAISoldier* s, CCoverZone* zone,
                                        int rating) {
    Entry* slot = nullptr;
    uint64_t oldest = UINT64_MAX;
    for (Entry& e : m_cover) {
        if (!e.valid) {
            slot = &e;
            break;
        }
        if (e.touched < oldest) oldest = e.touched, slot = &e;
    }
    *slot = {from, target, s, zone, rating, ++m_clock, true};
}

void CRulesCache::Flush() {
    for (CRulesCache& cache : s_caches)
        for (Entry& e : cache.m_cover) e.valid = false;
}

int CRulesCache::ValidEntries() const {
    return int(std::count_if(std::begin(m_cover), std::end(m_cover), [](const Entry& e) { return e.valid; }));
}

// 0x19e1d8 asks the rules cache first and stores what it worked out there.
int CRulesManager::GetCoverage(const Vec3& from, const Vec3& target, const CAISoldier* s, CCoverZone** zone) const {
    if (zone) *zone = nullptr;
    CCoverZone* found = nullptr;
    int rating = 1;
    auto* cache = CRulesCache::Get();
    if (cache->CoverCacheQuery(from, target, s, &found, &rating)) {
        if (zone) *zone = found;
        return rating;
    }
    rating = ComputeCoverage(from, target, s, &found);
    if (zone) *zone = found;
    cache->CacheCoverCalculation(from, target, s, found, rating);
    return rating;
}

// 0x19e1d8 without a cache hit: a soldier standing within 0.4 of `from` is asked for the cover he occupies
// (GetOccupiedCover), any other point for the cover list around it (radius 0); the first zone with the best rating
// wins (a destroyed degradable object, health 0, still gives partial cover).
int CRulesManager::ComputeCoverage(const Vec3& from, const Vec3& target, const CAISoldier* s, CCoverZone** zone) const {
    *zone = nullptr;
    std::vector<CCoverZone*> list;
    if (s && CAISoldier::CloseToPoint(s->GetFeetPos(), from, 0.4f)) GetOccupiedCover(*s, &list);
    else GetCoverList(from, 0.0f, &list);
    int best = 1;
    for (CCoverZone* cover : list) {
        if (!HaveCoverFrom(from, target, *cover, s)) continue;
        const int rating = cover->health == 0.0f ? 3 : 4;
        if (best < rating) {
            best = rating;
            *zone = cover;
        }
    }
    return best;
}

void CRulesManager::GetCoverList(const Vec3& point, float radius, std::vector<CCoverZone*>* out) const {
    out->clear();
    CAICellmap& map = *CAICellmap::Get();
    CAICellmap::EdgeData nearest;
    if (!map.GetEdgeDataNearPoint(point, nullptr, nullptr, &nearest) || !nearest.edge) return;
    const float reach = coverProximitythreshold + radius;
    if (!(nearest.distance <= reach)) return;
    const CAICell* cell = nearest.edge->GetParentCell(&point);
    if (!cell) return;
    const Vec3 p = Horizontal(point);
    // the full edge list head first, each zone pushed at the list's head: the list runs the other way
    for (auto it = cell->fullEdges.rbegin(); it != cell->fullEdges.rend(); ++it) {
        const CAICellEdge& edge = **it;
        if (edge.Distance(p) < reach && edge.coverZone) out->push_back(edge.coverZone);
    }
}

void CRulesManager::GetOccupiedCover(const CAISoldier& soldier, std::vector<CCoverZone*>* out) const {
    GetCoverList(soldier.GetFeetPos() + soldier.coverOffset, soldier.coverRadius, out);
}

bool CRulesManager::HaveCoverFrom(const Vec3& from, const Vec3& target, const CCoverZone& zone,
                                  const CAISoldier* s) const {
    const float depth = coverProtectionDepth + (s ? s->coverRadius : 0.0f);
    const float distance = std::sqrt(CoverDistanceSquared(from, target, zone));
    if (!(distance < depth)) return false;
    if (!(0.01f < distance)) return true;
    const Vec3 direction = scene::Normalize(Horizontal(from - target));
    const float alignment = std::floor(scene::Dot(direction, zone.GetNormal()) * 10.0f) * 0.1f;
    const float minDot = !s || s->side == 1 ? coverAnglethresholdDotOpfor : coverAnglethresholdDotUs;
    return minDot < alignment;
}

// CRulesManager::GetTotalCoverage 0x19e8d0. Only count observers that currently
// see this soldier. A single exposed direction beats cover from all other sides.
int CRulesManager::GetTotalCoverage(const CAISoldier& soldier, const CAITeam* team,
                                    const std::vector<CAISoldier*>& actors, CCoverZone** zone) const {
    if (zone) *zone = nullptr;
    int result = 0;
    for (auto* observer : actors) {
        if (!(observer->actorFlags & 2) || observer->IsDeadOrKnockedOut() ||
            (team && observer->team != team) || !observer->IsHostileTo(soldier)) continue;
        for (const auto& contact : observer->threatTracker.Contacts()) {
            if (contact.target != &soldier || !contact.Visible()) continue;
            CCoverZone* found = nullptr;
            const int rating = GetCoverage(soldier, *observer, &found);
            if (!result || rating < result) {
                result = rating;
                if (zone && found && (!*zone || found->health <= (*zone)->health)) *zone = found;
            }
            break;
        }
    }
    return result;
}

int CRulesManager::GetCoverage(const CAISoldier& soldier, const CAISoldier& opponent, CCoverZone** zone) const {
    return CoverageFrom(soldier, SoldierEyePos(&opponent), opponent.GetFeetPos(), zone);
}

int CRulesManager::GetCoverage(const CAISoldier& soldier, const CVehicle& opponent, CCoverZone** zone) const {
    const Vec3 root = opponent.world->World(opponent.node).Translation();
    return CoverageFrom(soldier, root + Vec3{0, 2, 0}, root, zone);
}

int CRulesManager::CoverageFrom(const CAISoldier& soldier, Vec3 eye, Vec3 feet, CCoverZone** zone) const {
    // Actor overload 0x19e3f0 exits before the prone adjustment.
    if (soldier.side == 1 && CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::NoEnemyCover)) {
        if (zone) *zone = nullptr;
        return 1;
    }
    int rating = GetCoverage(soldier.GetWorldPos(), eye, &soldier, zone);
    if (soldier.side == 1 && rating > 2 &&
        scene::Dot(soldier.GetStopFacing(), Horizontal(feet - soldier.GetFeetPos())) < 0) {
        rating = 1;
    }
    return rating == 1 && soldier.IsProne() ? 2 : rating;
}

float CRulesManager::GetHitProbability(const CAISoldier& shooter, const CAISoldier* requested,
                                       ShotConditions conditions) const {
    const CSoldier* human = shooter.human;
    if (human && (shooter.flags98 & (uint64_t{1} << 21))) return 100.0f;
    const CAISoldier* target = ShotTarget(shooter, requested);
    const float percent = human ? ConfiguredChance(human->baseHitProbability) : 100.0f;
    const int cover = target && target->human ? GetCoverage(*target, shooter) : 1;
    const Vec3 eye = target ? SoldierEyePos(target) : Vec3{};
    return AimChance(percent, shooter.side, target ? SoldierEyePos(&shooter) : Vec3{}, target ? &eye : nullptr, cover,
                     conditions, &shooter);
}

float CRulesManager::GetHitProbability(const CAISoldier& shooter, const CVehicle& target,
                                       ShotConditions conditions) const {
    const CSoldier* human = shooter.human;
    if (human && (shooter.flags98 & (uint64_t{1} << 21))) return 100.0f;
    const float percent = human ? ConfiguredChance(human->baseHitProbability) : 100.0f;
    const Vec3 eye = target.world->World(target.node).Translation() + Vec3{0, 2, 0};  // CAIVehicle::GetEyePos 0x49b5b8
    return AimChance(percent, shooter.side, SoldierEyePos(&shooter), &eye, 1, conditions, &shooter);
}

float CRulesManager::GetDamageProbability(const CAISoldier& shooter, const CVehicle& target) const {
    const Vec3 eye = target.world->World(target.node).Translation() + Vec3{0, 2, 0};
    if (CAISoldier::CloseToPoint(SoldierEyePos(&shooter), eye, rangeShort)) return 100.0f;
    return shooter.human ? ConfiguredChance(shooter.human->baseDamageProbability) : 100.0f;
}

CRulesManager::CharacterRound CRulesManager::RollRoundAtVehicle(const CAISoldier& shooter, const CVehicle& target,
                                                               ShotConditions conditions, int bulletType,
                                                               ZeroRandom& random) const {
    const float hitChance = GetHitProbability(shooter, target, conditions);
    // 0x137fb4: a target that takes no fire from the shooter still takes a suppressing round (bullet type 2) while
    // g_AIUSFriendlyFire (0x70efc3, 1 in the image, never written) is set
    const bool hostile = target.side != 2 && shooter.side != 2 && target.side != shooter.side;
    static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only: each round's rolls
    const unsigned roll = random.GetRand() % 101u;
    if (float(roll) > hitChance || (!hostile && bulletType != 2)) {
        if (devRounds)
            MMI::BootLog("round: v=%u shooter %08x vehicle %08x roll %u hit %.2f missed", unsigned(MMI::BOLTVBlankCount),
                         shooter.name, target.actorName, roll, double(hitChance));
        return CharacterRound::missed;
    }
    const float damageChance = GetDamageProbability(shooter, target);
    const float damageRoll = random.GetRandFloat() * 100.0f;
    if (devRounds)
        MMI::BootLog("round: v=%u shooter %08x vehicle %08x roll %u hit %.2f damage roll %.2f damage %.2f",
                     unsigned(MMI::BOLTVBlankCount), shooter.name, target.actorName, roll, double(hitChance),
                     double(damageRoll), double(damageChance));
    // a failed damage roll has no cover zone to damage (GetCoverage is only asked for a soldier target)
    if (damageChance <= damageRoll) return CharacterRound::damageRejected;
    if (target.out) return CharacterRound::targetOut;
    return CharacterRound::hit;
}

void CRulesManager::RollRoundWithoutTarget(const CAISoldier& shooter, bool inflictsDamage, ShotConditions conditions,
                                           ZeroRandom& random) const {
    (void)GetHitProbability(shooter, nullptr, conditions);  // (its coverage query goes through the rules cache)
    if (inflictsDamage) (void)random.GetRand();
}

float CRulesManager::AimChance(float percent, int side, Vec3 from, const Vec3* targetEye, int cover,
                                ShotConditions conditions, const CAISoldier* shooter) const {
    if (cover == 4) return 100.0f;
    if (targetEye) {
        const Vec3 to = *targetEye;
        const Vec3 delta = to - from;
        const float distance = std::sqrt(scene::Dot(delta, delta));
        if (distance < rangeShort && CAISoldier::CloseToPoint(from, to, rangeShort)) return 100.0f;
        percent *= distance < rangeMedium ? hitprobMedrange : hitprobLongrange;
        if (conditions.smoke || CPhysicsManager::TraceParticles(from, to)) percent *= hitprobSmoke;
    }
    const float modifiers[][3] = {
        {hitprobSoldiersEasy, hitprobOpforEasy, hitprobCivilianEasy},
        {hitprobSoldiersHard, hitprobOpforHard, hitprobCivilianHard},
        {hitprobSoldiersIron, hitprobOpforIron, hitprobCivilianIron},
    };
    if (side >= 0 && side < 3) percent *= modifiers[static_cast<int>(conditions.difficulty)][side];
    if (const auto* human = shooter ? shooter->human : nullptr) {
        if (human->weapons[0]) percent *= human->weapons[0]->hitProbabilityScale;
        if (human->bodyState > 1) percent *= hitprobInjured;
        if ((shooter->flags98 & (uint64_t{1} << 24)) && shooter->IsUnderFire()) percent *= hitprobSloppy;
    }
    return percent;
}

float CRulesManager::GetDamageProbability(const CAISoldier& shooter, const CAISoldier* requested,
                                          CCoverZone** zone) const {
    if (zone) *zone = nullptr;
    const CAISoldier* target = ShotTarget(shooter, requested);
    if (!target || CAISoldier::CloseToPoint(SoldierEyePos(&shooter), SoldierEyePos(target), rangeShort)) return 100.0f;
    const float percent = shooter.human ? ConfiguredChance(shooter.human->baseDamageProbability) : 100.0f;
    if (!target->human) return percent;
    const int cover = GetCoverage(*target, shooter, zone);
    if (shooter.human && (shooter.flags98 & (uint64_t{1} << 21)) && cover > 2) return 100.0f;
    return DamageChance(percent, cover);
}

float CRulesManager::DamageChance(float percent, int cover) const {
    if (cover == 2) percent += coverProtectionProne;
    if (cover == 3) percent += coverProtectionPartial;
    if (cover == 4) percent += coverProtectionFull;
    return percent;
}

CRulesManager::CharacterRound CRulesManager::RollCharacterRound(const CAISoldier& shooter,
                                                               const CAISoldier& target, ShotConditions conditions,
                                                               int bulletType, ZeroRandom& random,
                                                               CCoverZone** coverHit, CCoverZone** hitZone) const {
    if (coverHit) *coverHit = nullptr;
    if (hitZone) *hitZone = nullptr;
    const float hitChance = GetHitProbability(shooter, &target, conditions);
    static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only: each round's rolls
    // 0x137fb4: g_AIUSFriendlyFire (0x70efc3, 1 in the image, never written) lets a suppressing round (bullet type
    // 2) through to a target that takes no fire from the shooter
    if (float(random.GetRand() % 101u) > hitChance ||
        (!target.TakesFireFrom(shooter, bulletType, rangeShort) && bulletType != 2)) {
        if (devRounds)
            MMI::BootLog("round: v=%u shooter %08x target %08x hit %.1f missed", unsigned(MMI::BOLTVBlankCount),
                         shooter.name, target.name, double(hitChance));
        return CharacterRound::missed;
    }
    CCoverZone* zone = nullptr;
    const float damageChance = GetDamageProbability(shooter, &target, &zone);
    const float damageRoll = random.GetRandFloat() * 100.0f;
    // FireBulletLogic 0x137e28: a failed damage roll hits the cover zone that protected the target.
    if (coverHit && damageRoll >= damageChance) *coverHit = zone;
    if (hitZone && damageRoll < damageChance) *hitZone = zone;
    // 0x13823c: an invincible target (+0x209) takes nothing; then IsDead / IsKOd (vtable 0x104 / 0x10c) drop the target
    const bool hit = damageRoll < damageChance && !(target.body && target.body->invincible) &&
                     !ProtectedByDeveloper(&target);
    if (hit && target.IsDeadOrKnockedOut()) return CharacterRound::targetOut;
    if (devRounds)
        MMI::BootLog("round: v=%u shooter %08x target %08x hit %.1f damage %.1f roll %.1f cover %d invincible %d -> %d",
                     unsigned(MMI::BOLTVBlankCount), shooter.name, target.name, double(hitChance), double(damageChance),
                     double(damageRoll), zone ? 1 : 0, target.body && target.body->invincible, hit);
    return hit ? CharacterRound::hit : CharacterRound::damageRejected;
}

namespace {
int sLoadedDifficulty = -1;
}  // namespace

void CRulesManager::SetLoadedDifficulty(int difficulty) { sLoadedDifficulty = difficulty; }

CRulesManager::Difficulty CRulesManager::CurrentDifficulty() {
    const auto* profiles = CProfileManager::Get();
    int value = 0;
    if (sLoadedDifficulty >= 0) value = sLoadedDifficulty;
    else if (coop::Active()) value = coop::Difficulty();
    else if (profiles->GetCurrentProfileIdx() >= 0 && profiles->GetCurrentProfileIdx() < profiles->GetProfileCount())
        value = profiles->GetCurrentDifficulty();
    return value == 1 ? Difficulty::hard : value == 2 ? Difficulty::iron : Difficulty::easy;
}

// FireBulletLogic 0x137e28. A vehicle has no soldier modifiers and
// still rolls for aim before rejecting a point without a target.
CRulesManager::CharacterRound CRulesManager::RollVehicleRound(int side, Vec3 root, const CAISoldier* target,
                                                             ShotConditions conditions, int bulletType,
                                                             ZeroRandom& random, CCoverZone** coverHit) const {
    if (coverHit) *coverHit = nullptr;
    const Vec3 eye = root + Vec3{0, 2, 0};
    CCoverZone* zone = nullptr;
    const int cover = target && target->human ? CoverageFrom(*target, eye, root, &zone) : 1;
    const Vec3 targetEye = target ? SoldierEyePos(target) : Vec3{};
    const float chance = AimChance(100.f, side, eye, target ? &targetEye : nullptr, cover, conditions);
    // (0x137fb4: g_AIUSFriendlyFire lets a suppressing round through to a target that takes no fire from the shooter)
    if (float(random.GetRand() % 101u) > chance || !target ||
        (!target->TakesFireFrom(side, root, bulletType, rangeShort) && bulletType != 2)) return CharacterRound::missed;
    // GetDamageProbability 0x19d8a8 returns before the coverage (no zone) within short range.
    const bool close = CAISoldier::CloseToPoint(eye, SoldierEyePos(target), rangeShort);
    const float damage = close ? 100.f : DamageChance(100.f, cover);
    const bool rolledOut = random.GetRandFloat() * 100.f >= damage;
    if (coverHit && rolledOut && !close) *coverHit = zone;
    if (rolledOut || !target->human || target->human->invincible ||
        ProtectedByDeveloper(target) || target->IsDeadOrKnockedOut()) return CharacterRound::damageRejected;
    return CharacterRound::hit;
}

int CRulesManager::ChooseWound(const CAISoldier& target, const CAISoldier* shooter, Difficulty difficulty,
                                ZeroRandom& random) const {
    if (!target.body) return 0;
    float roll = random.GetRandFloat() * 100.0f;
    if (shooter && ((shooter->human && (shooter->flags98 & (uint64_t{1} << 21))) ||
                    CAISoldier::CloseToPoint(SoldierEyePos(&target), SoldierEyePos(shooter), rangeShort))) {
        return target.side == 0 ? 4 : 6;
    }

    const CHuman& body = *target.body;
    if (body.bodyState != 0) roll -= 20.0f;
    if (target.side == 1) roll -= injuryModifierOpfor;

    struct InjuryChances { float dead, incapacitated, wounded, injured; };
    const InjuryChances chances[] = {
        {injuryChanceDeadEasy, injuryChanceIncapEasy, injuryChanceWoundedEasy, injuryChanceInjuredEasy},
        {injuryChanceDeadHard, injuryChanceIncapHard, injuryChanceWoundedHard, injuryChanceInjuredHard},
        {injuryChanceDeadIron, injuryChanceIncapIron, injuryChanceWoundedIron, injuryChanceInjuredIron},
    };
    const InjuryChances& threshold = chances[static_cast<int>(difficulty)];
    int state = 1;
    if (target.side != 0 && roll < threshold.dead) state = 6;
    else if (roll < threshold.incapacitated) state = 4;
    else if (roll < threshold.wounded) state = 3;
    else if (roll < threshold.injured) state = 2;

    const int posture = body.GetIdlePosture();
    if (state < 4 && (posture == IDLE_KNL_CARRY || posture == IDLE_STD_CARRY || posture >= IDLE_GNR)) state = 4;
    return std::max(state, body.bodyState);
}

int CRulesManager::ChooseBodyPart(int damageState, ZeroRandom& random) {
    const float roll = random.GetRandFloat();
    if (roll < 0.2f) return damageState == 6 ? 0 : 3;
    if (roll < 0.3f) return 1;
    if (roll < 0.4f) return 4;
    if (roll < 0.6f) return 2;
    if (roll < 0.7f) return damageState == 6 ? 3 : 0;
    if (roll < 0.8f) return 5;
    if (roll < 0.9f) return 6;
    return 8;
}

}  // namespace fsw::game
