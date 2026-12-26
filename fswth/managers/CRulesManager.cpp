#include "fswth/managers/CRulesManager.h"

#include <cfloat>
#include <cmath>
#include <cstring>

#include "engine/once.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRoomManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAITeamCoverPortalAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/gameobject/GameObject.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/own_work.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

namespace {

struct Setting {
    const char *token;
    float CRulesManager::*value;
    float standard;
};

constexpr Setting kSettings[] = {
        {"FIRING_SUPPRESSION_POTSHOTTIME", &CRulesManager::FIRING_SUPPRESSION_POTSHOTTIME, 5.0f},
        {"FIRING_SECTORDOT", &CRulesManager::FIRING_SECTORDOT, 0.95f},
        {"FIRING_FRIENDLYRANGE", &CRulesManager::FIRING_FRIENDLYRANGE, 25.0f},
        {"BULLETDETECTIONRADIUS", &CRulesManager::BULLETDETECTIONRADIUS, 1.0f},
        {"COVER_PROXIMITYTHRESHOLD", &CRulesManager::COVER_PROXIMITYTHRESHOLD, 1.0f},
        {"COVER_ANGLETHRESHOLD_DOT", &CRulesManager::COVER_ANGLETHRESHOLD_DOT, 0.2f},
        {"COVER_PROTECTION_DEPTH", &CRulesManager::COVER_PROTECTION_DEPTH, 0.5f},
        {"COVER_PROTECTION_PROPCHARRAD", &CRulesManager::COVER_PROTECTION_PROPCHARRAD, 0.3f},
        {"COVER_PROTECTION_PARTIALDEPTH", &CRulesManager::COVER_PROTECTION_PARTIALDEPTH, 0.375f},
        {"COVER_PROTECTION_VERTICALANGLELOW", &CRulesManager::COVER_PROTECTION_VERTICALANGLELOW, 12.0f},
        {"COVER_PROTECTION_VERTICALANGLEMED", &CRulesManager::COVER_PROTECTION_VERTICALANGLEMED, 12.0f},
        {"RANGE_LDR", &CRulesManager::RANGE_LDR, 15.0f},
        {"RANGE_CURIOSITY", &CRulesManager::RANGE_CURIOSITY, 25.0f},
        {"RANGE_HOTMOVE", &CRulesManager::RANGE_HOTMOVE, 5.0f},
        {"SECURETIMERLOW_EASY", &CRulesManager::SECURETIMERLOW_EASY, 60.0f},
        {"SECURETIMERHIGH_EASY", &CRulesManager::SECURETIMERHIGH_EASY, 360.0f},
        {"SECURETIMERLOW_HARD", &CRulesManager::SECURETIMERLOW_HARD, 30.0f},
        {"SECURETIMERHIGH_HARD", &CRulesManager::SECURETIMERHIGH_HARD, 120.0f},
        {"ENGAGED1_UPTIME", &CRulesManager::ENGAGED1_UPTIME, 4.0f},
        {"ENGAGED1_DUCKTIME", &CRulesManager::ENGAGED1_DUCKTIME, 1.0f},
        {"ENGAGED2_UPTIME", &CRulesManager::ENGAGED2_UPTIME, 4.0f},
        {"ENGAGED2_DUCKTIME", &CRulesManager::ENGAGED2_DUCKTIME, 1.0f},
        {"ENGAGED3_UPTIME", &CRulesManager::ENGAGED3_UPTIME, 4.0f},
        {"ENGAGED3_DUCKTIME", &CRulesManager::ENGAGED3_DUCKTIME, 1.0f},
        {"ENGAGED4_UPTIME", &CRulesManager::ENGAGED4_UPTIME, 4.0f},
        {"ENGAGED4_DUCKTIME", &CRulesManager::ENGAGED4_DUCKTIME, 1.0f},
        {"SUPPRESSED_RECOVERYTIME", &CRulesManager::SUPPRESSED_RECOVERYTIME, 2.0f},
        {"SHIELD_RANGE_SHORT", &CRulesManager::SHIELD_RANGE_SHORT, 20.0f},
        {"SHIELD_RANGE_MEDIUM", &CRulesManager::SHIELD_RANGE_MEDIUM, 50.0f},
        {"SHIELD_RANGE_LONG", &CRulesManager::SHIELD_RANGE_LONG, 140.0f},
        {"SHIELD_DAMAGE_SHORT", &CRulesManager::SHIELD_DAMAGE_SHORT, 0.9f},
        {"SHIELD_DAMAGE_MEDIUM", &CRulesManager::SHIELD_DAMAGE_MEDIUM, 0.4f},
        {"SHIELD_DAMAGE_LONG", &CRulesManager::SHIELD_DAMAGE_LONG, 0.05f},
        {"SHIELD_DAMAGE_SHORT_EASY", &CRulesManager::SHIELD_DAMAGE_SHORT_EASY, 0.9f},
        {"SHIELD_DAMAGE_MEDIUM_EASY", &CRulesManager::SHIELD_DAMAGE_MEDIUM_EASY, 0.4f},
        {"SHIELD_DAMAGE_LONG_EASY", &CRulesManager::SHIELD_DAMAGE_LONG_EASY, 0.05f},
        {"SHIELD_DAMAGE_PARTIALCOVER", &CRulesManager::SHIELD_DAMAGE_PARTIALCOVER, 0.5f},
        {"SHIELD_DAMAGE_PARTIALCOVER_EASY", &CRulesManager::SHIELD_DAMAGE_PARTIALCOVER_EASY, 0.5f},
        {"SHIELD_DAMAGE_MULT_NORMAL", &CRulesManager::SHIELD_DAMAGE_MULT_NORMAL, 1.0f},
        {"SHIELD_DAMAGE_MULT_ENGAGED1", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED1, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED2", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED2, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED3", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED3, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED4", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED4, 1.5f},
        {"SHIELD_DAMAGE_MULT_SUPPRESSED", &CRulesManager::SHIELD_DAMAGE_MULT_SUPPRESSED, 2.0f},
        {"SHIELD_DAMAGE_MULT_ENGAGED1_EASY", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED1_EASY, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED2_EASY", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED2_EASY, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED3_EASY", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED3_EASY, 1.5f},
        {"SHIELD_DAMAGE_MULT_ENGAGED4_EASY", &CRulesManager::SHIELD_DAMAGE_MULT_ENGAGED4_EASY, 1.5f},
        {"SHIELD_DAMAGE_MULT_SUPPRESSED_EASY", &CRulesManager::SHIELD_DAMAGE_MULT_SUPPRESSED_EASY, 2.0f},
        {"SHIELD_DAMAGE_MULT_POTSHOT", &CRulesManager::SHIELD_DAMAGE_MULT_POTSHOT, 0.1f},
        {"SHIELD_REGENERATION", &CRulesManager::SHIELD_REGENERATION, 0.1f},
        {"SHIELD_REGENERATION_EASY", &CRulesManager::SHIELD_REGENERATION_EASY, 0.1f},
        {"GRENADE_MAX_RANGE", &CRulesManager::GRENADE_MAX_RANGE, 10.0f},
        {"GRENADE_MAX_ANGLE", &CRulesManager::GRENADE_MAX_ANGLE, 85.0f},
        {"GRENADE_ENGAGED1_SCALE", &CRulesManager::GRENADE_ENGAGED1_SCALE, 0.5f},
        {"GRENADE_ENGAGED2_SCALE", &CRulesManager::GRENADE_ENGAGED2_SCALE, 0.5f},
        {"GRENADE_ENGAGED3_SCALE", &CRulesManager::GRENADE_ENGAGED3_SCALE, 0.5f},
        {"GRENADE_ENGAGED4_SCALE", &CRulesManager::GRENADE_ENGAGED4_SCALE, 0.5f},
        {"GRENADE_SUPPRESSED_SCALE", &CRulesManager::GRENADE_SUPPRESSED_SCALE, 0.1f},
        {"FOW_MUZZLE_FADE_ANGLE_START", &CRulesManager::FOW_MUZZLE_FADE_ANGLE_START, 0.0f},
        {"FOW_MUZZLE_FADE_ANGLE_END", &CRulesManager::FOW_MUZZLE_FADE_ANGLE_END, 0.0f},
        {"WOUND_DURATION_MODERATE_BASE", &CRulesManager::WOUND_DURATION_MODERATE_BASE, 120.0f},
        {"WOUND_DURATION_MODERATE_RAND", &CRulesManager::WOUND_DURATION_MODERATE_RAND, 60.0f},
        {"WOUND_DURATION_SERIOUS_BASE", &CRulesManager::WOUND_DURATION_SERIOUS_BASE, 60.0f},
        {"WOUND_DURATION_SERIOUS_RAND", &CRulesManager::WOUND_DURATION_SERIOUS_RAND, 60.0f},
        {"WOUND_DURATION_SEVERE_BASE", &CRulesManager::WOUND_DURATION_SEVERE_BASE, 60.0f},
        {"WOUND_DURATION_SEVERE_RAND", &CRulesManager::WOUND_DURATION_SEVERE_RAND, 60.0f},
        {"WOUND_DURATION_UNCONSCIOUS_BASE", &CRulesManager::WOUND_DURATION_UNCONSCIOUS_BASE, 30.0f},
        {"WOUND_DURATION_UNCONSCIOUS_RAND", &CRulesManager::WOUND_DURATION_UNCONSCIOUS_RAND, 30.0f},
        {"ARMOR_WOUND_SHIELD_LEVEL", &CRulesManager::ARMOR_WOUND_SHIELD_LEVEL, 0.7f},
        {"ARMOR_WOUND_SPACING", &CRulesManager::ARMOR_WOUND_SPACING, 3.0f},
        {"ARMOR_WOUND_MULTPLIER_MAX", &CRulesManager::ARMOR_WOUND_MULTPLIER_MAX, 2.0f},
        {"ARMOR_WOUND_MULTPLIER_STEP", &CRulesManager::ARMOR_WOUND_MULTPLIER_STEP, 0.2f},
};

// Up across a line that runs from its first to its second point, seen from above
ZeroVector3 AcrossXZ(const ZeroVector3 &along) {
    return ZeroVector3(0.0f - along.z, 0.0f, along.x);
}

ZeroVector3 EdgeNormal(const CAICellEdge &edge) {
    const ZeroVector3 d = edge._v2 - edge._v1;
    const float length = Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
    const float scale = length == 0.0f ? 0.0f : 1.0f / length;
    return AcrossXZ(ZeroVector3(scale * d.x, 0.0f, scale * d.z));
}

float DistanceXYZ(const ZeroVector3 &a, const ZeroVector3 &b) {
    const ZeroVector3 d = a - b;
    return Zero_sqrt(d.x * d.x + d.y * d.y + d.z * d.z);
}

float DistanceXZ(const ZeroVector3 &a, const ZeroVector3 &b) {
    const float x = a.x - b.x, z = a.z - b.z;
    return Zero_sqrt(x * x + z * z);
}

bool NearNormal(float dot) {
    return std::fabs(dot - 1.0f) <= 0.001f;
}

// How far the attacker looks down on the cover
bool ShootsOver(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint, float limit) {
    const float distance = DistanceXZ(threatPoint, coverPoint);
    return Zero_atan2((threatPoint.y - coverPoint.y) / distance, 1.0f) > limit && gRules_HeightAdvantage;
}

int RelationMask(const char (&row)[32], int flag) {
    unsigned int mask = 0;
    for (int i = 0; i < 32; i++)
        if (row[i] & flag)
            mask |= 1u << i;
    return static_cast<int>(mask);
}

unsigned int ShortRangeSlot(const ZeroVector3 &p) {
    return (FloatBits(p.y) ^ FloatBits(p.z) ^ FloatBits(p.x)) % 67;
}

// Nobody is at short range of somebody at the foot or the top of a stair.
bool ByStairs(CAICellEdge *pEdge, const ZeroVector3 &p) {
    return pEdge && pEdge->IsStairs() && pEdge->Distance(p, nullptr) < 3.0f;
}

CAICellEdge *NearestEdge(CAICell *pCell, const ZeroVector3 &p) {
    return pCell->FindNearestEdge(p, true, nullptr, nullptr, true);
}

float RandomTime(float time) {
    return (CRandomManager::Get().GetAIRand().GetRandFloat() * 0.5f + 1.0f) * time - time * 0.25f;
}

}  // namespace

const int CRulesManager::MAX_TEAMS = 32;
static const float COVERZONEINFUDGE = 0.2f;
static const float FIREPOWER_SUPPRESS = 8.0f;
static const float MINCOVERZONELEN = 1.5f;
bool gRules_CER = true;
int gRules_Version = 3;
bool gRules_HeightAdvantage = true;
static bool s__srUseCaching = true;
bool gRules_UniversalPrecisionFire;
static ShortRangeCacheData s__srCaches[2][2][67];  // the game's and those of the own work (own_work.h), for the first place and the second

void ShortRangeEnableCaching(bool b) {
    s__srUseCaching = b;
}

void ShortRangeCleanCache() {
    for (auto &caches : s__srCaches)
        for (auto &cache : caches)
            for (ShortRangeCacheData &data : cache)
                data = {nullptr, nullptr, ZeroVector3(-FLT_MAX, FLT_MAX, -FLT_MAX), false};
}

uint32_t ShortRangeHashState() {
    uint32_t hash = 0;
    for (const auto &pData : s__srCaches[0])
        for (int i = 0; i < 67; i++)
            for (const uint32_t value : {FloatBits(pData[i].pos.x), FloatBits(pData[i].pos.y), FloatBits(pData[i].pos.z),
                         static_cast<uint32_t>(pData[i].bMatch)})
                hash = std::rotl(hash, 5) * 0x01000193 ^ value;
    return hash;
}

CRulesManager::CRulesManager() : _Difficulty(DIFFICULTY_EASY), _bPause(0) {
    ClearHostilityGrid();
    ShortRangeCleanCache();
}

CRulesManager::~CRulesManager() {

}

bool CRulesManager::Setup() {
    if (!Load())
        return false;
    _bPause = 0;
    BuildCoverZones();
    CRulesCache::Get().Setup();
    return true;
}

bool CRulesManager::Load() {
    const ZeroFile file("rules.ini", "rb");
    if (file.Size() <= 0)
        return false;
    for (const Setting &setting : kSettings)
        if (!file.ReadSectionToken("[Rules]", setting.token, " = %f", &(this->*setting.value)))
            this->*setting.value = setting.standard;
    COVER_PROTECTION_VERTICALANGLELOW *= DEG2RAD;
    COVER_PROTECTION_VERTICALANGLEMED *= DEG2RAD;
    return true;
}

void CRulesManager::Cleanup() {
    _CoverZones.DeleteAll();
    CRulesCache::FlushAll();
    ShortRangeCleanCache();
}

void CRulesManager::Update(float dt) {
    if (CCinematicManager::Get()._KillCam->_DeadGuys.GetCount() < 1)
        CRulesCache::Get().Update(dt);
}

CRulesManager &CRulesManager::Get() {
    return fsw::Once([]() -> auto & {
        static CRulesManager manager;
        return manager;
    });
}

float CRulesManager::GetDuckTime(CAIActor *pActor) {
    switch (pActor->GetRulesHelperRoot()._InTeamSectorCount) {
    case 0:
        return 0.0f;
    case 1:
        return RandomTime(ENGAGED1_DUCKTIME);
    case 2:
        return RandomTime(ENGAGED2_DUCKTIME);
    case 3:
        return RandomTime(ENGAGED3_DUCKTIME);
    default:
        return RandomTime(ENGAGED4_DUCKTIME);
    }
}

float CRulesManager::GetAttackTime(CAIActor *pActor) {
    const CAIRulesHelper &helper = pActor->GetRulesHelperRoot();
    if (helper._bPotShot)
        return 10.0f;
    switch (helper._InTeamSectorCount) {
    case 0:
        return 0.0f;
    case 1:
        return RandomTime(ENGAGED1_UPTIME);
    case 2:
        return RandomTime(ENGAGED2_UPTIME);
    case 3:
        return RandomTime(ENGAGED3_UPTIME);
    default:
        return RandomTime(ENGAGED4_UPTIME);
    }
}

bool CRulesManager::PrecisionHit(CAISoldier *pAttacker, CAISoldier *pTarget, float fAccuracy) {
    const bool bSniper = pAttacker && pAttacker->GetWeapon() && pAttacker->GetWeapon()->_Type == WEAPON_M82;
    bool bTargetDucking = !bSniper && (pTarget->IsOhCrap() || pTarget->IsReloading());
    const TIdlePosture posture = pTarget->_pSoldier->_IdleReq;
    if (pTarget->_PositionCode == CAICellmap::POS_WINDOW && posture != IDLE_STD && posture != IDLE_STD_SIGHT &&
            posture != IDLE_WND && !bSniper)
        bTargetDucking = true;
    if (CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eRangers)) {
        const CFaction *pFaction = CFactionManager::Get().GetFaction(pAttacker ? pAttacker->_pCore->_cFaction : CRC());
        if (pFaction && pFaction->_bUseSquadInterface)
            bTargetDucking = false;
    }
    return fAccuracy == 1.0f && (!bTargetDucking ||
            GetCoverage(pTarget, pAttacker, nullptr, false, false) != COVERAGE_FULL);
}

