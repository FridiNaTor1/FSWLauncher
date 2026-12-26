#pragma once
// The rules manager (C:/FSW/FSW/Managers/RulesManager.cpp, inferred; SLES_531.14): the combat rules of rules.ini.
//
//   CRulesManager::Get 0x19c990        the one instance
//   CRulesManager::Setup 0x198650      (PerMissionInit, after CAIManager::Setup) Load, then the cover zones
//                                      (BuildCoverZones 0x19f430: CAICellmap::BuildCoverZones in the port), ...
//   CRulesManager::Load 0x19bab8       ZeroFile("rules.ini"), [Rules] tokens " = %f" / " = %d" into +0x40..+0x140
//                                      in this order; a token that is not there takes the default written next to
//                                      it in Load (the AMMO_* ones 0)
//   CRulesManager::GetCoverage 0x19e1d8 (from, target, soldier, the zone found*): how well the cover zones around
//                                      `from` cover it against `target` (3 and more: in cover)
#include <cstdint>
#include <vector>

#include "scene/scene_math.h"

class ZeroFile;
class ZeroRandom;

namespace fsw::game {

class CAISoldier;
class CAITeam;
class CCoverZone;
class CVehicle;

// CRulesCache (C:/FSW/FSW/Managers/RulesCache.cpp, fsw/managers/crulescache.cpp; Get 0x197f88): GetCoverage's
// answers kept for repeated exact queries. Both caches are on (0x70e0ab / 0x70e0ac initialised 1, never written);
// the occupancy one (OccupancyCacheQuery 0x198270, 15 entries) only memoises GetCoverList 0x19dc08 (same list, flushed
// with the cover cache; its return value is discarded by both callers): not kept. Update 0x197f48 only restarts the
// hit counters every 3 s.
class CRulesCache {
public:
    static CRulesCache* Get();
    // CoverCacheQuery 0x198028: an entry with the same from, target (exact floats) and soldier gives its zone and
    // rating, and is touched
    bool CoverCacheQuery(const scene::Vec3& from, const scene::Vec3& target, const CAISoldier* s,
                         CCoverZone** zone, int* rating);
    // CacheCoverCalculation 0x198198: the first free entry, or else the one touched longest ago
    void CacheCoverCalculation(const scene::Vec3& from, const scene::Vec3& target, const CAISoldier* s,
                               CCoverZone* zone, int rating);
    void Flush();  // 0x197fd8 (CAICellmap::UpdateDirtyCells, before the cover zones are rebuilt); both caches
    // While there is one of these Get() is a second cache. The original's HUD asks through the game's, for the men in its
    // picture. An answer stays in there while a prop's health and a soldier's cover point change, so what one player looks at
    // could decide how a shot ends, and end a co-op game: the other machine has another picture.
    struct ForPicture {
        ForPicture() { ++s_pictures; }
        ~ForPicture() { --s_pictures; }
        ForPicture(const ForPicture&) = delete;
        ForPicture& operator=(const ForPicture&) = delete;
    };
    int ValidEntries() const;
private:
    static inline int s_pictures = 0;
    static CRulesCache s_caches[2];
    struct Entry {
        scene::Vec3 from, target;
        const CAISoldier* soldier = nullptr;
        CCoverZone* zone = nullptr;
        int rating = 1;
        uint64_t touched = 0;  // ZeroTime::GetCount at the last touch
        bool valid = false;
    };
    Entry m_cover[100];
    uint64_t m_clock = 0;  // (the touches in order: GetCount only orders them)
};

class CRulesManager {
public:
    static CRulesManager* Get();
    bool Load();  // 0x19bab8 (false: no rules.ini; the fields keep the defaults)
    void AdvanceRoundClock(float dt);  // 0x19c8c8
    uint32_t Round() const { return m_round; }  // +0xc
    uint32_t SyncCount() const { return m_syncCount; }  // +0x14
    bool Synced(uint32_t& previous) const;  // 0x19c8a0
    void SetRoundClock(uint32_t round, float left) { m_round = round, m_roundTimeLeft = left; }  // (replays)
    bool NextRound(uint32_t& previousRound, float dt, CAISoldier& shooter, bool stagger, ZeroRandom& random) const;
    // Check the cover zones near a position against the horizontal direction of an opponent.
    int GetCoverage(const scene::Vec3& from, const scene::Vec3& target, const CAISoldier* s, CCoverZone** zone) const;
    int GetCoverage(const CAISoldier& soldier, const CAISoldier& opponent, CCoverZone** zone = nullptr) const;
    // the actor overload 0x19e3f0 against a vehicle (its eye: the root + 2 m, CAIVehicle::GetEyePos 0x49b5b8)
    int GetCoverage(const CAISoldier& soldier, const CVehicle& opponent, CCoverZone** zone = nullptr) const;
    int GetTotalCoverage(const CAISoldier& soldier, const CAITeam* team,
                         const std::vector<CAISoldier*>& actors, CCoverZone** zone = nullptr) const;
    // GetCoverList 0x19dc08 (point, radius; no edge given): nothing unless the nearest closed edge
    // (CAICellmap::GetEdgeDataNearPoint) lies within COVER_PROXIMITYTHRESHOLD + radius; then the zones of every edge
    // of that edge's GetParentCell(point) (its full edge list) within the same distance of the point (y 0), in the
    // original's list order (each one pushed at the head)
    void GetCoverList(const scene::Vec3& point, float radius, std::vector<CCoverZone*>* out) const;
    // GetOccupiedCover 0x19de28: GetCoverList at the feet + the soldier's offset (+0xc4) with its radius (+0x104)
    void GetOccupiedCover(const CAISoldier& soldier, std::vector<CCoverZone*>* out) const;
    // HaveCoverFrom 0x19ded0: the zone runs within COVER_PROTECTION_DEPTH (+ the soldier's +0x104) of the line from
    // `from` to `target` (y 0, ZeroRayRayDistance), and unless it touches it (0.01), the zone's normal faces the
    // direction to `from` by more than COVER_ANGLETHRESHOLD_DOT_US / _OPFOR (OPFOR or no soldier), in tenths
    bool HaveCoverFrom(const scene::Vec3& from, const scene::Vec3& target, const CCoverZone& zone,
                       const CAISoldier* s) const;
    enum class Difficulty { easy, hard, iron };
    // +0x34: CProfile::SetDifficulty 0x165ce8 and the profile / save / session loads copy the game's difficulty here;
    // the fire rolls (GetHitProbability 0x19d0f0, FireBulletLogic 0x137e28, BulletHit 0x1395f8) read it.
    static Difficulty CurrentDifficulty();
    // PerMissionInit 0x16a660: a mission started from a replay (CLoadSaveManager +5) takes the replay header's
    // difficulty (CHeader::GetDifficultyLevel) instead of the profile's, until the next mission; -1 clears it
    static void SetLoadedDifficulty(int difficulty);
    struct ShotConditions {
        Difficulty difficulty = Difficulty::easy;
        bool smoke = false;
    };
    float GetHitProbability(const CAISoldier& shooter, const CAISoldier* target, ShotConditions conditions) const;
    float GetDamageProbability(const CAISoldier& shooter, const CAISoldier* target, CCoverZone** zone = nullptr) const;
    // targetOut: the damage roll passed against a target dead or knocked out (FireBulletLogic drops it: no hit)
    enum class CharacterRound { missed, damageRejected, hit, targetOut };
    CharacterRound RollCharacterRound(const CAISoldier& shooter, const CAISoldier& target,
                                      ShotConditions conditions, int bulletType, ZeroRandom& random,
                                      CCoverZone** coverHit = nullptr, CCoverZone** hitZone = nullptr) const;
    // `hitZone`: the target's cover zone when the damage roll passed (FireBulletLogic's hit VO 0xb22fe735)
    // `coverHit`: the zone whose cover rejected the damage roll (FireBulletLogic 0x137e28 damages it)
    // the actor overloads against a vehicle actor (CAIVehicle: no soldier, so no coverage; its eye the root + 2 m)
    float GetHitProbability(const CAISoldier& shooter, const CVehicle& target, ShotConditions conditions) const;
    float GetDamageProbability(const CAISoldier& shooter, const CVehicle& target) const;
    // FireBulletLogic 0x137e28 for a soldier's round at a vehicle actor: the aim roll, CAIVehicle::TakesFireFrom
    // 0x253ea8 (the shooter's IsHostileTo: CAIActor 0x28f8c0 for a vehicle), the damage roll; a passed roll at a
    // vehicle neither dead nor knocked out (+0x6c) is a hit that wounds nobody
    CharacterRound RollRoundAtVehicle(const CAISoldier& shooter, const CVehicle& target, ShotConditions conditions,
                                      int bulletType, ZeroRandom& random) const;
    // FireBulletLogic 0x137e28 without a target (FireGun with none, not blind): the aim chance against the shooter's
    // chosen threat (GetHitProbability with a null target) and, for a shooter that inflicts damage, the aim draw;
    // the round misses
    void RollRoundWithoutTarget(const CAISoldier& shooter, bool inflictsDamage, ShotConditions conditions,
                                ZeroRandom& random) const;
    CharacterRound RollVehicleRound(int side, scene::Vec3 root, const CAISoldier* target,
                                    ShotConditions conditions, int bulletType, ZeroRandom& random,
                                    CCoverZone** coverHit = nullptr) const;
    int ChooseWound(const CAISoldier& target, const CAISoldier* shooter, Difficulty difficulty, ZeroRandom& random) const;
    static int ChooseBodyPart(int damageState, ZeroRandom& random);

