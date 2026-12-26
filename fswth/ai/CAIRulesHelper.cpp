#include "fswth/ai/CAIRulesHelper.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/objects/props/CWeapon.h"

namespace fswth {

namespace {

// The helper of the actor's team, or its own without one: what the original inlines for GetRoot(true).
CAIRulesHelper &TeamHelper(CAIRulesHelper &helper) {
    CAITeam *pTeam = helper._pParent->GetTeam();
    return pTeam ? pTeam->_RulesHelper : helper;
}

CAISoldier *SoldierOf(CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

CAISoldier *LeaderOf(CAITeam *pTeam) {
    return pTeam ? SoldierOf(pTeam->_pLeaderAI) : nullptr;
}

// The easy factors count in single player with the easy setting only.
bool EasyDamage() {
    const CProfileManager *pProfiles = CProfileManager::_pProfileManager;
    TProfileDifficulty difficulty = eEasy;
    if (pProfiles->_profileCount && pProfiles->GetSelectedProfileIndex() < pProfiles->_profileCount)
        difficulty = pProfiles->_currentProfile._difficulty;
    return !CCampaignManager::_pCampaignManager->IsVSMultiplayer() && difficulty == eEasy;
}

// The closed edge behind the corner a soldier fires around.
CAICellEdge *CornerEdge(CAISoldierFireAction *pFire) {
    CAICellEdge *pEdge = pFire->_Data._pCoverEdge;
    CAICell *pCell = pEdge->GetParentCell(nullptr);
    return CAICellmap::Get().FindSharedClosedEdge(pCell, pEdge, !pFire->_Data._bFlipped, nullptr, nullptr);
}

}  // namespace

void CAIRulesHelper::Setup(CAIActor *pParent) {
    _pParent = pParent;
    _fShieldDeltaTimePeriod = 0.5f;
    _fShieldLossCounter = 0.5f;
    _Shield = 1.0f;
    _State = STATE_NORMAL;
    _StateTime = 0.0f;
    _UnderFireTime = 0.0f;
    _EngageTime = 0.0f;
    _fCurrentShieldDelta = 0.0f;
    _fAverageShieldDelta = 0.0f;
    _LastKnownCoverage = COVERAGE_UNKNOWN;
    _fShieldWoundMultiplier = 1.0f;
    _fShieldWoundTimer = 0.0f;
    _Flags = 0;
    _PotShotTime = 10.0f;
    _ShieldDelta = 0.0f;
    _InTeamSectorCount = 0;
    _ShieldBonus = 1.0f;
}

float CAIRulesHelper::GetAverageShieldChange() {
    return _fAverageShieldDelta;
}

void CAIRulesHelper::Update(float dt) {
    _fShieldLossCounter -= dt;
    if (_fShieldLossCounter <= 0.0f) {
        _fAverageShieldDelta = _fCurrentShieldDelta / _fShieldDeltaTimePeriod;
        _fShieldLossCounter = _fShieldDeltaTimePeriod;
        _fCurrentShieldDelta = 0.0f;
    }

    CAISoldier *pSoldier = _pParent->GetSoldierPtr();
    const bool bUnderFire = TeamHelper(*this).IsUnderFire();
    const bool bSuppressed = TeamHelper(*this)._State == STATE_SUPPRESSED;
    if (!_pParent->GetTeamPtr() && !_pParent->GetSquadPtr()) {
        if (bSuppressed)
            CAIVOManager::Get().MicroEvent(VOMICROEVENT_INCOMINGHEAVYFIRE, _pParent->_pCore);
        if (bUnderFire)
            CAIVOManager::Get().MicroEvent(VOMICROEVENT_INCOMINGFIRE, _pParent->_pCore);
    }

    if (_StateTime > 0.0f)
        _StateTime -= dt;
    if (_UnderFireTime > 0.0f)
        _UnderFireTime -= dt;
    else
        _bUnderFire = 0;
    if (_EngageTime > 0.0f)
        _EngageTime -= dt;
    else
        _bEngaging = 0;

    // How many hostile fire sectors cover the actor; a team counts its worst soldier.
    _InTeamSectorCount = 0;
    if (CAITeam *pTeam = _pParent->GetTeamPtr()) {
        for (auto it = pTeam->_Soldiers.GetHead(); it.ptr; it.ptr = it.ptr->next)
            if (CAISoldier *pMember = SoldierOf(it.ptr->info))
                if (_InTeamSectorCount < pMember->_RulesHelper._InTeamSectorCount)
                    _InTeamSectorCount = pMember->_RulesHelper._InTeamSectorCount;
    } else if (pSoldier && pSoldier->_bInFireSector) {
        _InTeamSectorCount = pSoldier->_InFireSectorList.GetCount();
        for (auto it = pSoldier->_InFireSectorList.GetHead(); it.ptr; it.ptr = it.ptr->next) {
            CCore *pCore = it.ptr->info;
            MVOMacroEvent vo;
            vo._pSoldier = pSoldier->_pCore;
            if (pCore->_pActor && pCore->_pActor->GetVehiclePtr()) {
                vo._Type = VOMACROEVENT_UNDERTANKSECTOR;
            } else {
                CAISoldier *pShooter = SoldierOf(pCore);
                CWeapon *pWeapon = pShooter ? pShooter->GetWeapon() : nullptr;
                if (!pWeapon || !pWeapon->_pParams->bSniper)
                    continue;
                vo._Type = VOMACROEVENT_UNDERSNIPERSECTOR;
            }
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
    }

    // Two leaders that fire around corners of the same closed cell stand off on the stairs.
    bool bStairStandoff = false;
    if (CAISoldier *pLeader = LeaderOf(_pParent->GetTeamPtr())) {
        CAIThreat *pThreat = pLeader->_ThreatTracker.ChooseThreat();
        if (CAISoldier *pEnemy = pThreat ? pThreat->_pActor->_pActor->GetSoldierPtr() : nullptr) {
            CAISoldierFireAction *pFire = pLeader->GetFirePtr(false), *pEnemyFire = pEnemy->GetFirePtr(false);
            if (pFire && pFire->_Data._Mode == MODE_CORNER && pEnemyFire &&
                    pEnemyFire->_Data._Mode == MODE_CORNER && pFire->InPosition() &&
                    pEnemyFire->InPosition() && pFire->_Data._pCoverEdge && pEnemyFire->_Data._pCoverEdge) {
                CAICellEdge *pEdge = CornerEdge(pFire), *pEnemyEdge = CornerEdge(pEnemyFire);
                if (pEdge && (pEdge->_typeBits & 0x100) && pEnemyEdge && (pEnemyEdge->_typeBits & 0x100) &&
                        pEdge->_pOtherCell == pEnemyEdge->_pOtherCell)
                    bStairStandoff = true;
            }
        }
    }

    if (!_pParent->GetTeamPtr() && _Shield < 0.25f) {
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_SHIELDLOW;
        // The original asks the missing team for its handle.
        vo._TeamHandle = _pParent->GetTeamPtr()->FindHandle();
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    }

    switch (_State) {
    case STATE_NORMAL:
        if ((IsUnderFire() || bStairStandoff) && _State != STATE_SUPPRESSED)
            _State = STATE_ENGAGED;
        else
            _bPotShot = 0;
        break;
    case STATE_ENGAGED:
        if (!IsUnderFire() && !bStairStandoff)
            _State = STATE_NORMAL;
        if ((_InTeamSectorCount >= 5 || bStairStandoff) && !_bPotShot) {
            _State = STATE_SUPPRESSED;
            _StateTime = 0.5f;
        }
        break;
    case STATE_SUPPRESSED: {
        if (CAISoldier *pLeader = LeaderOf(_pParent->GetTeamPtr()))
            if (CWeapon *pWeapon = pLeader->GetWeapon())
                if (pWeapon->IsMounted()) {
                    _State = STATE_NORMAL;
                    break;
                }
        if (_StateTime <= 0.0f && _InTeamSectorCount < 5 && !bStairStandoff)
            _State = STATE_NORMAL;
        if (CAISoldier *pLeader = LeaderOf(_pParent->GetTeamPtr())) {
            CAIThreat *pThreat = pLeader->_ThreatTracker.ChooseThreat();
            if (pThreat && pThreat->_pActor->_pActor && pThreat->_pActor->_pActor->_RulesHelper._bDeathNeeded)
                _PotShotTime = 0.0f;
        }
        if (_PotShotTime > 0.0f)
            _PotShotTime -= dt;
        break;
    }
    default:
        break;
    }

    // An order that came while the team was pinned goes out as soon as it can be carried out.
    if (_bHaveFireBuffer) {
        CAITeam *pTeam = _pParent->GetTeamPtr();
        if (!(pTeam && pTeam->FinishingMove()) && (_State == STATE_NORMAL || _State == STATE_ENGAGED)) {
            _bHaveFireBuffer = 0;
            DispatchMsg(_FireBuffer, CAIManager::Get().GetID(), CAIManager::Get().GetID());
        }
    }

    if (!pSoldier)
        return;
    const TCoverage coverage = CRulesManager::Get().GetTotalCoverage(pSoldier, nullptr, nullptr, false);
    const bool bCovered = coverage == COVERAGE_FULL || coverage == COVERAGE_UNKNOWN;
    _bShieldActive = !bCovered;
    _LastKnownCoverage = coverage;
    if (bCovered) {
        const float rate = EasyDamage() ? CRulesManager::Get().SHIELD_REGENERATION_EASY
                                        : CRulesManager::Get().SHIELD_REGENERATION;
        AddShield(rate * dt, nullptr, true);
    }
    if (_BonusZone._bActive &&
            !CAISoldier::CloseToPoint(pSoldier->GetFeetPos(), _BonusZone._Center, _BonusZone._Radius)) {
        pSoldier->_CoverBonus = 0.0f;
        pSoldier->_CornerCoverDot = 0.0f;
        _BonusZone._bActive = false;
    }
}

void CAIRulesHelper::ResetShield() {
    _Shield = 1.0f;
    _bDeathNeeded = 0;
    _bWoundNeeded = 0;
}

void CAIRulesHelper::BufferFireAction(const MFireOrder &kFireOrder) {
    _bHaveFireBuffer = 1;
    _FireBuffer = kFireOrder;
}

bool CAIRulesHelper::CanAcceptFireOrders(bool bAllowSuppressed, bool bAllowCorners, ZeroVector3 *pDir,
        ZeroVector3 *pOrigin) {
    if (CAITeam *pTeam = _pParent->GetTeamPtr()) {
        // With corners allowed the original works out where the order would point around the leader's corner and drops
        // the result: nothing of it reaches the answer.
        if (!bAllowCorners && pTeam->FinishingMove())
            return false;
    }
    return bAllowSuppressed || _State == STATE_NORMAL || _State == STATE_ENGAGED;
}

CAIRulesHelper &CAIRulesHelper::GetRoot(bool bAllowBuddyTeams) {
    CAITeam *pTeam = _pParent->GetTeam();
    if (!pTeam)
        return *this;
    return bAllowBuddyTeams ? pTeam->_RulesHelper : pTeam->GetRoot()->_RulesHelper;
}

void CAIRulesHelper::AddShield(float kShield, CAIActor *pAttacker, bool bForce) {
    _fCurrentShieldDelta += kShield;
    if ((!gRules_CER && !bForce) || (!_bShieldActive && !bForce))
        return;
    if (kShield > 0.0f && !_bForceDeath)
        _bDeathNeeded = 0;
    _bForceDeath = bForce;
    // The strongest change of the frame wins.
    if (fabsf(kShield) > fabsf(_ShieldDelta))
        _ShieldDelta = kShield;
}

void CAIRulesHelper::RecordAttack(bool bSuppression, float kFirepower, float dt, bool bSetUnderFire) {
    if (bSetUnderFire) {
        _bUnderFire = 1;
        _UnderFireTime = 0.5f;
    }
    if (_State < STATE_NORMAL || _State > STATE_SUPPRESSED)
        return;
    if (!bSuppression || _bPotShot) {
        // Cowards are pinned by any fire.
        if (!IsUnderFire())
            return;
        CAISoldier *pLeader = LeaderOf(_pParent->GetTeamPtr());
        if (!pLeader || !pLeader->_bCoward)
            return;
    }
    _State = STATE_SUPPRESSED;
    _StateTime = 0.5f;
}

float CAIRulesHelper::CalcDistanceShieldModifier(const ZeroVector3 &vPosition) {
    const CRulesManager &rules = CRulesManager::Get();
    const float fShortRange = rules.SHIELD_RANGE_SHORT, fMediumRange = rules.SHIELD_RANGE_MEDIUM,
                fLongRange = rules.SHIELD_RANGE_LONG;
    const bool bEasy = EasyDamage();
    const float fShortDamage = bEasy ? rules.SHIELD_DAMAGE_SHORT_EASY : rules.SHIELD_DAMAGE_SHORT;
    const float fMediumDamage = bEasy ? rules.SHIELD_DAMAGE_MEDIUM_EASY : rules.SHIELD_DAMAGE_MEDIUM;
    const float fLongDamage = bEasy ? rules.SHIELD_DAMAGE_LONG_EASY : rules.SHIELD_DAMAGE_LONG;
    if (!_pParent)
        return 1.0f;

    const ZeroVector3 pos = _pParent->GetFeetPos();
    const float x = pos.x - vPosition.x, y = pos.y - vPosition.y, z = pos.z - vPosition.z;
    const float distance = Zero_sqrt(z * z + x * x + y * y);
    if (distance <= fShortRange)
        return distance / fShortRange * (fShortDamage - 1.0f) + 1.0f;
    if (distance <= fMediumRange)
        return (distance - fShortRange) / (fMediumRange - fShortRange) * (fMediumDamage - fShortDamage) + fShortDamage;
    // The last stretch runs backwards in the original: long range damage at medium range.
    if (distance <= fLongRange)
        return (fLongRange - distance) / (fLongRange - fMediumRange) * (fLongDamage - fMediumDamage) + fMediumDamage;
    return 0.0f;
}

void CAIRulesHelper::AttackShield(float kAttackerCER, CAIActor *pAttacker, bool bForce) {
    CAISoldier *pAttackerSoldier = pAttacker->GetSoldierPtr();
    CAICell *pAttackerCell = pAttackerSoldier ? pAttackerSoldier->_pCell : nullptr;
    CAISoldier *pUs = _pParent->GetSoldierPtr();
    CAICell *pUsCell = pUs ? pUs->_pCell : nullptr;
    const bool bAttackerIn = pAttackerCell && pAttackerCell->IsIndoor();
    const bool bUsIn = pUsCell && pUsCell->IsIndoor();
    const bool bUsStairs = pUsCell && pUsCell->IsStairs();
    const CRulesManager &rules = CRulesManager::Get();
    const bool bShortRange =
            pUs && CRulesManager::Get().WithinShortRange(pAttacker->GetFeetPos(), pUs->GetFeetPos());
    const bool bAttackerProjectile = pAttackerSoldier && pAttackerSoldier->HasProjectileWeapon();
    const bool bEasy = EasyDamage();

    _pParent->_ThreatTracker._pLastShooter = pAttacker->_pCore;
    _pParent->_ThreatTracker._LastShooterTime = 1.0f;
    if (!_bShieldActive && !bShortRange && !bForce)
        return;

    const ZeroVector3 us = _pParent->GetWorldPos(), them = pAttacker->GetWorldPos();
    const float x = them.x - us.x, y = them.y - us.y, z = them.z - us.z;
    const float distance = Zero_sqrt(z * z + y * y + x * x);
    // The original compares the distance with the short range's damage, not with its range.
    float kRange;
    if (rules.SHIELD_DAMAGE_SHORT > distance)
        kRange = rules.SHIELD_DAMAGE_SHORT;
    else if (rules.SHIELD_RANGE_MEDIUM > distance)
        kRange = rules.SHIELD_DAMAGE_MEDIUM;
    else
        kRange = rules.SHIELD_DAMAGE_LONG;

    float kCover = 1.0f;
    if (pUs && CRulesManager::Get().GetCoverage(pUs, pAttacker, nullptr, false, false) == COVERAGE_PARTIAL)
        kCover = bEasy ? rules.SHIELD_DAMAGE_PARTIALCOVER_EASY : rules.SHIELD_DAMAGE_PARTIALCOVER;

    float kState = rules.SHIELD_DAMAGE_MULT_NORMAL;
    const CAIRulesHelper &root = TeamHelper(*this);
    if (root._State == STATE_ENGAGED && root._InTeamSectorCount > 0) {
        switch (root._InTeamSectorCount) {
        case 1:
            kState = bEasy ? rules.SHIELD_DAMAGE_MULT_ENGAGED1_EASY : rules.SHIELD_DAMAGE_MULT_ENGAGED1;
            break;
        case 2:
            kState = bEasy ? rules.SHIELD_DAMAGE_MULT_ENGAGED2_EASY : rules.SHIELD_DAMAGE_MULT_ENGAGED2;
            break;
        case 3:
            kState = bEasy ? rules.SHIELD_DAMAGE_MULT_ENGAGED3_EASY : rules.SHIELD_DAMAGE_MULT_ENGAGED3;
            break;
        default:
            kState = bEasy ? rules.SHIELD_DAMAGE_MULT_ENGAGED4_EASY : rules.SHIELD_DAMAGE_MULT_ENGAGED4;
            break;
        }
    }
    if (root._State == STATE_SUPPRESSED)
        kState = bEasy ? rules.SHIELD_DAMAGE_MULT_SUPPRESSED_EASY : rules.SHIELD_DAMAGE_MULT_SUPPRESSED;
    const CAIRulesHelper &attackerRoot = TeamHelper(pAttacker->_RulesHelper);
    if (attackerRoot._bPotShot || attackerRoot._State == STATE_SUPPRESSED) {
        if (bAttackerProjectile || (pAttackerSoldier && pAttackerSoldier->_bCoward))
            kState = 0.0f;
        else
            kState = rules.SHIELD_DAMAGE_MULT_POTSHOT;
    }

    _fShieldWoundMultiplier = 1.0f;
    float kShield = 0.0f - _ShieldBonus * kState * kCover * kRange * kAttackerCER;
    if (CCheatCodeManager::Get().IsCheatSet(CCheatCodeManager::eDoubleShield)) {
        CFaction *pFaction = CFactionManager::Get().GetFaction(_pParent ? _pParent->_pCore->_cFaction : CRC());
        if (pFaction && pFaction->_bUseSquadInterface)
            kShield *= 0.25f;
    }
    // Point blank, room fighting and stairs leave no shield.
    if (bShortRange || (bAttackerIn && bUsIn) || bUsStairs)
        kShield = -1000.0f;
    AddShield(kShield, pAttacker, bShortRange || bForce);
}

void CAIRulesHelper::RecordBullet() {
    if (_bPotShot) {
        _bPotShot = 0;
        _State = STATE_SUPPRESSED;
        _StateTime = 0.5f;
    }
    _PotShotTime = CRulesManager::Get().FIRING_SUPPRESSION_POTSHOTTIME;
}

void CAIRulesHelper::RecordEngagement(float fFirepower, float dt) {
    _bEngaging = 1;
    _EngageTime = 0.5f;
}

void CAIRulesHelper::FlushFireBuffer() {
    _bHaveFireBuffer = 0;
}

void CAIRulesHelper::SetBonusZone(const ZeroVector3 &kCenter, float kRadius) {
    _BonusZone._Center.x = kCenter.x;
    _BonusZone._Center.y = kCenter.y;
    _BonusZone._Center.z = kCenter.z;
    _BonusZone._Radius = kRadius;
    _BonusZone._bActive = true;
}

bool CAIRulesHelper::IsSuppressed(bool bConsiderPotShots) {
    return _State == STATE_SUPPRESSED || (bConsiderPotShots && _bPotShot);
}

void CAIRulesHelper::BeginFrame() {
    _ShieldDelta = 0.0f;
}

void CAIRulesHelper::EndFrame() {
    if (_ShieldDelta != 0.0f) {
        _Shield += _ShieldDelta;
        if (_Shield < 0.0f)
            _Shield = 0.0f;
        else if (_Shield > 1.0f)
            _Shield = 1.0f;
        if (_Shield <= 0.0f)
            _bDeathNeeded = 1;
    }
    _ShieldDelta = 0.0f;
}

void CAIRulesHelper::BalanceShields() {
    CAITeam *pTeam = _pParent->GetTeamPtr();
    if (!pTeam)
        return;
    float fLowest = 1e36f;
    for (auto it = pTeam->_Soldiers.GetHead(); it.ptr; it.ptr = it.ptr->next)
        if (CAISoldier *pSoldier = SoldierOf(it.ptr->info))
            if (pSoldier->_RulesHelper._Shield < fLowest)
                fLowest = pSoldier->_RulesHelper._Shield;
    for (auto it = pTeam->_Soldiers.GetHead(); it.ptr; it.ptr = it.ptr->next)
        if (CAISoldier *pSoldier = SoldierOf(it.ptr->info))
            pSoldier->_RulesHelper._Shield = fLowest;
}

void CAICoverBonusZone::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteVector3(_Center);
        pStream->WriteF32(_Radius);
        pStream->WriteBit(_bActive);
    } else if (pass == LSP_LOAD) {
        _Center = pStream->ReadVector3();
        _Radius = pStream->ReadF32();
        _bActive = pStream->ReadBit();
    }
}

void CAIRulesHelper::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pParent);
        break;
    case LSP_LINK_LOAD:
        _pParent = static_cast<CAIActor *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBits(_State, CBitStream::CalcBitSize(STATE_COUNT));
        pStream->WriteF32(_StateTime);
        pStream->WriteF32(_UnderFireTime);
        pStream->WriteF32(_EngageTime);
        pStream->WriteF32(_Shield);
        pStream->WriteF32(_ShieldBonus);
        pStream->WriteBits(_LastKnownCoverage, 32);
        pStream->WriteBits(_InTeamSectorCount, 32);
        pStream->WriteBits(_Flags, 32);
        pStream->WriteF32(_fCurrentShieldDelta);
        pStream->WriteF32(_fAverageShieldDelta);
        pStream->WriteF32(_fShieldDeltaTimePeriod);
        pStream->WriteF32(_fShieldLossCounter);
        break;
    case LSP_LOAD:
        _State = static_cast<TState>(pStream->ReadBits(CBitStream::CalcBitSize(STATE_COUNT)));
        _StateTime = pStream->ReadF32();
        _UnderFireTime = pStream->ReadF32();
        _EngageTime = pStream->ReadF32();
        _Shield = pStream->ReadF32();
        _ShieldBonus = pStream->ReadF32();
        _LastKnownCoverage = static_cast<TCoverage>(pStream->ReadBits(32));
        _InTeamSectorCount = pStream->ReadBits(32);
        _Flags = pStream->ReadBits(32);
        _fCurrentShieldDelta = pStream->ReadF32();
        _fAverageShieldDelta = pStream->ReadF32();
        _fShieldDeltaTimePeriod = pStream->ReadF32();
        _fShieldLossCounter = pStream->ReadF32();
        break;
    default:
        break;
    }
    _BonusZone.LoadSave(pStream, pass);
}