void CRulesManager::ApplyFirepower(CAIActor *pAttacker, float dt, float fFirepower, CAIActor *pVictim,
        bool bSuppression, bool bFireSector) {
    if (!pVictim)
        return;
    CAISoldier *pAttackerS = pAttacker->GetSoldierPtr();
    if ((!pAttackerS && !pAttacker->GetVehiclePtr()) || !pVictim->GetSoldierPtr())
        return;
    const bool bSetUnderFire = pAttackerS && pAttackerS->GetRulesHelperRoot()._State != CAIRulesHelper::STATE_SUPPRESSED;
    pVictim->GetSoldierPtr()->GetRulesHelperRoot().RecordAttack(bSuppression, fFirepower, dt, bSetUnderFire);
    if (pAttackerS)
        pAttackerS->GetRulesHelperRoot().RecordEngagement(fFirepower, dt);
}

void CRulesManager::ApplyFirepower(CAIActor *pAttacker, CAIActor *pActualTarget, float dt, bool bSuppression,
        bool bFireSector, const ZeroVector3 &vRefVec, float fDotArc, ZeroList<CCore *> &kVictims) {
    ZeroVector3 refVec = vRefVec;
    float fFirepower = -pAttacker->CalculateFirepower();
    if (bSuppression)
        fFirepower *= FIREPOWER_SUPPRESS;
    const CWeaponParams *pWeaponParam = pAttacker->GetWeapon()->_pParams;
    const float firepower = pWeaponParam->firepower;
    CAISoldier *pAttackerS = pAttacker->GetSoldierPtr();
    CAIVehicle *pAttackerV = pAttacker->GetVehiclePtr();
    // Every team once
    for (auto it = kVictims.GetHead(); it; it++)
        if (CAITeam *pTeam = (*it)->_pActor ? (*it)->_pActor->GetTeam() : nullptr)
            pTeam->_bUserFlag = 0;
    for (auto it = kVictims.GetHead(); it; it++) {
        CAIActor *pVictim = (*it)->_pActor;
        if (!pVictim)
            continue;
        CAISoldier *pVictimS = pVictim->GetSoldierPtr();
        CAITeam *pTeam = pVictim->GetTeam();
        if (pTeam && pTeam->_bUserFlag)
            continue;
        if (!pAttacker->PointIsForward(pVictim->GetWorldPos(), fDotArc, false, false, &refVec))
            continue;
        ApplyFirepower(pAttacker, dt, fFirepower, pVictim, bSuppression, bFireSector);
        if (pTeam)
            pTeam->_bUserFlag = 1;
        if (!pVictimS || !pVictim->IsCuriousTo(*pAttacker))
            continue;
        MVOMacroEvent vo;
        vo._pSoldier = pAttacker->_pCore;
        vo._Type = VOMACROEVENT_FRIENDLYFIRESENDCIV;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        pVictim->_RulesHelper.AttackShield(firepower * dt, pAttacker, true);
        if (!pWeaponParam->bSniper && pVictim->_RulesHelper._bDeathNeeded &&
                ((pAttackerS && pAttackerS->IsFiring()) || (pAttackerV && pAttackerV->IsFiring())))
            pVictimS->SetDamageState(ChooseWound(pVictimS, pAttacker), pAttacker->_pCore, true, DAMAGE_ST_BULLET);
    }
    // The player's own men stand in the way
    const bool bPlayableFaction = !CNetState::Get().IsSession() && pAttackerS &&
            pAttackerS->_pCore->_cFaction == CFactionManager::Get()._crcSinglePlayerFaction;
    if (pAttackerS && bSuppression && bPlayableFaction && !pWeaponParam->bSniper) {
        ZeroList<CCore *> kCores;
        pAttackerS->GetSquad()->GetCoreList(kCores);
        ZeroVector3 kFriendlyVec = pAttackerS->_ThreatTracker._FavouredConeDir;
        for (auto it = kCores.GetHead(); it; it++) {
            CAISoldier *pFriendS = (*it)->_pActor ? (*it)->_pActor->GetSoldierPtr() : nullptr;
            if (!pFriendS || pFriendS->IsOut() || pFriendS == pAttacker)
                continue;
            if (!pAttacker->PointIsForward(pFriendS->GetWorldPos(), pAttacker->_ThreatTracker._FavouredConeArc, false,
                        false, &kFriendlyVec))
                continue;
            ZeroVector3 kFriendPos = pFriendS->GetWorldPos();
            if (!pAttackerS->HaveLOS(kFriendPos, nullptr, false, false, true, false))
                continue;
            pFriendS->_RulesHelper.AttackShield(firepower * dt, pAttacker, true);
            if (pFriendS->_RulesHelper._bDeathNeeded && pAttackerS->IsFiring())
                pFriendS->SetDamageState(ChooseWound(pFriendS, pAttacker), pAttacker->_pCore, true, DAMAGE_ST_BULLET);
        }
    }
    if (!pActualTarget)
        return;
    const bool bCovered = pActualTarget->GetSoldierPtr() &&
            GetCoverage(pActualTarget->GetSoldierPtr(), pAttacker, nullptr, false, false) == COVERAGE_FULL;
    pActualTarget->_RulesHelper.AttackShield((bCovered ? 0.0f : firepower) * dt, pAttacker, false);
}