    float roundTime = 0;  // 0x40 ROUND_TIME
    float syncTime = 0;  // 0x44 SYNC_TIME
    int firingSuppressionBurstsize = 0;  // 0x48 FIRING_SUPPRESSION_BURSTSIZE
    int firingPointBurstsize = 0;  // 0x4c FIRING_POINT_BURSTSIZE
    float vfrDetectionradius = 0;  // 0x50 VFR_DETECTIONRADIUS
    float vfrTimewindow = 0;  // 0x54 VFR_TIMEWINDOW
    float vfrDuckthreshold = 0;  // 0x58 VFR_DUCKTHRESHOLD
    float coverProximitythreshold = 0;  // 0x5c COVER_PROXIMITYTHRESHOLD
    float coverAnglethresholdDotUs = 0;  // 0x60 COVER_ANGLETHRESHOLD_DOT_US
    float coverAnglethresholdDotOpfor = 0;  // 0x64 COVER_ANGLETHRESHOLD_DOT_OPFOR
    float coverProtectionProne = 0;  // 0x68 COVER_PROTECTION_PRONE
    float coverProtectionPartial = 0;  // 0x6c COVER_PROTECTION_PARTIAL
    float coverProtectionFull = 0;  // 0x70 COVER_PROTECTION_FULL
    float coverProtectionDepth = 0;  // 0x74 COVER_PROTECTION_DEPTH
    float hitprobSoldiersEasy = 0;  // 0x78 HITPROB_SOLDIERS_EASY
    float hitprobOpforEasy = 0;  // 0x7c HITPROB_OPFOR_EASY
    float hitprobCivilianEasy = 0;  // 0x80 HITPROB_CIVILIAN_EASY
    float hitprobSoldiersHard = 0;  // 0x84 HITPROB_SOLDIERS_HARD
    float hitprobOpforHard = 0;  // 0x88 HITPROB_OPFOR_HARD
    float hitprobCivilianHard = 0;  // 0x8c HITPROB_CIVILIAN_HARD
    float hitprobSoldiersIron = 0;  // 0x90 HITPROB_SOLDIERS_IRON
    float hitprobOpforIron = 0;  // 0x94 HITPROB_OPFOR_IRON
    float hitprobCivilianIron = 0;  // 0x98 HITPROB_CIVILIAN_IRON
    float hitprobSmoke = 0;  // 0x9c HITPROB_SMOKE
    float hitprobInjured = 0;  // 0xa0 HITPROB_INJURED
    float hitprobMedrange = 0;  // 0xa4 HITPROB_MEDRANGE
    float hitprobLongrange = 0;  // 0xa8 HITPROB_LONGRANGE
    float hitprobSloppy = 0;  // 0xac HITPROB_SLOPPY
    float injuryChanceDeadEasy = 0;  // 0xb0 INJURY_CHANCE_DEAD_EASY
    float injuryChanceIncapEasy = 0;  // 0xb4 INJURY_CHANCE_INCAP_EASY
    float injuryChanceWoundedEasy = 0;  // 0xb8 INJURY_CHANCE_WOUNDED_EASY
    float injuryChanceInjuredEasy = 0;  // 0xbc INJURY_CHANCE_INJURED_EASY
    float injuryChanceDeadHard = 0;  // 0xc0 INJURY_CHANCE_DEAD_HARD
    float injuryChanceIncapHard = 0;  // 0xc4 INJURY_CHANCE_INCAP_HARD
    float injuryChanceWoundedHard = 0;  // 0xc8 INJURY_CHANCE_WOUNDED_HARD
    float injuryChanceInjuredHard = 0;  // 0xcc INJURY_CHANCE_INJURED_HARD
    float injuryChanceDeadIron = 0;  // 0xd0 INJURY_CHANCE_DEAD_IRON
    float injuryChanceIncapIron = 0;  // 0xd4 INJURY_CHANCE_INCAP_IRON
    float injuryChanceWoundedIron = 0;  // 0xd8 INJURY_CHANCE_WOUNDED_IRON
    float injuryChanceInjuredIron = 0;  // 0xdc INJURY_CHANCE_INJURED_IRON
    float injuryModifierOpfor = 0;  // 0xe0 INJURY_MODIFIER_OPFOR
    float rangeShort = 0;  // 0xe4 RANGE_SHORT
    float rangeMedium = 0;  // 0xe8 RANGE_MEDIUM
    float ducktimeUnderfire = 0;  // 0xec DUCKTIME_UNDERFIRE
    float ducktimeEngaged = 0;  // 0xf0 DUCKTIME_ENGAGED
    float duckchanceUnderfire = 0;  // 0xf4 DUCKCHANCE_UNDERFIRE
    float duckchanceEngaged = 0;  // 0xf8 DUCKCHANCE_ENGAGED
    float attackwindowUnderfire = 0;  // 0xfc ATTACKWINDOW_UNDERFIRE
    float attackwindowEngaged = 0;  // 0x100 ATTACKWINDOW_ENGAGED
    float securetimerlowEasy = 0;  // 0x104 SECURETIMERLOW_EASY
    float securetimerhighEasy = 0;  // 0x108 SECURETIMERHIGH_EASY
    float securetimerlowHard = 0;  // 0x10c SECURETIMERLOW_HARD
    float securetimerhighHard = 0;  // 0x110 SECURETIMERHIGH_HARD
    float coverdamagePoint = 0;  // 0x114 COVERDAMAGE_POINT
    float coverdamageSuppress = 0;  // 0x118 COVERDAMAGE_SUPPRESS
    int ammoM4Easy = 0;  // 0x11c AMMO_M4_EASY
    int ammoM4Hard = 0;  // 0x120 AMMO_M4_HARD
    int ammoSawEasy = 0;  // 0x124 AMMO_SAW_EASY
    int ammoSawHard = 0;  // 0x128 AMMO_SAW_HARD
    int ammoM203Easy = 0;  // 0x12c AMMO_M203_EASY
    int ammoM203Hard = 0;  // 0x130 AMMO_M203_HARD
    int ammoHandgrenadeEasy = 0;  // 0x134 AMMO_HANDGRENADE_EASY
    int ammoHandgrenadeHard = 0;  // 0x138 AMMO_HANDGRENADE_HARD
    int ammoSmokegrenadeEasy = 0;  // 0x13c AMMO_SMOKEGRENADE_EASY
    int ammoSmokegrenadeHard = 0;  // 0x140 AMMO_SMOKEGRENADE_HARD
private:
    int ComputeCoverage(const scene::Vec3& from, const scene::Vec3& target, const CAISoldier* s, CCoverZone** zone) const;
    int CoverageFrom(const CAISoldier& soldier, scene::Vec3 eye, scene::Vec3 feet, CCoverZone** zone) const;
    // `targetEye`: the target's GetEyePos (null: no target)
    float AimChance(float percent, int side, scene::Vec3 eye, const scene::Vec3* targetEye, int cover,
                    ShotConditions conditions, const CAISoldier* shooter = nullptr) const;
    float DamageChance(float percent, int cover) const;
    CRulesManager();
    void Read(ZeroFile* f);  // the tokens from `f` (null: Load's defaults)
    uint32_t m_round = 0;
    float m_roundTimeLeft = 0;
    uint32_t m_syncCount = 0;
    float m_syncTimeLeft = 0;
};

}  // namespace fsw::game