uint32_t CAICoverBonusZone::HashState() {
    return _bActive ^ FloatBits(_Center.z + _Center.y + _Center.x) ^ FloatBits(_Radius);
}

uint32_t CAIRulesHelper::HashState() {
    return _BonusZone.HashState() ^ _Flags ^ _pParent->_Label.crc ^ _State ^ FloatBits(_StateTime) ^
           FloatBits(_UnderFireTime) ^ FloatBits(_EngageTime) ^ FloatBits(_Shield);
}

void CAIRulesHelper::RecordFireOrder() {}

void CAIRulesHelper::CancelBonusZone() {
    _BonusZone._bActive = false;  // inlined
}

float CAIRulesHelper::GetShield() {
    return _Shield;  // inlined
}

float CAIRulesHelper::SetShield(float value) {
    return _Shield = value;  // inlined
}

bool CAIRulesHelper::IsEngaging() {
    return _bEngaging != 0;  // inlined
}

bool CAIRulesHelper::IsDeathNeeded() {
    return _bDeathNeeded != 0;  // inlined
}

void CAIRulesHelper::ResetDeathNeeded() {
    _bDeathNeeded = 0;  // inlined
}

bool CAIRulesHelper::IsWoundNeeded() {
    return _bWoundNeeded != 0;  // inlined
}