bool CRulesManager::ReadyToSave(CAIActor *pActor) {
    return true;
}

CCoverZone *CRulesManager::GetCoverZoneFromPoint(const ZeroVector3 &point, float *pOutDistance,
        CAICellEdge **ppOutEdge) {
    if (ppOutEdge)
        *ppOutEdge = nullptr;
    CAICellEdge *pEdge = nullptr;
    if (!CAICellmap::Get().GetEdgeDataNearPoint(point, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &pEdge,
                nullptr, nullptr, nullptr))
        return nullptr;
    CCoverZone *pZone = pEdge ? pEdge->_pCoverZone : nullptr;
    if (!pZone || !pZone->ContainsPoint(point, pOutDistance, 0.0f))
        return nullptr;
    if (ppOutEdge)
        *ppOutEdge = pEdge;
    return pZone;
}

CCoverZone *CRulesManager::GetCoverList(const ZeroVector3 &point, CAISoldier *pRefSoldier, float *pDToE,
        CAICellEdge *pEdge, ZeroList<CCoverZone *> *pAllZones, float coverBonus, const bool bDontChangeAnything) {
    if (pAllZones && CRulesCache::Get().OccupancyCacheQuery(point, coverBonus, *pAllZones, bDontChangeAnything)) {
        auto first = pAllZones->GetHead();
        return first ? *first : nullptr;
    }
    float dToE = FLT_MAX;
    if (pDToE)
        dToE = *pDToE;
    else
        CAICellmap::Get().GetEdgeDataNearPoint(point, nullptr, nullptr, nullptr, nullptr, nullptr, &dToE, &pEdge,
                nullptr, nullptr, nullptr);
    CCoverZone *pClosestZone = nullptr;
    if (pEdge && COVER_PROXIMITYTHRESHOLD + coverBonus >= dToE) {
        pClosestZone = pEdge->_pCoverZone;
        ZeroVector3 pos = point;
        CAICell *pCell = pAllZones ? pEdge->GetParentCell(&pos) : nullptr;
        if (pCell) {
            for (auto it = pCell->GetFullEdgeList().GetHead(); it; it++) {
                CCoverZone *pZone = (*it)->_pCoverZone;
                if (pZone && !pAllZones->Find(pZone) &&
                        pZone->ContainsPoint(point, nullptr, (*it)->IsHighCover() ? coverBonus : 0.0f))
                    pAllZones->Prepend(pZone);
            }
        }
    }
    if (!bDontChangeAnything && pAllZones)
        CRulesCache::Get().CacheOccupancyCalculation(point, coverBonus, *pAllZones);
    return pClosestZone;
}

CCoverZone *CRulesManager::GetOccupiedCover(CAISoldier *pSoldier, ZeroList<CCoverZone *> *pAllZones,
        const bool bDontChangeAnything) {
    return GetCoverList(pSoldier->GetFeetPos() + pSoldier->_CellCheckOffset, pSoldier, nullptr, nullptr, pAllZones,
            pSoldier->_CoverBonus, bDontChangeAnything);
}

float CRulesManager::GetCoverThresholdDot(CAIActor *pA) {
    return COVER_ANGLETHRESHOLD_DOT;
}

TCoverage CRulesManager::HaveCoverFrom(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint,
        CCoverZone *pZone, CAISoldier *pRefSoldier, const bool bDontChangeAnything) {
    if (std::fabs(threatPoint.x - coverPoint.x) <= 0.01f && std::fabs(threatPoint.z - coverPoint.z) <= 0.01f)
        return COVERAGE_NONE;
    const ZeroVector3 cp(coverPoint.x, 0.0f, coverPoint.z), tp(threatPoint.x, 0.0f, threatPoint.z);
    const ZeroVector3 z1(pZone->_v1.x, 0.0f, pZone->_v1.z), z2(pZone->_v2.x, 0.0f, pZone->_v2.z);
    const ZeroVector3 zm((z2.x + z1.x) * 0.5f, 0.0f, (z2.z + z1.z) * 0.5f);
    const ZeroVector3 toUs = (coverPoint - threatPoint).GetNormalizeXZ(), normal = pZone->GetNormal();
    ZeroVector3 ip1, ip2;
    CAICellEdge *pEdge = pZone->GetEdge(coverPoint);
    bool bHigh = pEdge->IsHighCover();
    if (bHigh && pRefSoldier && pRefSoldier->IsStanding() && pRefSoldier->_ThreatTracker._bUseFavouredArc) {
        // He leans out of his corner for the threats on that side.
        const CAIThreatTracker &tracker = pRefSoldier->_ThreatTracker;
        const ZeroVector3 def = tracker._FavouredConeDir, ref = tracker._RateByAngleRef;
        const ZeroVector3 toThreat = Normalize(threatPoint - pRefSoldier->GetEyePos(true, bDontChangeAnything));
        const float dotThreat = toThreat.x * ref.x + toThreat.z * ref.z + toThreat.y * ref.y;
        const float dotDef = def.x * ref.x + def.z * ref.z + def.y * ref.y;
        if (dotDef * 0.99f > dotThreat)
            bHigh = false;
    }
    if (bHigh) {
        float depth = COVER_PROTECTION_DEPTH;
        if (pRefSoldier)
            depth = pRefSoldier->_CoverBonus + depth;
        ZeroRayRayDistance(cp, tp, z1, z2, ip1, ip2);
        const float distance = (ip1 - ip2).GetLength();
        if (depth <= distance)
            return COVERAGE_NONE;
        if (distance > 0.01f) {
            const float dot = normal.x * toUs.x + normal.y * toUs.y + normal.z * toUs.z;
            if (static_cast<float>(std::floor(dot * 100.0f)) * 0.01f < COVER_ANGLETHRESHOLD_DOT)
                return COVERAGE_NONE;
        }
        return COVERAGE_FULL;
    }
    // The end of the zone on the threat's side: he shoots around it when we are too close to it
    const float endDistance = COVER_PROTECTION_PROPCHARRAD - 0.2f;
    const ZeroVector3 to1 = (z1 - zm).GetNormalize(), to2 = (z2 - zm).GetNormalize();
    const ZeroVector3 toThem(0.0f - toUs.x, 0.0f - toUs.y, 0.0f - toUs.z);
    const float dot1 = to1.x * toThem.x + to1.z * toThem.z + to1.y * toThem.y;
    const float dot2 = to2.x * toThem.x + to2.z * toThem.z + to2.y * toThem.y;
    const ZeroVector3 &end = dot1 > dot2 ? z1 : z2;
    ZeroRayRayDistance(cp, tp, z1, z2, ip1, ip2);
    if (endDistance > DistanceXYZ(ip2, end)) {
        const bool hiV = DistanceXYZ(ip2, pEdge->_v1) > DistanceXYZ(ip2, pEdge->_v2);
        CAICellmap &map = CAICellmap::Get();
        CAICellEdge *pNext = map.FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, hiV, nullptr, nullptr);
        if (map.MeasureAngle(pEdge, pNext, hiV) > 3.1415927f)
            return COVERAGE_NONE;
    } else if (DistanceXYZ(ip1, ip2) > 0.0001f) {
        return COVERAGE_NONE;
    }
    const CRulesManager &rules = Get();
    const bool bOver = ShootsOver(coverPoint, threatPoint, pZone->GetEdge(coverPoint)->IsMedCover()
                    ? rules.COVER_PROTECTION_VERTICALANGLEMED : rules.COVER_PROTECTION_VERTICALANGLELOW);
    if (!CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eSuperSniper) && !bOver)
        return COVERAGE_FULL;
    if (pRefSoldier && !bDontChangeAnything && !own_work::IsActive()) {
        MVOMacroEvent vo;
        vo._pSoldier = pRefSoldier->_pCore;
        vo._Type = VOMACROEVENT_DENIEDCOVERBYHEIGHT;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    }
    return COVERAGE_NONE;
}