void CAIRulesHelper::ResetWoundNeeded() {
    _bWoundNeeded = 0;  // inlined
}

CAIActor *CAIRulesHelper::GetParent() {
    return _pParent;  // inlined
}

void CAIRulesHelper::SetBreaching(bool value) {
    _bBreaching = value;  // inlined
}

bool CAIRulesHelper::IsBreaching() {
    return _bBreaching != 0;  // inlined
}

void CAIRulesHelper::SetForceDeath(bool value) {
    _bForceDeath = value;  // inlined
}

bool CAIRulesHelper::NeedPotShot() {
    UNPORTED_RETURN("CAIRulesHelper::NeedPotShot", bool);  // inlined
}

bool CAIRulesHelper::IsShieldActive() {
    return _bShieldActive != 0;  // inlined
}

int CAIRulesHelper::GetInFireSectorCount() {
    return _InTeamSectorCount;  // inlined
}

void CAIRulesHelper::SetShieldBonus(float value) {
    _ShieldBonus = value;  // inlined
}

CAICoverBonusZone::CAICoverBonusZone() : _Center(0.0f, 0.0f, 0.0f), _Radius(0.0f), _bActive(false) {}

bool CAIRulesHelper::IsEngaged() {
    return _State == STATE_ENGAGED && _InTeamSectorCount > 0;
}

bool CAIRulesHelper::IsUnderFire() {
    return _bUnderFire || TeamHelper(*this)._bUnderFire;
}

}  // namespace fswth