TCoverage CRulesManager::GetCoverageByPos(const ZeroVector3 &soldierPos, const ZeroVector3 &attackerPos,
        CAISoldier *pRefSoldier, CCoverZone **ppOutZone, bool bCheckLOS, const bool bDontChangeAnything) {
    if (ppOutZone)
        *ppOutZone = nullptr;
    TCoverage coverage = COVERAGE_NONE;
    CCoverZone *pCoverZone = nullptr;
    if (CRulesCache::Get().CoverCacheQuery(soldierPos, attackerPos, pRefSoldier, &pCoverZone, coverage,
                bDontChangeAnything)) {
        if (ppOutZone)
            *ppOutZone = pCoverZone;
        return coverage;
    }
    ZeroList<CCoverZone *> coverList;
    if (pRefSoldier && CAISoldier::CloseToPoint(pRefSoldier->GetFeetPos(), soldierPos, 0.4f))
        GetOccupiedCover(pRefSoldier, &coverList, bDontChangeAnything);
    else  // the flag lands in the bonus' place
        GetCoverList(soldierPos, nullptr, nullptr, nullptr, &coverList, bDontChangeAnything ? 1.0f : 0.0f, false);
    if (bCheckLOS && CPhysicsManager::IsBlocked(soldierPos, attackerPos, true)) {
        coverage = COVERAGE_FULL;
    } else {
        for (auto it = coverList.GetHead(); it; it++) {
            CCoverZone *pZone = *it;
            TCoverage thisCoverage = HaveCoverFrom(soldierPos, attackerPos, pZone, pRefSoldier, bDontChangeAnything);
            if (thisCoverage == COVERAGE_NONE)
                continue;
            if (pZone->IsDestroyed()) {
                CAICellEdge *pEdge = pZone->GetEdge(soldierPos);
                if (!pEdge || !pEdge->IsHighCover())
                    thisCoverage = COVERAGE_NONE;
            }
            if (thisCoverage > coverage) {
                coverage = thisCoverage;
                if (ppOutZone)
                    *ppOutZone = pZone;
                pCoverZone = pZone;
            }
        }
    }
    if (!bDontChangeAnything)
        CRulesCache::Get().CacheCoverCalculation(soldierPos, attackerPos, pRefSoldier, pCoverZone, coverage);
    return coverage;
}

TCoverage CRulesManager::GetCoverage(CAISoldier *pSoldier, CAIActor *pAttacker, CCoverZone **ppOutZone,
        bool bCheckLOS, const bool bDontChangeAnything) {
    if (ppOutZone)
        *ppOutZone = nullptr;
    if (pSoldier->_ForcedCoverage != COVERAGE_UNKNOWN)
        return static_cast<TCoverage>(pSoldier->_ForcedCoverage);
    if (!pAttacker)
        return COVERAGE_UNKNOWN;
    if (!pSoldier->UsesSquadControls() && CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eNakedOpfor))
        return COVERAGE_NONE;
    // Inside a house, except at a window towards him
    CAISoldier *pAttackerS = pAttacker->GetSoldierPtr();
    if (pSoldier->_pCell && !pSoldier->_pCell->IsStairs() && pAttackerS && pAttackerS->_pCell &&
            pSoldier->_pCell->IsIndoor() && !pAttackerS->_pCell->IsIndoor()) {
        if (pSoldier->_PositionCode != CAICellmap::POS_WINDOW)
            return COVERAGE_FULL;
        const ZeroVector3 vToThem = (pAttacker->GetWorldPos() - pSoldier->GetWorldPos()).GetNormalizeXZ();
        const ZeroVector3 normal = pSoldier->_pCellEdge->GetNormal();
        if (normal.y * vToThem.y + normal.z * vToThem.z + normal.x * vToThem.x >= 0.0f)
            return COVERAGE_FULL;
    }
    if (pSoldier->HasVirtualCover()) {
        CAISoldier *pSoldierS = pSoldier->GetSoldierPtr();
        if (!pSoldierS)
            return COVERAGE_NONE;
        const ZeroVector3 threatPoint = pAttacker->GetEyePos(false, bDontChangeAnything);
        const ZeroVector3 coverPoint = pSoldier->GetWorldPos();
        const ZeroVector3 toUs = (coverPoint - threatPoint).GetNormalizeXZ();
        ZeroVector3 normal;
        pSoldierS->GetCurrFacing(&normal);
        normal = ZeroVector3(0.0f - normal.x, 0.0f - normal.y, 0.0f - normal.z);
        const float dot = toUs.y * normal.y + toUs.z * normal.z + toUs.x * normal.x;
        TCoverage coverage = COVERAGE_NONE;
        if (static_cast<float>(std::floor(dot * 10.0f)) * 0.1f > COVER_ANGLETHRESHOLD_DOT)
            coverage = COVERAGE_FULL;
        const float angle = Zero_atan2((threatPoint.y - coverPoint.y) / DistanceXZ(threatPoint, coverPoint), 1.0f);
        if (angle > Get().COVER_PROTECTION_VERTICALANGLELOW && gRules_HeightAdvantage)
            coverage = COVERAGE_NONE;
        return coverage;
    }
    TCoverage coverage = COVERAGE_NONE;
    CCoverZone *pZone = nullptr;
    if (bCheckLOS && CPhysicsManager::IsBlocked(pSoldier->GetEyePos(true, bDontChangeAnything),
                             pAttacker->GetEyePos(true, bDontChangeAnything), true))
        coverage = COVERAGE_FULL;
    else if (!WithinShortRange(pSoldier->GetFeetPos(), pAttacker->GetFeetPos()))
        coverage = GetCoverageByPos(pSoldier->GetFeetPos(), pAttacker->GetEyePos(true, bDontChangeAnything), pSoldier,
                &pZone, false, bDontChangeAnything);
    if (ppOutZone)
        *ppOutZone = pZone;
    return coverage;
}

TCoverage CRulesManager::GetTotalCoverage(CAISoldier *pSoldier, CAITeam *pRelativeToTeam, CCoverZone **pCoverZone,
        const bool bDontChangeAnything) {
    TCoverage worst = static_cast<TCoverage>(pSoldier->_ForcedCoverage);
    if (worst != COVERAGE_UNKNOWN)
        return worst;
    const auto check = [&](CAIActor *pActor, bool bHostile) {
        if (!bHostile)
            return;
        const CAIThreat *pThreat = pActor->_ThreatTracker.FindThreatByActor(pSoldier);
        if (!pThreat || pThreat->_Radius != 0.0f || pThreat->_bTargetLost)
            return;
        CAISoldier *pActorS = pRelativeToTeam ? pActor->GetSoldierPtr() : nullptr;
        if (pRelativeToTeam && pActor->GetVehiclePtr() == nullptr &&
                (!pActorS || !pActorS->GetTeam() || pActorS->GetTeam()->GetRoot() != pRelativeToTeam))
            return;
        CCoverZone *pCover = nullptr;
        const TCoverage coverage = GetCoverage(pSoldier, pActor, &pCover, false, bDontChangeAnything);
        if (worst != COVERAGE_UNKNOWN && coverage >= worst)
            return;
        worst = coverage;
        if (pCover && pCoverZone && !(*pCoverZone && (*pCoverZone)->GetHealth() < pCover->GetHealth()))
            *pCoverZone = pCover;
    };
    CAIManager &ai = CAIManager::Get();
    for (int i = 0, count = ai._humanCount; i < count; i++) {
        CAIActor *pActor = ai._lplpHumans[i]->_pActor;
        if (pActor && pActor->_bActive && !pActor->IsOut())
            check(pActor, pSoldier->IsHostileTo(*pActor));
    }
    for (int i = 0, count = ai._vehicleCount; i < count; i++) {
        CAIActor *pActor = ai._lplpVehicles[i]->_pActor;
        if (pActor && pActor->_bActive && !pActor->IsOut())
            check(pActor, pActor->IsHostileTo(*pSoldier));
    }
    return worst;
}

float CRulesManager::GetSecureTime() {
    float low = 0.0f, high = 0.0f;
    if (_Difficulty == DIFFICULTY_EASY) {
        low = SECURETIMERLOW_EASY;
        high = SECURETIMERHIGH_EASY;
    } else if (_Difficulty == DIFFICULTY_HARD || _Difficulty == DIFFICULTY_IRON) {
        low = SECURETIMERLOW_HARD;
        high = SECURETIMERHIGH_HARD;
    }
    return (high - low) * CRandomManager::Get().GetAIRand().GetRandFloat() + low;
}

bool CRulesManager::WithinShortRange(const ZeroVector3 &p1, const ZeroVector3 &p2) {
    if (!s__srUseCaching) {
        CAICell *pSource = CAICellmap::Get().GetCell(p1, nullptr, 2.0f);
        CAICell *pDest = CAICellmap::Get().GetCell(p2, nullptr, 2.0f);
        if (pSource && pDest) {
            if (pSource->IsIndoor() != pDest->IsIndoor() || pSource->IsStairs() || pDest->IsStairs())
                return false;
            if (!pSource->IsIndoor() && ByStairs(NearestEdge(pSource, p1), p1))
                return false;
            if (!pDest->IsIndoor() && ByStairs(NearestEdge(pDest, p2), p2))
                return false;
        }
        return CAISoldier::CloseToPoint(p1, p2, RANGE_LDR);
    }
    // A place's cell and nearest edge are remembered, for either end. When both ends fall into the same slot the edge
    // of whoever was there before stays, as in the original.
    auto &[s__srSrcCache, s__srDstCache] = s__srCaches[own_work::IsActive()];
    const unsigned int src = ShortRangeSlot(p1), dst = ShortRangeSlot(p2);
    const bool bSame = src == dst;
    ShortRangeCacheData *lpSrc = &s__srSrcCache[src], *lpDst = &s__srDstCache[dst];
    CAICellEdge *pSEdge = nullptr, *pDEdge = nullptr;
    bool bHaveDEdge = false;
    if (p1.NearlyEquals(lpSrc->pos, 1e-05f)) {
        if (lpSrc->bMatch)
            pSEdge = lpSrc->lpEdge;
    } else if (!bSame && p1.NearlyEquals(s__srDstCache[src].pos, 1e-05f)) {
        lpSrc = &s__srDstCache[src];
        if (lpSrc->bMatch)
            pSEdge = lpSrc->lpEdge;
    } else {
        lpSrc->lpCell = CAICellmap::Get().GetCell(p1, nullptr, 2.0f);
        lpSrc->pos = p1;
    }
    CAICell *pSource = lpSrc->lpCell;
    if (p2.NearlyEquals(lpDst->pos, 1e-05f)) {
        bHaveDEdge = lpDst->bMatch;
    } else if (!bSame && p2.NearlyEquals(s__srSrcCache[dst].pos, 1e-05f)) {
        lpDst = &s__srSrcCache[dst];
        bHaveDEdge = lpDst->bMatch;
    } else {
        lpDst->lpCell = CAICellmap::Get().GetCell(p2, nullptr, 2.0f);
        lpDst->pos = p2;
    }
    if (bHaveDEdge)
        pDEdge = lpDst->lpEdge;
    CAICell *pDest = lpDst->lpCell;
    const auto forget = [](ShortRangeCacheData *lpData) {
        lpData->bMatch = false;
        lpData->lpEdge = nullptr;
    };
    if (!pSource || !pDest) {
        forget(lpSrc);
        forget(lpDst);
        return CAISoldier::CloseToPoint(p1, p2, RANGE_LDR);
    }
    if (pSource->IsIndoor() != pDest->IsIndoor() || pSource->IsStairs() || pDest->IsStairs()) {
        forget(lpSrc);
        forget(lpDst);
        return false;
    }
    if (pSource->IsIndoor()) {
        forget(lpSrc);
    } else {
        if (!pSEdge) {
            pSEdge = NearestEdge(pSource, p1);
            if (!bSame) {
                lpSrc->lpEdge = pSEdge;
                lpSrc->bMatch = true;
            }
        }
        if (ByStairs(pSEdge, p1))
            return false;
    }
    if (pDest->IsIndoor()) {
        forget(lpDst);
    } else {
        if (!bHaveDEdge) {
            pDEdge = NearestEdge(pDest, p2);
            if (!bSame) {
                lpDst->lpEdge = pDEdge;
                lpDst->bMatch = true;
            }
        }
        if (ByStairs(pDEdge, p2))
            return false;
    }
    return CAISoldier::CloseToPoint(p1, p2, RANGE_LDR);
}

TDamageState CRulesManager::ChooseWound(CAISoldier *pSoldier, CAIActor *pShooter) {
    return _bSlowDeath[pSoldier->_Side] && pSoldier->_pSoldier->GetSoldier() ? DMG_IMMOBILE : DMG_DEAD;
}

TBodyPart CRulesManager::ChooseBodypart(CAISoldier *pVictim, TDamageState DmgState) {
    const float rnd = CRandomManager::Get().GetAIRand().GetRandFloat();
    if (rnd < 0.2f)
        return DmgState == DMG_DEAD ? BODYPART_HEAD : BODYPART_LOWER_LEFTARM;
    if (rnd < 0.3f)
        return BODYPART_TORSO;
    if (rnd < 0.4f)
        return BODYPART_UPPER_RIGHTARM;
    if (rnd < 0.6f)
        return BODYPART_UPPER_LEFTARM;
    if (rnd < 0.7f)
        return DmgState == DMG_DEAD ? BODYPART_LOWER_LEFTARM : BODYPART_HEAD;
    if (rnd < 0.8f)
        return BODYPART_LOWER_RIGHTARM;
    return rnd < 0.9f ? BODYPART_UPPER_LEFTLEG : BODYPART_UPPER_RIGHTLEG;
}

void CRulesManager::Pause(bool bPause) {
    _bPause = bPause;
    ZeroTime::GetSimTime()._bPaused = _bPause;
}

CAIActor *CRulesManager::GetPortalOwner(CAICell *pCell) {
    if (!pCell->IsPortal())
        return nullptr;
    ZeroList<CAITeamHandle> kTeams;
    CAIManager::Get().GetTeamList(kTeams);
    for (auto it = kTeams.GetHead(); it; it++) {
        CAITeam *pTeam = (*it).GetAITeam();
        CAITeamCoverPortalAction *pAction = pTeam ? pTeam->GetCoverPortalActionPtr() : nullptr;
        if (pAction && pAction->_bCovering && pAction->_pPortalCell == pCell)
            return pAction->_TeamHandle.GetAITeam();
    }
    return nullptr;
}

CAIActor *CRulesManager::GetRoomOwner(CAIRoom *pRoom) {
    ZeroList<CAITeamHandle> kTeams;
    CAIManager::Get().GetTeamList(kTeams);
    for (auto it = kTeams.GetHead(); it; it++) {
        CAITeam *pTeam = (*it).GetAITeam();
        CAIActor *pLeader = pTeam && pTeam->_pLeaderAI ? pTeam->_pLeaderAI->_pActor : nullptr;
        CAISoldier *pSoldier = pLeader ? pLeader->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        CAICell *pCell = CAICellmap::Get().GetCell(pSoldier->GetFeetPos(), nullptr, 2.0f);
        if (!pCell)
            continue;
        const CAIRoom *pTeamRoom = CAIRoomManager::Get().FindRoom(pCell);
        if (pTeamRoom && pTeamRoom == pRoom)
            return pTeam;
    }
    return nullptr;
}

void CRulesManager::UpdateCoverZonesFromCell(CAICell *pCell) {
    BuildCoverZonesFromCell(pCell);
}

void CRulesManager::BuildCoverZones() {
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    for (auto it = cells.GetHead(); it; it++)
        BuildCoverZonesFromCell(*it);
}

void CRulesManager::BuildCoverZonesFromCell(CAICell *pCell) {
    if (!pCell->IsActive())
        return;
    CGameObject *pDProp = nullptr;
    if (pCell->IsDynamic()) {
        ZeroObject *pObject = static_cast<CAIDynamicCell *>(pCell)->_pObject;
        if (pObject && pObject->IsTypeID(CGameObject::GetRttiTypeID()) &&
                static_cast<CGameObject *>(pObject)->_lCurrentHealth >= 0)
            pDProp = static_cast<CGameObject *>(pObject);
    }
    for (int i = 0; i < pCell->GetEdgeCount(); i++) {
        CAICellEdge *pEdge = pCell->GetEdge(static_cast<unsigned char>(i));
        if (!pEdge->_pCoverZone && pEdge->IsClosed() && !pEdge->IsHumanBlocked() && !pEdge->IsWorldEdge())
            BuildCoverZoneFromEdge(pEdge, pDProp);
    }
}

CCoverZone *CRulesManager::BuildCoverZoneFromEdge(CAICellEdge *pStart, CGameObject *pDProp) {
    // Along the wall to both sides, as long as it runs straight on
    ZeroList<CAICellEdge *> edges;
    ZeroList<ZeroVector3> corners;
    edges.Append(pStart);
    for (const bool hiV : {false, true}) {
        CAICellEdge *pEdge = pStart;
        int loops = 0;
        do {
            CAICellEdge *pNext = CAICellmap::Get().FindSharedClosedEdge(pEdge->GetParentCell(nullptr), pEdge, hiV,
                    nullptr, nullptr);
            if (!pNext)
                return nullptr;
            const ZeroVector3 n1 = EdgeNormal(*pNext), n2 = EdgeNormal(*pStart);
            if (0.95f > n1.z * n2.z + n1.y * n2.y + n1.x * n2.x) {
                corners.Append(hiV ? pNext->_v1 : pNext->_v2);
                break;
            }
            edges.Append(pNext);
            if (++loops > 100)
                return nullptr;
            pEdge = pNext;
        } while (pEdge != pStart);
    }
    if (!corners.GetCount())
        return nullptr;
    auto first = corners.GetHead(), second = first;
    if (++second; !second)
        second = first;
    ZeroVector3 &v1 = *first, &v2 = *second;
    const ZeroVector3 infudge = (v2 - v1).GetNormalizeXZ() * COVERZONEINFUDGE;
    if (DistanceXYZ(v1, v2) < MINCOVERZONELEN)
        return nullptr;
    v1 = v1 + infudge;
    v2 = v2 - infudge;
    CCoverZone *pZone = new CCoverZone(v1, v2, pDProp);
    for (auto it = edges.GetHead(); it; it++) {
        (*it)->_pCoverZone = pZone;
        pZone->AddEdge(*it);
    }
    _CoverZones.Prepend(pZone);
    return pZone;
}

CCoverZone::CCoverZone(ZeroVector3 &v1, ZeroVector3 &v2, CGameObject *pDProp)
    : _v1(v1), _v2(v2), _lastHitTime(0), _pProp(pDProp), _bDebugDraw(0) {
}

ZeroVector3 CCoverZone::GetVector() {
    const float x = _v2.x - _v1.x, z = _v2.z - _v1.z;
    const float length = Zero_sqrt(x * x + z * z);
    const float scale = length == 0.0f ? 0.0f : 1.0f / length;
    return ZeroVector3(x * scale, scale * 0.0f, z * scale);
}

ZeroVector3 CCoverZone::GetNormal() {
    return AcrossXZ(GetVector());
}

float CCoverZone::GetHealth() {
    return _pProp ? static_cast<float>(_pProp->GetRelativeHealth()) * 0.01f : 1.0f;
}

CAICellEdge *CCoverZone::GetEdge(const ZeroVector3 &point) {
    float closest = 9.9999996e+35f;
    CAICellEdge *pClosest = nullptr;
    for (auto it = _Edges.GetHead(); it; it++) {
        const float distance = DistanceXZ((*it)->ClosestPoint(point), point);
        if (distance < closest) {
            closest = distance;
            pClosest = *it;
        }
    }
    return pClosest;
}

bool CCoverZone::ContainsPoint(ZeroVector3 point, float *pOutDistance, float kCoverBonus) {
    ZeroVector3 ip;
    ZeroPointRayDistance(point, _v1, _v2, ip);
    const ZeroVector3 away = point - ip;
    const float dToC = away.GetLength();
    if (dToC > kCoverBonus + CRulesManager::Get().COVER_PROXIMITYTHRESHOLD)
        return false;
    const ZeroVector3 toPoint = away.GetNormalizeXZ(), normal = GetNormal();
    const float kDot = normal.z * toPoint.z + normal.y * toPoint.y + normal.x * toPoint.x;
    if (kDot < 0.0f)
        return false;
    // Not straight in front of it: only at its ends
    if (!NearNormal(kDot) && kCoverBonus <= (_v1 - point).GetLength() && kCoverBonus <= Distance(_v2, point))
        return false;
    if (pOutDistance)
        *pOutDistance = dToC;
    return true;
}

bool CCoverZone::PointBehind(const ZeroVector3 &point) {
    ZeroVector3 ip;
    ZeroPointRayDistance(point, _v1, _v2, ip);
    const float x = point.x - ip.x, z = point.z - ip.z;
    const float length = Zero_sqrt(z * z + x * x);
    const float scale = length == 0.0f ? 0.0f : 1.0f / length;
    const ZeroVector3 normal = GetNormal();
    const float kDot = (0.0f - normal.z) * (z * scale) + (0.0f - normal.x) * (x * scale);
    return kDot >= 0.0f && NearNormal(kDot);
}

void CRulesManager::ClearHostilityGrid() {
    for (int i = 0; i < MAX_TEAMS; i++) {
        for (char &relation : _hostilityMatrix[i])
            relation = RF_UNINITIALIZED;
        _bSlowDeath[i] = false;
        _RuleTypes[i] = RT_OPFOR;
    }
}

bool CRulesManager::LoadHostiltyGrid() {
    const ZeroFile kFile("Sides.csv", "rt");
    char szLine[1024];
    if (kFile.Size() <= 0 || !kFile.Gets(szLine, sizeof(szLine)))
        return false;
    for (int row = 0; row < MAX_TEAMS && !kFile.Eof() && kFile.Gets(szLine, sizeof(szLine));) {
        const char *pText = std::strchr(szLine, ',');
        if (!pText)
            continue;
        const auto relate = [&](int column, RelationFlags relation) {
            _hostilityMatrix[row][column] = static_cast<char>(relation);
            if (column < row && _hostilityMatrix[column][row] == RF_UNINITIALIZED)
                _hostilityMatrix[column][row] = static_cast<char>(relation);
        };
        for (int column = 0; column < MAX_TEAMS && *pText; column++) {
            pText++;
            char pszToken[17];
            int length = 0;
            while (length < 16 && pText[length] && pText[length] != ',') {
                pszToken[length] = pText[length];
                length++;
            }
            pszToken[length] = '\0';
            pText += length;
            if (!std::strcmp(pszToken, "FRIENDLY"))
                relate(column, RF_FRIENDLY);
            else if (!std::strcmp(pszToken, "HOSTILE"))
                relate(column, RF_HOSTILE);
            else if (!std::strcmp(pszToken, "CURIOUS"))
                relate(column, RF_CURIOUS);
            else if (!std::strcmp(pszToken, "SLOWDEATH"))
                _bSlowDeath[row] = true;
            else if (!std::strcmp(pszToken, "USRULES"))
                _RuleTypes[row] = RT_US;
            else if (!std::strcmp(pszToken, "OPFORRULES"))
                _RuleTypes[row] = RT_OPFOR;
            else if (!std::strcmp(pszToken, "CIVRULES"))
                _RuleTypes[row] = RT_CIVILIAN;
        }
        row++;
    }
    return true;
}

int CRulesManager::GetThreatMask(int iTeam) {
    return iTeam >= 0 && iTeam < MAX_TEAMS ? RelationMask(_hostilityMatrix[iTeam], RF_HOSTILE) : 0;
}

int CRulesManager::GetCuriousMask(int iTeam) {
    return iTeam >= 0 && iTeam < MAX_TEAMS ? RelationMask(_hostilityMatrix[iTeam], RF_CURIOUS) : 0;
}

int CRulesManager::GetTeamMask(int iTeam) {
    return iTeam >= 0 && iTeam < MAX_TEAMS ? static_cast<int>(1u << iTeam) : 0;
}

TRuleType CRulesManager::GetRuleType(int iTeam) {
    return iTeam >= 0 && iTeam < MAX_TEAMS ? static_cast<TRuleType>(_RuleTypes[iTeam]) : RT_OPFOR;
}

void CCoverZone::Render(ZeroCamera *, ZeroColor) {
    UNPORTED("CCoverZone::Render");  // inlined
}

ZeroVector3 &CCoverZone::GetV1() {
    return _v1;  // inlined
}

ZeroVector3 &CCoverZone::GetV2() {
    return _v2;  // inlined
}

ZeroVector3 CCoverZone::GetCenter() {
    return (_v1 + _v2) * 0.5f;  // inlined
}

void CCoverZone::SetDebugDraw(bool value) {
    _bDebugDraw = value;  // inlined
}

bool CCoverZone::NeedDebugDraw() {
    return _bDebugDraw != 0;  // inlined
}

ZeroList<CAICellEdge *> &CCoverZone::GetEdgeList() {
    return _Edges;  // inlined
}

void CRulesManager::SetDifficulty(TDifficulty value) {
    _Difficulty = value;  // inlined
}

TDifficulty CRulesManager::GetDifficulty() {
    return _Difficulty;  // inlined
}

bool CRulesManager::IsPaused() {
    return _bPause != 0;  // inlined
}

ZeroList<CCoverZone *> &CRulesManager::GetCoverZoneList() {
    return _CoverZones;  // inlined
}

int CRulesManager::GetAmmoCount(WEAPON_TYPE) const {
    UNPORTED_RETURN("CRulesManager::GetAmmoCount", int);  // inlined
}

void CCoverZone::AddEdge(CAICellEdge *pEdge) {
    _Edges.Prepend(pEdge);
}

float CCoverZone::GetLength() {
    const ZeroVector3 d = _v1 - _v2;
    return Zero_sqrt(d.y * d.y + d.z * d.z + d.x * d.x);
}

bool CCoverZone::IsDestroyed() {
    return _pProp && _pProp->GetRelativeHealth() == 0;
}

}  // namespace fswth
